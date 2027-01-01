#include "OpenBrewByWeightMachineIntegration.h"

namespace openbrewbyweight {
void interruptMachineIntegration() {}

bool initializeMachineIntegration() { return true; }
void publishMachineIntegrationConfig([[maybe_unused]] const PersistedSettings &settings,
                                     [[maybe_unused]] uint32_t configGeneration) {}
void publishMachineIntegrationPowerPermissions([[maybe_unused]] bool manual,
                                               [[maybe_unused]] bool doubleFlick) {}
bool machineIntegrationCanStandby() { return false; }
void requestMachineIntegrationStandby() {}
void publishMachineIntegrationRinse([[maybe_unused]] bool wanted) {}
MachineRinse machineIntegrationRinse() { return {}; }
void publishMachineIntegrationNetworkState([[maybe_unused]] bool staConnected,
                                           [[maybe_unused]] bool apActive,
                                           [[maybe_unused]] bool shotActive,
                                           [[maybe_unused]] bool scaleConnecting) {}
void serviceMachineIntegrationScaleLink([[maybe_unused]] uint32_t now,
                                        [[maybe_unused]] bool scaleLinkUp,
                                        [[maybe_unused]] uint32_t scaleDisconnectSequence,
                                        [[maybe_unused]] uint8_t scaleDisconnectReason,
                                        [[maybe_unused]] bool disconnectCommanded,
                                        [[maybe_unused]] bool machineBusy) {}
void noteMachineIntegrationActivity([[maybe_unused]] uint32_t now,
                                    [[maybe_unused]] HistoryType type,
                                    [[maybe_unused]] bool emptyShot) {}
void serviceMachineIntegrationMachinePower([[maybe_unused]] uint32_t now,
                                           [[maybe_unused]] bool scaleLinkUp,
                                           [[maybe_unused]] bool scaleSupportsPowerOff,
                                           [[maybe_unused]] bool machineBusy,
                                           [[maybe_unused]] bool standbyBlocked) {}
MachinePower machineIntegrationPowerState([[maybe_unused]] bool alreadyPolled) { return MachinePower::UNKNOWN; }
bool machineIntegrationConfirmedOn([[maybe_unused]] bool alreadyPolled) { return false; }
bool machineIntegrationReportsPower() { return false; }
uint32_t machineIntegrationStandbyUndelivered() { return 0; }
void requestMachineIntegrationPresetSettings([[maybe_unused]] PresetMachineSettings preset,
                                             [[maybe_unused]] uint32_t configGeneration) {}
uint16_t machineIntegrationShotTargetDeciC() { return 0; }
MachinePhysicalStartDisposition machineIntegrationPhysicalStart(MachineBackflushPermit *permit) {
  if (permit) *permit = {};
  return MachinePhysicalStartDisposition::NORMAL;
}
MachineBackflushSnapshot machineIntegrationBackflush([[maybe_unused]] bool consume) { return {}; }
void finishMachineIntegrationBackflush([[maybe_unused]] uint32_t attempt) {}

}  // namespace openbrewbyweight
