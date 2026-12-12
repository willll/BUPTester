/* Native self-check of the pattern engine with injected faults. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

enum { F_NONE, F_STUCK, F_ALIAS, F_COUPLE };
static int fault;
static uint32_t victim, aggressor;
static uint8_t *mem;

static uint32_t map_addr(uint32_t a, uint32_t size)
{
    return fault == F_ALIAS ? a & (size / 2 - 1) : a; /* top address line dead: upper half mirrors lower */
}

#define MT_RD(d, i) (mem[map_addr((i), (d)->size) * (d)->stride] | ((fault == F_STUCK && (i) == victim) ? 0x08 : 0))
#define MT_WR(d, i, v) do { \
        mem[map_addr((i), (d)->size) * (d)->stride] = (v); \
        if (fault == F_COUPLE && (i) == aggressor) mem[victim * (d)->stride] ^= 0x01; \
    } while (0)

#include "../src/memtest.c"

static int ticks;
static void tick(mt_dev *d) { (void)d; ticks++; }

static mt_dev run(int f, uint32_t size, uint32_t stride)
{
    mt_dev d;
    fault = f;
    mem = malloc(size * stride);
    memset(mem, 0xA5, size * stride);
    ticks = 0;
    mt_init(&d, mem, size, stride, tick);
    mt_run(&d);
    assert(d.step == d.steps);
    free(mem);
    return d;
}

int main(void)
{
    const uint32_t size = 32 * 1024;
    mt_dev d;
    uint32_t c;

    d = run(F_NONE, size, 1);
    assert(d.errors == 0 && d.bad_cells == 0);
    assert(ticks == d.steps * (MT_CELLS / TICK_CELLS));
    d = run(F_NONE, 512 * 1024, 2);
    assert(d.errors == 0 && d.bad_cells == 0);

    victim = 1234;
    d = run(F_STUCK, size, 2);
    assert(d.bad_cells == 1 && d.bad[victim / d.cell_size]);

    victim = 20000;
    aggressor = 300; /* different cell than victim */
    d = run(F_COUPLE, size, 1);
    assert(d.bad_cells == 1 && d.bad[victim / d.cell_size]);

    d = run(F_ALIAS, size, 2);
    for (c = 0; c < MT_CELLS; c++)
        assert(d.bad[c]);

    /* flash path: sector programming + verify, clean and with a stuck bit */
    fault = F_NONE;
    mem = malloc(512 * 1024 * 2);
    mt_init(&d, mem, 512 * 1024, 2, tick);
    d.sector = 256;
    mt_run_flash(&d);
    assert(d.step == d.steps && d.errors == 0 && d.bad_cells == 0);
    free(mem);
    fault = F_STUCK;
    victim = 70000;
    mem = malloc(512 * 1024 * 2);
    mt_init(&d, mem, 512 * 1024, 2, tick);
    d.sector = 512;
    mt_run_flash(&d);
    assert(d.bad_cells == 1 && d.bad[victim / d.cell_size]);
    free(mem);

    puts("host_test: OK");
    return 0;
}
