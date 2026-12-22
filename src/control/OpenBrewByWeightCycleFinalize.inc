// Shot finalization pipeline: late-tare capture, pending-shot scheduling,
// weight tails, log commit, outcome webhooks, and the finalize task. Split
// from OpenBrewByWeightCycleRuntime.inc at its original position; included
// directly after it so the translation-unit order is unchanged.

bool endingRinseCycle(EndReason reason) {
  return stopperState == StopperState::RINSE ||
         reason == EndReason::RINSE_COMPLETE;
}

bool pendingFinalizeIsRinse(const PendingShotFinalize &snapshot) {
  return snapshot.endReason == EndReason::RINSE_COMPLETE ||
         snapshot.finalState == StopperState::RINSE;
}

void captureLateTareCompletion(uint32_t throughMs = millis()) {
  if (!session.retarePerformed) return;
  const ScaleEvent result = copyScaleShotTareResult();
  if (!result.writeSucceeded || result.cycleId != session.id ||
      result.cupWeightRequestId != session.retareRequestId) return;
  const uint32_t anchor = session.circuitClosedAtMs != 0U
                              ? session.circuitClosedAtMs : session.startedAtMs;
  if (tickBefore(result.receivedAtMs, anchor) ||
      tickAfter(result.receivedAtMs, throughMs)) return;
  if (!session.active &&
      (!pendingFinalize.pending || pendingFinalize.cycleId != session.id ||
       tickAfter(result.receivedAtMs, pendingFinalize.endedAtMs))) return;
  applyShotTareResult(result);
  if (session.retareAtMs != 0) return;
  session.retareAtMs = result.receivedAtMs;
  if (pendingFinalize.pending && pendingFinalize.cycleId == session.id) {
    pendingFinalize.tareAtDs = static_cast<uint16_t>((result.receivedAtMs - anchor) / 100U);
    if (homeCycleResult.cycleId == session.id) homeCycleResult.tareElapsedMs = result.receivedAtMs - anchor;
    PersistedLastShot last;
    {
      const TaskLockGuard lock(shotStoreMutex);
      last = persistedLastShot;
    }
    if (last.valid && last.cycleId == session.id) {
      last.tareElapsedMs = result.receivedAtMs - anchor;
      persistLastShotSnapshot(last);
    }
  }
}

// Field diagnostics: a brew cycle started with a scale is always stored, and
// one stored as a bad shot says why, once its record exists. A cycle without
// a scale is stored only when good, so it leaves no line.
void logBadShot(const PendingShotFinalize &snapshot, float weightG, bool valid,
                ActualWeightSource source) {
  // Same reason the stored record reads: a yield it cannot hold is missing.
  const bool measured = valid && std::isfinite(weightG);
  const bool stored = measured && !shotLogWeightIsMissing(shotLogWeightToCentigrams(weightG));
  serialTraceCategoryf(
      LogLevel::INFO, DebugCategory::SHOT,
      "Shot stored as bad: %s (%.1fs, yield %.1fg %s, stop %s, zero %.1fg)",
      !snapshot.logEligible ? "short" : stored ? "low_yield" : "no_yield",
      static_cast<double>(snapshot.durationDs) / 10.0,
      static_cast<double>(measured ? weightG : 0.0f),
      actualWeightSourceName(source),
      shotLogStopDetailName(shotLogStopDetailFromEndReason(
          snapshot.endReason, snapshot.extractionGuardEnabled,
          snapshot.extractionExtended)),
      static_cast<double>(snapshot.softwareZeroG));
}

