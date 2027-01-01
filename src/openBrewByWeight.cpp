/*
  Open Brew by Weight controller firmware

  An activator on ACTIVATOR_GPIO (paddle, switch, or another compatible
  mechanism) reports user intention. The stopper is the sole controller of the
  machine circuit (the intercepted brew-switch contact that makes the machine
  run) through a normally-open relay.

  Activator ON  (control closed) -> GPIO LOW
  Activator OFF (control open)   -> GPIO HIGH
  Relay de-energized             -> machine circuit open (safe state)

  LAYER: Stopper (orchestrator)
  -----------------------------
  This translation unit wires brew, cup, scale, and the generic machine façade.
  It must keep responsibilities decoupled:

  - The activator reads GPIO and translates it to UserIntent / MachineIntention.
    The stopper talks to Machine only through that abstract façade
    (machinePollIntention, machineRequestStart/Stop, machineRunState,
    MachineSense, machineSetActivatorDriveAllowed). It must NOT include
    paddle/momentary specialization headers, branch on machine type, or know
    reed/pulse/PaddleMode internals.
  - Paddle logic stays in OpenBrewByWeightMachinePaddle*; momentary in
    OpenBrewByWeightMachineMomentary*. Run state is owned only by each type's
    *State* file. Brew / cup / scale / guards likewise never talk to switch
    or paddle details — if a guard uses paddle- or momentary-specific code,
    that is a layer bug.
  - Brew, cup, and scale do not call each other; this file polls machine once
    per loop, builds GuardInputs, pushes MachineSense and activator-drive
    permission, and applies scale/cup effects. Guards never call machine.

  Author: Felipe Urzúa <cheerpipe@gmail.com>
  https://github.com/Cheerpipe/Open-Brew-by-Weight
  Released under the GNU Affero General Public License v3.0.
*/

#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
#ifdef LOG_LOCAL_LEVEL
#undef LOG_LOCAL_LEVEL
#endif
#define LOG_LOCAL_LEVEL ESP_LOG_DEBUG
#include <esp_log.h>
#endif

#include "OpenBrewByWeightPowerManagement.h"

#if defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
#include "tests/open_brew_by_weight_host_stubs.h"
#else
#include <EspressoScaleBLE.h>
#include "OpenBrewByWeightBleRuntime.h"
#include <freertos/FreeRTOS.h>
#include <esp_freertos_hooks.h>
#include <esp_timer.h>
#include <soc/gpio_reg.h>
#include <soc/soc.h>
#include <bit>
#include <cmath>
#include "OpenBrewByWeightNetwork.h"
#include "OpenBrewByWeightOta.h"
#include "OpenBrewByWeightPersistence.h"
#include "OpenBrewByWeightDurableStores.h"
#include "OpenBrewByWeightRecovery.h"
#endif

#include "OpenBrewByWeightDomain.h"
#include "OpenBrewByWeightShotPredictor.h"
#include "OpenBrewByWeightAuditLog.h"
#include "OpenBrewByWeightLastWords.h"
#include "OpenBrewByWeightOutboundAdmission.h"
#include "OpenBrewByWeightSettingsWriteAdmission.h"
#include "OpenBrewByWeightFirmwareMode.h"
#include "machine/OpenBrewByWeightMachineIntegration.h"
#include "machine/OpenBrewByWeightLaMarzoccoTiming.h"
#include "OpenBrewByWeightIntegrationState.h"
#include "OpenBrewByWeightDebugExport.h"
#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
#include "OpenBrewByWeightBleScanPersistence.h"
#endif
#include "OpenBrewByWeightBuzzer.h"
#include "OpenBrewByWeightAlert.h"
#include "OpenBrewByWeightSettings.h"
#include "OpenBrewByWeightAlertChannel.h"
#include "OpenBrewByWeightAlertTone.h"
#include "OpenBrewByWeightPresets.h"
#include "OpenBrewByWeightBbwLearning.h"
#include "OpenBrewByWeightBbwQuickStart.h"
#include "OpenBrewByWeightSerialCli.h"
#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
#define Serial usbConsole
#endif
#include <OpenBrewByWeightVersion.h>
#include "OpenBrewByWeightHardwareTimer.h"
#include "OpenBrewByWeightResetGuard.h"
#include "OpenBrewByWeightRecoveryGesture.h"
#include "OpenBrewByWeightResetHistoryStore.h"
#include "OpenBrewByWeightSafety.h"
#include "OpenBrewByWeightActivationStores.h"
#include "OpenBrewByWeightShotLog.h"
#include "OpenBrewByWeightCorridor.h"
#include "OpenBrewByWeightShotCurve.h"
#include "OpenBrewByWeightLastShot.h"
#include "OpenBrewByWeightTime.h"
#include "OpenBrewByWeightScheduledRestart.h"
#include "OpenBrewByWeightWatchdog.h"
#include "OpenBrewByWeightHwmon.h"
#include "OpenBrewByWeightTaskProfiler.h"
#include "OpenBrewByWeightScaleProfiler.h"
#include "OpenBrewByWeightShotTrace.h"
#include "OpenBrewByWeightShotTracePool.h"
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
#include <esp32s3/rom/cache.h>
#include <esp_cache.h>
#include <esp_cpu_utils.h>
#include <esp_debug_helpers.h>
#include <esp_memory_utils.h>
#include <freertos/freertos_debug.h>
#include <xtensa_context.h>
#endif
#include "OpenBrewByWeightTaskMutex.h"
#include "OpenBrewByWeightScheduling.h"
#include "OpenBrewByWeightPsram.h"
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
#include "OpenBrewByWeightJsonArena.h"
#endif
#include "OpenBrewByWeightHardware.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <new>
#include <stdlib.h>

using namespace openbrewbyweight;

#include "OpenBrewByWeightScaleWorker.h"
#include "OpenBrewByWeightRfCoex.h"

// ---------------------------------------------------------------------------
// Control timing
// ---------------------------------------------------------------------------

constexpr uint32_t CONTROL_STATUS_REFRESH_WAIT_MS = 50;
constexpr uint32_t LOOP_NO_SCALE_DELAY_MS = 5;
// Persist blob is PSRAM BSS, not a 3 KiB stack local. Keep headroom for
// Preferences / TWDT on the flash-writing task (stack stays internal). The
// stack-depth gate bounds its NVS and shot pool paths at about 4.6 KiB.
constexpr uint32_t SETTINGS_PERSIST_TASK_STACK_SIZE = 5120;
constexpr uint32_t SCALE_STOP_RETRY_INTERVAL_MS = 250;
constexpr uint32_t SCALE_STOP_RETRY_WINDOW_MS = 5000;
// After an accepted timer start: when the scale's timer is first read, how much
// later again, and how old a reading may be.
constexpr uint32_t SCALE_TIMER_CHECK_DELAY_MS = 300, SCALE_TIMER_CHECK_SPAN_MS = 1200,
                   SCALE_TIMER_CHECK_FRESH_MS = 500;
constexpr uint8_t SCALE_STOP_MAX_ATTEMPTS = 3;
constexpr uint32_t MAINTENANCE_LEASE_SETTLE_MS = 100;
constexpr uint32_t RUNTIME_PERSIST_RETRY_MS = 500;
constexpr uint32_t SHOT_STORE_PERSIST_RETRY_MS = 500;
constexpr uint32_t PLANNED_RESTART_RECORD_WAIT_MS = 30000;
constexpr uint32_t PERSIST_IO_RETRY_MAX_MS = 30000;
constexpr uint32_t RUNTIME_PERSIST_DEBOUNCE_MS = 300;
constexpr uint32_t SETTINGS_PERSIST_IDLE_WAIT_MS = 1000;
constexpr UBaseType_t PERSISTENCE_WORK_QUEUE_DEPTH = 4;
// Pin control/BLE/LED work with the control task (loopTask) on APP_CPU (core 1).
// network_manager is pinned to PRO_CPU (core 0) in OpenBrewByWeightNetwork.cpp.
constexpr BaseType_t CONTROL_TASK_CORE = 1;
constexpr uint32_t CONTROL_TASK_STACK_SIZE = 8192;
constexpr BaseType_t PERSISTENCE_TASK_CORE = 0;
static_assert(SCALE_WORKER_TASK_CORE == CONTROL_TASK_CORE,
              "Scale worker must stay pinned with the control/BLE task");

static_assert(SCALE_WORKER_STALE_MS > ACTIVATOR_DEBOUNCE_MS &&
                  SCALE_WORKER_STALE_MS < HARD_MAX_CIRCUIT_CLOSED_MS,
              "Scale worker stale timeout must be useful and safety-bounded");
static_assert(FLASH_IO_CONTROL_LOCK_TIMEOUT_MS * 20U <
                  TASK_WATCHDOG_TIMEOUT_MS,
              "Control flash lock must stay well under the task watchdog");
static_assert(BLE_CONNECT_TIMEOUT_MS + SCALE_ATT_TIMEOUT_MS <
                  TASK_WATCHDOG_TIMEOUT_MS,
              "GAP connect plus one ATT wait must fit under the task watchdog");
static_assert(BLE_DISCOVER_TIMEOUT_MS < TASK_WATCHDOG_TIMEOUT_MS,
              "GATT discovery must fit under the task watchdog");
static_assert(SCALE_STREAM_GAP_MS < MAX_AUTOMATION_WEIGHT_AGE_MS,
              "Stream gaps must stay below the 1 s STALE window");
static_assert(CONTROL_STATUS_REFRESH_WAIT_MS >= 20U &&
                  CONTROL_STATUS_REFRESH_WAIT_MS <= 50U,
              "GET snapshot wait must cover one control tick without hanging httpd");

// ---------------------------------------------------------------------------
// Persistent storage and the weight-trend window
// ---------------------------------------------------------------------------

static_assert(MAX_SHOT_DATAPOINTS * 0.1f >
                  ACCIDENTAL_TOUCH_REFERENCE_LAG_S + ACCIDENTAL_TOUCH_FLOW_WINDOW_S,
              "Shot trajectory must span the touch reference window at 10 Hz");

bool emitAlert(AlertEvent event, uint32_t cycleId = 0, bool scaleTone = false);
void emitImmediateCommandAlertIfBuzzer(AlertEvent event);

enum class TimerStopResult : uint8_t {
  NOT_REQUIRED,
  NOT_ATTEMPTED,
  PENDING,
  WRITE_SUCCEEDED,
  WRITE_FAILED
};

