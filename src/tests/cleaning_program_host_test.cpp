// Guided cleaning sequencer: paddle, momentary + brew sensor and button-only
// programs, pauses, gates, the exit gesture, wait timeouts and stop paths.
#include "../OpenBrewByWeightCleaning.h"

#include <cstdlib>
#include <iostream>

using namespace openbrewbyweight;

namespace {

int failures = 0;

#define CHECK(cond)                                                       \
  do {                                                                    \
    if (!(cond)) {                                                        \
      std::cerr << __FILE__ << ":" << __LINE__ << ": " #cond "\n";       \
      ++failures;                                                         \
    }                                                                     \
  } while (0)

const CleaningStage MICRA[] = {
    {CleaningStageName::DISSOLVE, CleaningGroup::BLIND_CLEANER, 1, 15000, 30000},
    {CleaningStageName::WASH, CleaningGroup::BLIND_CLEANER, 5, 5000, 5000},
    {CleaningStageName::FLUSH, CleaningGroup::NONE, 1, 5000, 0},
    {CleaningStageName::RINSE, CleaningGroup::BLIND_CLEAN, 10, 5000, 5000},
};
constexpr uint32_t SENSOR_MS = 1000;

// A machine and a barista around one program. The machine toggles on every
// press that reaches it; a stop press reaches it unless it is set to fail.
struct Rig {
  CleaningProgram program;
  uint32_t now = 1000;
  bool paddle = false, machine = false, failStop = false;
  uint32_t pumpRunMs = 0, longestPumpMs = 0, pumpTotalMs = 0, stopPresses = 0;
  uint32_t forwardedInRest = 0, turns = 0, warns = 0;
  CleaningEnd ended = CleaningEnd::NONE;
  CleaningAlert lastAlert = CleaningAlert::NONE;
  bool forward = false;

  explicit Rig(CleaningControl control) {
    program.configure(MICRA, 4, control, SENSOR_MS);
  }
  CleaningView view() const { return program.status(now).view; }
  // Start and confirm the first basket, as the Web UI does in two steps.
  bool begin(bool paddleOn = false) { return program.begin(now, paddleOn) && program.confirm(now); }

  void tick(bool turnedOn = false, bool turnedOff = false) {
    CleaningInputs in;
    in.nowMs = now;
    in.on = paddle;
    in.turnedOn = turnedOn;
    in.turnedOff = turnedOff;
    in.water = machine;
    if (turnedOn && forward && program.control() != CleaningControl::LATCH) {
      if (view() == CleaningView::REST) ++forwardedInRest;
      machine = !machine;
    }
    const CleaningOutputs out = program.update(in);
    forward = out.forward;
    if (out.stopPress) {
      ++stopPresses;
      if (!failStop) machine = false;
    }
    if (out.alert != CleaningAlert::NONE) lastAlert = out.alert;
    if (out.alert == CleaningAlert::TURN) ++turns;
    if (out.alert == CleaningAlert::WARN) ++warns;
    if (out.ended != CleaningEnd::NONE) ended = out.ended;
    if (out.pump) {
      pumpRunMs += 50;
      pumpTotalMs += 50;
      if (pumpRunMs > longestPumpMs) longestPumpMs = pumpRunMs;
    } else {
      pumpRunMs = 0;
    }
  }
  void run(uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 50) {
      now += 50;
      tick();
    }
  }
  void setPaddle(bool on) {
    paddle = on;
    now += 50;
    tick(on, !on);
  }
  void press() {
    now += 50;
    tick(true, false);
  }
  // Do what the program waits for until it ends or nothing is asked.
  void barista(uint32_t limitMs = 600000) {
    for (uint32_t spent = 0; program.active() && spent < limitMs; spent += 50) {
      const CleaningStatus s = program.status(now);
      if (s.view == CleaningView::ARM && !s.confirmed) {
        if (program.control() == CleaningControl::LATCH && paddle) setPaddle(false);
        program.confirm(now);
      } else if (program.control() == CleaningControl::LATCH) {
        if ((s.view == CleaningView::ARM || s.view == CleaningView::PAUSED) && !paddle) {
          setPaddle(true);
        }
      } else if ((s.view == CleaningView::ARM || s.view == CleaningView::PRESS ||
                  s.view == CleaningView::PRESS_STOP) && forward) {
        press();
        continue;
      }
      now += 50;
      tick();
    }
  }
};

