// Control-owned post-shot learning; no actuation or direct flash writes.
// Leaves in snapshot.dripLearnNote what the shot did to the drip (its record
// keeps it); every skip names its reason in the Web UI log and the shot trace.
bool learnPendingBbw(PendingShotFinalize &snapshot, float finalWeightG,
                     bool postDripWeightValid) {
  // r learns from weight cuts only (target, raised or lowered segment),
  // never from channeling, scale loss, the wall or a manual stop, nor from a
  // cut without a valid rate (no q x tau lead, so the error is not drip).
  // A rinse never reaches the shot log.
  snapshot.dripLearnNote = DripLearnNote::NONE;
  if (pendingFinalizeIsRinse(snapshot)) return false;
  // A disturbance carries when it happened (ms since the circuit closed) in
  // place of the drip it would have needed, which it never measured.
  const auto skip = [&snapshot](DripLearnNote note, int32_t neededCg = INT32_MIN) {
    snapshot.dripLearnNote = note;
    addDebugEvent(DebugCategory::SHOT, DebugCode::DRIP_LEARN_SKIPPED,
                  static_cast<int32_t>(note), neededCg);
    return false;
  };
  if (!snapshot.offsetAnalysis)
    return !snapshot.automaticBrew ? skip(DripLearnNote::MANUAL_BREW)
         : snapshot.timerOnly      ? skip(DripLearnNote::TIMER_ONLY)
         : snapshot.calibrationLoss == DripLearnNote::NONE
             ? skip(DripLearnNote::WEIGHT_DISTURBED)
             : skip(snapshot.calibrationLoss, snapshot.calibrationLostMs);
  if (snapshot.channeling) return skip(DripLearnNote::CHANNELING);
  if (snapshot.rateAtStopX100 == 0) return skip(DripLearnNote::NO_FLOW_RATE);
  if (!corridor::weightCutReason(static_cast<uint8_t>(snapshot.endReason)))
    return skip(DripLearnNote::NOT_WEIGHT_CUT);
  if (!scaleAvailable() || !std::isfinite(finalWeightG) ||
      !std::isfinite(snapshot.weightOffsetG) ||
      currentWeightSequence == snapshot.endedWeightSequence ||
      !tickAfter(currentWeightReceivedAtMs, snapshot.endedAtMs))
    return skip(DripLearnNote::NO_FINAL_WEIGHT);
  if (finalWeightG < 1.0f) return skip(DripLearnNote::FINAL_TOO_LOW);

  // Observation = offsetUsed + (final - f(t_cut)): the cut line at the stop.
  const float cutLineG = static_cast<float>(pendingCutLineDg(snapshot)) / 10.0f;
  const float observation = snapshot.weightOffsetG + (finalWeightG - cutLineG);
  const int32_t neededCg = lroundf(observation * 100.0f);
  serialTraceCategoryf(LogLevel::INFO, DebugCategory::SHOT,
               "Final weight: %.2fg; cut line: %.2fg; cycle offset: %.2fg",
               static_cast<double>(finalWeightG), static_cast<double>(cutLineG),
               static_cast<double>(snapshot.weightOffsetG));

  // A tail that settled is the yield even when the cup left before the hold
  // ended: the live reading may be refused or stale by then.
  float updatedOffset = 0.0f;
  const bool acceptedFresh = postDripWeightValid && snapshot.scaleBaselineReady &&
      shotLogBbwEligible(snapshot.startedWithScale, snapshot.timerOnly,
                         snapshot.automaticBrew) &&
      (snapshot.dripSettles > 0 ||
       (std::isfinite(snapshot.tailSettledG)
            ? postStopTailIsFresh(snapshot)
            : currentWeightIsFresh() &&
                  currentWeightConnectionGeneration == snapshot.scaleConnectionGeneration)) &&
      snapshot.scaleConnectionGeneration == scaleConnectionGenerationNow();
  if (!bbwEwma::learn(snapshot.weightOffsetG, observation, snapshot.bbwAlpha,
                      acceptedFresh, updatedOffset))
    return skip(acceptedFresh ? DripLearnNote::OUT_OF_RANGE : DripLearnNote::NOT_FRESH,
                neededCg);

  ShotPreset *preset = mutableShotPreset(
      presetBank, snapshot.activePresetId != 0 ? snapshot.activePresetId
                                               : presetBank.activeId);
  if (preset == nullptr) return skip(DripLearnNote::PRESET_GONE, neededCg);
  if (snapshot.bbwAlgorithm !=
          static_cast<uint8_t>(BbwAlgorithm::LINEAR_EWMA) ||
      snapshot.bbwProfileVersion != bbwAlgorithmVersion(snapshot.bbwAlgorithm))
    return skip(DripLearnNote::OTHER_ALGORITHM, neededCg);
  auto &learning = bbwLearningBank.forPreset(preset->id, presetBank);
  if (snapshot.bbwLearningGeneration != learning.generation)
    return skip(DripLearnNote::RESTARTED, neededCg);
  // Physics gate (design review 2026-10-29): flow that kept running or a
  // scale event is never drip. It also clears a pending outlier: a step is
  // confirmed by statistics on physically possible observations only.
  if (!bbwEwma::physicsPlausibleDrip(observation, snapshot.rateAtStopX100)) {
    if (std::exchange(learning.pendingOutlier, false)) stageBbwLearning();
    return skip(DripLearnNote::IMPOSSIBLE, neededCg);
  }
  // Quick start: each of its three shots stopped at the target sets the drip
  // at once. The outlier gate stays out until it ends, so none of the three is
  // held; a raised or lowered cut trains the correction but never counts there.
  // Only good shots reach here, so the chart markers line up.
  if (quickStartDue(bbwQuickStart, presetBank, *preset, learning.evidence.count)) {
    armBbwQuickStart(*preset, false);
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::SHOT,
                         "Quick start: first learning shot of \"%s\"", preset->name);
  }
  const QuickStartEntry *quick = quickStartEntry(bbwQuickStart, presetBank, preset->id, false);
  const bool quickArmed =
      quick != nullptr && quick->state == static_cast<uint8_t>(QuickStartState::ARMED);
  bool stepConfirmed = false;
  if (!quickArmed && bbwEwma::hampelOutlier(learning.evidence, observation)) {
    if (learning.pendingOutlier &&
        fabsf(observation - static_cast<float>(learning.pendingCg) / 100.0f) <=
            bbwEwma::DRIP_STEP_AGREE_G) {
      // Two shots agree far from the history: a real change, not noise. Jump
      // to their mean and restart the evidence for the new regime.
      updatedOffset = bbwEwma::clampOffset(
          (observation + static_cast<float>(learning.pendingCg) / 100.0f) * 0.5f);
      bbwLearningBank.invalidate(preset->id, presetBank);
      stepConfirmed = true;
      serialTraceCategoryf(LogLevel::INFO, DebugCategory::SHOT,
                   "Drip step: two shots agree on %.2fg; evidence restarted",
                   static_cast<double>(updatedOffset));
    } else {
      learning.pendingOutlier = true;
      learning.pendingCg = static_cast<int16_t>(neededCg);
      stageBbwLearning();
      return skip(DripLearnNote::OUTLIER, neededCg);
    }
  } else {
    learning.pendingOutlier = false;
  }
  int16_t jumpCg = 0;
  int learnedStep = stepConfirmed ? DRIP_LEARNED_STEP : 0;
  if (quickArmed && snapshot.endReason != EndReason::SCALE_THRESHOLD) {
    snapshot.dripLearnNote = DripLearnNote::TARGET_ONLY;
  } else if (observeQuickStart(bbwQuickStart, presetBank, preset->id,
                               {static_cast<int16_t>(neededCg), shotStatisticsEpochNow()},
                               jumpCg)) {
    updatedOffset = static_cast<float>(jumpCg) / 100.0f;
    learnedStep = quick->count;
    if (quick->count == QUICK_START_SHOTS)
      serialTraceCategoryf(LogLevel::INFO, DebugCategory::SHOT,
                           quick->state == static_cast<uint8_t>(QuickStartState::APPLIED)
                               ? "Quick start: three shots agree; drip correction %.2f g"
                               : "Quick start: shots disagree; drip correction %.2f g",
                           static_cast<double>(updatedOffset));
    stageBbwQuickStart();
  }
  preset->bbwEwmaOffsetG = updatedOffset;
  const uint8_t nextAlpha =
      stepConfirmed ? preset->bbwEwmaAlpha
                    : learning.evidence.observe(observation,
                                                snapshot.weightOffsetG,
                                                snapshot.bbwAlpha);
  if (nextAlpha != preset->bbwEwmaAlpha) preset->bbwAlphaLearned = 1;
  preset->bbwEwmaAlpha = nextAlpha;
  learning.generation = bbwLearningBank.newGeneration();
  stageBbwLearning();
  RuntimeConfig candidate = runtimeConfig;
  applyShotPresetToConfig(activeShotPreset(presetBank), candidate);
  ++candidate.revision;
  if (candidate.revision == 0) {
    candidate.revision = 1;
  }
  commitLiveRuntimeConfig(candidate, RUNTIME_PERSIST_REASON_OFFSET);
  addDebugEvent(DebugCategory::SHOT, DebugCode::DRIP_LEARNED, weightToCentigrams(updatedOffset),
                packDripLearned(nextAlpha, learnedStep));
  return true;
}

// Control side: hand the quick start record to the settings_persist worker.
void stageBbwQuickStart() {
  bbwQuickStartMux.lock();
  bbwQuickStartStaged = bbwQuickStart;
  bbwQuickStartPersistPending = true;
  bbwQuickStartMux.unlock();
}

// Control side: hand a copy of the learning memory to the settings_persist worker.
void stageBbwLearning() {
  bbwLearningMux.lock();
  snapshotBbwLearning(bbwLearningStaged, bbwLearningBank, presetBank);
  bbwLearningPersistPending = true;
  bbwLearningMux.unlock();
}
