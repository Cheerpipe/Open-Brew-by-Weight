#pragma once

#include <algorithm>
#include <cstring>
#include <iterator>

#include "OpenBrewByWeightLaMarzoccoPowerState.h"
#include "OpenBrewByWeightTimingTypes.h"
#include "OpenBrewByWeightUtf8.h"

struct cJSON;

namespace openbrewbyweight {

enum class LaMarzoccoCleaningState : uint8_t { UNKNOWN, OFF, REQUESTED, CLEANING };

struct LaMarzoccoObservationStamp {
  uint32_t identity = 0;
  uint32_t epoch = 0;
  uint32_t intent = 0;
  uint32_t powerRevision = 0;
  uint32_t temperatureRevision = 0;
  uint32_t connectionRevision = 0;
  uint32_t onlineRevision = 0;
  uint32_t rinseRevision = 0;
};

struct LaMarzoccoObservation {
  LaMarzoccoObservationStamp stamp;
  uint32_t receivedAtMs = 0;
  uint32_t coffeeReadyAtUtcSec = 0;
  uint32_t steamReadyAtUtcSec = 0;
  uint16_t targetDeciC = 0;
  uint16_t targetMinDeciC = 0;  // The machine's brew range; 0 when the frame names none.
  uint16_t targetMaxDeciC = 0;
  LaMarzoccoObservationSource source = LaMarzoccoObservationSource::HTTP;
  LaMarzoccoObservedMode mode = LaMarzoccoObservedMode::NONE;
  LaMarzoccoBoilerState coffeeBoiler = LaMarzoccoBoilerState::UNKNOWN;
  LaMarzoccoBoilerState steamBoiler = LaMarzoccoBoilerState::UNKNOWN;
  LaMarzoccoSteamLevel steamLevel = LaMarzoccoSteamLevel::UNKNOWN;
  LaMarzoccoSteamSwitch steamSwitch = LaMarzoccoSteamSwitch::UNKNOWN;
  LaMarzoccoCleaningState cleaning = LaMarzoccoCleaningState::UNKNOWN;
  char cleaningLabel[33] = {};
  bool powerPresent = false;
  bool temperaturePresent = false;
  bool temperatureValid = false;
  bool coffeeBoilerPresent = false;
  bool steamBoilerPresent = false;
  // The steam fields come from the temperature widget, not the level widget.
  bool steamByTemperature = false;
  bool cleaningPresent = false;
  bool cleaningAvailable = false;
  bool connectedPresent = false;
  bool connected = false;
  bool rinsePresent = false;
  MachineRinse rinse;
};

bool decodeLaMarzoccoDashboard(const cJSON *root, LaMarzoccoObservation &update);

// Hears each account coffee machine the listing leaves out: its La Marzocco
// modelCode, or nullptr when the model matched and the serial cannot be kept.
using LaMarzoccoThingSkipped = void (*)(const char *model);
// The account's coffee machines whose modelCode is the machine profile's, from
// the cloud's things array; false when the payload is not that array.
bool decodeLaMarzoccoThings(const cJSON *root, const char *profileModel,
                       LaMarzoccoDiscoverySnapshot &result,
                       LaMarzoccoThingSkipped skipped);

// The Bluetooth token the account's listing carries for one machine; empty
// when it has none. It is a secret: never logged, published or exported.
void decodeLaMarzoccoBleToken(const cJSON *things, const char *serial, char *token, size_t capacity);

// Copies vendor text, truncating an over-long value at a UTF-8 character
// boundary instead of rejecting it.
inline void copyLaMarzoccoText(char *destination, size_t capacity, const char *source) {
  const size_t length = utf8FittingBytes(source, capacity);
  std::memcpy(destination, source, length);
  destination[length] = '\0';
}

// Commands the machine refused after La Marzocco's cloud had accepted them,
// newest over oldest. Kept by key because a push can report a refusal before
// the request that sent the command is answered.
struct LaMarzoccoRefusals {
  struct Entry {
    uint32_t command = 0;  // 0: empty
    char reason[48] = {};
  } entries[4];
  uint8_t next = 0;

