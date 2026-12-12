// Native check of the save logic (saves.cxx, bad_blocks.cxx) against a fake BackupStore.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include "../src/bad_blocks.hpp"
#include "../src/raw_backup.hpp"
#include "../src/saves.hpp"

// Behaves like the BIOS backup library as measured in Mednafen: blocks 0-1 hold the format; a new save
// takes the lowest free blocks; an n-block save holds n * (blockSize - 6) - 30 bytes; list() matches a
// prefix in block order; read/verify/remove act on the first save with the exact name.
struct FakeStore final : BackupStore
{
    struct File
    {
        SaveInfo info;
        std::vector<uint32_t> blocks;
        std::vector<uint8_t> data;
    };
    uint32_t total, blockSize;
    std::vector<bool> used;
    std::vector<File> files;
    bool corruptWrites = false;
    std::vector<std::string> unreadable; // read() answers Broken, like the BIOS on a ghost entry

    FakeStore(uint32_t total, uint32_t blockSize) : total(total), blockSize(blockSize) { format(); }

    File *find(const char *name)
    {
        for (File &f : files)
            if (!strcmp(f.info.name, name))
                return &f;
        return nullptr;
    }

    std::vector<uint32_t> blocksOf(const char *name) { return find(name) ? find(name)->blocks : std::vector<uint32_t>(); }

    StoreResult stats(StoreStats &out) override
    {
        out = {total, (uint32_t)std::count(used.begin(), used.end(), false), blockSize};
        return StoreResult::Ok;
    }

    int list(const char *prefix, SaveInfo *out, int max) override
    {
        std::vector<const File *> match;
        for (const File &f : files)
            if (!strncmp(f.info.name, prefix, strlen(prefix)))
                match.push_back(&f);
        std::stable_sort(match.begin(), match.end(), [](const File *a, const File *b) { return a->blocks[0] < b->blocks[0]; });
        for (int i = 0; i < (int)match.size() && i < max; i++)
            out[i] = match[i]->info;
        return (int)match.size();
    }

    StoreResult read(const char *name, uint8_t *data) override
    {
        File *f = find(name);
        if (!f)
            return StoreResult::NotFound;
        if (std::find(unreadable.begin(), unreadable.end(), name) != unreadable.end())
            return StoreResult::Broken;
        memcpy(data, f->data.data(), f->data.size());
        return StoreResult::Ok;
    }

    StoreResult write(const SaveInfo &save, const uint8_t *data, bool overwrite) override
    {
        if (find(save.name) && !overwrite)
            return StoreResult::Exists;
        if (find(save.name))
            remove(save.name);
        File f = {save, {}, std::vector<uint8_t>(data, data + save.size)};
        uint32_t need = (save.size + 30 + blockSize - 7) / (blockSize - 6);
        for (uint32_t b = 0; b < total && f.blocks.size() < need; b++)
            if (!used[b])
                f.blocks.push_back(b);
        if (f.blocks.size() < need)
            return StoreResult::NoSpace;
        for (uint32_t b : f.blocks)
            used[b] = true;
        f.info.blocks = (uint16_t)need;
        if (corruptWrites && save.size)
            f.data[0] ^= 1;
        files.push_back(f);
        return StoreResult::Ok;
    }

    StoreResult verify(const char *name, const uint8_t *data) override
    {
        File *f = find(name);
        if (!f)
            return StoreResult::NotFound;
        return memcmp(f->data.data(), data, f->data.size()) ? StoreResult::Mismatch : StoreResult::Ok;
    }

    StoreResult remove(const char *name) override
    {
        for (size_t i = 0; i < files.size(); i++)
            if (!strcmp(files[i].info.name, name))
            {
                for (uint32_t b : files[i].blocks)
                    used[b] = false;
                files.erase(files.begin() + i);
                return StoreResult::Ok;
            }
        return StoreResult::NotFound;
    }

    StoreResult format() override
    {
        files.clear();
        used.assign(total, false);
        used[0] = used[1] = true;
        return StoreResult::Ok;
    }

    void refresh() override {}
};

struct VectorMemory final : RawMemory
{
    std::vector<uint8_t> bytes;
    explicit VectorMemory(uint32_t size) : bytes(size, 0) {}
    uint8_t read(uint32_t offset) override { return bytes.at(offset); }
    void write(uint32_t offset, uint8_t value) override { bytes.at(offset) = value; }
};

