#pragma once
/**
 * @file saves.hpp
 * @brief Operations on saves that don't depend on the device: dates, duplicate names, copy and move.
 */
#include "backup_store.hpp"

/** @brief A save's timestamp as a calendar date. */
struct SaveDate
{
    uint16_t year;  ///< Full year, from 1980.
    uint8_t month;  ///< 1 to 12.
    uint8_t day;    ///< 1 to 31.
    uint8_t hour;   ///< 0 to 23.
    uint8_t minute; ///< 0 to 59.
};

/**
 * @brief Decode a save timestamp, like the BIOS's BUP_GetDate.
 * @param minutes Minutes since 1980-01-01 00:00 (SaveInfo::date).
 * @return The calendar date.
 */
SaveDate decodeDate(uint32_t minutes);

/**
 * @brief Flag the entries whose name was already listed.
 *
 * Deleting a save only clears its "in use" bit; if that bit comes back on, the old version is listed
 * again under the same name. The BIOS reads, writes and deletes by name and always hits the first entry,
 * so a later one can't be addressed through the BIOS.
 * @param saves    Entries in device order.
 * @param n        Number of entries.
 * @param[out] dup dup[i] is true when saves[i] has the same name as an earlier entry.
 */
void findDuplicates(const SaveInfo *saves, int n, bool *dup);

/**
 * @brief Sort saves by name, keeping same-name entries in device order (the BIOS uses the first).
 *
 * Call after findDuplicates(): the flags move with their saves.
 * @param[in,out] saves Entries.
 * @param[in,out] dup   Their duplicate flags.
 * @param n             Number of entries.
 */
void sortByName(SaveInfo *saves, bool *dup, int n);

/** @brief Answer to "replace the save with the same name?". */
enum class ReplaceAnswer
{
    No,  ///< Keep the destination's save, skip this one.
    Yes, ///< Replace it.
    All, ///< Replace it and every later conflict without asking.
};

/** @brief Asked when the destination already has a save with the same name. */
class ReplacePrompt
{
public:
    /**
     * @brief Ask whether to replace a save.
     * @param name Name of the save in conflict.
     * @return The user's answer.
     */
    virtual ReplaceAnswer askReplace(const char *name) = 0;

protected:
    ~ReplacePrompt() = default; ///< Never deleted through the interface.
};

/** @brief Where a transfer stopped. */
enum class TransferStep
{
    None,     ///< Success.
    Skipped,  ///< The user chose not to replace the destination's save.
    TooLarge, ///< Larger than MaxTransferSize and not recoverable.
    Read,     ///< The source refused the read and recovery found nothing.
    Write,    ///< The destination refused the write.
    Verify,   ///< The copy differs from the source data.
    Delete,   ///< Move: the copy is fine but the original could not be deleted.
};

/** @brief Outcome of transferSave(). */
struct TransferResult
{
    TransferStep failed; ///< TransferStep::None on success.
    StoreResult code;    ///< Device result of the failed step.
    bool recovered;      ///< The data came from SaveRecovery, not from the BIOS read.
};

/** @brief Finds the intact version of a save when the BIOS can't be trusted to read it. */
class SaveRecovery
{
public:
    /**
     * @brief Find the intact version of a save when the BIOS read can't be used.
     *
     * The BIOS reads the first entry of a name, and can report success on a damaged one.
     * @param name       Save name.
     * @param[out] info  Directory entry of the version found.
     * @param[out] data  Its data; untouched when the result is false.
     * @param max        Size of data.
     * @param biosReadOk The BIOS read succeeded. Then a version is returned only if the first entry
     *                   is not the intact one.
     * @return True when the data to use came from here.
     */
    virtual bool recover(const char *name, SaveInfo &info, uint8_t *data, uint32_t max, bool biosReadOk) = 0;

protected:
    ~SaveRecovery() = default; ///< Never deleted through the interface.
};

/** @brief Largest save that can be copied. The internal memory can't hold a larger one anyway. */
static const uint32_t MaxTransferSize = 32 * 1024;

/**
 * @brief Copy or move one save between devices.
 *
 * The copy is verified before a move deletes the original. Recovery supplies the data when the source
 * refuses the read, or when the entry the BIOS reads is damaged and a later one is intact; a move then
 * keeps the original, because deleting by name would hit the damaged entry, not the recovered one.
 * @param from           Source device.
 * @param to             Destination device.
 * @param save           The save, as listed by from.
 * @param move           Delete the original once the copy is verified.
 * @param prompt         Asked when to already has a save with that name.
 * @param[in,out] replaceAll Start with false; set once the user answers ReplaceAnswer::All, after which
 *                       conflicts are replaced without asking.
 * @param recovery       Checks the source's raw entries; nullptr to trust the BIOS read.
 * @return Where the transfer stopped, if it did.
 */
TransferResult transferSave(BackupStore &from, BackupStore &to, const SaveInfo &save, bool move, ReplacePrompt &prompt,
                            bool &replaceAll, SaveRecovery *recovery = nullptr);
