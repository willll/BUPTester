#include <srl.hpp>

extern "C" {
#include <sega_bup.h>
#include "memtest.h"
}

using namespace SRL::Types;
using namespace SRL::Input;

// Text colours. SRL::Debug::Print draws with SRL's ASCII font, which takes its colour from CRAM 16-colour
// palette 0..7 picked by ASCII::SetPalette (Debug::PrintColorSet only affects SGL's slPrint, unused here).
// Palette 0 is SRL's white; we fill 1..4.
enum : uint8_t { White = 0, Red = 1, Green = 2, Yellow = 3, Grey = 4 };

static void initTextColors()
{
    const HighColor colors[] = {HighColor(255, 80, 80), HighColor(80, 230, 80), HighColor(255, 230, 60), HighColor(140, 140, 140)};
    for (uint16_t i = 0; i < 4; i++)
    {
        HighColor data[16];
        for (int c = 0; c < 16; c++)
            data[c] = c ? colors[i] : HighColor::Colors::Black; // index 0 is transparent
        SRL::CRAM::SetBankUsedState(i + 1, SRL::CRAM::TextureColorMode::Paletted16, true);
        SRL::CRAM::Palette(SRL::CRAM::TextureColorMode::Paletted16, i + 1).Load(data, 16);
    }
}

static void setColor(uint8_t color)
{
    SRL::ASCII::SetPalette(color);
}

struct Device
{
    const char *name;
    volatile uint8_t *base; // cache-through, first odd (data) byte
    uint32_t size;
    uint32_t bupDevice;     // BUP device number: 0 internal, 1 cartridge
    bool sizeUnknown;       // unknown cart ID: the user picks the size
    uint16_t flashSector;   // flash chip sector size in bytes, 0 for RAM
};

static Device devices[2];
static int deviceCount;
static Digital pad(0);
static uint32_t drawnBadCells;

static const uint8_t MapX = 6, MapY = 6;

// BUP library (16 KB) and work area (8 KB) live in our RAM; the BIOS copies the library there.
static uint32_t bupLib[4096];
static uint32_t bupWork[2048];
static BupConfig bupConfig[3];

// What the slot and the BIOS report, shown on the menu to diagnose undetected cartridges
static uint8_t cartId, flashChip;
static int32_t cartBupStat;

static void waitFrame();

// Atmel flash product ID, read with the same command sequence as the BIOS BUP library:
// AA -> 5555, 55 -> 2AAA, 90 -> 5555 (chip addresses; data byte k is at bus offset 2k+1), exit with F0.
// Returns the device code (0x5B AT29C040, 0xA4 AT29C040A) or 0 if the maker is not Atmel (0x1F).
static uint8_t readFlashChipId(volatile uint8_t *f)
{
    uint32_t sr = mt_irq_off();
    f[2 * 0x5555] = 0xAA;
    f[2 * 0x2AAA] = 0x55;
    f[2 * 0x5555] = 0x90;
    mt_irq_restore(sr);
    waitFrame(); // >= 10 ms for the chip to enter ID mode
    uint8_t maker = f[0], device = f[2];
    sr = mt_irq_off();
    f[2 * 0x5555] = 0xAA;
    f[2 * 0x2AAA] = 0x55;
    f[2 * 0x5555] = 0xF0;
    mt_irq_restore(sr);
    waitFrame();
    return maker == 0x1F ? device : 0;
}