  const Entry *find(uint32_t command) const {
    const Entry *found = std::find_if(std::begin(entries), std::end(entries),
                                      [command](const Entry &entry) { return entry.command == command; });
    return command != 0 && found != std::end(entries) ? found : nullptr;
  }
  void note(uint32_t command, const char *reason) {
    if (command == 0 || find(command) != nullptr) return;
    entries[next].command = command;
    copyLaMarzoccoText(entries[next].reason, sizeof(entries[next].reason), reason);
    next = static_cast<uint8_t>((next + 1U) % 4U);
  }
};
// The key of a cloud command id, 0 for none.
uint32_t laMarzoccoCommandKey(const char *id);
// The key of the command a POST's answer names ([{"id":"…"}]), 0 when it names none.
uint32_t decodeLaMarzoccoCommandKey(const cJSON *answer);
// Notes the refused commands a push lists; a command still running, or done, is left alone.
void decodeLaMarzoccoRefusals(const cJSON *root, LaMarzoccoRefusals &refusals);

// The facade owns this revision fence and the authoritative status; no copy
// of machine power lives in an adapter. Call only under the facade mutex.
struct LaMarzoccoObservationFence {
  uint32_t epoch = 0;
  uint32_t powerRevision = 0;
  uint32_t temperatureRevision = 0;
  uint32_t connectionRevision = 0;
  uint32_t onlineRevision = 0;
  uint32_t rinseRevision = 0;
  bool offline = false;  // The cloud's word; a Bluetooth reading ignores it.
  bool synchronized = false;
  // Evidence accepted on this subscription with no rejected push since: while
  // it holds, every later change arrives as a push, so a command asking for
  // the trusted value would change nothing.
  bool temperatureTrusted = false;
  bool steamTrusted = false;
  bool powerTrusted = false;
  // The cloud's last word on power while a Bluetooth state contradicts it, and
  // what is left of a disagreement that never ended: an OFF is not believed
  // until the cloud reports ON or takes a standby command.
  bool cloudDiffers = false;
  bool refusesOff = false;
  LaMarzoccoObservedMode cloudMode = LaMarzoccoObservedMode::NONE;
  LaMarzoccoObservationSource cloudSource = LaMarzoccoObservationSource::NONE;
  uint32_t cloudAtMs = 0;  // The last report that got through, whatever it said.

  void invalidate() {
    ++connectionRevision;
    synchronized = temperatureTrusted = steamTrusted = powerTrusted = false;
  }

  LaMarzoccoObservationStamp stamp(uint32_t identity, uint32_t intent) const {
    return {identity, epoch, intent, powerRevision, temperatureRevision, connectionRevision, onlineRevision,
            rinseRevision};
  }

  void forgetCloudPower() {
    cloudDiffers = refusesOff = false;
    cloudAtMs = 0;
  }

  // The cloud took a command: what Bluetooth read before it no longer weighs.
  void trustCloudPower(LaMarzoccoStatus &status) {
    cloudDiffers = refusesOff = false;
    if (laMarzoccoPowerIsLocal(status)) status.powerSource = LaMarzoccoObservationSource::NONE;
  }

  // Whether the cloud's word is kept from the state. A cloud just back may
  // still carry what it knew before it was lost, so it only replaces a
  // Bluetooth state it agrees with, or one too old to mean anything.
  bool refusesPower(const LaMarzoccoStatus &status, const LaMarzoccoObservation &update) {
    const LaMarzoccoPowerState state = laMarzoccoPowerStateForMode(update.mode);
    if (refusesOff) {
      refusesOff = state != LaMarzoccoPowerState::ON;
      return state == LaMarzoccoPowerState::OFF;
    }
    if (!laMarzoccoPowerIsLocal(status) ||
        (!cloudDiffers && tickReached(update.receivedAtMs,
                                      status.sampleAtMs + la_marzocco_timing::kStaleRetentionMs))) return false;
    if (state == LaMarzoccoPowerState::UNKNOWN) return true;
    cloudDiffers = state != status.powerState;
    cloudMode = update.mode;
    cloudSource = update.source;
    return cloudDiffers;
  }

  // The cloud's last word becomes the state, as if it had just arrived.
  void acceptCloudPower(LaMarzoccoStatus &status, LaMarzoccoPowerStateTracker &power, uint32_t now) {
    LaMarzoccoObservation last;
    last.stamp = stamp(status.identityGeneration, power.generation());
    last.source = cloudSource;
    last.mode = cloudMode;
    last.powerPresent = true;
    last.receivedAtMs = now;
    cloudDiffers = false;
    status.powerSource = LaMarzoccoObservationSource::NONE;
    (void)merge(status, power, last, true, true);
  }

  // The disagreement lasted too long, or Bluetooth is gone. ON is safe to
  // believe; instead of an OFF that may be old the power is unknown.
  void endDisagreement(LaMarzoccoStatus &status, LaMarzoccoPowerStateTracker &power, uint32_t now) {
    if (laMarzoccoPowerStateForMode(cloudMode) == LaMarzoccoPowerState::ON) {
      acceptCloudPower(status, power, now);
      return;
    }
    cloudDiffers = false;
    refusesOff = true;
    power.reset();
    status.observedMode = LaMarzoccoObservedMode::NONE;
    status.powerState = LaMarzoccoPowerState::UNKNOWN;
    status.effectiveOn = true;
    status.powerSource = LaMarzoccoObservationSource::NONE;
    status.quality = LaMarzoccoObservationQuality::STALE;
    ++powerRevision;
  }