struct ShotTrajectory {
  uint32_t startMs = 0;
  float expectedEndS = NO_CUT_PREDICTION_S;
  float weight[MAX_SHOT_DATAPOINTS] = {};
  float timeS[MAX_SHOT_DATAPOINTS] = {};
  size_t datapoints = 0;
  bool automaticBrew = false;
};

// Shot trace one-shot evaluations per cycle.
constexpr uint8_t TRACE_LATCH_SLOW_WINDOW = 1, TRACE_LATCH_PADDLE = 2,
                  TRACE_LATCH_PROTECTION = 4, TRACE_LATCH_OVER_LINE = 8;

struct CycleSession {
  bool active = false;
  bool automaticEnabled = false;
  bool bbwProtectionEnabled = false;
  bool startedWithScale = false;
  bool scaleWasLost = false;
  bool timerStartCommandQueued = false;
  bool remoteTimerStarted = false;
  bool remoteTimerStartSettled = false;
  bool remoteTimerStuck = false;  // Accepted, yet the scale's timer never moved.
  uint32_t timerCheckGeneration = 0;  // Connection being checked; 0 = no check.
  uint32_t timerCheckMs = 0;          // Scale timer at timerCheckAtMs.
  uint32_t timerCheckAtMs = 0;
  bool stopTimerRequested = false;
  bool stopTimerCommandQueued = false;
  bool receivedFreshWeightInCycle = false;
  bool calibrationEligible = false;
  DripLearnNote calibrationLoss = DripLearnNote::NONE;  // NONE again after a re-tare.
  uint32_t calibrationLostAtMs = 0;
  bool hasWeightAnchor = false;
  bool directStopPending = false;
  bool awaitingPostTareBaseline = false;
  bool postTareReadingSeen = false;  // A reading arrived after the tare write.
  TimerStopResult timerStopResult = TimerStopResult::NOT_REQUIRED;
  WeightControlState weightControlState = WeightControlState::INACTIVE;
  EndReason directStopReason = EndReason::NONE;
  uint8_t stopTimerAttempts = 0;
  uint8_t thresholdConfirmations = 0;
  uint8_t recoveryConfirmations = 0;
  uint32_t id = 0;
  uint32_t scaleDisconnectSequenceAtStart = 0;
  uint32_t weightSequenceAtStart = 0;
  uint32_t ownedConnectionGeneration = 0;
  uint32_t startedAtMs = 0;
  uint32_t circuitClosedAtMs = 0;
  // Mirror of rinseClock.startedAtMs after the stopper accepts. Tests only.
  uint32_t rinseStartedAtMs = 0;
  // Activator hold that took a running rinse over (0 = none).
  uint32_t rinseTakeoverAtMs = 0;
  // Paddle OFF that turned the hold into this rinse; opens the double flick.
  uint32_t rinseFlickedAtMs = 0;
  bool standbyAfterRinse = false;  // A second flick asked for it.
  bool rinseSkipped = false;  // The machine's own rinse is off: a plain flick.
  uint32_t postTareBaselineDeadlineMs = 0;
  uint32_t stopTimerRetryDeadlineMs = 0;
  uint32_t stopTimerLastAttemptMs = 0;
  uint32_t lastAcceptedWeightAtMs = 0;
  uint32_t lastAcceptedPacketSequence = 0;
  uint32_t lastThresholdAtMs = 0;
  uint32_t lastThresholdPacketSequence = 0;
  uint32_t lastThresholdConnectionGeneration = 0;
  uint32_t recoveryLastAtMs = 0;
  uint32_t recoveryLastPacketSequence = 0;
  uint32_t firstDropMs = 0;
  float scaleBaselineG = 0.0f;
  bool scaleBaselineReady = false;
  float lastAcceptedWeightG = 0.0f;
  float recoveryLastWeightG = 0.0f;
  bool retareEnded = false;
  bool bbwProtectionEnded = false;
  bool flowDuringRetare = false;
  uint32_t retareFlowFirstDetectedAtMs = 0;
  bool retarePerformed = false;
  uint32_t retareAtMs = 0;
  uint32_t retareRequestId = 0;
  uint32_t appliedTareRequestId = 0;
  uint32_t tareCaptureBoundary = 0;
  float preTareWeightG = NAN;  // Control-approved load the last tare zeroed.
  // Subtracted from shot weights: the load a missed start tare left, or minus
  // the coffee already weighed once that tare lands late.
  float softwareZeroG = 0.0f;
  uint32_t lateTareSequence = 0;  // Held first packet of a late start zero.
  float lateTareDroppedZeroG = 0.0f;  // Restored if the "late zero" was a lift.
  uint32_t tareConnectionGeneration = 0;
  bool retareDisabled = false;
  bool firstDropsBeepSent = false;
  bool firstDropObserved = false;
  bool retareEffectPending = false;
  WeightSample retareZeroSample = {};
  uint32_t retareZeroCaptureSequence = 0;
  FirstFlowState firstFlow = {};
  ControlSource source = ControlSource::NONE;
  CycleConfigSnapshot config = {};
  corridor::CorridorState cut = {};  // Smooth-cut parameters and flow estimator.
  // Shot-end prediction: hero tint and the scale-loss deadline.
  predictor::ShotPredictor predictor = {};
  int32_t predictorQpX100 = 0;  // Preset plateau flow; 0 = no history.
  predictor::FlowShape predictorShape = {};  // Preset's learned flow shape.
  EndReason endReason = EndReason::NONE;
  bool extractionExtended = false;
  bool slowExtractionExtended = false;
  bool targetReachedEarly = false;
  uint8_t traceLatches = 0;  // TRACE_LATCH_*
  uint32_t targetReachedAtMs = 0;
  bool autoToManualGuardArmed = false;
  bool autoToManualGuardEnforced = false;
  uint32_t autoToManualGuardDeadlineAtMs = 0;
  uint8_t scaleLossSource = 0; bool scaleLossBlind = false;  // deadline source; no trusted arrival
  uint8_t activePresetId = 0;
  char activePresetName[SHOT_PRESET_NAME_CAPACITY] = {};
  uint16_t activePresetDoseDg = 0;  // Snapshot at cycle start; 0 = unknown.
  char scaleName[SCALE_FRIENDLY_NAME_MAX_LEN + 1] = {};
  bool cupRemovedPending = false;
  AccidentalTouchPhase accidentalTouchPhase = AccidentalTouchPhase::STARTUP;
  AccidentalTouchClass accidentalTouchClass = AccidentalTouchClass::OK;
  bool accidentalTouchHolding = false;
  TouchStopEvidence touchStop = {};
  uint8_t accidentalTouchPendingCount = 0;
  float accidentalTouchPendingG[ACCIDENTAL_TOUCH_SUSTAINED_SAMPLES] = {};  // residuals
  uint32_t accidentalTouchHeldSinceMs = 0;
  float accidentalTouchEpochS = 0.0f;  // trend start: last accepted level shift
};

struct PendingShotFinalize {
  uint8_t bbwAlgorithm = static_cast<uint8_t>(BbwAlgorithm::LINEAR_EWMA);
  uint8_t bbwAlpha = 100;
  uint8_t bbwProfileVersion = BBW_PROFILE_VERSION;
  uint32_t bbwLearningGeneration = 0;
  uint32_t scaleConnectionGeneration = 0;
  bool scaleBaselineReady = false;
  bool bbwLearningApplied = false;
  DripLearnNote dripLearnNote = DripLearnNote::NONE;
  DripLearnNote calibrationLoss = DripLearnNote::NONE;
  int32_t calibrationLostMs = INT32_MIN;  // Since the circuit closed.
  bool pending = false;
  bool curveBreakPending = false;
  uint32_t curveLastSequence = 0;
  bool offsetAnalysis = false;
  bool logEligible = false;
  uint32_t endedAtMs = 0;
  uint32_t endedAtUtcSec = 0;
  int16_t endedAtOffsetMinutes = 0;
  bool endedAtHasWallTime = false;
  uint32_t dripDelayMs = DEFAULT_DRIP_DELAY_MS;  // minimum hold
  bool bullseyeEligible = false;  // an On recipe weight cut
  uint16_t dripSettleMs = DEFAULT_DRIP_SETTLE_MS;
  uint16_t dripMaxWaitMs = DEFAULT_DRIP_MAX_WAIT_MS;
  uint32_t endedWeightSequence = 0;
  uint32_t cycleStartedAtMs = 0;
  uint32_t bootId = 0;
  uint16_t durationDs = 0;
  uint16_t firstDropDs = SHOT_LOG_METRIC_MISSING;
  uint16_t tareAtDs = SHOT_LOG_METRIC_MISSING;
  uint16_t goalWeightDg = DEFAULT_GOAL_WEIGHT_DG;
  float weightOffsetG = DEFAULT_WEIGHT_OFFSET_G;
  float scaleBaselineG = 0.0f;
  float softwareZeroG = 0.0f;
  bool startedWithScale = false;
  bool timerOnly = false;
  bool automaticBrew = false;
  StopperState finalState = StopperState::READY;
  EndReason endReason = EndReason::NONE;
  bool extractionGuardEnabled = false;
  bool extractionExtended = false;
  bool slowExtractionGuardEnabled = false;
  bool slowExtractionExtended = false;
  // Cut parameters in force for the shot (the record's snapshot).
  uint16_t fastMarginDg = DEFAULT_FAST_MARGIN_DG;
  uint16_t slowMarginDg = DEFAULT_SLOW_MARGIN_DG;
  uint32_t fastBeforeMs = DEFAULT_FAST_BEFORE_MS;
  uint32_t slowAfterMs = DEFAULT_SLOW_AFTER_MS;
  uint32_t wallMs = DEFAULT_OPERATIONAL_WALL_MS;
  uint32_t fastRampMs = 0, slowRampMs = 0;
  uint8_t fastCurve = 0, slowCurve = 0;  // corridor::RAMP_CURVES index
  uint8_t fastCurveHardnessPct = 0, slowCurveHardnessPct = 0;
  int32_t rateAtStopX100 = 0;  // q-hat at the stop command; 0 = invalid.
  bool channeling = false;
  uint8_t scaleLossSource = 0;
  bool scaleLossBlind = false;
  int32_t cutStopMs = 0, cutLineDg = 0;  // exact weight cut; 0 = none latched
  uint32_t protectionMs = DEFAULT_BBW_PROTECTION_MS;
  bool lastKnownWeightValid = false;
  float lastKnownWeightG = 0.0f;
  // Plausible post-stop tail collected during the drip hold; the final
  // weight is the last median of its ring of samples, never below a settle.
  float tailG[POST_STOP_TAIL_SAMPLE_COUNT] = {};
  uint32_t tailAtMs[POST_STOP_TAIL_SAMPLE_COUNT] = {};
  uint8_t tailCount = 0;
  uint8_t dripSettles = 0;   // settles the hold has noted
  float tailMaxG = 0.0f;
  float tailMedianG = NAN;   // the ring's median; NAN until it first fills
  float tailSettledG = NAN;  // the highest of those medians since the last settle
  uint32_t tailMedianAtMs = 0;  // when the cup held tailMedianG
  float tailFloorG = NAN;       // the highest median no load explains
  float tailPlateauG = NAN;  // the median the drip last rose to
  uint32_t tailPlateauAtMs = 0;
  uint32_t dripSettleAtMs = 0;  // tailPlateauAtMs of the last one
  float dripSettleG = NAN;      // the highest yield a settle noted
  uint32_t tailRefAtMs = 0;  // when the cup held lastKnownWeightG
  int32_t tailRateX100 = 0;  // rate the drip ceiling trusts; 0 = the highest one
  uint8_t tailRefusalsLogged = 0;  // 1 above the drip ceiling, 2 too low
  uint8_t activePresetId = 0;
  char activePresetName[SHOT_PRESET_NAME_CAPACITY] = {};
  uint16_t targetTempDeciC = 0;  // Machine target at the shot's end; 0 = none.
  uint16_t activePresetDoseDg = 0;
  char scaleName[SCALE_FRIENDLY_NAME_MAX_LEN + 1] = {};
  uint32_t cycleId = 0;
  bool retarePerformed = false;
  bool autoToManualGuardEnabled = false;
  bool autoToManualGuardEnforced = false;
  bool autoToManualGuardArmed = false;
  uint32_t autoToManualGuardRemainingMs = 0;
  bool noScaleShotGuardEnabled = false;
  bool noScaleShotGuardArmed = false;
  uint8_t noScaleBbwMode = static_cast<uint8_t>(NoScaleBbwMode::OFF);
  char scaleProtocol[20] = "none";
  ShotCurveRecord curve = {};
};