static void detectDevices()
{
    BupStat stat;
    BUP_Init(bupLib, bupWork, bupConfig);
    cartBupStat = BUP_Stat(1, 0, &stat);

    devices[0] = {"Internal ", (volatile uint8_t *)0x20180001, 32 * 1024, 0, false, 0};
    deviceCount = 1;

    // Cartridge ID byte, decoded like the BIOS BUP library: 0x21..0x24 = 4/8/16/32 Mbit backup SRAM;
    // 0x01 = 4 Mbit flash (real Sega Power Memory 670-5847: Atmel AT29C040A, 256-byte sectors).
    volatile uint8_t *cart = (volatile uint8_t *)0x24000001;
    uint8_t id = cartId = *(volatile uint8_t *)0x24FFFFFF;
    if (id >= 0x21 && id <= 0x24)
        devices[deviceCount++] = {"Cartridge", cart, (512 * 1024u) << (id - 0x21), 1, false, 0};
    else if (id == 0x01)
    {
        flashChip = readFlashChipId(cart);
        if (flashChip == 0x5B || flashChip == 0xA4)
            devices[deviceCount++] = {"Cartridge", cart, 512 * 1024, 1, false, (uint16_t)(flashChip == 0x5B ? 512 : 256)};
    }
    else if (bupConfig[1].unit_id == BUP_CURTRIDGE)
        devices[deviceCount++] = {"Cartridge", cart, 512 * 1024, 1, true, 0}; // BIOS sees a cart with an unknown ID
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

static bool confirmErase(const Device &dev)
{
    clearBody();
    setColor(Red);
    SRL::Debug::Print(1, 6, "WARNING");
    setColor(White);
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

static const char *bupStatusText(int32_t st)
{
    switch (st)
    {
    case 0: return "formatted";
    case BUP_NON: return "not connected";
    case BUP_UNFORMAT: return "unformatted";
    case BUP_WRITE_PROTECT: return "write protected";
    case BUP_BROKEN: return "broken";
    default: return "error";
    }
}

// Details of one device, from what the hardware and the BIOS report now. Failed blocks come from the
// BAD_BLK placeholder saves left by an earlier run (the only record that survives power-off).
static void showDetails(const Device &dev)
{
    static BupDir dir[10];
    BupStat stat;
    char line[45];

    clearBody();
    SRL::Debug::Print(1, 3, "%s details", dev.name);
    const char *type = dev.bupDevice == 0  ? "internal SRAM"
                       : dev.flashSector  ? (flashChip == 0x5B ? "flash Atmel AT29C040" : "flash Atmel AT29C040A")
                       : dev.sizeUnknown  ? "unknown cartridge ID"
                                          : "SRAM cartridge";
    SRL::Debug::Print(2, 5, "Type    %s", type);
    snprintf(line, sizeof line, "Size    %u KB%s", (unsigned)(dev.size / 1024), dev.sizeUnknown ? " (chosen on menu)" : "");
    SRL::Debug::Print(2, 6, line);
    uint8_t y = 7;
    if (dev.bupDevice == 1)
    {
        snprintf(line, sizeof line, "Cart ID 0x%02X", cartId);
        SRL::Debug::Print(2, y++, line);
    }
    if (dev.flashSector)
        SRL::Debug::Print(2, y++, "Sector  %u bytes", (uint32_t)dev.flashSector);

    int32_t st = BUP_Stat(dev.bupDevice, 0, &stat);
    SRL::Debug::Print(2, ++y, "Format  %s", bupStatusText(st));
    y++;
    if (st == 0)
    {
        snprintf(line, sizeof line, "Blocks  %u free of %u, %u bytes each", (unsigned)stat.freeblock, (unsigned)stat.totalblock,
                 (unsigned)stat.blocksize);
        SRL::Debug::Print(2, y++, line);
        int32_t saves = BUP_Dir(dev.bupDevice, (uint8_t *)"", 10, dir); // negative: more saves than table entries
        int32_t bad = BUP_Dir(dev.bupDevice, (uint8_t *)"BAD_BLK", 10, dir);
        saves = saves < 0 ? -saves : saves;
        bad = bad < 0 ? -bad : bad;
        SRL::Debug::Print(2, y++, "Saves   %d (%d game, %d BAD_BLK)", saves, saves - bad, bad);
        y++;
        if (bad == 0)
        {
            setColor(Green);
            SRL::Debug::Print(2, y++, "No failed blocks reserved");
        }
        else
        {
            uint32_t blocks = 0;
            int shown = bad < 10 ? bad : 10;
            for (int i = 0; i < shown; i++)
                blocks += dir[i].blocksize;
            setColor(Red);
            SRL::Debug::Print(2, y++, "Failed blocks reserved: %u blocks", blocks);
            for (int i = 0; i < shown; i++)
            {
                // BAD_BLKnnnn: nnnn = first failed block; the save also holds the good block before it
                snprintf(line, sizeof line, "  from block %.4s, %u blocks", (const char *)dir[i].filename + 7, (unsigned)dir[i].blocksize);
                SRL::Debug::Print(2, y++, line);
            }
            if (bad > shown)
                SRL::Debug::Print(2, y++, "  ... and %d more", bad - shown);
        }
        setColor(White);
    }
    setColor(Grey);
    SRL::Debug::Print(1, 28, "B = back");
    setColor(White);
    do
        waitFrame();
    while (!pad.WasPressed(Digital::Button::B));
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
            setColor(i == sel ? Yellow : White);
            char line[45];
            snprintf(line, sizeof line, "%c %s %5u KB%s", i == sel ? '>' : ' ', devices[i].name, (unsigned)(devices[i].size / 1024),
                     devices[i].sizeUnknown ? " ? (Left/Right)" : devices[i].flashSector ? " flash         " : "               ");
            SRL::Debug::Print(2, 6 + 2 * i, line);
        }
        setColor(Grey);
        SRL::Debug::Print(1, 25, "X = details of the selected device");
        if (deviceCount == 1)
            SRL::Debug::Print(4, 8, "(no backup cartridge detected)");
        SRL::Debug::Print(1, 27, "Cart ID 0x%x chip %x BIOS unit %d stat %d", cartId, flashChip, bupConfig[1].unit_id, cartBupStat);
        setColor(White);


        waitFrame();
        if (pad.WasPressed(Digital::Button::Up) && sel > 0)
            sel--;
        if (pad.WasPressed(Digital::Button::Down) && sel < deviceCount - 1)
            sel++;
        Device &dev = devices[sel];
        if (dev.sizeUnknown && pad.WasPressed(Digital::Button::Left) && dev.size > 512 * 1024)
            dev.size /= 2;
        if (dev.sizeUnknown && pad.WasPressed(Digital::Button::Right) && dev.size < 4 * 1024 * 1024)
            dev.size *= 2;
        if (pad.WasPressed(Digital::Button::X))
        {
            showDetails(dev);
            clearBody();
            SRL::Debug::Print(1, 4, "Select device (Up/Down, START):");
        }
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

// Write a save of exactly `blocks` blocks (zero data). Capacity of an n-block file, measured in Mednafen:
// n * (blockSize - 6) - 30 bytes (30-byte directory entry; per block a 4-byte tag and a 2-byte list entry).
static int32_t writeBlocks(uint32_t device, const char *name, uint32_t blocks, uint32_t blockSize)
{
    static uint8_t zero[16384];
    BupDir dir = {};
    for (int i = 0; name[i] && i < 11; i++)
        dir.filename[i] = name[i];
    const char *comment = "DO NOT DEL";
    for (int i = 0; comment[i]; i++)
        dir.comment[i] = comment[i];
    dir.language = BUP_ENGLISH;
    dir.datasize = blocks * (blockSize - 6) - 30;
    if (dir.datasize > sizeof zero)
        return -1;
    return BUP_Write(device, &dir, zero, 0);
}

// The backup format has no bad-block table, so bad blocks are reserved with placeholder saves.
// BUP gives a new file the lowest free blocks in ascending order (checked in Mednafen): 1-block filler
// files push the next file to the good block just before a bad run, the placeholder "BAD_BLKnnnn" starts
// there (its directory entry stays on good flash) and covers the run with data only. Fillers are then
// deleted. Returns an error message, or nullptr with *blocks reserved in *files placeholders.
static const char *reserveBadBlocks(const Device &dev, const mt_dev &t, const BupStat &st, uint32_t *blocks, int *files)
{
    const uint32_t bs = st.blocksize, header = st.totalblock - st.freeblock; // format keeps the lowest blocks
    uint32_t next = header, fillers = 0;
    const char *err = nullptr;
    char name[12];

    *blocks = 0;
    *files = 0;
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
        {
            err = "Format header is in a bad block";
            break;
        }
        if (b < next)
            continue; // already covered by the previous placeholder
        uint32_t first = a > next ? a - 1 : next; // a good block before the run when there is one
        for (; next < first && !err; next++, fillers++)
        {
            snprintf(name, sizeof name, "FILL%05u", (unsigned)fillers);
            if (writeBlocks(dev.bupDevice, name, 1, bs) != 0)
                err = "Filler save write failed";
        }
        if (err)
            break;
        snprintf(name, sizeof name, "BAD_BLK%04u", (unsigned)a);
        if (writeBlocks(dev.bupDevice, name, b - first + 1, bs) != 0)
        {
            err = "Placeholder save write failed";
            break;
        }
        *blocks += b - first + 1;
        (*files)++;
        next = b + 1;
    }
    for (uint32_t i = 0; i < fillers; i++)
    {
        snprintf(name, sizeof name, "FILL%05u", (unsigned)i);
        BUP_Delete(dev.bupDevice, (uint8_t *)name);
    }
    BupStat after;
    if (!err && (BUP_Stat(dev.bupDevice, 0, &after) != 0 || after.freeblock != st.freeblock - *blocks))
        err = "Free block count mismatch after reserving";
    return err;
}

static void formatDevice(const Device &dev, const mt_dev &t)
{
    BupStat stat;

    SRL::Debug::PrintClearLine(25);
    SRL::Debug::Print(1, 25, "Formatting %s...", dev.name);
    waitFrame();

    BUP_Init(bupLib, bupWork, bupConfig); // re-init: the raw test bypassed BUP and changed the device
    int32_t fmt = BUP_Format(dev.bupDevice);
    int32_t st = BUP_Stat(dev.bupDevice, 0, &stat);

    SRL::Debug::PrintClearLine(25);
    setColor(fmt == 0 && st == 0 ? Green : Red);
    SRL::Debug::Print(1, 25, "Format %s (code %d)", fmt == 0 ? "OK" : "FAILED", fmt);
    setColor(White);
    if (fmt == 0 && st == 0 && t.bad_cells)
    {
        SRL::Debug::Print(1, 27, "Reserving bad blocks...");
        waitFrame();
        uint32_t blocks;
        int files;
        const char *err = reserveBadBlocks(dev, t, stat, &blocks, &files);
        SRL::Debug::PrintClearLine(27);
        setColor(err ? Red : Yellow);
        if (err)
            SRL::Debug::Print(1, 27, err);
        else
            SRL::Debug::Print(1, 27, "Reserved %u blocks in %d BAD_BLK saves", blocks, files);
        setColor(White);
        st = BUP_Stat(dev.bupDevice, 0, &stat);
    }
    if (st == 0)
        SRL::Debug::Print(1, 26, "Free %u/%u blocks of %u bytes", stat.freeblock, stat.totalblock, stat.blocksize);
    else
        SRL::Debug::Print(1, 26, "BUP_Stat failed (code %d)", st);
}

int main()
{
    SRL::Core::Initialize(HighColor::Colors::Black);
    initTextColors();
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
        SRL::Debug::Print(1, 25, "START = format %s", dev.name);
        waitStart();
        formatDevice(dev, test);

        SRL::Debug::Print(1, 28, "START = back to menu");
        waitStart();
    }
    return 0;
}
