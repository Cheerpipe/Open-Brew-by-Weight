#pragma once

#include <cstdint>
#include "../OpenBrewByWeightMachineTypes.h"
#include "OpenBrewByWeightMachineBackflush.h"
#include "OpenBrewByWeightPowerPolicy.h"

namespace openbrewbyweight {
// Callback-safe wakeup; admission itself is published by discovery.
#if defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
inline uint32_t hostMachineCloudInhibitCount = 0;
inline void interruptMachineIntegration() { ++hostMachineCloudInhibitCount; }
#else
void interruptMachineIntegration();
#endif

struct PersistedSettings;
enum class HistoryType : uint8_t;

enum class MachinePhysicalStartDisposition : uint8_t {
  NORMAL,
  WAKE_PASSTHROUGH,
  BACKFLUSH_CANDIDATE,
  BLOCKED_CLEANING
};

// A preset's machine settings: brew target, steam boiler on/off and level.
struct PresetMachineSettings {
  uint8_t presetId;
  uint16_t targetDeciC;
  bool steamEnabled;
  uint8_t steamLevel;
};

#if defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
inline bool initializeMachineIntegration() { return true; }
inline void publishMachineIntegrationConfig(const PersistedSettings &,
                                            uint32_t) {}
inline void publishMachineIntegrationNetworkState(bool, bool, bool,
                                                  bool = false) {}
inline bool hostMachineManualPower = false;
inline bool hostMachineDoubleFlickPower = false;
inline void publishMachineIntegrationPowerPermissions(bool manual, bool doubleFlick) {
  hostMachineManualPower = manual;
  hostMachineDoubleFlickPower = doubleFlick;
}
inline bool hostMachineCanStandby = false;
inline bool machineIntegrationCanStandby() { return hostMachineCanStandby; }
inline MachineRinse hostMachineRinse;
inline MachineRinse machineIntegrationRinse() { return hostMachineRinse; }
inline bool hostMachineRinseWanted = false;
inline void publishMachineIntegrationRinse(bool wanted) { hostMachineRinseWanted = wanted; }
inline uint32_t hostMachineStandbyRequestCount = 0;
inline uint32_t hostMachineActivityAtStandbyRequest = 0;
inline void serviceMachineIntegrationScaleLink(uint32_t, bool, uint32_t,
                                               uint8_t, bool, bool) {}
inline uint32_t hostMachineActivityCount = 0;
inline HistoryType hostMachineActivity{};
inline bool hostMachineEmptyShot = false;
inline void noteMachineIntegrationActivity(uint32_t, HistoryType type, bool emptyShot) {
  hostMachineEmptyShot = emptyShot;
  ++hostMachineActivityCount;
  hostMachineActivity = type;
}
inline void requestMachineIntegrationStandby() {
  ++hostMachineStandbyRequestCount;
  hostMachineActivityAtStandbyRequest = hostMachineActivityCount;
}
inline void serviceMachineIntegrationMachinePower(uint32_t, bool, bool, bool, bool) {}
inline MachinePower hostMachinePowerState = MachinePower::UNKNOWN;
inline MachinePower machineIntegrationPowerState(bool = false) { return hostMachinePowerState; }
inline bool hostMachineConfirmedOn = false;
inline bool machineIntegrationConfirmedOn(bool = false) { return hostMachineConfirmedOn; }
inline bool hostMachineReportsPower = false;
inline bool machineIntegrationReportsPower() { return hostMachineReportsPower; }
inline uint32_t hostMachineTemperatureRequestCount = 0;
inline uint8_t hostMachineTemperaturePresetId = 0;
inline uint32_t hostMachineTemperatureGeneration = 0;
inline uint16_t hostMachineTemperatureTargetDeciC = 0;
inline PresetMachineSettings hostMachineSettings{};
inline void requestMachineIntegrationPresetSettings(PresetMachineSettings preset,
                                                    uint32_t configGeneration) {
  hostMachineSettings = preset;
  ++hostMachineTemperatureRequestCount;
  hostMachineTemperaturePresetId = preset.presetId;
  hostMachineTemperatureGeneration = configGeneration;
  hostMachineTemperatureTargetDeciC = preset.targetDeciC;
}
inline uint16_t hostMachineShotTargetDeciC = 0;
inline uint16_t machineIntegrationShotTargetDeciC() {
  return hostMachineShotTargetDeciC;
}
inline MachinePhysicalStartDisposition
    hostMachinePhysicalStartDisposition =
        MachinePhysicalStartDisposition::NORMAL;
inline uint32_t hostMachinePhysicalStartCount = 0;
inline MachineBackflushObservations hostBackflushObservations;
inline bool hostBackflushReady = false;
inline MachineBackflushSnapshot machineIntegrationBackflush(bool consume = false) {
  auto result = consume ? hostBackflushObservations.take() : hostBackflushObservations.status();
  result.ready = hostBackflushReady;
  return result;
}
inline void finishMachineIntegrationBackflush(uint32_t attempt) {
  hostBackflushObservations.finish(attempt);
}
inline MachinePhysicalStartDisposition machineIntegrationPhysicalStart(
    MachineBackflushPermit *permit = nullptr) {
  ++hostMachinePhysicalStartCount;
  const auto admitted = hostBackflushObservations.start();
  if (permit) *permit = admitted;
  if (admitted.attempt) return MachinePhysicalStartDisposition::BACKFLUSH_CANDIDATE;
  if (hostBackflushObservations.status().busy())
    return MachinePhysicalStartDisposition::BLOCKED_CLEANING;
  return hostMachinePhysicalStartDisposition;
}
#else
bool initializeMachineIntegration();
void publishMachineIntegrationConfig(const PersistedSettings &settings,
                                     uint32_t configGeneration);
void publishMachineIntegrationNetworkState(bool staConnected, bool apActive,
                                           bool shotActive,
                                           bool scaleConnecting = false);
// From the live runtime settings: Admin → Machine control for manual power
// commands, and Quick rinse's double flick for its standby. Off makes the
// integration refuse that command and drop one still pending.
void publishMachineIntegrationPowerPermissions(bool manual, bool doubleFlick);
// Whether there is a machine to put in standby (an account is connected), and
// the standby a double flick asks for once its rinse has ended. Control task.
bool machineIntegrationCanStandby();
void requestMachineIntegrationStandby();
// Whether a flick is the machine's own rinse, which has the integration read
// that rinse now and each time the machine turns on; and the last one it read,
// UNKNOWN until then or when it cannot read it. Control task.
void publishMachineIntegrationRinse(bool wanted);
MachineRinse machineIntegrationRinse();
// Forwards one scale link observation per control loop so the machine
// integration can apply its own scale power-off policy. The stopper stays a
// coordinator and owns no machine logic. machineBusy: relay closed or a
// backflush in progress (the loop's own backflush observation).
// disconnectCommanded: the controller powered that link off itself.
void serviceMachineIntegrationScaleLink(uint32_t now, bool scaleLinkUp,
                                        uint32_t scaleDisconnectSequence,
                                        uint8_t scaleDisconnectReason,
                                        bool disconnectCommanded, bool machineBusy);
// Every activation-history entry as it is recorded (control task), for the
// machine's standby rules. emptyShot: a shot by its length that the scale
// proves empty.
void noteMachineIntegrationActivity(uint32_t now, HistoryType type, bool emptyShot);
// Forwards one machine power observation per control loop plus the scale
// link's ability to accept a power-off command; the integration decides
// whether the connected scale is switched off and publishes its discovery
// duty override, if any, and runs its standby rules, which wait while
// standbyBlocked: machineBusy or a guided cleaning, but not a machine cleaning
// left waiting for the paddle (MachineBackflushSnapshot::abandoned).
void serviceMachineIntegrationMachinePower(uint32_t now, bool scaleLinkUp,
                                           bool scaleSupportsPowerOff,
                                           bool machineBusy, bool standbyBlocked);
// The machine's assumed power state (confirmed state under any live
// optimistic overlay) for the control task's power policy; UNKNOWN when the
// integration cannot tell. Reads the cached status poll, never blocks.
// `alreadyPolled` reuses what serviceMachineIntegrationMachinePower() read in
// this same loop; anything before it, or outside the loop, reads afresh.
MachinePower machineIntegrationPowerState(bool alreadyPolled = false);
// True only for a current ON observation: never stale, optimistic or
// assumed. Control task only, like machineIntegrationPowerState().
bool machineIntegrationConfirmedOn(bool alreadyPolled = false);
// Whether the integration is set up to observe the machine's power at all
// (and so can ever confirm ON). Any task.
bool machineIntegrationReportsPower();
// A standby rule could not put the machine in standby: numbers the episode,
// 0 while there is none. Any task.
uint32_t machineIntegrationStandbyUndelivered();
void requestMachineIntegrationPresetSettings(PresetMachineSettings preset,
                                             uint32_t configGeneration);
// The integration's current coffee target in deci-Celsius for the shot
// record's snapshot, taken on the control task at the shot's end; 0 when no
// integration reports a valid target.
uint16_t machineIntegrationShotTargetDeciC();
MachinePhysicalStartDisposition machineIntegrationPhysicalStart(
    MachineBackflushPermit *permit = nullptr);
MachineBackflushSnapshot machineIntegrationBackflush(bool consume = false);
void finishMachineIntegrationBackflush(uint32_t attempt);
#endif

}  // namespace openbrewbyweight
