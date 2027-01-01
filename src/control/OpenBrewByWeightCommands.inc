void rejectWebCommand(const WebCommand &command) {
  addDebugEvent(DebugCategory::WEB, DebugCode::WEB_COMMAND_REJECTED,
                static_cast<int32_t>(command.type));
  reportControlCommandResult(command, CommandResultState::FAILED);
}
void persistBleScanIntensity(BleScanIntensity intensity);
void persistBleScanEnabled(bool enabled);
void persistAutoScaleRecord(bool enabled);

// Compatibility mode blocks commands that actuate the machine or execute
// disabled functionality (brew intelligence, scale, alerts). Persistence,
// network, restart, OTA, and factory-reset commands keep flowing so the
// reduced surface stays manageable.
bool webCommandBlockedInCompatibilityMode(WebCommandType type) {
  switch (type) {
    case WebCommandType::STOP:
    case WebCommandType::STOP_HEARTBEAT:
    case WebCommandType::FORCE_SWITCH_PULSE:
    case WebCommandType::STATE_OVERRIDE_OFF:
    case WebCommandType::STATE_OVERRIDE_ON:
    case WebCommandType::CLEANING_START:
    case WebCommandType::CLEANING_RINSE:
    case WebCommandType::CLEANING_CONFIRM:
    case WebCommandType::CLEANING_STOP:
    case WebCommandType::BLE_SCAN_INTENSITY:
    case WebCommandType::RESET_WEIGHT_OFFSET:
    case WebCommandType::RESET_AUTO_TO_MANUAL_GUARD_SAMPLES:
    case WebCommandType::BUZZER_TEST:
    case WebCommandType::SCALE_DEBUG:
      return true;
    default:
      // Remote web start/off and web rinse belong to the same actuation
      // family; compared here so the remote-control guards in the main
      // switch below stay the first `case WebCommandType::REMOTE_*` text.
      return type == WebCommandType::REMOTE_ON ||
             type == WebCommandType::REMOTE_OFF ||
             type == WebCommandType::RINSE;
  }
}

// A preset's statistics epoch: the next shot-log record id (plan §4.8).
uint32_t shotStatisticsEpochNow() {
  TaskLockGuard lock(shotStoreMutex);
  return shotLog.nextRecordId();
}

// Relearn: the statistics start at the next shot. One still dripping is stored
// first, so it counts for the old coffee, and it teaches nothing.
void startNewCoffee(ShotPreset &preset) {
  if (pendingFinalize.activePresetId == preset.id)
    cancelPendingFinalize("Drip wait ended: Relearn was used", 4);
  preset.learningEpoch = shotStatisticsEpochNow();
}

// Quick starts the preset from its current drip; a drip the owner set marks
// the shot history from the next record on.
void armBbwQuickStart(const ShotPreset &preset, bool userSet) {
  armQuickStart(bbwQuickStart, presetBank, preset.id,
                {preset.bbwEwmaOffsetG, userSet ? shotStatisticsEpochNow() : 0});
  stageBbwQuickStart();
}

// A recipe change keeps the statistics epoch: arrival statistics count only
// shots judged against the current window and target (plan §4.8), and the
// first drop depends on neither. It restarts the drip evidence unless only
// the starting drip, learning speed, dose, grind hints or ratio link moved.
void invalidateBbwEvidenceOnRecipeChange(ShotPreset previous, const ShotPreset &next) {
  previous.weightOffsetBaselineG = next.weightOffsetBaselineG;
  previous.bbwAlphaBaseline = next.bbwAlphaBaseline;
  previous.doseDg = next.doseDg;
  previous.grindHintsEnabled = next.grindHintsEnabled;
  previous.ratioLinked = next.ratioLinked;
  if (previous != next)
    bbwLearningBank.invalidate(next.id, presetBank);
}

// The Web UI log names every drip change the owner makes and how it came,
// within one log line (127 bytes with the longest preset name).
void logDripChange(const char *change, const ShotPreset &preset, bool quickStart,
                   const WebCommand &command) {
  serialTraceCategoryf(LogLevel::INFO, DebugCategory::CONFIG,
                       "%s for \"%s\": drip %.2f g, speed %.2f%s (%s)", change, preset.name,
                       static_cast<double>(preset.bbwEwmaOffsetG), preset.bbwEwmaAlpha / 100.0,
                       quickStart ? ", quick start armed" : "",
                       command.viaCompanion ? "companion" : "Web UI");
}

// Commits a session-only Quick Settings change: live and announced, never saved.
void commitSessionQuickSettings(RuntimeConfig candidate) {
  candidate.revision = runtimeConfig.revision == UINT32_MAX ? 1 : runtimeConfig.revision + 1;
  commitLiveRuntimeConfig(candidate, 0);
  queueWebhookQuickSettingsChanged();
}

// Drops every session override and restores the saved values.
void revertSessionQuickSettings() {
  if (sessionQuickSettings.mask == 0) return;
  const RuntimeConfig saved = overlaySessionQuickSettings(sessionQuickSettings, runtimeConfig, true);
  sessionQuickSettings.mask = 0;
  commitSessionQuickSettings(saved);
}

// Runs the Duration revert here so it happens with no Web UI open. A due
// revert waits until no cycle is active and the relay is open.
void serviceQuickSettingsRevert() {
  if (!session.active && !relayCircuitClosed() && quickRevertDue(sessionQuickSettings, millis()))
    revertSessionQuickSettings();
}