void schedulePendingShotFinalize(EndReason reason, uint32_t durationMs,
                                 const CycleWallTime &end = captureCycleWallTime()) {
  captureLateTareCompletion(end.endedAtMs);
  if (session.hasWeightAnchor) {
    shotCurveSampler.captureEnd(end.endedAtMs, session.lastAcceptedWeightG);
  } else {
    shotCurveSampler.captureEnd(end.endedAtMs);
  }
  if (brewEndIsAbandonedStart(reason) || endingRinseCycle(reason)) {
    shotTrace().discard(static_cast<uint8_t>(reason), millis());
    return;
  }
  sessionQuickSettings.shotEnded = sessionQuickSettings.mask != 0;
  const bool logEligible = shotLogEligible(reason, durationMs);
  // What the last second rose above the fastest flow the cut follows is a hand,
  // which may let go after the stop. Up to 2 g the drip wait's own limit allows.
  float handG = 0.0f;
  for (size_t i = shot.datapoints; i-- > 0;) {
    const float agoS = shot.timeS[shot.datapoints - 1U] - shot.timeS[i];
    if (agoS > 1.0f) break;
    handG = fmaxf(handG, shot.weight[shot.datapoints - 1U] - shot.weight[i] -
                             static_cast<float>(corridor::MAX_RATE_X100) / 1000.0f * agoS);
  }
  const bool touched = handG > MAX_RECOVERY_WEIGHT_DROP_G;
  if (touched) loseCalibration(DripLearnNote::TOUCH_STOP);
  const bool offsetAnalysis = shot.automaticBrew && !session.config.timerOnly &&
                              session.calibrationEligible;
  bool webhookEligible = false;
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  const WebhookConfig webhook = networkManager.webhookConfig();
  webhookEligible = webhook.enabled && webhook.end;
#endif
  // A cycle started with a scale is stored whatever its outcome.
  if (!logEligible && !session.startedWithScale && !offsetAnalysis &&
      !webhookEligible) {
    return;
  }

  pendingFinalize = PendingShotFinalize{};
  pendingFinalize.pending = true;
  outboundDripActive.store(true, std::memory_order_release);
  pendingFinalize.offsetAnalysis = offsetAnalysis;
  pendingFinalize.calibrationLoss = session.calibrationLoss;
  if (session.calibrationLoss != DripLearnNote::NONE)
    pendingFinalize.calibrationLostMs = static_cast<int32_t>(session.calibrationLostAtMs -
        (session.circuitClosedAtMs != 0U ? session.circuitClosedAtMs : session.startedAtMs));
  pendingFinalize.logEligible = logEligible;
  pendingFinalize.endedAtMs = end.endedAtMs;
  pendingFinalize.endedAtUtcSec = end.utcSec;
  pendingFinalize.endedAtOffsetMinutes = end.offsetMinutes;
  pendingFinalize.endedAtHasWallTime = end.available;
  pendingFinalize.dripDelayMs = session.config.dripDelayMs;
  pendingFinalize.dripSettleMs = session.config.dripSettleMs;
  pendingFinalize.dripMaxWaitMs = session.config.dripMaxWaitMs;
  pendingFinalize.endedWeightSequence = currentWeightSequence;
  pendingFinalize.curveLastSequence = currentWeightSequence;
  pendingFinalize.cycleStartedAtMs =
      session.circuitClosedAtMs != 0U ? session.circuitClosedAtMs : session.startedAtMs;
  pendingFinalize.bootId = currentBootId();
  pendingFinalize.durationDs =
      static_cast<uint16_t>(durationMs / 100U);
  const uint32_t shotAnchorMs = pendingFinalize.cycleStartedAtMs;
  if (session.firstDropMs != 0 &&
      tickReached(session.firstDropMs, shotAnchorMs)) {
    pendingFinalize.firstDropDs = static_cast<uint16_t>(
        (session.firstDropMs - shotAnchorMs) / 100U);
  }
  if (session.retareAtMs != 0 &&
      tickReached(session.retareAtMs, shotAnchorMs)) {
    pendingFinalize.tareAtDs = static_cast<uint16_t>(
        (session.retareAtMs - shotAnchorMs) / 100U);
  }
  pendingFinalize.goalWeightDg = session.config.goalWeightDg;
  pendingFinalize.weightOffsetG = session.config.weightOffsetG;
  pendingFinalize.bbwAlgorithm = session.config.bbwAlgorithm;
  pendingFinalize.bbwAlpha = session.config.bbwAlpha;
  pendingFinalize.bbwProfileVersion = session.config.bbwProfileVersion;
  pendingFinalize.bbwLearningGeneration = session.config.bbwLearningGeneration;
  // A scale that reconnected mid-shot owns it once its readings continued it.
  pendingFinalize.scaleConnectionGeneration = session.ownedConnectionGeneration;
  pendingFinalize.scaleBaselineReady = session.scaleBaselineReady;
  pendingFinalize.scaleBaselineG =
      session.scaleBaselineReady ? session.scaleBaselineG : 0.0f;
  pendingFinalize.softwareZeroG = session.softwareZeroG;
  pendingFinalize.startedWithScale = session.startedWithScale;
  pendingFinalize.timerOnly = session.config.timerOnly;
  pendingFinalize.automaticBrew = shot.automaticBrew;
  pendingFinalize.finalState = stopperState;
  pendingFinalize.endReason = reason;
  pendingFinalize.extractionGuardEnabled =
      session.config.fastSideEnabled;
  pendingFinalize.extractionExtended = session.extractionExtended;
  pendingFinalize.slowExtractionGuardEnabled =
      session.config.slowSideEnabled;
  pendingFinalize.slowExtractionExtended = session.slowExtractionExtended;
  pendingFinalize.fastMarginDg = session.config.fastMarginDg;
  pendingFinalize.slowMarginDg = session.config.slowMarginDg;
  pendingFinalize.fastBeforeMs = session.config.fastBeforeMs;
  pendingFinalize.slowAfterMs = session.config.slowAfterMs;
  pendingFinalize.wallMs = session.config.operationalWallMs;
  pendingFinalize.fastRampMs = static_cast<uint32_t>(session.cut.params.fastRampMs);
  pendingFinalize.slowRampMs = static_cast<uint32_t>(session.cut.params.slowRampMs);
  pendingFinalize.fastCurve = session.cut.params.fastCurve;
  pendingFinalize.slowCurve = session.cut.params.slowCurve;
  pendingFinalize.fastCurveHardnessPct = session.cut.params.fastCurveHardnessPct;
  pendingFinalize.slowCurveHardnessPct = session.cut.params.slowCurveHardnessPct;
  pendingFinalize.rateAtStopX100 =
      session.cut.rate.valid ? session.cut.rate.rateX100 : 0;
  if (session.startedWithScale && !session.config.timerOnly)
    addDebugEvent(DebugCategory::SHOT, DebugCode::SHOT_STOP_FORECAST,
                  pendingFinalize.rateAtStopX100,
                  shot.expectedEndS < NO_CUT_PREDICTION_S
                      ? static_cast<int32_t>(lroundf(shot.expectedEndS * 1000.0f)) : 0);
  pendingFinalize.channeling = session.cut.rate.channeling;
  pendingFinalize.scaleLossSource = session.scaleLossSource;
  pendingFinalize.cutStopMs = session.cut.stopMs;
  pendingFinalize.cutLineDg = session.cut.stopMs > 0 ? session.cut.stopLineDg : 0;
  pendingFinalize.scaleLossBlind = session.scaleLossBlind;
  pendingFinalize.protectionMs = session.config.bbwProtectionMs;
  pendingFinalize.lastKnownWeightValid =
      session.hasWeightAnchor && std::isfinite(session.lastAcceptedWeightG);
  pendingFinalize.lastKnownWeightG = session.lastAcceptedWeightG;
  pendingFinalize.handAtStopG = touched ? handG : 0.0f;
  // The cut lead (tau) of flow was already under way at that reading.
  pendingFinalize.tailRefAtMs = session.lastAcceptedWeightAtMs -
                                static_cast<uint32_t>(session.cut.tauMs);
  // The drip ceiling trusts the rate at the stop only where it describes the
  // flow there: inside the range the cut predicts with, no surge, a full
  // estimator window of flow behind it, and a reading fresh at the stop.
  const corridor::RateEstimator &rate = session.cut.rate;
  if (rate.valid && !rate.channeling &&
      rate.rateX100 >= corridor::MIN_PREDICTION_RATE_X100 &&
      rate.rateX100 < corridor::MAX_RATE_X100 &&
      rate.atMs[rate.head] - corridor::RATE_WINDOW_MS >= rate.onsetMs &&
      ticksSince(end.endedAtMs, session.lastAcceptedWeightAtMs) <=
          static_cast<int32_t>(MAX_AUTOMATION_WEIGHT_AGE_MS)) {
    pendingFinalize.tailRateX100 = rate.rateX100;
  }
  pendingFinalize.activePresetId = session.activePresetId != 0
                                       ? session.activePresetId
                                       : presetBank.activeId;
  copyCString(pendingFinalize.activePresetName,
              sizeof(pendingFinalize.activePresetName), session.activePresetName);
  pendingFinalize.targetTempDeciC = machineIntegrationShotTargetDeciC();
  pendingFinalize.activePresetDoseDg = session.activePresetDoseDg != 0
                                           ? session.activePresetDoseDg
                                           : activeShotPreset(presetBank).doseDg;
  pendingFinalize.cycleId = session.id;
  pendingFinalize.retarePerformed = session.retarePerformed;
  pendingFinalize.autoToManualGuardEnabled =
      session.config.scaleLossEnabled;
  pendingFinalize.autoToManualGuardEnforced = session.autoToManualGuardEnforced;
  pendingFinalize.autoToManualGuardArmed = session.autoToManualGuardArmed;
  if (session.autoToManualGuardEnforced)
    pendingFinalize.autoToManualGuardRemainingMs = scaleLossBackupRemainingMs();
  pendingFinalize.noScaleShotGuardEnabled =
      noScaleBbwEnabled(runtimeConfig.noScaleBbwMode);
  pendingFinalize.noScaleShotGuardArmed = noScaleShotGuardArmed;
  pendingFinalize.noScaleBbwMode = runtimeConfig.noScaleBbwMode;
  const ScaleLinkSnapshot link = getScaleLinkSnapshot();
  copyCString(pendingFinalize.scaleProtocol,
              sizeof(pendingFinalize.scaleProtocol), link.protocolName);
  copyCString(pendingFinalize.scaleName, sizeof(pendingFinalize.scaleName),
              session.scaleName);
  shotCurveSampler.snapshot(pendingFinalize.curve);
}