// Write a save the way the BIOS lays it out (see raw_backup.hpp): entry in chain[0], then the block list
// and the data as one stream through the chain, skipping each block's 4-byte tag.
static void writeRaw(VectorMemory &m, uint32_t bs, const std::vector<uint32_t> &chain, const char *name, uint32_t date,
                     const std::vector<uint8_t> &data)
{
    uint32_t s = chain[0] * bs;
    m.bytes[s] = 0x80;
    for (int i = 0; i < 11 && name[i]; i++)
        m.bytes[s + 4 + i] = (uint8_t)name[i];
    m.bytes[s + 15] = 1;
    memcpy(&m.bytes[s + 16], "cmt", 3);
    uint32_t size = (uint32_t)data.size();
    for (int i = 0; i < 4; i++)
    {
        m.bytes[s + 26 + i] = (uint8_t)(date >> (24 - 8 * i));
        m.bytes[s + 30 + i] = (uint8_t)(size >> (24 - 8 * i));
    }
    std::vector<uint8_t> stream;
    for (size_t k = 1; k <= chain.size(); k++)
    {
        uint32_t v = k < chain.size() ? chain[k] : 0;
        stream.push_back((uint8_t)(v >> 8));
        stream.push_back((uint8_t)v);
    }
    stream.insert(stream.end(), data.begin(), data.end());
    for (size_t i = 0; i < stream.size(); i++)
    {
        uint32_t at = 30 + (uint32_t)i;
        m.bytes[chain.at(at / (bs - 4)) * bs + 4 + at % (bs - 4)] = stream[i];
    }
}

static std::vector<uint8_t> pattern(uint32_t size, uint8_t seed)
{
    std::vector<uint8_t> v(size);
    for (uint32_t i = 0; i < size; i++)
        v[i] = (uint8_t)(i * 13 + seed);
    return v;
}

struct ScriptedPrompt final : ReplacePrompt
{
    ReplaceAnswer answer = ReplaceAnswer::Yes;
    int asked = 0;
    ReplaceAnswer askReplace(const char *) override
    {
        asked++;
        return answer;
    }
};

static SaveInfo save(const char *name, uint32_t size)
{
    SaveInfo s = {};
    strcpy(s.name, name);
    s.size = size;
    return s;
}

static void put(FakeStore &store, const char *name, uint32_t size, uint8_t fill)
{
    std::vector<uint8_t> data(size, fill);
    assert(store.write(save(name, size), data.data(), false) == StoreResult::Ok);
}

static mt_dev badCells(uint32_t deviceSize, std::initializer_list<uint32_t> cells)
{
    mt_dev t;
    memset(&t, 0, sizeof t);
    t.cell_size = deviceSize / MT_CELLS;
    for (uint32_t c : cells)
        t.bad[c] = 1, t.bad_cells++;
    return t;
}

static std::vector<uint32_t> range(uint32_t first, uint32_t last)
{
    std::vector<uint32_t> v;
    for (uint32_t b = first; b <= last; b++)
        v.push_back(b);
    return v;
}

// Reserve bad cells after a check, then format keeping the placeholders: both must cover the same blocks.
static std::vector<uint8_t> fill(512 * 1024, 0xA5); // stands in for the BIOS ROM

static void checkReservation(uint32_t totalBlocks, uint32_t blockSize, uint32_t deviceSize, std::initializer_list<uint32_t> cells,
                             std::vector<std::pair<const char *, std::vector<uint32_t>>> expected)
{
    FakeStore store(totalBlocks, blockSize);
    mt_dev t = badCells(deviceSize, cells);
    FormatReport r = formatAndReserve(store, deviceSize, t, false, fill.data(), (uint32_t)fill.size());
    assert(r.format == StoreResult::Ok && r.status == StoreResult::Ok && !r.reserveError);
    uint32_t reserved = 0;
    for (auto &e : expected)
    {
        assert(store.blocksOf(e.first) == e.second);
        reserved += e.second.size();
    }
    assert(r.reservedSaves == (int)expected.size() && r.reservedBlocks == reserved && store.files.size() == expected.size());
    assert(r.stats.freeBlocks == totalBlocks - 2 - reserved);

    put(store, "GAME_SAVE01", 3000, 0x5A);
    mt_dev scratch = badCells(deviceSize, {});
    r = formatAndReserve(store, deviceSize, scratch, true, fill.data(), (uint32_t)fill.size());
    assert(!r.reserveError && store.files.size() == expected.size() && !store.find("GAME_SAVE01"));
    for (auto &e : expected)
        assert(store.blocksOf(e.first) == e.second);
}

