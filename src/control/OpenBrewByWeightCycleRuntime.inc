// Scale timer session
// ---------------------------------------------------------------------------

void requestRemoteTimerStop();

// A cycle's scale-timer stop waits for the scale clock to reach the shot time,
// then the configured extra delay.
struct PendingScaleTimerStop {
  bool pending = false;
  uint32_t targetMs = 0;
  uint32_t extraDelayMs = 0;
  uint32_t catchupDeadlineAtMs = 0;
  uint32_t extraDueAtMs = 0;
};
PendingScaleTimerStop pendingScaleTimerStop;

void completePendingScaleTimerStop() {
  pendingScaleTimerStop = PendingScaleTimerStop{};
  requestRemoteTimerStop();
}

void flushPendingScaleTimerStopNow() {
  if (pendingScaleTimerStop.pending) completePendingScaleTimerStop();
}

void armScaleTimerStopExtraDelay(uint32_t extraDelayMs) {
  if (extraDelayMs == 0U) {
    completePendingScaleTimerStop();
    return;
  }
  pendingScaleTimerStop.pending = true;
  pendingScaleTimerStop.extraDueAtMs = millis() + extraDelayMs;
}

void servicePendingScaleTimerStop() {
  if (!pendingScaleTimerStop.pending) return;
  const uint32_t nowMs = millis();
  if (pendingScaleTimerStop.extraDueAtMs != 0U) {
    if (tickReached(nowMs, pendingScaleTimerStop.extraDueAtMs) ||
        !scaleAvailable()) {
      completePendingScaleTimerStop();
    }
    return;
  }
  if (!scaleAvailable()) {
    completePendingScaleTimerStop();
    return;
  }
  const bool timedOut =
      tickReached(nowMs, pendingScaleTimerStop.catchupDeadlineAtMs);
  if (!session.remoteTimerStartSettled && !timedOut) return;
  const uint32_t extraDelayMs = pendingScaleTimerStop.extraDelayMs;
  if (session.remoteTimerStartSettled && !session.remoteTimerStarted) {
    armScaleTimerStopExtraDelay(extraDelayMs);
    return;
  }
  const ScaleLinkSnapshot link = getScaleLinkSnapshot();
  if (timedOut || !link.timerValid ||
      link.timerMs >= pendingScaleTimerStop.targetMs) {
    armScaleTimerStopExtraDelay(extraDelayMs);
  }
}

void scheduleScaleTimerStopAfterCycle(uint32_t internalElapsedMs) {
  if (!session.timerStartCommandQueued || session.stopTimerRequested) return;
  pendingScaleTimerStop = PendingScaleTimerStop{};
  pendingScaleTimerStop.pending = true;
  // The scale displays whole seconds.
  pendingScaleTimerStop.targetMs = (internalElapsedMs / 1000U) * 1000U;
  pendingScaleTimerStop.extraDelayMs = session.config.scaleTimerStopExtraDelayMs;
  pendingScaleTimerStop.catchupDeadlineAtMs =
      millis() + MAX_SCALE_TIMER_STOP_CATCHUP_MS;
  servicePendingScaleTimerStop();
}

uint32_t nextCupWeightRequestId = 0;
uint32_t allocateCupWeightRequestId() {
  nextCupWeightRequestId = nextCupWeightRequestId == UINT32_MAX ? 1 : nextCupWeightRequestId + 1;
  return nextCupWeightRequestId;
}
void trackCupWeightTare(uint32_t requestId);

bool requestRemoteTimerStart() {
  ScaleCommand command;
  command.type = ScaleCommandType::START_TIMER_AND_TARE;
  command.cycleId = session.id;
  command.autoTare = session.config.autoTare;
  if (command.autoTare) command.cupWeightRequestId = allocateCupWeightRequestId();
  command.canTareStartTimer = session.config.canTareStartTimer;
  command.commandFeedbackExpected =
      getScaleLinkSnapshot().features.has(ScaleFeatureCommandAudibleFeedback);
  session.timerStartCommandQueued = enqueueScaleCommand(command);
  if (session.timerStartCommandQueued && command.autoTare) {
    scaleProfileNoteEvent(ScaleProfileEvent::TARE_REQUEST, millis(),
                          {.connectionGeneration = scaleConnectionGenerationNow(),
                           .arg1 = command.cupWeightRequestId,
                           .arg2 = static_cast<uint32_t>(ScaleProfileTareOrigin::SHOT_START)});
    trackCupWeightTare(command.cupWeightRequestId);
  }
  return session.timerStartCommandQueued;
}

bool requestRemoteRetare() {
  if (!session.config.autoTare) {
    return false;
  }
  ScaleCommand command;
  command.type = ScaleCommandType::TARE_ONLY;
  command.cycleId = session.id;
  command.autoTare = true;
  command.cupWeightRequestId = allocateCupWeightRequestId();
  command.commandFeedbackExpected =
      getScaleLinkSnapshot().features.has(ScaleFeatureCommandAudibleFeedback);
  if (!enqueueScaleCommand(command)) return false;
  scaleProfileNoteEvent(ScaleProfileEvent::TARE_REQUEST, millis(),
                        {.connectionGeneration = scaleConnectionGenerationNow(),
                         .arg1 = command.cupWeightRequestId,
                         .arg2 = static_cast<uint32_t>(ScaleProfileTareOrigin::RETARE)});
  session.retareRequestId = command.cupWeightRequestId;
  trackCupWeightTare(command.cupWeightRequestId);
  return true;
}

bool tryQueueRemoteTimerStop() {
  if (!session.stopTimerRequested || session.stopTimerCommandQueued ||
      session.timerStopResult == TimerStopResult::WRITE_SUCCEEDED ||
      session.stopTimerAttempts >= SCALE_STOP_MAX_ATTEMPTS ||
      tickReached(millis(), session.stopTimerRetryDeadlineMs) ||
      !scaleAvailable()) {
    return false;
  }
  ScaleCommand command;
  command.type = ScaleCommandType::STOP_TIMER;
  command.cycleId = session.id;
  command.commandFeedbackExpected =
      getScaleLinkSnapshot().features.has(ScaleFeatureCommandAudibleFeedback);
  ++session.stopTimerAttempts;
  session.stopTimerLastAttemptMs = millis();
  if (!enqueueScaleCommand(command, session.remoteTimerStartSettled)) {
    session.timerStopResult = TimerStopResult::NOT_ATTEMPTED;
    return false;
  } else {
    session.timerStopResult = TimerStopResult::PENDING;
    session.stopTimerCommandQueued = true;
    serialTraceCategoryf(LogLevel::DEBUG, DebugCategory::SCALE,
                         "Remote timer stop queued for cycle %lu",
                         static_cast<unsigned long>(session.id));
    return true;
  }
}

void requestRemoteTimerStop() {
  if (!session.timerStartCommandQueued || session.stopTimerRequested) {
    return;
  }

  session.stopTimerRequested = true;
  session.stopTimerRetryDeadlineMs = millis() + SCALE_STOP_RETRY_WINDOW_MS;
  if (!tryQueueRemoteTimerStop()) {
    session.timerStopResult = TimerStopResult::NOT_ATTEMPTED;
    serialTraceCategoryf(LogLevel::DEBUG, DebugCategory::SCALE,
                         "Remote timer stop deferred for cycle %lu",
                         static_cast<unsigned long>(session.id));
  }
}

void serviceRemoteTimerStopRetry() {
  if (!session.stopTimerRequested || session.stopTimerCommandQueued ||
      session.timerStopResult == TimerStopResult::WRITE_SUCCEEDED ||
      session.stopTimerAttempts >= SCALE_STOP_MAX_ATTEMPTS ||
      tickReached(millis(), session.stopTimerRetryDeadlineMs)) {
    return;
  }
  if (session.stopTimerAttempts > 0 &&
      elapsedMs(session.stopTimerLastAttemptMs) <
          SCALE_STOP_RETRY_INTERVAL_MS) {
    return;
  }
  (void)tryQueueRemoteTimerStop();
}

// A scale in an automatic mode accepts the start and leaves its timer still.
// Two readings of that timer, once per start, tell. A lower reading means the
// scale had not shown its restart yet, so it becomes the first one.
void serviceRemoteTimerCheck(const ScaleLinkSnapshot &link) {
  if (session.timerCheckGeneration == 0) return;
  if (session.stopTimerRequested ||
      link.connectionGeneration != session.timerCheckGeneration ||
      !link.features.has(ScaleFeatureTimerInWeightFrame)) {
    session.timerCheckGeneration = 0;
    return;
  }
  if (!link.timerValid || link.timerAgeMs > SCALE_TIMER_CHECK_FRESH_MS) return;
  const uint32_t readAtMs = millis() - link.timerAgeMs;
  const auto elapsed = static_cast<int32_t>(readAtMs - session.timerCheckAtMs);
  if (link.timerMs < session.timerCheckMs) {
    if (session.timerCheckMs == UINT32_MAX &&
        elapsed < static_cast<int32_t>(SCALE_TIMER_CHECK_DELAY_MS)) return;
    session.timerCheckMs = link.timerMs;
    session.timerCheckAtMs = readAtMs;
  } else if (elapsed >= static_cast<int32_t>(SCALE_TIMER_CHECK_SPAN_MS)) {
    session.timerCheckGeneration = 0;
    session.remoteTimerStuck = link.timerMs == session.timerCheckMs;
    if (session.remoteTimerStuck) {
      addDebugEvent(DebugCategory::SCALE, DebugCode::SCALE_TIMER_NOT_RUNNING,
                    static_cast<int32_t>(link.timerMs));
    }
  }
}
// ---------------------------------------------------------------------------
// Brew policy + scale sense + cup (domain headers). Orchestrator glue follows.
// These layers stay decoupled: no paddle/momentary internals, no direct calls
// between brew ↔ cup ↔ scale — this file applies their effects.
// ---------------------------------------------------------------------------

