/**
 * @file raw_backup.cxx
 * @brief Reading and editing the save format on a device's raw bytes.
 */
#include "raw_backup.hpp"
extern "C" {
#include <string.h> // SGL's string.h has no extern "C" of its own
}

static const uint32_t MaxBlocks = 8192; // a 32 Mbit cartridge with 512-byte blocks
static uint16_t chain[MaxBlocks];       // block chain of the last walk()
static uint8_t inChain[MaxBlocks / 8], candidate[MaxBlocks / 8];

static bool testBit(const uint8_t *bits, uint32_t i) { return bits[i / 8] & (1 << (i % 8)); }
static void setBit(uint8_t *bits, uint32_t i) { bits[i / 8] |= (uint8_t)(1 << (i % 8)); }

bool RawBackup::live(uint32_t block)
{
    return mem.read(block * bs) & 0x80;
}

void RawBackup::readName(uint32_t block, char *name)
{
    for (uint32_t i = 0; i < 11; i++)
        name[i] = (char)mem.read(block * bs + 4 + i);
    name[11] = 0;
}

uint32_t RawBackup::read32(uint32_t offset)
{
    return (uint32_t)mem.read(offset) << 24 | (uint32_t)mem.read(offset + 1) << 16 | (uint32_t)mem.read(offset + 2) << 8 |
           mem.read(offset + 3);
}

/// Byte i of the stream through the first n blocks of chain[] (each block minus its 4-byte tag).
uint8_t RawBackup::streamByte(uint32_t n, uint32_t i, bool &ok)
{
    uint32_t k = i / (bs - 4);
    if (k >= n)
    {
        ok = false;
        return 0;
    }
    return mem.read(chain[k] * bs + 4 + i % (bs - 4));
}

/// Follow a save's block list into chain[0..n). True when the list is well formed and as long as `size`
/// needs; on failure chain[] still holds the blocks found so far.
bool RawBackup::walk(uint32_t start, uint32_t size, uint32_t &n, uint32_t &dataStart)
{
    memset(inChain, 0, sizeof inChain);
    n = 0;
    chain[n++] = (uint16_t)start;
    bool ok = true;
    error = nullptr;
    link = 0;
    uint32_t i = 30; // after the directory entry
    while (true)
    {
        uint32_t v = streamByte(n, i, ok) << 8;
        v |= streamByte(n, i + 1, ok);
        i += 2;
        if (!ok)
        {
            error = "list runs past its blocks";
            return false;
        }
        if (v == 0)
            break;
        error = v < 2 || v >= total                   ? "link out of range"
                : v == start || testBit(inChain, v) ? "link repeated"
                : live(v)                             ? "link to a save"
                : n >= MaxBlocks                      ? "too many links"
                                                      : nullptr;
        if (error)
        {
            link = v;
            return false;
        }
        chain[n++] = (uint16_t)v;
        setBit(inChain, v);
    }
    dataStart = i;
    if (size > total * bs || n != (size + 30 + bs - 7) / (bs - 6)) // n blocks hold n * (bs - 6) - 30 bytes
        error = "length wrong for size";
    return !error;
}

int RawBackup::find(const char *name, RawEntry *out, int max)
{
    if (total > MaxBlocks || bs < 64)
        return 0;
    int found = 0;
    char other[12];
    for (uint32_t b = 2; b < total; b++)
    {
        if (!live(b))
            continue;
        readName(b, other);
        if (strcmp(other, name) != 0)
            continue;
        if (found++ >= max)
            continue;
        RawEntry &e = out[found - 1];
        memset(&e, 0, sizeof e);
        e.block = b;
        memcpy(e.info.name, other, sizeof other);
        e.info.language = mem.read(b * bs + 15);
        for (uint32_t i = 0; i < 10; i++)
            e.info.comment[i] = mem.read(b * bs + 16 + i);
        e.info.date = read32(b * bs + 26);
        e.info.size = read32(b * bs + 30);
        uint32_t n, dataStart;
        e.chainOk = walk(b, e.info.size, n, dataStart);
        e.info.blocks = (uint16_t)n;
        e.needed = (uint16_t)(e.info.size > total * bs ? 0xFFFF : (e.info.size + 30 + bs - 7) / (bs - 6));
        e.chainError = error;
        e.badLink = (uint16_t)link;

        // which other live saves use the same blocks
        memset(candidate, 0, sizeof candidate);
        for (uint32_t k = 0; k < n; k++)
            setBit(candidate, chain[k]);
        for (uint32_t s = 2; s < total; s++)
        {
            if (s == b || !live(s))
                continue;
            readName(s, other);
            bool sameName = strcmp(other, name) == 0, newer = read32(s * bs + 26) > e.info.date;
            uint32_t m;
            walk(s, read32(s * bs + 30), m, dataStart);
            uint32_t shared = 0;
            for (uint32_t k = 0; k < m; k++)
                shared += testBit(candidate, chain[k]);
            if (!shared)
                continue;
            e.sharesSameName |= sameName;
            e.overwritten |= !sameName && newer; // the block belongs to the save written last
            if (!sameName && !e.sharedWith[0])
            {
                memcpy(e.sharedWith, other, sizeof other);
                e.sharedDate = read32(s * bs + 26);
                e.sharedBlocks = (uint16_t)shared;
            }
        }
    }
    return found;
}

