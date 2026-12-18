#define OPEN_BREW_BY_WEIGHT_HOST_TEST
#define OPEN_BREW_BY_WEIGHT_SAFETY_HEARTBEAT_GPIO 16
#define OPEN_BREW_BY_WEIGHT_CIRCUIT_FEEDBACK_GPIO 17

#include <cstdlib>
#include <iostream>

#include "../openBrewByWeight.cpp"

namespace {

int failures = 0;

#define CHECK(condition)                                                   \
  do {                                                                     \
    if (!(condition)) {                                                    \
      std::cerr << __func__ << ":" << __LINE__                            \
                << ": check failed: " << #condition << "\n";             \
      ++failures;                                                          \
      return;                                                              \
    }                                                                      \
  } while (false)

void releaseResources() {
  releaseSettingsPersistenceWorkerForHost();
  delete relaySafetyTimer;
  delete operationalLimitTimer;
  relaySafetyTimer = nullptr;
  operationalLimitTimer = nullptr;
  independentSafetyTimer.resetForHost();
}

void resetSafety() {
  releaseResources();
  hostMillis = 0;
  hostPinLevel.fill(HIGH);
  hostPinMode.fill(0);
  hostTrackedRelayPin = RELAY_GPIO;
  hostTrackedRelayOpenLevel = RELAY_OPEN_LEVEL;
  hostTrackedRelayClosedLevel = RELAY_CLOSED_LEVEL;
  hostRelayOpenWrites = 0;
  hostRelayClosedWrites = 0;
  hostEspTimerCreateSucceeds = true;
  hostEspTimerStartSucceeds = true;
  hostEspTimerStopSucceeds = true;
  hostGptimerCreateSucceeds = true;
  hostGptimerArmSucceeds = true;
  hostTaskWatchdogOperationsSucceed = true;
  hostTaskWatchdogConfigured = false;
  hostTaskWatchdogSubscriptions = 0;
  hostTaskWatchdogFeeds = 0;
  hostCircuitArmBeforeCommitHook = nullptr;
  resetSafetyResetGuardForHost();

  circuitClosed = false;
  relaySafetyTripped = false;
  operationalLimitTripped = false;
  circuitClosedAtMs = 0;
  operationalLimitAtArmMs = HARD_MAX_CIRCUIT_CLOSED_MS;
  firmwareModeRaw = static_cast<uint8_t>(FirmwareMode::FULL);
  relaySafetyState = RelaySafetyState::OPEN;
  relaySafetyFault = RelaySafetyFault::NONE;
  relaySafetyGeneration = 0;
  safetyEventFlags.clear(SAFETY_EVENT_CRITICAL_TASK_WATCHDOG);
  feedbackTransitionPending = false;
  feedbackExpectedClosed = false;
  feedbackTransitionStartedAtMs = 0;
  feedbackTransitionStampPending = false;
  safetyHeartbeatLevel = false;
  safetyHeartbeatToggledAtMs = 0;
  safetyEventFlags.clear(SAFETY_EVENT_SAFE_RESTART);
  platformClockReady = true;
  safetyResetStatus = SafetyResetSnapshot{};
  firmwareInitializationComplete = true;

  pinMode(RELAY_GPIO, OUTPUT);
  digitalWrite(RELAY_GPIO, RELAY_OPEN_LEVEL);
  pinMode(CIRCUIT_FEEDBACK_GPIO, INPUT_PULLUP);
  pinMode(SAFETY_HEARTBEAT_GPIO, OUTPUT);
  digitalWrite(SAFETY_HEARTBEAT_GPIO, LOW);
  taskWatchdogReady =
      configureTaskWatchdog() && subscribeCurrentTaskToWatchdog();
  relaySafetyTimersReady = initializeRelaySafetyTimer();
  CHECK(taskWatchdogReady);
  CHECK(relaySafetyTimersReady);
}

void feedback_tracks_a_healthy_close_then_detects_contact_loss() {
  resetSafety();
  CHECK(setMachineCircuitClosed(true, 5000));
  hostPinLevel[CIRCUIT_FEEDBACK_GPIO] = CIRCUIT_FEEDBACK_CLOSED_LEVEL;
  hostMillis += CIRCUIT_FEEDBACK_SETTLE_MS;
  serviceRelaySafety();
  CHECK(getRelaySafetySnapshot().state == RelaySafetyState::CLOSED);

  hostPinLevel[CIRCUIT_FEEDBACK_GPIO] = !CIRCUIT_FEEDBACK_CLOSED_LEVEL;
  serviceRelaySafety();
  const RelaySafetySnapshot relay = getRelaySafetySnapshot();
  CHECK(!relay.closed);
  CHECK(relay.state == RelaySafetyState::LOCKOUT);
  CHECK(relay.fault == RelaySafetyFault::FEEDBACK_CHANGED_UNEXPECTEDLY);
  CHECK(hostPinLevel[RELAY_GPIO] == RELAY_OPEN_LEVEL);
}

void stuck_closed_feedback_blocks_every_close_attempt() {
  resetSafety();
  hostPinLevel[CIRCUIT_FEEDBACK_GPIO] = CIRCUIT_FEEDBACK_CLOSED_LEVEL;
  CHECK(!setMachineCircuitClosed(true, 5000));
  const RelaySafetySnapshot relay = getRelaySafetySnapshot();
  CHECK(relay.state == RelaySafetyState::LOCKOUT);
  CHECK(relay.fault == RelaySafetyFault::FEEDBACK_STUCK_CLOSED);
  CHECK(hostRelayClosedWrites == 0);
  CHECK(!setMachineCircuitClosed(true, 5000));
  CHECK(getRelaySafetySnapshot().fault ==
        RelaySafetyFault::FEEDBACK_STUCK_CLOSED);
}

void compatibility_long_hold_retains_feedback_supervision() {
  resetSafety();
  firmwareModeRaw = static_cast<uint8_t>(FirmwareMode::COMPATIBILITY);
  CHECK(setMachineCircuitClosed(true));
  hostPinLevel[CIRCUIT_FEEDBACK_GPIO] = CIRCUIT_FEEDBACK_CLOSED_LEVEL;
  hostMillis += 90000;
  serviceRelaySafety();
  CHECK(getRelaySafetySnapshot().closed);
  CHECK(getRelaySafetySnapshot().hardLimitMs == 0);
  CHECK(!independentSafetyTimer.running() && !relaySafetyTimer->active);
  hostPinLevel[CIRCUIT_FEEDBACK_GPIO] = !CIRCUIT_FEEDBACK_CLOSED_LEVEL;
  serviceRelaySafety();
  CHECK(!getRelaySafetySnapshot().closed);
  CHECK(getRelaySafetySnapshot().state == RelaySafetyState::LOCKOUT);
  CHECK(getRelaySafetySnapshot().fault == RelaySafetyFault::FEEDBACK_CHANGED_UNEXPECTEDLY);
  CHECK(!setMachineCircuitClosed(true));
}

void missing_close_feedback_opens_and_locks_out() {
  resetSafety();
  CHECK(setMachineCircuitClosed(true, 5000));
  hostMillis += CIRCUIT_FEEDBACK_SETTLE_MS;
  serviceRelaySafety();
  const RelaySafetySnapshot relay = getRelaySafetySnapshot();
  CHECK(!relay.closed);
  CHECK(relay.state == RelaySafetyState::LOCKOUT);
  CHECK(relay.fault == RelaySafetyFault::FEEDBACK_FAILED_TO_CLOSE);
}

void heartbeat_is_emitted_only_after_healthy_loop_epochs() {
  resetSafety();
  serviceSafetyHeartbeat(true);
  CHECK(hostPinLevel[SAFETY_HEARTBEAT_GPIO] == LOW);
  hostMillis += SAFETY_HEARTBEAT_TOGGLE_MS;
  serviceSafetyHeartbeat(true);
  CHECK(hostPinLevel[SAFETY_HEARTBEAT_GPIO] == HIGH);
  serviceSafetyHeartbeat(false);
  CHECK(hostPinLevel[SAFETY_HEARTBEAT_GPIO] == LOW);
}

void gptimer_open_does_not_false_stuck_closed_before_settle() {
  resetSafety();
  CHECK(setMachineCircuitClosed(true, 5000));
  hostPinLevel[CIRCUIT_FEEDBACK_GPIO] = CIRCUIT_FEEDBACK_CLOSED_LEVEL;
  hostMillis += CIRCUIT_FEEDBACK_SETTLE_MS;
  serviceRelaySafety();
  CHECK(getRelaySafetySnapshot().state == RelaySafetyState::CLOSED);

  hostMillis += 5000;
  independentSafetyTimer.serviceForHost();
  CHECK(!getRelaySafetySnapshot().closed);
  CHECK(getRelaySafetySnapshot().state == RelaySafetyState::TRIPPED);

  serviceRelaySafety();
  CHECK(getRelaySafetySnapshot().fault !=
        RelaySafetyFault::FEEDBACK_STUCK_CLOSED);

  hostMillis += CIRCUIT_FEEDBACK_SETTLE_MS;
  serviceRelaySafety();
  const RelaySafetySnapshot afterSettle = getRelaySafetySnapshot();
  CHECK(afterSettle.state == RelaySafetyState::LOCKOUT);
  CHECK(afterSettle.fault == RelaySafetyFault::FEEDBACK_STUCK_CLOSED);
}

}  // namespace

int main() {
  feedback_tracks_a_healthy_close_then_detects_contact_loss();
  stuck_closed_feedback_blocks_every_close_attempt();
  compatibility_long_hold_retains_feedback_supervision();
  missing_close_feedback_opens_and_locks_out();
  heartbeat_is_emitted_only_after_healthy_loop_epochs();
  gptimer_open_does_not_false_stuck_closed_before_settle();
  releaseResources();
  std::cout << "External machine circuit safety: 6 tests, " << failures
            << " failures\n";
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