  bool merge(LaMarzoccoStatus &status, LaMarzoccoPowerStateTracker &power,
             const LaMarzoccoObservation &update, bool observing,
             bool reconcile = false) {
    // A Bluetooth reading belongs to no cloud connection: only the machine, the
    // pending intent and a newer power reading can refuse it.
    const bool local = update.source == LaMarzoccoObservationSource::BLUETOOTH;
    if (update.stamp.identity != status.identityGeneration ||
        (!local && update.stamp.epoch != epoch)) return false;
    if (!local) cloudAtMs = update.receivedAtMs;
    const bool push = update.source == LaMarzoccoObservationSource::WEBSOCKET;
    if (!push && !local && (update.stamp.connectionRevision != connectionRevision ||
        (update.connectedPresent && !update.connected &&
         (update.stamp.powerRevision != powerRevision ||
          update.stamp.onlineRevision != onlineRevision)))) return true;
    if (update.connectedPresent && (push || update.stamp.onlineRevision == onlineRevision)) {
      ++onlineRevision;
      if (offline != !update.connected) {
        offline = !update.connected;
        invalidate();
      }
    }
    // A setting, not a state: the cloud knows it with the machine offline too.
    if (update.rinsePresent && (push || update.stamp.rinseRevision == rinseRevision)) {
      status.rinse = update.rinse;
      ++rinseRevision;
    }
    if (offline && !local) {
      cloudDiffers = false;
      power.hold(status, observing, update.receivedAtMs);
      if (!laMarzoccoLocalPowerFresh(status, update.receivedAtMs))
        status.quality = LaMarzoccoObservationQuality::STALE;
      return true;
    }
    if (update.powerPresent && observing &&
        (push || update.stamp.powerRevision == powerRevision) &&
        (local || update.stamp.intent != power.generation() || !refusesPower(status, update)) &&
        power.noteEvidence(update.stamp.intent,
                           laMarzoccoPowerStateForMode(update.mode),
                           update.receivedAtMs, reconcile)) {
      status.observedMode = update.mode;
      status.powerState = laMarzoccoPowerStateForMode(update.mode);
      status.effectiveOn = status.powerState != LaMarzoccoPowerState::OFF;
      status.sampleAtMs = update.receivedAtMs;
      status.powerSource = update.source;
      // Bluetooth reads no boilers: what the cloud last said of them ends with
      // the machine going to standby.
      if (local && status.powerState == LaMarzoccoPowerState::OFF) {
        status.coffeeBoiler = status.steamBoiler = LaMarzoccoBoilerState::UNKNOWN;
        status.coffeeReadyAtUtcSec = status.steamReadyAtUtcSec = 0;
      }
      synchronized = powerTrusted = !local && status.powerState != LaMarzoccoPowerState::UNKNOWN;
      status.quality = update.mode == LaMarzoccoObservedMode::UNSUPPORTED
                           ? LaMarzoccoObservationQuality::UNSUPPORTED
                           : update.mode == LaMarzoccoObservedMode::NONE
                           ? LaMarzoccoObservationQuality::STALE
                           : LaMarzoccoObservationQuality::CURRENT;
      ++powerRevision;
      if (local) {
        refusesOff = false;
        if (cloudDiffers && laMarzoccoPowerStateForMode(cloudMode) == status.powerState)
          acceptCloudPower(status, power, update.receivedAtMs);
      }
    }
    // Boiler-widget data rides the temperature revision: the coffee target
    // and both boilers' status/estimate fields arrive in the same widget
    // outputs, and a stale poll must not clobber fresher pushed states.
    const bool boilerWidget = update.temperaturePresent ||
        update.coffeeBoilerPresent || update.steamBoilerPresent;
    if (boilerWidget &&
        (push || update.stamp.temperatureRevision == temperatureRevision)) {
      if (update.temperaturePresent) {
        status.targetValid = temperatureTrusted = update.temperatureValid;
        status.targetDeciC = update.targetDeciC;
      }
      // The brew range is only ever the machine's own report: a frame that
      // names none keeps the last one, and nothing stands in for a missing one.
      if (update.targetMinDeciC != 0) {
        status.targetMinDeciC = update.targetMinDeciC;
        status.targetMaxDeciC = update.targetMaxDeciC;
      }
      if (update.coffeeBoilerPresent) {
        status.coffeeBoiler = update.coffeeBoiler;
        status.coffeeReadyAtUtcSec = update.coffeeReadyAtUtcSec;
      }
      // temperatureAtMs keeps its REST-facing name but now timestamps the
      // last boiler-widget frame, which is what the boiler age renders.
      status.temperatureAtMs = update.receivedAtMs;
      // A machine that reports a steam level keeps the level widget as its
      // steam boiler: the temperature widget never replaces it.
      if (update.steamBoilerPresent &&
          !(update.steamByTemperature &&
            status.steamLevel != LaMarzoccoSteamLevel::UNKNOWN &&
            status.steamLevel != LaMarzoccoSteamLevel::NONE)) {
        status.steamBoiler = update.steamBoiler;
        status.steamReadyAtUtcSec = update.steamReadyAtUtcSec;
        status.steamLevel = update.steamLevel;
        status.steamSwitch = update.steamSwitch;
        steamTrusted = true;  // Its switch and level, each as it reports them.
      }
      ++temperatureRevision;
    }
    return true;
  }
};

static_assert(std::is_trivially_copyable<LaMarzoccoObservation>::value);
// Boiler readiness fields (states, steam level, readyAt timestamps) and the
// machine's own rinse widened the observation beyond the historic 80-byte
// budget; 104 keeps it compact for the per-frame decode path.
static_assert(sizeof(LaMarzoccoObservation) <= 104);

}  // namespace openbrewbyweight
