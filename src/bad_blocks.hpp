#pragma once
/**
 * @file bad_blocks.hpp
 * @brief Keeping games off blocks that failed the memory test.
 *
 * The backup format has no bad-block table, so bad blocks are reserved with placeholder saves named
 * "BAD_BLKnnnn" (nnnn = first bad block, comment "DO NOT DEL"): games never write over another save.
 */
#include "backup_store.hpp"
extern "C" {
#include "memtest.h"
}

/** @brief Name prefix of the placeholder saves. */
static const char PlaceholderPrefix[] = "BAD_BLK";

/**
 * @brief Whether a save is a bad-block placeholder.
 * @param save The save.
 * @return True when its name starts with PlaceholderPrefix ("BAD_BLK").
 */
bool isPlaceholder(const SaveInfo &save);

/** @brief Outcome of formatAndReserve(). */
struct FormatReport
{
    StoreResult format;       ///< Result of the format itself.
    StoreResult status;       ///< Device status after the format and the reservation.
    StoreStats stats;         ///< Capacity, valid when status is StoreResult::Ok.
    uint32_t reservedBlocks;  ///< Blocks covered by placeholders.
    int reservedSaves;        ///< Placeholders written.
    const char *reserveError; ///< Why the reservation failed; nullptr when it succeeded or nothing was bad.
};

/**
 * @brief Format a device, then reserve its bad cells with placeholders.
 *
 * A new save gets the lowest free blocks (measured in Mednafen). 1-block filler saves push each
 * placeholder to the good block just before a bad run, so its directory entry is on good memory and the
 * bad blocks only hold its data. The fillers are deleted afterwards.
 * @param store            The device.
 * @param deviceSize       Data bytes of the device, which sets the map's cell size.
 * @param[in,out] bad      Bad cells to reserve. With keepPlaceholders it is overwritten with the cells of
 *                         the placeholders found before the format.
 * @param keepPlaceholders Read the placeholders already on the device first and reserve the same blocks again.
 * @param fill             Data written into the placeholders. Its content doesn't matter, only its size:
 *                         the largest placeholder (32 bad cells) needs 32 cells plus one block.
 * @param fillSize         Bytes readable from fill.
 * @return What the format and the reservation did.
 */
FormatReport formatAndReserve(BackupStore &store, uint32_t deviceSize, mt_dev &bad, bool keepPlaceholders, const uint8_t *fill,
                              uint32_t fillSize);