void notifyWebhookFirstDrop(const FirstFlowObservation &observation);

void profileControlState(uint32_t captureSequence = 0, uint32_t evidenceConnection = 0);
// Observe all exits of sample/timer handlers, including early rejection. The
// callback only reads control-owned scalars; it never services control logic.
struct ProfileControlObservation {
  uint32_t captureSequence = 0;
  uint32_t connection = 0;
  ProfileControlObservation() { profileControlState(); }
  ~ProfileControlObservation() { profileControlState(captureSequence, connection); }
};

#include "OpenBrewByWeightCupPresence.h"
#include "OpenBrewByWeightBrew.h"
#include "OpenBrewByWeightRinse.h"
#include "OpenBrewByWeightScaleSense.h"
void serviceCupWeight(const ScaleLinkSnapshot &link = getScaleLinkSnapshot()) {
  auto &mass = cupPresence.weight;
  const uint32_t droppedEvents = scaleWorkerDroppedEventCount();
  if (droppedEvents != mass.droppedEvents) {
    invalidateCupWeight();
    mass.sampleSequence = 0;
    mass.droppedEvents = droppedEvents;
  }
  if (!scaleLinkAvailable(link) ||
      mass.connectionGeneration != link.connectionGeneration ||
      mass.sampleSequence == 0 ||
      elapsedMs(mass.sampleAtMs) > MAX_AUTOMATION_WEIGHT_AGE_MS ||
      !cupPresenceIsKnown()) invalidateCupWeight();
  if (mass.pendingId != 0 && elapsedMs(mass.pendingAtMs) >
      SCALE_ATT_TIMEOUT_MS + runtimeConfig.postTareBaselineGraceMs) {
    invalidateCupWeight();
    cupPresence.emptyAnchorG = NAN;
    mass.pendingId = 0;
  }
}
bool observeCupWeight(float weight, uint32_t atMs, uint32_t sequence,
                      uint32_t generation) {
  serviceCupWeight();
  auto &mass = cupPresence.weight;
  const uint32_t currentGeneration = scaleConnectionGenerationNow();
  if (mass.settingsGeneration != cupSettingsGeneration) {
    if (cupPresence.placementId == 0) invalidateCupWeight();
    mass.unloadSamples = 0;
    mass.unloadQualified = false;
    resetCupPlaceStabilityStreak();
    mass.settingsGeneration = cupSettingsGeneration;
  }
  if (generation == 0) generation = currentGeneration;
  if (!std::isfinite(weight) || fabsf(weight) > MAX_PARSED_WEIGHT_G || generation != currentGeneration ||
      elapsedMs(atMs) > MAX_AUTOMATION_WEIGHT_AGE_MS ||
      (mass.sampleSequence != 0 && mass.connectionGeneration == generation &&
       (!tickAfter(sequence, mass.sampleSequence) ||
        tickBefore(atMs, mass.sampleAtMs)))) {
    resetCupSampleEvidence();
    approveScaleTareSample(WeightSample{});
    return false;
  }
  if (mass.sampleSequence != 0 && atMs - mass.sampleAtMs >
      runtimeConfig.retareStabilityMaxGapMs) invalidateCupWeight();
  mass.sampleAtMs = atMs;
  mass.sampleSequence = sequence;
  mass.connectionGeneration = generation;
  approveScaleTareSample(WeightSample{weight, atMs, sequence, generation});
  return true;
}
void trackCupWeightTare(uint32_t requestId) {
  serviceCupWeight();
  auto &mass = cupPresence.weight;
  if (mass.pendingId != 0) {
    invalidateCupWeight();
    cupPresence.emptyAnchorG = NAN;
  }
  mass.pendingId = requestId;
  mass.pendingAtMs = millis();
  mass.pendingPlacementId = cupPresencePlacementId();
  mass.pendingEmptyAnchorG = mass.sampleSequence != 0 &&
      elapsedMs(mass.sampleAtMs) <= MAX_AUTOMATION_WEIGHT_AGE_MS &&
      mass.connectionGeneration == scaleConnectionGenerationNow()
      ? cupPresence.emptyAnchorG : NAN;
  mass.emptyValid = false;
  mass.emptySamples = 0;
  mass.pendingValid = mass.valid && cupPresenceState() == CupPresenceState::PRESENT &&
      cupPresenceIsKnown() && mass.sampleSequence != 0 &&
      scaleAvailable() && mass.connectionGeneration ==
          scaleConnectionGenerationNow() &&
      elapsedMs(mass.sampleAtMs) <= MAX_AUTOMATION_WEIGHT_AGE_MS;
}
void finishCupWeight(uint32_t requestId, bool succeeded, bool uncertain,
                     float preTareWeightG = NAN) {
  serviceCupWeight();
  auto &mass = cupPresence.weight;
  if (requestId == 0 || requestId != mass.pendingId) return;
  if (succeeded) {
    const bool samePlacement = mass.pendingPlacementId == cupPresencePlacementId();
    // A tare that zeroed a minimum cup above every plausible empty pan proves
    // a cup set down too late to qualify as a placement.
    const bool inferCup = samePlacement && cupPresenceState() == CupPresenceState::ABSENT &&
        !cupPresence.referenceUncertain && std::isfinite(preTareWeightG) &&
        preTareWeightG >= cupLoadFloorG(mass.pendingEmptyAnchorG, false);
    cupPresence.emptyAnchorG = samePlacement ? mass.pendingEmptyAnchorG - preTareWeightG : NAN;
    if (inferCup) {
      commitCupPlacement({.thresholdG = cupPresence.emptyAnchorG + runtimeConfig.minimumCupWeightG},
                         millis(), false, -cupPresence.emptyAnchorG);
      scaleProfileNoteEvent(ScaleProfileEvent::CUP_PLACED, millis(),
                            {.connectionGeneration = mass.connectionGeneration,
                             .weightG = preTareWeightG, .arg1 = cupPresencePlacementId(),
                             .arg2 = 1});
      serialTraceCategoryf(LogLevel::INFO, DebugCategory::SCALE,
                           "Cup detected from the tare: %.1f g on the pan",
                           static_cast<double>(preTareWeightG));
    } else {
      mass.valid = mass.pendingValid && std::isfinite(preTareWeightG) &&
          cupPresenceState() == CupPresenceState::PRESENT && samePlacement;
    }
    mass.absent.valid = false;  // An empty plateau read before the new zero.
    if (std::isfinite(cupPresence.emptyAnchorG)) {
      scaleProfileNoteEvent(ScaleProfileEvent::CUP_ANCHOR_CHANGED, millis(),
                            {.arg1 = mass.pendingPlacementId,
                             .arg2 = static_cast<uint32_t>(
                                 weightToCentigrams(cupPresence.emptyAnchorG))});
    }
  } else if (uncertain) {
    invalidateCupWeight();
    cupPresence.emptyAnchorG = NAN;
  }
  mass.pendingId = 0;
  mass.pendingValid = false;
}
#include "OpenBrewByWeightIdleTare.inc"

uint32_t webhookUnixSecAt(uint32_t occurredAtMs) {
  if (!g_wallClock.synced()) return 0U;
  const uint32_t nowMs = millis();
  const uint32_t nowUtcSec = g_wallClock.nowUtcSec(nowMs);
  const uint32_t ageSec = static_cast<uint32_t>(nowMs - occurredAtMs) / 1000U;
  return nowUtcSec >= ageSec ? nowUtcSec - ageSec : 0U;
}

WebhookEvent baseWebhookEvent(WebhookEventType type, WebhookOccurrence occurrence) {
  WebhookEvent event;
  event.type = type;
  event.cycleId = occurrence.cycleId;
  event.uptimeMs = occurrence.atMs;
  event.unixSec = webhookUnixSecAt(occurrence.atMs);
  event.bootId = currentBootId();
  return event;
}

#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
void queueWebhookBrewStart() {
  if (!webhookBrewStartPending) return;
  webhookBrewStartPending = false;
  const WebhookConfig config = networkManager.webhookConfig();
  if (!config.enabled || !config.brewState) return;
  const uint32_t startedAtMs = session.circuitClosedAtMs != 0U
                                   ? session.circuitClosedAtMs
                                   : session.startedAtMs;
  WebhookEvent event = baseWebhookEvent(WebhookEventType::BREWING, {session.id, startedAtMs});
  event.targetWeightG = goalWeightDgToGrams(session.config.goalWeightDg);
  event.presetId = session.activePresetId;
  copyCString(event.presetName, sizeof(event.presetName), session.activePresetName);
  (void)networkManager.enqueueWebhook(event);
}

