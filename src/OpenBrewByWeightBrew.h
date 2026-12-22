#pragma once

#include "OpenBrewByWeightAlert.h"
#include "OpenBrewByWeightBrewTypes.h"

// =============================================================================
// LAYER: Brew (policy + extraction guards)
// =============================================================================
// WHAT: Brew-by-weight cuts, extraction guards (fast/slow, A→M, min/max time),
//       thresholds, and in-shot brew decisions. Included from openBrewByWeight.cpp
//       after Machine and session BSS. No heap.
//
// BOUNDARY (hard rules — do not cross):
// - Talks to the machine ONLY through the generic façade (UserIntent,
//   machineIsRunning / machineRunningElapsed, start/stop requests). Never
//   include or call paddle/momentary/reed internals.
// - Must not know paddle vs switch vs reed details. If a guard or brew path
//   branches on paddle-mode settings, reed GPIO, momentary pulse state, or
//   compiled machine identity, that is a layer violation — move it into the
//   machine specialization.
// - Does not own cup presence or scale link; consumes GuardInputs / session
//   snapshots the stopper already built. Must not read rinseGestureMs.
// - Start-guard WouldBlock predicates are read-only. They must not call
//   machineSet* or drive K1; the stopper composes them into the façade bit.

bool shouldTrackWeight() {
  return session.active && !session.config.timerOnly &&
         session.weightControlState != WeightControlState::INACTIVE &&
         session.weightControlState != WeightControlState::FAULT_STOPPED &&
         stopperState == StopperState::BREW;
}

// Shot time (ms from the machine running start) of an observation stamped
// atMs; false when the machine is not running or the stamp predates it.
bool shotTimeAtMs(uint32_t atMs, int32_t &shotMs) {
  uint32_t runningMs = 0;
  const uint32_t ageMs = millis() - atMs;
  if (!machineRunningElapsed(runningMs) || ageMs > runningMs) return false;
  shotMs = static_cast<int32_t>(runningMs - ageMs);
  return true;
}

int32_t gramsToDg(float grams) {
  return static_cast<int32_t>(lroundf(grams * 10.0f));
}

// The smooth cut line f(t) of this shot (corridor kernel).
int32_t cutLineAtDg(int32_t shotMs) {
  return corridor::cutLineDg(session.cut.params, shotMs);
}

int32_t cutLineNowDg() {
  int32_t shotMs = 0;
  return cutLineAtDg(shotTimeAtMs(millis(), shotMs) ? shotMs : 0);
}

void noteExtension(int32_t shotMs, bool targetDue, uint32_t atMs, int32_t weightDg);

// A weight cut reports the extension it ends (13 fast, 3 none, 16 slow). The
// cut law fired against f, so it is due against the target wherever f is
// raised: the cut itself latches an extension the last sample missed.
// Latches the exact shot time and line, which the record and learning use.
EndReason weightCutReasonNow() {
  corridor::CorridorState &cut = session.cut;
  if (shotTimeAtMs(millis(), cut.stopMs))
    noteExtension(cut.stopMs, true, millis(), gramsToDg(session.lastAcceptedWeightG));
  else
    cut.stopMs = 0;
  cut.stopLineDg = cutLineAtDg(cut.stopMs);
  return session.extractionExtended       ? EndReason::FAST_EXTRACTION_MAX_WEIGHT
         : session.slowExtractionExtended ? EndReason::SLOW_EXTRACTION_MIN_WEIGHT
                                          : EndReason::SCALE_THRESHOLD;
}

// Snapshot of the shot's cut parameters; the control task owns this state.
// The stopper passes the connected scale protocol's sensor lag.
void armSmoothCut(uint16_t sensorLagMs) {
  corridor::CorridorState &cut = session.cut;
  cut = corridor::CorridorState{};
  cut.params.goalDg = session.config.goalWeightDg;
  cut.params.fastMarginDg = session.config.fastMarginDg;
  cut.params.slowMarginDg = session.config.slowMarginDg;
  cut.params.fastOn = session.config.fastSideEnabled;
  cut.params.slowOn = session.config.slowSideEnabled;
  cut.params.delayMs = static_cast<int32_t>(session.config.bbwProtectionMs);
  cut.params.fastBeforeMs = static_cast<int32_t>(session.config.fastBeforeMs);
  cut.params.slowAfterMs = static_cast<int32_t>(session.config.slowAfterMs);
  cut.params.wallMs = static_cast<int32_t>(session.config.operationalWallMs);
  // The exact curve evaluator is bounded for ramps up to MAX_RAMP_MS.
  cut.params.fastRampMs = session.config.fastRampMs > MAX_RAMP_MS
                              ? static_cast<int32_t>(MAX_RAMP_MS)
                              : session.config.fastRampMs;
  cut.params.slowRampMs = session.config.slowRampMs > MAX_RAMP_MS
                              ? static_cast<int32_t>(MAX_RAMP_MS)
                              : session.config.slowRampMs;
  cut.params.fastCurve =
      corridor::rampCurveIndex(session.config.fastCurve, session.config.fastCurveHardness);
  cut.params.slowCurve =
      corridor::rampCurveIndex(session.config.slowCurve, session.config.slowCurveHardness);
  cut.params.fastCurveHardnessPct =
      rampHardnessPctEffective(session.config.fastCurveHardnessPct,
                               session.config.fastCurveHardness);
  cut.params.slowCurveHardnessPct =
      rampHardnessPctEffective(session.config.slowCurveHardnessPct,
                               session.config.slowCurveHardness);
  cut.tauMs = corridor::tauMs(sensorLagMs, machineStopCommandLatencyMs());
  cut.offsetDg = gramsToDg(session.config.weightOffsetG);
}

