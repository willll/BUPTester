#include <srl.hpp>

extern "C" {
#include <sega_bup.h>
#include "memtest.h"
}

using namespace SRL::Types;
using namespace SRL::Input;

// Print palette indices (SRL::VDP2::Initialize sets 0..6, we add grey as 7)
enum : uint8_t { White = 0, Red = 2, Green = 3, Yellow = 5, Grey = 7 };

struct Device
{
    const char *name;
    volatile uint8_t *base; // cache-through, first odd (data) byte
    uint32_t size;
    uint32_t bupDevice;     // BUP device number: 0 internal, 1 cartridge
};

static Device devices[2];
static int deviceCount;
static Digital pad(0);
static uint32_t drawnBadCells;

static const uint8_t MapX = 6, MapY = 6;

static void detectDevices()
{
    devices[0] = {"Internal ", (volatile uint8_t *)0x20180001, 32 * 1024, 0};
    deviceCount = 1;

    // Cartridge ID byte: 0x21..0x24 = 4/8/16/32 Mbit backup RAM
    uint8_t id = *(volatile uint8_t *)0x24FFFFFF;
    if (id >= 0x21 && id <= 0x24)
        devices[deviceCount++] = {"Cartridge", (volatile uint8_t *)0x24000001, (512 * 1024u) << (id - 0x21), 1};
}

static void waitFrame()
{
    SRL::Core::Synchronize();
}

static void clearBody()
{
    for (uint8_t y = 3; y < 30; y++)
        SRL::Debug::PrintClearLine(y);
}

static void drawMap(const mt_dev *d, bool done)
{
    for (uint32_t c = 0; c < MT_CELLS; c++)
    {
        bool bad = d->bad[c];
        SRL::Debug::PrintColorSet(bad ? Red : done ? Green : Grey);
        SRL::Debug::Print(MapX + c % 32, MapY + c / 32, bad ? "X" : done ? "o" : ".");
    }
    SRL::Debug::PrintColorSet(White);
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

static bool confirmErase(const Device &dev)
{
    clearBody();
    SRL::Debug::PrintColorSet(Red);
    SRL::Debug::Print(1, 6, "WARNING");
    SRL::Debug::PrintColorSet(White);
    SRL::Debug::Print(1, 8, "ALL SAVES ON %s WILL BE ERASED.", dev.name);
    SRL::Debug::Print(1, 10, "Hold A + C to start the test");
    SRL::Debug::Print(1, 11, "B to go back");
    while (true)
    {
        waitFrame();
        if (pad.IsHeld(Digital::Button::A) && pad.IsHeld(Digital::Button::C))
            return true;
        if (pad.WasPressed(Digital::Button::B))
            return false;
    }
}

static int selectDevice()
{
    int sel = 0;
    clearBody();
    SRL::Debug::Print(1, 4, "Select device (Up/Down, START):");
    while (true)
    {
        for (int i = 0; i < deviceCount; i++)
        {
            SRL::Debug::PrintColorSet(i == sel ? Yellow : White);
            char line[45];
            snprintf(line, sizeof line, "%c %s %5u KB", i == sel ? '>' : ' ', devices[i].name, (unsigned)(devices[i].size / 1024));
            SRL::Debug::Print(2, 6 + i, line);
        }
        SRL::Debug::PrintColorSet(White);
        if (deviceCount == 1)
            SRL::Debug::Print(2, 9, "(no backup cartridge detected)");

        waitFrame();
        if (pad.WasPressed(Digital::Button::Up) && sel > 0)
            sel--;
        if (pad.WasPressed(Digital::Button::Down) && sel < deviceCount - 1)
            sel++;
        if (pad.WasPressed(Digital::Button::START))
            return sel;
    }
}

static void waitStart()
{
    do
        waitFrame();
    while (!pad.WasPressed(Digital::Button::START));
}

static void formatDevice(const Device &dev, bool unreliable)
{
    // BUP library (16 KB) and work area (8 KB) live in our RAM; the BIOS copies the library there.
    static uint32_t bupLib[4096];
    static uint32_t bupWork[2048];
    BupConfig config[3];
    BupStat stat;

    SRL::Debug::PrintClearLine(25);
    SRL::Debug::Print(1, 25, "Formatting %s...", dev.name);
    waitFrame();

    BUP_Init(bupLib, bupWork, config);
    int32_t fmt = BUP_Format(dev.bupDevice);
    int32_t st = BUP_Stat(dev.bupDevice, 0, &stat);

    SRL::Debug::PrintClearLine(25);
    SRL::Debug::PrintColorSet(fmt == 0 && st == 0 ? Green : Red);
    SRL::Debug::Print(1, 25, "Format %s (code %d)", fmt == 0 ? "OK" : "FAILED", fmt);
    SRL::Debug::PrintColorSet(White);
    if (st == 0)
        SRL::Debug::Print(1, 26, "Free %u/%u blocks of %u bytes", stat.freeblock, stat.totalblock, stat.blocksize);
    else
        SRL::Debug::Print(1, 26, "BUP_Stat failed (code %d)", st);
    if (unreliable)
    {
        SRL::Debug::PrintColorSet(Red);
        SRL::Debug::Print(1, 27, "Device unreliable: saves may corrupt");
        SRL::Debug::PrintColorSet(White);
    }
}

int main()
{
    SRL::Core::Initialize(HighColor::Colors::Black);
    SRL::VDP2::SetPrintPaletteColor(Grey, HighColor(128, 128, 128));
    detectDevices();

    static mt_dev test;
    while (true)
    {
        SRL::Debug::PrintClearScreen();
        SRL::Debug::Print(1, 1, "Saturn backup memory tester");

        const Device &dev = devices[selectDevice()];
        if (!confirmErase(dev))
            continue;

        clearBody();
        mt_init(&test, dev.base, dev.size, 2, tick);
        SRL::Debug::Print(1, 23, "%s  one cell = %u bytes", dev.name, test.cell_size);
        drawMap(&test, false);
        mt_run(&test);
        tick(&test);
        drawMap(&test, true);

        bool pass = test.errors == 0;
        SRL::Debug::PrintColorSet(pass ? Green : Red);
        SRL::Debug::Print(1, 3, pass ? "PASS                              " : "FAIL                              ");
        SRL::Debug::PrintColorSet(White);
        SRL::Debug::Print(1, 25, "START = format %s", dev.name);
        waitStart();
        formatDevice(dev, !pass);

        SRL::Debug::Print(1, 28, "START = back to menu");
        waitStart();
    }
    return 0;
}
