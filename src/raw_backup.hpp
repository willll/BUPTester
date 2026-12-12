#pragma once
/**
 * @file raw_backup.hpp
 * @brief Direct access to the saves on a backup device, bypassing the BIOS.
 *
 * Needed when the BIOS directory is inconsistent: deleting a save only clears its "in use" bit, and if
 * that bit comes back on the old version is listed again under the same name. The BIOS then reads,
 * copies and deletes only the first entry of that name, which may be the old one, with blocks since
 * reused by other saves (read result 8, "broken").
 *
 * On-media format (measured in Mednafen):
 * - Blocks 0 and 1 hold the format header.
 * - A save's first block starts with the tag 80 00 00 00 (00 00 00 00 once deleted), then name[11],
 *   language, comment[10], date and size (big-endian 32-bit): a 30-byte directory entry.
 * - Then comes a byte stream that skips each block's 4-byte tag: the list of the save's other blocks
 *   (big-endian 16-bit, ending with 0), then the data. The stream runs through the first block, then the
 *   listed blocks in order. An n-block save holds n * (blockSize - 6) - 30 bytes.
 */
#include "backup_store.hpp"
#include "saves.hpp"

/** @brief The data bytes of a device (the backup memories only use every other bus byte). */
class RawMemory
{
public:
    /**
     * @brief Read one data byte.
     * @param offset Data byte index from the start of the device.
     * @return The byte.
     */
    virtual uint8_t read(uint32_t offset) = 0;

    /**
     * @brief Write one data byte.
     * @param offset Data byte index from the start of the device.
     * @param value  The byte.
     */
    virtual void write(uint32_t offset, uint8_t value) = 0;

protected:
    ~RawMemory() = default; ///< Never deleted through the interface.
};

/** @brief A save's directory entry found by scanning the blocks. */
struct RawEntry
{
    uint32_t block;      ///< First block.
    SaveInfo info;       ///< As stored; info.blocks is the length of the block chain found.
    bool chainOk;        ///< Block list well formed and exactly as long as the size needs.
    bool overwritten;    ///< Shares a block with a newer save of another name, which reused it: part of the data is lost.
    bool sharesSameName; ///< Shares a block with another entry of the same name (usually an identical copy).
    uint16_t needed;        ///< Blocks its size needs.
    uint16_t badLink;       ///< When the chain is broken: the list value that broke it, 0 when only the length is wrong.
    const char *chainError; ///< When the chain is broken: why, e.g. "link to a save"; nullptr otherwise.
    char sharedWith[12];    ///< First save of another name that shares blocks with it; "" for none.
    uint32_t sharedDate;    ///< That save's date.
    uint16_t sharedBlocks;  ///< Blocks shared with that save.

    /** @brief Whether the entry's data can be trusted.
     *  @return True when the chain is complete and no block was reused. */
    bool intact() const { return chainOk && !overwritten; }
};

/** @brief Reads and edits the save format on a device's raw bytes. */
class RawBackup
{
public:
    /**
     * @param mem         The device's data bytes.
     * @param totalBlocks Blocks on the device (StoreStats::totalBlocks).
     * @param blockSize   Bytes per block (StoreStats::blockSize).
     */
    RawBackup(RawMemory &mem, uint32_t totalBlocks, uint32_t blockSize) : mem(mem), total(totalBlocks), bs(blockSize) {}

    /**
     * @brief Find the live entries with a name, in block order (the BIOS uses the first).
     * @param name     Exact save name.
     * @param[out] out Table filled with up to max entries.
     * @param max      Size of out.
     * @return How many entries exist; can exceed max, then only max are filled.
     */
    int find(const char *name, RawEntry *out, int max);

    /**
     * @brief Read an entry's data by following its block chain.
     * @param entry     Entry from find().
     * @param[out] data Buffer of at least entry.info.size bytes.
     * @param max       Size of data.
     * @return False if the chain is broken or the data exceeds max.
     */
    bool readData(const RawEntry &entry, uint8_t *data, uint32_t max);