// After each accepted sample: the predicted stop-command time t* where the
// projected weight plus in-flight lead and drip offset meets f. Once a lost
// scale is back, the last flow stands in until there is a new one. Without any
// (or no crossing before the wall) only the direct backstop is left.
void updateCutPrediction(WeightSample sample) {
  const float dueS = std::exchange(shot.expectedEndS, NO_CUT_PREDICTION_S);
  int32_t shotMs = 0;
  corridor::CorridorState &cut = session.cut;
  const int32_t weightDg = gramsToDg(sample.weightG);
  if (!shotTimeAtMs(sample.atMs, shotMs) ||
      cut.rate.push({shotMs, weightDg}) !=
          corridor::RateEstimator::Result::ACCEPTED ||
      (!cut.rate.valid && !session.scaleWasLost)) {
    return;
  }
  // Channeling: f := min(f, target) for the rest of the shot.
  if (cut.rate.channeling && cut.params.fastOn) {
    cut.params.fastOn = false;
    addDebugEvent(DebugCategory::SHOT, DebugCode::CHANNELING_DETECTED,
                  cut.rate.rawX100, shotMs);
  }
  // One odd reading must not end the shot early: each counts for no more than
  // MAX_READING_AHEAD_DG over where either of the two before it leads.
  int32_t limitDg = cut.rate.count > 1 ? INT32_MIN : weightDg;
  for (uint8_t age = 1; age <= 2 && age < cut.rate.count; ++age) {
    const uint8_t i = cut.rate.index(age);
    limitDg = std::max(limitDg,
                       cut.rate.weightDg[i] + corridor::MAX_READING_AHEAD_DG +
                           corridor::leadDg(cut.rate.rateX100, shotMs - cut.rate.atMs[i]));
  }
  int32_t crossingMs = 0;
  if (corridor::crossingMs(cut.params, {shotMs, std::min(weightDg, limitDg)},
                           cut.lead(cut.rate.rateX100), crossingMs) &&
      crossingMs < cut.params.wallMs) {
    // While something holds the cut back, it stays due since the first time.
    shot.expectedEndS = fminf(static_cast<float>(crossingMs) / 1000.0f,
                              crossingMs <= shotMs ? dueS : NO_CUT_PREDICTION_S);
  }
  if (!cut.rate.valid) return;
  // Shot-end prediction: the hero tint, and the arrival a scale loss acts on.
  {
    const uint32_t uptime = millis();
    predictor::PredictorInputs in;
    in.cut = &cut;
    in.nowMs = shotMs;
    in.weightDg = weightDg;
    in.firstDropMs = session.firstDropMs > session.circuitClosedAtMs &&
                             session.circuitClosedAtMs != 0
                         ? ticksSince(session.firstDropMs, session.circuitClosedAtMs)
                         : 0;
    in.qPX100 = session.predictorQpX100;
    in.shape = session.predictorShape;
    in.autoMode = session.automaticEnabled && session.startedWithScale &&
                  !session.config.timerOnly;
    in.scaleOk = true;  // runs only on accepted weights
    in.retarePending = session.retareEffectPending;
    in.sampleDtMs = session.predictor.lastSampleMs != 0 &&
                            uptime > session.predictor.lastSampleMs
                        ? ticksSince(uptime, session.predictor.lastSampleMs)
                        : 100;
    if (in.sampleDtMs > 2000) in.sampleDtMs = 2000;
    session.predictor.lastSampleMs = uptime;
    predictor::updateShotPredictor(session.predictor, in);
  }
}

void enterBrewOrManualFromStart();

void resetFirstFlowDetector() {
  resetFirstFlowState(session.firstFlow);
}

void markTareZeroReady() {
  session.scaleBaselineG = 0.0f;
  session.scaleBaselineReady = true;
  resetFirstFlowDetector();
}

void recordFirstDropTimestamp(uint32_t receivedAtMs) {
  if (session.firstDropMs == 0) {
    session.firstDropMs = receivedAtMs;
  }
}

void requestFirstDropBeep() {
  if (!session.firstDropsBeepSent && session.config.firstDropBeep) {
    emitAlert(AlertEvent::FIRST_DROP, session.id);
    session.firstDropsBeepSent = true;
  }
}
bool retareWindowOpen();

void notifyRetareFlowDetected(uint32_t receivedAtMs) {
  if (!retareWindowOpen()) {
    return;
  }
  if (session.retareFlowFirstDetectedAtMs == 0) {
    session.retareFlowFirstDetectedAtMs = receivedAtMs;
    addDebugEvent(DebugCategory::SHOT, DebugCode::FIRST_DROP_DURING_RETARE,
                  static_cast<int32_t>(session.id),
                  static_cast<int32_t>(elapsedMs(session.startedAtMs)));
  }
  session.flowDuringRetare = true;
}

void resetDirectStopConfirmation() {
  if (session.thresholdConfirmations != 0) shotTrace().noteConfirmationReset();
  session.thresholdConfirmations = 0;
  session.lastThresholdAtMs = 0;
  session.lastThresholdPacketSequence = 0;
  session.lastThresholdConnectionGeneration = 0;
  session.directStopPending = false;
}

bool bbwWeightStopInhibited();

bool accidentalTouchSessionActive() {
  return shouldTrackWeight() && session.config.avoidAccidentalTouchEnabled &&
         session.startedWithScale &&
         session.weightControlState == WeightControlState::ACTIVE;
}

// Touch fallback policy: the segment of f at the sample. f moves along a
// ramp, so evidence compares the segment only and f is re-read at fire time.
EndReason touchStopPolicy(float &threshold, uint32_t atMs) {
  int32_t shotMs = 0;
  const int32_t line = cutLineAtDg(shotTimeAtMs(atMs, shotMs) ? shotMs : 0);
  threshold = static_cast<float>(line - session.cut.offsetDg) / 10.0f;
  return corridor::cutReason(session.cut.params, line);
}

