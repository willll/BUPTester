#pragma once
/**
 * @file bios_backup_store.hpp
 * @brief BackupStore on the BIOS backup library (BUP).
 */
#include "backup_store.hpp"

/** @brief BackupStore for one BIOS backup device, through the BIOS backup library. */
class BiosBackupStore final : public BackupStore
{
public:
    /** @param device BIOS device number: 0 internal memory, 1 cartridge. */
    explicit BiosBackupStore(uint32_t device) : device(device) {}

    /** @brief Load the BIOS backup library. Call once at start, before any other call. */
    static void init();

    StoreResult stats(StoreStats &out) override;
    int list(const char *prefix, SaveInfo *out, int max) override;
    StoreResult read(const char *name, uint8_t *data) override;
    StoreResult write(const SaveInfo &save, const uint8_t *data, bool overwrite) override;
    StoreResult verify(const char *name, const uint8_t *data) override;
    StoreResult remove(const char *name) override;
    /** @copydoc BackupStore::format
     *  Reloads the library first: the memory test writes the device behind its back. */
    StoreResult format() override;
    /** @copydoc BackupStore::refresh
     *  Reloads the library, which re-reads the directory. */
    void refresh() override { init(); }

private:
    uint32_t device; ///< BIOS device number.
};
