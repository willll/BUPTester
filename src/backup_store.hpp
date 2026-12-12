#pragma once
/**
 * @file backup_store.hpp
 * @brief Interface to a device that stores saves (internal backup RAM, backup cartridge).
 *
 * Everything above the hardware works through BackupStore, so the save logic runs unchanged on the
 * BIOS backup library (BiosBackupStore) and on the PC test's fake device.
 */
#include <stdint.h>

/**
 * @brief One save as a device lists it.
 *
 * Same layout as the BIOS directory entry (BupDir), checked at compile time in bios_backup_store.cxx.
 * name and comment are always NUL-terminated.
 */
struct SaveInfo
{
    char name[12];       ///< Up to 11 characters.
    uint8_t comment[11]; ///< Up to 10 bytes, may hold katakana.
    uint8_t language;    ///< Comment language: 0 Japanese, 1 English, ...
    uint32_t date;       ///< Minutes since 1980-01-01 00:00; see decodeDate().
    uint32_t size;       ///< Data size in bytes.
    uint16_t blocks;     ///< Blocks used on the device.
};

/** @brief Capacity of a formatted device. */
struct StoreStats
{
    uint32_t totalBlocks; ///< All blocks, including the format header.
    uint32_t freeBlocks;  ///< Blocks not used by any save.
    uint32_t blockSize;   ///< Bytes per block.
};

/** @brief Result of a store operation. Same values as the BIOS backup library's result codes. */
enum class StoreResult : int32_t
{
    Ok = 0,             ///< Success.
    NotConnected = 1,   ///< No such device.
    Unformatted = 2,    ///< The device is not formatted.
    WriteProtected = 3, ///< The device refuses writes.
    NoSpace = 4,        ///< Not enough free blocks.
    NotFound = 5,       ///< No save with that name.
    Exists = 6,         ///< A save with that name exists and overwriting was not allowed.
    Mismatch = 7,       ///< Verify: the stored data differs.
    Broken = 8,         ///< The save's blocks are inconsistent.
};

/** @brief A device that stores saves. */
class BackupStore
{
public:
    /**
     * @brief Read the device's capacity.
     * @param[out] out Capacity, valid when the result is StoreResult::Ok.
     * @return StoreResult::Ok when the device is formatted, otherwise why not.
     */
    virtual StoreResult stats(StoreStats &out) = 0;

    /**
     * @brief List the saves whose name starts with a prefix, in device order.
     * @param prefix   Name prefix; "" lists every save.
     * @param[out] out Table filled with up to max entries.
     * @param max      Size of out.
     * @return How many saves match; can exceed max, then only max entries are filled.
     */
    virtual int list(const char *prefix, SaveInfo *out, int max) = 0;

    /**
     * @brief Read a save's data. Acts on the first save with exactly this name.
     * @param name      Save name.
     * @param[out] data Buffer of at least the save's size.
     * @return StoreResult::Ok, or why the read failed.
     */
    virtual StoreResult read(const char *name, uint8_t *data) = 0;

    /**
     * @brief Write a save.
     * @param save      Name, comment, language, date and size of the save; blocks is ignored.
     * @param data      save.size bytes.
     * @param overwrite Replace a save with the same name; when false such a save gives StoreResult::Exists.
     * @return StoreResult::Ok, or why the write failed.
     */
    virtual StoreResult write(const SaveInfo &save, const uint8_t *data, bool overwrite) = 0;

    /**
     * @brief Compare a save with data. Acts on the first save with exactly this name.
     * @param name Save name.
     * @param data Expected data.
     * @return StoreResult::Ok when equal, StoreResult::Mismatch when different, or why it couldn't check.
     */
    virtual StoreResult verify(const char *name, const uint8_t *data) = 0;

    /**
     * @brief Delete a save. Acts on the first save with exactly this name.
     * @param name Save name.
     * @return StoreResult::Ok, or why the delete failed.
     */
    virtual StoreResult remove(const char *name) = 0;

    /**
     * @brief Format the device: all saves are erased.
     * @return StoreResult::Ok, or why the format failed.
     */
    virtual StoreResult format() = 0;

    /** @brief Re-read the device after something changed it behind the store's back (memory test, raw edits). */
    virtual void refresh() = 0;

protected:
    ~BackupStore() = default; ///< Stores are never deleted through the interface.
};