void considerTouchStopSample(float weight, uint32_t atMs, uint32_t sequence,
                            uint32_t generation,
                            const TouchStopEvidence &previous) {
  if (!accidentalTouchSessionActive() || !session.config.touchStopFallbackEnabled ||
      bbwWeightStopInhibited() || session.awaitingPostTareBaseline ||
      !machineAllowsAutomationStop() || sequence == 0 || generation == 0 ||
      generation != session.ownedConnectionGeneration ||
      tickBefore(millis(), atMs) ||
      elapsedMs(atMs) > MAX_AUTOMATION_WEIGHT_AGE_MS) return;
  float threshold;
  const EndReason policy = touchStopPolicy(threshold, atMs);
  if (weight < threshold) return;
  const int32_t gap = ticksSince(atMs, previous.lastAtMs);
  // Duplicate/out-of-order observations cannot start a new interval either.
  if (previous.samples && generation == previous.connectionGeneration &&
      (gap <= 0 || !tickAfter(sequence, previous.packetSequence)))
    return;
  const bool continuous = previous.samples && previous.policy == policy &&
      generation == previous.connectionGeneration &&
      sequence == previous.packetSequence + 1U && gap > 0 &&
      static_cast<uint32_t>(gap) <= DIRECT_STOP_CONFIRMATION_WINDOW_MS;
  session.touchStop = {continuous ? previous.firstAtMs : atMs, atMs, sequence,
      generation, threshold, weight, policy,
      static_cast<uint8_t>(continuous ? (previous.samples < 3 ? previous.samples + 1 : 3) : 1)};
}

void noteAccidentalTouchClass(AccidentalTouchClass classified, WeightSample sample,
                              float residualG) {
  const bool wasHolding = session.accidentalTouchHolding;
  session.accidentalTouchClass = classified;
  if (classified == AccidentalTouchClass::TOUCH) {
    session.accidentalTouchHolding = true;
    if (session.accidentalTouchPendingCount <
        ACCIDENTAL_TOUCH_SUSTAINED_SAMPLES) {
      session.accidentalTouchPendingG[session.accidentalTouchPendingCount++] =
          residualG;
    } else {
      memmove(&session.accidentalTouchPendingG[0],
              &session.accidentalTouchPendingG[1],
              (ACCIDENTAL_TOUCH_SUSTAINED_SAMPLES - 1U) * sizeof(float));
      session.accidentalTouchPendingG[ACCIDENTAL_TOUCH_SUSTAINED_SAMPLES - 1U] =
          residualG;
    }
    if (!wasHolding) {
      session.accidentalTouchHeldSinceMs = sample.atMs;
      addDebugEvent(DebugCategory::SHOT, DebugCode::ACCIDENTAL_TOUCH_HOLD,
                    weightToCentigrams(sample.weightG));
      scaleProfileNoteEvent(ScaleProfileEvent::TOUCH_HOLD, millis(),
                            {.weightG = sample.weightG,
                             .arg1 = static_cast<uint32_t>(classified)});
    }
    return;
  }

  session.accidentalTouchHolding = false;
  session.accidentalTouchPendingCount = 0;
  if (classified == AccidentalTouchClass::SUSTAINED) {
    // An accepted level shift starts a new trend epoch and a curve segment.
    session.accidentalTouchEpochS =
        static_cast<float>(ticksSince(sample.atMs, shot.startMs)) / 1000.0f;
    shotCurveSampler.markBreak();
    loseCalibration(DripLearnNote::LEVEL_SHIFT);
    addDebugEvent(DebugCategory::SHOT, DebugCode::ACCIDENTAL_TOUCH_SUSTAINED,
                  weightToCentigrams(sample.weightG));
    scaleProfileNoteEvent(ScaleProfileEvent::TOUCH_SUSTAINED, millis(),
                          {.weightG = sample.weightG,
                           .arg1 = static_cast<uint32_t>(classified)});
  } else if (wasHolding) {
    addDebugEvent(DebugCategory::SHOT, DebugCode::ACCIDENTAL_TOUCH_RELEASE,
                  weightToCentigrams(sample.weightG));
    scaleProfileNoteEvent(ScaleProfileEvent::TOUCH_RELEASE, millis(),
                          {.weightG = sample.weightG,
                           .arg1 = static_cast<uint32_t>(classified)});
  }
}

AccidentalTouchClass evaluateAccidentalTouchSample(float weight,
                                                   uint32_t receivedAtMs) {
  const float nowS =
      static_cast<float>(ticksSince(receivedAtMs, shot.startMs)) / 1000.0f;
  const float lastS =
      static_cast<float>(ticksSince(session.lastAcceptedWeightAtMs, shot.startMs)) /
      1000.0f;
  const AccidentalTouchResidual trend = accidentalTouchResidual(
      {.timeS = shot.timeS, .weightG = shot.weight,
       .datapoints = session.hasWeightAnchor ? shot.datapoints : 0,
       .epochS = session.accidentalTouchEpochS, .anchorG = session.lastAcceptedWeightG,
       .anchorS = lastS, .weight = weight, .nowS = nowS});
  const AccidentalTouchPhase phase = trend.frozen
                                         ? AccidentalTouchPhase::TREND
                                         : AccidentalTouchPhase::STARTUP;
  if (phase == AccidentalTouchPhase::TREND &&
      session.accidentalTouchPhase == AccidentalTouchPhase::STARTUP) {
    addDebugEvent(DebugCategory::SHOT, DebugCode::ACCIDENTAL_TOUCH_HANDOFF,
                  static_cast<int32_t>(shot.datapoints));
  }
  session.accidentalTouchPhase = phase;
  AccidentalTouchClass classified = classifyAccidentalTouch(
      trend.residualG, session.accidentalTouchHolding,
      receivedAtMs - session.accidentalTouchHeldSinceMs,
      session.accidentalTouchPendingG, session.accidentalTouchPendingCount);
  // With the touch fallback on, a plateau above the cut line stays touch
  // evidence (labelled fallback) instead of releasing into a direct cut. A
  // reading back on trend up there is coffee: it cuts late, so it trains nothing.
  if (classified == AccidentalTouchClass::SUSTAINED || session.accidentalTouchHolding) {
    float threshold = 0.0f;
    touchStopPolicy(threshold, receivedAtMs);
    if (weight >= threshold) {
      if (classified == AccidentalTouchClass::OK) loseCalibration(DripLearnNote::TOUCH_STOP);
      else if (session.config.touchStopFallbackEnabled) classified = AccidentalTouchClass::TOUCH;
    }
  }
  noteAccidentalTouchClass(classified, {weight, receivedAtMs}, trend.residualG);
  return classified;
}

