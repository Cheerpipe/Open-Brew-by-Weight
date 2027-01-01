#include "OpenBrewByWeightLaMarzoccoIntegration.h"

#include "OpenBrewByWeightMachineIntegration.h"
#include "OpenBrewByWeightLaMarzoccoAutoStandby.h"
#include "OpenBrewByWeightLaMarzoccoCompanion.h"
#include "OpenBrewByWeightLaMarzoccoMachinePower.h"
#include "OpenBrewByWeightLaMarzoccoScalePowerOn.h"
#include "OpenBrewByWeightLaMarzoccoScaleShutdown.h"
#include "OpenBrewByWeightLaMarzoccoService.h"
#include "OpenBrewByWeightPersistedSettings.h"
#include "OpenBrewByWeightScaleWorker.h"

#include <atomic>
#include <cstdint>

void serialTraceCategoryf(openbrewbyweight::LogLevel level,
                          openbrewbyweight::DebugCategory category,
                          const char *fmt, ...);

namespace openbrewbyweight {
namespace {

OpenBrewByWeightLaMarzoccoService service;
LaMarzoccoScaleShutdownTracker scaleShutdown;
LaMarzoccoScalePowerOnTracker scalePowerOn;
LaMarzoccoMachinePowerTracker machinePower;
LaMarzoccoAutoStandbyTracker autoStandby;  // Control task only.
bool autoStandbyBlocked = false;           // Control task only.
bool doubleFlickStandby = false;           // Asked since the last paddle ON; control task only.
std::atomic<bool> powerOnAccepted{false};  // By Home, Home Assistant or the scale.
std::atomic<uint32_t> standbyUndelivered{0};
uint32_t standbyEpisodes = 0;  // Control task only.
std::atomic<uint8_t> laMarzoccoOptions{LA_MARZOCCO_DEFAULT_OPTIONS};
// Each standby rule's delay, 0 while the rule is off or cannot act.
std::atomic<uint8_t> laMarzoccoAfterShotMinutes{0};
std::atomic<uint8_t> laMarzoccoIdleMinutes{0};
std::atomic<uint8_t> laMarzoccoScaleOptions{0};
std::atomic<bool> laMarzoccoAccountConfigured{false};

// A standby command is pointless once the machine is already effectively off.
// A stale poll cache or a retained OFF counts as unknown, not off: the
// redundant command is re-validated anyway. Only our own standby in flight
// (optimistic OFF) skips.
bool machineEffectivelyOff() {
  const LaMarzoccoStatus status = service.statusPoll();
  const bool trusted = !service.statusPollStale();
  switch (status.assumedPower) {
    case LaMarzoccoAssumedPower::OFF: return trusted;
    case LaMarzoccoAssumedPower::OFF_STALE:
      return trusted && status.quality == LaMarzoccoObservationQuality::OPTIMISTIC;
    case LaMarzoccoAssumedPower::ON:
    case LaMarzoccoAssumedPower::ON_STALE:
    case LaMarzoccoAssumedPower::UNKNOWN: break;
  }
  return false;
}

}  // namespace

bool initializeMachineIntegration() { return service.begin(); }

void publishMachineIntegrationConfig(const PersistedSettings &settings,
                                     uint32_t configGeneration) {
  laMarzoccoOptions.store(settings.laMarzocco.options,
                     std::memory_order_relaxed);
  laMarzoccoScaleOptions.store(settings.laMarzocco.scaleOptions,
                          std::memory_order_relaxed);
  laMarzoccoAccountConfigured.store(settings.laMarzocco.accountConfigured,
                               std::memory_order_relaxed);
  // The standby rules need the account and Show power state.
  const LaMarzoccoPersistedSettings &m = settings.laMarzocco;
  const bool rules = m.accountConfigured && (m.options & LA_MARZOCCO_OBSERVE_STATE) != 0;
  laMarzoccoAfterShotMinutes.store(rules && m.standbyAfterShot ? m.standbyAfterShotMinutes : 0,
                                   std::memory_order_relaxed);
  laMarzoccoIdleMinutes.store(rules && m.standbyWhenIdle ? m.standbyIdleMinutes : 0,
                              std::memory_order_relaxed);
  service.publishConfig(settings.laMarzocco, configGeneration);
}

void publishMachineIntegrationPowerPermissions(bool manual, bool doubleFlick) {
  service.publishManualPower(manual, doubleFlick);
}

bool machineIntegrationCanStandby() {
  return laMarzoccoAccountConfigured.load(std::memory_order_relaxed);
}

void publishMachineIntegrationRinse(bool wanted) { service.publishMachineRinse(wanted); }

// The loop's last status poll, as machineIntegrationPowerState(true).
MachineRinse machineIntegrationRinse() { return service.polledStatus().rinse; }

void requestMachineIntegrationStandby() {
  LaMarzoccoRequest request;
  request.type = LaMarzoccoRequestType::SET_STANDBY;
  request.origin = LaMarzoccoRequestOrigin::DOUBLE_FLICK;
  service.post(request);
  doubleFlickStandby = true;
}

void publishMachineIntegrationNetworkState(bool staConnected, bool apActive,
                                           bool shotActive,
                                           bool scaleConnecting) {
  service.publishNetworkState(staConnected, apActive, shotActive,
                              scaleConnecting);
}

void interruptMachineIntegration() { service.inhibitCloud(); }

void requestMachineIntegrationPresetSettings(PresetMachineSettings preset,
                                             uint32_t configGeneration) {
  LaMarzoccoRequest request;
  request.configGeneration = configGeneration;
  request.targetDeciC = preset.targetDeciC;
  request.presetId = preset.presetId;
  request.steamEnabled = preset.steamEnabled;
  request.steamLevel = preset.steamLevel;
  request.type = LaMarzoccoRequestType::APPLY_MACHINE_SETTINGS;
  service.post(request);
}

// Control task only (the finalize path): the cached poll never blocks on the
// service mutex, and the loop refreshes that cache each iteration.
uint16_t machineIntegrationShotTargetDeciC() {
  const LaMarzoccoStatus status = service.statusPoll();
  return status.targetValid ? status.targetDeciC : 0;
}

void serviceMachineIntegrationScaleLink(uint32_t now, bool scaleLinkUp,
                                        uint32_t scaleDisconnectSequence,
                                        uint8_t scaleDisconnectReason,
                                        bool disconnectCommanded, bool machineBusy) {
  const uint8_t options = laMarzoccoOptions.load(std::memory_order_relaxed);
  const bool accountConfigured =
      laMarzoccoAccountConfigured.load(std::memory_order_relaxed);
  const LaMarzoccoScaleShutdownTracker::Snapshot shutdownSnapshot{
      scaleDisconnectSequence, scaleDisconnectReason, scaleLinkUp,
      machineBusy, disconnectCommanded};
  if (scaleShutdown.service(now, shutdownSnapshot, options,
                            accountConfigured) &&
      !machineEffectivelyOff()) {
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::MACHINE,
                         "Power request: standby, the scale was switched off");
    LaMarzoccoRequest request;
    request.type = LaMarzoccoRequestType::SET_STANDBY;
    service.post(request);
  }
  const LaMarzoccoScalePowerOnTracker::Snapshot powerOnSnapshot{
      scaleLinkUp, scaleDisconnectReason, machineBusy};
  if (scalePowerOn.service(powerOnSnapshot, options, accountConfigured)) {
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::MACHINE,
                         "Power request: on, the scale was switched on");
    LaMarzoccoRequest request;
    request.type = LaMarzoccoRequestType::SET_POWER_ON;
    service.post(request);
    powerOnAccepted.store(true, std::memory_order_relaxed);
  }
}

