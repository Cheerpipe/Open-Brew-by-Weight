#pragma once

#include "OpenBrewByWeightHistoryTypes.h"
#include "OpenBrewByWeightLaMarzoccoTiming.h"
#include "OpenBrewByWeightLaMarzoccoTypes.h"
#include "OpenBrewByWeightTimingTypes.h"

#include <cstdint>

namespace openbrewbyweight {

// Machine-side policy for the two standby rules: a short timer from the last
// shot, backflush or Full clean, and a long one from the last paddle activity
// or the machine turning on. The control loop forwards every activation
// history entry and, once per loop, the assumed power and whether the machine
// is busy; the Micra cloud service owns the standby command. Only a confirmed
// OFF ends a count: a rule that ran out stays due until then, so a standby
// that was lost, refused or ignored is asked for again every kRetryMs. Timers
// live in RAM only: after a restart the machine first seen on starts the idle
// timer.
class LaMarzoccoAutoStandbyTracker {
 public:
  static constexpr uint32_t kRetryMinutes = 30;
  static constexpr uint32_t kRetryMs = kRetryMinutes * 60000U;
  // A command expires before the next one is due, so two never overlap.
  static_assert(kRetryMs > la_marzocco_timing::kStaleRetentionMs);

  struct Snapshot {
    LaMarzoccoAssumedPower power = LaMarzoccoAssumedPower::UNKNOWN;
    bool busy = false;       // Relay closed, guided or machine cleaning.
    bool poweredOn = false;  // A power-on command was accepted since the last call.
  };

  enum class Action : uint8_t {
    NONE,
    SEND,  // Ask for standby.
    WAIT,  // A rule ran out with the power unknown; told once.
  };

  // Every entry restarts the idle timer, rinses and blocked attempts
  // included; only a shot, a backflush or a Full clean starts the other. A
  // flush as long as a shot that the scale proves empty never starts it, but
  // restarts it while it runs: somebody is about to brew.
  // Anything else leaves an after-shot standby due, kRetryMs from now if it
  // was already being retried, except the wake gesture: it asks for the
  // machine, like a power-on command, and the next service() treats it so.
  void activity(uint32_t now, HistoryType type, bool emptyShot = false) {
    idle_ = {true, now};
    if (emptyShot) {
      afterShot_.startedAtMs = now;
    } else if (type == HistoryType::SHOT || type == HistoryType::BACKFLUSH ||
               type == HistoryType::CLEANING) {
      settle();
      afterShot_ = {true, now};
      return;
    }
    if (type == HistoryType::POWER_ON) wakeGesture_ = true;
    if (!afterShot_.armed) settle();
    if (hold_.armed) hold_.startedAtMs = now;
  }

  // Names the rule that ran out in `rule`; 0 minutes means the rule is off.
  // A due rule waits while the machine is busy, its power is unknown or an
  // earlier standby may still work.
  Action service(uint32_t now, const Snapshot &observed, uint8_t afterShotMinutes,
                 uint8_t idleMinutes, LaMarzoccoRequestOrigin &rule) {
    const bool on = observed.power == LaMarzoccoAssumedPower::ON ||
                    observed.power == LaMarzoccoAssumedPower::ON_STALE;
    // OFF_STALE is no proof: it also follows a command the machine may ignore.
    const bool off = observed.power == LaMarzoccoAssumedPower::OFF;
    const bool unknown = observed.power == LaMarzoccoAssumedPower::UNKNOWN;
    if (observed.poweredOn || wakeGesture_) {
      // Somebody wants it on: an after-shot standby still due is withdrawn and
      // a count still running starts again.
      if (hold_.armed || due(afterShot_, afterShotMinutes, now)) afterShot_.armed = false;
      afterShot_.startedAtMs = now;
      idle_ = {true, now};
      wakeGesture_ = false;
      settle();
    }
    // A count nobody resets stays due past the half range of millis().
    for (Timer *timer : {&afterShot_, &idle_})
      if (due(*timer, kOldestMinutes, now)) timer->startedAtMs = now - kOldestMinutes * 60000U;
    if (off || afterShotMinutes == 0) afterShot_.armed = false;
    if (off || idleMinutes == 0) idle_.armed = false;
    // An enabled idle rule always times a machine that is on, from when it
    // turned on, was first seen on, or the rule was enabled.
    if (on && idleMinutes != 0 && !idle_.armed) idle_ = {true, now};
    if (!afterShot_.armed && !idle_.armed) settle();
    if (due(hold_, kRetryMinutes, now)) hold_.armed = false;
    // While its power was unknown the machine may have been turned on
    // elsewhere: whoever did gets the whole wait, also when one was running
    // since an earlier standby.
    if (on && unknown_) hold_ = {true, now};
    unknown_ = unknown;
    if (on) waiting_ = false;

    const bool afterShotDue = due(afterShot_, afterShotMinutes, now);
    if (!afterShotDue && !due(idle_, idleMinutes, now)) {
      forgetAttempts();  // The rule they were for was switched off or given longer.
      return Action::NONE;
    }
    rule = afterShotDue ? LaMarzoccoRequestOrigin::AUTO_SHOT : LaMarzoccoRequestOrigin::AUTO_IDLE;
    if (unknown) {
      if (!hold_.armed && (due(afterShot_, afterShotMinutes + kRetryMinutes, now) ||
                           due(idle_, idleMinutes + kRetryMinutes, now)))
        undelivered_ = true;
      if (waiting_ || observed.busy) return Action::NONE;
      waiting_ = true;
      return Action::WAIT;
    }
    if (on && sent_ == 2 && hold_.armed &&
        tickReached(now, hold_.startedAtMs + la_marzocco_timing::kStaleRetentionMs))
      undelivered_ = true;
    if (!on || observed.busy || hold_.armed) return Action::NONE;
    hold_ = {true, now};
    if (sent_ < 2) ++sent_;
    return Action::SEND;
  }

  bool retrying() const { return sent_ == 2; }
  // Two standbys did not work, or a rule ran out kRetryMs ago and the power
  // is still unknown. Holds until the machine is off or used again.
  bool undelivered() const { return undelivered_; }

#if defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
  bool afterShotArmed() const { return afterShot_.armed; }
  bool idleArmed() const { return idle_.armed; }
#endif

 private:
  // Longer than any delay plus kRetryMinutes.
  static constexpr uint32_t kOldestMinutes = 24U * 60U;

  struct Timer {
    bool armed = false;
    uint32_t startedAtMs = 0;
  };

  static bool due(const Timer &timer, uint32_t minutes, uint32_t now) {
    return timer.armed && tickReached(now, timer.startedAtMs + minutes * 60000U);
  }

  void forgetAttempts() {
    undelivered_ = waiting_ = false;
    sent_ = 0;
  }
  void settle() {
    hold_.armed = false;
    forgetAttempts();
  }

  Timer afterShot_;
  Timer idle_;
  Timer hold_;        // No standby until kRetryMs after it started.
  uint8_t sent_ = 0;  // Standbys asked for since the last count, at most 2.
  bool undelivered_ = false;
  bool unknown_ = false;
  bool waiting_ = false;
  bool wakeGesture_ = false;
};

}  // namespace openbrewbyweight
