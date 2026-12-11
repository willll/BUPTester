#ifndef MEMTEST_H
#define MEMTEST_H

#include <stdint.h>

#define MT_CELLS 512 /* map is always 32 x 16 cells */

typedef struct mt_dev
{
    volatile uint8_t *base; /* first data byte */
    uint32_t size;          /* data bytes, multiple of MT_CELLS * power of two */
    uint32_t stride;        /* address step between data bytes (2 on Saturn: odd bytes only) */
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

/* Destructive: overwrites the whole device. */
void mt_run(mt_dev *d);

#endif