// Control task only, like the other cached status poll readers.
MachinePower machineIntegrationPowerState(bool alreadyPolled) {
  if (!alreadyPolled) (void)service.statusPoll();
  return laMarzoccoMachinePower(service.polledStatus().assumedPower);
}

bool machineIntegrationConfirmedOn(bool alreadyPolled) {
  if (!alreadyPolled) (void)service.statusPoll();
  return service.polledStatus().assumedPower == LaMarzoccoAssumedPower::ON &&
         !service.statusPollStale();
}

bool machineIntegrationReportsPower() {
  return laMarzoccoAccountConfigured.load(std::memory_order_relaxed) &&
         (laMarzoccoOptions.load(std::memory_order_relaxed) &
          LA_MARZOCCO_OBSERVE_STATE) != 0;
}

void noteMachineIntegrationActivity(uint32_t now, HistoryType type, bool emptyShot) {
  autoStandby.activity(now, type, emptyShot);
  service.withdrawAutomaticStandby();
}

void serviceMachineIntegrationMachinePower(uint32_t now, bool scaleLinkUp,
                                           bool scaleSupportsPowerOff,
                                           bool machineBusy, bool standbyBlocked) {
  const uint8_t scaleOptions =
      laMarzoccoScaleOptions.load(std::memory_order_relaxed);
  const LaMarzoccoStatus status = service.statusPoll();
  // A busy machine withdraws a pending standby once; a rule whose time runs
  // out meanwhile waits for it.
  if (standbyBlocked && !autoStandbyBlocked) service.withdrawAutomaticStandby();
  autoStandbyBlocked = standbyBlocked;
  const uint8_t afterShotMinutes = laMarzoccoAfterShotMinutes.load(std::memory_order_relaxed);
  const uint8_t idleMinutes = laMarzoccoIdleMinutes.load(std::memory_order_relaxed);
  LaMarzoccoRequestOrigin rule = LaMarzoccoRequestOrigin::AUTO_IDLE;
  const auto action = autoStandby.service(
      now, {status.assumedPower, standbyBlocked,
            powerOnAccepted.exchange(false, std::memory_order_relaxed)},
      afterShotMinutes, idleMinutes, rule);
  if (action != LaMarzoccoAutoStandbyTracker::Action::NONE) {
    const bool sending = action == LaMarzoccoAutoStandbyTracker::Action::SEND;
    serialTraceCategoryf(sending ? LogLevel::INFO : LogLevel::WARNING, DebugCategory::MACHINE,
                         "Power request: standby, %s after %u min%s", laMarzoccoRequestOriginName(rule),
                         static_cast<unsigned>(rule == LaMarzoccoRequestOrigin::AUTO_SHOT
                                                   ? afterShotMinutes : idleMinutes),
                         !sending ? "; it waits until the machine is seen on"
                         : autoStandby.retrying() ? "; still on, asked again"
                                                  : "");
    if (sending) {
      LaMarzoccoRequest request;
      request.type = LaMarzoccoRequestType::SET_STANDBY;
      request.origin = rule;
      service.post(request);
    }
  }
  if (!autoStandby.undelivered()) {
    standbyUndelivered.store(0, std::memory_order_relaxed);
  } else if (standbyUndelivered.load(std::memory_order_relaxed) == 0) {
    standbyUndelivered.store(++standbyEpisodes, std::memory_order_relaxed);
    serialTraceCategoryf(LogLevel::WARNING, DebugCategory::MACHINE,
                         "Power command: standby not confirmed, the machine may still be on");
  }
  // Refresh the discovery override every loop before any scale power-off
  // early return: eligibility changes (option, identity, observation, or
  // state) clear it here without a separate timer or event.
  const LaMarzoccoScanOverride scanOverride = laMarzoccoScanOverride(status,
                                                           scaleOptions);
  applyLiveBleScanOverride(
      scanOverride == LaMarzoccoScanOverride::AGGRESSIVE
          ? BleScanIntensity::AGGRESSIVE
      : scanOverride == LaMarzoccoScanOverride::RELAXED
          ? BleScanIntensity::RELAXED
          : BleScanIntensity::BALANCED);
  if (!machinePower.service(status, scaleOptions,
                            laMarzoccoAccountConfigured.load(
                                std::memory_order_relaxed))) {
    return;
  }
  if (!scaleLinkUp || machineBusy) {
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::SCALE,
                         "Scale power-off skipped: scale %s",
                         scaleLinkUp ? "busy with an active cycle"
                                     : "not connected");
    return;
  }
  if (!scaleSupportsPowerOff) {
    serialTraceCategoryf(
        LogLevel::WARNING, DebugCategory::SCALE,
        "Scale power-off skipped: connected scale does not support power-off");
    return;
  }
  requestScalePowerOff();
}

