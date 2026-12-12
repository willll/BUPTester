/**
 * @file memtest.h
 * @brief Memory test patterns and the bad-cell map (plain C, no Saturn dependency).
 *
 * The device is split into #MT_CELLS cells of equal size; a cell is bad when any of its bytes fails.
 * Every test is destructive: it overwrites the whole device.
 */
#ifndef MEMTEST_H
#define MEMTEST_H

#include <stdint.h>

/** @brief Number of map cells: always 32 x 16. */
#define MT_CELLS 512

/** @brief A device under test, its results and its progress. */
typedef struct mt_dev
{
    volatile uint8_t *base; /**< First data byte. */
    uint32_t size;          /**< Data bytes, a multiple of #MT_CELLS times a power of two. */
    uint32_t stride;        /**< Address step between data bytes (2 on the Saturn: odd bytes only). */
    uint32_t sector;        /**< Flash sector size in bytes, for mt_run_flash(); 0 for RAM. */
    uint32_t cell_size;     /**< Bytes per map cell: size / #MT_CELLS. */
    uint32_t errors;        /**< Failed reads. */
    uint32_t bad_cells;     /**< Number of cells set in bad. */
    uint8_t bad[MT_CELLS];  /**< Non-zero for each cell where a byte failed. */

    const char *name;       /**< Progress: name of the running pattern. */
    int step;               /**< Progress: steps done. */
    int steps;              /**< Progress: total steps of the test. */
    uint32_t pos;           /**< Progress: byte index being tested. */
    void (*tick)(struct mt_dev *d); /**< Progress callback, called regularly; may be NULL. */
} mt_dev;

/**
 * @brief Prepare a test: clear the results and compute the cell size.
 * @param d      Test state to initialise.
 * @param base   First data byte of the device.
 * @param size   Number of data bytes.
 * @param stride Address step between data bytes.
 * @param tick   Progress callback, or NULL.
 */
void mt_init(mt_dev *d, volatile uint8_t *base, uint32_t size, uint32_t stride, void (*tick)(mt_dev *));

/**
 * @brief Test a RAM device: address-in-address, March C- with 4 data backgrounds, pseudo-random.
 *
 * Destructive, with many writes per byte. Not for flash: use mt_run_flash().
 * @param d Test prepared with mt_init().
 */
void mt_run(mt_dev *d);

/**
 * @brief Test a flash device: 4 sector-programming passes, each followed by a read-back.
 *
 * Destructive. Each sector is rewritten only 4 times, because flash endurance is limited.
 * A sector that never finishes programming counts as bad.
 * @param d Test prepared with mt_init(), with d->sector set.
 */
void mt_run_flash(mt_dev *d);

/** @brief Data-polling reads before a flash sector is declared failed (programming needs about 10 ms). */
#define MT_FLASH_POLL_MAX 400000u

#if defined(__sh__)
/**
 * @brief Mask interrupts (SH-2 SR.IMASK), so a flash sector loads in one burst.
 * @return The previous status register, for mt_irq_restore().
 */
static inline uint32_t mt_irq_off(void)
{
    uint32_t sr;
    __asm__ volatile("stc sr,%0" : "=r"(sr));
    __asm__ volatile("ldc %0,sr" : : "r"(sr | 0xF0));
    return sr;
}
/**
 * @brief Restore the interrupt mask saved by mt_irq_off().
 * @param sr Value returned by mt_irq_off().
 */
static inline void mt_irq_restore(uint32_t sr)
{
    __asm__ volatile("ldc %0,sr" : : "r"(sr));
}
#else
static inline uint32_t mt_irq_off(void) { return 0; }
static inline void mt_irq_restore(uint32_t sr) { (void)sr; }
#endif

#endif
