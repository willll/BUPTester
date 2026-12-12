/**
 * @file memtest.c
 * @brief Memory test patterns: address-in-address, March C-, pseudo-random, and the flash sector test.
 */
#include "memtest.h"

/* Host tests override these to inject faults. */
#ifndef MT_RD
/** @brief Read data byte i of the device. */
#define MT_RD(d, i) ((d)->base[(i) * (d)->stride])
/** @brief Write data byte i of the device. */
#define MT_WR(d, i, v) ((d)->base[(i) * (d)->stride] = (v))
#endif

/** @brief Cells between two progress callbacks. */
#define TICK_CELLS 64

enum { SRC_BG, SRC_ADDR, SRC_RAND };

void mt_init(mt_dev *d, volatile uint8_t *base, uint32_t size, uint32_t stride, void (*tick)(mt_dev *))
{
    uint32_t i;
    d->base = base;
    d->size = size;
    d->stride = stride;
    d->sector = 0;
    d->cell_size = size / MT_CELLS;
    d->errors = 0;
    d->bad_cells = 0;
    for (i = 0; i < MT_CELLS; i++)
        d->bad[i] = 0;
    d->name = "";
    d->step = 0;
    d->steps = 0;
    d->pos = 0;
    d->tick = tick;
}

/** Value "0" of a data source at byte i; value "1" is its inverse. */
static uint8_t gen(int src, uint8_t bg, uint32_t i)
{
    uint32_t h;
    switch (src)
    {
    case SRC_ADDR:
        /* every address bit toggles a distinct data bit: catches stuck/shorted address lines and aliasing */
        return (uint8_t)(i ^ (i >> 8) ^ (i >> 16));
    case SRC_RAND:
        h = i * 2654435761u;
        h ^= h >> 15;
        h *= 0x2c1b3c6du;
        h ^= h >> 12;
        return (uint8_t)h;
    default:
        return bg;
    }
}

static void mark_bad(mt_dev *d, uint32_t i)
{
    uint32_t c = i / d->cell_size;
    d->errors++;
    if (!d->bad[c])
    {
        d->bad[c] = 1;
        d->bad_cells++;
    }
}

/** One march element: walk the device up or down, applying ops ("w0", "r0w1", ...) to each byte. */
static void sweep(mt_dev *d, int down, int src, uint8_t bg, const char *ops)
{
    uint32_t n, i, tick_mask = d->cell_size * TICK_CELLS - 1;
    const char *op;

    d->step++;
    for (n = 0; n < d->size; n++)
    {
        i = down ? d->size - 1 - n : n;
        if ((n & tick_mask) == 0 && d->tick)
        {
            d->pos = i;
            d->tick(d);
        }
        for (op = ops; op[0]; op += 2)
        {
            uint8_t v = gen(src, bg, i) ^ (op[1] == '1' ? 0xFF : 0x00);
            if (op[0] == 'w')
                MT_WR(d, i, v);
            else if ((uint8_t)MT_RD(d, i) != v)
                mark_bad(d, i);
        }
    }
}

/** write all, verify + write inverse, verify inverse */
static void fill_verify(mt_dev *d, const char *name, int src)
{
    d->name = name;
    sweep(d, 0, src, 0, "w0");
    sweep(d, 0, src, 0, "r0w1");
    sweep(d, 0, src, 0, "r1");
}

/** March C-: stuck-at, transition and coupling faults */
static void march_c(mt_dev *d, const char *name, uint8_t bg)
{
    d->name = name;
    sweep(d, 0, SRC_BG, bg, "w0");
    sweep(d, 0, SRC_BG, bg, "r0w1");
    sweep(d, 0, SRC_BG, bg, "r1w0");
    sweep(d, 1, SRC_BG, bg, "r0w1");
    sweep(d, 1, SRC_BG, bg, "r1w0");
    sweep(d, 0, SRC_BG, bg, "r0");
}

void mt_run(mt_dev *d)
{
    d->step = 0;
    d->steps = 3 + 4 * 6 + 3;
    fill_verify(d, "Address  ", SRC_ADDR);
    /* backgrounds and their inverses exercise every bit against its neighbours in the byte */
    march_c(d, "March 00 ", 0x00);
    march_c(d, "March 55 ", 0x55);
    march_c(d, "March 33 ", 0x33);
    march_c(d, "March 0F ", 0x0F);
    fill_verify(d, "Random   ", SRC_RAND);
}

/* Flash: program every sector with the pattern (inverted if inv). Each sector is loaded in one burst with
   interrupts masked, as the BIOS does: the chip starts programming once bytes stop arriving (byte load
   cycle < 150 us), and any byte of the sector not loaded becomes FF. Completion is detected by data
   polling: bit 7 of the last byte loaded reads inverted until programming is done. */
static void flash_program(mt_dev *d, int src, uint8_t inv)
{
    uint32_t s, i, t, last, tick_mask = d->cell_size * TICK_CELLS - 1;
    uint32_t sr;
    uint8_t v = 0;

    d->step++;
    for (s = 0; s < d->size; s += d->sector)
    {
        if ((s & tick_mask) == 0 && d->tick)
        {
            d->pos = s;
            d->tick(d);
        }
        sr = mt_irq_off();
        for (i = s; i < s + d->sector; i++)
        {
            v = gen(src, 0, i) ^ inv;
            MT_WR(d, i, v);
        }
        mt_irq_restore(sr);
        last = s + d->sector - 1;
        for (t = 0; t < MT_FLASH_POLL_MAX && (uint8_t)MT_RD(d, last) != v; t++)
            ;
        if (t == MT_FLASH_POLL_MAX)
            mark_bad(d, last); /* never finished: the sector cannot be programmed */
    }
}

void mt_run_flash(mt_dev *d)
{
    d->step = 0;
    d->steps = 4 * 2;
    d->name = "Address  ";
    flash_program(d, SRC_ADDR, 0x00);
    sweep(d, 0, SRC_ADDR, 0, "r0");
    flash_program(d, SRC_ADDR, 0xFF);
    sweep(d, 0, SRC_ADDR, 0, "r1");
    d->name = "Random   ";
    flash_program(d, SRC_RAND, 0x00);
    sweep(d, 0, SRC_RAND, 0, "r0");
    flash_program(d, SRC_RAND, 0xFF);
    sweep(d, 0, SRC_RAND, 0, "r1");
}
