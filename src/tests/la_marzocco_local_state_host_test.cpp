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
}  // namespace

int main() {
  freshnessFollowsTheSource();
  aLostCloudLeavesAFreshReadingAlone();
}
