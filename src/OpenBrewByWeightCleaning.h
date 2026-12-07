#pragma once

#include "OpenBrewByWeightBuildProfile.h"

#include <stdint.h>

// =============================================================================
// Guided cleaning: the manufacturer's detergent backflush as a timed program.
// =============================================================================
// WHAT: Pure sequencer. Each update() takes the physical edges and the water
//       reading and returns what the machine layer must do: keep the pump
//       circuit closed (paddle), forward a press (momentary), or send one stop
//       press (momentary + reed). No GPIO, relay, clock, or alert access.
//
// SAFETY: Nothing here starts water by itself. On a paddle every pump phase
//       starts on a paddle ON held for CLEANING_START_HOLD_MS; on a momentary
//       machine every pump phase starts on the barista's own press, forwarded
//       only while the program waits for one. A stop always wins: paddle OFF
//       opens at once, and a press that stops water is forwarded unless the
//       controller's own stop press is already out: a second one would start
//       the water again.
//
// BOUNDARY: Control owns one instance and translates its outputs through the
//       machine façade. Programs come from the machine profile.

namespace openbrewbyweight {

enum class CleaningControl : uint8_t { LATCH, REED, GUIDE };
enum class CleaningGroup : uint8_t { BLIND_CLEANER, NONE, BLIND_CLEAN };
enum class CleaningStageName : uint8_t { DISSOLVE, WASH, FLUSH, RINSE };

struct CleaningStage {
  CleaningStageName name;
  CleaningGroup group;
  uint8_t cycles;
  uint16_t pumpMs;
  uint16_t restMs;
};

constexpr uint8_t CLEANING_MAX_STAGES = 6;
constexpr uint16_t CLEANING_MAX_PUMP_MS = 15000;

// The machine profile's program; empty when the profile declares none.
#ifdef OPEN_BREW_BY_WEIGHT_CLEANING_STAGES
inline constexpr CleaningStage CLEANING_PROGRAM[] = OPEN_BREW_BY_WEIGHT_CLEANING_STAGES;
inline constexpr uint8_t CLEANING_PROGRAM_STAGES = sizeof(CLEANING_PROGRAM) / sizeof(CLEANING_PROGRAM[0]);
inline constexpr uint8_t CLEANING_DOSE_G = OPEN_BREW_BY_WEIGHT_CLEANING_DOSE_G;
#else
inline constexpr const CleaningStage *CLEANING_PROGRAM = nullptr;
inline constexpr uint8_t CLEANING_PROGRAM_STAGES = 0;
inline constexpr uint8_t CLEANING_DOSE_G = 0;
#endif
static_assert(CLEANING_PROGRAM_STAGES <= CLEANING_MAX_STAGES, "cleaning program too long");

inline const char *cleaningStageNameId(CleaningStageName name) {
  static const char *const names[] = {"dissolve", "wash", "flush", "rinse"};
  return names[static_cast<uint8_t>(name)];
}
inline const char *cleaningGroupId(CleaningGroup group) {
  static const char *const names[] = {"blind_cleaner", "none", "blind_clean"};
  return names[static_cast<uint8_t>(group)];
}
// Paddle/latch, momentary + brew sensor, momentary button only.
constexpr CleaningControl cleaningControlFor(int machineType) {
  return machineType == 0 ? CleaningControl::LATCH
         : machineType == 2 ? CleaningControl::REED : CleaningControl::GUIDE;
}
inline const char *cleaningControlId(CleaningControl control) {
  static const char *const names[] = {"latch", "reed", "guide"};
  return names[static_cast<uint8_t>(control)];
}
// Paddle: a pump phase starts only after the paddle stays ON this long, so the
// quick flips of the exit gesture never run water.
constexpr uint32_t CLEANING_START_HOLD_MS = 1000;
constexpr uint32_t CLEANING_LATCH_GESTURE_MS = 3000;
constexpr uint32_t CLEANING_PRESS_GESTURE_MS = 2000;
constexpr uint32_t CLEANING_WAIT_MS = 5UL * 60UL * 1000UL;
constexpr uint32_t CLEANING_FIRST_WAIT_MS = 15UL * 60UL * 1000UL;
constexpr uint32_t CLEANING_WARN_MS = 60UL * 1000UL;

enum class CleaningView : uint8_t {
  IDLE,
  ARM,         // Basket gate: confirm in the Web UI, then start.
  STARTING,    // Brew sensor: a forwarded press waits for the water.
  PUMP,
  REST,
  PAUSED,      // The barista stopped the water mid-phase.
  PRESS,       // Momentary: the next cycle waits for the barista's press.
  PRESS_STOP,  // Button only: time is up, the barista must press to stop.
  STOPPING,    // Waiting for the water to stop before ending or continuing.
  STUCK        // Brew sensor: the stop press went out, the water still runs.
};

enum class CleaningAlert : uint8_t { NONE, TURN, WARN, DONE, EXIT, TIMEOUT, STUCK };

enum class CleaningEnd : uint8_t {
  NONE, DONE, STOPPED, GESTURE, TIMEOUT, SAFETY, STOP_UNCONFIRMED, UNEXPECTED_WATER
};

inline const char *cleaningEndName(CleaningEnd end) {
  static const char *const names[] = {
      "none", "done", "stopped", "gesture", "timeout", "safety",
      "stop_unconfirmed", "unexpected_water"};
  return names[static_cast<uint8_t>(end)];
}

inline const char *cleaningViewName(CleaningView view) {
  static const char *const names[] = {
      "idle", "arm", "starting", "pump", "rest", "paused", "press",
      "press_stop", "stopping", "stuck"};
  return names[static_cast<uint8_t>(view)];
}

struct CleaningInputs {
  uint32_t nowMs = 0;
  bool on = false;         // Paddle held ON, or the brew button held down.
  bool turnedOn = false;   // Paddle ON edge, or a momentary press.
  bool turnedOff = false;  // Paddle OFF edge.
  bool water = false;      // Brew sensor (REED only).
};

struct CleaningOutputs {
  bool pump = false;       // LATCH: keep the circuit closed.
  bool forward = false;    // Momentary: let the next press reach the machine.
  bool stopPress = false;  // REED: send one stop press now.
  CleaningAlert alert = CleaningAlert::NONE;
  CleaningEnd ended = CleaningEnd::NONE;
};

struct CleaningStatus {
  CleaningView view = CleaningView::IDLE;
  uint8_t stage = 0, cycle = 0;
  bool restPhase = false, confirmed = false, armedOff = false, water = false;
  uint32_t phaseLeftMs = 0, waitLeftMs = 0;
};

class CleaningProgram {
 public:
  void configure(const CleaningStage *stages, uint8_t count,
                 CleaningControl kind, uint32_t sensorWaitMs) {
    stages_ = stages;
    count_ = count;
    control_ = kind;
    sensorWaitMs_ = sensorWaitMs;
  }
  bool available() const { return count_ != 0; }
  bool active() const { return view_ != CleaningView::IDLE; }
  CleaningControl control() const { return control_; }
  // This run pumped cleaner and its rinse has not finished.
  bool cleanerPumped() const { return cleanerPumped_; }
  bool fromStart() const { return fromStart_; }
  // Water ran in the current (or last) run, so it belongs in History.
  bool pumpedThisRun() const { return pumpedThisRun_; }
  void setSensorWaitMs(uint32_t ms) { sensorWaitMs_ = ms; }