int main()
{
    // dates: BUP_GetDate's epoch, a value shown by the BIOS in Mednafen, a leap day
    SaveDate d = decodeDate(0);
    assert(d.year == 1980 && d.month == 1 && d.day == 1 && d.hour == 0 && d.minute == 0);
    d = decodeDate(21000000);
    assert(d.year == 2019 && d.month == 12 && d.day == 5 && d.hour == 8 && d.minute == 0);
    d = decodeDate((31 + 28) * 1440 + 61);
    assert(d.year == 1980 && d.month == 2 && d.day == 29 && d.hour == 1 && d.minute == 1);

    // duplicates: later entries with an already-listed name
    SaveInfo list[4] = {save("A", 1), save("B", 1), save("A", 1), save("B", 1)};
    bool dup[4];
    findDuplicates(list, 4, dup);
    assert(!dup[0] && !dup[1] && dup[2] && dup[3]);

    // sorting by name keeps same-name entries in device order, with their flags
    SaveInfo sorted[5] = {save("C", 1), save("A", 2), save("B", 1), save("A", 1), save("A", 3)};
    bool sdup[5];
    findDuplicates(sorted, 5, sdup);
    sortByName(sorted, sdup, 5);
    assert(strcmp(sorted[0].name, "A") == 0 && sorted[0].size == 2 && !sdup[0]);
    assert(sorted[1].size == 1 && sdup[1] && sorted[2].size == 3 && sdup[2]);
    assert(strcmp(sorted[3].name, "B") == 0 && strcmp(sorted[4].name, "C") == 0 && !sdup[3] && !sdup[4]);

    // placeholders: SRAM cart (same blocks as measured in Mednafen), flash cart, internal memory
    checkReservation(1024, 512, 512 * 1024, {9, 21}, {{"BAD_BLK0018", range(17, 19)}, {"BAD_BLK0042", range(41, 43)}});
    checkReservation(2048, 256, 512 * 1024, {9, 21}, {{"BAD_BLK0036", range(35, 39)}, {"BAD_BLK0084", range(83, 87)}});
    checkReservation(512, 64, 32 * 1024, {2, 5, 6}, {{"BAD_BLK0002", range(2, 2)}, {"BAD_BLK0005", range(4, 6)}});
    // 32 Mbit SRAM: 8 KB cells, two adjacent bad cells need a 33-block placeholder (over 16 KB of data)
    checkReservation(8192, 512, 4 * 1024 * 1024, {9, 10}, {{"BAD_BLK0144", range(143, 175)}});
    {
        FakeStore store(512, 64);
        mt_dev t = badCells(32 * 1024, {1}); // the format header's block
        assert(formatAndReserve(store, 32 * 1024, t, false, fill.data(), (uint32_t)fill.size()).reserveError);
    }

    // copy, replace prompt, move, failures
    {
        FakeStore internal(512, 64), cart(2048, 256);
        ScriptedPrompt prompt;
        bool all = false;
        put(internal, "GAME_A", 300, 0x11);
        put(internal, "GAME_B", 100, 0x22);
        SaveInfo a = internal.find("GAME_A")->info, b = internal.find("GAME_B")->info;

        assert(transferSave(internal, cart, a, false, prompt, all).failed == TransferStep::None);
        assert(cart.find("GAME_A") && internal.find("GAME_A") && prompt.asked == 0);

        prompt.answer = ReplaceAnswer::No;
        assert(transferSave(internal, cart, a, false, prompt, all).failed == TransferStep::Skipped && prompt.asked == 1);
        prompt.answer = ReplaceAnswer::All;
        assert(transferSave(internal, cart, a, false, prompt, all).failed == TransferStep::None && all && prompt.asked == 2);
        put(cart, "GAME_B", 100, 0x33);
        assert(transferSave(internal, cart, b, false, prompt, all).failed == TransferStep::None && prompt.asked == 2);
        assert(cart.find("GAME_B")->data[0] == 0x22); // replaced without asking

        assert(transferSave(cart, internal, cart.find("GAME_A")->info, true, prompt, all).failed == TransferStep::None);
        assert(!cart.find("GAME_A") && internal.find("GAME_A"));

        cart.corruptWrites = true; // a move whose copy doesn't verify keeps the original
        TransferResult r = transferSave(internal, cart, a, true, prompt, all);
        assert(r.failed == TransferStep::Verify && r.code == StoreResult::Mismatch && internal.find("GAME_A"));

        r = transferSave(internal, cart, save("MISSING", 10), false, prompt, all);
        assert(r.failed == TransferStep::Read && r.code == StoreResult::NotFound);
        r = transferSave(internal, cart, save("HUGE", MaxTransferSize + 1), false, prompt, all);
        assert(r.failed == TransferStep::TooLarge);
    }

    // raw access on an internal-memory image (512 blocks of 64 bytes) with ghosts
    {
        const uint32_t bs = 64;
        VectorMemory m(512 * bs);
        std::vector<uint32_t> ghost = {6, 7, 8, 9, 3}, live, dupe1 = {80, 81}, dupe2 = {90, 81};
        for (uint32_t b = 45; b < 75; b++)
            ghost.push_back(b);
        for (uint32_t b = 10; b < 45; b++)
            live.push_back(b);
        std::vector<uint8_t> accOld = pattern(1976, 1), accNew = pattern(1976, 2), good = pattern(200, 3), dupe = pattern(50, 4);
        writeRaw(m, bs, ghost, "ACC_SFTM_01", 100, accOld); // older version, block 3 since reused by GOOD_SAVE
        writeRaw(m, bs, {2, 3, 4, 5}, "GOOD_SAVE", 300, good);
        writeRaw(m, bs, live, "ACC_SFTM_01", 200, accNew);
        writeRaw(m, bs, dupe1, "DUPE", 400, dupe);
        writeRaw(m, bs, dupe2, "DUPE", 400, dupe);
        writeRaw(m, bs, {100, 101}, "BROKEN2", 500, pattern(50, 5));
        writeRaw(m, bs, {110, 111}, "BROKEN2", 600, pattern(50, 6));
        writeRaw(m, bs, {120, 121}, "TWO_VERS", 100, pattern(50, 7)); // current save, older date after a clock reset
        writeRaw(m, bs, {130, 131}, "TWO_VERS", 900, pattern(50, 8)); // old version whose in-use bit came back
        m.bytes[100 * bs + 4 + 31] = 2; // their block lists now point at other saves' first blocks
        m.bytes[110 * bs + 4 + 31] = 10;

        RawBackup raw(m, 512, bs);
        RawEntry e[8];
        static uint8_t buf[MaxTransferSize];

        assert(raw.find("GOOD_SAVE", e, 8) == 1 && e[0].intact() && e[0].info.size == 200 && e[0].info.blocks == 4);
        assert(raw.readData(e[0], buf, sizeof buf) && memcmp(buf, good.data(), good.size()) == 0);

        assert(raw.find("ACC_SFTM_01", e, 8) == 2 && e[0].block == 6 && e[1].block == 10);
        assert(e[0].chainOk && e[0].overwritten && !e[0].intact() && e[1].intact() && e[1].info.blocks == 35);
        assert(strcmp(e[0].sharedWith, "GOOD_SAVE") == 0 && e[0].sharedBlocks == 1 && e[0].sharedDate == 300);
        assert(e[1].needed == 35 && !e[1].chainError && !e[1].sharedWith[0]);
        DuplicatePlan plan = planDuplicates(raw, e, 2);
        assert(plan.verdict == DuplicateVerdict::OneIntact && plan.keep == 1);

        assert(raw.find("DUPE", e, 8) == 2 && e[0].intact() && e[0].sharesSameName && e[1].sharesSameName);
        plan = planDuplicates(raw, e, 2);
        assert(plan.verdict == DuplicateVerdict::Identical && plan.keep == 0);

        assert(raw.find("BROKEN2", e, 8) == 2 && !e[0].chainOk && !e[1].chainOk);
        assert(strcmp(e[0].chainError, "link to a save") == 0 && e[0].badLink == 2 && e[1].badLink == 10);
        assert(planDuplicates(raw, e, 2).verdict == DuplicateVerdict::NoneIntact);

        // repair: delete the damaged and redundant entries, keep the intact one
        RepairAction a[8];
        planRepair(raw, e, 2, a);
        assert(a[0] == RepairAction::Delete && a[1] == RepairAction::Delete);
        raw.find("ACC_SFTM_01", e, 8);
        planRepair(raw, e, 2, a);
        // the ghost looks reused only by its date, which a clock reset makes unreliable: kept, user decides
        assert(e[0].chainOk && e[0].overwritten && a[0] == RepairAction::Keep && a[1] == RepairAction::Recover);
        raw.find("DUPE", e, 8);
        planRepair(raw, e, 2, a);
        assert(a[0] == RepairAction::Keep && a[1] == RepairAction::Delete);
        raw.find("GOOD_SAVE", e, 8);
        planRepair(raw, e, 1, a);
        assert(a[0] == RepairAction::Keep);

        // recovery picks the intact version
        RawSaveRecovery recovery(raw);
        SaveInfo info;
        assert(recovery.recover("ACC_SFTM_01", info, buf, sizeof buf, false) && info.date == 200 && memcmp(buf, accNew.data(), 1976) == 0);
        assert(recovery.recover("ACC_SFTM_01", info, buf, sizeof buf, true)); // the BIOS reads the ghost first
        assert(!recovery.recover("BROKEN2", info, buf, sizeof buf, false) && !recovery.recover("MISSING", info, buf, sizeof buf, false));
        assert(!recovery.recover("GOOD_SAVE", info, buf, sizeof buf, true));   // the BIOS read is the intact entry
        assert(recovery.recover("GOOD_SAVE", info, buf, sizeof buf, false));   // the BIOS refused an intact entry
        assert(!recovery.recover("TWO_VERS", info, buf, sizeof buf, true));    // a good BIOS read beats a newer date

        // pairing listed saves with raw entries: position within the name, and date and size must agree
        raw.find("ACC_SFTM_01", e, 8);
        SaveInfo listed[3] = {save("ACC_SFTM_01", 1976), save("ACC_SFTM_01", 1976), save("ACC_SFTM_01", 1976)};
        listed[0].date = 100;
        listed[1].date = 200;
        assert(pairListed(listed, 0, e, 2) == 0 && pairListed(listed, 1, e, 2) == 1);
        listed[1].date = 999;
        assert(pairListed(listed, 1, e, 2) == -1); // disagreement: never another version
        assert(pairListed(listed, 2, e, 2) == -1); // listed more often than found

        // a copy the device refuses falls back to recovery; a move then keeps the original
        FakeStore internal(512, 64), cart(2048, 256);
        ScriptedPrompt prompt;
        bool all = false;
        put(internal, "ACC_SFTM_01", 1976, 0xEE);
        internal.unreadable.push_back("ACC_SFTM_01");
        TransferResult r = transferSave(internal, cart, internal.find("ACC_SFTM_01")->info, true, prompt, all, &recovery);
        assert(r.failed == TransferStep::None && r.recovered && internal.find("ACC_SFTM_01"));
        assert(cart.find("ACC_SFTM_01")->data == accNew && cart.find("ACC_SFTM_01")->info.date == 200);
        r = transferSave(internal, cart, internal.find("ACC_SFTM_01")->info, false, prompt, all);
        assert(r.failed == TransferStep::Read && r.code == StoreResult::Broken); // without recovery
        SaveInfo garbage = save("ACC_SFTM_01", 0xFFFFFF00);                     // a ghost's size can be anything
        assert(transferSave(internal, cart, garbage, false, prompt, all, &recovery).recovered);

        // the BIOS reads the ghost as "ok": the intact version is copied anyway, and a move keeps the source
        FakeStore readable(512, 64), cart2(2048, 256);
        put(readable, "ACC_SFTM_01", 1976, 0xEE);
        put(readable, "GOOD_SAVE", 200, 0x11);
        r = transferSave(readable, cart2, readable.find("ACC_SFTM_01")->info, true, prompt, all, &recovery);
        assert(r.failed == TransferStep::None && r.recovered && readable.find("ACC_SFTM_01"));
        assert(cart2.find("ACC_SFTM_01")->data == accNew);
        // a save with one intact entry is copied from the BIOS read, and a move deletes it
        r = transferSave(readable, cart2, readable.find("GOOD_SAVE")->info, true, prompt, all, &recovery);
        assert(r.failed == TransferStep::None && !r.recovered && !readable.find("GOOD_SAVE"));
        assert(cart2.find("GOOD_SAVE")->data == std::vector<uint8_t>(200, 0x11));

        // removing the ghost leaves the intact entry, and only clears the first byte of the ghost
        assert(raw.find("ACC_SFTM_01", e, 8) == 2);
        std::vector<uint8_t> before = m.bytes;
        raw.remove(e[0]);
        assert(m.bytes[6 * bs] == 0);
        m.bytes[6 * bs] = before[6 * bs];
        assert(m.bytes == before);
        raw.remove(e[0]);
        assert(raw.find("ACC_SFTM_01", e, 8) == 1 && e[0].block == 10 && e[0].intact());
    }

    puts("logic_test: OK");
    return 0;
}