struct CycleWallTime {
  uint32_t endedAtMs = 0;
  uint32_t utcSec = 0;
  int16_t offsetMinutes = 0;
  bool available = false;
};

struct MaintenanceLease {
  bool active = false;
  bool forwarded = false;
  bool applyRuntimeOnSuccess = false;
  uint32_t id = 0;
  uint32_t startedAtMs = 0;
  WebCommand command = {};
};

// ---------------------------------------------------------------------------
// Application state and input state
// ---------------------------------------------------------------------------

#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
BleScanPersistedSettings bleScanPersistedSettings;
#endif

StopperState stopperState = StopperState::REQUIRES_OFF;
ShotTrajectory shot;
CycleSession session;
OPEN_BREW_BY_WEIGHT_PSRAM_BSS PendingShotFinalize pendingFinalize;
OPEN_BREW_BY_WEIGHT_PSRAM_BSS PersistedLastShot homeCycleResult;
uint32_t homeCycleResolvedAtMs = 0;
RuntimeConfig runtimeConfig;

CycleWallTime captureCycleWallTime() {
  CycleWallTime result;
  result.endedAtMs = millis();
  const TimeStatusSnapshot clock = g_wallClock.snapshot(result.endedAtMs);
  if (clock.utcSec != 0) {
    result.utcSec = clock.utcSec;
    (void)timeZoneOffsetAtOrUtc(runtimeConfig.timezoneId, clock.utcSec,
                                  result.offsetMinutes);
    result.available = true;
  }
  return result;
}
uint32_t cupSettingsGeneration = 1;
uint32_t idleTareSettingsGeneration = 1;
PowerPolicy powerPolicy;
TaskMutex bullseyeConfigMux;
OPEN_BREW_BY_WEIGHT_PSRAM_BSS BullseyeMelodyConfig bullseyeMelodyConfig
    OBBW_GUARDED_BY(bullseyeConfigMux);
OPEN_BREW_BY_WEIGHT_PSRAM_BSS BullseyeMelodyConfig stagedBullseyeMelodyConfig
    OBBW_GUARDED_BY(bullseyeConfigMux);
uint32_t stagedBullseyeRequestId OBBW_GUARDED_BY(bullseyeConfigMux) = 0;
LocalBuzzer localBuzzer;
ShotPresetBank presetBank;
// All-zero defaults; touched at shot start/finalize and once per publish.
OPEN_BREW_BY_WEIGHT_PSRAM_BSS BbwLearningBank bbwLearningBank;
// Control-owned drip quick start; the settings_persist worker writes the
// staged copy.
TaskMutex bbwQuickStartMux;
QuickStartRecord bbwQuickStart;
QuickStartRecord bbwQuickStartStaged OBBW_GUARDED_BY(bbwQuickStartMux);
bool bbwQuickStartPersistPending OBBW_GUARDED_BY(bbwQuickStartMux) = false;
bool bbwQuickStartPersistFailLatched = false;  // persist worker only
void stageBbwQuickStart();
void armBbwQuickStart(const ShotPreset &preset, bool userSet);
bool learnPendingBbw(PendingShotFinalize &snapshot, float finalWeightG,
                     bool postDripWeightValid);
// Staged copy of bbwLearningBank for the settings_persist worker;
// saveBbwLearning sets its header.
TaskMutex bbwLearningMux;
OPEN_BREW_BY_WEIGHT_PSRAM_BSS BbwLearningRecord bbwLearningStaged OBBW_GUARDED_BY(bbwLearningMux);
bool bbwLearningPersistPending OBBW_GUARDED_BY(bbwLearningMux) = false;
bool bbwLearningPersistFailLatched = false;  // persist worker only
void stageBbwLearning();
uint32_t shotStatisticsEpochNow();
LastCycleSummary lastCycle;
// The retained ring is task-only. A priority-inheriting mutex avoids disabling
// interrupts while HTTP/CLI readers copy records from PSRAM.
TaskMutex debugLogMutex;
// Debug events are not a flash DMA source and are not added from an ISR.
OPEN_BREW_BY_WEIGHT_PSRAM_BSS DebugRingBuffer debugLog OBBW_GUARDED_BY(debugLogMutex);
// Curated audit latch: classified rare events only, guarded by the same mutex
// as the common ring so logEmitDetail captures both in one critical section.
OPEN_BREW_BY_WEIGHT_PSRAM_BSS AuditLogLatch auditLog OBBW_GUARDED_BY(debugLogMutex);
// Every warning and error, whatever the ring keeps, for the next boot
// (OpenBrewByWeightLastWords.h); noted under debugLogMutex once armed.
OPEN_BREW_BY_WEIGHT_PSRAM_NOINIT LastWords lastWords;
uint32_t lastWordsSequence = 0;
bool lastWordsArmed = false;
// Audit flush bookkeeping: the worker drains records the latch marked
// pending; the timestamp opens the 2 s batching window on the first pending
// record so short bursts coalesce into one header commit.
uint32_t auditFlushPendingSinceMs = 0;
bool auditFlushBusy = false;
LogLevel serialLogLevel = LogLevel::NONE;
LogLevel ringRetainLogLevel = LogLevel::NONE;
// Serializes complete RAM-store operations across control and NetworkService;
// every durable write remains owned by the existing store/flash path.
TaskMutex shotStoreMutex;
// Working copies: NVS/partition I/O copies through internal flash scratch
// first. Safe in PSRAM BSS because putBytes/erase/write never DMA these.
// ActivationStores is the single owner of the two activation ring stores;
// the aliases below keep every existing call site and test working against
// that owner. Static-init order is safe: PSRAM BSS plus references bound to
// constant addresses. The curve cache is RAM only, under the same mutex.
// Its boot id is written once, at boot, and needs no lock.
OPEN_BREW_BY_WEIGHT_PSRAM_BSS ActivationStores activationStores;
ShotLog &shotLog OBBW_GUARDED_BY(shotStoreMutex) = activationStores.shotLog;
HistoryLog &historyLog OBBW_GUARDED_BY(shotStoreMutex) = activationStores.historyLog;
OPEN_BREW_BY_WEIGHT_PSRAM_BSS ShotCurveCache shotCurves OBBW_GUARDED_BY(shotStoreMutex);
OPEN_BREW_BY_WEIGHT_PSRAM_BSS ShotCurveSampler shotCurveSampler;

void markShotCurveBreak() {
  if (session.active) shotCurveSampler.markBreak();
  else if (pendingFinalize.pending) pendingFinalize.curveBreakPending = true;
}
// Same PSRAM-safe working-copy contract as ActivationStores above: NVS I/O
// goes through the internal flash scratch and mutations hold shotStoreMutex.
OPEN_BREW_BY_WEIGHT_PSRAM_BSS LastShotStore lastShotStore OBBW_GUARDED_BY(shotStoreMutex);
const PersistedLastShot &persistedLastShot OBBW_GUARDED_BY(shotStoreMutex) = lastShotStore.get();
const PersistedLastShot &persistedLastGoodShot OBBW_GUARDED_BY(shotStoreMutex) =
    lastShotStore.getGood();
bool lastShotNvsDirty OBBW_GUARDED_BY(shotStoreMutex) = false;
bool controllerStartedPending = false;
uint32_t shotStorePersistRetryAtMs = 0;
uint32_t shotStorePersistIoRetryMs = 0;
std::atomic<uint32_t> shotStoreDirtyGeneration{0};
uint32_t shotStoreObservedDirtyGeneration = 0;

bool noScaleShotGuardArmed = true;
uint32_t noScaleShotGuardActivityAtMs = 0;
bool noScaleShotGuardScaleWasAvailable = false;
bool noScaleShotGuardHold = false;
uint32_t noScaleShotGuardHoldAtMs = 0;
bool noScaleGuardHistoryPending = false;
bool noScaleShotGuardNeedsFreshActivator = false;
bool noScaleRequireBypassReady = false;
bool noScaleRequireBypassHoldSeen = false;
uint8_t noScaleRequireBypassCycles = 0;
uint32_t noScaleRequireBypassStartedAtMs = 0;
bool noScaleRequireBypassCompletedThisLoop = false;
bool cupStartGuardHold = false;
uint32_t cupStartGuardHoldAtMs = 0;
bool machineWakePassthroughActive = false;
uint32_t machineWakeStartedAtMs = 0;
bool machineWakeGestureConsumedThisLoop = false;
MachineBackflushSnapshot backflushObservation;
MachineBackflushPermit backflushPermit;
uint32_t backflushRelayGeneration = 0, backflushSequence = 0, backflushReadyAlertEpisode = 0;
const char *backflushStopReason = "none";
// Guided cleaning: the program, the forward bit drive permission reads, and
// what the newest Full clean record says (rebuilt from History at boot).
CleaningProgram cleaning;
bool cleaningForward = false, cleaningRinseNeeded = false, cleaningDatePending = false;
uint32_t cleaningStartedAtMs = 0, cleaningLastUtc = 0, cleaningEndedAtMs = 0;
uint8_t cleaningLoggedStage = 0;
CleaningView cleaningLoggedView = CleaningView::IDLE;
CleaningEnd cleaningLastEnd = CleaningEnd::NONE;
// Boot-scoped master switch: FULL by default, COMPATIBILITY only when the
// persisted fwmode record says so. setup() assigns it once; nothing else
// writes it (toggling persists the record and restarts instead).
uint8_t firmwareModeRaw = static_cast<uint8_t>(openbrewbyweight::FirmwareMode::FULL);