  // Web: the program takes the machine; the first basket still needs confirm().
  bool begin(uint32_t nowMs, bool paddleOn) {
    if (!available() || active()) return false;
    fromStart_ = true;
    cleanerPumped_ = false;
    pumpedThisRun_ = false;
    lastForwardMs_ = nowMs - CLEANING_PRESS_GESTURE_MS;
    enterArm(0, nowMs, paddleOn, false);
    return true;
  }
  // Web: rinse only, from the first stage after the cleaner stages.
  bool beginRinse(uint32_t nowMs, bool paddleOn) {
    if (!available()) return false;
    const uint8_t first = rinseStage();
    if (first >= count_) return false;
    if (!active()) {
      fromStart_ = false;
      cleanerPumped_ = false;
      pumpedThisRun_ = false;
      lastForwardMs_ = nowMs - CLEANING_PRESS_GESTURE_MS;
    } else if (!waitingForBarista()) {
      return false;
    }
    enterArm(first, nowMs, paddleOn, false);
    return true;
  }
  // Web: the basket at the current gate is in place.
  bool confirm(uint32_t nowMs) {
    if (view_ != CleaningView::ARM || confirmed_) return false;
    confirmed_ = true;
    touch(nowMs);
    return true;
  }
  // Web Stop. The paddle opens at once; a running momentary machine needs a
  // stop press first, so the end waits for the water to stop.
  void stop(uint32_t nowMs) {
    if (!active()) return;
    // A start or a stop is still settling on the brew sensor: let it decide.
    if (view_ == CleaningView::STARTING || view_ == CleaningView::STOPPING ||
        view_ == CleaningView::STUCK) {
      stoppingThen_ = CleaningEnd::STOPPED;
      return;
    }
    if (control_ == CleaningControl::LATCH || !water_) {
      finish(CleaningEnd::STOPPED);
      return;
    }
    if (control_ == CleaningControl::REED) stopPressNow_ = true;
    enterStopping(nowMs, CleaningEnd::STOPPED);
  }
  // Safety trip, lockout, reset of the brew state: the relay is already open,
  // but a momentary machine keeps pumping until it gets its stop press.
  void abort(uint32_t nowMs) {
    if (!active()) return;
    if (needsStopPress(water_, nowMs)) stopPressNow_ = true;
    finish(CleaningEnd::SAFETY);
  }