bool RawBackup::readData(const RawEntry &entry, uint8_t *data, uint32_t max)
{
    uint32_t n, dataStart;
    if (entry.info.size > max || !walk(entry.block, entry.info.size, n, dataStart))
        return false;
    bool ok = true;
    for (uint32_t i = 0; i < entry.info.size; i++)
        data[i] = streamByte(n, dataStart + i, ok);
    return ok;
}

void RawBackup::remove(const RawEntry &entry)
{
    mem.write(entry.block * bs, 0);
}

DuplicatePlan planDuplicates(RawBackup &raw, const RawEntry *entries, int n)
{
    static uint8_t first[MaxTransferSize], other[MaxTransferSize];
    int intact = 0, keep = -1;
    for (int i = 0; i < n; i++)
        if (entries[i].intact())
        {
            intact++;
            if (keep < 0 || entries[i].info.date > entries[keep].info.date)
                keep = i; // the newest intact one
        }
    if (intact == 0)
        return {DuplicateVerdict::NoneIntact, -1};
    if (intact == 1 || n == 1)
        return {DuplicateVerdict::OneIntact, keep};
    if (intact < n)
        return {DuplicateVerdict::NewestIntact, keep};

    // all intact: identical when sizes and data match (shortcut: saves over 32 KB count as different)
    bool same = raw.readData(entries[0], first, sizeof first);
    for (int i = 1; i < n && same; i++)
        same = entries[i].info.size == entries[0].info.size && raw.readData(entries[i], other, sizeof other) &&
               memcmp(first, other, entries[0].info.size) == 0;
    if (same)
        return {DuplicateVerdict::Identical, 0}; // keep the one the BIOS already uses
    return {DuplicateVerdict::NewestIntact, keep};
}

void planRepair(RawBackup &raw, const RawEntry *entries, int n, RepairAction *actions)
{
    DuplicatePlan plan = n ? planDuplicates(raw, entries, n) : DuplicatePlan{DuplicateVerdict::NoneIntact, -1};
    for (int i = 0; i < n; i++)
    {
        bool redundant = plan.verdict == DuplicateVerdict::Identical && i != plan.keep;
        actions[i] = !entries[i].chainOk || redundant ? RepairAction::Delete
                     : i == plan.keep && i > 0       ? RepairAction::Recover
                                                     : RepairAction::Keep;
    }
}

int pairListed(const SaveInfo *listed, int i, const RawEntry *entries, int found)
{
    int k = 0;
    for (int j = i - 1; j >= 0 && strcmp(listed[j].name, listed[i].name) == 0; j--)
        k++;
    bool same = k < found && entries[k].info.date == listed[i].date && entries[k].info.size == listed[i].size;
    return same ? k : -1;
}

bool RawSaveRecovery::recover(const char *name, SaveInfo &info, uint8_t *data, uint32_t max, bool biosReadOk)
{
    RawEntry entries[8];
    int n = raw.find(name, entries, 8);
    n = n < 8 ? n : 8;
    if (n == 0 || (biosReadOk && entries[0].intact())) // the BIOS read the intact first entry: trust it
        return false;
    DuplicatePlan plan = planDuplicates(raw, entries, n);
    if (plan.keep < 0)
        return false;
    if (!raw.readData(entries[plan.keep], data, max))
        return false;
    info = entries[plan.keep].info;
    return true;
}