// The cut parameters the shot ran with, as the kernel sees them.
corridor::Params pendingCutParams(const PendingShotFinalize &snapshot) {
  corridor::Params p;
  p.goalDg = snapshot.goalWeightDg;
  p.fastMarginDg = snapshot.fastMarginDg;
  p.slowMarginDg = snapshot.slowMarginDg;
  p.fastOn = snapshot.extractionGuardEnabled && !snapshot.channeling;
  p.slowOn = snapshot.slowExtractionGuardEnabled;
  p.delayMs = static_cast<int32_t>(snapshot.protectionMs);
  p.fastBeforeMs = static_cast<int32_t>(snapshot.fastBeforeMs);
  p.slowAfterMs = static_cast<int32_t>(snapshot.slowAfterMs);
  p.wallMs = static_cast<int32_t>(snapshot.wallMs);
  p.fastRampMs = static_cast<int32_t>(snapshot.fastRampMs);
  p.slowRampMs = static_cast<int32_t>(snapshot.slowRampMs);
  p.fastCurve = snapshot.fastCurve;
  p.slowCurve = snapshot.slowCurve;
  p.fastCurveHardnessPct = rampHardnessPctEffective(
      snapshot.fastCurveHardnessPct, corridor::rampCurveHardnessOf(snapshot.fastCurve));
  p.slowCurveHardnessPct = rampHardnessPctEffective(
      snapshot.slowCurveHardnessPct, corridor::rampCurveHardnessOf(snapshot.slowCurve));
  return p;
}

bool pendingShotScaleCut(const PendingShotFinalize &snapshot) {
  return shotLogBbwEligible(snapshot.startedWithScale, snapshot.timerOnly,
                            snapshot.automaticBrew);
}

// The cut moment and line: exact when a weight cut latched them, otherwise
// the end of the shot (time and scale-loss stops).
int32_t pendingCutMs(const PendingShotFinalize &snapshot) {
  return snapshot.cutLineDg > 0 ? snapshot.cutStopMs
                                : static_cast<int32_t>(snapshot.durationDs) * 100;
}

int32_t pendingCutLineDg(const PendingShotFinalize &snapshot) {
  return snapshot.cutLineDg > 0
      ? snapshot.cutLineDg
      : corridor::cutLineDg(pendingCutParams(snapshot), pendingCutMs(snapshot));
}

// Verdict of a weight cut by its arrival time (plan §4.6), or by its
// extension; every other end is not classified.
corridor::ArrivalVerdict pendingShotVerdict(const PendingShotFinalize &snapshot,
                                            int32_t rateX100) {
  if (!pendingShotScaleCut(snapshot) ||
      !brewWeightCutSettlesMachineOff(snapshot.endReason))
    return corridor::ArrivalVerdict{};
  return corridor::extendedVerdict(
      corridor::arrivalVerdict(pendingCutParams(snapshot), {pendingCutMs(snapshot), rateX100}),
      snapshot.extractionExtended, snapshot.slowExtractionExtended);
}

void persistLastShotFromFinalize(const PendingShotFinalize &snapshot,
                                 float finalWeightG, bool finalWeightValid) {
  PersistedLastShot last = {};
  last.valid = true;
  last.cycleId = snapshot.cycleId;
  last.endedAtUptimeMs = snapshot.endedAtMs;
  last.presetId = snapshot.activePresetId;
  copyCString(last.presetName, sizeof(last.presetName), snapshot.activePresetName);
  last.durationMs = static_cast<uint32_t>(snapshot.durationDs) * 100U;
  last.endReason = snapshot.endReason;
  if (snapshot.endedAtHasWallTime) {
    last.endedAtUnixSec = snapshot.endedAtUtcSec;
    last.endedAtLocalSec =
        shotLogLocalSecFromUtc(snapshot.endedAtUtcSec,
                               snapshot.endedAtOffsetMinutes);
    last.hasWallTime = 1;
  }
  last.weightValid = finalWeightValid;
  last.currentWeightG = finalWeightValid ? finalWeightG : 0.0f;
  last.goalWeightDg = snapshot.goalWeightDg;
  last.extractionExtended = snapshot.extractionExtended;
  last.slowExtractionExtended = snapshot.slowExtractionExtended;
  last.activeStopWeightG = goalWeightDgToGrams(
      last.extractionExtended ? snapshot.goalWeightDg + snapshot.fastMarginDg
      : last.slowExtractionExtended ? snapshot.goalWeightDg - snapshot.slowMarginDg
                                    : snapshot.goalWeightDg);
  if (snapshot.firstDropDs != SHOT_LOG_METRIC_MISSING) {
    last.firstDropElapsedMs =
        static_cast<uint32_t>(snapshot.firstDropDs) * 100U;
  }
  if (snapshot.tareAtDs != SHOT_LOG_METRIC_MISSING) {
    last.tareElapsedMs = static_cast<uint32_t>(snapshot.tareAtDs) * 100U;
  }
  copyCString(last.scaleName, sizeof(last.scaleName), snapshot.scaleName);
  if (last.weightValid && last.firstDropElapsedMs != 0 &&
      last.durationMs > last.firstDropElapsedMs + 500U &&
      snapshot.scaleBaselineReady) {
    const float delta = last.currentWeightG - snapshot.scaleBaselineG;
    last.averageFlowGps =
        delta * 1000.0f /
        static_cast<float>(last.durationMs - last.firstDropElapsedMs);
    last.averageFlowValid =
        delta > 0.0f && std::isfinite(last.averageFlowGps);
  }
  last.retarePerformed = snapshot.retarePerformed;
  last.shotType = static_cast<uint8_t>(lastShotTypeFromCycle(
      snapshot.finalState, snapshot.startedWithScale, snapshot.timerOnly,
      snapshot.automaticBrew));
  last.scaleAvailable = snapshot.startedWithScale;
  last.fastExtractionGuardEnabled = snapshot.extractionGuardEnabled;
  last.slowExtractionGuardEnabled = snapshot.slowExtractionGuardEnabled;
  last.autoToManualGuardEnabled = snapshot.autoToManualGuardEnabled;
  last.autoToManualGuardEnforced = snapshot.autoToManualGuardEnforced;
  last.autoToManualGuardArmed = snapshot.autoToManualGuardArmed;
  last.autoToManualGuardRemainingMs = snapshot.autoToManualGuardRemainingMs;
  last.noScaleShotGuardEnabled = snapshot.noScaleShotGuardEnabled;
  last.noScaleShotGuardArmed = snapshot.noScaleShotGuardArmed;
  last.noScaleBbwMode = snapshot.noScaleBbwMode;
  copyCString(last.scaleProtocol, sizeof(last.scaleProtocol),
              snapshot.scaleProtocol);
  if (last.extractionExtended && last.durationMs < snapshot.fastBeforeMs)
    last.minBbwBrewTimeRemainingMs = snapshot.fastBeforeMs - last.durationMs;
  const corridor::ArrivalVerdict verdict =
      pendingShotVerdict(snapshot, snapshot.rateAtStopX100);
  last.verdict = static_cast<uint8_t>(verdict.verdict);
  last.arrivalMs = verdict.verdict == corridor::Verdict::UNCLASSIFIED
                       ? 0U : static_cast<uint32_t>(verdict.arrivalMs);
  persistLastShotSnapshot(last);
  if (homeCycleResult.cycleId == snapshot.cycleId) {
    last.durationMs = homeCycleResult.durationMs;
    last.firstDropElapsedMs = homeCycleResult.firstDropElapsedMs;
    last.tareElapsedMs = homeCycleResult.tareElapsedMs;
    homeCycleResult = last;
    homeCycleResolvedAtMs = millis();
  }
}