MachinePhysicalStartDisposition machineIntegrationPhysicalStart(MachineBackflushPermit *permit) {
  // A paddle ON that a guard blocks leaves no activity and no closed relay.
  if (doubleFlickStandby) service.withdrawAutomaticStandby();
  doubleFlickStandby = false;
  return service.physicalStart(permit);
}

MachineBackflushSnapshot machineIntegrationBackflush(bool consume) {
  return service.backflush(consume);
}

void finishMachineIntegrationBackflush(uint32_t attempt) { service.finishBackflush(attempt); }

bool queueMachineIntegrationConnect(uint32_t requestId, const char *username,
                                    const char *password) {
  return service.queueConnect(requestId, username, password);
}

bool queueMachineIntegrationRelist(uint32_t requestId) {
  return service.queueRelist(requestId);
}

// The Web API's only request entry: a power command through it is manual
// whatever its caller set, so no scale option can ever authorize it.
bool queueMachineIntegrationRequest(LaMarzoccoRequest request) {
  request.origin = LaMarzoccoRequestOrigin::MANUAL;
  const bool queued = service.queue(request);
  if (queued && request.type == LaMarzoccoRequestType::SET_POWER_ON)
    powerOnAccepted.store(true, std::memory_order_relaxed);
  return queued;
}

