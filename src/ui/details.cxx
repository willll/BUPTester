/**
 * @file details.cxx
 * @brief Device details: what the hardware and the BIOS report now. Failed blocks come from the BAD_BLK placeholders left by an earlier check (the only record that survives power-off).
 */
#include "screens.hpp"
#include "text.hpp"
#include "../bad_blocks.hpp"

namespace Ui
{
    void showDetails(const Device &dev)
    {
        static SaveInfo saves[10];
        StoreStats stats;
        char line[45];

        clearBody();
        SRL::Debug::Print(1, 3, "%s details", dev.name);
        SRL::Debug::Print(2, 5, "Type    %s", deviceType(dev));
        snprintf(line, sizeof line, "Size    %u KB%s", (unsigned)(dev.size / 1024), dev.sizeUnknown ? " (chosen on menu)" : "");
        SRL::Debug::Print(2, 6, line);
        uint8_t y = 7;
        if (dev.cartridge)
        {
            snprintf(line, sizeof line, "Cart ID 0x%02X", dev.cartId);
            SRL::Debug::Print(2, y++, line);
        }
        if (dev.flashSector)
            SRL::Debug::Print(2, y++, "Sector  %u bytes", (uint32_t)dev.flashSector);

        StoreResult status = dev.store->stats(stats);
        SRL::Debug::Print(2, ++y, "Format  %s", statusText(status));
        y++;
        if (status == StoreResult::Ok)
        {
            snprintf(line, sizeof line, "Blocks  %u free of %u, %u bytes each", (unsigned)stats.freeBlocks,
                     (unsigned)stats.totalBlocks, (unsigned)stats.blockSize);
            SRL::Debug::Print(2, y++, line);
            int total = dev.store->list("", saves, 10);
            int bad = dev.store->list(PlaceholderPrefix, saves, 10);
            SRL::Debug::Print(2, y++, "Saves   %d (%d game, %d BAD_BLK)", total, total - bad, bad);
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
                    blocks += saves[i].blocks;
                setColor(Red);
                SRL::Debug::Print(2, y++, "Failed blocks reserved: %u blocks", blocks);
                for (int i = 0; i < shown; i++)
                {
                    // BAD_BLKnnnn: nnnn = first failed block; the save also holds the good block before it
                    snprintf(line, sizeof line, "  from block %.4s, %u blocks", saves[i].name + 7, (unsigned)saves[i].blocks);
                    SRL::Debug::Print(2, y++, line);
                }
                if (bad > shown)
                    SRL::Debug::Print(2, y++, "  ... and %d more", bad - shown);
            }
            setColor(White);
        }
        setColor(Grey);
        SRL::Debug::Print(1, 27, "B = back");
        setColor(White);
        waitFor(Button::B);
    }
}