    /**
     * @brief Delete an entry: clear its "in use" bit.
     *
     * Exactly what the BIOS delete does; nothing else changes. Blocks it shares with another live entry
     * stay in use, because that entry still lists them. RAM devices only (see rawWritable()).
     * @param entry Entry from find().
     */
    void remove(const RawEntry &entry);

private:
    RawMemory &mem;
    uint32_t total, bs;
    const char *error; ///< Why the last walk() failed.
    uint32_t link;     ///< The list value that made it fail.

    /// Whether a block is the first block of a live save.
    bool live(uint32_t block);
    /// The 11-character name of the save starting at a block, NUL-terminated.
    void readName(uint32_t block, char *name);
    /// A big-endian 32-bit value.
    uint32_t read32(uint32_t offset);
    /// Byte i of the stream through the first n blocks of the current chain; ok turns false past its end.
    uint8_t streamByte(uint32_t n, uint32_t i, bool &ok);
    /// Follow a save's block list; true when well formed and as long as size needs.
    bool walk(uint32_t start, uint32_t size, uint32_t &n, uint32_t &dataStart);
};

/** @brief Why planDuplicates() chose an entry. */
enum class DuplicateVerdict
{
    Identical,    ///< All intact with the same data: any can go.
    OneIntact,    ///< Keep the only intact one.
    NewestIntact, ///< Several intact but different: keep the newest.
    NoneIntact,   ///< Nothing worth keeping.
};

/** @brief Recommendation of planDuplicates(). */
struct DuplicatePlan
{
    DuplicateVerdict verdict; ///< Why.
    int keep;                 ///< Index of the entry to keep, -1 for none.
};

/**
 * @brief Choose which of the entries sharing a name to keep.
 * @param raw     Device the entries come from.
 * @param entries Entries from RawBackup::find(); for a single entry the plan says whether it is intact.
 * @param n       Number of entries.
 * @return The recommendation. Data is compared only up to MaxTransferSize bytes.
 */
DuplicatePlan planDuplicates(RawBackup &raw, const RawEntry *entries, int n);

/** @brief What a repair does with one entry. */
enum class RepairAction : uint8_t
{
    Keep,    ///< Left as it is.
    Recover, ///< Kept, and becomes the entry the BIOS reads once the entries before it are deleted.
    Delete,  ///< Damaged, or a redundant copy.
};

/**
 * @brief Decide what to do with each entry of one name.
 *
 * Proposes deleting only entries whose block list is broken, and identical copies beyond the first. An
 * entry with a complete chain is kept even when it looks reused: "reused" compares save dates, and the
 * clock resets when the battery is weak, so a later save can carry an older date. The planDuplicates()
 * choice is marked Recover when it is not the first entry.
 * @param raw          Device the entries come from.
 * @param entries      Entries from RawBackup::find(), in block order.
 * @param n            Number of entries.
 * @param[out] actions One action per entry.
 */
void planRepair(RawBackup &raw, const RawEntry *entries, int n, RepairAction *actions);

/**
 * @brief Find the raw entry of a listed save.
 *
 * The BIOS list and RawBackup::find() both run in block order, so the k-th listed entry of a name is its
 * k-th entry on the blocks. The pair is accepted only when date and size agree, so a disagreement never
 * points at another version (which Fix would then delete).
 * @param listed  The device's list, sorted by name (sortByName()), so entries of a name are adjacent.
 * @param i       Index of the listed save.
 * @param entries Entries of its name from RawBackup::find().
 * @param found   Number of entries.
 * @return Index into entries, or -1 when there is no matching entry.
 */
int pairListed(const SaveInfo *listed, int i, const RawEntry *entries, int found);

/** @brief Reads a save the BIOS refuses by picking its intact version from the raw blocks. */
class RawSaveRecovery final : public SaveRecovery
{
public:
    /** @param raw The source device's raw access. */
    explicit RawSaveRecovery(RawBackup &raw) : raw(raw) {}

    /** @copydoc SaveRecovery::recover */
    bool recover(const char *name, SaveInfo &info, uint8_t *data, uint32_t max, bool biosReadOk) override;

private:
    RawBackup &raw;
};
