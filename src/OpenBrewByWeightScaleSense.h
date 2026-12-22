#pragma once

#include "OpenBrewByWeightScaleTypes.h"
#include "OpenBrewByWeightShotLogTypes.h"

// =============================================================================
// LAYER: Scale (sense / trajectory / first-drop)
// =============================================================================
// WHAT: Shot weight trajectory and first-drop detector. Predicts against a
//       brew-injected target. Cup presence is OpenBrewByWeightCupPresence.h.
//       No GPIO. No heap; trajectory is BSS.
//
// BOUNDARY: Weight stream only. Does not call brew or cup — the stopper
// applies those effects. Must not include or know paddle/momentary/reed or
// machine actuators. Never branch on machine type or PaddleMode.

void resetShotTrajectory(uint32_t startedAtMs) {
  shot.startMs = startedAtMs;
  shot.expectedEndS = NO_CUT_PREDICTION_S;
  shot.datapoints = 0;
  shot.automaticBrew = false;
  shotCurveSampler.reset(startedAtMs);
}

void rejectScaleSample(DebugCode code, float weightG, float referenceG = 0.0f) {
  markShotCurveBreak();
  addDebugEvent(DebugCategory::SCALE, code, weightToCentigrams(weightG),
                weightToCentigrams(referenceG));
}

void armPostTareBaselineWindow() {
  markShotCurveBreak();
  session.awaitingPostTareBaseline = true;
  session.postTareReadingSeen = false;
  session.softwareZeroG = 0.0f;
  session.lateTareDroppedZeroG = 0.0f;
  session.postTareBaselineDeadlineMs =
      millis() + session.config.postTareBaselineGraceMs;
  session.hasWeightAnchor = false;
  session.recoveryConfirmations = 0;
  session.recoveryLastAtMs = 0;
  session.recoveryLastPacketSequence = 0;
  resetWeightTrend();
  session.cut.rate.rateX100 = 0;  // What poured before the tare tells nothing.
  predictor::armShotPredictor(session.predictor);
  if (session.weightControlState == WeightControlState::VALIDATING) {
    setWeightControlState(WeightControlState::ACTIVE);
  }
}

bool expirePostTareBaselineIfNeeded(float softwareZeroG = NAN) {
  if (!session.awaitingPostTareBaseline) {
    return false;
  }
  // Without a reading since the tare write (a BLE gap), wait up to one more
  // grace for evidence; the late-tare window then counts from this expiry.
  const int32_t overdueMs =
      ticksSince(millis(), session.postTareBaselineDeadlineMs);
  if (overdueMs < 0 || (!session.postTareReadingSeen &&
                        overdueMs < static_cast<int32_t>(session.config.postTareBaselineGraceMs))) {
    return false;
  }
  session.postTareBaselineDeadlineMs = millis();
  session.awaitingPostTareBaseline = false;
  session.retareEffectPending = false;
  scaleProfileNoteEvent(ScaleProfileEvent::TARE_BASELINE_TIMEOUT, millis(),
                        {.connectionGeneration = session.ownedConnectionGeneration,
                         .weightG = softwareZeroG, .arg1 = session.appliedTareRequestId,
                         .arg2 = static_cast<uint32_t>(IdleTareReason::EFFECT_UNCONFIRMED)});
  addDebugEvent(DebugCategory::SCALE,
                DebugCode::SCALE_POST_TARE_BASELINE_TIMEOUT,
                overdueMs + static_cast<int32_t>(session.config.postTareBaselineGraceMs),
                std::isfinite(softwareZeroG) ? weightToCentigrams(softwareZeroG) : INT32_MIN);
  return true;
}