bool selectMachineIntegrationDevice(
    const char *serial, LaMarzoccoPersistedSettings &settings) {
  return service.selectDiscoveredMachine(serial, settings);
}

void clearMachineIntegrationDiscovery() { service.clearDiscovery(); }

uint32_t machineIntegrationStandbyUndelivered() {
  return standbyUndelivered.load(std::memory_order_relaxed);
}

LaMarzoccoStatus machineIntegrationStatus() { return service.currentStatus(); }

LaMarzoccoCloudCall machineIntegrationCloudCall() { return service.cloudCall(); }
LaMarzoccoBleStatus machineIntegrationBleStatus() { return service.bleStatus(); }
bool setMachineIntegrationBluetooth(bool allowed) { return service.setBleFallback(allowed); }
void releaseMachineIntegrationBluetooth() { service.requestBleRelease(); }
LaMarzoccoBleTestRefusal startMachineIntegrationBleTest(LaMarzoccoBleTest test) { return service.startBleTest(test); }
LaMarzoccoBleTestStatus machineIntegrationBleTestStatus() { return service.bleTestStatus(); }
LaMarzoccoWebSocketStatus machineIntegrationWebSocketStatus(bool includeTraffic) { return service.websocketStatus(includeTraffic); }

HeapLifecycleAggregate machineIntegrationHeapTelemetry() {
  return service.heapTelemetry();
}

LaMarzoccoDiscoverySnapshot machineIntegrationDiscovery() {
  return service.discovery();
}

void machineIntegrationCompanionLink(bool ready, bool lmSwitch) {
  service.companionLink(ready, lmSwitch);
}

void machineIntegrationCompanionPing(bool upstreamAlive) { service.companionPing(upstreamAlive); }

void machineIntegrationCompanionSyncHold(bool on) { service.companionSyncHold(on); }

void machineIntegrationCompanionUpstream(const LaMarzoccoCompanionUpstream &upstream) {
  service.companionUpstream(upstream);
}

void machineIntegrationCompanionCredentials(uint32_t generation, bool ok) {
  service.companionCredentials(generation, ok);
}

LaMarzoccoCompanionIngress machineIntegrationCompanionIngress() { return service.companionIngress(); }

bool machineIntegrationCompanionState(LaMarzoccoCompanionStateKind kind,
                                      LaMarzoccoCompanionStateOrder order, const cJSON *dashboard,
                                      LaMarzoccoCompanionIngress ingress) {
  return service.companionState(kind, order, dashboard, ingress);
}

void machineIntegrationCompanionCommandResult(uint32_t id, bool accepted,
                                              uint16_t httpStatus, const char *refusal) {
  service.companionCommandResult(id, accepted, httpStatus, refusal);
}

LaMarzoccoCompanionOutbox machineIntegrationCompanionOutbox() { return service.companionOutbox(); }

LaMarzoccoCompanionRouteStatus machineIntegrationCompanionRouteStatus() {
  return service.companionRouteStatus();
}

bool machineIntegrationCompanionCopyCredentials(uint32_t generation, char *email,
                                                size_t emailCapacity, char *password,
                                                size_t passwordCapacity, char *serial,
                                                size_t serialCapacity) {
  return service.companionCopyCredentials(generation, email, emailCapacity, password,
                                          passwordCapacity, serial, serialCapacity);
}

void setMachineIntegrationCompanionNotify(void (*notify)()) { service.setCompanionNotify(notify); }

}  // namespace openbrewbyweight