void latchFullRun() {
  Rig rig(CleaningControl::LATCH);
  CHECK(rig.program.begin(rig.now, false));
  CHECK(!rig.program.status(rig.now).confirmed);  // The first basket is confirmed too.
  rig.barista();
  CHECK(rig.ended == CleaningEnd::DONE);
  CHECK(rig.lastAlert == CleaningAlert::DONE);
  CHECK(!rig.program.active());
  CHECK(rig.longestPumpMs <= 15000);
  // 15 s + 5 × 5 s + 5 s + 10 × 5 s, within one loop tick per phase.
  CHECK(rig.pumpTotalMs >= 95000 && rig.pumpTotalMs <= 95000 + 17 * 50);
  CHECK(rig.turns == 2);  // Flush and rinse gates.
  CHECK(!rig.program.cleanerPumped());
}

void latchNeedsConfirmationOffAndHold() {
  Rig rig(CleaningControl::LATCH);
  rig.paddle = true;
  CHECK(rig.begin(true));
  rig.run(3000);
  CHECK(rig.view() == CleaningView::ARM);  // Held from before: needs OFF first.
  rig.setPaddle(false);
  rig.setPaddle(true);
  rig.run(900);
  CHECK(rig.pumpTotalMs == 0);  // Not held long enough yet.
  rig.run(200);
  CHECK(rig.view() == CleaningView::PUMP);
  // A gate refuses the paddle until the Web UI confirms the basket.
  Rig gate(CleaningControl::LATCH);
  gate.begin();
  gate.barista(60000);
  gate.run(40000);
  CHECK(gate.view() == CleaningView::ARM);
  CHECK(!gate.program.status(gate.now).confirmed);
  gate.setPaddle(false);
  gate.setPaddle(true);
  gate.run(3000);
  CHECK(gate.view() == CleaningView::ARM);
  CHECK(gate.pumpRunMs == 0);
}

void latchPauseKeepsRemainingTime() {
  Rig rig(CleaningControl::LATCH);
  rig.begin();
  rig.setPaddle(true);
  rig.run(1000 + 6000);
  rig.setPaddle(false);
  CHECK(rig.view() == CleaningView::PAUSED);
  CHECK(rig.pumpRunMs == 0);
  const uint32_t left = rig.program.status(rig.now).phaseLeftMs;
  CHECK(left > 8500 && left < 9500);
  rig.run(20000);
  CHECK(rig.program.status(rig.now).phaseLeftMs == left);
  rig.setPaddle(true);
  rig.run(1100);
  CHECK(rig.view() == CleaningView::PUMP);
}

void latchExitGesture() {
  Rig rig(CleaningControl::LATCH);
  rig.begin();
  rig.setPaddle(true);
  rig.run(3000);
  CHECK(rig.view() == CleaningView::PUMP);
  for (int i = 0; i < 3; ++i) {
    rig.setPaddle(false);
    rig.run(300);
    rig.setPaddle(true);
    rig.run(300);
    CHECK(rig.pumpRunMs == 0 || i == 0);
  }
  rig.setPaddle(false);
  CHECK(rig.ended == CleaningEnd::GESTURE);
  CHECK(rig.lastAlert == CleaningAlert::EXIT);
  CHECK(!rig.program.active());
  CHECK(rig.program.cleanerPumped());
  // Three slow flips are pauses and resumes, not an exit.
  Rig slow(CleaningControl::LATCH);
  slow.begin();
  for (int i = 0; i < 3; ++i) {
    slow.setPaddle(true);
    slow.run(1500);
    slow.setPaddle(false);
    slow.run(1500);
  }
  CHECK(slow.program.active());
}

void waitTimeouts() {
  Rig first(CleaningControl::LATCH);
  first.program.begin(first.now, false);
  first.run(CLEANING_FIRST_WAIT_MS - 1000);
  CHECK(first.program.active());
  CHECK(first.warns == 1);
  first.run(2000);
  CHECK(first.ended == CleaningEnd::TIMEOUT);
  CHECK(!first.program.cleanerPumped());

  Rig rig(CleaningControl::LATCH);
  rig.begin();
  rig.barista(60000);
  rig.run(40000);  // Finish washing; now at the flush gate.
  CHECK(rig.view() == CleaningView::ARM);
  rig.run(CLEANING_WAIT_MS - 30000);
  rig.program.confirm(rig.now);  // A slow basket change restarts the clock.
  rig.run(CLEANING_WAIT_MS - 1000);
  CHECK(rig.program.active());
  rig.run(2000);
  CHECK(rig.ended == CleaningEnd::TIMEOUT);
  CHECK(rig.program.cleanerPumped());
}