void serviceWebhookBrewStart() {
  if (!webhookBrewStartPending || !session.active) return;
  const uint32_t ageMs = elapsedMs(session.startedAtMs);
  if ((ageMs >= WEBHOOK_START_MIN_DELAY_MS && currentWeightIsFresh() &&
       currentWeightSequence != session.weightSequenceAtStart) ||
      ageMs >= WEBHOOK_START_MAX_DELAY_MS) {
    queueWebhookBrewStart();
  }
}

void notifyWebhookFirstDrop(const FirstFlowObservation &observation) {
  queueWebhookBrewStart();
  const WebhookConfig config = networkManager.webhookConfig();
  if (!config.enabled || !config.firstDrop) return;
  WebhookEvent event = baseWebhookEvent(WebhookEventType::FIRST_DROP, {session.id, observation.atMs});
  const uint32_t anchor = session.circuitClosedAtMs != 0
                              ? session.circuitClosedAtMs
                              : session.startedAtMs;
  event.firstDropValid = tickReached(observation.atMs, anchor);
  event.firstDropMs = event.firstDropValid ? observation.atMs - anchor : 0;
  event.weightValid = std::isfinite(observation.weightG);
  event.weightG = event.weightValid ? observation.weightG : 0.0f;
  event.targetWeightG = goalWeightDgToGrams(session.config.goalWeightDg);
  event.presetId = session.activePresetId;
  copyCString(event.presetName, sizeof(event.presetName), session.activePresetName);
  (void)networkManager.enqueueWebhook(event);
}
#else
void notifyWebhookFirstDrop(const FirstFlowObservation &observation) {
  (void)observation;
  ++hostFirstDropWebhookCount;
}
void serviceWebhookBrewStart() {}
#endif

#if defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
#define OPEN_BREW_BY_WEIGHT_SCALE_WORKER_IN_ORCHESTRATOR
#include "OpenBrewByWeightScaleWorker.cpp"
#endif

// Called by the control publisher. Worker locks are acquired before the
// publication lock; diagnostic readers only see the committed scalar copy.
CupTareDiagnostics captureCupTareDiagnostics() {
  serviceCupWeight();
  CupTareDiagnostics out;
  out.weightG = cupPresence.weight.weightG;
  out.weightValid = cupPresence.weight.valid;
  out.accessoryState = idleAccessoryState();
  out.accessoryG = idleTare.knownAccessoryMassG;
  const IdleTareStatus status = idleScaleTareStatus();
  out.cupState = static_cast<uint8_t>(cupPresenceState());
  out.holdTransitions = cupPresence.holdTransitions;
  out.inNegativeHole = cupPresence.inNegativeHole;
  out.tared = cupPresenceIsTared();
  out.referenceKnown = cupPresenceIsKnown();
  out.emptyReferenceBlocked = !session.active &&
      cupPresenceState() == CupPresenceState::ABSENT && cupPresence.inNegativeHole &&
      !std::isfinite(cupPresence.emptyAnchorG) && !cupPresence.holdTransitions &&
      cupPresence.weight.pendingId == 0 &&
      idleTare.lastWeightG >= cupPresence.holeWeightG + runtimeConfig.minimumCupWeightG;
  out.absentObserved = idleTare.absentObserved;
  out.removedConfirmations = cupPresence.removedConfirmations;
  out.stabilitySamples = cupPresence.placeStabilitySamples;
  out.phase = static_cast<uint8_t>(status.phase);
  out.eligibilityReason = static_cast<uint8_t>(idleTare.eligibilityReason);
  out.lastReason = static_cast<uint8_t>(idleTare.lastReason);
  out.holeWeightG = cupPresence.holeWeightG;
  out.candidateWeightG = cupPresence.placeCandidateWeightG;
  out.occupiedReferenceG = cupPresenceReferenceG();
  out.requestMinimumG = idleTare.requestMinimumG;
  out.requestMaximumG = idleTare.requestMaximumG;
  out.lastWeightG = idleTare.lastWeightG;
  out.anchorDeltaG = !session.active && cupPresenceState() == CupPresenceState::ABSENT &&
      !cupPresence.weight.emptyValid && std::isfinite(cupPresence.emptyAnchorG)
      ? idleTare.lastWeightG - cupPresence.emptyAnchorG : NAN;
  out.anchorWaitMs = std::isfinite(out.anchorDeltaG) && cupPresence.weight.offAnchorSamples != 0
      ? millis() - cupPresence.weight.offAnchorStartedAtMs : 0;
  out.placementId = cupPresencePlacementId();
  out.requestPlacementId = idleTare.placementId;
  out.requestId = idleTare.requestId;
  out.connectionGeneration = idleTare.connectionGeneration;
  out.configRevision = idleTare.configRevision;
  out.requestedAtMs = idleTare.requestedAtMs;
  out.startedAtMs = idleTare.requestId != 0 ? status.startedAtMs : idleTare.lastStartedAtMs;
  out.writtenAtMs = idleTare.requestId != 0 ? status.writtenAtMs : idleTare.lastWrittenAtMs;
  out.effectAtMs = idleTare.effectAtMs;
  out.captureBoundary = idleTare.requestId != 0 ? status.captureBoundary
                                               : idleTare.lastCaptureBoundary;
  out.lastSampleAtMs = idleTare.lastSampleAtMs;
  out.lastPacketSequence = idleTare.lastPacketSequence;
  out.lastCaptureSequence = idleTare.lastCaptureSequence;
  out.lastTerminalRequestId = idleTare.lastTerminalRequestId;
  out.lastTerminalAtMs = idleTare.lastTerminalAtMs;
  out.rejectedSamples = idleTare.rejectedSamples;
  scaleCriticalEventMux.lock();
  out.droppedSamples = scaleWeightEventDrops;
  scaleCriticalEventMux.unlock();
  return out;
}

void copyDebugExportExtras(DebugExportExtras &out,
                           const ControlStatusSnapshot &control) {
  out = DebugExportExtras{};
  if (session.active) {
    out.sessionActive = true;
    out.sessionAutomaticEnabled = session.automaticEnabled;
    out.sessionBbwProtectionEnabled = session.bbwProtectionEnabled;
    out.sessionBbwProtectionEnded = session.bbwProtectionEnded;
    out.sessionStartedWithScale = session.startedWithScale;
    out.sessionScaleWasLost = session.scaleWasLost;
    out.sessionCupRemovedPending = session.cupRemovedPending;
    out.sessionExtractionExtended = session.extractionExtended;
    out.sessionSlowExtractionExtended = session.slowExtractionExtended;
    out.sessionTargetReachedEarly = session.targetReachedEarly;
    out.sessionAutoToManualGuardArmed = session.autoToManualGuardArmed;
    out.sessionAutoToManualGuardEnforced = session.autoToManualGuardEnforced;
    out.sessionAccidentalTouchHolding = session.accidentalTouchHolding;
    out.sessionAccidentalTouchPhase =
        static_cast<uint8_t>(session.accidentalTouchPhase);
    out.sessionAccidentalTouchClass =
        static_cast<uint8_t>(session.accidentalTouchClass);
    out.sessionAccidentalTouchPendingCount = session.accidentalTouchPendingCount;
    out.sessionActivePresetId = session.activePresetId;
    out.sessionWeightControlState =
        static_cast<uint8_t>(session.weightControlState);
    out.sessionId = session.id;
    out.sessionStartedAtMs = session.startedAtMs;
    out.sessionFirstDropMs = session.firstDropMs;
    out.sessionAutoToManualGuardDeadlineAtMs =
        session.autoToManualGuardDeadlineAtMs;
    out.sessionTargetReachedAtMs = session.targetReachedAtMs;
  }
  {
    const CupTareDiagnostics &cup = control.cupTare;
    out.cupTare = cup;
    out.cupState = cup.cupState;
    out.cupHoldTransitions = cup.holdTransitions;
    out.cupInNegativeHole = cup.inNegativeHole;
    out.cupRemovedConfirmations = cup.removedConfirmations;
    out.cupPlaceStabilitySamples = cup.stabilitySamples;
    out.cupHoleWeightG = cup.holeWeightG;
    out.cupPlaceCandidateWeightG = cup.candidateWeightG;
  }
  {
    const ScaleLinkSnapshot link = getScaleLinkSnapshot();
    out.scaleLinkState = static_cast<uint8_t>(link.state);
    out.scaleDisconnectSequence = link.disconnectSequence;
    out.scaleConnectionGeneration = link.connectionGeneration;
    out.scalePacketSequence = link.packetSequence;
    out.scaleWorkerProgressAtMs = link.workerProgressAtMs;
    out.scaleTimerValid = link.timerValid;
    out.scaleTimerMs = link.timerMs;
    out.scaleTimerAgeMs = link.timerAgeMs;
    copyCString(out.scaleProtocolName, sizeof(out.scaleProtocolName),
                link.protocolName);
  }
  out.relay = getRelaySafetySnapshot();
  out.rawActivatorOn = control.rawActivatorOn;
  out.physicalActivatorOn = control.physicalActivatorOn;
  out.machineRunState = static_cast<uint8_t>(control.machineRunState);
  out.machineStartAckPending = control.machineStartAckPending;
  out.machineStopAckPending = control.machineStopAckPending;
  out.machineOrphanRun = control.machineOrphanRun;
  out.noScaleShotGuardHold = control.noScaleShotGuardHold;
  out.noScaleShotGuardScaleWasAvailable =
      control.noScaleShotGuardScaleWasAvailable;
  out.cupStartGuardHold = control.cupStartGuardHold;
  out.healthHeapAlertLatched = healthHeapAlertLatched;
  out.healthStackAlertLatched = healthStackAlertLatched;
  out.healthLoopGapAlertLatched = healthLoopGapAlertLatched;
}