  CleaningOutputs update(const CleaningInputs &in) {
    CleaningOutputs out;
    out_ = &out;
    const bool forwarded = in.turnedOn && forward_;
    if (pendingEnd_ != CleaningEnd::NONE) {
      finish(pendingEnd_);
      pendingEnd_ = CleaningEnd::NONE;
    } else if (active()) {
      step(in, forwarded);
    }
    out.stopPress = stopPressNow_;
    stopPressNow_ = false;
    out.pump = view_ == CleaningView::PUMP && control_ == CleaningControl::LATCH;
    // The stop press is out: a barista press now would start the water again.
    forward_ = active() && control_ != CleaningControl::LATCH &&
               ((water_ && !(control_ == CleaningControl::REED && view_ == CleaningView::STOPPING)) ||
                view_ == CleaningView::STARTING ||
                (waitingForStart() && since(in.nowMs, lastForwardMs_) >= CLEANING_PRESS_GESTURE_MS));
    out.forward = forward_;
    out_ = nullptr;
    return out;
  }

  CleaningStatus status(uint32_t nowMs) const {
    CleaningStatus s;
    s.view = view_;
    s.stage = stage_;
    s.cycle = cycle_;
    s.restPhase = rest_;
    s.confirmed = confirmed_;
    s.armedOff = armedOff_;
    s.water = water_;
    s.phaseLeftMs = timed() ? left(nowMs, phaseEndsAtMs_) : phaseLeftMs_;
    s.waitLeftMs = waitLimitMs_ ? waitLimitMs_ - min(since(nowMs, waitFromMs_), waitLimitMs_) : 0;
    return s;
  }

 private:
  static uint32_t since(uint32_t now, uint32_t then) { return now - then; }
  static uint32_t min(uint32_t a, uint32_t b) { return a < b ? a : b; }
  static uint32_t left(uint32_t now, uint32_t endsAt) {
    const int32_t d = static_cast<int32_t>(endsAt - now);
    return d > 0 ? static_cast<uint32_t>(d) : 0;
  }
  const CleaningStage &stage() const { return stages_[stage_]; }
  // Brew sensor: water running steadily since the last forwarded press, with
  // no stop press out yet, needs one. A press-and-stop pair may still be
  // settling, and a second stop press would start the water again.
  bool needsStopPress(bool water, uint32_t now) const {
    return control_ == CleaningControl::REED && water && view_ != CleaningView::STOPPING &&
           view_ != CleaningView::STUCK && since(now, lastForwardMs_) >= 2 * sensorWaitMs_;
  }
  bool timed() const { return view_ == CleaningView::PUMP || view_ == CleaningView::REST; }
  bool waitingForStart() const {
    return (view_ == CleaningView::ARM && confirmed_) || view_ == CleaningView::PRESS ||
           view_ == CleaningView::PAUSED;
  }
  bool waitingForBarista() const {
    return view_ == CleaningView::ARM || view_ == CleaningView::PAUSED ||
           view_ == CleaningView::PRESS;
  }
  uint8_t rinseStage() const {
    uint8_t first = 0;
    for (uint8_t i = 0; i < count_; ++i) {
      if (stages_[i].group == CleaningGroup::BLIND_CLEANER) first = i + 1;
    }
    return first;
  }

