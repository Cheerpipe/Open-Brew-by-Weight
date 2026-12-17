// A machine state read over Bluetooth beside the cloud's: how long it stays
// current and what a lost cloud may change in it.
#include "machine/OpenBrewByWeightLaMarzoccoObservation.h"
#include <cassert>

using namespace openbrewbyweight;

namespace {
constexpr uint32_t kRetention = la_marzocco_timing::kStaleRetentionMs;

LaMarzoccoStatus readState(LaMarzoccoObservationSource source, LaMarzoccoPowerState power, uint32_t at) {
  LaMarzoccoStatus status;
  status.powerSource = source;
  status.powerState = power;
  status.quality = LaMarzoccoObservationQuality::CURRENT;
  status.effectiveOn = power != LaMarzoccoPowerState::OFF;
  status.sampleAtMs = at;
  return status;
}

void freshnessFollowsTheSource() {
  const uint32_t at = 0xffffff00U;  // Across the clock's wraparound.
  for (bool websocketMode : {false, true}) {
    LaMarzoccoPowerStateTracker tracker;
    auto status = readState(LaMarzoccoObservationSource::BLUETOOTH, LaMarzoccoPowerState::OFF, at);
    status.connectionFreshness = websocketMode;
    assert(tracker.effectiveStatus(status, true, at + 29999).quality ==
           LaMarzoccoObservationQuality::CURRENT);
    const auto late = tracker.effectiveStatus(status, true, at + 30000);
    assert(late.quality == LaMarzoccoObservationQuality::STALE &&
           late.powerState == LaMarzoccoPowerState::OFF);
  }
}

void aLostCloudLeavesAFreshReadingAlone() {
  LaMarzoccoPowerStateTracker tracker;
  auto status = readState(LaMarzoccoObservationSource::BLUETOOTH, LaMarzoccoPowerState::OFF, 1000);
  tracker.hold(status, true, 30999);
  assert(tracker.effectiveStatus(status, true, 30999).quality == LaMarzoccoObservationQuality::CURRENT);
  // The retention of a reading that got old counts from the reading.
  tracker.hold(status, true, 31000);
  const auto held = tracker.effectiveStatus(status, true, 1000 + kRetention - 1);
  assert(held.powerState == LaMarzoccoPowerState::OFF &&
         held.quality == LaMarzoccoObservationQuality::STALE);
  assert(tracker.effectiveStatus(status, true, 1000 + kRetention).powerState ==
         LaMarzoccoPowerState::UNKNOWN);
  // The cloud's is held from the loss, as always.
  LaMarzoccoPowerStateTracker cloud;
  status.powerSource = LaMarzoccoObservationSource::WEBSOCKET;
  cloud.hold(status, true, 31000);
  assert(cloud.effectiveStatus(status, true, 1000 + kRetention).powerState == LaMarzoccoPowerState::OFF);
  assert(cloud.effectiveStatus(status, true, 31000 + kRetention).powerState ==
         LaMarzoccoPowerState::UNKNOWN);
}

struct Machine {
  LaMarzoccoStatus status;
  LaMarzoccoPowerStateTracker power;
  LaMarzoccoObservationFence fence;