bool bbwAutomaticScaleSession() {
  return session.active && session.bbwProtectionEnabled;
}

bool retareWindowOpen() {
  if (!bbwAutomaticScaleSession() || !session.config.autoRetare) {
    return false;
  }
  if (session.retareEnded || session.retarePerformed) {
    return false;
  }
  // A pre-infusing machine may show no coffee for seconds: until first drop,
  // a late cup may still be tared while weight stops remain inhibited.
  const uint32_t elapsed = elapsedMs(session.startedAtMs);
  return elapsed < session.config.retareWindowMs ||
         (!session.firstDropObserved && elapsed < session.config.bbwProtectionMs);
}

bool bbwProtectionActive() {
  if (!bbwAutomaticScaleSession()) {
    return false;
  }
  return !session.bbwProtectionEnded;
}

void markRetareEnded(uint32_t endedAtMs) {
  (void)endedAtMs;
  if (session.retareEnded) {
    return;
  }
  session.retareEnded = true;
  session.retareDisabled = true;
}

bool bbwWeightStopInhibited() {
  if (!bbwAutomaticScaleSession()) {
    return false;
  }
  return bbwProtectionActive();
}

void onFirstDropsDetected(const FirstFlowObservation &observation) {
  const bool first = !session.firstDropObserved;
  session.firstDropObserved = true;
  recordFirstDropTimestamp(observation.atMs);
  int32_t onsetMs = 0;
  if (shotTimeAtMs(observation.atMs, onsetMs)) session.cut.rate.onsetMs = onsetMs;
  // Flow onset ends the flat pre-flow trend: a touch epoch starts with it.
  session.accidentalTouchEpochS = fmaxf(session.accidentalTouchEpochS,
      static_cast<float>(ticksSince(observation.atMs, shot.startMs)) / 1000.0f);
  const uint32_t firstDropAnchorMs = session.circuitClosedAtMs != 0U
                                         ? session.circuitClosedAtMs
                                         : session.startedAtMs;
  scaleProfileNoteEvent(ScaleProfileEvent::FIRST_DROP, millis(),
                        {.weightG = observation.weightG,
                         .arg1 = static_cast<uint32_t>(observation.atMs - firstDropAnchorMs)});
  if (std::isfinite(observation.weightG)) {
    shotCurveSampler.latchFirstDrop(observation.atMs, observation.weightG);
  }
  requestFirstDropBeep();
  notifyRetareFlowDetected(observation.atMs);
  if (first) {
    notifyWebhookFirstDrop(observation);
  }
}

void performAutomaticRetare() {
  if (session.retarePerformed || session.retareDisabled || !retareWindowOpen()) {
    return;
  }
  if (!requestRemoteRetare()) {
    return;
  }
  session.retarePerformed = true;
  emitImmediateCommandAlertIfBuzzer(AlertEvent::TARE);
  markRetareEnded(millis());
}
void initializeBbwProtection() {
  session.bbwProtectionEnabled = false;
  session.retareEnded = false;
  session.bbwProtectionEnded = false;
  session.flowDuringRetare = false;
  session.retareFlowFirstDetectedAtMs = 0;
  session.retarePerformed = false;
  session.retareAtMs = 0;
  session.retareDisabled = false;
  session.firstDropsBeepSent = false;
  session.firstDropObserved = false;
  session.retareEffectPending = false;
  resetFirstFlowDetector();

  if (!session.startedWithScale || session.config.timerOnly ||
      !session.automaticEnabled) {
    session.retareEnded = true;
    session.bbwProtectionEnded = true;
    return;
  }
  session.bbwProtectionEnabled = true;
  if (!session.config.autoRetare) {
    session.retareEnded = true;
  }
}