GuardInputs loopGuardInputs;

void observeMachineSenseFromSession(const ScaleLinkSnapshot &link) {
  MachineSense sense;
  if (session.active && session.hasWeightAnchor &&
      std::isfinite(session.lastAcceptedWeightG)) {
    sense.weightG = session.lastAcceptedWeightG;
    sense.weightSequence = session.lastAcceptedPacketSequence != 0
                               ? session.lastAcceptedPacketSequence
                               : currentWeightSequence;
  } else {
    sense.weightG = currentWeight;
    sense.weightSequence = currentWeightSequence;
  }
  sense.weightFresh = observedWeightIsFresh(millis(), link.connectionGeneration);
  sense.accidentalHold = session.accidentalTouchHolding;
  sense.brewCycleActive = session.active;
  sense.firstDropSeen = session.firstDropObserved || session.firstDropMs != 0;
  sense.scaleConnectedEdge = scaleWorkerTakeConnectedEdge();
  sense.cupRemovedEdge = pendingCupRemovedSettle;
  pendingCupRemovedSettle = false;
  machineObserveSense(sense);
}

void fillLoopGuardsFromIntention(const MachineIntention &intention,
                                 const ScaleLinkSnapshot &link) {
  loopGuardInputs.holdActive = intention.holdActive;
  loopGuardInputs.physicalOn = intention.physicalOn;
  loopGuardInputs.stablyOff = intention.stablyOff;
  loopGuardInputs.scaleAvailable = scaleLinkAvailable(link);
  loopGuardInputs.scaleUsable =
      loopGuardInputs.scaleAvailable && currentWeightIsFresh(millis(), link.connectionGeneration);
  loopGuardInputs.cup = cupPresenceIsKnown() ? cupPresenceState()
                                            : CupPresenceState::ABSENT;
  loopGuardInputs.currentWeightG = currentWeight;
  // Product reuses the machine rinse-gesture window as the blocked-start hold
  // timeout. Brew sees only this composed field, not the rinse settings.
  loopGuardInputs.blockedHoldTimeoutMs = rinseGestureLimitMs(runtimeConfig);
}

void refreshLoopGuardsFromLastIntention(
    const ScaleLinkSnapshot &link = getScaleLinkSnapshot()) {
  fillLoopGuardsFromIntention(machineLastIntention(), link);
}

void pushActivatorDrivePermission(const ScaleLinkSnapshot &link) {
  serviceIdleTare(&link);
  refreshLoopGuardsFromLastIntention(link);
  // A pending trip denies drive in both modes, so the mirror suppresses the
  // current hold instead of re-closing K1 before stateMachineTask consumes it.
  // Compatibility bypasses brew guards, while retaining the boot OFF interlock.
  const auto relay = getRelaySafetySnapshot();
  const bool tripPending = relay.tripped || relay.operationalTripped;
  if (firmwareCompatibilityMode()) {
    machineSetActivatorDriveAllowed(stopperState == StopperState::READY &&
                                    !tripPending);
    return;
  }
  // Cleaning: a paddle closes only through the program's own start; a press
  // reaches a momentary machine only while the program forwards it, and a
  // hold already forwarded stays forwarded until release.
  if (stopperState == StopperState::CLEANING) {
    machineSetActivatorDriveAllowed(
        !tripPending && (cleaning.control() == CleaningControl::LATCH || cleaningForward ||
                         (relay.closed && machineLastIntention().holdActive)));
    return;
  }
  machineSetActivatorDriveAllowed(
      !tripPending &&
      (machineWakePassthroughActive || backflushActive(stopperState) ||
       session.active || machinePressMustStop() ||
       !guardsWouldBlockActivatorDrive(loopGuardInputs)));
}

// Grace ended without a zero. If the shot-start tare left the tared load on
// the scale, measure the shot from it (software zero) so the cup can neither
// cut nor mark first drop, and keep it removable as an untared cup.
void expirePostTareBaseline() {
  const float zero = session.preTareWeightG;
  const float minCupG = runtimeConfig.minimumCupWeightG;
  const bool software = !session.retarePerformed && zero >= minCupG &&
                        observedWeight >= zero - minCupG / 2.0f;
  if (!expirePostTareBaselineIfNeeded(software ? zero : NAN)) return;
  holdCupPresenceTransitions(false);
  if (!software) return;
  session.softwareZeroG = zero;
  markTareZeroReady();
  restoreCupTareReference(false, zero);
}

void orchestratePostTareBaselineArm() {
  armPostTareBaselineWindow();
  notifyCupPresenceTare();
  holdCupPresenceTransitions(true);
}

void confirmLateRetareBaseline();

// A pre-zero packet can sit inside the baseline band: the baseline must be
// within half the pre-tare load of zero, so neither that load nor one that
// grew on it (a settling cup, coffee under a re-tare) becomes the zero. Loads
// under the touch residual cannot pass for a touch step and need no proof.
bool postTareBaselinePlausible(float weightG) {
  const float loadG = fabsf(session.preTareWeightG);
  return fabsf(weightG) <= POST_TARE_BASELINE_MAX_ABS_G &&
      !(loadG >= ACCIDENTAL_TOUCH_RESIDUAL_G && fabsf(weightG) > loadG / 2.0f);
}

void applyShotTareResult(const ScaleEvent &event) {
  const bool lateRetare = session.retarePerformed &&
      event.cupWeightRequestId == session.retareRequestId;
  const bool ended = !session.active && lateRetare && pendingFinalize.pending &&
      pendingFinalize.cycleId == session.id &&
      !tickAfter(event.receivedAtMs, pendingFinalize.endedAtMs);
  const ScaleLinkSnapshot link = getScaleLinkSnapshot();
  if (event.cycleId != session.id || !session.startedWithScale ||
      (!ended && (!session.active || stopperState != StopperState::BREW)) ||
      event.discardedStaleConnection ||
      link.state != ScaleLinkState::CONNECTED ||
      event.connectionGeneration != link.connectionGeneration ||
      (event.cupWeightRequestId != 0 && session.appliedTareRequestId != 0 &&
       !tickAfter(event.cupWeightRequestId, session.appliedTareRequestId))) return;
  session.appliedTareRequestId = event.cupWeightRequestId;
  session.tareCaptureBoundary = event.captureSequence;
  session.tareConnectionGeneration = event.connectionGeneration;
  if (lateRetare || std::isfinite(event.preTareWeightG))
    session.preTareWeightG = event.preTareWeightG;
  session.retareEffectPending = lateRetare;
  if (!ended) {
    orchestratePostTareBaselineArm();
    markTareZeroReady();
    resetDirectStopConfirmation();
  }
  session.postTareBaselineDeadlineMs =
      event.receivedAtMs + session.config.postTareBaselineGraceMs;
  confirmLateRetareBaseline();
}

void confirmLateRetareBaseline() {
  const WeightSample &zero = session.retareZeroSample;
  const uint32_t atMs = zero.atMs;
  const ScaleLinkSnapshot link = getScaleLinkSnapshot();
  if (!session.retareEffectPending ||
      session.appliedTareRequestId != session.retareRequestId ||
      zero.connectionGeneration != session.tareConnectionGeneration ||
      zero.connectionGeneration != link.connectionGeneration ||
      link.state != ScaleLinkState::CONNECTED ||
      zero.packetSequence == 0 || session.retareZeroCaptureSequence == 0 ||
      tickBefore(atMs, session.startedAtMs) ||
      !tickAfter(session.retareZeroCaptureSequence, session.tareCaptureBoundary) ||
      tickReached(atMs, session.postTareBaselineDeadlineMs) ||
      tickBefore(millis(), atMs) ||
      elapsedMs(atMs) > MAX_AUTOMATION_WEIGHT_AGE_MS ||
      !std::isfinite(zero.weightG) || !postTareBaselinePlausible(zero.weightG) ||
      (!session.active && (!pendingFinalize.pending ||
       pendingFinalize.cycleId != session.id ||
       tickAfter(atMs, pendingFinalize.endedAtMs)))) return;
  session.retareEffectPending = false;
  scaleProfileNoteEvent(ScaleProfileEvent::TARE_BASELINE_CONFIRMED, millis(),
                        {.connectionGeneration = zero.connectionGeneration,
                         .sequence = session.retareZeroCaptureSequence, .weightG = zero.weightG,
                         .arg1 = session.retareRequestId});
  session.tareCaptureBoundary = session.retareZeroCaptureSequence;
  session.firstDropMs = 0;
  shotCurveSampler.firstDrop = missingShotCurveEvent();
  markTareZeroReady();
  if (session.active) {
    session.awaitingPostTareBaseline = false;
    holdCupPresenceTransitions(false);
    // A fresh zero: what disturbed the old frame (the cup going on) cannot
    // bias the drip this shot measures; later disturbances still clear it.
    session.calibrationEligible = session.automaticEnabled;
    if (session.calibrationEligible) session.calibrationLoss = DripLearnNote::NONE;
  }
  if (pendingFinalize.pending && pendingFinalize.cycleId == session.id) {
    pendingFinalize.firstDropDs = SHOT_LOG_METRIC_MISSING;
    pendingFinalize.curve.firstDrop = missingShotCurveEvent();
    if (homeCycleResult.cycleId == session.id) {
      homeCycleResult.firstDropElapsedMs = 0;
      homeCycleResult.averageFlowValid = false;
    }
    PersistedLastShot last;
    {
      const TaskLockGuard lock(shotStoreMutex);
      last = persistedLastShot;
    }
    if (last.valid && last.cycleId == session.id) {
      last.firstDropElapsedMs = 0;
      persistLastShotSnapshot(last);
    }
  }
}

