#pragma once

#include "OpenBrewByWeightHistoryTypes.h"
#include "OpenBrewByWeightLaMarzoccoTypes.h"
#include "OpenBrewByWeightTimingTypes.h"

#include <cstdint>

namespace openbrewbyweight {

// Machine-side policy for the two standby rules: a short timer from the last
// shot, backflush or Full clean, and a long one from the last paddle activity
// or the machine turning on. The control loop forwards every activation
// history entry and, once per loop, the assumed power and whether the machine
// is busy; the Micra cloud service owns the standby command. Timers live in
// RAM only: after a restart the machine first seen on starts the idle timer.
class LaMarzoccoAutoStandbyTracker {
 public:
  struct Snapshot {
    LaMarzoccoAssumedPower power = LaMarzoccoAssumedPower::UNKNOWN;
    uint32_t sampleAtMs = 0;  // The latest power observation.
    bool busy = false;        // Relay closed, guided or machine cleaning.
  };

  // Every entry restarts the idle timer, rinses and blocked attempts
  // included; only a shot, a backflush or a Full clean restarts the other.
  void activity(uint32_t now, HistoryType type) {
    idle_ = {true, now};
    if (type == HistoryType::SHOT || type == HistoryType::BACKFLUSH ||
        type == HistoryType::CLEANING)
      afterShot_ = {true, now};
  }

  // Returns true once when a rule's timer ran out and names it in `rule`;
  // 0 minutes means the rule is off. A due rule waits while the machine is
  // busy. Firing ends the power session whatever becomes of the command:
  // only a power observation made afterwards opens the next one.
  bool service(uint32_t now, const Snapshot &observed, uint8_t afterShotMinutes,
               uint8_t idleMinutes, LaMarzoccoRequestOrigin &rule) {
    const bool on = observed.power == LaMarzoccoAssumedPower::ON ||
                    observed.power == LaMarzoccoAssumedPower::ON_STALE;
    const bool off = observed.power == LaMarzoccoAssumedPower::OFF ||
                     observed.power == LaMarzoccoAssumedPower::OFF_STALE;
    if (off || afterShotMinutes == 0) afterShot_.armed = false;
    if (off || idleMinutes == 0) idle_.armed = false;
    if (!on) {
      session_ = false;
    } else if (!session_ && (!fired_ || tickAfter(observed.sampleAtMs, firedAtMs_))) {
      session_ = true;  // The machine turned on, or is first seen on.
      fired_ = idle_.armed = false;
    }
    // An enabled idle rule always times a session, from its start or from
    // the moment the rule was turned on.
    if (idleMinutes != 0 && session_ && !idle_.armed) idle_ = {true, now};
    if (observed.busy) return false;
    if (due(afterShot_, afterShotMinutes, now)) {
      rule = LaMarzoccoRequestOrigin::AUTO_SHOT;
    } else if (due(idle_, idleMinutes, now)) {
      rule = LaMarzoccoRequestOrigin::AUTO_IDLE;
    } else {
      return false;
    }
    afterShot_.armed = idle_.armed = session_ = false;
    fired_ = true;
    firedAtMs_ = now;
    return true;
  }

#if defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
  bool afterShotArmed() const { return afterShot_.armed; }
  bool idleArmed() const { return idle_.armed; }
#endif

 private:
  struct Timer {
    bool armed = false;
    uint32_t startedAtMs = 0;
  };

  static bool due(const Timer &timer, uint8_t minutes, uint32_t now) {
    return timer.armed && tickReached(now, timer.startedAtMs + minutes * 60000U);
  }

  Timer afterShot_;
  Timer idle_;
  uint32_t firedAtMs_ = 0;
  bool session_ = false;
  bool fired_ = false;
};

}  // namespace openbrewbyweight