void serviceBbwProtectionPhases() {
  if (!session.active || !session.bbwProtectionEnabled) {
    return;
  }
  const uint32_t nowMs = millis();
  if (!session.retareEnded && session.config.autoRetare &&
      !session.retarePerformed && !retareWindowOpen()) {
    markRetareEnded(nowMs);
  }
  if (!session.bbwProtectionEnded &&
      elapsedMs(session.startedAtMs) >= session.config.bbwProtectionMs) {
    session.bbwProtectionEnded = true;
    resetDirectStopConfirmation();
  }
}
// The one definition of an extended shot, shared by the pulses, the curve,
// the cut reason and the record. Fast: the cut law against the target is due
// while the raised f keeps the shot running. Slow: the shot still runs once f
// has dropped below the target (it would have cut at the target otherwise).
void noteExtension(int32_t shotMs, bool targetDue, uint32_t atMs, int32_t weightDg) {
  const corridor::Params &p = session.cut.params;
  const int32_t line = cutLineAtDg(shotMs);
  if (!session.extractionExtended && targetDue && line > p.goalDg) {
    session.extractionExtended = true;
    session.targetReachedEarly = true;
    session.targetReachedAtMs = atMs;
    shotCurveSampler.latchExtended(atMs, static_cast<float>(weightDg) / 10.0f);
    addDebugEvent(DebugCategory::SHOT, DebugCode::FAST_EXTRACTION_ENTERED,
                  weightDg * 10, shotMs);
    if (runtimeConfig.buzzerExtendedPulseRate !=
        static_cast<uint8_t>(ExtendedPulseRate::OFF)) {
      emitAlert(AlertEvent::EXTENDED_PULSE, session.id);
    }
  } else if (!session.extractionExtended && !session.slowExtractionExtended &&
             line < p.goalDg) {
    session.slowExtractionExtended = true;
    shotCurveSampler.latchExtended(atMs, static_cast<float>(weightDg) / 10.0f);
    addDebugEvent(DebugCategory::SHOT, DebugCode::SLOW_EXTRACTION_ENTERED,
                  weightDg * 10, shotMs);
    if (runtimeConfig.buzzerSlowExtendedPulseRate !=
        static_cast<uint8_t>(ExtendedPulseRate::OFF)) {
      emitAlert(AlertEvent::EXTENDED_PULSE, session.id);
    }
  }
}

// Backstop direct law: two consecutive fresh samples at or above f(t) - r.
void considerDirectStopSample(float weight, uint32_t receivedAtMs,
                              uint32_t packetSequence,
                              uint32_t connectionGeneration) {
  if (!shouldTrackWeight() || packetSequence == 0 || !std::isfinite(weight)) {
    return;
  }
  if (bbwWeightStopInhibited()) {
    // Trace the first reading the protection window keeps above the line.
    int32_t shotMs = 0;
    if (shotTrace().capturing() && !(session.traceLatches & TRACE_LATCH_PROTECTION) &&
        shotTimeAtMs(receivedAtMs, shotMs) &&
        gramsToDg(weight) >=
            corridor::backstopThresholdDg(session.cut.params, shotMs, session.cut.offsetDg)) {
      session.traceLatches |= TRACE_LATCH_PROTECTION;
      shotTrace().note(ShotTraceKind::STOP_BLOCKED, millis(), 1,
                       SHOT_TRACE_BLOCKED_PROTECTION);
    }
    return;
  }

  const bool overload = fabsf(weight) > MAX_AUTOMATION_WEIGHT_G;
  const bool active =
      session.weightControlState == WeightControlState::ACTIVE;
  const bool validating =
      session.weightControlState == WeightControlState::VALIDATING;
  if (!overload && !active) {
    return;
  }
  if (overload && !active && !validating) {
    return;
  }
  int32_t shotMs = 0;
  const bool timed = shotTimeAtMs(receivedAtMs, shotMs);
  const int32_t weightDg = gramsToDg(weight);
  const corridor::CorridorState &cut = session.cut;
  if (timed && !overload)
    noteExtension(shotMs,
                  corridor::targetCutDue(cut.params, weightDg,
                                         cut.lead(cut.rate.valid ? cut.rate.rateX100 : 0)),
                  receivedAtMs, weightDg);
  const bool overThreshold = timed && weightDg >= corridor::backstopThresholdDg(
                                           session.cut.params, shotMs, session.cut.offsetDg);
  if (timed && !overload && !(session.traceLatches & TRACE_LATCH_SLOW_WINDOW) &&
      shotMs >= session.cut.params.slowAfterMs) {
    // The slow-window end decides between the target and a slow extension.
    session.traceLatches |= TRACE_LATCH_SLOW_WINDOW;
    const uint16_t flags =
        (weightDg >= session.cut.params.goalDg - session.cut.offsetDg ? SHOT_TRACE_SLOW_REACHED : 0) |
        (session.slowExtractionExtended ? SHOT_TRACE_SLOW_EXTENDED : 0) |
        (session.extractionExtended ? SHOT_TRACE_SLOW_FAST_EXTENDED : 0) |
        (overThreshold ? SHOT_TRACE_SLOW_OVER_LINE : 0);
    shotTrace().note(ShotTraceKind::SLOW_WINDOW_END, millis(), shotTraceSaturate16(weightDg),
                     static_cast<uint16_t>(cutLineAtDg(shotMs)), true,
                     shotTraceSaturate16(session.cut.offsetDg), flags);
  }
  if (!overThreshold && !overload) {
    resetDirectStopConfirmation();
    return;
  }

  const bool consecutive = session.thresholdConfirmations > 0 &&
      connectionGeneration == session.lastThresholdConnectionGeneration &&
      packetSequence == session.lastThresholdPacketSequence + 1U &&
      tickAfter(receivedAtMs, session.lastThresholdAtMs) &&
      static_cast<uint32_t>(receivedAtMs - session.lastThresholdAtMs) <=
          DIRECT_STOP_CONFIRMATION_WINDOW_MS;
  if (!consecutive && session.thresholdConfirmations != 0)
    shotTrace().noteConfirmationReset();
  session.thresholdConfirmations = consecutive
      ? static_cast<uint8_t>(session.thresholdConfirmations + 1U)
      : 1U;
  if (!overload && !(session.traceLatches & TRACE_LATCH_OVER_LINE)) {
    // The first reading over the line, whether or not it ever confirms.
    session.traceLatches |= TRACE_LATCH_OVER_LINE;
    shotTrace().note(ShotTraceKind::OVER_LINE, millis(), shotTraceSaturate16(weightDg),
                     static_cast<uint16_t>(cutLineAtDg(shotMs)), true,
                     shotTraceSaturate16(session.cut.offsetDg),
                     session.thresholdConfirmations);
  }
  session.lastThresholdAtMs = receivedAtMs;
  session.lastThresholdPacketSequence = packetSequence;
  session.lastThresholdConnectionGeneration = connectionGeneration;

  if (session.thresholdConfirmations < DIRECT_STOP_CONFIRMATION_SAMPLES) {
    return;
  }

  if (overload) {
    session.directStopPending = true;
    session.directStopReason = EndReason::WEIGHT_ANOMALY;
    weightStreamState = WeightStreamState::OVERLOAD;
    loseCalibration(DripLearnNote::OVERLOAD);
    setWeightControlState(WeightControlState::FAULT_STOPPED);
    addDebugEvent(DebugCategory::SHOT,
                  DebugCode::SCALE_OVERLOAD_CONFIRMED,
                  static_cast<int32_t>(weight));
    return;
  }

  session.directStopPending = true;
  session.directStopReason = weightCutReasonNow();
  // Arg2 is the firing law: 1 = confirmed weight samples (direct),
  // 2 = predicted end time.
  addDebugEvent(DebugCategory::SHOT, DebugCode::SCALE_THRESHOLD_CONFIRMED,
                weightDg * 10, 1);
}
void armNoScaleShotGuard() {
  if (noScaleShotGuardArmed) {
    return;
  }
  noScaleShotGuardArmed = true;
  addDebugEvent(DebugCategory::SHOT, DebugCode::NO_SCALE_SHOT_GUARD_ARMED);
}