// True while accepted readings, not refused ones, still show the cup.
bool postStopTailIsFresh(const PendingShotFinalize &pending) {
  return pending.tailCount == POST_STOP_TAIL_SAMPLE_COUNT &&
         elapsedMs(pending.tailAtMs[POST_STOP_TAIL_SAMPLE_COUNT - 1U]) <= CUP_LIFT_HAND_MS;
}

// The most the cup can have gained between two times: the flow may hold for a
// second after the stop, as in the fastest recorded shot, and then fades.
float postStopDripG(const PendingShotFinalize &pending, uint32_t fromMs, uint32_t toMs) {
  const auto flowedS = [&pending](uint32_t atMs) {
    const float s = static_cast<float>(ticksSince(atMs, pending.endedAtMs)) / 1000.0f;
    return s < 1.0f ? s : 2.0f - expf(1.0f - s);
  };
  const int32_t rateX100 = pending.tailRateX100 > 0 ? pending.tailRateX100 : corridor::MAX_RATE_X100;
  return static_cast<float>(rateX100) / 1000.0f * (flowedS(toMs) - flowedS(fromMs));
}

void notePostStopTailSample(PendingShotFinalize &pending, WeightSample sample) {
  const float weightG = sample.weightG;
  const uint32_t atMs = sample.atMs;
  // Readings back after a second away (a hand, silence) start the ring and
  // the settle time over: the drip went on unseen.
  if (pending.tailCount > 0 &&
      atMs - pending.tailAtMs[pending.tailCount - 1U] > MAX_AUTOMATION_WEIGHT_AGE_MS) {
    if (!std::isfinite(pending.tailFloorG)) {
      pending.tailFloorG = pending.tailG[pending.tailCount - 1U];
      pending.tailMedianAtMs = pending.tailAtMs[pending.tailCount - 1U];
    }
    pending.tailCount = 0;
    pending.tailPlateauAtMs = atMs;
  }
  pending.tailMaxG = pending.tailCount == 0
                         ? weightG
                         : fmaxf(pending.tailMaxG, weightG);
  // A still cup holds its scale step, so any reading a step above the plateau
  // is the drip creeping and restarts the settle time; a dip does not.
  if (weightG >= pending.tailPlateauG + DRIP_SETTLE_RISE_G) pending.tailPlateauAtMs = atMs;
  if (pending.tailCount > 0 &&
      static_cast<uint32_t>(
          atMs - pending.tailAtMs[pending.tailCount - 1U]) <
          POST_STOP_TAIL_SAMPLE_SPACING_MS) {
    return;
  }
  if (pending.tailCount < POST_STOP_TAIL_SAMPLE_COUNT) {
    pending.tailG[pending.tailCount] = weightG;
    pending.tailAtMs[pending.tailCount] = atMs;
    ++pending.tailCount;
  } else {
    memmove(&pending.tailG[0], &pending.tailG[1],
            (POST_STOP_TAIL_SAMPLE_COUNT - 1U) * sizeof(float));
    memmove(&pending.tailAtMs[0], &pending.tailAtMs[1],
            (POST_STOP_TAIL_SAMPLE_COUNT - 1U) * sizeof(uint32_t));
    pending.tailG[POST_STOP_TAIL_SAMPLE_COUNT - 1U] = weightG;
    pending.tailAtMs[POST_STOP_TAIL_SAMPLE_COUNT - 1U] = atMs;
  }
  // A full ring spans POST_STOP_TAIL_MIN_COVERAGE_MS by its spacing.
  if (pending.tailCount < POST_STOP_TAIL_SAMPLE_COUNT) {
    return;
  }
  float sorted[POST_STOP_TAIL_SAMPLE_COUNT];
  memcpy(sorted, pending.tailG, sizeof(sorted));
  sortFewWeights(sorted, POST_STOP_TAIL_SAMPLE_COUNT);
  constexpr size_t MIDDLE = POST_STOP_TAIL_SAMPLE_COUNT / 2U;
  pending.tailMedianG = sorted[MIDDLE];
  // A median above what one step of drip explains is a load on the scale: the
  // floor stays at the weight before it, so taking it off is not a fall. After
  // a gap the drip counts by half: a load the ceiling refused comes back as
  // soon as the full flow could explain it.
  if (!std::isfinite(pending.tailFloorG)) {
    pending.tailFloorG = sorted[MIDDLE - 1U];
    pending.tailMedianAtMs = pending.tailAtMs[MIDDLE - 1U];
  }
  const bool afterGap = static_cast<int32_t>(pending.tailMedianAtMs - pending.tailAtMs[0]) < 0;
  const float dripG =
      afterGap ? 0.5f * postStopDripG(pending, pending.tailMedianAtMs, pending.tailAtMs[MIDDLE])
               : postStopDripG(pending, pending.tailAtMs[MIDDLE - 1U], pending.tailAtMs[MIDDLE]);
  const bool loaded =
      pending.tailMedianG > pending.tailFloorG + dripG + bbwEwma::DRIP_PHYSICS_ALLOWANCE_G;
  if (!loaded) pending.tailFloorG = fmaxf(pending.tailFloorG, pending.tailMedianG);
  pending.tailMedianAtMs = pending.tailAtMs[MIDDLE];
  // fmaxf ignores the NAN the highest median starts from.
  pending.tailSettledG = fmaxf(pending.tailSettledG, pending.tailMedianG);
  // A median that rises by a drip restarts the settle time; a dip does not.
  if (!std::isfinite(pending.tailPlateauG) ||
      pending.tailMedianG >= pending.tailPlateauG + DRIP_SETTLE_RISE_G) {
    pending.tailPlateauG = pending.tailMedianG;
    pending.tailPlateauAtMs = atMs;
  }
  // Once a load is off, the next drip rises from the coffee, not from the load.
  if (!loaded) pending.tailPlateauG = fminf(pending.tailPlateauG, pending.tailFloorG);
}

// Settled weight of the plausible post-stop tail: its last median. Early
// samples are still rising, so a tail too sparse to settle falls back to its
// running max. Coffee never leaves the cup, so a fall below the floor is the cup
// or the scale moving, and the floor is the yield. Once the hold has noted a
// settle, any fall counts; before one, a fall too small to tell from a light
// press let go is followed.
struct PostStopYield {
  float weightG;
  YieldRule rule;
  float otherG;  // the candidate the rule left out; NAN when it had none
};

PostStopYield postStopYield(const PendingShotFinalize &pending, float fallbackG) {
  if (pending.tailCount == 0) return {fallbackG, YieldRule::LIVE_READING, NAN};
  if (!std::isfinite(pending.tailSettledG))
    return {pending.tailMaxG, YieldRule::HIGHEST_READING, pending.tailG[pending.tailCount - 1U]};
  const bool settled = std::isfinite(pending.dripSettleG);
  const float heldG = settled ? pending.dripSettleG : pending.tailFloorG;
  if (pending.tailMedianG < heldG - (settled ? 0.0f : bbwEwma::DRIP_PHYSICS_ALLOWANCE_G))
    return {heldG, settled ? YieldRule::SETTLED : YieldRule::HIGHEST_MEDIAN, pending.tailMedianG};
  return {pending.tailMedianG, YieldRule::LAST_MEDIAN, heldG};
}

// The yield of a hold cut short before its tail filled: the weight at the stop,
// or what two readings since then show. A single one may be the hand's.
float lastKnownYieldG(const PendingShotFinalize &pending) {
  if (pending.tailCount < 2 || std::isfinite(pending.tailSettledG))
    return pending.lastKnownWeightG;
  float sorted[POST_STOP_TAIL_SAMPLE_COUNT];
  memcpy(sorted, pending.tailG, sizeof(sorted));
  sortFewWeights(sorted, pending.tailCount);
  return fmaxf(pending.lastKnownWeightG, sorted[pending.tailCount - 2U]);
}