  LaMarzoccoObservation update(LaMarzoccoObservationSource source, LaMarzoccoObservedMode mode,
                               uint32_t at) const {
    LaMarzoccoObservation result;
    result.source = source;
    result.stamp = fence.stamp(status.identityGeneration, power.generation());
    result.powerPresent = true;
    result.mode = mode;
    result.receivedAtMs = at;
    return result;
  }
  LaMarzoccoObservation local(LaMarzoccoObservedMode mode, uint32_t at) const {
    return update(LaMarzoccoObservationSource::BLUETOOTH, mode, at);
  }
  bool merge(const LaMarzoccoObservation &reading) { return fence.merge(status, power, reading, true); }
  LaMarzoccoStatus at(uint32_t now) const { return power.effectiveStatus(status, true, now); }
  void cloudReportsOffline(uint32_t at) {
    auto offline = update(LaMarzoccoObservationSource::WEBSOCKET, LaMarzoccoObservedMode::NONE, at);
    offline.powerPresent = false;
    offline.connectedPresent = true;
    assert(merge(offline) && fence.offline);
  }
};

void offlineIsTheCloudsWord() {
  Machine m;
  assert(m.merge(m.update(LaMarzoccoObservationSource::WEBSOCKET, LaMarzoccoObservedMode::BREWING, 1000)));
  assert(m.fence.synchronized && m.fence.powerTrusted);
  m.cloudReportsOffline(2000);
  assert(m.at(2000).quality == LaMarzoccoObservationQuality::STALE);
  // F35: the machine answers here although the cloud cannot see it.
  assert(m.merge(m.local(LaMarzoccoObservedMode::STANDBY, 3000)));
  assert(m.at(3000).powerState == LaMarzoccoPowerState::OFF &&
         m.at(3000).quality == LaMarzoccoObservationQuality::CURRENT);
  assert(m.fence.offline && !m.fence.synchronized && !m.fence.powerTrusted);
  // Repeated by the cloud, it changes nothing that was just read here.
  m.cloudReportsOffline(4000);
  assert(m.at(4000).quality == LaMarzoccoObservationQuality::CURRENT);
  m.cloudReportsOffline(40000);
  assert(m.at(40000).quality == LaMarzoccoObservationQuality::STALE);
}

void aPushFromJustBeforeIsNotNewer() {  // F24
  Machine m;
  auto old = m.update(LaMarzoccoObservationSource::WEBSOCKET, LaMarzoccoObservedMode::STANDBY, 4995);
  assert(m.merge(m.local(LaMarzoccoObservedMode::BREWING, 5000)));
  (void)m.merge(old);
  assert(m.at(5000).powerState == LaMarzoccoPowerState::ON && m.fence.cloudDiffers);
}

void aCloudReconnectionDropsNoLocalReading() {
  Machine m;
  auto reading = m.local(LaMarzoccoObservedMode::BREWING, 1000);
  // F34: the cloud failed again while the machine was answering.
  ++m.fence.epoch;
  m.fence.invalidate();
  assert(m.merge(reading) && m.at(1000).powerState == LaMarzoccoPowerState::ON);
  m.power.hold(m.status, true, 2000);
  assert(m.at(2000).quality == LaMarzoccoObservationQuality::CURRENT);
}

void aLocalReadingObeysItsOwnFences() {
  Machine m;
  auto foreign = m.local(LaMarzoccoObservedMode::STANDBY, 1000);
  foreign.stamp.identity = 7;
  assert(!m.merge(foreign));
  const auto early = m.local(LaMarzoccoObservedMode::STANDBY, 1000);
  assert(m.merge(m.local(LaMarzoccoObservedMode::BREWING, 1100)));
  assert(m.merge(early) && m.at(1100).powerState == LaMarzoccoPowerState::ON);
  // Taken before a command was accepted: it cannot undo what was asked.
  const auto before = m.local(LaMarzoccoObservedMode::BREWING, 1200);
  assert(m.power.noteStandbyCommandAccepted(m.status, true, 1300));
  assert(m.merge(before) && m.at(1300).optimisticOff);
  assert(m.merge(m.local(LaMarzoccoObservedMode::STANDBY, 1400)));
  assert(m.at(1400).powerState == LaMarzoccoPowerState::OFF && !m.at(1400).optimisticOff);
}
}  // namespace

int main() {
  offlineIsTheCloudsWord();
  aPushFromJustBeforeIsNotNewer();
  aCloudReconnectionDropsNoLocalReading();
  aLocalReadingObeysItsOwnFences();
  freshnessFollowsTheSource();
  aLostCloudLeavesAFreshReadingAlone();
}