void consumeNoScaleShotGuard() {
  if (noScaleBbwRequiresScale(runtimeConfig.noScaleBbwMode)) {
    noScaleShotGuardArmed = true;
    return;
  }
  noScaleShotGuardArmed = false;
  noScaleShotGuardActivityAtMs = millis();
  addDebugEvent(DebugCategory::SHOT, DebugCode::NO_SCALE_SHOT_GUARD_CONSUMED);
}

bool noScaleShotGuardWouldBlock(const GuardInputs &inputs) {
  if (!noScaleBbwEnabled(runtimeConfig.noScaleBbwMode) || inputs.scaleUsable ||
      !noScaleShotGuardArmed) {
    return false;
  }
  return !effectiveTimerOnly();
}

void maybeEmitManualNoScaleBeep(const GuardInputs &inputs) {
  if (!runtimeConfig.buzzerManualNoScaleBeep || inputs.scaleUsable || effectiveTimerOnly()) {
    return;
  }
  emitAlert(AlertEvent::MANUAL_NO_SCALE);
}

void blockNoScaleShotGuard() {
  noScaleShotGuardHold = false;
  if (!noScaleBbwRequiresScale(runtimeConfig.noScaleBbwMode)) {
    consumeNoScaleShotGuard();
  }
  addDebugEvent(DebugCategory::SHOT, DebugCode::NO_SCALE_SHOT_GUARD_BLOCKED);
}

constexpr uint8_t NO_SCALE_REQUIRE_BYPASS_CYCLES = 3;
constexpr uint32_t NO_SCALE_REQUIRE_BYPASS_WINDOW_MS = 2000;

void resetNoScaleRequireBypassGesture() {
  noScaleRequireBypassReady = false;
  noScaleRequireBypassHoldSeen = false;
  noScaleRequireBypassCycles = 0;
  noScaleRequireBypassStartedAtMs = 0;
}

void temporarilyAllowNoScaleRequireMode() {
  noScaleShotGuardArmed = false;
  noScaleShotGuardActivityAtMs = millis();
  noScaleShotGuardHold = false;
  // Consume the release that completed the gesture. A later, fresh
  // activation may start a manual shot.
  noScaleShotGuardNeedsFreshActivator = true;
  noScaleRequireBypassCompletedThisLoop = true;
  // Confirmation must be heard even if a recent disconnect or one of the
  // blocked attempts is still sounding.
  localBuzzer.stopIfCue(BuzzerCue::SCALE_LOST);
  localBuzzer.stopIfCue(BuzzerCue::NO_SCALE);
  emitAlert(AlertEvent::SCALE_CONNECTED);
  addDebugEvent(DebugCategory::SHOT, DebugCode::NO_SCALE_SHOT_GUARD_CONSUMED);
  resetNoScaleRequireBypassGesture();
}

void serviceNoScaleRequireBypassGesture(const GuardInputs &inputs) {
  const bool eligible =
      noScaleBbwRequiresScale(runtimeConfig.noScaleBbwMode) &&
      !inputs.scaleUsable && !session.active && noScaleShotGuardArmed &&
      !effectiveTimerOnly();
  if (!eligible) {
    resetNoScaleRequireBypassGesture();
    return;
  }

  // The gesture must begin from a settled OFF state.
  if (!noScaleRequireBypassReady) {
    if (inputs.stablyOff) {
      noScaleRequireBypassReady = true;
    }
    return;
  }

  // Count only the debounced physical activator. holdActive intentionally
  // includes raw/logical continuity for circuit safety and can otherwise make
  // one physical click look like more than one gesture cycle.
  if (inputs.physicalOn) {
    if (!noScaleRequireBypassHoldSeen) {
      if (noScaleRequireBypassCycles == 0 ||
          elapsedMs(noScaleRequireBypassStartedAtMs) >
              NO_SCALE_REQUIRE_BYPASS_WINDOW_MS) {
        noScaleRequireBypassCycles = 0;
        noScaleRequireBypassStartedAtMs = millis();
      }
      noScaleRequireBypassHoldSeen = true;
    }
    return;
  }

  if (!noScaleRequireBypassHoldSeen || !inputs.stablyOff) {
    return;
  }
  noScaleRequireBypassHoldSeen = false;
  if (elapsedMs(noScaleRequireBypassStartedAtMs) >
      NO_SCALE_REQUIRE_BYPASS_WINDOW_MS) {
    noScaleRequireBypassCycles = 0;
    noScaleRequireBypassStartedAtMs = 0;
    return;
  }
  ++noScaleRequireBypassCycles;
  if (noScaleRequireBypassCycles >= NO_SCALE_REQUIRE_BYPASS_CYCLES) {
    temporarilyAllowNoScaleRequireMode();
  }
}

