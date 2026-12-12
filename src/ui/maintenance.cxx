/**
 * @file maintenance.cxx
 * @brief Check (memory test) and format screens; both end with the same format and bad-block report.
 */
#include "screens.hpp"
#include "text.hpp"
#include "../bad_blocks.hpp"

namespace Ui
{
    static const uint8_t MapX = 6, MapY = 6;
    static uint32_t drawnBadCells;
    static mt_dev test;
    // Placeholder data: its content doesn't matter, so the 512 KB BIOS ROM (cache-through address) serves as a
    // source larger than any placeholder (32 cells of 8 KB on a 32 Mbit cartridge) without a buffer.
    static const uint8_t *const BiosRom = (const uint8_t *)0x20000000;
    static const uint32_t BiosRomSize = 512 * 1024;

    static void drawMap(const mt_dev *d, bool done)
    {
        for (uint32_t c = 0; c < MT_CELLS; c++)
        {
            bool bad = d->bad[c];
            setColor(bad ? Red : done ? Green : Grey);
            SRL::Debug::Print(MapX + c % 32, MapY + c / 32, bad ? "X" : done ? "o" : ".");
        }
        setColor(White);
        drawnBadCells = d->bad_cells;
    }

    static void tick(mt_dev *d)
    {
        // SRL's Print has no field widths or %%, so format with snprintf
        char line[45];
        snprintf(line, sizeof line, "%s step %2d/%d  %3d%%", d->name, d->step, d->steps, (int)((uint64_t)d->pos * 100 / d->size));
        SRL::Debug::Print(1, 3, line);
        SRL::Debug::Print(1, 4, "Errors: %u  bad cells: %u   ", d->errors, d->bad_cells);
        if (d->bad_cells != drawnBadCells)
            drawMap(d, false);
        waitFrame();
    }

    static void formatAndReport(Device &dev, bool keepPlaceholders)
    {
        SRL::Debug::PrintClearLine(24);
        SRL::Debug::Print(1, 24, "Formatting %s...", dev.name);
        waitFrame();
        FormatReport r = formatAndReserve(*dev.store, dev.size, test, keepPlaceholders, BiosRom, BiosRomSize);

        SRL::Debug::PrintClearLine(24);
        setColor(r.format == StoreResult::Ok && r.status == StoreResult::Ok ? Green : Red);
        SRL::Debug::Print(1, 24, "Format %s (code %d)", r.format == StoreResult::Ok ? "OK" : "FAILED", (int)r.format);
        setColor(White);
        if (r.status == StoreResult::Ok)
            SRL::Debug::Print(1, 25, "Free %u/%u blocks of %u bytes", r.stats.freeBlocks, r.stats.totalBlocks, r.stats.blockSize);
        else
            SRL::Debug::Print(1, 25, "Device status: %s (code %d)", statusText(r.status), (int)r.status);
        if (r.reserveError || r.reservedSaves)
        {
            setColor(r.reserveError ? Red : Yellow);
            if (r.reserveError)
                SRL::Debug::Print(1, 26, r.reserveError);
            else
                SRL::Debug::Print(1, 26, "Reserved %u blocks in %d BAD_BLK saves", r.reservedBlocks, r.reservedSaves);
            setColor(White);
        }
        SRL::Debug::Print(1, 27, "START = back");
        waitFor(Button::START);
    }

    void runCheck(Device &dev)
    {
        SRL::Debug::PrintClearScreen();
        SRL::Debug::Print(1, 1, "Memory test");
        if (!confirmErase(dev.name, "start the test"))
            return;
        clearBody();
        mt_init(&test, dev.base, dev.size, 2, tick);
        test.sector = dev.flashSector;
        SRL::Debug::Print(1, 23, "%s  one cell = %u bytes", dev.name, test.cell_size);
        drawMap(&test, false);
        if (dev.flashSector)
            mt_run_flash(&test);
        else
            mt_run(&test);
        tick(&test);
        drawMap(&test, true);

        bool pass = test.errors == 0;
        setColor(pass ? Green : Red);
        SRL::Debug::Print(1, 3, pass ? "PASS                              " : "FAIL                              ");
        setColor(White);
        SRL::Debug::Print(1, 24, "START = format %s", dev.name);
        waitFor(Button::START);
        formatAndReport(dev, false);
    }

    void runFormat(Device &dev)
    {
        SRL::Debug::PrintClearScreen();
        SRL::Debug::Print(1, 1, "Format");
        if (!confirmErase(dev.name, "format (BAD_BLK kept)"))
            return;
        clearBody();
        formatAndReport(dev, true);
    }
}