float currentWeight = 0.0f;
uint32_t currentWeightReceivedAtMs = 0;
uint32_t currentWeightSequence = 0;
uint32_t currentWeightConnectionGeneration = 0;
float observedWeight = 0.0f;
uint32_t observedWeightReceivedAtMs = 0;
uint32_t observedWeightSequence = 0;
uint32_t observedWeightConnectionGeneration = 0;
WeightStreamState weightStreamState = WeightStreamState::NO_SAMPLE;
uint32_t nextCycleId = 1;
QueueHandle_t webCommandQueue = nullptr;
// Snapshot of ring overwrites (producers serialize on debugLogMutex).
uint32_t debugLogDroppedSnapshot = 0;
bool pendingCupRemovedSettle = false;
uint32_t scaleRecoveredStaleCount = 0;
uint32_t scaleRecoveredStaleMs = 0;
bool recoverableStaleOpen = false;
uint32_t recoverableStaleStartedAtMs = 0;
uint32_t recoverableStaleDisconnectSequence = 0;
uint32_t recoverableStaleConnectionGeneration = 0;
WeightStreamState telemetryWeightStreamState = WeightStreamState::NO_SAMPLE;
bool scaleCompletionBeepScheduled = false;
// Control-owned cursors over the worker-published monotonic link counters.
// They let control observe every kind of edge without touching worker state.
uint32_t handledScaleConnectionGeneration = 0;
uint32_t handledScaleDisconnectSequence = 0;
// One shot per boot: the configured default preset (Settings → Presets) is
// applied on the first scale connect after boot; later reconnects, and a
// rejected apply, never re-switch.
bool defaultPresetConnectHandled = false;
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
bool webhookBrewStartPending = false;
#endif

bool virtualHoldOn = false;
// One lock/version commits internal scalars and the external presentation
// payload together. Control/safety never depend on an external pointer.
TaskMutex controlStatusMutex;
ControlStatusFields publishedControlStatus OBBW_GUARDED_BY(controlStatusMutex);
OPEN_BREW_BY_WEIGHT_PSRAM_BSS ControlStatusCurve publishedControlCurve
    OBBW_GUARDED_BY(controlStatusMutex);
uint32_t controlStatusVersion OBBW_GUARDED_BY(controlStatusMutex) = 0;
TaskMutex controlGateMutex;
ControlGateSnapshot publishedControlGate OBBW_GUARDED_BY(controlGateMutex);
// Control task only.
ControlGateSnapshot ownControlGate() {
  assertSoleWriter(controlGateMutex);
  return publishedControlGate;
}
bool controlStatusPublishRequested = false;
TaskMutex recipeMutex;
OPEN_BREW_BY_WEIGHT_PSRAM_BSS RuntimeConfig publishedRuntimeConfig OBBW_GUARDED_BY(recipeMutex);
SessionQuickSettings publishedSessionQuickSettings OBBW_GUARDED_BY(recipeMutex);
OPEN_BREW_BY_WEIGHT_PSRAM_BSS ShotPresetBank publishedPresetBank OBBW_GUARDED_BY(recipeMutex);
BootCapabilities bootCapabilities;
BootState bootState = BootState::BOOTING;
bool bootDegraded = false;
MaintenanceLease maintenanceLease;
// Flag-gated command mailboxes (each *Pending/*Held flag stays internal) are
// written whole before any read, so they live in zeroed PSRAM BSS.
OPEN_BREW_BY_WEIGHT_PSRAM_BSS WebCommand maintenanceCancellationCommand;
bool maintenanceCancellationPending = false;
// Planned esp_restart (OTA flash, Admin, CLI) waits here while a shot is
// running. The paddle is never blocked; the restart proceeds once idle.
bool plannedRestartHeld = false;
uint32_t plannedRestartHeldAtMs = 0;
OPEN_BREW_BY_WEIGHT_PSRAM_BSS WebCommand pendingPlannedRestart;
// Daily scheduled restart; its internal request id marks the lease it owns.
ScheduledRestartPlanner scheduledRestartPlanner;
uint32_t scheduledRestartRequestId = 0;
uint32_t scheduledRestartStepAtMs = 0;
uint32_t scheduledRestartFiredAtMs = 0;
bool resetHistoryClearHeld = false;
OPEN_BREW_BY_WEIGHT_PSRAM_BSS WebCommand pendingResetHistoryClear;
OPEN_BREW_BY_WEIGHT_PSRAM_BSS WebCommand controlResultCommand;
bool controlResultPending = false;
#ifdef OPEN_BREW_BY_WEIGHT_HOST_TEST
bool hostOtaUpdateActive = false;
bool hostOtaImageConfirmed = true;
#endif
// Lock-free read of the OTA publication for the scheduled restart gates.
void readScheduledRestartOta(ScheduledRestartInput &in) {
#ifdef OPEN_BREW_BY_WEIGHT_HOST_TEST
  in.updateActive = hostOtaUpdateActive;
  in.imageConfirmed = hostOtaImageConfirmed;
#else
  const OtaPublishedState ota = OpenBrewByWeightOta::instance().publishedState();
  in.updateActive = ota.busy || ota.imagePending;
  in.imageConfirmed = ota.confirmed;
#endif
}
#ifdef OPEN_BREW_BY_WEIGHT_HOST_TEST
bool hostForwardAcceptedNetworkCommandSucceeds = true;
uint32_t hostForwardAcceptedNetworkCommandCalls = 0;
WebCommand hostLastForwardedNetworkCommand;
uint32_t hostNtpSyncRequestCount = 0;
bool hostRuntimePersistSucceeds = true;
// Host: no NVS layer; the record flushes report these and keep the copy.
bool hostQuickStartSaveSucceeds = true;
QuickStartRecord hostLastSavedQuickStart;
bool hostBbwLearningSaveSucceeds = true;
BbwLearningRecord hostLastSavedBbwLearning;
bool saveQuickStart(QuickStartRecord record) {
  if (hostQuickStartSaveSucceeds) hostLastSavedQuickStart = record;
  return hostQuickStartSaveSucceeds;
}
bool saveBbwLearning(BbwLearningRecord &record) {
  if (hostBbwLearningSaveSucceeds) hostLastSavedBbwLearning = record;
  return hostBbwLearningSaveSucceeds;
}
// The boot load reads back the last saved copy when it reports LOADED; the
// enum mirrors OpenBrewByWeightPersistence.h, which host builds leave out.
enum class SettingsBlobLoad : uint8_t { LOADED, MISSING, INVALID };
SettingsBlobLoad hostBbwLearningLoad = SettingsBlobLoad::MISSING;
SettingsBlobLoad loadBbwLearning(BbwLearningRecord &record) {
  record = hostBbwLearningLoad == SettingsBlobLoad::LOADED ? hostLastSavedBbwLearning
                                                           : BbwLearningRecord{};
  return hostBbwLearningLoad;
}
uint32_t hostRuntimePersistAttempts = 0;
RuntimeConfig hostLastFlushedRuntime;
ShotPresetBank hostLastFlushedPresets;
bool hostLastFlushIncludedLive = false;
bool hostLastMaintenanceSucceeded = false;
bool hostSettingsPersistQueueCreateSucceeds = true;
bool hostSettingsPersistTaskCreateSucceeds = true;
uint32_t hostSettingsPersistRollbackDeletes = 0;
uint32_t hostPresetWebhookCount = 0;
uint32_t hostQuickSettingsWebhookCount = 0;
uint32_t hostFirstDropWebhookCount = 0;
WebhookEvent hostWebhookEndEvent;
uint32_t hostControllerStartedWebhookCount = 0;
bool hostControllerStartedWebhookSucceeds = true;
bool (*hostControllerStartedWebhookBuildGuard)() = nullptr;
WebhookEvent hostControllerStartedWebhookEvent;
uint32_t hostIpChangedWebhookCount = 0;
char hostIpChangedWebhookAddress[16] = {};
uint32_t hostActivationHistoryWebhookCount = 0;
WebhookEvent hostActivationHistoryEvent;
uint32_t hostMachinePowerWebhookCount = 0;
MachinePower hostMachinePowerWebhookPower = MachinePower::UNKNOWN;
#endif
bool runtimePersistPending = false;
bool runtimePersistFailed = false;
struct PendingPresetPersistence {
  uint32_t requestId = 0;
  uint32_t revision = 0;
  bool notifyPresets = false;
  bool applyMachineSettings = false;
};
PendingPresetPersistence pendingPresetPersistence;
bool quickSettingsPersistPending = false;
// Control-task owned; RAM only by design (see SessionQuickSettings).
SessionQuickSettings sessionQuickSettings;
// Revision of the newest change that must reach flash; session-only
// revisions advance runtimeConfig.revision without moving it.
uint32_t runtimePersistRevision = 0;
uint32_t runtimePersistRetryAtMs = 0;
uint32_t runtimePersistIoRetryMs = 0;
int32_t runtimePersistReasonBits = 0;
uint32_t nextInternalRequestId = 0x80000000UL;
enum class PersistenceWork : uint8_t {
  SETTINGS = 1,
  SHOT_STORES = 2,
  SCALE_PROFILE = 3,
  AUDIT_FLUSH = 4,
  AUDIT_CLEAR = 5,
};
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
OPEN_BREW_BY_WEIGHT_PSRAM_BSS SettingsPersistRequest settingsPersistRequest;
TaskMutex settingsPersistMux;
// Control task only: from queueing the save until its result is consumed.
bool settingsPersistInFlight = false;
// Set under the mutex after the rest of the result; while it is clear the
// control task skips the lock.
std::atomic<bool> settingsPersistResultReady{false};
bool settingsPersistResultOk OBBW_GUARDED_BY(settingsPersistMux) = false;
bool settingsPersistResultLockContended OBBW_GUARDED_BY(settingsPersistMux) = false;
uint32_t settingsPersistResultRuntimeRevision OBBW_GUARDED_BY(settingsPersistMux) = 0;
uint32_t settingsPersistResultStorageRevision OBBW_GUARDED_BY(settingsPersistMux) = 0;
#endif
QueueHandle_t settingsPersistQueue = nullptr;
TaskHandle_t settingsPersistTaskHandle = nullptr;
bool settingsPersistenceReady = false;
ActivationStores *shotStorePersistImage = nullptr;
LastShotStore *lastShotPersistImage = nullptr;
TaskMutex shotStorePersistMux;
// Both as for the settings above.
bool shotStorePersistInFlight = false;
std::atomic<bool> shotStorePersistResultReady{false};
bool shotStorePersistResultOk OBBW_GUARDED_BY(shotStorePersistMux) = false;
bool shotStorePersistResultIoFail OBBW_GUARDED_BY(shotStorePersistMux) = false;
bool shotStorePersistImageLastShotDirty = false;
uint32_t shotStorePersistImageGeneration = 0;
uint32_t shotStorePersistResultGeneration OBBW_GUARDED_BY(shotStorePersistMux) = 0;
// Generation of the last image the worker acknowledged as persisted with no
// newer mutation behind it, or the last one found with nothing dirty. While
// shotStoreDirtyGeneration equals it, the 100 Hz persistence service is in its
// clean common case and skips the shotStoreMutex dirty-check round trip; a
// failed or superseded persist leaves it behind, so retries keep flowing
// through the locked path.
uint32_t shotStorePersistCleanGeneration = 0;
// Staged BLE scan settings: the control loop publishes, the settings_persist
// worker owns the durable NVS write. Every request id accepted since the last
// flush is covered by that combined save and reports PERSISTED in FIFO order;
// a full ring drops the oldest id. Factory reset clears all staged state.
constexpr uint8_t PENDING_BLE_SCAN_REQUEST_CAPACITY = 4;
TaskMutex bleScanPersistMux;
bool bleScanPersistPending OBBW_GUARDED_BY(bleScanPersistMux) = false;
uint8_t bleScanPersistIntensity OBBW_GUARDED_BY(bleScanPersistMux) = 0;
bool bleScanEnabledPersistPending OBBW_GUARDED_BY(bleScanPersistMux) = false;
uint8_t bleScanPersistEnabled OBBW_GUARDED_BY(bleScanPersistMux) = 1;
bool bleScanAutoScaleRecordPersistPending OBBW_GUARDED_BY(bleScanPersistMux) = false;
bool bleScanPersistAutoScaleRecord OBBW_GUARDED_BY(bleScanPersistMux) = false;
std::atomic<bool> bleScanPersistResultReady{false};  // As settingsPersistResultReady.
bool bleScanPersistResultOk OBBW_GUARDED_BY(bleScanPersistMux) = false;
uint32_t pendingBleScanRequestIds[PENDING_BLE_SCAN_REQUEST_CAPACITY] OBBW_GUARDED_BY(bleScanPersistMux) = {};
uint8_t pendingBleScanRequestIdCount OBBW_GUARDED_BY(bleScanPersistMux) = 0;
bool bleScanPersistFailLatched = false;
uint32_t lastLoopAtMs = 0;
uint32_t lastControlHousekeepingAtMs = UINT32_MAX;
uint32_t loopMaxGapMs = 0;
uint32_t loopDeadlineMisses = 0;
uint32_t loopMaxExecutionUs = 0;
uint32_t loopIntervalGapMs = 0;
uint32_t healthIntervalMaxGapMs = 0;
// Attribution of healthIntervalMaxGapMs (OpenBrewByWeightLoopGapAudit.h),
// captured whenever the window maximum rises; the loop's own CPU stays in
// microseconds for the record's argument2.
LoopGapAudit healthIntervalGap = {};
uint32_t healthIntervalGapCpuUs = 0;
// Gaps at or above the window's alert limit (lower while a Hunt runs).
uint8_t healthIntervalHighGaps = 0;
uint32_t healthLoopGapLimitMs = HEALTH_LOOP_GAP_ALERT_MS;
LoopGapEpisodeTracker healthLoopGapEpisode;
// Loop-gap stacks: the loop publishes when its iteration began (0 while it
// sleeps between iterations); the health task reads the stack of a loop still
// blocked LOOP_STACK_CAPTURE_MS into one; the window maximum's read joins its
// detailed record.
std::atomic<uint32_t> controlIterationStartedAtMs{0};
TaskHandle_t controlTaskHandle = nullptr;
TaskMutex loopStackMutex;
// PSRAM: only tasks touch them, and only around a long block.
// Written by the health task.
OPEN_BREW_BY_WEIGHT_PSRAM_BSS LoopStackCapture loopStackCapture OBBW_GUARDED_BY(loopStackMutex);
OPEN_BREW_BY_WEIGHT_PSRAM_BSS LoopStackCapture healthIntervalStack;  // loop only
// Per-core tick occupancy of the open loop gap (TickOccupancyCore). Internal
// DRAM: the tick hook reads it from IRAM, also while flash is busy.
TickOccupancyCore tickOccupancy[2];
std::atomic<uint32_t> tickOccupancyEpoch{0};
bool tickOccupancyActive = false;
uint32_t loopStackMinBytes = UINT32_MAX;
constexpr uint32_t HEALTH_SAMPLE_STALE_MS = 3U * HEALTH_TELEMETRY_INTERVAL_MS;
enum class HealthProfilerRequest : uint8_t { NONE, START, STOP };
struct HealthWorkerSample {
  uint32_t version = 0;
  uint32_t sampledAtMs = 0;
  bool heapValid = false;
  bool restartRequested = false;
  HeapCapSnapshot heap = {};
  uint8_t bleRuntimeState = 0;
  int32_t bleRuntimeLastError = 0;
  int32_t bleRuntimeLastResetReason = 0;
  uint32_t bleRuntimeSyncGeneration = 0;
  uint32_t bleRuntimeResetCount = 0;
  uint32_t bleRuntimeHostStackMinBytes = UINT32_MAX;
  HwmonSnapshot hwmon = {};
};
QueueHandle_t healthSampleQueue = nullptr;
TaskHandle_t healthTaskHandle = nullptr;
std::atomic<HealthProfilerRequest> healthProfilerRequest{
    HealthProfilerRequest::NONE};