void serviceNoScaleShotGuard(const GuardInputs &inputs) {
  if (inputs.scaleAvailable && !noScaleShotGuardScaleWasAvailable) {
    armNoScaleShotGuard();
  }
  noScaleShotGuardScaleWasAvailable = inputs.scaleAvailable;
  if (noScaleShotGuardHold) {
    if (!inputs.holdActive) {
      noScaleShotGuardHold = false;
    } else if (noScaleShotGuardWouldBlock(inputs) &&
               elapsedMs(noScaleShotGuardHoldAtMs) >
                   inputs.blockedHoldTimeoutMs) {
      if (!noScaleBbwRequiresScale(runtimeConfig.noScaleBbwMode)) {
        blockNoScaleShotGuard();
      }
    }
  }
  if (!noScaleShotGuardArmed && !session.active &&
      noScaleShotGuardActivityAtMs != 0 &&
      elapsedMs(noScaleShotGuardActivityAtMs) >=
          runtimeConfig.lastShotCooldownMs) {
    armNoScaleShotGuard();
  }
  serviceNoScaleRequireBypassGesture(inputs);
}

bool cupStartGuardWouldBlock(const GuardInputs &inputs) {
  return inputs.scaleUsable && inputs.cup != CupPresenceState::PRESENT && cupRequiredToStart();
}

// Read-only composition for the stopper. Does not arm, consume, or call machine.
bool guardsWouldBlockActivatorDrive(const GuardInputs &inputs) {
  return noScaleShotGuardHold || noScaleShotGuardWouldBlock(inputs) ||
         cupStartGuardWouldBlock(inputs);
}

void serviceCupStartGuard(const GuardInputs &inputs) {
  if (!cupStartGuardHold) {
    return;
  }
  if (!cupRequiredToStart()) {
    cupStartGuardHold = false;
    return;
  }
  if (inputs.scaleUsable && inputs.cup == CupPresenceState::PRESENT) {
    cupStartGuardHold = false;
    return;
  }
  if (inputs.holdActive &&
      elapsedMs(cupStartGuardHoldAtMs) > inputs.blockedHoldTimeoutMs) {
    cupStartGuardHold = false;
    addDebugEvent(DebugCategory::SHOT, DebugCode::CUP_START_GUARD_BLOCKED,
                  weightToCentigrams(inputs.currentWeightG));
    emitAlert(AlertEvent::CUP_START_BLOCKED);
  }
}
// What a shot start needs from the preset's stored shots: its recent arrivals
// (the scale-loss history regime) and the predictor's reference plateau flow
// and flow shape. They read the log and its curves, so they are cached until
// the preset, its epoch, window, target or the shot stores change. A change
// republishes the control status, which refreshes this while idle: a start
// closes the relay without scanning the log or waiting for its lock.
struct PresetShotHistory {
  corridor::ArrivalStats arrivals;
  int32_t plateauFlowX100 = 0;
  predictor::FlowShape flowShape;
};
const PresetShotHistory &presetShotHistory(const ShotPreset &preset) {
  static struct {
    uint8_t id = 0;
    uint32_t epoch = 0, generation = 0, t1 = 0, t2 = 0;
    uint16_t goal = 0;
    PresetShotHistory history;
  } cache;
  const uint32_t generation = shotStoreDirtyGeneration.load(std::memory_order_acquire);
  if (cache.id == preset.id && cache.epoch == preset.learningEpoch &&
      cache.generation == generation && cache.t1 == preset.fastBeforeMs &&
      cache.t2 == preset.slowAfterMs && cache.goal == preset.goalWeightDg)
    return cache.history;
  TaskLockGuard lock(shotStoreMutex);
  cache = {preset.id, preset.learningEpoch, generation, preset.fastBeforeMs, preset.slowAfterMs,
           preset.goalWeightDg,
           {shotLog.arrivalStats(preset), shotLog.plateauFlowX100(preset),
            predictor::flowShapeOf(shotLog.count(), shotLog.arrivalRows(preset.id),
                                   ShotLog::statsScope(preset), shotCurves)}};
  return cache.history;
}

// "If the scale drops now": the preset's fixed time, recent shots or the
// window midpoint. A running shot keeps the history it started with: the
// control loop never scans the log while weights arrive.
corridor::LossDeadline idleScaleLossDeadline(const ShotPreset &preset) {
  corridor::Params p;
  p.goalDg = preset.goalWeightDg;
  p.delayMs = static_cast<int32_t>(preset.bbwProtectionMs);
  p.fastBeforeMs = static_cast<int32_t>(preset.fastBeforeMs);
  p.slowAfterMs = static_cast<int32_t>(preset.slowAfterMs);
  p.wallMs = static_cast<int32_t>(preset.operationalWallMs);
  corridor::LossInputs in;
  in.fixedMs = preset.scaleLossFixedMs;
  in.history = session.active ? session.cut.history : presetShotHistory(preset).arrivals;
  return corridor::lossDeadline(p, in);
}

