#ifndef MEMTEST_H
#define MEMTEST_H

#include <stdint.h>

#define MT_CELLS 512 /* map is always 32 x 16 cells */

typedef struct mt_dev
{
    volatile uint8_t *base; /* first data byte */
    uint32_t size;          /* data bytes, multiple of MT_CELLS * power of two */
    uint32_t stride;        /* address step between data bytes (2 on Saturn: odd bytes only) */
    uint32_t sector;        /* flash sector size in bytes (mt_run_flash), 0 for RAM */
    uint32_t cell_size;
    uint32_t errors;        /* failed reads */
    uint32_t bad_cells;
    uint8_t bad[MT_CELLS];

    /* progress, read by tick */
    const char *name;
    int step, steps;
    uint32_t pos; /* byte index being tested */
    void (*tick)(struct mt_dev *d);
} mt_dev;

void mt_init(mt_dev *d, volatile uint8_t *base, uint32_t size, uint32_t stride, void (*tick)(mt_dev *));

/* Destructive: overwrites the whole device. RAM: March C- and friends, many writes per byte. */
void mt_run(mt_dev *d);

/* Destructive, for flash devices (set d->sector first): 4 sector-programming passes + verifies,
   so each sector is rewritten only 4 times (flash endurance is limited). */
void mt_run_flash(mt_dev *d);

#define MT_FLASH_POLL_MAX 400000u /* data-polling reads before a sector is declared failed (~10 ms needed) */

/* Mask interrupts so a sector loads in one burst (SH-2 SR.IMASK); no-op on the host. */
#if defined(__sh__)
static inline uint32_t mt_irq_off(void)
{
    uint32_t sr;
    __asm__ volatile("stc sr,%0" : "=r"(sr));
    __asm__ volatile("ldc %0,sr" : : "r"(sr | 0xF0));
    return sr;
}
static inline void mt_irq_restore(uint32_t sr)
{
    __asm__ volatile("ldc %0,sr" : : "r"(sr));
}
#else
static inline uint32_t mt_irq_off(void) { return 0; }
static inline void mt_irq_restore(uint32_t sr) { (void)sr; }
#endif

#endif
