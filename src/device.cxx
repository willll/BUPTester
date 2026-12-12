/**
 * @file device.cxx
 * @brief Detection of the internal memory and the cartridge.
 */
#include "device.hpp"
#include <srl.hpp>
extern "C" {
#include "memtest.h"
}

/// Atmel flash product ID, read with the same command sequence as the BIOS backup library:
/// AA -> 5555, 55 -> 2AAA, 90 -> 5555 (chip addresses; data byte k is at bus offset 2k+1), exit with F0.
/// Returns the device code, or 0 if the maker is not Atmel (0x1F).
static uint8_t readFlashChipId(volatile uint8_t *f)
{
    uint32_t sr = mt_irq_off();
    f[2 * 0x5555] = 0xAA;
    f[2 * 0x2AAA] = 0x55;
    f[2 * 0x5555] = 0x90;
    mt_irq_restore(sr);
    SRL::Core::Synchronize(); // >= 10 ms for the chip to enter ID mode
    uint8_t maker = f[0], device = f[2];
    sr = mt_irq_off();
    f[2 * 0x5555] = 0xAA;
    f[2 * 0x2AAA] = 0x55;
    f[2 * 0x5555] = 0xF0;
    mt_irq_restore(sr);
    SRL::Core::Synchronize();
    return maker == 0x1F ? device : 0;
}

/// Backup memory data bytes: every other bus byte from the first odd address.
class DeviceMemory final : public RawMemory
{
public:
    volatile uint8_t *base; ///< Cache-through address of the first data byte.
    uint8_t read(uint32_t offset) override { return base[2 * offset]; }
    void write(uint32_t offset, uint8_t value) override { base[2 * offset] = value; }
};

static DeviceMemory memories[2];

int detectDevices(Device out[2], BackupStore &internal, BackupStore &cartridge, CartProbe &probe)
{
    StoreStats stats;
    probe.biosStatus = cartridge.stats(stats);
    probe.flashChip = 0;
    memories[0].base = (volatile uint8_t *)0x20180001;
    out[0] = {"Internal ", &internal, &memories[0], memories[0].base, 32 * 1024, false, false, 0, 0, 0};

    // Cartridge ID byte, decoded like the BIOS backup library: 0x21..0x24 = 4/8/16/32 Mbit SRAM;
    // 0x01 = 4 Mbit flash (Sega Power Memory 670-5847: Atmel AT29C040A, 256-byte sectors).
    volatile uint8_t *base = memories[1].base = (volatile uint8_t *)0x24000001;
    uint8_t id = probe.id = *(volatile uint8_t *)0x24FFFFFF;
    Device cart = {"Cartridge", &cartridge, &memories[1], base, 512 * 1024, true, false, id, 0, 0};
    if (id >= 0x21 && id <= 0x24)
        cart.size = (512 * 1024u) << (id - 0x21);
    else if (id == 0x01)
    {
        cart.flashChip = probe.flashChip = readFlashChipId(base);
        if (cart.flashChip != 0x5B && cart.flashChip != 0xA4)
            return 1;
        cart.flashSector = cart.flashChip == 0x5B ? 512 : 256;
    }
    else if (probe.biosStatus != StoreResult::NotConnected)
        cart.sizeUnknown = true; // the BIOS sees a backup cartridge with an ID we don't know
    else
        return 1;
    out[1] = cart;
    return 2;
}

const char *deviceType(const Device &dev)
{
    if (!dev.cartridge)
        return "internal SRAM";
    if (dev.flashSector)
        return dev.flashChip == 0x5B ? "flash Atmel AT29C040" : "flash Atmel AT29C040A";
    return dev.sizeUnknown ? "unknown cartridge ID" : "SRAM cartridge";
}