// A post-stop reading cannot exceed the last trusted weight by more than the
// drip since then: the last accepted reading until the ring first fills, then
// its highest median. Without a rate that describes the flow at the stop, the
// drip is the most any flow leaves. Once the hold has noted a settle no flow
// is left to allow for; a hand taking the cup presses first.
float postStopCeilingG(const PendingShotFinalize &pending, uint32_t atMs) {
  if (pending.dripSettles > 0) return pending.tailSettledG + bbwEwma::DRIP_PHYSICS_ALLOWANCE_G;
  const bool settled = std::isfinite(pending.tailSettledG);
  if (!settled && !pending.lastKnownWeightValid) return INFINITY;
  return (settled ? pending.tailSettledG : pending.lastKnownWeightG) +
         postStopDripG(pending, settled ? pending.tailMedianAtMs : pending.tailRefAtMs, atMs) +
         bbwEwma::DRIP_PHYSICS_ALLOWANCE_G;
}

// Coffee filling a cup-less pan can look stable over the placement window;
// a late cup must stand half a minimum cup above the lowest accepted reading
// of the second before that window started, both in shot coordinates.
// `placement` is the settled reading at its window's start time.
bool cupPlacementIsStep(WeightSample placement) {
  const float startS = static_cast<float>(ticksSince(placement.atMs, shot.startMs)) / 1000.0f;
  float baseG = INFINITY;
  for (size_t i = shot.datapoints; i-- > 0;) {
    if (shot.timeS[i] >= startS) continue;
    baseG = fminf(baseG, shot.weight[i]);
    if (shot.timeS[i] < startS - 1.0f) break;
  }
  return !std::isfinite(baseG) ||
         baseG < placement.weightG - session.softwareZeroG - runtimeConfig.minimumCupWeightG / 2.0f;
}

// A software zero stands in for a start tare the scale acknowledged but had
// not applied when grace ended. If that zero lands within one more grace, on
// the connection that acknowledged it (none without a successful tare
// write, which cannot zero the scale), the raw reading drops to within half
// a minimum cup of zero. Two consecutive such packets that cup removal did
// not claim are the zero: the shot keeps the coffee already weighed and
// continues from it. A later or suspended drop is more likely a lift, so it
// stays with cup removal and the below-empty net. A lift of a cup the
// detector never saw reads the same; only its return tells them apart: two
// consecutive raw packets within half a minimum cup of the dropped zero
// plus the shot weight (the cup and the coffee it held, which a real scale
// zero never adds back) restore that zero, and the shot no longer learns.
// True while the first packet is held.
bool holdLateStartTare(WeightSample raw) {
  const float rawG = raw.weightG;
  const float halfCupG = runtimeConfig.minimumCupWeightG / 2.0f;
  const bool undo = session.lateTareDroppedZeroG > 0.0f;
  if (!shouldTrackWeight() || raw.connectionGeneration != session.tareConnectionGeneration ||
      (undo ? !session.hasWeightAnchor ||
                  fabsf(rawG - session.lastAcceptedWeightG - session.lateTareDroppedZeroG) > halfCupG
            : session.softwareZeroG <= 0.0f || session.cupRemovedPending ||
                  session.weightControlState == WeightControlState::SUSPENDED ||
                  ticksSince(raw.atMs, session.postTareBaselineDeadlineMs) >=
                      static_cast<int32_t>(session.config.postTareBaselineGraceMs) ||
                  fabsf(rawG) > halfCupG || !postTareBaselinePlausible(rawG))) {
    session.lateTareSequence = 0;
    return false;
  }
  if (session.lateTareSequence == 0 ||
      raw.packetSequence != (session.lateTareSequence == UINT32_MAX ? 1U : session.lateTareSequence + 1U)) {
    session.lateTareSequence = raw.packetSequence;
    shotCurveSampler.markBreak();
    shotTrace().noteHeld();
    return true;
  }
  if (undo) {
    addDebugEvent(DebugCategory::SCALE, DebugCode::SCALE_LATE_TARE_UNDONE,
                  weightToCentigrams(session.lateTareDroppedZeroG),
                  weightToCentigrams(session.lastAcceptedWeightG));
    session.softwareZeroG = session.lateTareDroppedZeroG;
    session.lateTareDroppedZeroG = 0.0f;
    loseCalibration(DripLearnNote::CUP_LIFTED);
  } else {
    const float keptG = session.hasWeightAnchor ? fmaxf(0.0f, session.lastAcceptedWeightG) : 0.0f;
    addDebugEvent(DebugCategory::SCALE, DebugCode::SCALE_LATE_TARE_RECOGNIZED,
                  weightToCentigrams(session.softwareZeroG), weightToCentigrams(keptG));
    session.lateTareDroppedZeroG = session.softwareZeroG;
    session.softwareZeroG = -keptG;
  }
  session.lateTareSequence = 0;
  markShotCurveBreak();
  return false;
}