// Weight counts as registered for the ended cycle only when the scale
// delivered a finite reading after the cycle started. Shared by the persisted
// last shot, lastCycle, and the activation-history no-weight flag.
bool endedCycleWeightValid() {
  return currentWeightSequence != session.weightSequenceAtStart &&
         std::isfinite(currentWeight) &&
         tickReached(currentWeightReceivedAtMs, session.startedAtMs);
}

// The scale proves no coffee was made: a fresh reading at the end, within the
// smallest logged yield of the baseline either way (a lifted cup proves
// nothing). Without that proof the cycle may have been a shot.
bool endedCycleBrewedNothing() {
  return session.scaleBaselineReady && endedCycleWeightValid() &&
         elapsedMs(currentWeightReceivedAtMs) <= MAX_AUTOMATION_WEIGHT_AGE_MS &&
         fabsf(currentWeight - session.scaleBaselineG) < MIN_SHOT_LOG_WEIGHT_G;
}

PersistedLastShot lastShotFromEndedCycle(EndReason reason, uint32_t durationMs,
                                   const CycleWallTime *end = nullptr) {
  const CycleWallTime wall = end != nullptr ? *end : captureCycleWallTime();
  PersistedLastShot last = {};
  last.valid = true;
  last.cycleId = session.id;
  last.endedAtUptimeMs = wall.endedAtMs;
  last.presetId = session.activePresetId;
  copyCString(last.presetName, sizeof(last.presetName), session.activePresetName);
  last.durationMs = durationMs;
  last.endReason = reason;
  if (wall.available) {
    last.endedAtUnixSec = wall.utcSec;
    last.endedAtLocalSec =
        shotLogLocalSecFromUtc(wall.utcSec, wall.offsetMinutes);
    last.hasWallTime = 1;
  }
  last.weightValid = endedCycleWeightValid();
  last.currentWeightG = last.weightValid ? currentWeight - session.softwareZeroG : 0.0f;
  const bool lastAcceptedValid =
      session.hasWeightAnchor && std::isfinite(session.lastAcceptedWeightG);
  if (lastAcceptedValid &&
      (!last.weightValid ||
       !plausibleSettledBrewWeight(last.currentWeightG,
                                   session.lastAcceptedWeightG, true))) {
    last.weightValid = true;
    last.currentWeightG = session.lastAcceptedWeightG;
  }
  last.goalWeightDg = session.config.goalWeightDg;
  last.extractionExtended =
      session.extractionExtended && session.config.fastSideEnabled;
  last.slowExtractionExtended =
      session.slowExtractionExtended &&
      session.config.slowSideEnabled;
  last.activeStopWeightG =
      last.extractionExtended
          ? goalWeightDgToGrams(session.config.goalWeightDg + session.config.fastMarginDg)
          : (last.slowExtractionExtended
                 ? goalWeightDgToGrams(session.config.goalWeightDg - session.config.slowMarginDg)
                 : goalWeightDgToGrams(session.config.goalWeightDg));
  const uint32_t startMs =
      session.circuitClosedAtMs != 0U ? session.circuitClosedAtMs : session.startedAtMs;
  if (session.firstDropMs != 0 &&
      tickReached(session.firstDropMs, startMs)) {
    last.firstDropElapsedMs = session.firstDropMs - startMs;
  }
  if (session.retareAtMs != 0 &&
      tickReached(session.retareAtMs, startMs)) {
    last.tareElapsedMs = session.retareAtMs - startMs;
  }
  last.retarePerformed = session.retarePerformed;
  last.shotType = static_cast<uint8_t>(lastShotTypeFromCycle(
      stopperState, session.startedWithScale, session.config.timerOnly,
      shot.automaticBrew));
  last.scaleAvailable = session.startedWithScale;
  last.fastExtractionGuardEnabled = session.config.fastSideEnabled;
  last.slowExtractionGuardEnabled = session.config.slowSideEnabled;
  last.autoToManualGuardEnabled = session.config.scaleLossEnabled;
  last.autoToManualGuardEnforced = session.autoToManualGuardEnforced;
  last.autoToManualGuardArmed = session.autoToManualGuardArmed;
  last.noScaleShotGuardEnabled = noScaleBbwEnabled(runtimeConfig.noScaleBbwMode);
  last.noScaleShotGuardArmed = noScaleShotGuardArmed;
  last.noScaleBbwMode = runtimeConfig.noScaleBbwMode;
  if (session.autoToManualGuardEnforced)
    last.autoToManualGuardRemainingMs = scaleLossBackupRemainingMs();
  if (last.extractionExtended && durationMs < session.config.fastBeforeMs)
    last.minBbwBrewTimeRemainingMs = session.config.fastBeforeMs - durationMs;
  const ScaleLinkSnapshot link = getScaleLinkSnapshot();
  copyCString(last.scaleProtocol, sizeof(last.scaleProtocol),
              link.protocolName);
  copyCString(last.scaleName, sizeof(last.scaleName), session.scaleName);
  return last;
}