  void alert(CleaningAlert a) {
    if (out_) out_->alert = a;
  }
  void touch(uint32_t nowMs) {
    if (!waitLimitMs_) return;
    waitFromMs_ = nowMs;
    warned_ = false;
  }
  void waitFor(uint32_t nowMs, uint32_t limitMs) {
    waitLimitMs_ = limitMs;
    waitFromMs_ = nowMs;
    warned_ = false;
  }
  void finish(CleaningEnd end) {
    if (end == CleaningEnd::DONE) cleanerPumped_ = false;
    view_ = CleaningView::IDLE;
    water_ = false;
    waitLimitMs_ = 0;
    if (out_) {
      out_->ended = end;
      if (end == CleaningEnd::DONE) out_->alert = CleaningAlert::DONE;
      if (end == CleaningEnd::GESTURE) out_->alert = CleaningAlert::EXIT;
      if (end == CleaningEnd::TIMEOUT) out_->alert = CleaningAlert::TIMEOUT;
    } else {
      pendingEnd_ = end;
    }
  }

  void enterArm(uint8_t stageIndex, uint32_t nowMs, bool paddleOn, bool confirmed) {
    view_ = CleaningView::ARM;
    stage_ = stageIndex;
    cycle_ = 0;
    rest_ = false;
    confirmed_ = confirmed;
    armedOff_ = !paddleOn;
    waitFor(nowMs, pumpedThisRun_ ? CLEANING_WAIT_MS : CLEANING_FIRST_WAIT_MS);
  }
  void enterStopping(uint32_t nowMs, CleaningEnd then) {
    view_ = CleaningView::STOPPING;
    stoppingThen_ = then;
    stoppingFromMs_ = nowMs;
    waitFor(nowMs, CLEANING_WAIT_MS);
  }
  void startPhase(bool rest, uint32_t durationMs, uint32_t nowMs) {
    view_ = rest ? CleaningView::REST : CleaningView::PUMP;
    rest_ = rest;
    phaseFromMs_ = nowMs;
    phaseEndsAtMs_ = nowMs + durationMs;
    waitLimitMs_ = 0;
    if (!rest) {
      pumpedThisRun_ = true;
      if (stage().group == CleaningGroup::BLIND_CLEANER) cleanerPumped_ = true;
    }
  }
  void pause(uint32_t nowMs) {
    phaseLeftMs_ = left(nowMs, phaseEndsAtMs_);
    view_ = CleaningView::PAUSED;
    armedOff_ = true;
    waitFor(nowMs, CLEANING_WAIT_MS);
  }
  void resume(uint32_t nowMs) { startPhase(rest_, phaseLeftMs_, nowMs); }
  void waitPress(uint32_t nowMs) {
    view_ = CleaningView::PRESS;
    rest_ = false;
    waitFor(nowMs, CLEANING_WAIT_MS);
    alert(CleaningAlert::TURN);
  }

  // The pump phase is over and the water is off.
  void afterPump(uint32_t nowMs) {
    const bool sameGroupNext = cycle_ + 1 >= stage().cycles && stage_ + 1 < count_ &&
                               stages_[stage_ + 1].group == stage().group;
    if (stage().restMs && (cycle_ + 1 < stage().cycles || sameGroupNext)) {
      startPhase(true, stage().restMs, nowMs);
    } else {
      next(nowMs);
    }
  }
  void next(uint32_t nowMs) {
    if (cycle_ + 1 < stage().cycles) {
      ++cycle_;
    } else if (stage_ + 1 < count_ && stages_[stage_ + 1].group == stage().group) {
      ++stage_;
      cycle_ = 0;
    } else if (stage_ + 1 >= count_) {
      finish(CleaningEnd::DONE);
      return;
    } else {
      enterArm(stage_ + 1, nowMs, onNow_, false);
      alert(CleaningAlert::TURN);
      return;
    }
    if (control_ == CleaningControl::LATCH) {
      startPhase(false, stage().pumpMs, nowMs);
    } else {
      waitPress(nowMs);
    }
  }