void processWebCommand(const WebCommand &command) {
  if (firmwareCompatibilityMode() &&
      webCommandBlockedInCompatibilityMode(command.type)) {
    rejectWebCommand(command);
    return;
  }
  switch (command.type) {
    case WebCommandType::STOP:
    case WebCommandType::STOP_HEARTBEAT:
    case WebCommandType::REMOTE_OFF:
      if (!machineIsRunning() ||
          (command.type == WebCommandType::REMOTE_OFF &&
           (!session.active || session.source != ControlSource::WEB))) {
        rejectWebCommand(command);
        return;
      }
      machineNoteFirmwareStop();
      addDebugEvent(DebugCategory::WEB,
                    command.type == WebCommandType::REMOTE_OFF
                        ? DebugCode::WEB_REMOTE_OFF
                        : DebugCode::WEB_STOP,
                    static_cast<int32_t>(command.type),
                    static_cast<int32_t>(session.id));
      if (!session.active) {
        const bool applied = machineRequestWebStop();
        reportControlCommandResult(
            command, applied ? CommandResultState::APPLIED
                             : CommandResultState::FAILED);
        return;
      }
      {
        const bool applied = finalizeCycle(
          command.type == WebCommandType::STOP_HEARTBEAT
              ? EndReason::WEB_HEARTBEAT_TIMEOUT
              : EndReason::WEB_STOP,
          nextStateForUserHold(machineLastIntention()), true);
        reportControlCommandResult(
            command, applied ? CommandResultState::APPLIED
                             : CommandResultState::FAILED);
      }
      return;

    case WebCommandType::FORCE_SWITCH_PULSE:
      if (!REMOTE_MACHINE_CONTROL_ENABLED || OPEN_BREW_BY_WEIGHT_MACHINE_TYPE == 0) {
        rejectWebCommand(command);
        return;
      }
      if (machineRequestForcedPulse()) {
        addDebugEvent(DebugCategory::WEB, DebugCode::WEB_COMMAND_ACCEPTED,
                      static_cast<int32_t>(command.type));
        reportControlCommandResult(command, CommandResultState::APPLIED);
      } else {
        rejectWebCommand(command);
      }
      return;

    case WebCommandType::STATE_OVERRIDE_OFF:
      machineOverrideInferredOff();
      if (session.active) {
        finalizeCycle(EndReason::WEB_STOP,
                      nextStateForUserHold(machineLastIntention()));
      }
      addDebugEvent(DebugCategory::WEB, DebugCode::WEB_COMMAND_ACCEPTED,
                    static_cast<int32_t>(command.type));
      reportControlCommandResult(command, CommandResultState::APPLIED);
      return;

    case WebCommandType::CLEANING_START:
    case WebCommandType::CLEANING_RINSE:
    case WebCommandType::CLEANING_CONFIRM:
    case WebCommandType::CLEANING_STOP:
      if (!applyCleaningCommand(command.type)) {
        rejectWebCommand(command);
        return;
      }
      addDebugEvent(DebugCategory::WEB, DebugCode::WEB_COMMAND_ACCEPTED,
                    static_cast<int32_t>(command.type));
      reportControlCommandResult(command, CommandResultState::APPLIED);
      return;

    case WebCommandType::STATE_OVERRIDE_ON:
      if (!machineOverrideInferredOn()) {
        rejectWebCommand(command);
        return;
      }
      addDebugEvent(DebugCategory::WEB, DebugCode::WEB_COMMAND_ACCEPTED,
                    static_cast<int32_t>(command.type));
      reportControlCommandResult(command, CommandResultState::APPLIED);
      return;

    case WebCommandType::REMOTE_ON:
      if (!REMOTE_MACHINE_CONTROL_ENABLED || machineOwnRinseRunning() ||
          !webCommandAllowsUnsafeConfiguration(command)) {
        rejectWebCommand(command);
        return;
      }
      virtualHoldOn = true;
      beginCycle(ControlSource::WEB);
      if (!session.active) {
        virtualHoldOn = false;
        reportControlCommandResult(command, CommandResultState::FAILED);
        return;
      }
      addDebugEvent(DebugCategory::WEB, DebugCode::WEB_REMOTE_ON,
                    static_cast<int32_t>(command.type));
      reportControlCommandResult(command, CommandResultState::APPLIED);
      return;

    case WebCommandType::RINSE:
      if (!machineSupportsRinse() || !REMOTE_MACHINE_CONTROL_ENABLED ||
          machineOwnRinseRunning() || !webCommandAllowsUnsafeConfiguration(command)) {
        rejectWebCommand(command);
        return;
      }
      beginWebRinse();
      if (!session.active) {
        reportControlCommandResult(command, CommandResultState::FAILED);
        return;
      }
      addDebugEvent(DebugCategory::WEB, DebugCode::WEB_RINSE,
                    static_cast<int32_t>(command.type));
      reportControlCommandResult(command, CommandResultState::APPLIED);
      return;

    case WebCommandType::APPLY_CONFIG: {
      if (!persistentConfigurationMutationAllowed(command)) {
        rejectWebCommand(command);
        return;
      }
      if (command.config.revision != runtimeConfig.revision ||
          command.config.timezoneAutomatic > 1 ||
          (command.preferredScaleSpecified &&
           !validPreferredScaleMac(command.preferredScaleMac)) ||
          (command.config.timezoneSource == 3 &&
           durableTimezoneSaved().load()) ||
          (command.config.timezoneSource == 4 &&
           !runtimeConfig.timezoneAutomatic) ||
          strnlen(command.config.timezoneId, TIMEZONE_ID_CAPACITY) >=
              TIMEZONE_ID_CAPACITY ||
          (strncmp(command.config.timezoneId, runtimeConfig.timezoneId,
                   TIMEZONE_ID_CAPACITY) != 0 &&
           findTimeZone(command.config.timezoneId) == nullptr)) {
        rejectWebCommand(command);
        return;
      }
      RecipeSnapshot quickBefore;
      quickBefore.presets = presetBank;
      quickBefore.runtime = runtimeConfig;
      BullseyeMelodyConfig stagedBullseye = {};
      if (command.bullseyeConfigSpecified &&
          (!takeStagedBullseyeConfig(command.bullseyeStageRequestId,
                                     stagedBullseye) ||
           !validBullseyeMelodyConfig(stagedBullseye))) {
        rejectWebCommand(command);
        return;
      }
      // Machine/workflow fields only. Recipe authority stays on the active preset.
      // A default preset that no longer resolves cannot be saved: the fallback
      // is "keep the last preset", same as the boot repair for stale ids.
      if (command.config.defaultPresetId != 0 &&
          findShotPreset(presetBank, command.config.defaultPresetId) == nullptr) {
        rejectWebCommand(command);
        return;
      }
      RuntimeConfig candidate = runtimeConfig;
      candidate.autoTare = command.config.autoTare;
      candidate.autoTareOutsideBrew = command.config.autoTareOutsideBrew;
      candidate.postTareBaselineGraceMs = command.config.postTareBaselineGraceMs;
      candidate.canTareStartTimer = command.config.canTareStartTimer;
      candidate.scaleTimerStopExtraDelayMs =
          command.config.scaleTimerStopExtraDelayMs;
      candidate.dripDelayMs = command.config.dripDelayMs;
      candidate.dripSettleMs = command.config.dripSettleMs;
      candidate.dripMaxWaitMs = command.config.dripMaxWaitMs;
      candidate.soundAlertsMuted = command.config.soundAlertsMuted;
      candidate.firstDropBeep = command.config.firstDropBeep;
      copyDeviceProtectionFromConfig(command.config, candidate);
      machineApplyWorkflowConfig(candidate, command.config);
      candidate.rinseDurationMs = command.config.rinseDurationMs;
      candidate.rinseEnabled = command.config.rinseEnabled;
      candidate.rinseDoubleFlickStandby = command.config.rinseDoubleFlickStandby;
      candidate.rinseByMachine = command.config.rinseByMachine;
      candidate.buzzerScaleLostBeep = command.config.buzzerScaleLostBeep;
      candidate.buzzerAutoToManualGuardEndBeep =
          command.config.buzzerAutoToManualGuardEndBeep;
      candidate.buzzerManualNoScaleBeep = command.config.buzzerManualNoScaleBeep;
      candidate.buzzerBackflushReadyBeep = command.config.buzzerBackflushReadyBeep;
      candidate.buzzerScaleConnectedBeep =
          command.config.buzzerScaleConnectedBeep;
      candidate.buzzerScaleConnectedStockTone =
          command.config.buzzerScaleConnectedStockTone;
      candidate.buzzerScaleLostStockTone = command.config.buzzerScaleLostStockTone;
      candidate.scaleConnectedLed = command.config.scaleConnectedLed;
      candidate.buzzerExtendedPulseRate = command.config.buzzerExtendedPulseRate;
      candidate.buzzerSlowExtendedPulseRate =
          command.config.buzzerSlowExtendedPulseRate;
      candidate.alertOutputChannel = command.config.alertOutputChannel;
      candidate.bookooVolume = command.config.bookooVolume;
      candidate.bookooKeepAwakeWhileMachineOn =
          command.config.bookooKeepAwakeWhileMachineOn;
      candidate.manageScaleMode = command.config.manageScaleMode;
      candidate.autoRetare = command.config.autoRetare;
      candidate.retareWindowMs = command.config.retareWindowMs;
      candidate.minimumCupWeightG = command.config.minimumCupWeightG;
      candidate.cupRemovedWeightG = command.config.cupRemovedWeightG;
      candidate.retareStabilitySamples = command.config.retareStabilitySamples;
      candidate.retareStabilityToleranceG =
          command.config.retareStabilityToleranceG;
      candidate.retareStabilityMaxGapMs = command.config.retareStabilityMaxGapMs;
      candidate.retareStabilityMinDurationMs =
          command.config.retareStabilityMinDurationMs;
      memcpy(candidate.timezoneId, command.config.timezoneId,
             sizeof(candidate.timezoneId));
      candidate.timezoneAutomatic = command.config.timezoneAutomatic;
      candidate.timezoneSource = command.config.timezoneSource;
      if (candidate.timezoneSource == 3 &&
          candidate.firstTimezoneAutoClockQuality == 0) {
        candidate.firstTimezoneAutoClockQuality = 1;
#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
        candidate.firstTimezoneAutoUptimeUs =
            static_cast<uint64_t>(esp_timer_get_time());
#else
        candidate.firstTimezoneAutoUptimeUs =
            static_cast<uint64_t>(millis()) * 1000U;
#endif
        candidate.firstTimezoneAutoBootId = currentBootId();
        candidate.firstTimezoneAutoUtcSec = g_wallClock.nowUtcSec(millis());
        if (candidate.firstTimezoneAutoUtcSec != 0) {
          candidate.firstTimezoneAutoClockQuality = 2;
        }
      }
      if (candidate.timezoneSource >= 3) candidate.timezoneSource = 1;
      candidate.ntpSyncEnabled = command.config.ntpSyncEnabled;
      candidate.ntpServerPreset = command.config.ntpServerPreset;
      memcpy(candidate.ntpServerCustom, command.config.ntpServerCustom,
             sizeof(candidate.ntpServerCustom));
      candidate.scheduledRestartEnabled = command.config.scheduledRestartEnabled;
      candidate.scheduledRestartMinuteOfDay =
          command.config.scheduledRestartMinuteOfDay;
      if (candidate.scaleMacCacheMode != command.config.scaleMacCacheMode) {
        serialTraceCategoryf(LogLevel::INFO, DebugCategory::SCALE,
                             "Scale preference: %s",
                             scaleMacCacheModeId(command.config.scaleMacCacheMode));
      }
      candidate.scaleMacCacheMode = command.config.scaleMacCacheMode;
      candidate.noScaleBbwMode = command.config.noScaleBbwMode;
      candidate.lastShotCooldownMs = command.config.lastShotCooldownMs;
      candidate.serialLogLevel = command.config.serialLogLevel;
      candidate.ringRetainLogLevel = command.config.ringRetainLogLevel;
      candidate.showDiagnosticPage = command.config.showDiagnosticPage;
      candidate.machinePowerControlEnabled = command.config.machinePowerControlEnabled;
      candidate.idlePowerSavingEnabled = command.config.idlePowerSavingEnabled;
      candidate.performanceBoostEnabled = command.config.performanceBoostEnabled;
      candidate.heroCardMode = command.config.heroCardMode;
      candidate.defaultPresetId = command.config.defaultPresetId;
      if (candidate.beanconquerorEndpoint != command.config.beanconquerorEndpoint) {
        serialTraceCategoryf(LogLevel::INFO, DebugCategory::CONFIG,
                             "Beanconqueror address: %s",
                             beanconquerorEndpointId(command.config.beanconquerorEndpoint));
      }
      candidate.beanconquerorEndpoint = command.config.beanconquerorEndpoint;
      if (candidate.integrationBeanconqueror != command.config.integrationBeanconqueror ||
          candidate.integrationMahlkonig != command.config.integrationMahlkonig) {
        serialTraceCategoryf(LogLevel::INFO, DebugCategory::CONFIG,
                             "Integrations: Beanconqueror %s, Mahlkönig %s",
                             command.config.integrationBeanconqueror ? "on" : "off",
                             command.config.integrationMahlkonig ? "on" : "off");
      }
      candidate.integrationBeanconqueror = command.config.integrationBeanconqueror;
      candidate.integrationMahlkonig = command.config.integrationMahlkonig;
      candidate.cleaningReminderEnabled = command.config.cleaningReminderEnabled;
      candidate.updateCheckEnabled = command.config.updateCheckEnabled;
      candidate.updateBetaEnabled = command.config.updateCheckEnabled && command.config.updateBetaEnabled;
      if (candidate.mahlkonigModel != command.config.mahlkonigModel) {
        serialTraceCategoryf(LogLevel::INFO, DebugCategory::CONFIG, "Mahlkönig grinder: %s",
                             gbsModelId(command.config.mahlkonigModel));
      }
      candidate.mahlkonigModel = command.config.mahlkonigModel;
      candidate.mahlkonigPushCadenceS = gbsCadenceS(command.config.mahlkonigPushCadenceS);
#if defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
      // Host APPLY_CONFIG still carries brew fields; update the active recipe.
      {
        ensureShotPresetBank(presetBank, candidate.retareWindowMs,
                             candidate.autoRetare);
        ShotPreset &preset = mutableActiveShotPreset(presetBank);
        copyUserRecipeFromConfig(command.config, preset);
      }
#endif
      RuntimeConfig composed = composeEffectiveConfig(candidate, presetBank);
      const ConfigValidationError invalid = validateRuntimeConfig(composed);
      if (invalid != ConfigValidationError::NONE) {
        addDebugEvent(DebugCategory::CONFIG, DebugCode::CONFIG_REJECTED,
                      static_cast<int32_t>(invalid));
        rejectWebCommand(command);
        return;
      }
      composed.revision = runtimeConfig.revision == UINT32_MAX ? 1 : runtimeConfig.revision + 1;
      ensureShotPresetBank(presetBank, composed.retareWindowMs,
                           composed.autoRetare);
      if (candidate.dripDelayMs != runtimeConfig.dripDelayMs ||
          candidate.dripSettleMs != runtimeConfig.dripSettleMs ||
          candidate.dripMaxWaitMs != runtimeConfig.dripMaxWaitMs ||
          candidate.autoTare != runtimeConfig.autoTare ||
          candidate.autoRetare != runtimeConfig.autoRetare ||
          candidate.retareWindowMs != runtimeConfig.retareWindowMs ||
          candidate.postTareBaselineGraceMs != runtimeConfig.postTareBaselineGraceMs) {
        for (uint8_t i = 0; i < presetBank.count; ++i)
          bbwLearningBank.invalidate(presetBank.presets[i].id, presetBank);
        stageBbwLearning();
      }
      commitLiveRuntimeConfig(composed, RUNTIME_PERSIST_REASON_USER, &command.config);
      if (command.preferredScaleSpecified) {
        selectPreferredScale(command.preferredScaleMac, nullptr);
        servicePreferredScaleMacPersistence();
      }
      RecipeSnapshot quickAfter;
      quickAfter.presets = presetBank;
      quickAfter.runtime = runtimeConfig;
      quickSettingsPersistPending |= !quickSettingsEqual(
          quickSettingsSnapshot(quickBefore), quickSettingsSnapshot(quickAfter));
      if (command.bullseyeConfigSpecified) {
        commitLiveBullseyeConfig(stagedBullseye);
      }
      reportControlCommandResult(command, CommandResultState::APPLIED);
      return;
    }

    case WebCommandType::QUICK_SETTING: {
      // Home Quick Settings are session-only overrides: applied live, never
      // written to flash or the preset (see SessionQuickSettings).
      if (pendingPresetPersistence.revision != 0 ||
          !persistentConfigurationMutationAllowed(command) ||
          command.config.revision != runtimeConfig.revision) {
        rejectWebCommand(command);
        return;
      }
      const uint8_t action = command.presetAction;
      if (action == QUICK_REVERT_NOW_ACTION) {
        revertSessionQuickSettings();
      } else if (action == QUICK_REVERT_POLICY_ACTION &&
                 command.presetId < QUICK_REVERT_POLICY_COUNT) {
        sessionQuickSettings.revertPolicy = static_cast<QuickRevertPolicy>(command.presetId);
        sessionQuickSettings.changedAtMs = millis();
        sessionQuickSettings.shotEnded = false;
      } else if (action == 0 || action >= (1U << QUICK_SETTING_FIELD_COUNT)) {
        rejectWebCommand(command);
        return;
      } else {
        // `action` is the patch's field mask and command.config holds its
        // values: the patch goes live as one change (one revision, webhook and
        // revert-timer restart) or, if invalid, not at all.
        RuntimeConfig candidate = runtimeConfig;
        SessionQuickSettings quick = sessionQuickSettings;
        bool changed = false;
        for (uint8_t index = 0; index < QUICK_SETTING_FIELD_COUNT; ++index) {
          const auto field = static_cast<QuickSettingField>(index);
          const uint8_t value = quickSettingValue(command.config, field);
          if ((action & (1U << index)) == 0 || quickSettingValue(candidate, field) == value)
            continue;
          setSessionQuickSetting(quick, presetBank.activeId, candidate, field, value);
          changed = true;
        }
        if (changed && validateRuntimeConfig(candidate) != ConfigValidationError::NONE) {
          rejectWebCommand(command);
          return;
        }
        if (changed) {
          quick.changedAtMs = millis();
          quick.shotEnded = false;
          sessionQuickSettings = quick;
          commitSessionQuickSettings(candidate);
        }
      }
      // Nothing to save: the change is complete once it is live.
      reportControlCommandResult(command, CommandResultState::PERSISTED);
      return;
    }

    case WebCommandType::RESET_WEIGHT_OFFSET: {
      if (!persistentConfigurationMutationAllowed(command) ||
          (command.bbwResetRevisionSpecified &&
           command.config.revision != runtimeConfig.revision)) {
        rejectWebCommand(command);
        return;
      }
      // Every variant restarts the learning evidence, so earlier shots no
      // longer anchor the outlier filter. Set drip and the plain reset
      // (re)start the drip and quick start from it; Set learning speed alone
      // keeps the drip; quick start alone keeps the drip, its starting value
      // and the speed.
      ShotPreset &preset = mutableActiveShotPreset(presetBank);
      bbwLearningBank.invalidate(preset.id, presetBank);
      if (command.bbwQuickStart) {
        armBbwQuickStart(preset, true);
        logDripChange("Quick start", preset, true, command);
        stageBbwLearning();
        reportControlCommandResult(command, CommandResultState::APPLIED);
        return;
      }
      if (command.bbwSetDrip)
        preset.weightOffsetBaselineG = command.config.weightOffsetBaselineG;
      if (command.bbwSetDrip || command.bbwAlphaBaseline == 0) {
        preset.bbwEwmaOffsetG = preset.weightOffsetBaselineG;
        armBbwQuickStart(preset, true);
      }
      if (command.bbwAlphaBaseline != 0)
        preset.bbwAlphaBaseline = command.bbwAlphaBaseline;
      if (command.bbwFullReset || command.bbwAlphaBaseline != 0) {
        preset.bbwEwmaAlpha = preset.bbwAlphaBaseline;
        preset.bbwAlphaLearned = 0;
      }
      logDripChange(command.bbwSetDrip                ? "Drip correction set"
                    : command.bbwAlphaBaseline != 0 ? "Learning speed set"
                                                    : "Drip learning reset",
                    preset, command.bbwSetDrip || command.bbwAlphaBaseline == 0, command);
      stageBbwLearning();  // after the drip it saves alongside
      RuntimeConfig candidate = runtimeConfig;
      applyShotPresetToConfig(preset, candidate);
      ++candidate.revision;
      if (candidate.revision == 0) {
        candidate.revision = 1;
      }
      commitLiveRuntimeConfig(candidate, RUNTIME_PERSIST_REASON_USER);
      reportControlCommandResult(command, CommandResultState::APPLIED);
      return;
    }

    case WebCommandType::RESET_AUTO_TO_MANUAL_GUARD_SAMPLES: {
      // Alias of "I changed beans or grind" for the active preset.
      if (!persistentConfigurationMutationAllowed(command)) {
        rejectWebCommand(command);
        return;
      }
      startNewCoffee(mutableActiveShotPreset(presetBank));
      RuntimeConfig candidate = runtimeConfig;
      applyShotPresetToConfig(activeShotPreset(presetBank), candidate);
      ++candidate.revision;
      if (candidate.revision == 0) {
        candidate.revision = 1;
      }
      addDebugEvent(DebugCategory::CONFIG,
                    DebugCode::AUTO_TO_MANUAL_GUARD_SAMPLES_RESET);
      commitLiveRuntimeConfig(candidate, RUNTIME_PERSIST_REASON_USER);
      reportControlCommandResult(command, CommandResultState::APPLIED);
      return;
    }

    case WebCommandType::PRESET_OP: {
      // One preset mutation at a time, whatever enqueued it: a revision of 0
      // means no mutation is waiting for its persist (requestId may be 0 for
      // an event such as the scale-connect default).
      if (pendingPresetPersistence.revision != 0) {
        rejectWebCommand(command);
        return;
      }
      if (!persistentConfigurationMutationAllowed(command)) {
        rejectWebCommand(command);
        return;
      }
      RecipeSnapshot quickBefore;
      quickBefore.presets = presetBank;
      quickBefore.runtime = runtimeConfig;
      bool ok = false;
      uint8_t newId = 0;
      const PresetAction action = static_cast<PresetAction>(command.presetAction);
      switch (action) {
        case PresetAction::APPLY:
          ok = setActiveShotPreset(presetBank, command.presetId);
          break;
        case PresetAction::SAVE: {
          ShotPreset *preset = mutableShotPreset(presetBank, command.presetId);
          if (preset == nullptr) {
            ok = false;
            break;
          }
          ShotPreset candidateRecipe = *preset;
          copyUserRecipeFromConfig(command.config, candidateRecipe,
                                   command.presetRecipeFields);
          if (command.laMarzoccoBrewTargetSpecified)
            candidateRecipe.laMarzoccoBrewTargetDeciC =
                command.laMarzoccoBrewTargetDeciC;
          if (command.laMarzoccoSteamEnabled >= 0)
            candidateRecipe.laMarzoccoSteamEnabled = command.laMarzoccoSteamEnabled != 0;
          if (command.laMarzoccoSteamLevel != 0)
            candidateRecipe.laMarzoccoSteamLevel = command.laMarzoccoSteamLevel;
          if (!command.bbwBaselineSpecified)
            candidateRecipe.weightOffsetBaselineG = preset->weightOffsetBaselineG;
          if (command.bbwAlphaBaseline != 0)
            candidateRecipe.bbwAlphaBaseline = command.bbwAlphaBaseline;
          if (command.presetDoseDg != 0) candidateRecipe.doseDg = command.presetDoseDg;
          if (command.presetGrindHints >= 0)
            candidateRecipe.grindHintsEnabled = command.presetGrindHints != 0;
          if (command.presetRatioLinked >= 0)
            candidateRecipe.ratioLinked = command.presetRatioLinked != 0;
          ok = validateShotPresetRecipe(candidateRecipe,
                                        runtimeConfig.retareWindowMs,
                                        runtimeConfig.autoRetare);
          if (ok) {
            invalidateBbwEvidenceOnRecipeChange(*preset, candidateRecipe);
            *preset = candidateRecipe;
            presetBank.activeId = preset->id;
          }
          break;
        }
        case PresetAction::CREATE:
          ok = createUntitledShotPreset(presetBank, newId);
          if (ok) {
            mutableShotPreset(presetBank, newId)->learningEpoch = shotStatisticsEpochNow();
            armBbwQuickStart(*mutableShotPreset(presetBank, newId), false);
          }
          break;
        case PresetAction::DELETE:
          ok = deleteShotPreset(presetBank, command.presetId);
          if (ok) {
            std::replace_if(
                std::begin(bbwLearningBank.states), std::end(bbwLearningBank.states),
                [&command](const BbwLearningBank::State &state) { return state.id == command.presetId; },
                BbwLearningBank::State{});
          }
          break;
        case PresetAction::DUPLICATE:
          ok = duplicateShotPreset(presetBank, command.presetId, newId);
          if (ok) {
            mutableShotPreset(presetBank, newId)->learningEpoch = shotStatisticsEpochNow();
            armBbwQuickStart(*mutableShotPreset(presetBank, newId), false);
          }
          break;
        case PresetAction::RENAME:
          ok = renameShotPreset(presetBank, command.presetId, command.presetName);
          break;
        case PresetAction::RESTORE_FACTORY_VALUES:
          ok = restoreFactoryShotPresetValues(presetBank, command.presetId);
          if (ok) {
            bbwLearningBank.invalidate(command.presetId, presetBank);
            mutableShotPreset(presetBank, command.presetId)->learningEpoch =
                shotStatisticsEpochNow();
            armBbwQuickStart(*mutableShotPreset(presetBank, command.presetId), true);
            logDripChange("Factory values restored",
                          *mutableShotPreset(presetBank, command.presetId), true, command);
          }
          break;
        case PresetAction::RESTORE_FACTORY_RECIPE: {
          const ShotPreset *before = findShotPreset(quickBefore.presets, command.presetId);
          ok = restoreFactoryShotPresetValues(presetBank, command.presetId, true);
          if (ok) {
            const ShotPreset &restored = *mutableShotPreset(presetBank, command.presetId);
            invalidateBbwEvidenceOnRecipeChange(*before, restored);
            logDripChange("Factory recipe restored", restored, false, command);
          }
          break;
        }
        case PresetAction::NEW_COFFEE: {
          ShotPreset *preset = mutableShotPreset(presetBank, command.presetId);
          ok = preset != nullptr;
          if (ok) startNewCoffee(*preset);
          break;
        }
      }
      if (!ok) {
        addDebugEvent(DebugCategory::CONFIG, DebugCode::CONFIG_REJECTED, 0,
                      static_cast<int32_t>(command.presetAction));
        rejectWebCommand(command);
        return;
      }
      ensureShotPresetBank(presetBank, runtimeConfig.retareWindowMs,
                           runtimeConfig.autoRetare);
      // A recipe edit, a restore or a deletion may have changed the learning
      // memory; an unchanged copy costs no flash write.
      stageBbwLearning();
      const bool presetChanged = quickBefore.presets != presetBank;
      RuntimeConfig candidate = runtimeConfig;
      // The deleted preset cannot stay the scale-connect default: fall back
      // to "keep the last preset" (same policy as the boot repair).
      if (action == PresetAction::DELETE &&
          candidate.defaultPresetId == command.presetId) {
        candidate.defaultPresetId = 0;
      }
      // The v1 preset form still carries the device-level switches.
      if (action == PresetAction::SAVE)
        copyDeviceProtectionFromConfig(command.config, candidate);
      applyShotPresetToConfig(activeShotPreset(presetBank), candidate);
      ++candidate.revision;
      if (candidate.revision == 0) {
        candidate.revision = 1;
      }
      commitLiveRuntimeConfig(candidate, RUNTIME_PERSIST_REASON_USER);
      const ShotPreset &beforeActive = activeShotPreset(quickBefore.presets);
      const ShotPreset &afterActive = activeShotPreset(presetBank);
      const bool applyMachineSettings =
          beforeActive.id != afterActive.id ||
          beforeActive.laMarzoccoBrewTargetDeciC != afterActive.laMarzoccoBrewTargetDeciC ||
          beforeActive.laMarzoccoSteamEnabled != afterActive.laMarzoccoSteamEnabled ||
          beforeActive.laMarzoccoSteamLevel != afterActive.laMarzoccoSteamLevel;
      RecipeSnapshot quickAfter;
      quickAfter.presets = presetBank;
      quickAfter.runtime = runtimeConfig;
      quickSettingsPersistPending |= !quickSettingsEqual(
          quickSettingsSnapshot(quickBefore), quickSettingsSnapshot(quickAfter));
      pendingPresetPersistence = {command.requestId, candidate.revision,
                                  presetChanged,
                                  applyMachineSettings};
      reportControlCommandResult(command, CommandResultState::APPLIED);
      return;
    }

    case WebCommandType::RESTART:
      holdOrBeginPlannedRestart(command);
      return;

    // Micra settings touch neither the network nor the machine: they persist
    // without a maintenance lease, so configuration and the cloud stay live.
    case WebCommandType::SAVE_LA_MARZOCCO:
      if (!webCommandAllowsUnsafeConfiguration(command) ||
          !forwardAcceptedNetworkCommand(command)) {
        rejectWebCommand(command);
      }
      return;

    case WebCommandType::SAVE_NETWORK:
    case WebCommandType::SAVE_WEBHOOK:
    case WebCommandType::FORGET_NETWORK:
    case WebCommandType::CHANGE_DEVICE_PASSWORD:
    case WebCommandType::RESET_DEVICE_PASSWORD:
    case WebCommandType::RESET_NETWORK_AP:
    case WebCommandType::FACTORY_RESET:
      if (!webCommandAllowsUnsafeConfiguration(command)) {
        rejectWebCommand(command);
        return;
      }
      if (!beginMaintenanceLease(command, false)) {
        rejectWebCommand(command);
      }
      return;

    case WebCommandType::PERSIST_RUNTIME:
    case WebCommandType::CLEAR_SHOT_LOG:
      rejectWebCommand(command);
      return;

    case WebCommandType::CLEAR_RESET_HISTORY:
      holdOrBeginResetHistoryClear(command);
      return;

    case WebCommandType::CLEAR_PREFERRED_SCALE:
      if (!persistentConfigurationMutationAllowed(command)) {
        rejectWebCommand(command);
        return;
      }
      clearPreferredScaleCache();
      servicePreferredScaleMacPersistence();
      reportControlCommandResult(command, CommandResultState::APPLIED);
      return;

    case WebCommandType::SELECT_PREFERRED_SCALE:
      if (!persistentConfigurationMutationAllowed(command)) {
        rejectWebCommand(command);
        return;
      }
      if (command.network.scaleSelectMac[0] == '\0') {
        selectPreferredScale("", "");
      } else if (!validPreferredScaleMac(command.network.scaleSelectMac)) {
        rejectWebCommand(command);
        return;
      } else {
        selectPreferredScale(command.network.scaleSelectMac, command.network.scaleSelectName);
      }
      servicePreferredScaleMacPersistence();
      reportControlCommandResult(command, CommandResultState::APPLIED);
      return;

    case WebCommandType::SET_SCALE_FRIENDLY_NAME:
      if (!persistentConfigurationMutationAllowed(command)) {
        rejectWebCommand(command);
        return;
      }
      if (!setScaleFriendlyName(command.network.scaleSelectMac,
                                command.network.scaleSelectName)) {
        rejectWebCommand(command);
        return;
      }
      servicePreferredScaleMacPersistence();
      reportControlCommandResult(command, CommandResultState::APPLIED);
      return;

    case WebCommandType::START_WIFI_SCAN:
      if (!beginMaintenanceLease(command, false)) {
        rejectWebCommand(command);
      }
      return;

    case WebCommandType::BUZZER_TEST: {
      if (!webCommandAllowsUnsafeConfiguration(command)) {
        rejectWebCommand(command);
        return;
      }
      bool accepted = false;
      if (command.bullseyeConfigSpecified) {
        BullseyeMelodyConfig testBullseye = {};
        if (!takeStagedBullseyeConfig(command.bullseyeStageRequestId,
                                      testBullseye) ||
            !validBullseyeRtttl(testBullseye.rtttl)) {
          rejectWebCommand(command);
          return;
        }
        // A busy finite cue rejects the test before the tune is swapped: only
        // this control task queues Bullseye, so an idle buzzer has none queued
        // that the phase timer could start with the test notes. An accepted
        // test has already copied its notes to the active playback buffer, and
        // the live config has a single writer here, so no stack copy is needed.
        if (localBuzzer.canStartNow()) {
          accepted = localBuzzer.configureBullseyeRtttl(testBullseye.rtttl) &&
                     localBuzzer.requestBullseye(/*allowQueue=*/false);
          assertSoleWriter(bullseyeConfigMux);
          (void)localBuzzer.configureBullseyeRtttl(bullseyeMelodyConfig.rtttl);
        }
      } else {
        accepted = buzzerPatternIsPulseTrain(command.buzzerPattern)
                       ? startPulseTrain(command.buzzerPattern,
                                         BUZZER_PULSE_TRAIN_DEBUG_MS)
                       : localBuzzer.request(command.buzzerPattern);
      }
      if (!accepted) {
        rejectWebCommand(command);
        return;
      }
      addDebugEvent(DebugCategory::WEB, DebugCode::WEB_COMMAND_ACCEPTED,
                    static_cast<int32_t>(command.type));
      reportControlCommandResult(command, CommandResultState::APPLIED);
      return;
    }

    case WebCommandType::SCALE_DEBUG: {
      if (!controlAllowsConfigurationNow()) {
        rejectWebCommand(command);
        return;
      }
      if (!enqueueScaleDebugCommand(command.scaleDebugAction,
                                    command.scaleDebugArgument)) {
        rejectWebCommand(command);
        return;
      }
      addDebugEvent(DebugCategory::WEB, DebugCode::WEB_COMMAND_ACCEPTED,
                    static_cast<int32_t>(command.type));
      reportControlCommandResult(command, CommandResultState::APPLIED);
      return;
    }

    case WebCommandType::MAINTENANCE_COMPLETE:
      completeMaintenanceLease(command);
      return;

    case WebCommandType::WIFI_CONNECT:
    case WebCommandType::WIFI_DISCONNECT:
    case WebCommandType::WIFI_RESTART:
    case WebCommandType::AP_START:
    case WebCommandType::AP_STOP:
    case WebCommandType::WEBUI_START:
    case WebCommandType::WEBUI_STOP:
    case WebCommandType::WEBUI_RESTART:
      if (!forwardAcceptedNetworkCommand(command)) {
        rejectWebCommand(command);
      }
      return;

    case WebCommandType::BLE_SCAN_INTENSITY:
    case WebCommandType::SCALE_PROFILE_AUTO: {
      if (!persistentConfigurationMutationAllowed(command)) {
        rejectWebCommand(command);
        return;
      }
      bool applied = false;
      if (command.bleScan.specified & BleScanCommandPayload::INTENSITY) {
        applied = true;
        persistBleScanIntensity(
            clampBleScanIntensity(command.bleScan.intensity));
      }
      if (command.bleScan.specified & BleScanCommandPayload::ENABLED) {
        applied = true;
        persistBleScanEnabled(command.bleScan.enabled != 0);
      }
      if (command.bleScan.specified & BleScanCommandPayload::AUTO_SCALE_RECORD) {
        applied = true;
        persistAutoScaleRecord(command.bleScan.autoScaleRecord != 0);
      }
      if (!applied) {
        rejectWebCommand(command);
        return;
      }
      // Hold the result: serviceBleScanPersistResult reports PERSISTED after
      // the settings_persist worker's deferred NVS flush succeeds.
      bleScanPersistMux.lock();
      if (pendingBleScanRequestIdCount ==
          PENDING_BLE_SCAN_REQUEST_CAPACITY) {
        for (uint8_t i = 1; i < PENDING_BLE_SCAN_REQUEST_CAPACITY; ++i) {
          pendingBleScanRequestIds[i - 1] = pendingBleScanRequestIds[i];
        }
        --pendingBleScanRequestIdCount;
      }
      pendingBleScanRequestIds[pendingBleScanRequestIdCount++] =
          command.requestId;
      bleScanPersistMux.unlock();
      addDebugEvent(DebugCategory::CONFIG, DebugCode::CONFIG_ACCEPTED);
      return;
    }

    case WebCommandType::TASK_PROFILER_START:
      healthProfilerRequest.store(HealthProfilerRequest::START,
                                  std::memory_order_release);
      reportControlCommandResult(command, CommandResultState::APPLIED);
      return;

    case WebCommandType::TASK_PROFILER_STOP:
      healthProfilerRequest.store(HealthProfilerRequest::STOP,
                                  std::memory_order_release);
      reportControlCommandResult(command, CommandResultState::APPLIED);
      return;

    case WebCommandType::SCALE_PROFILE_START:
    case WebCommandType::SCALE_PROFILE_STOP:
    case WebCommandType::SCALE_PROFILE_DELETE: {
      // Refuse while a download pins the frozen generation; the profiler
      // repeats this guard when the health worker services the request.
      const bool mutating =
          command.type != WebCommandType::SCALE_PROFILE_STOP;
      if (mutating && scaleProfiler().downloadLeaseGeneration() != 0) {
        reportControlCommandResult(command, CommandResultState::FAILED);
        return;
      }
      scaleProfileRequest.store(
          command.type == WebCommandType::SCALE_PROFILE_START
              ? ScaleProfilerRequest::START
              : command.type == WebCommandType::SCALE_PROFILE_STOP
                    ? ScaleProfilerRequest::STOP
                    : ScaleProfilerRequest::DELETE,
          std::memory_order_release);
      reportControlCommandResult(command, CommandResultState::APPLIED);
      return;
    }
  }
}