// Returns the stored record's id, 0 when the log refused it.
uint32_t commitPendingShotLog(const PendingShotFinalize &snapshot, float finalWeightG,
                              bool finalWeightValid,
                              ActualWeightSource weightSource) {
  TaskLockGuard lock(shotStoreMutex);
  ShotLogRecord record;
  memset(&record, 0, sizeof(record));
  record.actualWeightCg = SHOT_LOG_WEIGHT_MISSING;
  record.errorCg = SHOT_LOG_WEIGHT_MISSING;
  record.firstDropDs = snapshot.firstDropDs;
  record.tareAtDs = snapshot.tareAtDs;
  record.avgFlowCgS = SHOT_LOG_METRIC_MISSING;
  record.bootId = snapshot.bootId;
  record.endedAtMs = snapshot.endedAtMs;
  if (snapshot.endedAtHasWallTime) {
    record.endedAtUnixSec = snapshot.endedAtUtcSec;
    record.endedAtLocalSec = shotLogLocalSecFromUtc(
        snapshot.endedAtUtcSec, snapshot.endedAtOffsetMinutes);
    record.timezoneOffsetMinutesAtCommit = snapshot.endedAtOffsetMinutes;
    record.hasWallTime = 1;
  } else {
    record.endedAtUnixSec = 0;
    record.endedAtLocalSec = 0;
    record.timezoneOffsetMinutesAtCommit = 0;
    record.hasWallTime = 0;
  }
  // The persisted duration has decisecond precision; keep a just-over-12 s
  // shot distinguishable from an old row recorded at exactly 12.0 s. A short
  // shot keeps its own duration, so it still reads as bad.
  record.durationDs = snapshot.logEligible && snapshot.durationDs <= 120U
                          ? 121U : snapshot.durationDs;
  record.goalWeightDg = snapshot.goalWeightDg;
  record.offsetUsedCg = shotLogWeightToCentigrams(snapshot.weightOffsetG);
  record.shotType = static_cast<uint8_t>(shotLogTypeFromCycle(
      snapshot.finalState, snapshot.startedWithScale, snapshot.timerOnly,
      snapshot.automaticBrew));
  record.cutType = static_cast<uint8_t>(
      shotLogCutFromEndReason(snapshot.endReason));
  shotLogSetPresetId(record, snapshot.activePresetId);
  copyCString(record.presetName, sizeof(record.presetName),
              snapshot.activePresetName);
  copyCString(record.scaleName, sizeof(record.scaleName), snapshot.scaleName);
  record.sideFlags = shotLogPackGuardFlags(
      snapshot.extractionGuardEnabled, snapshot.slowExtractionGuardEnabled);
  record.extractionExtended = shotLogPackExtendedFlags(
      snapshot.extractionExtended, snapshot.slowExtractionExtended);
  record.stopDetail = static_cast<uint8_t>(shotLogStopDetailFromEndReason(
      snapshot.endReason, snapshot.extractionGuardEnabled,
      snapshot.extractionExtended));
  record.cutLineCg = pendingShotScaleCut(snapshot)
      ? static_cast<int16_t>(pendingCutLineDg(snapshot) * 10)
      : SHOT_LOG_WEIGHT_MISSING;
  record.fastBeforeDs = static_cast<uint16_t>(snapshot.fastBeforeMs / 100U);
  record.slowAfterDs = static_cast<uint16_t>(snapshot.slowAfterMs / 100U);
  record.delayDs = static_cast<uint16_t>(snapshot.protectionMs / 100U);
  record.wallDs = static_cast<uint16_t>(snapshot.wallMs / 100U);
  record.fastMarginDg = static_cast<uint8_t>(
      snapshot.fastMarginDg > UINT8_MAX ? UINT8_MAX : snapshot.fastMarginDg);
  record.slowMarginDg = static_cast<uint8_t>(
      snapshot.slowMarginDg > UINT8_MAX ? UINT8_MAX : snapshot.slowMarginDg);
  record.cutRampDs = static_cast<uint8_t>(snapshot.fastRampMs / 100U);
  record.slowRampCode = static_cast<uint16_t>(snapshot.slowRampMs / 100U + 1U);
  record.fastCurve = snapshot.fastCurve;
  record.slowCurve = snapshot.slowCurve;
  // The wait the shot actually held; under fixed drip delays it was the delay.
  static_assert(MAX_DRIP_MAX_WAIT_MS / 100U + 1U <= UINT8_MAX, "dripDelayCode holds the wait");
  record.dripDelayCode = static_cast<uint8_t>(
      std::min<uint32_t>(elapsedMs(snapshot.endedAtMs), MAX_DRIP_MAX_WAIT_MS) / 100U + 1U);
  record.targetTempDeciC = snapshot.targetTempDeciC;
  record.doseDg = snapshot.activePresetDoseDg;
  record.arrivalDs = SHOT_LOG_METRIC_MISSING;
  record.verdict = static_cast<uint8_t>(corridor::Verdict::UNCLASSIFIED);
  record.actualWeightSource = static_cast<uint8_t>(
      static_cast<uint8_t>(weightSource) | static_cast<uint8_t>(snapshot.dripLearnNote) << 2);
  shotLogSetBbw(record, {.algorithm = snapshot.bbwAlgorithm,
                         .version = snapshot.bbwProfileVersion,
                         .alpha = snapshot.bbwAlpha,
                         .learningApplied = snapshot.bbwLearningApplied});

  if (finalWeightValid) {
    record.actualWeightCg = shotLogWeightToCentigrams(finalWeightG);
    if (finalWeightG > 2.0f && record.actualWeightCg <= 200 &&
        !shotLogWeightIsMissing(record.actualWeightCg))
      record.actualWeightCg = 201;
    // Error against the planned stop (the cut line), else the target.
    record.errorCg = shotLogWeightToCentigrams(
        finalWeightG - (shotLogWeightIsMissing(record.cutLineCg)
                            ? goalWeightDgToGrams(snapshot.goalWeightDg)
                            : static_cast<float>(record.cutLineCg) / 100.0f));
    if (snapshot.firstDropDs != SHOT_LOG_METRIC_MISSING &&
        (weightSource == ActualWeightSource::POST_DRIP ||
         weightSource == ActualWeightSource::LAST_KNOWN)) {
      const float durationS = static_cast<float>(snapshot.durationDs) / 10.0f;
      const float firstDropS = static_cast<float>(snapshot.firstDropDs) / 10.0f;
      const float brewS = durationS - firstDropS;
      const float deltaG = finalWeightG - snapshot.scaleBaselineG;
      if (brewS > 0.5f && deltaG > 0.0f) {
        const float flowGs = deltaG / brewS;
        if (std::isfinite(flowGs) && flowGs >= 0.0f && flowGs <= 655.35f) {
          record.avgFlowCgS = static_cast<uint16_t>(lroundf(flowGs * 100.0f));
        }
      }
    }
  }

  // Ratio snapshot: the recorded yield over the snapshotted dose, rounded
  // to hundredths (35.99 g over 18.0 g is 2.00, not 1.99). The
  // positive-weight guard keeps the uint16 cast from wrapping on a
  // non-positive recorded yield.
  if (record.doseDg >= MIN_DOSE_DG && record.actualWeightCg > 0 &&
      !shotLogWeightIsMissing(record.actualWeightCg)) {
    record.ratioX100 = static_cast<uint16_t>(
        (static_cast<int32_t>(record.actualWeightCg) * 10 + record.doseDg / 2) /
        record.doseDg);
  }

  const corridor::ArrivalVerdict verdict =
      pendingShotVerdict(snapshot, snapshot.rateAtStopX100);
  const bool scaleLoss = snapshot.endReason == EndReason::AUTO_TO_MANUAL_GUARD;
  record.verdict = corridor::packVerdict(
      verdict.verdict, snapshot.channeling,
      static_cast<corridor::LossSource>(scaleLoss ? snapshot.scaleLossSource : 0),
      scaleLoss && snapshot.scaleLossBlind);
  if (verdict.verdict != corridor::Verdict::UNCLASSIFIED)
    record.arrivalDs = static_cast<uint16_t>(verdict.arrivalMs / 100);
  // A bad shot is only listed: it takes no number, and Home and the last-shot
  // links keep pointing at the newest good one, exactly as when such a cycle
  // was not stored.
  const bool good = shotLogRecordEligible(record);
  record.shotNumber = good ? shotLog.nextShotNumber() : 0;
  const uint32_t newId = shotLog.nextRecordId();
  if (!shotLog.append(record, false)) {
    const size_t nextCount =
        shotLog.count() < SHOT_LOG_CAPACITY ? shotLog.count() + 1U
                                            : SHOT_LOG_CAPACITY;
    const size_t blobBytes =
        sizeof(ShotLogHeader) + nextCount * sizeof(ShotLogRecord);
    addDebugEvent(DebugCategory::CONFIG, DebugCode::SHOT_LOG_PERSIST_FAILED,
                  static_cast<int32_t>(blobBytes),
                  static_cast<int32_t>(shotLog.count()));
    return 0;
  }
  shotStoreDirtyGeneration.fetch_add(1, std::memory_order_relaxed);
  if (good && homeCycleResult.cycleId == snapshot.cycleId) {
    record.id = newId;
    homeCycleResult.shotLogId = newId;
    homeCycleResult = shotLogProjectLastShot(record, homeCycleResult);
  }
  if (good && persistedLastShot.valid && persistedLastShot.cycleId == snapshot.cycleId) {
    PersistedLastShot linked = persistedLastShot;
    linked.shotLogId = newId;
    lastShotStore.advance(linked);
    lastShotNvsDirty = true;
  }
  if (snapshot.curve.count > 0) {
    static OPEN_BREW_BY_WEIGHT_PSRAM_BSS ShotCurveRecord curve;
    copyShotCurve(curve, snapshot.curve);
    curve.shotId = newId;
    if (!shotCurves.append(curve)) {
      addDebugEvent(DebugCategory::CONFIG, DebugCode::SHOT_LOG_PERSIST_FAILED,
                    static_cast<int32_t>(sizeof(ShotCurveStore)),
                    static_cast<int32_t>(shotCurves.count()));
    }
  }
  return newId;
}