void webStopAndAbort() {
  Rig rig(CleaningControl::LATCH);
  rig.begin();
  rig.setPaddle(true);
  rig.run(3000);
  rig.program.stop(rig.now);
  rig.run(50);
  CHECK(rig.ended == CleaningEnd::STOPPED);
  CHECK(rig.pumpRunMs == 0);
  CHECK(rig.program.beginRinse(rig.now, true));
  CHECK(rig.program.status(rig.now).stage == 2);
  rig.program.abort(rig.now);
  rig.run(50);
  CHECK(rig.ended == CleaningEnd::SAFETY);
}

void reedFullRun() {
  Rig rig(CleaningControl::REED);
  rig.begin();
  rig.run(50);
  rig.barista();
  CHECK(rig.ended == CleaningEnd::DONE);
  CHECK(rig.stopPresses == 17);
  CHECK(rig.forwardedInRest == 0);
  CHECK(rig.pumpTotalMs == 0);  // Momentary never closes the pump circuit.
  CHECK(!rig.machine);
}

// A machine that starts its water on release: a long hold is not a failed start.
void reedStartsOnRelease() {
  Rig rig(CleaningControl::REED);
  rig.begin();
  rig.run(50);
  rig.paddle = true;  // The brew button stays down.
  rig.press();
  rig.machine = false;
  rig.run(3 * SENSOR_MS);
  CHECK(rig.view() == CleaningView::STARTING);
  rig.paddle = false;
  rig.run(200);
  rig.machine = true;
  rig.run(100);
  CHECK(rig.view() == CleaningView::PUMP);
  CHECK(rig.stopPresses == 0 && rig.ended == CleaningEnd::NONE);
}

void reedHoldsPressesBackDuringRest() {
  Rig rig(CleaningControl::REED);
  rig.begin();
  rig.run(50);
  rig.press();
  rig.run(16000);
  CHECK(rig.view() == CleaningView::REST);
  CHECK(!rig.machine);
  rig.press();
  CHECK(!rig.machine);
  CHECK(rig.forwardedInRest == 0);
}

void reedStopNotConfirmed() {
  Rig rig(CleaningControl::REED);
  rig.begin();
  rig.run(50);
  rig.press();
  rig.failStop = true;
  rig.run(15000 + SENSOR_MS + 200);
  CHECK(rig.view() == CleaningView::STUCK);
  CHECK(rig.lastAlert == CleaningAlert::STUCK);
  CHECK(rig.stopPresses == 1);  // Never retried blindly.
  rig.run(3000);
  CHECK(rig.stopPresses == 1);
  rig.press();  // The barista stops it.
  rig.run(100);
  CHECK(!rig.machine);
  CHECK(rig.ended == CleaningEnd::STOP_UNCONFIRMED);
}

void reedGestureLeavesWaterOff() {
  Rig idle(CleaningControl::REED);
  idle.begin();
  idle.run(50);
  idle.press();
  idle.run(250);
  idle.press();
  idle.run(250);
  idle.press();
  idle.run(100);
  CHECK(idle.ended == CleaningEnd::GESTURE);
  CHECK(!idle.machine);
  CHECK(idle.stopPresses == 0);

  Rig running(CleaningControl::REED);
  running.begin();
  running.run(50);
  running.press();
  running.run(3000);
  CHECK(running.view() == CleaningView::PUMP);
  running.press();
  running.run(250);
  running.press();
  running.run(250);
  running.press();
  running.run(100);
  CHECK(running.ended == CleaningEnd::GESTURE);
  CHECK(!running.machine);
}

void reedWebStopWaitsForTheSensor() {
  Rig rig(CleaningControl::REED);
  rig.begin();
  rig.run(50);
  rig.press();
  rig.run(3000);
  rig.program.stop(rig.now);
  rig.run(100);
  CHECK(rig.stopPresses == 1);
  CHECK(!rig.machine);
  CHECK(rig.ended == CleaningEnd::STOPPED);
}