  bool gesture(const CleaningInputs &in) {
    const bool latch = control_ == CleaningControl::LATCH;
    if (in.turnedOn) {
      edges_[edgeHead_] = in.nowMs;
      edgeHead_ = (edgeHead_ + 1) % 3;
      if (edgeCount_ < 3) ++edgeCount_;
    }
    // Paddle: the third OFF of three ON → OFF flips; button: the third press.
    const bool edge = latch ? in.turnedOff : in.turnedOn;
    if (!edge || edgeCount_ < 3) return false;
    const uint32_t oldest = edges_[edgeHead_];
    return since(in.nowMs, oldest) <=
           (latch ? CLEANING_LATCH_GESTURE_MS : CLEANING_PRESS_GESTURE_MS);
  }

  void step(const CleaningInputs &in, bool forwarded) {
    const uint32_t now = in.nowMs;
    onNow_ = in.on;
    if (in.turnedOn || in.turnedOff) touch(now);
    if (in.turnedOff) armedOff_ = true;
    if (in.turnedOn) onSinceMs_ = now;
    if (forwarded) lastForwardMs_ = now;

    if (gesture(in)) {
      edgeCount_ = 0;
      // The gesture's own forwarded presses leave the water off.
      if (needsStopPress(in.water, now)) stopPressNow_ = true;
      finish(CleaningEnd::GESTURE);
      return;
    }
    if (control_ == CleaningControl::LATCH) {
      stepLatch(in);
    } else {
      stepMomentary(in, forwarded);
    }
    if (!active() || !waitLimitMs_) return;
    const uint32_t waited = since(now, waitFromMs_);
    if (waited >= waitLimitMs_) {
      finish(view_ == CleaningView::STUCK ? CleaningEnd::STOP_UNCONFIRMED : CleaningEnd::TIMEOUT);
    } else if (!warned_ && waitLimitMs_ - waited <= CLEANING_WARN_MS &&
               view_ != CleaningView::PRESS_STOP && view_ != CleaningView::STUCK) {
      warned_ = true;
      alert(CleaningAlert::WARN);
    }
  }

  void stepLatch(const CleaningInputs &in) {
    const uint32_t now = in.nowMs;
    const bool held = in.on && armedOff_ && since(now, onSinceMs_) >= CLEANING_START_HOLD_MS;
    switch (view_) {
      case CleaningView::ARM:
        if (confirmed_ && held) {
          cycle_ = 0;
          startPhase(false, stage().pumpMs, now);
        }
        return;
      case CleaningView::PAUSED:
        if (held) resume(now);
        return;
      case CleaningView::PUMP:
      case CleaningView::REST:
        if (!in.on) {
          pause(now);
        } else if (left(now, phaseEndsAtMs_) == 0) {
          if (view_ == CleaningView::PUMP) {
            afterPump(now);
          } else {
            next(now);
          }
        }
        return;
      default:
        return;
    }
  }

