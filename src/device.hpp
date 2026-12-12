#pragma once
/**
 * @file device.hpp
 * @brief The backup memories present: where their bytes are, and how to reach their saves.
 */
#include "backup_store.hpp"
#include "raw_backup.hpp"

/** @brief One backup memory: internal or cartridge. */
struct Device
{
    const char *name;       ///< Display name, 9 characters.
    BackupStore *store;     ///< Its saves, through the BIOS.
    RawMemory *raw;         ///< The same bytes, bypassing the BIOS.
    volatile uint8_t *base; ///< Cache-through address of the first odd (data) byte, for the memory test.
    uint32_t size;          ///< Data bytes.
    bool cartridge;         ///< False for the internal memory.
    bool sizeUnknown;       ///< Unknown cartridge ID: the user picks the size.
    uint8_t cartId;         ///< Cartridge ID byte, 0 for the internal memory.
    uint8_t flashChip;      ///< Atmel device code: 0x5B AT29C040, 0xA4 AT29C040A; 0 for RAM.
    uint16_t flashSector;   ///< Flash sector size in bytes, 0 for RAM.
};

/** @brief What the cartridge slot and the BIOS report, shown when no cartridge is recognised. */
struct CartProbe
{
    uint8_t id;             ///< Cartridge ID byte.
    uint8_t flashChip;      ///< Atmel device code read for ID 0x01, else 0.
    StoreResult biosStatus; ///< The BIOS's status for the cartridge device.
};

/**
 * @brief Find the backup memories.
 *
 * Decodes the cartridge ID byte like the BIOS backup library: 0x21..0x24 are 4 to 32 Mbit SRAM, 0x01 is
 * 4 Mbit flash (Sega Power Memory: Atmel AT29C040A, 256-byte sectors), whose chip is identified with the
 * Atmel product-ID commands. A cartridge the BIOS sees with any other ID is listed with sizeUnknown.
 * @param[out] out       The internal memory, then the cartridge if one is recognised.
 * @param internal       Store for the internal memory.
 * @param cartridge      Store for the cartridge.
 * @param[out] probe     What the slot and the BIOS report.
 * @return Number of devices: 1 or 2.
 */
int detectDevices(Device out[2], BackupStore &internal, BackupStore &cartridge, CartProbe &probe);

/**
 * @brief Describe a device's type.
 * @param dev The device.
 * @return For example "internal SRAM" or "flash Atmel AT29C040A".
 */
const char *deviceType(const Device &dev);

/**
 * @brief Whether raw edits (RawBackup::remove()) are possible.
 *
 * They change single bytes in place; flash can only be rewritten a whole sector at a time.
 * @param dev The device.
 * @return False for flash cartridges.
 */
inline bool rawWritable(const Device &dev)
{
    return dev.flashSector == 0;
}