// One stop press per stop: a Web stop, a press or the exit gesture while it
// settles never adds a second one, which would start the water again.
void reedNeverSendsASecondStopPress() {
  Rig rig(CleaningControl::REED);
  rig.begin();
  rig.run(50);
  rig.press();
  rig.failStop = true;
  rig.run(15100);
  CHECK(rig.view() == CleaningView::STOPPING);
  rig.program.stop(rig.now);
  rig.press();  // Held back: the stop press is out.
  CHECK(rig.machine);
  rig.press();
  rig.press();
  CHECK(rig.ended == CleaningEnd::GESTURE);
  CHECK(rig.stopPresses == 1);
}

// The barista's own stop press just before a pump ends settles on the sensor:
// the controller adds no press of its own, which would start the water again.
void reedBaristaStopAtPhaseEnd() {
  Rig rig(CleaningControl::REED);
  rig.begin();
  rig.run(50);
  rig.press();
  rig.run(100);
  CHECK(rig.view() == CleaningView::PUMP);
  rig.run(14800);
  rig.press();          // The machine stops...
  rig.machine = true;   // ...but the sensor still sees water.
  rig.run(300);         // The phase ends meanwhile.
  CHECK(rig.view() == CleaningView::STOPPING);
  rig.machine = false;
  rig.run(100);
  CHECK(rig.view() == CleaningView::REST);
  CHECK(rig.stopPresses == 0);
}

// A Web stop while a start settles presses only if the water did start; a
// safety stop sends the one stop press a running machine needs.
void reedStopsSettleOnTheSensor() {
  Rig started(CleaningControl::REED);
  started.begin();
  started.run(50);
  started.press();
  CHECK(started.view() == CleaningView::STARTING);
  started.program.stop(started.now);
  started.run(100);
  CHECK(started.ended == CleaningEnd::STOPPED);
  CHECK(started.stopPresses == 1);
  CHECK(!started.machine);

  Rig ignored(CleaningControl::REED);
  ignored.begin();
  ignored.run(50);
  ignored.press();
  ignored.machine = false;  // The machine missed the press.
  ignored.program.stop(ignored.now);
  ignored.run(SENSOR_MS + 100);
  CHECK(ignored.ended == CleaningEnd::STOPPED);
  CHECK(ignored.stopPresses == 0);
  CHECK(!ignored.machine);

  Rig aborted(CleaningControl::REED);
  aborted.begin();
  aborted.run(50);
  aborted.press();
  aborted.run(3000);
  CHECK(aborted.view() == CleaningView::PUMP);
  aborted.program.abort(aborted.now);
  aborted.run(50);
  CHECK(aborted.ended == CleaningEnd::SAFETY);
  CHECK(aborted.stopPresses == 1);
  CHECK(!aborted.machine);
}

void guideFullRun() {
  Rig rig(CleaningControl::GUIDE);
  rig.begin();
  rig.run(50);
  rig.barista();
  CHECK(rig.ended == CleaningEnd::DONE);
  CHECK(rig.stopPresses == 0);  // Button only: the controller never presses.
  CHECK(rig.forwardedInRest == 0);
  CHECK(!rig.machine);
}

void guideAsksForTheStopPress() {
  Rig rig(CleaningControl::GUIDE);
  rig.begin();
  rig.run(50);
  rig.press();
  rig.run(16000);
  CHECK(rig.view() == CleaningView::PRESS_STOP);
  CHECK(rig.machine);
  CHECK(rig.lastAlert == CleaningAlert::TURN);
  rig.press();
  rig.run(100);
  CHECK(!rig.machine);
  CHECK(rig.view() == CleaningView::REST);
}

}  // namespace

int main() {
  latchFullRun();
  latchNeedsConfirmationOffAndHold();
  latchPauseKeepsRemainingTime();
  latchExitGesture();
  waitTimeouts();
  webStopAndAbort();
  reedFullRun();
  reedStartsOnRelease();
  reedHoldsPressesBackDuringRest();
  reedStopNotConfirmed();
  reedGestureLeavesWaterOff();
  reedWebStopWaitsForTheSensor();
  reedNeverSendsASecondStopPress();
  reedStopsSettleOnTheSensor();
  reedBaristaStopAtPhaseEnd();
  guideFullRun();
  guideAsksForTheStopPress();
  if (failures) {
    std::cerr << failures << " failure(s)\n";
    return EXIT_FAILURE;
  }
  std::cout << "cleaning_program_host_test passed\n";
  return EXIT_SUCCESS;
}
