#pragma once
/**
 * @file screens.hpp
 * @brief The program's screens. The commander is the main one; the others are opened from it.
 */
#include "../device.hpp"

namespace Ui
{
    /**
     * @brief Run the save manager: two panels (internal | cartridge), Norton Commander style. Never returns.
     * @param devices Devices found by detectDevices().
     * @param count   Number of devices.
     * @param probe   What the cartridge slot reports, shown when no cartridge is recognised.
     */
    void runCommander(Device *devices, int count, const CartProbe &probe);

    /**
     * @brief Destructive memory test, then format and bad-block reservation.
     * @param dev The device; its size may have been chosen by the user.
     */
    void runCheck(Device &dev);

    /**
     * @brief Format a device, keeping its BAD_BLK placeholders.
     * @param dev The device.
     */
    void runFormat(Device &dev);

    /**
     * @brief Show what the hardware and the BIOS report for a device, and its reserved bad blocks.
     * @param dev The device.
     */
    void showDetails(const Device &dev);

    /**
     * @brief Compare the entries of each name listed more than once and remove all but one.
     *
     * RAM devices only (see rawWritable()). The user confirms each name.
     * @param dev The device.
     */
    void runDuplicateCleanup(Device &dev);

    /**
     * @brief Show how a save is stored: the BIOS read result, and for each entry with its name its block
     *        chain, what breaks it and which other save shares its blocks. Read-only.
     * @param dev  The device.
     * @param save The save, as the device lists it.
     */
    void inspectSave(Device &dev, const SaveInfo &save);

    /**
     * @brief Check every save on a device and list the corrupted ones. Read-only.
     *
     * Per entry: the BIOS read result, the raw block chain state, duplicate names; plus whether the blocks
     * the BIOS counts as used match the saves it lists. A opens inspectSave() on the selected entry.
     * @param dev The device.
     */
    void runDiagnose(Device &dev);
}
