/**
 * @file main.cxx
 * @brief Composition root: the BIOS backup library backs both devices; everything else sees BackupStore.
 */
#include <srl.hpp>
#include "bios_backup_store.hpp"
#include "device.hpp"
#include "ui/screens.hpp"
#include "ui/text.hpp"

static BiosBackupStore internalStore(0);  ///< The internal memory, through the BIOS.
static BiosBackupStore cartridgeStore(1); ///< The cartridge, through the BIOS.
static Device devices[2];                 ///< Devices found at start.

/// Initialise SRL and the BIOS backup library, detect the devices and run the save manager.
/// @return Never returns: the save manager runs until power-off.
int main()
{
    SRL::Core::Initialize(SRL::Types::HighColor::Colors::Black, SRL::TV::Resolutions::Normal352x240); // 44 text columns
    Ui::initColors();
    BiosBackupStore::init();
    CartProbe probe;
    int count = detectDevices(devices, internalStore, cartridgeStore, probe);
    Ui::runCommander(devices, count, probe);
    return 0;
}