bool acceptWeightIntoTrajectory(WeightSample sample) {
  if (shot.datapoints > 0 && sample.atMs == session.lastAcceptedWeightAtMs) {
    // Re-transmitted timestamp: counts as freshness for staleness watchers,
    // but a zero-duration sample must not widen the trajectory fit.
    session.receivedFreshWeightInCycle = true;
    session.lastAcceptedWeightG = sample.weightG;
    session.lastAcceptedPacketSequence = sample.packetSequence;
    serialTraceCategoryf(LogLevel::DEBUG, DebugCategory::SCALE,
                         "%.2fg, t=dup, kept freshness only",
                         static_cast<double>(sample.weightG));
    return true;
  }
  size_t index;
  if (shot.datapoints < MAX_SHOT_DATAPOINTS) {
    index = shot.datapoints++;
  } else {
    memmove(&shot.timeS[0], &shot.timeS[1],
            (MAX_SHOT_DATAPOINTS - 1U) * sizeof(float));
    memmove(&shot.weight[0], &shot.weight[1],
            (MAX_SHOT_DATAPOINTS - 1U) * sizeof(float));
    index = MAX_SHOT_DATAPOINTS - 1U;
  }
  shot.timeS[index] =
      static_cast<float>(sample.atMs - shot.startMs) / 1000.0f;
  shot.weight[index] = sample.weightG;
  shotCurveSampler.accept(sample.weightG, sample.atMs);
  session.receivedFreshWeightInCycle = true;
  session.hasWeightAnchor = true;
  session.lastAcceptedWeightAtMs = sample.atMs;
  session.lastAcceptedWeightG = sample.weightG;
  session.lastAcceptedPacketSequence = sample.packetSequence;
  updateCutPrediction(sample);

  serialTraceCategoryf(LogLevel::DEBUG, DebugCategory::SCALE,
                       "%.2fg, t=%.2fs, expected end=%.2fs",
                       static_cast<double>(sample.weightG),
                       static_cast<double>(shot.timeS[index]),
                       static_cast<double>(shot.expectedEndS));
  return true;
}

FirstFlowObservation considerScaleFlowMarkers(float weight,
                                               uint32_t receivedAtMs,
                                               uint32_t packetSequence) {
  if (!session.active || !session.startedWithScale || session.firstDropMs != 0) {
    return {};
  }
  if (!session.scaleBaselineReady) {
    if (fabsf(weight) > FIRST_DROP_BASELINE_SETTLE_G) {
      return {};
    }
    session.scaleBaselineG = weight;
    session.scaleBaselineReady = true;
    return {};
  }
  if (session.firstFlow.phase == FirstFlowPhase::SEEKING &&
      session.firstFlow.confirmations == 0 &&
      fabsf(weight) <= FIRST_DROP_BASELINE_LOCK_G &&
      fabsf(weight) <= fabsf(session.scaleBaselineG)) {
    session.scaleBaselineG = weight;
  }

  const bool seekingStreak = session.firstFlow.phase == FirstFlowPhase::SEEKING &&
      session.firstFlow.confirmations > 0;
  const FirstFlowClass classified =
      stepFirstFlow(session.firstFlow, {weight, receivedAtMs, packetSequence},
                    session.scaleBaselineG, runtimeConfig.minimumCupWeightG);
  if (seekingStreak && classified == FirstFlowClass::NONE &&
      static_cast<uint32_t>(receivedAtMs - session.firstFlow.lastFaAtMs) >=
          1000U) {
    // A confirmation streak died sub-threshold without firing. Args carry
    // the diagnosis: effective threshold (cg) and σ̂ (cg) separate an
    // inflated noise floor (vibration) from a healthy 0.3 g floor, without
    // which a mistuned threshold is indistinguishable from a dead sensor.
    // Rate-limited so a noisy counter cannot evict the real first drop.
    session.firstFlow.lastFaAtMs = receivedAtMs;
    scaleProfileNoteEvent(ScaleProfileEvent::FIRST_DROP_SEEKING_FA, millis(),
                          {.connectionGeneration = session.ownedConnectionGeneration,
                           .sequence = packetSequence, .weightG = weight,
                           .arg1 = static_cast<uint32_t>(
                               firstFlowEffectiveThresholdG(session.firstFlow) * 100.0f),
                           .arg2 = static_cast<uint32_t>(
                               sqrtf(session.firstFlow.noiseVarHatG) * 100.0f)});
  }
  if (classified == FirstFlowClass::FIRE) {
    return {session.firstFlow.candidateMs != 0 ? session.firstFlow.candidateMs
                                               : receivedAtMs,
            session.firstFlow.candidateMs != 0
                ? session.firstFlow.candidateWeightG
                : weight};
  }
  return {};
}