// Closes the shot trace with the summary it explains (0: not stored).
void completeShotTrace(const PendingShotFinalize &snapshot, uint32_t shotLogId,
                       ActualWeightSource source, float weightG, bool valid) {
  if (snapshot.startedWithScale) {
    // The rule behind the yield and the weight it left out, if any.
    const PostStopYield tail = postStopYield(snapshot, NAN);
    const bool settled = source == ActualWeightSource::POST_DRIP;
    const float otherG = settled ? tail.otherG : tail.weightG;
    addDebugEvent(DebugCategory::SHOT, DebugCode::SHOT_YIELD_CHOSEN,
                  std::isfinite(otherG) ? weightToCentigrams(otherG) : INT16_MIN,
                  static_cast<int32_t>(settled ? tail.rule
                                       : source != ActualWeightSource::LAST_KNOWN ? YieldRule::NONE
                                       : weightG > snapshot.lastKnownWeightG
                                           ? YieldRule::SECOND_HIGHEST_READING
                                           : YieldRule::LAST_BEFORE_STOP));
  }
  shotTrace().note(ShotTraceKind::FINAL_WEIGHT, millis(), shotTraceDg(valid ? weightG : NAN),
                   static_cast<uint16_t>(source));
  shotTrace().complete(shotLogId, snapshot.bootId, snapshot.endedAtMs,
                       static_cast<uint8_t>(snapshot.endReason));
}

void queueWebhookEnd(const PendingShotFinalize &snapshot, float finalWeightG,
                     bool finalWeightValid) {
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  const WebhookConfig config = networkManager.webhookConfig();
  if (!config.enabled || !config.end || pendingFinalizeIsRinse(snapshot) ||
      brewEndIsAbandonedStart(snapshot.endReason)) {
    return;
  }
#endif
  WebhookEvent event = baseWebhookEvent(WebhookEventType::END,
                                        {snapshot.cycleId, snapshot.endedAtMs});
  event.unixSec = snapshot.endedAtHasWallTime ? snapshot.endedAtUtcSec : 0;
  event.durationMs = static_cast<uint32_t>(snapshot.durationDs) * 100U;
  event.firstDropValid = snapshot.firstDropDs != SHOT_LOG_METRIC_MISSING;
  event.firstDropMs = event.firstDropValid
                          ? static_cast<uint32_t>(snapshot.firstDropDs) * 100U
                          : 0U;
  event.weightValid = finalWeightValid && std::isfinite(finalWeightG);
  event.weightG = event.weightValid ? finalWeightG : 0.0f;
  event.targetWeightG = goalWeightDgToGrams(snapshot.goalWeightDg);
  event.presetId = snapshot.activePresetId;
  copyCString(event.presetName, sizeof(event.presetName),
              snapshot.activePresetName);
  const ShotLogType type = shotLogTypeFromCycle(
      snapshot.finalState, snapshot.startedWithScale, snapshot.timerOnly,
      snapshot.automaticBrew);
  snprintf(event.shotType, sizeof(event.shotType), "%s", shotLogTypeName(type));
  snprintf(event.stopDetail, sizeof(event.stopDetail), "%s",
           shotLogStopDetailName(shotLogStopDetailFromEndReason(
               snapshot.endReason, snapshot.extractionGuardEnabled,
               snapshot.extractionExtended)));
  if (event.weightValid && event.firstDropValid &&
      event.durationMs > event.firstDropMs + 500U) {
    const float brewSeconds =
        static_cast<float>(event.durationMs - event.firstDropMs) / 1000.0f;
    const float delta = finalWeightG - snapshot.scaleBaselineG;
    if (delta > 0.0f && std::isfinite(delta)) {
      event.averageFlowGps = delta / brewSeconds;
      event.averageFlowValid = std::isfinite(event.averageFlowGps);
    }
  }
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  (void)networkManager.enqueueWebhook(event);
#else
  hostWebhookEndEvent = event;
#endif
}