// Single-slot request consumed by the health worker's 100 ms tick; the
// profiler state machine makes repeated requests idempotent.
std::atomic<ScaleProfilerRequest> scaleProfileRequest{
    ScaleProfilerRequest::NONE};
uint32_t healthSnapshotVersion = 0;
uint32_t healthSnapshotAtMs = 0;
bool healthSnapshotValid = false;
uint32_t freeHeapBytes = 0;
uint32_t minimumFreeHeapBytes = 0;
uint32_t largestFreeHeapBlockBytes = 0;
uint32_t internalHeapAllocatedBlocks = 0;
uint32_t internalHeapFreeBlocks = 0;
uint16_t internalHeapFragmentationPermille = 0;
uint32_t psramSizeBytes = 0;
uint32_t psramFreeBytes = 0;
uint32_t psramMinimumFreeBytes = 0;
uint32_t psramLargestFreeBlockBytes = 0;
uint8_t bleRuntimeState = 0;
int32_t bleRuntimeLastError = 0;
int32_t bleRuntimeLastResetReason = 0;
uint32_t bleRuntimeSyncGeneration = 0;
uint32_t bleRuntimeResetCount = 0;
uint32_t bleRuntimeHostStackMinBytes = UINT32_MAX;
bool healthHeapAlertLatched = false;
bool healthHeapRestartLatched = false;
bool healthStackAlertLatched = false;
bool healthLoopGapAlertLatched = false;
Hwmon hwmon;
HwmonSnapshot hwmonSnapshot = {};
OPEN_BREW_BY_WEIGHT_PSRAM_BSS TaskProfilerSnapshot taskProfilerReport;
TaskProfiler taskProfiler(taskProfilerReport);
LoopPhaseProfiler loopPhaseProfiler;
// Shared wall/own-CPU timeline for loop-phase recording, kept at file scope
// (not as loop() locals) so publishControlStatus can close the status gather
// sub-phase and open the store-copy/commit sub-phases on the same clock the
// loop body uses. loopPhaseStartedAtUs == 0 means the loop has not run yet,
// so boot-time publishes skip sub-phase recording.
static uint32_t loopPhaseStartedAtUs = 0;
#if defined(ESP_PLATFORM) && !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
static uint32_t loopPhaseCpuStartedUs = 0;

// Own-CPU time per phase reads THIS task's kernel-accounted runtime counter
// (vTaskGetInfo with eRunning — the lock-free branch; the SMP
// ulTaskGetRunTimeCounter is not on this TU's include path — esp_timer
// µs, U32). The global runtime counter would not do: it is the same
// clock as micros() and would carry preemption. The kernel folds a
// running stint's CPU in at switch-out, so a delta is attributed to the
// phase where the fold landed; record() clamps the stored pair so
// wall − cpu stays a conservative lower bound of preemption.
static uint32_t loopTaskCpuUs() {
  TaskStatus_t status;
  vTaskGetInfo(nullptr, &status, pdFALSE, eRunning);
  return static_cast<uint32_t>(status.ulRunTimeCounter);
}

// Tick hook behind TickOccupancyCore: records which task each core's tick
// interrupted. IRAM with DRAM data because ticks keep firing while flash
// operations disable the cache. The name is read only for the current task,
// which cannot be freed while it runs.
static const char *IRAM_ATTR tickOccupancyTaskName(const void *task) {
  return pcTaskGetName(static_cast<TaskHandle_t>(const_cast<void *>(task)));
}

static void IRAM_ATTR tickOccupancyHook() {
  const BaseType_t core = xPortGetCoreID();
  if (core < 0 || core > 1) return;
  tickOccupancy[core].note(tickOccupancyEpoch.load(std::memory_order_relaxed),
                           xTaskGetCurrentTaskHandle(), &tickOccupancyTaskName,
                           static_cast<uint32_t>(esp_timer_get_time()));
}

static bool registerTickOccupancyHooks() {
  return esp_register_freertos_tick_hook_for_cpu(&tickOccupancyHook, 0) == ESP_OK &&
         esp_register_freertos_tick_hook_for_cpu(&tickOccupancyHook, 1) == ESP_OK;
}