// Scale-loss backup v2 (plan §4.9): armed on every automatic BBW shot while
// the device switch is on; the deadline is chosen when the stream drops.
void armAutoToManualGuardForAutomaticBrew() {
  if (!session.config.scaleLossEnabled ||
      session.config.timerOnly || !session.startedWithScale ||
      session.weightControlState == WeightControlState::INACTIVE) {
    return;
  }
  session.autoToManualGuardArmed = true;
  addDebugEvent(DebugCategory::SHOT, DebugCode::AUTO_TO_MANUAL_GUARD_ARMED,
                static_cast<int32_t>(session.config.scaleLossFixedMs));
  if (session.weightControlState == WeightControlState::SUSPENDED)
    enforceScaleLossBackup();
}

// The preset's fixed time, or else recent shots (the window midpoint without
// them) giving way to the predictor's last trusted arrival as the cup fills;
// clamped to [max(last sample, delay), wall] and fired at that command time.
void enforceScaleLossBackup() {
  if (!session.autoToManualGuardArmed || session.autoToManualGuardEnforced) return;
  const corridor::CorridorState &cut = session.cut;
  corridor::LossInputs in;
  int32_t nowMs = 0;
  shotTimeAtMs(millis(), nowMs);
  in.nowMs = nowMs;
  in.lastSampleMs = nowMs;
  if (session.hasWeightAnchor) shotTimeAtMs(session.lastAcceptedWeightAtMs, in.lastSampleMs);
  in.fixedMs = session.config.scaleLossFixedMs;
  in.arrivalMs = session.predictor.arrivalMs;
  in.arrivalWeightDg = session.predictor.arrivalWeightDg;
  in.history = cut.history;
  const corridor::LossDeadline deadline = corridor::lossDeadline(cut.params, in);
  session.scaleLossSource = static_cast<uint8_t>(deadline.source);
  session.scaleLossBlind = in.arrivalMs < 0;
  session.autoToManualGuardDeadlineAtMs =
      millis() + static_cast<uint32_t>(deadline.deadlineMs - nowMs);
  session.autoToManualGuardEnforced = true;
  latchAtmCurveFromSession(millis());
  addDebugEvent(DebugCategory::SHOT, DebugCode::AUTO_TO_MANUAL_GUARD_ENFORCED,
                nowMs, deadline.deadlineMs);
}

// Time left before the scale-loss backup stops the shot (0 once due).
uint32_t scaleLossBackupRemainingMs() {
  const int32_t left =
      static_cast<int32_t>(session.autoToManualGuardDeadlineAtMs - millis());
  return left > 0 ? static_cast<uint32_t>(left) : 0U;
}

bool autoToManualGuardDeadlineDue() {
  if (!session.active || !session.autoToManualGuardEnforced) {
    return false;
  }
  return tickReached(millis(), session.autoToManualGuardDeadlineAtMs);
}
bool automaticScaleStopDue() {
  if (session.config.timerOnly || stopperState != StopperState::BREW ||
      bbwWeightStopInhibited()) {
    return false;
  }

  const bool holding = session.accidentalTouchHolding;
  if (holding && accidentalTouchSessionActive() &&
      session.config.touchStopFallbackEnabled && session.touchStop.samples >= 3 &&
      !session.awaitingPostTareBaseline && !scaleAutomationUnavailableForSession()) {
    const TouchStopEvidence &evidence = session.touchStop;
    float threshold;
    const EndReason policy = touchStopPolicy(threshold, millis());
    if (policy == evidence.policy &&
        evidence.connectionGeneration == session.ownedConnectionGeneration &&
        tickReached(millis(), evidence.lastAtMs) &&
        elapsedMs(evidence.lastAtMs) <= MAX_AUTOMATION_WEIGHT_AGE_MS &&
        static_cast<uint32_t>(evidence.lastAtMs - evidence.firstAtMs) >=
            TOUCH_STOP_FALLBACK_MS) {
      loseCalibration(DripLearnNote::TOUCH_STOP);
      session.directStopPending = true;
      session.directStopReason = EndReason::TOUCH_WEIGHT_FALLBACK;
      return true;
    }
  }
  const bool directStopFresh = session.directStopPending &&
      session.thresholdConfirmations >= DIRECT_STOP_CONFIRMATION_SAMPLES &&
      tickReached(millis(), session.lastThresholdAtMs) &&
      elapsedMs(session.lastThresholdAtMs) <= MAX_AUTOMATION_WEIGHT_AGE_MS;
  const bool directStopHonored =
      directStopFresh &&
      (session.directStopReason == EndReason::WEIGHT_ANOMALY ||
       session.weightControlState == WeightControlState::ACTIVE);
  // An overload ends the shot even while a touch hold is latched.
  if (directStopHonored &&
      (!holding || session.directStopReason == EndReason::WEIGHT_ANOMALY)) {
    return true;
  }

  // A touch is worth a missing reading: the stop predicted before it stands
  // for as long as the fallback above takes to act. A jump that keeps readings
  // out (validating) gives the fallback nothing, so there it stands until then.
  const bool validating = session.weightControlState == WeightControlState::VALIDATING;
  if (holding && !validating && elapsedMs(session.accidentalTouchHeldSinceMs) > TOUCH_STOP_FALLBACK_MS) {
    return false;
  }

  if (!session.receivedFreshWeightInCycle ||
      (session.weightControlState != WeightControlState::ACTIVE && !validating) ||
      currentWeightSequence == session.weightSequenceAtStart ||
      scaleAutomationUnavailableForSession()) {
    return false;
  }
  // Timed law: the predicted stop-command time t* has arrived.
  if (cycleElapsedSeconds() < shot.expectedEndS) {
    return false;
  }
  if (holding) loseCalibration(DripLearnNote::TOUCH_STOP);
  session.directStopPending = true;
  session.directStopReason = weightCutReasonNow();
  addDebugEvent(DebugCategory::SHOT, DebugCode::SCALE_THRESHOLD_CONFIRMED,
                gramsToDg(session.lastAcceptedWeightG) * 10, 2);
  return true;
}
