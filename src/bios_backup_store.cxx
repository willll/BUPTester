/**
 * @file bios_backup_store.cxx
 * @brief BackupStore on the BIOS backup library.
 */
#include "bios_backup_store.hpp"
#include <stddef.h>
extern "C" {
#include <sega_bup.h>
}

// SaveInfo mirrors the BIOS directory entry, so directory tables pass through without copying.
static_assert(sizeof(SaveInfo) == sizeof(BupDir) && offsetof(SaveInfo, comment) == offsetof(BupDir, comment) &&
                  offsetof(SaveInfo, language) == offsetof(BupDir, language) && offsetof(SaveInfo, date) == offsetof(BupDir, date) &&
                  offsetof(SaveInfo, size) == offsetof(BupDir, datasize) && offsetof(SaveInfo, blocks) == offsetof(BupDir, blocksize),
              "SaveInfo must match BupDir");

// The BIOS copies its backup library (16 KB) into our RAM and works in an 8 KB area.
static uint32_t bupLib[4096];
static uint32_t bupWork[2048];
static BupConfig bupConfig[3];

static StoreResult result(int32_t code)
{
    return static_cast<StoreResult>(code);
}

void BiosBackupStore::init()
{
    BUP_Init(bupLib, bupWork, bupConfig);
}

StoreResult BiosBackupStore::stats(StoreStats &out)
{
    BupStat st;
    int32_t r = BUP_Stat(device, 0, &st);
    out.totalBlocks = st.totalblock;
    out.freeBlocks = st.freeblock;
    out.blockSize = st.blocksize;
    return result(r);
}

int BiosBackupStore::list(const char *prefix, SaveInfo *out, int max)
{
    int32_t n = BUP_Dir(device, (uint8_t *)prefix, (uint16_t)max, reinterpret_cast<BupDir *>(out));
    n = n < 0 ? -n : n; // -count when there are more saves than table entries
    for (int i = 0; i < n && i < max; i++)
    {
        out[i].name[sizeof out[i].name - 1] = 0;
        out[i].comment[sizeof out[i].comment - 1] = 0;
    }
    return n;
}

StoreResult BiosBackupStore::read(const char *name, uint8_t *data)
{
    return result(BUP_Read(device, (uint8_t *)name, data));
}

StoreResult BiosBackupStore::write(const SaveInfo &save, const uint8_t *data, bool overwrite)
{
    SaveInfo entry = save;
    return result(BUP_Write(device, reinterpret_cast<BupDir *>(&entry), const_cast<uint8_t *>(data), overwrite ? 0 : 1));
}

StoreResult BiosBackupStore::verify(const char *name, const uint8_t *data)
{
    return result(BUP_Verify(device, (uint8_t *)name, const_cast<uint8_t *>(data)));
}

StoreResult BiosBackupStore::remove(const char *name)
{
    return result(BUP_Delete(device, (uint8_t *)name));
}

StoreResult BiosBackupStore::format()
{
    init(); // the memory test writes the device behind the library's back: reload its state
    return result(BUP_Format(device));
}