bool recordWeightSampleWithProvenance(float weight, uint32_t receivedAtMs,
                                      uint32_t packetSequence,
                                      uint32_t connectionGeneration,
                                      uint32_t captureSequence = 0) {
  ProfileControlObservation profile;
  profile.captureSequence = captureSequence;
  profile.connection = connectionGeneration;
  // Observes the control decision about this sample. Accepted rows carry the
  // packet sequence; rejected rows carry the DebugCode and reference.
  const auto profileDecision = [&](bool accepted, DebugCode reason, float referenceG) {
    scaleProfileNoteEvent(
        accepted ? ScaleProfileEvent::WEIGHT_ACCEPTED : ScaleProfileEvent::WEIGHT_REJECTED,
        millis(),
        {.connectionGeneration = connectionGeneration, .sequence = captureSequence,
         .weightG = weight,
         .arg1 = accepted ? packetSequence : static_cast<uint32_t>(reason),
         .arg2 = accepted ? 0 : static_cast<uint32_t>(weightToCentigrams(referenceG))});
  };
  shotTrace().noteReading(receivedAtMs);
  session.postTareReadingSeen = true;  // Pre-write readings were dropped upstream.
  const bool touchProvenanceValid = packetSequence != 0 && connectionGeneration != 0;
  const TouchStopEvidence previousTouchStop = session.touchStop;
  session.touchStop = {};  // Only a qualifying touch sample may retain evidence.
  if (!std::isfinite(weight) || fabsf(weight) > MAX_PARSED_WEIGHT_G) {
    resetCupSampleEvidence();
    approveScaleTareSample(WeightSample{});
    serialTraceCategory(LogLevel::WARNING, DebugCategory::SCALE,
                        "Invalid or out-of-range weight ignored");
    rejectScaleSample(DebugCode::SCALE_SAMPLE_REJECTED_INVALID, weight);
    profileDecision(false, DebugCode::SCALE_SAMPLE_REJECTED_INVALID, 0);
    return false;
  }

  if (connectionGeneration == 0) {
    connectionGeneration = session.ownedConnectionGeneration;
  }
  if (packetSequence == 0) {
    packetSequence = session.lastAcceptedPacketSequence == UINT32_MAX
                         ? 1U
                         : session.lastAcceptedPacketSequence + 1U;
  }
  if (session.retarePerformed &&
      (session.retareEffectPending || session.appliedTareRequestId != session.retareRequestId) &&
      postTareBaselinePlausible(weight) &&
      connectionGeneration == scaleConnectionGenerationNow() &&
      (!session.hasWeightAnchor ||
       (tickAfter(receivedAtMs, session.lastAcceptedWeightAtMs) &&
        tickAfter(packetSequence, session.lastAcceptedPacketSequence)))) {
    session.retareZeroSample = {weight, receivedAtMs, packetSequence, connectionGeneration};
    session.retareZeroCaptureSequence = captureSequence;
    confirmLateRetareBaseline();
  }

  if ((runtimeConfig.autoTareOutsideBrew || idleTare.requestId != 0) &&
      !session.active &&
      !observeIdleTareSample(weight, receivedAtMs, packetSequence,
                             connectionGeneration, captureSequence)) {
    shotTrace().noteHeld();
    return false;
  }
  const bool placementInRange = weight >= MIN_AUTOMATION_WEIGHT_G &&
                                weight <= MAX_AUTOMATION_WEIGHT_G;
  const bool cupSampleValid = observeCupWeight(weight, receivedAtMs, packetSequence,
                                               connectionGeneration);
  // Publish the approved pre-write load before allowing the worker to claim it.
  if (cupSampleValid && !session.active && idleTare.requestId != 0)
    approveIdleScaleTareSample(idleTare.requestId,
                               {weight, receivedAtMs, packetSequence, connectionGeneration});
  const bool observedUnload = cupSampleValid && cupWeightNearKnownEmpty(weight);
  const uint32_t placementStartedAtMs = cupPresence.placeStabilityStartedAtMs;
  const CupPresenceEvent cupEvent = cupSampleValid ?
      feedCupPresence(weight, receivedAtMs, packetSequence,
                      session.active ||
                          (!runtimeConfig.autoTareOutsideBrew && idleTare.requestId == 0) ||
                          placementInRange, !session.active,
                      !session.active &&
                          (idleKnownAccessoryRemoval(weight) ||
                           idleAccessoryUnloadUnsettled(weight, receivedAtMs)),
                      // An unseen cup zeroed before connection reads ~0 g pre-tare.
                      session.active && session.config.cupProtectionEnabled &&
                          session.config.stopIfCupRemoved && session.scaleBaselineReady &&
                          !session.awaitingPostTareBaseline &&
                          fabsf(session.preTareWeightG) < runtimeConfig.minimumCupWeightG,
                      // A hand the shot's tare zeroed, released before any coffee.
                      session.active && stopperState == StopperState::BREW &&
                          session.appliedTareRequestId != 0 && session.firstDropMs == 0)
      : CupPresenceEvent::NONE;
  if (cupEvent == CupPresenceEvent::REZEROED) {
    session.softwareZeroG = weight;
    session.hasWeightAnchor = false;
    markShotCurveBreak();
  }
  if (cupEvent != CupPresenceEvent::NONE)
    addDebugEvent(DebugCategory::SCALE, DebugCode::CUP_PRESENCE_CHANGED,
                  static_cast<int32_t>(cupEvent), weightToCentigrams(weight));
  if (cupEvent == CupPresenceEvent::PLACED) {
    scaleProfileNoteEvent(ScaleProfileEvent::CUP_PLACED, millis(),
                          {.connectionGeneration = connectionGeneration,
                           .sequence = packetSequence, .weightG = weight,
                           .arg1 = cupPresencePlacementId()});
  } else if (cupEvent == CupPresenceEvent::REMOVED) {
    scaleProfileNoteEvent(ScaleProfileEvent::CUP_REMOVED, millis(),
                          {.connectionGeneration = connectionGeneration,
                           .sequence = packetSequence, .weightG = weight,
                           .arg1 = cupPresencePlacementId()});
  }
  if (!session.active && pendingFinalize.pending &&
      (observedUnload || cupEvent != CupPresenceEvent::NONE)) {
    shotTrace().noteHeld();
    machineCancelSettledWeightCutOff();
    // Back on a new connection, the cup is only new to the detector.
    cancelPendingFinalize(connectionGeneration == pendingFinalize.scaleConnectionGeneration
                              ? "Drip wait ended: the cup was lifted or moved"
                              : "Drip wait ended: the scale reconnected", 1);
  }
  if ((runtimeConfig.autoTareOutsideBrew || idleTare.requestId != 0) &&
      !session.active) {
    handleIdleCupEvent(cupEvent);
    if (cupSampleValid) observeIdleAccessory(weight, receivedAtMs);
  }
  if (cupEvent == CupPresenceEvent::REMOVED) {
    // Momentary-only IDLE_UNCONFIRMED run-state settle — independent of cut.
    pendingCupRemovedSettle = true;
    if (session.active && stopperState == StopperState::BREW &&
        !session.config.timerOnly && session.config.cupProtectionEnabled &&
        session.config.stopIfCupRemoved && session.startedWithScale) {
      session.cupRemovedPending = true;
      addDebugEvent(DebugCategory::SHOT, DebugCode::CUP_REMOVED_CONFIRMED,
                    weightToCentigrams(weight),
                    static_cast<int32_t>(elapsedMs(session.startedAtMs)));
    }
  }
  if (cupEvent == CupPresenceEvent::PLACED && session.active &&
      session.startedWithScale && retareWindowOpen() &&
      !session.awaitingPostTareBaseline && weight >= MIN_AUTOMATION_WEIGHT_G &&
      weight <= MAX_AUTOMATION_WEIGHT_G && cupPlacementIsStep({weight, placementStartedAtMs})) {
    performAutomaticRetare();
  }

  if (holdLateStartTare({weight, receivedAtMs, packetSequence, connectionGeneration})) return false;
  // Shot (and its drip tail) in shot coordinates after a software zero.
  if (session.active || pendingFinalize.pending) weight -= session.softwareZeroG;

  // First-flow markers belong to the connection that owns this cycle; a
  // foreign generation must not latch a first-drop timestamp.
  if (session.active && session.startedWithScale &&
      (session.ownedConnectionGeneration == 0 ||
       connectionGeneration == session.ownedConnectionGeneration)) {
    const FirstFlowObservation firstDrop =
        considerScaleFlowMarkers(weight, receivedAtMs, packetSequence);
    if (firstDrop.atMs != 0) {
      onFirstDropsDetected(firstDrop);
    }
  }

  const float violatedLimit =
      weight < MIN_AUTOMATION_WEIGHT_G ? MIN_AUTOMATION_WEIGHT_G : MAX_AUTOMATION_WEIGHT_G;
  if (!shouldTrackWeight()) {
    const bool valid = weight >= MIN_AUTOMATION_WEIGHT_G && weight <= MAX_AUTOMATION_WEIGHT_G;
    PendingShotFinalize &tail = pendingFinalize;
    if (session.active || !tail.pending || !tail.startedWithScale) {
      shotTrace().noteHeld();
    } else if (!tickAfter(receivedAtMs, tail.endedAtMs)) {
      profileDecision(false, DebugCode::SCALE_SAMPLE_REJECTED_PRE_CYCLE, 0);
    } else {
      // Every refused reading leaves its reason in the trace; the log keeps the
      // first above and the first below per hold. No drip explains one above the
      // ceiling (a touch, an object) or that far below the last trusted weight.
      DebugCode refusal = DebugCode::SCALE_SAMPLE_REJECTED_SLEW;
      float limitG = postStopCeilingG(tail, receivedAtMs);
      uint8_t side = 1;
      if (!valid) {
        refusal = DebugCode::SCALE_SAMPLE_REJECTED_RANGE;
        limitG = violatedLimit;
        side = 0;
      } else if (connectionGeneration != tail.scaleConnectionGeneration ||
                 !tickAfter(packetSequence, tail.curveLastSequence)) {
        refusal = connectionGeneration != tail.scaleConnectionGeneration
                      ? DebugCode::SCALE_CONNECTED  // Another connection's reading.
                      : DebugCode::SCALE_SAMPLE_REJECTED_PRE_CYCLE;
        limitG = 0.0f;
        side = 0;
      } else if (!plausibleSettledBrewWeight(weight, tail.lastKnownWeightG,
                                             tail.lastKnownWeightValid)) {
        refusal = DebugCode::SCALE_SAMPLE_REJECTED_RECOVERY;
        limitG = tail.lastKnownWeightG - MAX_RECOVERY_WEIGHT_DROP_G;
        side = 2;
      }
      const bool continuous = side == 1 && weight <= limitG;
      profileDecision(continuous, refusal, limitG);
      if (!continuous && (side & ~tail.tailRefusalsLogged) != 0) {
        tail.tailRefusalsLogged |= side;
        addDebugEvent(DebugCategory::SHOT, DebugCode::DRIP_READING_REFUSED,
                      weightToCentigrams(weight), weightToCentigrams(limitG));
      }
      tail.curveBreakPending = !continuous ||
          !appendShotCurveObservation(tail.curve, weight,
              receivedAtMs - tail.cycleStartedAtMs, tail.curveBreakPending);
      if (continuous) {
        tail.curveLastSequence = packetSequence;
        notePostStopTailSample(tail, {weight, receivedAtMs});
      }
    }
    return valid;
  }

  if ((session.weightControlState == WeightControlState::ACTIVE ||
       session.weightControlState == WeightControlState::VALIDATING) &&
      session.ownedConnectionGeneration != 0 &&
      connectionGeneration != session.ownedConnectionGeneration) {
    suspendWeightControl(DripLearnNote::SCALE_LOST);
  }

  if (weight < MIN_AUTOMATION_WEIGHT_G ||
      weight > MAX_AUTOMATION_WEIGHT_G) {
    if (fabsf(weight) > MAX_AUTOMATION_WEIGHT_G) {
      considerDirectStopSample(weight, receivedAtMs, packetSequence,
                               connectionGeneration);
    }
    weightStreamState = WeightStreamState::OVERLOAD;
    loseCalibration(DripLearnNote::OVERLOAD);
    if (session.weightControlState == WeightControlState::ACTIVE) {
      setWeightControlState(WeightControlState::VALIDATING);
    }
    session.recoveryConfirmations = 0;
    rejectScaleSample(DebugCode::SCALE_SAMPLE_REJECTED_RANGE, weight,
                      violatedLimit);
    profileDecision(false, DebugCode::SCALE_SAMPLE_REJECTED_RANGE, violatedLimit);
    return false;
  }

  if (tickBefore(receivedAtMs, shot.startMs)) {
    rejectScaleSample(DebugCode::SCALE_SAMPLE_REJECTED_PRE_CYCLE, weight);
    profileDecision(false, DebugCode::SCALE_SAMPLE_REJECTED_PRE_CYCLE, 0);
    return false;
  }

  if (session.awaitingPostTareBaseline && session.retareEffectPending &&
      tickReached(receivedAtMs, session.postTareBaselineDeadlineMs))
    expirePostTareBaseline();
  if (session.awaitingPostTareBaseline) {
    if (session.retareEffectPending) {
      shotCurveSampler.markBreak();
      shotTrace().noteHeld();
      return false;
    }
    if (postTareBaselinePlausible(weight)) {
      session.awaitingPostTareBaseline = false;
      holdCupPresenceTransitions(false);
      weightStreamState = WeightStreamState::FRESH;
      scaleProfileNoteEvent(ScaleProfileEvent::TARE_BASELINE_CONFIRMED, millis(),
                            {.connectionGeneration = connectionGeneration,
                             .sequence = captureSequence, .weightG = weight,
                             .arg1 = session.appliedTareRequestId});
      addDebugEvent(DebugCategory::SCALE, DebugCode::SCALE_TARE_BASELINE_CONFIRMED,
                    weightToCentigrams(weight),
                    ticksSince(millis(), session.postTareBaselineDeadlineMs -
                                         session.config.postTareBaselineGraceMs));
      profileDecision(true, static_cast<DebugCode>(0), 0);
      return acceptWeightIntoTrajectory({weight, receivedAtMs, packetSequence});
    }
    // Usually the reading already in flight when the tare was sent; a tare
    // that never takes effect ends in SCALE_POST_TARE_BASELINE_TIMEOUT.
    markShotCurveBreak();
    serialTraceCategoryf(LogLevel::DEBUG, DebugCategory::SCALE,
                         "Scale reading %.1fg ignored: the tare has not taken effect yet",
                         static_cast<double>(weight));
    profileDecision(false, DebugCode::SCALE_SAMPLE_REJECTED_SLEW, POST_TARE_BASELINE_MAX_ABS_G);
    return false;
  }

  bool plausible = true;
  if (session.hasWeightAnchor) {
    if (tickBefore(receivedAtMs, session.lastAcceptedWeightAtMs)) {
      plausible = false;
    } else {
      uint32_t deltaMs = receivedAtMs - session.lastAcceptedWeightAtMs;
      if (deltaMs == 0) {
        deltaMs = 1;
      }
      const float allowedDelta = AUTOMATION_WEIGHT_SLEW_ALLOWANCE_G +
          MAX_AUTOMATION_WEIGHT_SLEW_G_PER_S * static_cast<float>(deltaMs) / 1000.0f;
      plausible = fabsf(weight - session.lastAcceptedWeightG) <= allowedDelta;
    }
  }

  // Cup and coffee never weigh less than minus a minimum cup (at least the
  // default, so a tilt cannot pass for it): such a reading is an anomaly, and
  // if it persists through recovery the weight is untrusted and the
  // scale-loss backup takes over.
  const float emptyFloorG = -fmaxf(runtimeConfig.minimumCupWeightG, DEFAULT_MINIMUM_CUP_WEIGHT_G);
  const bool belowEmpty = weight < emptyFloorG;
  if (session.weightControlState == WeightControlState::ACTIVE && (!plausible || belowEmpty)) {
    weightStreamState = WeightStreamState::ANOMALOUS;
    loseCalibration(belowEmpty ? DripLearnNote::CUP_LIFTED : DripLearnNote::WEIGHT_JUMP);
    setWeightControlState(WeightControlState::VALIDATING);
    session.recoveryConfirmations = 0;
    session.recoveryLastAtMs = 0;
    session.recoveryLastPacketSequence = 0;
    // A plausible step below the floor is a range rejection, not a slew.
    const bool range = plausible && belowEmpty;
    const DebugCode code = range ? DebugCode::SCALE_SAMPLE_REJECTED_RANGE
                                 : DebugCode::SCALE_SAMPLE_REJECTED_SLEW;
    const float referenceG = range ? emptyFloorG : session.lastAcceptedWeightG;
    rejectScaleSample(code, weight, referenceG);
    profileDecision(false, code, referenceG);
    return false;
  }

  if (session.weightControlState == WeightControlState::VALIDATING ||
      session.weightControlState == WeightControlState::SUSPENDED) {
    bool recoveryPlausible = plausible;
    // Only a stream gap can hide a drop; a live anomaly (touch, overload) may
    // recover below the rejected level once three coherent samples agree.
    const bool dropFloor =
        session.weightControlState == WeightControlState::SUSPENDED;
    if (session.recoveryConfirmations > 0) {
      const bool consecutive =
          packetSequence == session.recoveryLastPacketSequence + 1U;
      const int32_t signedDelta =
          ticksSince(receivedAtMs, session.recoveryLastAtMs);
      if (!consecutive || signedDelta <= 0 ||
          static_cast<uint32_t>(signedDelta) > MAX_AUTOMATION_WEIGHT_AGE_MS) {
        recoveryPlausible = false;
      } else {
        const float allowedIncrease = AUTOMATION_WEIGHT_SLEW_ALLOWANCE_G +
            MAX_AUTOMATION_WEIGHT_SLEW_G_PER_S *
                static_cast<float>(signedDelta) / 1000.0f;
        const float change = weight - session.recoveryLastWeightG;
        recoveryPlausible = (!dropFloor || change >= -MAX_RECOVERY_WEIGHT_DROP_G) &&
                            change <= allowedIncrease;
      }
    } else if (dropFloor && session.hasWeightAnchor) {
      recoveryPlausible = recoveryPlausible &&
          weight >= session.lastAcceptedWeightG - MAX_RECOVERY_WEIGHT_DROP_G;
    }

    if (!recoveryPlausible) {
      const float referenceG = session.recoveryConfirmations > 0
                                   ? session.recoveryLastWeightG
                                   : session.lastAcceptedWeightG;
      session.recoveryConfirmations = 0;
      session.recoveryLastAtMs = 0;
      session.recoveryLastPacketSequence = 0;
      rejectScaleSample(DebugCode::SCALE_SAMPLE_REJECTED_RECOVERY, weight,
                        referenceG);
      profileDecision(false, DebugCode::SCALE_SAMPLE_REJECTED_RECOVERY, referenceG);
      return false;
    }

    ++session.recoveryConfirmations;
    session.recoveryLastAtMs = receivedAtMs;
    session.recoveryLastPacketSequence = packetSequence;
    session.recoveryLastWeightG = weight;
    if (session.recoveryConfirmations <
        WEIGHT_RECOVERY_CONFIRMATION_SAMPLES) {
      shotCurveSampler.markBreak();
      shotTrace().noteHeld();
      return false;
    }
    if (belowEmpty) {
      rejectScaleSample(DebugCode::SCALE_SAMPLE_REJECTED_RANGE, weight, emptyFloorG);
      profileDecision(false, DebugCode::SCALE_SAMPLE_REJECTED_RANGE, emptyFloorG);
      session.recoveryConfirmations = 0;
      suspendWeightControl(DripLearnNote::CUP_LIFTED);
      return false;
    }

    session.ownedConnectionGeneration = connectionGeneration;
    session.scaleDisconnectSequenceAtStart =
        getScaleLinkSnapshot().disconnectSequence;
    session.recoveryConfirmations = 0;
    // A live anomaly keeps the pre-anomaly anchor and trend so the touch
    // classifier below judges the recovered level as a step, not a plateau.
    if (dropFloor || !session.hasWeightAnchor ||
        !session.config.avoidAccidentalTouchEnabled) {
      resetWeightTrend();
      session.hasWeightAnchor = true;
      session.lastAcceptedWeightG = weight;
      session.lastAcceptedWeightAtMs = receivedAtMs;
      session.lastAcceptedPacketSequence = packetSequence;
    }
    setWeightControlState(WeightControlState::ACTIVE);
  }

  if (accidentalTouchSessionActive()) {
    const AccidentalTouchClass classified =
        evaluateAccidentalTouchSample(weight, receivedAtMs);
    if (classified == AccidentalTouchClass::TOUCH) {
      shotTrace().noteHeld();
      shotCurveSampler.accept(weight, receivedAtMs, true);
      resetDirectStopConfirmation();
      if (touchProvenanceValid) considerTouchStopSample(weight, receivedAtMs, packetSequence,
                              connectionGeneration, previousTouchStop);
      weightStreamState = WeightStreamState::FRESH;
      return true;
    }
  }

  considerDirectStopSample(weight, receivedAtMs, packetSequence,
                           connectionGeneration);
  weightStreamState = WeightStreamState::FRESH;
  profileDecision(true, static_cast<DebugCode>(0), 0);
  return acceptWeightIntoTrajectory({weight, receivedAtMs, packetSequence});
}

// Host-test-only entry point: the firmware path feeds weight through
// processScaleWorkerEvents() -> recordWeightSampleWithProvenance(). Kept out
// of the ESP32 build so a future caller cannot bypass the worker's sequence
// accounting from a BLE callback.
#if defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
bool recordWeightSample(float weight, uint32_t receivedAtMs) {
  uint32_t packetSequence = 0;
  portENTER_CRITICAL(&scaleLinkMux);
  ++scalePacketSequence;
  if (scalePacketSequence == 0) {
    scalePacketSequence = 1;
  }
  packetSequence = scalePacketSequence;
  portEXIT_CRITICAL(&scaleLinkMux);
  return recordWeightSampleWithProvenance(
      weight, receivedAtMs, packetSequence,
      session.ownedConnectionGeneration);
}
#endif