void processWebCommands() {
  // WebCommand construction runs ~440 B of member initializers: skip it on
  // the common empty-queue tick.
  if (webCommandQueue == nullptr || controlResultPending ||
      maintenanceCancellationPending ||
      uxQueueMessagesWaiting(webCommandQueue) == 0) {
    return;
  }
  WebCommand command;
  if (xQueueReceive(webCommandQueue, &command, 0) == pdTRUE) {
    processWebCommand(command);
  }
}

void persistBleScanIntensity(BleScanIntensity intensity) {
  const BleScanIntensity clamped =
      clampBleScanIntensity(static_cast<uint8_t>(intensity));
  applyLiveBleScanIntensity(clamped);
  // Stage only: the settings_persist worker owns the durable NVS write, so
  // the control loop never performs flash I/O for this command.
  bleScanPersistMux.lock();
  bleScanPersistIntensity = static_cast<uint8_t>(clamped);
  bleScanPersistPending = true;
  bleScanPersistMux.unlock();
}

void persistBleScanEnabled(bool enabled) {
  if (liveBleEnabled() != enabled)
    applyLiveBleEnabled(enabled);
  // Stage only: the settings_persist worker owns the durable NVS write, so
  // the control loop never performs flash I/O for this command.
  bleScanPersistMux.lock();
  bleScanPersistEnabled = enabled ? 1 : 0;
  bleScanEnabledPersistPending = true;
  bleScanPersistMux.unlock();
}

void persistAutoScaleRecord(bool enabled) {
  scaleProfiler().setAutoStart(enabled);
  bleScanPersistMux.lock();
  bleScanPersistAutoScaleRecord = enabled;
  bleScanAutoScaleRecordPersistPending = true;
  bleScanPersistMux.unlock();
}
