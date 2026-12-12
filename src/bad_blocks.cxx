/**
 * @file bad_blocks.cxx
 * @brief Format and BAD_BLK placeholder reservation.
 */
#include "bad_blocks.hpp"
extern "C" {
#include <string.h> // SGL's string.h has no extern "C" of its own
}

/// prefix followed by n on `digits` digits, e.g. FILL00012 (no snprintf: SRL's C library lacks it).
static void numberedName(char *out, const char *prefix, uint32_t n, int digits)
{
    size_t len = strlen(prefix);
    memcpy(out, prefix, len);
    for (int i = digits - 1; i >= 0; i--, n /= 10)
        out[len + i] = (char)('0' + n % 10);
    out[len + digits] = 0;
}

bool isPlaceholder(const SaveInfo &save)
{
    return strncmp(save.name, PlaceholderPrefix, sizeof PlaceholderPrefix - 1) == 0;
}

/// Data source for placeholder saves: any memory, the content doesn't matter.
struct Fill
{
    const uint8_t *data; ///< Readable bytes.
    uint32_t size;       ///< How many.
};

/// Write a save of exactly `blocks` blocks. An n-block save holds n * (blockSize - 6) - 30 bytes
/// (measured in Mednafen: a 30-byte directory entry, then per block a 4-byte tag and a 2-byte list entry).
static StoreResult writeBlocks(BackupStore &store, const char *name, uint32_t blocks, uint32_t blockSize, const Fill &fill)
{
    SaveInfo save = {};
    strncpy(save.name, name, sizeof save.name - 1);
    memcpy(save.comment, "DO NOT DEL", 10);
    save.language = 1; // English
    save.size = blocks * (blockSize - 6) - 30;
    if (save.size > fill.size)
        return StoreResult::NoSpace;
    return store.write(save, fill.data, true);
}

/// A new save gets the lowest free blocks in ascending order (measured in Mednafen). 1-block filler saves
/// push the next save to the good block just before a bad run; the placeholder starts there, so its directory
/// entry is on good memory, and covers the run with data only. The fillers are deleted afterwards.
static const char *reserve(BackupStore &store, const mt_dev &t, const StoreStats &st, const Fill &fill, uint32_t *blocks, int *saves)
{
    const uint32_t bs = st.blockSize, header = st.totalBlocks - st.freeBlocks; // the format keeps the lowest blocks
    uint32_t next = header, fillers = 0;
    const char *err = nullptr;
    char name[12];

    if (t.bad_cells > 32)
        return "Too many bad cells to reserve";
    for (uint32_t c = 0; c < MT_CELLS && !err; c++)
    {
        if (!t.bad[c])
            continue;
        uint32_t a = c * t.cell_size / bs;
        while (c + 1 < MT_CELLS && t.bad[c + 1])
            c++; // merge consecutive bad cells into one run
        uint32_t b = ((c + 1) * t.cell_size - 1) / bs;
        if (a < header)
            err = "Format header is in a bad block";
        else if (b >= next) // else already covered by the previous placeholder
        {
            uint32_t first = a > next ? a - 1 : next; // a good block before the run when there is one
            for (; next < first && !err; next++, fillers++)
            {
                numberedName(name, "FILL", fillers, 5);
                if (writeBlocks(store, name, 1, bs, fill) != StoreResult::Ok)
                    err = "Filler save write failed";
            }
            numberedName(name, PlaceholderPrefix, a, 4);
            if (!err && writeBlocks(store, name, b - first + 1, bs, fill) != StoreResult::Ok)
                err = "Placeholder save write failed";
            if (!err)
            {
                *blocks += b - first + 1;
                (*saves)++;
                next = b + 1;
            }
        }
    }
    for (uint32_t i = 0; i < fillers; i++)
    {
        numberedName(name, "FILL", i, 5);
        store.remove(name);
    }
    StoreStats after;
    if (!err && (store.stats(after) != StoreResult::Ok || after.freeBlocks != st.freeBlocks - *blocks))
        err = "Free block count mismatch after reserving";
    return err;
}

/// Bad cells from placeholders read before a format. The placeholder starts on the good block before its
/// first bad block nnnn (or on nnnn when it is the first block after the format header) and ends on the
/// last bad block; see reserve().
static void cellsFromPlaceholders(const SaveInfo *keep, int n, uint32_t deviceSize, uint32_t header, uint32_t bs, mt_dev &t)
{
    memset(&t, 0, sizeof t);
    t.cell_size = deviceSize / MT_CELLS;
    for (int i = 0; i < n; i++)
    {
        uint32_t a = 0;
        for (int k = sizeof PlaceholderPrefix - 1; k < 11; k++)
            a = a * 10 + (keep[i].name[k] - '0');
        uint32_t first = a > header ? a - 1 : a, last = first + keep[i].blocks - 1;
        for (uint32_t c = a * bs / t.cell_size; c <= last * bs / t.cell_size && c < MT_CELLS; c++)
            if (!t.bad[c])
            {
                t.bad[c] = 1;
                t.bad_cells++;
            }
    }
}

FormatReport formatAndReserve(BackupStore &store, uint32_t deviceSize, mt_dev &bad, bool keepPlaceholders, const uint8_t *fill,
                              uint32_t fillSize)
{
    static SaveInfo kept[64];
    FormatReport r = {};
    StoreStats st;
    int nkept = 0;
    if (keepPlaceholders && store.stats(st) == StoreResult::Ok)
    {
        nkept = store.list(PlaceholderPrefix, kept, 64);
        nkept = nkept < 64 ? nkept : 64;
    }

    r.format = store.format();
    r.status = store.stats(r.stats);
    if (r.format != StoreResult::Ok || r.status != StoreResult::Ok)
        return r;
    if (keepPlaceholders)
        cellsFromPlaceholders(kept, nkept, deviceSize, r.stats.totalBlocks - r.stats.freeBlocks, r.stats.blockSize, bad);
    if (bad.bad_cells)
    {
        r.reserveError = reserve(store, bad, r.stats, Fill{fill, fillSize}, &r.reservedBlocks, &r.reservedSaves);
        r.status = store.stats(r.stats);
    }
    return r;
}