// The loop core's idle-task runtime, read the same way (a non-eInvalid state
// skips the state lookup). Read from the loop, the idle task is switched out.
static uint32_t loopCoreIdleUs() {
  static const TaskHandle_t idle =
      xTaskGetIdleTaskHandleForCore(xPortGetCoreID());
  TaskStatus_t status;
  vTaskGetInfo(idle, &status, pdFALSE, eReady);
  return static_cast<uint32_t>(status.ulRunTimeCounter);
}
#endif

static void finishLoopPhase(LoopPhase phase) {
  const uint32_t endedAtUs = micros();
#if defined(ESP_PLATFORM) && !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
  // Each own-CPU read takes the SMP kernel lock: ~20 per tick only while a
  // profiler session runs. Otherwise the wall time stands in (cpu = wall
  // keeps wall - cpu a valid, zero lower bound of preemption).
  if (loopPhaseProfiler.active()) {
    const uint32_t cpuEndedUs = loopTaskCpuUs();
    loopPhaseProfiler.record(endedAtUs, phase, endedAtUs - loopPhaseStartedAtUs,
                             cpuEndedUs - loopPhaseCpuStartedUs);
    loopPhaseCpuStartedUs = cpuEndedUs;
  } else {
    loopPhaseProfiler.record(endedAtUs, phase, endedAtUs - loopPhaseStartedAtUs);
  }
#else
  loopPhaseProfiler.record(endedAtUs, phase, endedAtUs - loopPhaseStartedAtUs);
#endif
  loopPhaseStartedAtUs = endedAtUs;
}

// Lock-wait accounting for the status publish's shot-store and control-status
// acquisitions on the control task: the acquire path updates these, the
// task-profiler snapshot reads them.
MutexWaitStat shotStoreWait;
MutexWaitStat controlStatusWait;
bool platformClockReady = false;
bool persistenceReady = false;
// NVS initialized before the control task starts (app_main).
bool nvsReadyAtBoot = false;
bool firmwareInitializationComplete = false;
bool serialLogSinkInstalled = false;
bool serialLogSinkEnabled = false;
std::atomic<bool> controlCriticalForLogging{false};

#include "diagnostics/OpenBrewByWeightSerialOutput.inc"

OPEN_BREW_BY_WEIGHT_PSRAM_BSS DebugEvent serialLogDumpSnapshot[DEBUG_EVENT_CAPACITY];
size_t serialLogDumpCount = 0;
size_t serialLogDumpIndex = 0;

LogLevel currentSerialLogLevel() {
  LogLevel level;
  __atomic_load(&serialLogLevel, &level, __ATOMIC_ACQUIRE);
  return level;
}

LogLevel currentRingRetainLogLevel() {
  LogLevel level;
  __atomic_load(&ringRetainLogLevel, &level, __ATOMIC_ACQUIRE);
  return level;
}

void publishLogLevels(const RuntimeConfig &config) {
  LogLevel serialLevel = serialLogLevelFromRuntime(config);
  LogLevel ringLevel = static_cast<LogLevel>(config.ringRetainLogLevel);
  __atomic_store(&ringRetainLogLevel, &ringLevel, __ATOMIC_RELEASE);
  __atomic_store(&serialLogLevel, &serialLevel, __ATOMIC_RELEASE);
}

void completeMaintenanceLease(const WebCommand &result);
void rejectWebCommand(const WebCommand &command);
bool enqueueWebCommand(const WebCommand &command);
void queueRuntimePersist(int32_t reasonBits);
void commitLiveRuntimeConfig(const RuntimeConfig &composed, int32_t reasonBits,
                             const RuntimeConfig *savedEdit = nullptr);
bool settingsPersistenceAvailable();
void serviceHealthThresholdAlerts(uint32_t intervalMaxGapMs);
void emitBootAuditRecord();
void emitCrashCaptureRecords(bool crashSaved);

// When a webhook event happened and in which cycle (0: outside one).
struct WebhookOccurrence {
  uint32_t cycleId = 0;
  uint32_t atMs = millis();
};
WebhookEvent baseWebhookEvent(WebhookEventType type, WebhookOccurrence occurrence = {});
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
OPEN_BREW_BY_WEIGHT_PSRAM_BSS PersistedSettings persistedSettings;
OpenBrewByWeightNetwork networkManager;

bool enqueueControllerStartedWebhook() {
  if (!controllerStartedPending) return true;
  WebhookEvent started =
      baseWebhookEvent(WebhookEventType::CONTROLLER_STARTED);
  started.presetRevision = runtimeConfig.revision;
  if (!networkManager.enqueueWebhook(started)) return false;
  controllerStartedPending = false;
  return true;
}

void syncScaleWorkerNetworkRf(bool scaleLinkOrConnecting,
                              bool scaleConnectingNow,
                              bool huntWindowActive, bool communicationSilenced) {
  outboundScaleSetup.store(scaleConnectingNow, std::memory_order_release);
  outboundBleQuiet.store(communicationSilenced, std::memory_order_release);
  networkManager.syncScaleLinkRf(scaleLinkOrConnecting);
  networkManager.syncScaleConnectingRf(scaleConnectingNow);
  networkManager.syncScaleHuntRf(huntWindowActive);
}

void notifyScaleAcquisition(bool held, uint32_t atMs) {
  publishOutboundAcquisition(held, atMs);
  networkManager.syncScaleConnectingRf(held);
  interruptMachineIntegration();
}
#endif

#ifdef OPEN_BREW_BY_WEIGHT_HOST_TEST
bool enqueueControllerStartedWebhook() {
  if (!controllerStartedPending) return true;
  if (!hostControllerStartedWebhookSucceeds) return false;
  if (hostControllerStartedWebhookBuildGuard != nullptr &&
      !hostControllerStartedWebhookBuildGuard()) {
    return false;
  }
  hostControllerStartedWebhookEvent =
      baseWebhookEvent(WebhookEventType::CONTROLLER_STARTED);
  ++hostControllerStartedWebhookCount;
  controllerStartedPending = false;
  return true;
}

#endif

// Mirrors each activation-history entry to subscribed webhook receivers.
void enqueueActivationHistoryWebhook(uint32_t id, const HistoryRecord &record) {
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  const WebhookConfig config = networkManager.webhookConfig();
  if (!config.enabled || !config.presetChanges) return;
#endif
  WebhookEvent event =
      baseWebhookEvent(WebhookEventType::ACTIVATION_HISTORY);
  event.activationId = id;
  event.activationEndedAtUnixSec = record.endedAtUnixSec;
  event.activationEndedAtLocalSec = record.endedAtLocalSec;
  event.durationMs = static_cast<uint32_t>(record.durationDs) * 100U;
  event.activationType = record.type;
  event.activationHasWallTime = (record.flags & HISTORY_FLAG_WALL_TIME) != 0;
#ifdef OPEN_BREW_BY_WEIGHT_HOST_TEST
  hostActivationHistoryEvent = event;
  ++hostActivationHistoryWebhookCount;
#else
  (void)networkManager.enqueueWebhook(event);
#endif
}

void reportStationIpChange(const char *ip) {
  if (ip == nullptr || ip[0] == '\0') return;
  if (controlCriticalForLogging.load(std::memory_order_acquire)) return;
#ifdef OPEN_BREW_BY_WEIGHT_HOST_TEST
  ++hostIpChangedWebhookCount;
  copyCString(hostIpChangedWebhookAddress, sizeof(hostIpChangedWebhookAddress), ip);
#else
  WebhookEvent changed = baseWebhookEvent(WebhookEventType::IP_CHANGED);
  copyCString(changed.ipAddress, sizeof(changed.ipAddress), ip);
  (void)networkManager.enqueueWebhook(changed);
#endif
}

// Home Assistant's power switch follows the assumed power: one event per
// change, held while the machine is busy so a shot or cycle sends nothing.
MachinePower webhookMachinePower = MachinePower::UNKNOWN;
void reportMachinePowerChange(MachinePower power, bool machineBusy) {
  if (machineBusy || power == webhookMachinePower) return;
  webhookMachinePower = power;
#ifdef OPEN_BREW_BY_WEIGHT_HOST_TEST
  ++hostMachinePowerWebhookCount;
  hostMachinePowerWebhookPower = power;
#else
  WebhookEvent changed = baseWebhookEvent(WebhookEventType::MACHINE_POWER);
  changed.machinePower = power;
  (void)networkManager.enqueueWebhook(changed);
#endif
}

// The esp_timer callback independently opens the machine circuit at the hard limit even if the
// normal control loop is delayed or unavailable.
esp_timer_handle_t relaySafetyTimer = nullptr;
esp_timer_handle_t operationalLimitTimer = nullptr;
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
DRAM_ATTR IndependentSafetyTimer independentSafetyTimer;
#else
IndependentSafetyTimer independentSafetyTimer;
#endif
portMUX_TYPE relayMux = portMUX_INITIALIZER_UNLOCKED;
bool circuitClosed OBBW_GUARDED_BY(relayMux) = false;
bool relaySafetyTripped OBBW_GUARDED_BY(relayMux) = false;
bool operationalLimitTripped OBBW_GUARDED_BY(relayMux) = false;
uint32_t circuitClosedAtMs OBBW_GUARDED_BY(relayMux) = 0;
uint32_t relayHardLimitMs OBBW_GUARDED_BY(relayMux) = HARD_MAX_CIRCUIT_CLOSED_MS;
uint32_t relayElectricalClosedAtMs OBBW_GUARDED_BY(relayMux) = 0;
uint32_t relayElectricalOpenedAtMs OBBW_GUARDED_BY(relayMux) = 0;
RelayPurpose relayPurpose OBBW_GUARDED_BY(relayMux) = RelayPurpose::NORMAL;
uint32_t operationalLimitAtArmMs OBBW_GUARDED_BY(relayMux) = HARD_MAX_CIRCUIT_CLOSED_MS;
RelaySafetyState relaySafetyState OBBW_GUARDED_BY(relayMux) = RelaySafetyState::BOOT_SAFE;
RelaySafetyFault relaySafetyFault OBBW_GUARDED_BY(relayMux) = RelaySafetyFault::NONE;
uint32_t relaySafetyGeneration OBBW_GUARDED_BY(relayMux) = 0;
// setup() sets both once, before anything else reads them.
bool relaySafetyTimersReady = false;
bool taskWatchdogReady = false;
volatile bool feedbackTransitionPending OBBW_GUARDED_BY(relayMux) = false;
volatile bool feedbackExpectedClosed OBBW_GUARDED_BY(relayMux) = false;
volatile uint32_t feedbackTransitionStartedAtMs OBBW_GUARDED_BY(relayMux) = 0;
volatile bool feedbackTransitionStampPending OBBW_GUARDED_BY(relayMux) = false;
bool safetyHeartbeatLevel = false;
uint32_t safetyHeartbeatToggledAtMs = 0;
uint32_t bootStartedAtMs = 0;
SafetyResetSnapshot safetyResetStatus;
UsbSerialEnableSource usbSerialEnableSource = UsbSerialEnableSource::OFF;