void queueWebhookPresetsChanged() {
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  const WebhookConfig config = networkManager.webhookConfig();
  if (!config.enabled || !config.presetChanges) return;
  WebhookEvent event = baseWebhookEvent(WebhookEventType::PRESETS_CHANGED);
  event.presetId = presetBank.activeId;
  event.presetRevision = runtimeConfig.revision;
  event.presetCount = presetBank.count < 8 ? presetBank.count : 8;
  for (uint8_t i = 0; i < event.presetCount; ++i) {
    event.presets[i].id = presetBank.presets[i].id;
    event.presets[i].isFactory = presetBank.presets[i].isFactory;
    copyCString(event.presets[i].name, sizeof(event.presets[i].name),
                presetBank.presets[i].name);
  }
  (void)networkManager.enqueueWebhook(event);
#else
  ++hostPresetWebhookCount;
#endif
}

void queueWebhookQuickSettingsChanged() {
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  const WebhookConfig config = networkManager.webhookConfig();
  if (!config.enabled || !config.presetChanges) return;
  RecipeSnapshot recipe;
  recipe.presets = presetBank;
  recipe.runtime = runtimeConfig;
  WebhookEvent event =
      baseWebhookEvent(WebhookEventType::QUICK_SETTINGS_CHANGED);
  event.quickSettings = quickSettingsSnapshot(recipe);
  (void)networkManager.enqueueWebhook(event);
#else
  ++hostQuickSettingsWebhookCount;
#endif
}

// Bullseye: an eligible shot whose settled yield, as history records it, is
// exactly its target.
void playBullseyeIfOnTarget(const PendingShotFinalize &snapshot, float yieldG,
                            ActualWeightSource source) {
  assertSoleWriter(bullseyeConfigMux);
  if (!snapshot.bullseyeEligible || source != ActualWeightSource::POST_DRIP ||
      gramsToDg(yieldG) != snapshot.goalWeightDg || !bullseyeMelodyConfig.enabled ||
      !soundAlertsEnabled() ||
      currentAlertOutputChannel() != AlertOutputChannel::BUZZER_ONLY || !localBuzzer.ready) {
    return;
  }
  (void)localBuzzer.requestBullseye();
  serialTraceCategoryf(LogLevel::INFO, DebugCategory::SHOT, "Bullseye: %.1fg settled on target",
               static_cast<double>(yieldG));
}

// The drip a shot left is known once it settled. Until then only accepted
// readings that still showed the cup at the end of the hold can tell.
bool dripIsKnown(const PendingShotFinalize &pending) {
  return pending.dripSettles > 0 ||
         (scaleAvailable() && pending.scaleConnectionGeneration == scaleConnectionGenerationNow() &&
          (std::isfinite(pending.tailSettledG)
               ? postStopTailIsFresh(pending)
               : currentWeightIsFresh() &&
                     currentWeightConnectionGeneration == pending.scaleConnectionGeneration));
}

// The only way a drip wait is stored and trains, whatever ended it.
// postDripG: its yield, NAN when only the weight at the stop is known.
// cancelReason: 0 the hold ran its course, 1 the cup left, 4 Relearn (never
// trains), else the next cycle.
void storePendingFinalize(PendingShotFinalize &snapshot, float postDripG, uint32_t cancelReason) {
  const bool postDrip = std::isfinite(postDripG);
  const bool valid = postDrip || snapshot.lastKnownWeightValid;
  const float weightG = postDrip ? postDripG : valid ? lastKnownYieldG(snapshot) : 0.0f;
  const ActualWeightSource source = postDrip ? ActualWeightSource::POST_DRIP
                                    : valid  ? ActualWeightSource::LAST_KNOWN
                                             : ActualWeightSource::NONE;
  // Keep the cutoff time and settled-yield annotation separate from observations.
  if (valid) {
    (void)settleShotCurveEndWeight(snapshot.curve, weightG);
    pendingFinalize.curve.ended = snapshot.curve.ended;
  }
  // Only a good shot trains: a bad cycle never moves the drip, the offset,
  // the learning speed or the quick start.
  const bool good = snapshot.logEligible && shotLogWeightEligible(weightG, valid);
  // The next cycle has begun: no celebration, and only a settle trains.
  if (good && cancelReason <= 1) playBullseyeIfOnTarget(snapshot, weightG, source);
  if (good && (cancelReason == 0 ||
               (postDrip && cancelReason != 4 && (cancelReason == 1 ? dripIsKnown(snapshot)
                                                                    : snapshot.dripSettles > 0)))) {
    snapshot.bbwLearningApplied = learnPendingBbw(snapshot, weightG, postDrip);
  } else if (good && snapshot.offsetAnalysis) {
    snapshot.dripLearnNote =
        cancelReason == 4 && snapshot.dripSettles > 0 ? DripLearnNote::RESTARTED
        : snapshot.scaleConnectionGeneration == scaleConnectionGenerationNow()
            ? DripLearnNote::CUT_SHORT : DripLearnNote::NOT_FRESH;
    addDebugEvent(DebugCategory::SHOT, DebugCode::DRIP_LEARN_SKIPPED,
                  static_cast<int32_t>(snapshot.dripLearnNote), INT32_MIN);
  }
  // Keep the internal completed-cycle snapshot for linked metadata.
  if (!pendingFinalizeIsRinse(snapshot) &&
      !brewEndIsAbandonedStart(snapshot.endReason)) {
    persistLastShotFromFinalize(snapshot, weightG, valid);
  }
  uint32_t shotLogId = 0;
  if ((good || snapshot.startedWithScale) && !pendingFinalizeIsRinse(snapshot))
    shotLogId = commitPendingShotLog(snapshot, weightG, valid, source);
  if (!good && shotLogId != 0) logBadShot(snapshot, weightG, valid, source);
  completeShotTrace(snapshot, shotLogId, source, weightG, valid);
  queueWebhookEnd(snapshot, weightG, valid);
}