  void stepMomentary(const CleaningInputs &in, bool forwarded) {
    const uint32_t now = in.nowMs;
    const bool reed = control_ == CleaningControl::REED;
    // Button only: nothing senses the water, so a forwarded press toggles it.
    if (!reed && forwarded) water_ = !water_;
    if (reed) water_ = in.water;
    switch (view_) {
      case CleaningView::ARM:
      case CleaningView::PRESS:
      case CleaningView::PAUSED:
        if (!forwarded && needsStopPress(water_, now)) {
          stopPressNow_ = true;
          enterStopping(now, CleaningEnd::UNEXPECTED_WATER);
        } else if (forwarded && waitingForStart()) {
          if (reed) {
            startFrom_ = view_;
            view_ = CleaningView::STARTING;
            stoppingThen_ = CleaningEnd::NONE;
            stoppingFromMs_ = now;
          } else if (view_ == CleaningView::PAUSED) {
            resume(now);
          } else {
            cycle_ = view_ == CleaningView::ARM ? 0 : cycle_;
            startPhase(false, stage().pumpMs, now);
          }
        }
        return;
      case CleaningView::STARTING:
        // A machine that starts on release runs water only once the button
        // is up: the sensor wait counts from then.
        if (in.on) stoppingFromMs_ = now;
        // A second press before the sensor confirms is the stop of that start;
        // a Web stop meanwhile presses only if the water did start.
        if (forwarded || (!water_ && since(now, stoppingFromMs_) >= sensorWaitMs_)) {
          if (stoppingThen_ != CleaningEnd::NONE) {
            finish(stoppingThen_);
          } else {
            view_ = startFrom_;
            waitFor(now, CLEANING_WAIT_MS);
          }
        } else if (water_ && stoppingThen_ != CleaningEnd::NONE) {
          stopPressNow_ = true;
          enterStopping(now, stoppingThen_);
        } else if (water_ && startFrom_ == CleaningView::PAUSED) {
          resume(now);
        } else if (water_) {
          if (startFrom_ == CleaningView::ARM) cycle_ = 0;
          startPhase(false, stage().pumpMs, now);
        }
        return;
      case CleaningView::PUMP:
        if (!water_) {
          pause(now);
        } else if (left(now, phaseEndsAtMs_) == 0) {
          if (reed) {
            // A press forwarded in this phase is the barista's own stop, still
            // settling on the sensor: a press now would start the water again.
            stopPressNow_ = static_cast<int32_t>(lastForwardMs_ - phaseFromMs_) < 0;
            enterStopping(now, CleaningEnd::NONE);
          } else {
            view_ = CleaningView::PRESS_STOP;
            waitFor(now, CLEANING_WAIT_MS);
            alert(CleaningAlert::TURN);
          }
        }
        return;
      case CleaningView::REST:
        if (reed && water_) {
          stopPressNow_ = true;
          enterStopping(now, CleaningEnd::UNEXPECTED_WATER);
        } else if (left(now, phaseEndsAtMs_) == 0) {
          next(now);
        }
        return;
      case CleaningView::PRESS_STOP:
        if (!water_) afterPump(now);
        return;
      case CleaningView::STOPPING:
        if (!water_) {
          if (stoppingThen_ == CleaningEnd::NONE) {
            afterPump(now);
          } else {
            finish(stoppingThen_);
          }
        } else if (reed && since(now, stoppingFromMs_) >= sensorWaitMs_) {
          view_ = CleaningView::STUCK;
          waitFor(now, CLEANING_WAIT_MS);
          alert(CleaningAlert::STUCK);
        }
        return;
      case CleaningView::STUCK:
        if (!water_) finish(CleaningEnd::STOP_UNCONFIRMED);
        return;
      default:
        return;
    }
  }

  const CleaningStage *stages_ = nullptr;
  uint8_t count_ = 0;
  CleaningControl control_ = CleaningControl::LATCH;
  uint32_t sensorWaitMs_ = 1000;
  CleaningOutputs *out_ = nullptr;

  CleaningView view_ = CleaningView::IDLE;
  CleaningEnd stoppingThen_ = CleaningEnd::NONE;
  CleaningEnd pendingEnd_ = CleaningEnd::NONE;
  uint8_t stage_ = 0, cycle_ = 0;
  bool rest_ = false, confirmed_ = false, armedOff_ = false, water_ = false;
  bool onNow_ = false, warned_ = false, forward_ = false, stopPressNow_ = false;
  CleaningView startFrom_ = CleaningView::PRESS;
  bool pumpedThisRun_ = false;
  bool cleanerPumped_ = false, fromStart_ = false;
  uint32_t phaseFromMs_ = 0, phaseEndsAtMs_ = 0, phaseLeftMs_ = 0, onSinceMs_ = 0;
  uint32_t waitFromMs_ = 0, waitLimitMs_ = 0, stoppingFromMs_ = 0;
  uint32_t lastForwardMs_ = 0;
  uint32_t edges_[3] = {};
  uint8_t edgeHead_ = 0, edgeCount_ = 0;
};

}  // namespace openbrewbyweight