bool usbConsoleJumperPresent();
RelaySafetySnapshot getRelaySafetySnapshot();
bool relayCircuitClosed();

bool scaleConnectedLedInitialized = false;
bool lastScaleConnectedLedOn = false;
enum class ScaleConnectedLedPattern : uint8_t {
  OFF,
  SOLID,
  FAST_BLINK,
  SLOW_BLINK
};
ScaleConnectedLedPattern lastScaleConnectedLedPattern =
    ScaleConnectedLedPattern::OFF;
uint32_t lastScaleConnectedLedToggleAtMs = 0;

// ---------------------------------------------------------------------------
// Utility helpers
// ---------------------------------------------------------------------------

uint32_t elapsedMs(uint32_t sinceMs) {
  return static_cast<uint32_t>(millis() - sinceMs);
}

#include "diagnostics/OpenBrewByWeightSerialLog.inc"

void copyTaskProfiler(TaskProfilerSnapshot &output) {
  taskProfiler.copySnapshot(output);
  loopPhaseProfiler.copySnapshot(output.loopPhases);
  copyScaleWorkerPhaseProfilerSnapshot(output.scaleWorkerPhases);
  output.laMarzoccoBackflushWaitLastUs =
      laMarzoccoBackflushWaitStat().lastUs.load(std::memory_order_relaxed);
  output.laMarzoccoBackflushWaitMaxUs =
      laMarzoccoBackflushWaitStat().maxUs.load(std::memory_order_relaxed);
  output.laMarzoccoBackflushHoldLastUs =
      laMarzoccoBackflushHoldStat().lastUs.load(std::memory_order_relaxed);
  output.laMarzoccoBackflushHoldMaxUs =
      laMarzoccoBackflushHoldStat().maxUs.load(std::memory_order_relaxed);
  output.scaleEventsWaitLastUs =
      scaleCriticalEventWaitStat().lastUs.load(std::memory_order_relaxed);
  output.scaleEventsWaitMaxUs =
      scaleCriticalEventWaitStat().maxUs.load(std::memory_order_relaxed);
  output.shotStoreWaitLastUs =
      shotStoreWait.lastUs.load(std::memory_order_relaxed);
  output.shotStoreWaitMaxUs = shotStoreWait.maxUs.load(std::memory_order_relaxed);
  output.controlStatusWaitLastUs =
      controlStatusWait.lastUs.load(std::memory_order_relaxed);
  output.controlStatusWaitMaxUs =
      controlStatusWait.maxUs.load(std::memory_order_relaxed);
}

void copyScaleProfilerStatus(ScaleProfilerStatus &output) {
  output = scaleProfiler().status(millis());
}

void requestLoopMaxReset() { loopPhaseProfiler.requestReset(); }

void copyControlStatus(ControlStatusSnapshot &output) {
  TaskLockGuard lock(controlStatusMutex);
  static_cast<ControlStatusFields &>(output) = publishedControlStatus;
  copyShotCurve(output.shotCurve, publishedControlCurve.shotCurve);
  memcpy(output.bbwRecent, publishedControlCurve.bbwRecent, sizeof(output.bbwRecent));
  output.snapshotStale =
      __atomic_load_n(&controlStatusPublishRequested, __ATOMIC_ACQUIRE);
}

void copyControlGate(ControlGateSnapshot &output) {
  TaskLockGuard lock(controlGateMutex);
  output = publishedControlGate;
}

void reportTaskWatchdogFault() {
  safetyEventFlags.set(SAFETY_EVENT_CRITICAL_TASK_WATCHDOG);
}

bool criticalTaskWatchdogFaulted() {
  return safetyEventFlags.isSet(SAFETY_EVENT_CRITICAL_TASK_WATCHDOG);
}

void feedOrTripCurrentTaskWatchdog() {
  if (!feedCurrentTaskWatchdog()) {
    reportTaskWatchdogFault();
  }
}

void requestSafeRestart() {
  safetyEventFlags.set(SAFETY_EVENT_SAFE_RESTART);
}

bool safeRestartPending() {
  return safetyEventFlags.isSet(SAFETY_EVENT_SAFE_RESTART);
}

#if defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
bool consumeSafeRestartRequest() {
  return safetyEventFlags.consume(SAFETY_EVENT_SAFE_RESTART);
}
#endif


uint32_t currentBootId() { return activationStores.bootId(); }

void persistLastShotSnapshot(const PersistedLastShot &snapshot) {
  TaskLockGuard lock(shotStoreMutex);
  lastShotStore.advance(snapshot);
  lastShotNvsDirty = true;
  shotStoreDirtyGeneration.fetch_add(1, std::memory_order_relaxed);
}

RuntimeConfig effectiveRuntimeConfig() {
  return overlaySessionQuickSettings(sessionQuickSettings,
                                     composeEffectiveConfig(runtimeConfig, presetBank));
}

// The switches the guards read on every loop, with the value
// effectiveRuntimeConfig() would give them but without composing it.
bool effectiveQuickSwitch(QuickSettingField field, bool saved) {
  const auto index = static_cast<uint8_t>(field);
  return (sessionQuickSettings.mask & (1U << index)) != 0 ? sessionQuickSettings.value[index] != 0
                                                          : saved;
}

bool effectiveTimerOnly() {
  return !effectiveQuickSwitch(QuickSettingField::BREW_BY_WEIGHT,
                               activeShotPreset(presetBank).brewByWeight);
}

// Nothing overrides requireCupToStart, which is off by default.
bool cupRequiredToStart() {
  return runtimeConfig.requireCupToStart &&
         effectiveQuickSwitch(QuickSettingField::CUP_PROTECTION,
                              runtimeConfig.cupProtectionEnabled) &&
         !effectiveTimerOnly();
}

void requestActivePresetMachineSettings() {
  const ShotPreset &preset = activeShotPreset(presetBank);
  requestMachineIntegrationPresetSettings({preset.id, preset.laMarzoccoBrewTargetDeciC,
                                           preset.laMarzoccoSteamEnabled,
                                           preset.laMarzoccoSteamLevel},
                                          runtimeConfig.revision);
}

bool scaleAvailable() {
  return scaleLinkAvailable(getScaleLinkSnapshot());
}

uint32_t controlLoopTickDelayMs(const ScaleLinkSnapshot &link) {
  return scaleLinkAvailable(link) ? 1 : LOOP_NO_SCALE_DELAY_MS;
}

bool weightStreamIsLive(WeightStreamState state) {
  return state == WeightStreamState::FRESH ||
         state == WeightStreamState::OVERLOAD ||
         state == WeightStreamState::ANOMALOUS;
}

void noteRecoverableStaleTransition(WeightStreamState previous,
                                    WeightStreamState next,
                                    const ScaleLinkSnapshot &link,
                                    uint32_t now) {
  if (recoverableStaleOpen) {
    const bool sameLink =
        link.state == ScaleLinkState::CONNECTED &&
        link.disconnectSequence == recoverableStaleDisconnectSequence &&
        link.connectionGeneration == recoverableStaleConnectionGeneration;
    if (!sameLink) {
      recoverableStaleOpen = false;
    } else if (weightStreamIsLive(next)) {
      ++scaleRecoveredStaleCount;
      scaleRecoveredStaleMs +=
          static_cast<uint32_t>(now - recoverableStaleStartedAtMs);
      recoverableStaleOpen = false;
    }
  }
  if (!recoverableStaleOpen && next == WeightStreamState::STALE &&
      weightStreamIsLive(previous) &&
      link.state == ScaleLinkState::CONNECTED &&
      observedWeightConnectionGeneration == link.connectionGeneration) {
    recoverableStaleOpen = true;
    recoverableStaleStartedAtMs = now;
    recoverableStaleDisconnectSequence = link.disconnectSequence;
    recoverableStaleConnectionGeneration = link.connectionGeneration;
  }
}

bool currentWeightIsFresh(uint32_t now = millis(),
                          uint32_t linkGeneration = scaleConnectionGenerationNow(),
                          uint32_t maxAgeMs = MAX_AUTOMATION_WEIGHT_AGE_MS) {
  return currentWeightSequence > 0 && std::isfinite(currentWeight) &&
         currentWeight >= MIN_AUTOMATION_WEIGHT_G &&
         currentWeight <= MAX_AUTOMATION_WEIGHT_G &&
         (currentWeightConnectionGeneration == 0 ||
          currentWeightConnectionGeneration == linkGeneration) &&
         tickReached(now, currentWeightReceivedAtMs) &&
         static_cast<uint32_t>(now - currentWeightReceivedAtMs) <= maxAgeMs;
}

bool observedWeightIsFresh(uint32_t now = millis(),
                           uint32_t linkGeneration = scaleConnectionGenerationNow()) {
  return observedWeightSequence > 0 && std::isfinite(observedWeight) &&
         fabsf(observedWeight) <= MAX_PARSED_WEIGHT_G &&
         observedWeightConnectionGeneration != 0 &&
         observedWeightConnectionGeneration == linkGeneration &&
         tickReached(now, observedWeightReceivedAtMs) &&
         static_cast<uint32_t>(now - observedWeightReceivedAtMs) <=
             MAX_AUTOMATION_WEIGHT_AGE_MS;
}

WeightStreamState observedWeightStreamStateAt(uint32_t now,
                                              const ScaleLinkSnapshot &link) {
  if (observedWeightSequence == 0) return WeightStreamState::NO_SAMPLE;
  if (!observedWeightIsFresh(now, link.connectionGeneration)) return WeightStreamState::STALE;
  return weightStreamState;
}

void serviceWeightStreamTelemetry(const ScaleLinkSnapshot &link) {
  const uint32_t now = millis();
  const WeightStreamState next = observedWeightStreamStateAt(now, link);
  noteRecoverableStaleTransition(telemetryWeightStreamState, next, link, now);
  telemetryWeightStreamState = next;
}

void latchAtmCurveFromSession(uint32_t atMs) {
  if (session.hasWeightAnchor && std::isfinite(session.lastAcceptedWeightG)) {
    shotCurveSampler.latchAtm(atMs, session.lastAcceptedWeightG);
  }
}

void enforceScaleLossBackup();