// Closes the hold and returns what it left. One copy serves both ends: only
// the control task ends a hold, and never inside another.
PendingShotFinalize &takePendingFinalize() {
  static OPEN_BREW_BY_WEIGHT_PSRAM_BSS PendingShotFinalize snapshot;
  captureLateTareCompletion();
  snapshot = pendingFinalize;
  pendingFinalize.pending = false;
  outboundDripActive.store(false, std::memory_order_release);
  return snapshot;
}

void cancelPendingFinalize(const char *reason, uint32_t profileReason) {
  const ProfileControlObservation profile;
  if (!pendingFinalize.pending) {
    return;
  }
  PendingShotFinalize &snapshot = takePendingFinalize();
  scaleProfileNoteEvent(ScaleProfileEvent::FINALIZE_CANCELLED, millis(),
                        {.connectionGeneration = scaleConnectionGenerationNow(),
                         .arg1 = snapshot.cycleId, .arg2 = profileReason});
  serialTraceCategory(LogLevel::INFO, DebugCategory::SHOT, reason != nullptr
                                  ? reason
                                  : "Previous drip analysis cancelled");
  // A tail that filled its ring before the hold was cut short is the yield:
  // its readings predate whatever ended the hold.
  storePendingFinalize(snapshot,
                       std::isfinite(snapshot.tailSettledG) ? postStopYield(snapshot, NAN).weightG : NAN,
                       profileReason);
}

#include "OpenBrewByWeightBbwFinalize.inc"

// Drip delay is the minimum hold (0 finalizes at once). After it, each time the
// tail stops rising for the settle time the hold notes a settle (SETTLED) but
// stays open: the longer the cup stays, the truer its yield. Lifting the cup,
// the next cycle, the maximum wait or a scale silent for the settle time ends it.
DripHoldEnd dripHoldEnd(const PendingShotFinalize &pending) {
  const uint32_t heldMs = elapsedMs(pending.endedAtMs);
  if (heldMs < pending.dripDelayMs) return DripHoldEnd::WAITING;
  if (pending.dripDelayMs == 0) return DripHoldEnd::IMMEDIATE;
  if (heldMs >= pending.dripMaxWaitMs) return DripHoldEnd::MAX_WAIT;
  if (!pending.startedWithScale || !scaleAvailable() ||
      !currentWeightIsFresh(millis(), scaleConnectionGenerationNow(), pending.dripSettleMs))
    return DripHoldEnd::NO_READING;
  return postStopTailIsFresh(pending) &&
                 elapsedMs(pending.tailPlateauAtMs) >= pending.dripSettleMs &&
                 (pending.dripSettles == 0 || pending.dripSettleAtMs != pending.tailPlateauAtMs)
             ? DripHoldEnd::SETTLED
             : DripHoldEnd::WAITING;
}

void pendingShotFinalizeTask() {
  if (!pendingFinalize.pending) return;
  const DripHoldEnd holdEnd = dripHoldEnd(pendingFinalize);
  if (holdEnd == DripHoldEnd::SETTLED) {
    // A settled weight cut lets a momentary machine infer its stop, as before.
    if (brewWeightCutSettlesMachineOff(pendingFinalize.endReason)) machineNoteSettledWeightCutOff();
    pendingFinalize.dripSettleAtMs = pendingFinalize.tailPlateauAtMs;
    ++pendingFinalize.dripSettles;
    pendingFinalize.dripSettleG =
        fmaxf(pendingFinalize.dripSettleG,
              fminf(pendingFinalize.tailFloorG, postStopYield(pendingFinalize, NAN).weightG));
    // From here the ceiling forgets a press that was let go before the settle.
    pendingFinalize.tailSettledG =
        fminf(pendingFinalize.tailSettledG,
              fmaxf(pendingFinalize.tailFloorG, pendingFinalize.tailMedianG));
    addDebugEvent(DebugCategory::SHOT, DebugCode::DRIP_SETTLED,
                  weightToCentigrams(pendingFinalize.tailMedianG),
                  weightToCentigrams(pendingFinalize.dripSettleG));
  }
  if (holdEnd == DripHoldEnd::WAITING || holdEnd == DripHoldEnd::SETTLED) return;

  const ProfileControlObservation profile;
  PendingShotFinalize &snapshot = takePendingFinalize();

  const float finalWeightG =
      postStopYield(snapshot, currentWeight - snapshot.softwareZeroG).weightG;
  bool postDripWeightValid = false;
  // A settled tail is the yield even when the scale left during the hold.
  if ((std::isfinite(snapshot.tailSettledG) ||
       (scaleAvailable() && std::isfinite(currentWeight) &&
        currentWeightSequence != snapshot.endedWeightSequence &&
        tickAfter(currentWeightReceivedAtMs, snapshot.endedAtMs))) &&
      std::isfinite(finalWeightG) &&
      finalWeightG <= postStopCeilingG(snapshot, currentWeightReceivedAtMs) &&
      plausibleSettledBrewWeight(finalWeightG + snapshot.handAtStopG, snapshot.lastKnownWeightG,
                                 snapshot.lastKnownWeightValid)) {
    postDripWeightValid = snapshot.startedWithScale;
  }

  if (brewWeightCutSettlesMachineOff(snapshot.endReason)) {
    if (postDripWeightValid) {
      machineNoteSettledWeightCutOff();
    } else {
      machineCancelSettledWeightCutOff();
    }
  }

  const uint32_t heldMs = elapsedMs(snapshot.endedAtMs);
  const float yieldG = postDripWeightValid             ? finalWeightG
                       : snapshot.lastKnownWeightValid ? lastKnownYieldG(snapshot)
                                                       : NAN;
  scaleProfileNoteEvent(ScaleProfileEvent::DRIP_HOLD_END, millis(),
                        {.connectionGeneration = snapshot.scaleConnectionGeneration,
                         .weightG = yieldG, .arg1 = heldMs,
                         .arg2 = static_cast<uint32_t>(holdEnd)});
  char yieldText[16] = "no final weight";
  if (std::isfinite(yieldG))
    snprintf(yieldText, sizeof(yieldText), "%.1fg", static_cast<double>(yieldG));
  serialTraceCategoryf(LogLevel::INFO, DebugCategory::SHOT, "Drip wait ended after %.1f s (%s): %s",
               static_cast<double>(heldMs) / 1000.0,
               dripHoldEndName(static_cast<uint32_t>(holdEnd)), yieldText);
  storePendingFinalize(snapshot, postDripWeightValid ? finalWeightG : NAN, 0);
}


// ---------------------------------------------------------------------------