void setWeightControlState(WeightControlState state) {
  if (session.weightControlState == state) {
    session.automaticEnabled = state == WeightControlState::ACTIVE;
    return;
  }
  const WeightControlState previous = session.weightControlState;
  session.weightControlState = state;
  session.touchStop = {};
  session.automaticEnabled = state == WeightControlState::ACTIVE;
  if (state == WeightControlState::SUSPENDED) {
    session.scaleWasLost = true;
    addDebugEvent(DebugCategory::SHOT,
                  DebugCode::SCALE_CONTROL_SUSPENDED,
                  static_cast<int32_t>(previous));
    scaleProfileNoteEvent(ScaleProfileEvent::CONTROL_SUSPENDED, millis(),
                          {.connectionGeneration = scaleConnectionGenerationNow(),
                           .arg1 = static_cast<uint32_t>(state)});
    enforceScaleLossBackup();
  } else if (state == WeightControlState::ACTIVE &&
             (previous == WeightControlState::SUSPENDED ||
              previous == WeightControlState::VALIDATING)) {
    addDebugEvent(DebugCategory::SHOT,
                  DebugCode::SCALE_CONTROL_RECOVERED);
    scaleProfileNoteEvent(ScaleProfileEvent::CONTROL_RECOVERED, millis(),
                          {.connectionGeneration = scaleConnectionGenerationNow(),
                           .arg1 = static_cast<uint32_t>(state)});
    if (session.autoToManualGuardEnforced) {
      session.autoToManualGuardEnforced = false;
      shotCurveSampler.latchAtmCleared(millis());
      addDebugEvent(DebugCategory::SHOT,
                    DebugCode::AUTO_TO_MANUAL_GUARD_CLEARED);
    }
  }
}

void resetAccidentalTouchState() {
  session.touchStop = {};
  session.accidentalTouchPhase = AccidentalTouchPhase::STARTUP;
  session.accidentalTouchClass = AccidentalTouchClass::OK;
  session.accidentalTouchHolding = false;
  session.accidentalTouchPendingCount = 0;
  session.accidentalTouchEpochS = 0.0f;
}

void resetWeightTrend() {
  if (session.active) shotCurveSampler.markBreak();
  // q-hat is invalid (no lead) until its window refills.
  shot.expectedEndS = NO_CUT_PREDICTION_S;
  session.cut.rate.reset();
  shot.datapoints = 0;
  resetAccidentalTouchState();
}

// Drip learning skips a disturbed shot; its first cause names the skip, as
// what follows (a jump, then a suspension) is that cause's consequence.
void loseCalibration(DripLearnNote cause) {
  session.calibrationEligible = false;
  if (session.calibrationLoss != DripLearnNote::NONE) return;
  session.calibrationLoss = cause;
  session.calibrationLostAtMs = millis();
}

void suspendWeightControl(DripLearnNote cause) {
  if (session.weightControlState == WeightControlState::ACTIVE ||
      session.weightControlState == WeightControlState::VALIDATING) {
    setWeightControlState(WeightControlState::SUSPENDED);
    session.recoveryConfirmations = 0;
    loseCalibration(cause);
    resetWeightTrend();
  }
}

bool scaleAutomationUnavailableForSession() {
  const ScaleLinkSnapshot snapshot = getScaleLinkSnapshot();
  return !scaleLinkAvailable(snapshot) ||
         !observedWeightIsFresh(millis(), snapshot.connectionGeneration) ||
         snapshot.disconnectSequence !=
             session.scaleDisconnectSequenceAtStart;
}

bool machineRunningElapsed(uint32_t &elapsedOut);
uint32_t machineElapsedMs();
bool machineIsRunning();
bool machineRequestStart(uint32_t operationalLimitMs,
                         bool remoteActuation = false);
bool machineRequestStop();
bool machineRequestWebStop();
void requestRemoteTimerStop();

uint32_t cycleShotElapsedMs() { return session.active ? machineElapsedMs() : 0U; }

float cycleElapsedSeconds() {
  return static_cast<float>(cycleShotElapsedMs()) / 1000.0f;
}

void captureCycleCircuitStart() {
  const RelaySafetySnapshot startedRelay = getRelaySafetySnapshot();
  session.circuitClosedAtMs =
      startedRelay.closed ? startedRelay.closedAtMs : session.startedAtMs;
}

uint32_t endedCycleDurationMs() {
  uint32_t durationMs = machineElapsedMs();
  if (durationMs != 0U) return durationMs;
  const uint32_t startMs = session.circuitClosedAtMs != 0U
                               ? session.circuitClosedAtMs
                               : session.startedAtMs;
  return startMs != 0U ? elapsedMs(startMs) : 0U;
}

void transitionTo(StopperState nextState) {
  if (stopperState == nextState) return;

  const StopperState previousState = stopperState;
  stopperState = nextState;
  addDebugEvent(DebugCategory::SHOT, DebugCode::STATE_TRANSITION,
                static_cast<int32_t>(previousState),
                static_cast<int32_t>(nextState));
}

void initializeScaleConnectedLed() {
  if (!SCALE_STATUS_LED_PRESENT) {
    scaleConnectedLedInitialized = false;
    return;
  }
  pinMode(SCALE_CONNECTED_LED_GPIO, OUTPUT);
  digitalWrite(SCALE_CONNECTED_LED_GPIO,
               SCALE_CONNECTED_LED_INACTIVE_LEVEL);
  lastScaleConnectedLedOn = false;
  lastScaleConnectedLedPattern = ScaleConnectedLedPattern::OFF;
  lastScaleConnectedLedToggleAtMs = 0;
  scaleConnectedLedInitialized = true;
}

ScaleConnectedLedPattern desiredScaleConnectedLedPattern(
    const ScaleLinkSnapshot &link) {
  if (!runtimeConfig.scaleConnectedLed) return ScaleConnectedLedPattern::OFF;
  if (link.state == ScaleLinkState::CONNECTED) {
    if (observedWeightStreamStateAt(millis(), link) == WeightStreamState::STALE) {
      return ScaleConnectedLedPattern::SLOW_BLINK;
    }
    return ScaleConnectedLedPattern::SOLID;
  }
  if (link.connecting) return ScaleConnectedLedPattern::FAST_BLINK;
  return ScaleConnectedLedPattern::OFF;
}

void serviceScaleConnectedLed(const ScaleLinkSnapshot &link = getScaleLinkSnapshot()) {
  if (!SCALE_STATUS_LED_PRESENT) return;
  const ScaleConnectedLedPattern pattern = desiredScaleConnectedLedPattern(link);
  const uint32_t now = millis();
  bool on = false;
  uint32_t periodMs = 0;
  switch (pattern) {
    case ScaleConnectedLedPattern::SOLID:
      on = true;
      break;
    case ScaleConnectedLedPattern::FAST_BLINK:
      periodMs = SCALE_LED_FAST_BLINK_MS;
      break;
    case ScaleConnectedLedPattern::SLOW_BLINK:
      periodMs = SCALE_LED_SLOW_BLINK_MS;
      break;
    case ScaleConnectedLedPattern::OFF:
    default:
      on = false;
      break;
  }

  if (periodMs != 0) {
    if (!scaleConnectedLedInitialized ||
        pattern != lastScaleConnectedLedPattern) {
      on = true;
      lastScaleConnectedLedToggleAtMs = now;
    } else if (elapsedMs(lastScaleConnectedLedToggleAtMs) >= periodMs) {
      on = !lastScaleConnectedLedOn;
      lastScaleConnectedLedToggleAtMs = now;
    } else {
      on = lastScaleConnectedLedOn;
    }
  }

  if (scaleConnectedLedInitialized && on == lastScaleConnectedLedOn &&
      pattern == lastScaleConnectedLedPattern) {
    return;
  }
  digitalWrite(SCALE_CONNECTED_LED_GPIO,
               on ? SCALE_CONNECTED_LED_ACTIVE_LEVEL
                  : SCALE_CONNECTED_LED_INACTIVE_LEVEL);
  lastScaleConnectedLedOn = on;
  lastScaleConnectedLedPattern = pattern;
  scaleConnectedLedInitialized = true;
}

AlertOutputChannel currentAlertOutputChannel() {
  return effectiveAlertOutputChannel(runtimeConfig.alertOutputChannel);
}

bool soundAlertsEnabled() {
  // Compatibility mode silences every brew/scale alert. Recovery cues bypass
  // this gate downstream (selectAlertSink serves Recovery before the mute
  // check), so the emergency gesture stays audible in both modes.
  return !runtimeConfig.soundAlertsMuted && !firmwareCompatibilityMode();
}

// These policy decisions execute only on the control task. The worker receives
// a concrete volume command and never reads runtimeConfig.
int8_t configuredBookooVolume() {
  return bookooDesiredVolume(soundAlertsEnabled(), currentAlertOutputChannel(),
                             runtimeConfig.bookooVolume);
}

void requestBookooSilenceIfConfigured() {
  if (configuredBookooVolume() == 0) {
    (void)enqueueScaleDebugCommand(ScaleDebugAction::VOLUME, 0);
  }
}

void requestBookooAlertVolumeRestore() {
  const int8_t volume = configuredBookooVolume();
  if (volume > 0) {
    (void)enqueueScaleDebugCommand(ScaleDebugAction::VOLUME,
                                   static_cast<uint8_t>(volume));
  }
}

#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
void serviceBootRecoverySafety();
#endif

#include "OpenBrewByWeightMachine.h"

StopperState nextStateForUserHold(const MachineIntention &intent) {
  return intent.holdActive ? StopperState::REQUIRES_OFF : StopperState::READY;
}

void appendHistoryRecord(HistoryType type, uint32_t durationMs,
                         bool noWeight, const CycleWallTime *end = nullptr,
                         uint8_t extraFlags = 0, bool emptyShot = false);

#include "platform/OpenBrewByWeightPowerRuntime.inc"
#include "control/OpenBrewByWeightCleaningControl.inc"
#include "control/OpenBrewByWeightWakeGesture.inc"
#include "control/OpenBrewByWeightCycleRuntime.inc"
#include "control/OpenBrewByWeightCycleFinalize.inc"
#include "scale/OpenBrewByWeightScaleEvents.inc"
#include "control/OpenBrewByWeightControlStateMachine.inc"
#include "control/OpenBrewByWeightSettingsCallbacks.inc"
#include "persistence/OpenBrewByWeightShotTracePersistence.inc"
#include "persistence/OpenBrewByWeightShotStoreAccess.inc"
#include "persistence/OpenBrewByWeightCommandPersistence.inc"
#include "control/OpenBrewByWeightCommands.inc"
#include "diagnostics/OpenBrewByWeightDiagnostics.inc"
#include "platform/OpenBrewByWeightEntrypoints.inc"
