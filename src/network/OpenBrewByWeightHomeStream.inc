namespace {
// Stable field order gives each value one bounded fingerprint. Scratch and TX
// reuse the HTTP workspace; no JSON tree, event queue or new task is allocated.
struct HomeStreamDelta {
  // A field's dotted name, checked at compile time so a format or a value in
  // its place does not build; named() takes one from a table at run time.
  struct Path {
    const char *text;
    consteval Path(const char *literal) : text(literal) {
      if (*literal == '\0') literalRejected("a field has a name");
      for (; *literal != '\0'; ++literal)
        if (*literal == '%' || *literal == '"' || *literal == ' ') literalRejected("a field name is plain");
    }
    static constexpr Path named(const char *name) {
      Path path("unnamed");
      path.text = name;
      return path;
    }
  };
  uint32_t *hashes = nullptr;
  size_t capacity = 0, index = 0, used = 0, changed = 0;
  bool snapshot = false, ok = true;
  // The next field updates its fingerprint without being sent.
  bool skipNext = false;

  // Integral values fingerprint themselves, tagged so a zeroed slot never
  // matches, and are formatted only when emitted.
  static constexpr uint32_t kIntegralTag = 0x9E3779B9U;
  bool emits(uint32_t hash) const { return (snapshot || hashes[index] != hash) && !skipNext; }

  void field(Path path, bool value) __attribute__((noinline)) {
    hashedField(path, kIntegralTag ^ (value ? 1U : 0U), value ? "true" : "false");
  }
  void field(Path path, float value) __attribute__((noinline)) {
    if (std::isfinite(value)) field(path, "%.1f", static_cast<double>(value));
    else field(path, "null");
  }
  void field(Path path, unsigned long value) __attribute__((noinline)) {
    const uint32_t hash = kIntegralTag ^ static_cast<uint32_t>(value);
    char text[24] = "";
    if (ok && index < capacity && emits(hash)) snprintf(text, sizeof(text), "%lu", value);
    hashedField(path, hash, text);
  }

  void field(Path path, const char *format, ...) __attribute__((format(printf, 3, 4))) {
    if (!ok || index >= capacity) { ok = false; return; }
    // Fields are short; hash from stack scratch and keep the PSRAM work
    // buffer out of the steady-state read path. Overflow falls back to the
    // full buffer, so the hashed and emitted bytes are identical either way.
    char scratch[256];
    va_list args;
    va_start(args, format);
    int length = vsnprintf(scratch, sizeof(scratch), format, args);
    va_end(args);
    const char *value = scratch;
    if (length < 0) { ok = false; return; }
    if (static_cast<size_t>(length) >= sizeof(scratch)) {
      va_start(args, format);
      length = vsnprintf(g_work->jsonItem, NetworkWorkBuf::kJsonItem, format, args);
      va_end(args);
      value = g_work->jsonItem;
      if (length < 0 || static_cast<size_t>(length) >= NetworkWorkBuf::kJsonItem) {
        ok = false;
        return;
      }
    }
    hashedField(path, crc32Update(0xFFFFFFFFU,
        reinterpret_cast<const uint8_t *>(value), length), value);
  }

  // A value whose fingerprint is already known: no re-format, no re-hash.
  void hashedField(Path path, uint32_t hash, const char *value) {
    if (!ok || index >= capacity) { ok = false; return; }
    if (emits(hash)) {
      ok = statusJsonAppend(&used, "%s\"%s\":%s", changed ? "," : "", path.text, value);
      ++changed;
    }
    hashes[index] = hash;
    skipNext = false;
    ++index;
  }
};
}  // namespace

// This bounded presentation projection favors flash size over loop unrolling;
// control and safety keep the profile's normal performance optimization.
__attribute__((optimize("Os")))
bool OpenBrewByWeightNetwork::sendHomeStream(UiStreamSession &session,
                                      const ControlStatusSnapshot &control,
                                      const NetworkStatusSnapshot &network) {
  uiStreamSendKind = "home";
  const bool initial = session.homeResync || session.homeBoot != control.bootId;
  auto &hashes = workBuf_->uiFingerprints[&session - uiStreams_];
  HomeStreamDelta delta{hashes.homeHashes, UiStreamFingerprints::kHomeFields, 0, 0, 0, initial};
  // A snapshot names its identity; an increment continues the last one.
  delta.ok = initial
      ? statusJsonAppend(&delta.used,
            "{\"v\":1,\"type\":\"home\",\"boot\":%lu,\"snapshot\":true,\"changes\":{",
            static_cast<unsigned long>(control.bootId))
      : statusJsonAppend(&delta.used, "{\"type\":\"home\",\"changes\":{");
  bool unlocked = DEVELOPMENT_BUILD, override = false;
  // Through the companion, which of its screens holds Admin and the override.
  char adminScreen[9] = "", overrideScreen[9] = "";
  {
    TaskLockGuard lock(dataMux_);
    const bool unlock = adminUnlocked_ && tickBefore(millis(), adminUnlockUntilMs_);
    CompanionPrincipal window;
    copyCString(window.id, sizeof(window.id), session.clientId);
    unlocked |= unlock && companionPrincipalHolds(adminUnlock_, window);
    override = webUiOverrideActive_ && tickBefore(millis(), webUiOverrideUntilMs_);
    if (session.relayed && unlock) companionScreenTag(adminUnlock_, adminScreen);
    if (session.relayed && override) companionScreenTag(webUiOverride_, overrideScreen);
    // A companion screen's override shows only through relay.overrideScreen.
    override = override && !session.relayed && !webUiOverride_.relayed;
  }
  unlocked |= session.fromSoftAp;
  delta.field("firmwareVersion", "\"%s\"", FW_VERSION);
  delta.field("firmwareBuiltAt", static_cast<unsigned long>(FW_BUILD_EPOCH));
  delta.field("bootId", static_cast<unsigned long>(control.bootId));
  delta.field("rolledBackImage", "\"%.16s\"", OpenBrewByWeightOta::instance().rolledBackImage());
  delta.field("wifiChangeResult", "\"%s\"", network.staChangeResult);
  escapeJsonString(network.staChangeSsid, g_work->historyJson, NetworkWorkBuf::kHistoryJson);
  delta.field("wifiChangeSsid", "\"%s\"", g_work->historyJson);
  delta.field("runningImage", "\"%.16s\"", OpenBrewByWeightOta::instance().runningImage());
  delta.field("imageConfirmed", OpenBrewByWeightOta::publishedState().confirmed);
  char updateVersion[OTA_VERSION_CAPACITY];
  bool updateBeta, updateRunning;
  onlineUpdateNotice(updateVersion, updateBeta, updateRunning);
  delta.field("update.version", "\"%s\"", updateVersion);
  delta.field("update.beta", updateBeta);
  delta.field("update.running", updateRunning);
  delta.field("configMutable", bool(controlAllowsConfiguration(control)));
  delta.field("snapshotStale", bool(control.snapshotStale));
  delta.field("webUiOverrideActive", bool(override));
  delta.field("liveShot", bool(control.activeCycle || control.relayClosed));
  // Admin → Integrations, which every page's menus follow, and the Mahlkönig
  // grinder correcting the grind, which pauses Home's own advice (D9).
  delta.field("config.integrationBeanconqueror", bool(control.config.integrationBeanconqueror));
  delta.field("config.integrationMahlkonig", bool(control.config.integrationMahlkonig));
  {
    GbsView gbs;
    mahlkonigView(gbs);
    delta.field("gbs.adjusts", bool(gbs.adjusts));
  }
  // Home's recording card: changes on start and stop, and while a save or a
  // download keeps a held recording from being deleted.
  {
    const ScaleProfilerStatus rec = scaleProfiler().status(millis());
    const bool held = rec.state == ScaleProfilerState::STOPPED ||
                      rec.state == ScaleProfilerState::SAVED;
    delta.field("scaleRecording", "\"%s\"",
                rec.state == ScaleProfilerState::RECORDING ? "recording"
                : !held ? "" : scaleProfilerActions(rec).remove ? "held" : "busy");
    delta.field("scaleRecordingId",
                static_cast<unsigned long>(held || rec.state == ScaleProfilerState::RECORDING
                                               ? rec.sessionId : 0));
  }
  delta.field("machineType", "\"%s\"", compiledMachineTypeId());
  delta.field("diagnosticPageVisible", bool(diagnosticPageEnabled()));
  delta.field("compatibilityMode", bool(firmwareCompatibilityMode()));
  delta.field("adminUnlocked", bool(unlocked));
  if (session.relayed) {
    delta.field("relay.adminScreen", "\"%s\"", adminScreen);
    delta.field("relay.overrideScreen", "\"%s\"", overrideScreen);
  }
  delta.field("development", bool(DEVELOPMENT_BUILD));
  {
    // Optional login: the Home notice and a pending Home Assistant pairing
    // request, which every view shows as a prompt.
    bool login = false, notice = false;
    uint32_t pairId = 0, pairRemainingS = 0;
    char pairCode[5] = {};
    {
      TaskLockGuard lock(dataMux_);
      const uint32_t now = millis();
      webAccessTickPairing(g_webAccess, now);
      login = g_webAccess.stored.enabled != 0 && !passwordIsFactoryDefault(settings_);
      notice = !login && !session.fromSoftAp;
      if (login && g_webAccess.pairing.state == WebAccessPairing::PENDING) {
        pairId = g_webAccess.pairing.id;
        pairRemainingS = (g_webAccess.pairing.untilMs - now + 999U) / 1000U;
        memcpy(pairCode, g_webAccess.pairing.code, sizeof(pairCode));
      }
    }
    delta.field("access.login", login);
    delta.field("access.notice", notice);
    delta.field("access.pairId", static_cast<unsigned long>(pairId));
    delta.field("access.pairCode", "\"%s\"", pairCode);
    delta.field("access.pairRemainingS", static_cast<unsigned long>(pairRemainingS));
  }
  {
    // A companion asking to pair: every view offers to review it in Admin.
    char name[COMPANION_NAME_TEXT], address[COMPANION_ADDRESS_TEXT];
    companionRequestLabels(name, address);
    delta.field("companion.requestName", "\"%s\"", name);
    delta.field("companion.requestAddress", "\"%s\"", address);
  }
  delta.field("lastCommand.requestId", static_cast<unsigned long>(network.lastCommandRequestId));
  delta.field("lastCommand.state", "\"%s\"", commandResultStateName(network.lastCommandState));
  const auto &config = control.config;
  const auto clock = g_wallClock.snapshot(millis());
  // Rebase only on connection or clock synchronization; ticking time is local.
  if (initial || session.homeClockSync != clock.lastSyncUtcSec) {
    session.homeClockSync = clock.lastSyncUtcSec;
    session.homeClockUtc = clock.utcSec;
  }
  int16_t timezoneOffset = 0;
  timeZoneOffsetAtOrUtc(config.timezoneId, clock.utcSec, timezoneOffset);
  delta.field("timeUtcSec", static_cast<unsigned long>(session.homeClockUtc));
  delta.field("config.appliedTimezoneOffsetMinutes", "%d", static_cast<int>(timezoneOffset));
  delta.field("config.revision", static_cast<unsigned long>(config.revision));
  delta.field("config.timezoneId", "\"%s\"", config.timezoneId);
  delta.field("config.timezoneAutomatic", bool(config.timezoneAutomatic));
  delta.field("config.timezoneInitialized", bool(durableTimezoneSaved().load()));
  delta.field("config.soundAlertsEnabled", !bool(config.soundAlertsMuted));
  delta.field("config.brewByWeight", !bool(config.timerOnly));
  delta.field("config.goalWeightG", goalWeightDgToGrams(config.goalWeightDg));
  delta.field("config.operationalWallMs", static_cast<unsigned long>(config.operationalWallMs));
  delta.field("config.fastBeforeS", static_cast<float>(config.fastBeforeMs) / 1000.0f);
  delta.field("config.slowAfterS", static_cast<float>(config.slowAfterMs) / 1000.0f);
  delta.field("config.fastMarginG", goalWeightDgToGrams(config.fastMarginDg));
  delta.field("config.slowMarginG", goalWeightDgToGrams(config.slowMarginDg));
  delta.field("config.fastRampS", static_cast<float>(config.fastRampMs) / 1000.0f);
  delta.field("config.slowRampS", static_cast<float>(config.slowRampMs) / 1000.0f);
  delta.field("config.fastCurve", "\"%s\"", rampCurveName(config.fastCurve));
  delta.field("config.slowCurve", "\"%s\"", rampCurveName(config.slowCurve));
  delta.field("config.fastCurveHardness",
              static_cast<float>(
                  rampHardnessPercent(config.fastCurveHardnessPct, config.fastCurveHardness)));
  delta.field("config.slowCurveHardness",
              static_cast<float>(
                  rampHardnessPercent(config.slowCurveHardnessPct, config.slowCurveHardness)));
  delta.field("config.fastExtractionGuardEnabled", bool(config.fastSideEnabled));
  delta.field("config.slowExtractionGuardEnabled", bool(config.slowSideEnabled));
  delta.field("config.autoToManualGuardEnabled", bool(config.scaleLossEnabled));
  delta.field("config.cupProtectionEnabled", bool(config.cupProtectionEnabled));
  delta.field("config.stopIfCupRemoved", bool(config.stopIfCupRemoved));
  delta.field("config.requireCupToStart", bool(config.requireCupToStart));
  delta.field("config.avoidAccidentalTouchEnabled", bool(config.avoidAccidentalTouchEnabled));
  delta.field("config.noScaleBbwMode", "\"%s\"", noScaleBbwModeId(config.noScaleBbwMode));
  delta.field("config.scaleMacCacheMode", "\"%s\"", scaleMacCacheModeId(config.scaleMacCacheMode));
  delta.field("config.rinseEnabled", bool(config.rinseEnabled));
  delta.field("config.heroCardMode", "\"%s\"", heroCardModeId(config.heroCardMode));
  delta.field("config.defaultPresetId", "%u", static_cast<unsigned>(config.defaultPresetId));
  delta.field("defaultPresetPending", bool(control.defaultPresetPending));
  delta.field("quickRevert.after", "\"%s\"", quickRevertPolicyId(control.quickRevertPolicy));
  delta.field("quickRevert.overrides", "%u", static_cast<unsigned>(control.quickOverrideMask));
  // Whole minutes, rounded up: the header panel shows ceil(remainingS / 60),
  // so a per-second value would only re-hash and resend the field every tick.
  delta.field("quickRevert.remainingS",
              (static_cast<unsigned long>(control.quickRevertRemainingMs) + 59999) / 60000 * 60);
  delta.field("state", "\"%s\"", stopperStateName(control.state));
  delta.field("stateLabel", "\"%s\"", stateLabel(control.state));
  delta.field("machineState", "\"%s\"", machineRunStateName(control.machineRunState));
  delta.field("machineRunning", bool(control.machineRunning));
  delta.field("physicalActivatorOn", bool(control.physicalActivatorOn));
  delta.field("remoteControlEnabled", bool(control.remoteControlEnabled));
  delta.field("safety.state", "\"%s\"", relaySafetyStateName(control.safetyState));
  delta.field("backflush.waiting", bool(control.backflushWaiting));
  delta.field("backflush.ready", bool(control.backflushReady));
  delta.field("backflush.unresolved", bool(control.backflushUnresolved));
  delta.field("backflush.stopReason", "\"%s\"", control.backflushStopReason);
  // Guided cleaning: present on every page so its sheet follows the barista.
  // Countdowns are separate fields so a tick resends only a number.
#ifdef OPEN_BREW_BY_WEIGHT_CLEANING_STAGES
  {
    // The build's program never changes: format it once.
    static char json[64 + CLEANING_MAX_STAGES * 96] = "";
    if (json[0] == '\0') {
      int used = snprintf(json, sizeof(json), "{\"control\":\"%s\",\"doseG\":%u,\"stages\":[",
                          cleaningControlId(cleaningControlFor(OPEN_BREW_BY_WEIGHT_MACHINE_TYPE)),
                          static_cast<unsigned>(CLEANING_DOSE_G));
      for (uint8_t i = 0; i < CLEANING_PROGRAM_STAGES; ++i) {
        const CleaningStage &stage = CLEANING_PROGRAM[i];
        used += snprintf(json + used, sizeof(json) - used,
                         "%s{\"name\":\"%s\",\"group\":\"%s\",\"cycles\":%u,\"pumpMs\":%u,\"restMs\":%u}",
                         i ? "," : "", cleaningStageNameId(stage.name), cleaningGroupId(stage.group),
                         static_cast<unsigned>(stage.cycles), static_cast<unsigned>(stage.pumpMs),
                         static_cast<unsigned>(stage.restMs));
      }
      snprintf(json + used, sizeof(json) - used, "]}");
    }
    delta.field("cleaning.program", "%s", json);
    delta.field("cleaning.status", "{\"view\":\"%s\",\"end\":\"%s\",\"stage\":%u,\"cycle\":%u,"
                "\"rest\":%s,\"confirmed\":%s,\"armedOff\":%s,\"water\":%s,\"fromStart\":%s}",
                cleaningViewName(control.cleaningView), cleaningEndName(control.cleaningLastEnd),
                static_cast<unsigned>(control.cleaningStage), static_cast<unsigned>(control.cleaningCycle),
                control.cleaningRest ? "true" : "false", control.cleaningConfirmed ? "true" : "false",
                control.cleaningArmedOff ? "true" : "false", control.cleaningWater ? "true" : "false",
                control.cleaningFromStart ? "true" : "false");
    delta.field("cleaning.leftS", static_cast<unsigned long>(control.cleaningLeftS));
    delta.field("cleaning.waitS", static_cast<unsigned long>(control.cleaningWaitS));
    delta.field("cleaning.rinseNeeded", bool(control.cleaningRinseNeeded));
    delta.field("cleaning.lastUtc", static_cast<unsigned long>(control.cleaningLastUtc));
    // Admin's switch for Home's weekly reminder, sent on change only.
    delta.field("cleaning.reminder", bool(control.config.cleaningReminderEnabled));
  }
#endif
  delta.field("scale.available", bool(control.scaleAvailable));
  delta.field("scale.streamState", "\"%s\"", weightStreamStateName(control.weightStreamState));
  // Disconnected readings are never inspected. One null transition clears UI.
  if (control.scaleAvailable && control.observedWeightValid && std::isfinite(control.observedWeightG))
    delta.field("scale.observedWeightG", control.observedWeightG);
  else if (control.scaleAvailable && control.currentWeightValid && std::isfinite(control.currentWeightG))
    delta.field("scale.observedWeightG", control.currentWeightG);
  else delta.field("scale.observedWeightG", "null");
  if (control.scaleAvailable && control.currentTimerValid)
    delta.field("scale.timerMs", static_cast<unsigned long>(control.currentTimerMs) / 100 * 100);
  else delta.field("scale.timerMs", "null");
  delta.field("scale.timerStuck", bool(control.scaleTimerStuck));
  if (control.scaleBatteryValid)
    delta.field("scale.batteryPct", static_cast<unsigned long>(control.scaleBatteryPct));
  else delta.field("scale.batteryPct", "null");
  if (callbacks_.copyScaleHistory) callbacks_.copyScaleHistory(g_work->scaleHistory);
  else memset(&g_work->scaleHistory, 0, sizeof(g_work->scaleHistory));
  char friendly[PREFERRED_SCALE_NAME_CAPACITY] = {};
  findScaleHistoryFriendlyName(g_work->scaleHistory, control.preferredScaleMac, friendly, sizeof(friendly));
  escapeJsonString(friendly, g_work->historyJson, NetworkWorkBuf::kHistoryJson);
  delta.field("scale.preferredFriendlyName", "\"%s\"", g_work->historyJson);
  delta.field("scale.preferredMac", "\"%s\"", control.preferredScaleMac);
  escapeJsonString(control.preferredScaleName, g_work->historyJson, NetworkWorkBuf::kHistoryJson);
  delta.field("scale.preferredName", "\"%s\"", g_work->historyJson);
  // Whole-second ceiling (UI resolution): the delta hash must change only
  // when the displayed countdown does, not on every stream tick.
  delta.field("scale.macCachePauseRemainingMs",
              (static_cast<unsigned long>(control.scaleMacCachePauseRemainingMs) + 999U) / 1000U * 1000U);
  delta.field("connections.wifiConnected", bool(network.staState == StaState::CONNECTED));
  delta.field("connections.wifiLevel", "%s", connectionSignalLevelJson(network.staSignalLevel));
  delta.field("connections.bluetoothLevel", "%s", connectionSignalLevelJson(control.scaleSignalLevel));
  escapeJsonString(network.staState == StaState::CONNECTED ? network.iface.staSsid : "", g_work->historyJson, NetworkWorkBuf::kHistoryJson);
  delta.field("connections.wifiName", "\"%s\"", g_work->historyJson);
  escapeConnectedScaleName(control, g_work->scaleHistory, g_work->historyJson, NetworkWorkBuf::kHistoryJson);
  delta.field("connections.bluetoothName", "\"%s\"", g_work->historyJson);
  // The shared header's companion indicator rides the same rows the Wi-Fi and
  // scale links do; every view reads it from this stream. Only the fields the
  // header paints are projected here — the full link report stays diagnostic.
  {
    CompanionSnapshot companion;
    companionSnapshot(companion);
    delta.field("companion.paired", bool(companion.paired));
    delta.field("companion.name", "\"%s\"", companion.name);
    delta.field("companion.link", "\"%s\"", companion.linkOpen ? "open" : "down");
    delta.field("companion.peerProtocol", static_cast<unsigned long>(companion.peerProtocol));
    // History and Stats say where older records are kept (paired, switch on).
    delta.field("companion.archive", bool(companion.paired && companion.archiveSwitch));
#if OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION == OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION_LA_MARZOCCO_CLOUD
    // The header's cloud popup names the route the machine's data takes.
    delta.field("companion.route", "\"%s\"", companion.route);
#endif
  }
  const auto &tare = control.cupTare;
  const uint8_t idleCode = idleTarePresentationCode(tare, control.cupPresent);
  delta.field("cupPresence.state", "\"%s\"", control.scaleAvailable
      ? cupPresenceStateName(control.cupPresenceState) : "UNKNOWN");
  delta.field("cupPresence.present", bool(control.cupPresent));
  const bool cupWeightValid = control.cupPresent && tare.weightValid && std::isfinite(tare.weightG);
  delta.field("cupPresence.weightG", cupWeightValid ? tare.weightG : NAN);
  delta.field("cupPresence.weightValid", cupWeightValid);
  delta.field("cupPresence.idleTare", "\"%s\"", idleCode == IDLE_WAITING_FOR_SETTLE ? "empty" :
      idleCode == IDLE_READY_FOR_CUP ? "ready" : idleTarePresentationName(idleCode));
  delta.field("cupPresence.accessory", "\"%s\"", accessoryStateName(tare.accessoryState));
  delta.field("cupPresence.accessoryG",
              tare.accessoryState == AccessoryState::PRESENT ? tare.accessoryG : NAN);
  delta.field("cupPresence.anchorDeltaG", tare.anchorDeltaG);
  delta.field("cupPresence.anchorWaitS", static_cast<unsigned long>(tare.anchorWaitMs / 1000U));
  delta.field("cycle.active", bool(control.activeCycle));
  delta.field("cycle.capturing", bool(control.traceCapturing));
  delta.field("noScaleShotGuard.enabled", bool(control.noScaleShotGuardEnabled));
  delta.field("noScaleShotGuard.armed", bool(control.noScaleShotGuardArmed));
  if (callbacks_.copyPresetBank) callbacks_.copyPresetBank(&g_work->presetBank);
  else memset(&g_work->presetBank, 0, sizeof(g_work->presetBank));
  // Rebuild the slim JSON only when the render changed or another handler
  // reused the shared buffer (presetsJsonHome). Single-threaded: httpd dispatch.
  uint32_t &renderedPresetsHash = g_work->renderedPresetsHash;
  refreshRenderedPresets(callbacks_, g_work->presetBank);
  if (!g_work->presetsJsonHome) {
    buildSlimPresetsJson();
    renderedPresetsHash = crc32Update(0xFFFFFFFFU,
        reinterpret_cast<const uint8_t *>(g_work->presetsJson),
        strlen(g_work->presetsJson));
    g_work->presetsJsonHome = true;
  }
  // A reconnecting page that still holds this exact presets JSON gets only
  // its tag and keeps its copy; any later snapshot sends them in full.
  delta.skipNext = initial && session.knownPresetsTag != 0 &&
      session.knownPresetsTag == renderedPresetsHash;
  session.knownPresetsTag = 0;
  delta.hashedField("presets", renderedPresetsHash, g_work->presetsJson);
  delta.field("presetsTag", static_cast<unsigned long>(renderedPresetsHash));
#if OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION == OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION_LA_MARZOCCO_CLOUD
  const auto micra = machineIntegrationStatus();
  const auto ws = machineIntegrationWebSocketStatus(false);
  uint8_t options, connection;
  bool powerControl, rinses;
  char safeEmail[LA_MARZOCCO_USERNAME_CAPACITY * 2] = {},
       safeName[LA_MARZOCCO_NAME_CAPACITY * 2] = {};
  { TaskLockGuard lock(dataMux_);
    powerControl = settings_.runtime.machinePowerControlEnabled;
    rinses = machineRinses(settings_.runtime);
    options = settings_.laMarzocco.options;
    connection = settings_.laMarzocco.connectionType;
    sanitizeJsonEmbed(settings_.laMarzocco.username, safeEmail, sizeof(safeEmail));
    sanitizeJsonEmbed(settings_.laMarzocco.selectedName, safeName, sizeof(safeName)); }
  delta.field("machineIntegration", "\"la_marzocco_cloud\"");
  // Admin → Machine control: Home offers the power button only while it is on.
  delta.field("machineControl.power", powerControl);
  delta.field("laMarzocco.powerState", "\"%s\"", laMarzoccoPowerStateName(micra.powerState));
  delta.field("laMarzocco.quality", "\"%s\"", laMarzoccoObservationQualityName(micra.quality));
  delta.field("laMarzocco.optimisticOn", bool(micra.optimisticOn));
  delta.field("laMarzocco.optimisticOff", bool(micra.optimisticOff));
  delta.field("laMarzocco.accountConfigured", bool(micra.accountConfigured));
  // Why La Marzocco refuses the account, once the cycle's fresh sign-in failed too.
  delta.field("laMarzocco.accountProblem", "\"%s\"",
      micra.error == LaMarzoccoError::POLICY_REQUIRED ? "policy" :
      micra.error == LaMarzoccoError::INVALID_AUTH ? "auth" :
      micra.httpStatus == 403 && (micra.error == LaMarzoccoError::HTTP_ERROR ||
          micra.error == LaMarzoccoError::REJECTED) ? "access" : "");
  delta.field("laMarzocco.standbyUndelivered", bool(machineIntegrationStandbyUndelivered() != 0));
  delta.field("laMarzocco.observeState", bool(options & LA_MARZOCCO_OBSERVE_STATE));
  // Why the machine's own rinse needs attention, while a flick is left to it.
  // "none" once the cloud says it is on; empty while nobody knows.
  if constexpr (NATIVE_RINSE_GESTURE_MS != 0)
    delta.field("laMarzocco.rinseProblem", "\"%s\"",
        !rinses || !micra.accountConfigured || !(options & LA_MARZOCCO_OBSERVE_STATE) ||
            micra.rinseChecking ? "" :
        micra.rinse.state == MachineRinseState::ON ? "none" :
        micra.rinse.state == MachineRinseState::OFF ? "off" : "unknown");
  // Where the state comes from now: cloud, waiting, bluetooth, none or released.
  delta.field("laMarzocco.route", "\"%s\"", machineIntegrationBleStatus().route);
  delta.field("laMarzocco.connectionType", "\"%s\"", laMarzoccoConnectionTypeName(connection));
  // The shared header's cloud indicator names the account and machine, so
  // Home owns these two; Settings and Diagnostic compose them from Home.
  delta.field("laMarzocco.email", "\"%s\"", safeEmail);
  delta.field("laMarzocco.selectedName", "\"%s\"", safeName);
  delta.field("laMarzocco.websocket.cleaningAvailable", bool(ws.cleaningAvailable));
  delta.field("laMarzocco.websocket.cleaning", "\"%s\"", ws.cleaning == LaMarzoccoCleaningState::OFF ? "inactive" :
      ws.cleaning == LaMarzoccoCleaningState::REQUESTED ? "waiting_for_paddle" :
      ws.cleaning == LaMarzoccoCleaningState::CLEANING ? "cleaning" : "unknown");
  escapeJsonString(ws.cleaningLabel, g_work->historyJson, NetworkWorkBuf::kHistoryJson);
  delta.field("laMarzocco.websocket.cleaningLabel", "\"%s\"", g_work->historyJson);
  delta.field("laMarzocco.readiness", "\"%s\"",
              laMarzoccoReadinessName(laMarzoccoReadiness(micra)));
  delta.field("laMarzocco.boiler.coffee.state", "\"%s\"",
              laMarzoccoBoilerStateName(micra.coffeeBoiler));
  delta.field("laMarzocco.boiler.coffee.readyAtUtcSec",
              static_cast<unsigned long>(micra.coffeeReadyAtUtcSec));
  // 0 when the machine has not reported a brew target; the Home row hides it.
  delta.field("laMarzocco.boiler.coffee.targetDeciC", "%u",
              static_cast<unsigned>(micra.targetValid ? micra.targetDeciC : 0));
  // The range the machine accepts for a preset's brew temperature; 0 until a
  // session has read it, and the Web UI offers no temperature field then.
  delta.field("laMarzocco.boiler.coffee.targetMinDeciC", "%u",
              static_cast<unsigned>(micra.targetMinDeciC));
  delta.field("laMarzocco.boiler.coffee.targetMaxDeciC", "%u",
              static_cast<unsigned>(micra.targetMaxDeciC));
  delta.field("laMarzocco.boiler.steam.state", "\"%s\"",
              laMarzoccoBoilerStateName(micra.steamBoiler));
  delta.field("laMarzocco.boiler.steam.readyAtUtcSec",
              static_cast<unsigned long>(micra.steamReadyAtUtcSec));
  // Home shows the level and Settings offers steam power unless it is "none".
  delta.field("laMarzocco.boiler.steam.level", "\"%s\"", laMarzoccoSteamLevelName(micra.steamLevel));
  // When this warm-up began (0: none); one change per warm-up, and Home
  // fills its progress ring from it and readyAtUtcSec on its own clock.
  delta.field("laMarzocco.warmingSinceUtcSec",
              static_cast<unsigned long>(micra.warmingSinceUtcSec));
#else
  delta.field("machineIntegration", "\"none\"");
#endif
  if (!delta.ok || !statusJsonAppend(&delta.used, "}}")) return false;
  if (!delta.changed) return true;
  // The delta hashes were already consumed for a deferred frame, so only a
  // full snapshot can repair the client.
  bool deferred;
  if (!sendUiStreamFrame(session, delta.used, deferred)) return false;
  if (deferred) {
    session.homeResync = true;
    return true;
  }
  session.homeBoot = control.bootId;
  session.homeResync = false;
  return true;
}

namespace {
// Frame budget shared by every multi-section sender: bounded well under the
// client's 28672-byte message guard with headroom for escaping.
constexpr size_t kUiStreamFrameBudget = 20480;
// Diagnostic telemetry shares one evaluation gate: sampled producers (heap,
// CPU, NVS stats, profiler copies, steady-state RSSI) never run per dispatch
// tick, matching the retired REST poll cost. Emission still requires a value
// change, so an unchanged section costs no frame.
constexpr uint32_t kDiagSlowMs = 4000;
}  // namespace

// Frame delivery shared by every diagnostic/log pass: ownership is re-checked
// immediately before the send, and a clean header abort defers by arming the
// caller's retry flag instead of tearing down the owned socket.
bool OpenBrewByWeightNetwork::sendUiStreamFrame(const UiStreamSession &session,
                                           size_t used, bool &deferArm) {
  if (companionRecordsSession(session)) return companionRecordsSend(used, true, deferArm);
  bool owner;
  { TaskLockGuard lock(dataMux_); owner = strcmp(session.clientId, webUiClaim(session.relayed).clientId) == 0; }
  if (!owner) return false;
  httpd_ws_frame_t frame = {};
  frame.type = HTTPD_WS_TYPE_TEXT;
  frame.payload = reinterpret_cast<uint8_t *>(g_work->statusJson);
  frame.len = used;
  deferArm = false;
  if (httpd_ws_send_frame_async(server_, session.fd, &frame) != ESP_OK) {
    // Same repair rule as the Home stream: defer with a retry armed.
    if (!uiStreamSendCleanAbort) return false;
    deferArm = true;
  }
  return true;
}

// Same bounded projection contract as sendHomeStream: the diagnostic page
// subscribes per view, so a session without the flag never reaches this path.
// This projection is the page's only data source. Event-driven sections ride
// the per-dispatch delta frame; sampled sections (health, NVS, network
// measurements, Micra traffic, profilers) share one 4 s evaluation gate so
// their producers cost no more than the retired REST poll. Every field still
// reaches the wire only when its fingerprint changes, and follow-up frames
// carry snapshot:false deltas that the client merges in order.
__attribute__((optimize("Os")))
bool OpenBrewByWeightNetwork::sendDiagnosticStream(UiStreamSession &session,
                                              const ControlStatusSnapshot &control,
                                              const NetworkStatusSnapshot &network) {
  uiStreamSendKind = "diagnostic";
  const uint32_t now = millis();
  const bool initial = session.diagResync || session.diagBoot != control.bootId;
  const bool slow = initial || now - session.diagSlowAtMs >= kDiagSlowMs;
  auto &hashes = workBuf_->uiFingerprints[&session - uiStreams_];
  HomeStreamDelta delta{hashes.diagHashes, UiStreamFingerprints::kDiagFields, 0, 0, 0, initial};
  delta.ok = initial
      ? statusJsonAppend(&delta.used,
            "{\"v\":1,\"type\":\"diagnostic\",\"boot\":%lu,\"snapshot\":true,\"changes\":{",
            static_cast<unsigned long>(control.bootId))
      : statusJsonAppend(&delta.used, "{\"type\":\"diagnostic\",\"changes\":{");
  // One owner per path: the Home frame, first in every dispatch, carries the
  // shared state (machine, cup, safety state, scale weight and timer, guard
  // switches, identity, timezone, Micra summary) that the page reads from it.
  delta.field("backflush.hardLimitMs", static_cast<unsigned long>(control.safetyHardLimitMs));
  delta.field("backflush.remainingMs", static_cast<unsigned long>(control.safetyRemainingMs));
  delta.field("reedOn", bool(control.reedOn));
  delta.field("relayClosed", bool(control.relayClosed));
  delta.field("controlSource", "\"%s\"", controlSourceName(control.source));
  delta.field("safety.fault", "\"%s\"", relaySafetyFaultName(control.safetyFault));
  delta.field("safety.taskWatchdogReady", bool(control.taskWatchdogReady));
  delta.field("safety.externalHardware", bool(control.externalSafetyPresent));
  delta.field("scale.controlState", "\"%s\"", weightControlStateName(control.weightControlState));
  if (control.scaleRssiValid)
    delta.field("scale.rssi", "%d", static_cast<int>(control.scaleRssi));
  else delta.field("scale.rssi", "null");
  if (control.weightStreamState == WeightStreamState::FRESH &&
      control.scaleWeightUpdateIntervalMs != 0)
    delta.field("scale.weightUpdateIntervalMs",
                static_cast<unsigned long>(control.scaleWeightUpdateIntervalMs));
  else delta.field("scale.weightUpdateIntervalMs", "null");
  // sendHomeStream filled g_work->scaleHistory earlier in this same dispatch.
  char connectedFriendly[PREFERRED_SCALE_NAME_CAPACITY] = {};
  findScaleHistoryFriendlyName(g_work->scaleHistory, control.connectedScaleMac,
                               connectedFriendly, sizeof(connectedFriendly));
  char safeConnectedMac[PREFERRED_SCALE_MAC_CAPACITY * 2] = {};
  char safeConnectedFriendly[PREFERRED_SCALE_NAME_CAPACITY * 2] = {};
  sanitizeJsonEmbed(control.connectedScaleMac, safeConnectedMac,
                    sizeof(safeConnectedMac));
  sanitizeJsonEmbed(connectedFriendly, safeConnectedFriendly,
                    sizeof(safeConnectedFriendly));
  delta.field("scale.connectedMac", "\"%s\"", safeConnectedMac);
  delta.field("scale.connectedFriendlyName", "\"%s\"", safeConnectedFriendly);
  delta.field("scale.packetGaps", static_cast<unsigned long>(control.scalePacketGaps));
  delta.field("scale.maxPacketGapMs", static_cast<unsigned long>(control.scaleMaxPacketGapMs));
  delta.field("scale.rejectedPackets", static_cast<unsigned long>(control.scaleRejectedPackets));
  delta.field("scale.reconnects", static_cast<unsigned long>(control.scaleReconnects));
  delta.field("scale.eventsDropped", static_cast<unsigned long>(control.scaleEventsDropped));
  delta.field("scale.recoveredStaleCount", static_cast<unsigned long>(control.scaleRecoveredStaleCount));
  delta.field("scale.recoveredStaleMs", static_cast<unsigned long>(control.scaleRecoveredStaleMs));
  delta.field("scale.lastDisconnectReasonName", "\"%s\"",
              scaleDisconnectReasonName(control.scaleLastDisconnectReason));
  const ScaleBleDiagnostics &ble = control.scaleBleDiagnostics;
  char disconnectSummary[144] = {}, commandSummary[64] = {};
  if (ble.disconnectSequence != 0) {
    snprintf(disconnectSummary, sizeof(disconnectSummary), "%s · %s · %s %ld · %lus ago",
             scaleDisconnectReasonName(ble.disconnectReason),
             scaleBleOriginName(ble.disconnectOrigin),
             scaleBleStatusDomain(ble.disconnectStatus, ble.disconnectOrigin),
             static_cast<long>(ble.disconnectStatus),
             static_cast<unsigned long>(static_cast<uint32_t>(millis() - ble.disconnectAtMs) / 1000));
  }
  if (ble.commandFailureSequence != 0) {
    snprintf(commandSummary, sizeof(commandSummary), "%s · status %ld · %lums",
             scaleBleCommandName(ble.command), static_cast<long>(ble.commandStatus),
             static_cast<unsigned long>(ble.commandElapsedMs));
  }
  delta.field("scale.lastCommandFailure.summary", "\"%s\"", commandSummary);
  delta.field("scale.model", "\"%s\"", scaleModelName(control.scaleModel));
  const ScaleCatalog catalog =
      control.scaleCatalog != nullptr ? *control.scaleCatalog : ScaleCatalog{};
  delta.field("scale.supportedCommandsKnown", bool(catalog.commandCount != 0));
  {
    char commandsJson[384] = "[";
    size_t commandBytes = 1;
    for (size_t i = 0; i < catalog.commandCount; ++i) {
      const ScaleCommandInfo &commandInfo = catalog.commands[i];
      const int n = snprintf(commandsJson + commandBytes,
                             sizeof(commandsJson) - commandBytes,
                             "%s{\"name\":\"%s\",\"code\":\"%s\"}",
                             i == 0 ? "" : ",", commandInfo.name,
                             commandInfo.code);
      if (n < 0 || static_cast<size_t>(n) >=
                       sizeof(commandsJson) - commandBytes) {
        commandBytes = 1;
        break;
      }
      commandBytes += static_cast<size_t>(n);
    }
    commandsJson[commandBytes++] = ']';
    commandsJson[commandBytes] = '\0';
    delta.field("scale.supportedCommands", "%s", commandsJson);
  }
  {
    // The Diagnostic actions this scale takes; volume needs a level.
    char actions[128] = "[";
    ScaleFeatureSet features = scaleFeatureSetNone();
    features.flags = control.scaleFeatures;
    for (size_t i = 0; i < std::size(SCALE_DEBUG_ACTION_NAMES); ++i)
      if (i != static_cast<size_t>(ScaleDebugAction::VOLUME) &&
          scaleDebugActionSupported(features, static_cast<ScaleDebugAction>(i)))
        snprintf(actions + strlen(actions), sizeof(actions) - strlen(actions), "%s\"%s\"",
                 actions[1] != '\0' ? "," : "", SCALE_DEBUG_ACTION_NAMES[i]);
    delta.field("scale.actions", "%s]", actions);
  }
  {
    // The modes set_mode takes, by index.
    char modes[128] = "[";
    for (size_t i = 0; i < catalog.modeCount; ++i)
      snprintf(modes + strlen(modes), sizeof(modes) - strlen(modes), "%s\"%s\"",
               i == 0 ? "" : ",", catalog.modes[i].name);
    delta.field("scale.modes", "%s]", modes);
  }
  // Ages tick out of step, so each would cost a frame of its own here: they
  // ride the sampled frame below.
  int32_t linkAgeS = -1, logFlushS = -1, archiveSyncS = -1, pushLastS = -1;
  [[maybe_unused]] uint32_t sampleAgeMs = 0, boilerAgeMs = 0;
#if OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION == OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION_LA_MARZOCCO_CLOUD
  {
    const auto micra = machineIntegrationStatus();
    const bool sampleValid = micra.sampleAtMs != 0 &&
        (micra.quality == LaMarzoccoObservationQuality::CURRENT ||
         micra.quality == LaMarzoccoObservationQuality::STALE ||
         micra.quality == LaMarzoccoObservationQuality::UNSUPPORTED);
    delta.field("laMarzocco.observedMode", "\"%s\"", laMarzoccoObservedModeName(micra.observedMode));
    delta.field("laMarzocco.sampleValid", bool(sampleValid));
    // Whole seconds: the UI renders integer ages and counts them locally.
    if (micra.sampleAtMs != 0)
      sampleAgeMs = static_cast<uint32_t>(millis() - micra.sampleAtMs) / 1000 * 1000;
    if (micra.temperatureAtMs != 0)
      boilerAgeMs = static_cast<uint32_t>(millis() - micra.temperatureAtMs) / 1000 * 1000;
    delta.field("laMarzocco.freshnessPolicy", "\"%s\"",
                micra.connectionFreshness ? "connection" : "time");
    delta.field("laMarzocco.freshnessMs",
                static_cast<unsigned long>(la_marzocco_timing::kStateFreshnessMs));
    delta.field("laMarzocco.powerSource", "\"%s\"", laMarzoccoPowerSourceName(micra.powerSource));
    // Settings owns these four while subscribed; compatibility mode has no
    // Settings stream, so the slots stay and only their emission is skipped.
    delta.skipNext = session.settingsOn;
    delta.field("laMarzocco.phase", "\"%s\"", laMarzoccoPhaseName(micra.phase));
    delta.field("laMarzocco.temperatureState", "\"%s\"", laMarzoccoTemperatureStateName(micra.temperatureState));
    delta.field("laMarzocco.temperatureError", "\"%s\"", laMarzoccoErrorName(micra.temperatureError));
    char safeSerial[LA_MARZOCCO_SERIAL_CAPACITY * 2] = {};
    { TaskLockGuard lock(dataMux_);
      sanitizeJsonEmbed(settings_.laMarzocco.selectedSerial, safeSerial, sizeof(safeSerial)); }
    // The account and machine names ride the Home stream; this page composes
    // them with its own report.
    delta.skipNext = session.settingsOn;
    delta.field("laMarzocco.selectedSerial", "\"%s\"", safeSerial);
    const LaMarzoccoCloudCall call = machineIntegrationCloudCall();
    if (call.api == nullptr)
      delta.field("laMarzocco.cloudCall", "null");
    else
      delta.field("laMarzocco.cloudCall",
                  "{\"api\":\"%s\",\"method\":\"%s\",\"result\":\"%s\","
                  "\"startedAtUtcSec\":%lu,\"durationMs\":%lu,"
                  "\"httpStatus\":%u,\"transportStatus\":%ld}",
                  call.api, call.method, call.result,
                  static_cast<unsigned long>(call.startedAtUtcSec),
                  static_cast<unsigned long>(call.durationMs),
                  static_cast<unsigned>(call.httpStatus),
                  static_cast<long>(call.transportStatus));
    const LaMarzoccoBleStatus link = machineIntegrationBleStatus();
    delta.field("laMarzocco.bluetooth",
                "{\"state\":\"%s\",\"error\":\"%s\",\"code\":%ld,\"readAtUtcSec\":%lu,"
                "\"token\":%s,\"address\":%s,\"rssi\":%d,"
                "\"command\":\"%s\",\"commandResult\":\"%s\",\"commandAtUtcSec\":%lu,"
                "\"links\":%lu,\"failures\":%lu,\"cloudUpAttempts\":%lu,\"scaleWaits\":%lu}",
                laMarzoccoBleStateName(link.state), laMarzoccoBleErrorName(link.error),
                static_cast<long>(link.code), static_cast<unsigned long>(link.readAtUtcSec),
                link.tokenPresent ? "true" : "false", link.addressKnown ? "true" : "false",
                static_cast<int>(link.rssi), link.command, link.commandResult,
                static_cast<unsigned long>(link.commandAtUtcSec), static_cast<unsigned long>(link.links),
                static_cast<unsigned long>(link.failures), static_cast<unsigned long>(link.cloudUpAttempts),
                static_cast<unsigned long>(link.scaleWaits));
    const LaMarzoccoBleTestStatus test = machineIntegrationBleTestStatus();
    delta.field("laMarzocco.bleTest",
                "{\"action\":\"%s\",\"running\":%s,\"result\":\"%s\",\"durationMs\":%lu,\"power\":\"%s\"}",
                laMarzoccoBleTestName(test.test), test.running ? "true" : "false", test.result,
                static_cast<unsigned long>(test.durationMs), test.power);
  }
#endif
  {
    // Companion: the pairing, its link, the relay and (Linea Micra) the La
    // Marzocco route details. The fields the shared header paints — identity,
    // link and, on Micra, the route — ride the Home stream instead; the page
    // merges them with this report.
    CompanionSnapshot companion;
    companionSnapshot(companion);
    linkAgeS = companion.linkAgeS;
    logFlushS = companion.logFlushS;
    archiveSyncS = companion.archiveSyncS;
    pushLastS = companion.pushLastS;
    delta.field("companion.address", "\"%s\"", companion.address);
    delta.field("companion.version", "\"%s\"", companion.version);
    delta.field("companion.protocol", static_cast<unsigned long>(companion.protocol));
    delta.field("companion.reconnects", static_cast<unsigned long>(companion.reconnects));
    delta.field("companion.authFailures", static_cast<unsigned long>(companion.authFailures));
    delta.field("companion.ui", bool(companion.ui));
    delta.field("companion.log", bool(companion.logSwitch));
    delta.field("companion.logCursor", static_cast<unsigned long>(companion.logCursor));
    delta.field("companion.logGaps", static_cast<unsigned long>(companion.logGaps));
    delta.field("companion.archiveSwitch", bool(companion.archiveSwitch));
    delta.field("companion.bcSwitch", bool(companion.bcSwitch));
    delta.field("companion.pushWanted", bool(companion.pushWanted));
    delta.field("companion.pushSent", static_cast<unsigned long>(companion.pushSent));
    delta.field("companion.pushSkipped", static_cast<unsigned long>(companion.pushSkipped));
    delta.field("companion.pushLastId", static_cast<unsigned long>(companion.pushLastId));
    delta.field("companion.pushSkip", "\"%s\"", companion.pushSkip);
    delta.field("companion.relay", "\"%s\"", companion.relayReady ? "ready" : "down");
    delta.field("companion.relayRejects", static_cast<unsigned long>(companion.relayRejects));
#if OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION == OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION_LA_MARZOCCO_CLOUD
    delta.field("companion.reason", "\"%s\"", companion.reason);
    delta.field("companion.lm", bool(companion.lmSwitch));
    delta.field("companion.upstream", bool(companion.upstream));
    delta.field("companion.routeSwitches", static_cast<unsigned long>(companion.routeSwitches));
    delta.field("companion.commands", static_cast<unsigned long>(companion.commands));
#endif
  }
  // Event-driven sections migrated from the REST diagnostic payload; paths
  // keep their REST names so the shared painters apply unchanged.
  const auto &config = control.config;
  const auto timeStatus = g_wallClock.snapshot(now);
  int16_t timezoneOffset = 0, lastSyncTimezoneOffset = 0;
  const bool timezoneOffsetKnown = timeStatus.utcSec != 0 &&
      timeZoneOffsetAtOrUtc(config.timezoneId, timeStatus.utcSec, timezoneOffset);
  const bool lastSyncOffsetKnown = timeStatus.lastSyncUtcSec != 0 &&
      timeZoneOffsetAtOrUtc(config.timezoneId, timeStatus.lastSyncUtcSec,
                            lastSyncTimezoneOffset);
  delta.field("config.serialLogLevel", "\"%s\"",
              logLevelName(serialLogLevelFromRuntime(config)));
  delta.field("config.ringRetainLogLevel", "\"%s\"",
              logLevelName(static_cast<LogLevel>(config.ringRetainLogLevel)));
  delta.field("config.timezoneOffsetKnown", bool(timezoneOffsetKnown));
  delta.field("config.timezoneResolution", "\"%s\"",
              timeZoneResolution(config.timezoneId, timeStatus.utcSec));
  delta.field("config.lastSyncAppliedTimezoneOffsetMinutes", "%d",
              static_cast<int>(lastSyncTimezoneOffset));
  delta.field("config.lastSyncOffsetKnown", bool(lastSyncOffsetKnown));
  delta.field("maintenance.active", bool(control.maintenanceLeaseActive));
  delta.field("maintenance.leaseId", static_cast<unsigned long>(control.maintenanceLeaseId));
  delta.field("maintenance.persistPending", bool(control.configPersistPending));
  delta.field("maintenance.persistFailed", bool(control.configPersistFailed));
  delta.field("time.state", "\"%s\"", timeSyncStateName(timeStatus.state));
  char safeServer[80] = {};
  sanitizeJsonEmbed(timeStatus.activeServer, safeServer, sizeof(safeServer));
  delta.field("time.activeServer", "\"%s\"", safeServer);
  delta.field("time.lastSyncUtcSec", static_cast<unsigned long>(timeStatus.lastSyncUtcSec));
  char safeStaSsid[80] = {}, safeApSsid[80] = {};
  sanitizeJsonEmbed(network.iface.staSsid, safeStaSsid, sizeof(safeStaSsid));
  sanitizeJsonEmbed(network.iface.apSsid, safeApSsid, sizeof(safeApSsid));
  delta.field("network.apActive", bool(network.apActive));
  delta.field("network.apSsid", "\"%s\"", safeApSsid);
  delta.field("network.apIp", "\"%s\"", network.iface.apIp);
  delta.field("network.wifiConfigured", bool(network.wifiConfigured));
  delta.field("network.ssid", "\"%s\"", safeStaSsid);
  delta.field("network.staState", "\"%s\"", staStateName(network.staState));
  delta.field("network.wifiPs", "\"%s\"", wifiPsLiveName(network.wifiPs));
  delta.field("network.wifiCoex", "\"%s\"", rfCoexPreferenceName(network.wifiCoex));
  if (network.channel != 0)
    delta.field("network.channel", "%u", static_cast<unsigned>(network.channel));
  else delta.field("network.channel", "null");
  delta.field("network.staIp", "\"%s\"", network.iface.staIp);
  delta.field("network.ipMode", "\"%s\"", staIpModeName(network.staIpMode));
  delta.field("network.configState", "\"%s\"", staConfigStateName(network.staConfigState));
  // Whole seconds: the UI ceils the remaining window for display.
  delta.field("network.confirmRemainingMs",
              static_cast<unsigned long>(network.confirmRemainingMs) / 1000 * 1000);
  {
    const CrashArchiveStatus crash = crashArchiveStatus();
    delta.field("crashCount", "%u", static_cast<unsigned>(crash.count));
    delta.field("crashState", "%u", static_cast<unsigned>(crash.state));
  }
  delta.field("serial.io4", "\"%s\"",
              usbConsoleIo4StateId(control.usbConsoleIo4Closed));
  delta.field("serial.state", "\"%s\"", usbSerialStateId(control.usbSerialEnableSource));
  delta.field("compileFlags.buzzer", "\"%s\"", compiledBuzzerModeId());
  delta.field("compileFlags.remoteMachineControl",
              bool(REMOTE_MACHINE_CONTROL_ENABLED));
  delta.field("compileFlags.arch", "\"%s\"", FW_BOARD_ARCH_STRING);
  delta.field("compileFlags.hardwareProfile", "\"%s\"", FW_HARDWARE_COMPAT);
  delta.field("compileFlags.machineProfile", "\"%s\"", FW_MACHINE_COMPAT);
  delta.field("compileFlags.machineBrand", "\"%s\"", OPEN_BREW_BY_WEIGHT_MACHINE_BRAND);
  delta.field("compileFlags.machineModel", "\"%s\"", OPEN_BREW_BY_WEIGHT_MACHINE_MODEL);
  delta.field("compileFlags.release", FW_UPDATE_REPOSITORY[0] != '\0');
  delta.field("compileFlags.idf", "\"%s\"", compiledIdfVersion());
  delta.field("compileFlags.optimization", "\"%s\"", compiledOptimizationId());
  {
    // Static within a boot; one unit-hash blob replaces the REST array.
    size_t used = 0;
    g_work->historyJson[used++] = '[';
    for (uint8_t i = 0; i < control.resetHistoryCount; ++i) {
      const int n = snprintf(g_work->historyJson + used,
                             NetworkWorkBuf::kHistoryJson - used,
                             "%s{\"reason\":\"%s\",\"uptimeMs\":%lu}",
                             i ? "," : "",
                             safetyResetReasonName(control.resetHistory[i].reasonCode),
                             static_cast<unsigned long>(control.resetHistory[i].uptimeMs));
      if (n < 0 || static_cast<size_t>(n) >= NetworkWorkBuf::kHistoryJson - used) break;
      used += static_cast<size_t>(n);
    }
    g_work->historyJson[used++] = ']';
    g_work->historyJson[used] = '\0';
    delta.field("resetHistory", "%s", g_work->historyJson);
  }
  {
    // Guard state machines are event-driven; countdowns hash at whole-second
    // (whole-minute cooldown) resolution so they tick no faster than the
    // display while transitions still land within one dispatch.
    // The guard switches are the Home config.* and noScaleShotGuard.* paths;
    // shared readings (stop weight, early target) have one slot each.
    const bool scaleUsable = control.scaleAvailable &&
        control.weightStreamState == WeightStreamState::FRESH;
    const bool lastShotCupRemoved = control.lastShot.valid &&
        control.lastShot.endReason == EndReason::CUP_REMOVED;
    delta.field("guards.scaleUsable", bool(scaleUsable));
    delta.field("guards.lastShotCupRemoved", bool(lastShotCupRemoved));
    delta.field("guards.targetReachedEarly", bool(control.cycleTargetReachedEarly));
    delta.field("guards.activeStopWeightG", static_cast<float>(control.cycleActiveStopWeightG));
    delta.field("guards.noScale.hold", bool(control.noScaleShotGuardHold));
    delta.field("guards.noScale.cooldownRemainingMs",
                static_cast<unsigned long>(control.noScaleShotGuardCooldownRemainingMs) / 60000 * 60000);
    delta.field("guards.noScale.scaleWasAvailable",
                bool(control.noScaleShotGuardScaleWasAvailable));
    delta.field("guards.atm.armed", bool(control.cycleAutoToManualGuardArmed));
    delta.field("guards.atm.enforced", bool(control.cycleAutoToManualGuardEnforced));
    delta.field("guards.atm.remainingMs",
                static_cast<unsigned long>(control.cycleAutoToManualGuardRemainingMs) / 1000 * 1000);
    delta.field("guards.slowExtraction.extended", bool(control.cycleSlowExtractionExtended));
    delta.field("guards.fastExtraction.extended", bool(control.cycleExtractionExtended));
    delta.field("guards.fastExtraction.minBbwBrewTimeRemainingMs",
                static_cast<unsigned long>(control.cycleMinBbwBrewTimeRemainingMs) / 1000 * 1000);
    delta.field("guards.accidentalTouch.holding", bool(control.cycleAccidentalTouchHolding));
    delta.field("guards.accidentalTouch.phase", "\"%s\"",
                accidentalTouchPhaseName(static_cast<AccidentalTouchPhase>(control.cycleAccidentalTouchPhase)));
    delta.field("guards.accidentalTouch.class", "\"%s\"",
                accidentalTouchClassName(static_cast<AccidentalTouchClass>(control.cycleAccidentalTouchClass)));
    delta.field("guards.accidentalTouch.pendingCount", "%u",
                static_cast<unsigned>(control.cycleAccidentalTouchPendingCount));
    delta.field("guards.cupProtection.startHold", bool(control.cupStartGuardHold));
    delta.field("guards.cupProtection.removedPending", bool(control.cycleCupRemovedPending));
    delta.field("guards.cupProtection.bbwProtectionActive",
                bool(control.cycleBbwProtectionEnabled && !control.cycleBbwProtectionEnded));
    delta.field("guards.cupProtection.bbwProtectionEnded", bool(control.cycleBbwProtectionEnded));
  }
  if (!delta.ok || !statusJsonAppend(&delta.used, "}}")) return false;
  if (delta.changed) {
    if (!sendUiStreamFrame(session, delta.used, session.diagResync)) return false;
    if (session.diagResync) return true;
  }
  if (slow) {
    // Sampled telemetry: one gate, one frame, evaluation at poll cost.
    HomeStreamDelta telemetry{hashes.diagHashes, UiStreamFingerprints::kDiagFields,
                              delta.index, 0, 0, initial};
    telemetry.ok = statusJsonAppend(&telemetry.used, "{\"type\":\"diagnostic\",\"changes\":{");
    // Whole seconds: the uptime renderer shows seconds.
    telemetry.field("health.uptimeMs", static_cast<unsigned long>(control.uptimeMs) / 1000 * 1000);
    telemetry.field("health.loopMaxGapMs", static_cast<unsigned long>(control.loopMaxGapMs));
    telemetry.field("health.minimumFreeHeapBytes",
                    static_cast<unsigned long>(control.minimumFreeHeapBytes));
    telemetry.field("health.largestFreeHeapBlockBytes",
                    static_cast<unsigned long>(control.largestFreeHeapBlockBytes));
    telemetry.field("health.psramSizeBytes", static_cast<unsigned long>(control.psramSizeBytes));
    telemetry.field("health.psramFreeBytes", static_cast<unsigned long>(control.psramFreeBytes));
    telemetry.field("health.psramLargestFreeBlockBytes",
                    static_cast<unsigned long>(control.psramLargestFreeBlockBytes));
    telemetry.field("safety.resetReasonCode", static_cast<unsigned long>(control.resetReasonCode));
    telemetry.field("companion.linkAgeS", "%ld", static_cast<long>(linkAgeS));
    telemetry.field("companion.logFlushS", "%ld", static_cast<long>(logFlushS));
    telemetry.field("companion.archiveSyncS", "%ld", static_cast<long>(archiveSyncS));
    telemetry.field("companion.pushLastS", "%ld", static_cast<long>(pushLastS));
    telemetry.field("scale.lastDisconnect.summary", "\"%s\"", disconnectSummary);
    {
      const NetworkHeapTelemetrySnapshot networkHeap = heapTelemetrySnapshot();
      const HeapLifecycleAggregate webhookHeap = webhooks_.heapTelemetry();
#if OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION == OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION_LA_MARZOCCO_CLOUD
      const HeapLifecycleAggregate laMarzoccoHeap = machineIntegrationHeapTelemetry();
#else
      const HeapLifecycleAggregate laMarzoccoHeap = {};
#endif
      char heapSummary[224] = {};
      snprintf(heapSummary, sizeof(heapSummary),
               "blocks allocated/free %lu/%lu frag %u/1000; "
               "HTTP %ld/%ld WiFi %ld/%ld OTA %ld/%ld webhooks %ld/%ld La Marzocco TLS %ld/%ld",
               static_cast<unsigned long>(control.internalHeapAllocatedBlocks),
               static_cast<unsigned long>(control.internalHeapFreeBlocks),
               static_cast<unsigned>(control.internalHeapFragmentationPermille),
               static_cast<long>(networkHeap.http.lastDelta.largestBlock),
               static_cast<long>(networkHeap.http.worstLargestDelta),
               static_cast<long>(networkHeap.wifi.lastDelta.largestBlock),
               static_cast<long>(networkHeap.wifi.worstLargestDelta),
               static_cast<long>(networkHeap.ota.lastDelta.largestBlock),
               static_cast<long>(networkHeap.ota.worstLargestDelta),
               static_cast<long>(webhookHeap.lastDelta.largestBlock),
               static_cast<long>(webhookHeap.worstLargestDelta),
               static_cast<long>(laMarzoccoHeap.lastDelta.largestBlock),
               static_cast<long>(laMarzoccoHeap.worstLargestDelta));
      telemetry.field("health.heap", "\"%s\"", heapSummary);
    }
    const auto &hwmon = control.hwmon;
    telemetry.field("health.hwmon.cpuLoad5s", "%.2f",
                    static_cast<double>(hwmon.cpuLoad5s));
    telemetry.field("health.hwmon.cpuLoad1m", "%.2f",
                    static_cast<double>(hwmon.cpuLoad1m));
    telemetry.field("health.hwmon.cpuLoad5m", "%.2f",
                    static_cast<double>(hwmon.cpuLoad5m));
    telemetry.field("health.hwmon.cpu0Busy", "%.2f",
                    static_cast<double>(hwmon.cpu0Busy));
    telemetry.field("health.hwmon.cpu1Busy", "%.2f",
                    static_cast<double>(hwmon.cpu1Busy));
    telemetry.field("health.hwmon.cpuLoadValid", bool(hwmon.cpuLoadValid));
    telemetry.field("health.hwmon.cpuMhz", static_cast<unsigned long>(hwmon.cpuMhz));
    telemetry.field("health.hwmon.tempValid", bool(hwmon.tempValid));
    telemetry.field("health.hwmon.tempC", "%.1f",
                    static_cast<double>(hwmon.tempC));
    telemetry.field("health.hwmon.tempPeakC", "%.1f",
                    static_cast<double>(hwmon.tempPeakC));
    telemetry.field("health.hwmon.ramTotalBytes", static_cast<unsigned long>(hwmon.ramTotalBytes));
    telemetry.field("health.hwmon.ramUsedBytes", static_cast<unsigned long>(hwmon.ramUsedBytes));
    telemetry.field("health.hwmon.ramFreeBytes", static_cast<unsigned long>(hwmon.ramFreeBytes));
    telemetry.field("health.hwmon.psramEccErrors",
                    static_cast<unsigned long>(hwmon.psramEccErrors));
    // Boot constants: fingerprinted once, so they reach the wire only in the
    // per-connection snapshot frame.
    telemetry.field("health.hwmon.flashReadMode", "\"%s\"", flashReadModeName());
    telemetry.field("health.hwmon.flashReadModeBuilt", "\"%s\"",
                    flashReadModeBuiltName());
    // PSRAM clock only when PSRAM came up; a dead divider would lie.
    telemetry.field("health.hwmon.flashMhz",
                    static_cast<unsigned long>(flashClockMhz()));
    telemetry.field("health.hwmon.psramMhz",
                    static_cast<unsigned long>(
                        control.psramSizeBytes ? psramClockMhz() : 0U));
    telemetry.field("health.hwmon.psramMode", "\"%s\"", psramModeName());
    telemetry.field("health.hwmon.psramEcc", psramEccEnabled());
    // Steady-state RSSI sits behind the 1 s sampler; 4 s display matches the
    // retired poll. Link edges still land immediately via the EVENT fields.
    if (network.staLinkMetricsValid)
      telemetry.field("network.rssi", "%d", static_cast<int>(network.staRssi));
    else telemetry.field("network.rssi", "null");
    if (network.staLinkMetricsValid)
      telemetry.field("network.signalQualityPct", "%u",
                      static_cast<unsigned>(network.staSignalQualityPct));
    else telemetry.field("network.signalQualityPct", "null");
    telemetry.field("network.apClients", "%u",
                    static_cast<unsigned>(network.apClients));
    {
      const NvsDiagnosticSnapshot nvs = captureNvsDiagnostics();
      size_t used = 0;
      const int n = snprintf(g_work->historyJson, NetworkWorkBuf::kHistoryJson,
                       "{\"statsValid\":%s,\"layoutExpected\":%s,"
                       "\"partitionBytes\":%lu,\"usedEntries\":%lu,"
                       "\"availableEntries\":%lu,\"freeEntries\":%lu,"
                       "\"totalEntries\":%lu,\"namespaces\":%lu,"
                       "\"failures\":%lu,\"flashIoLockTimeouts\":%lu,"
                       "\"lastFailure\":",
                       nvs.statsValid ? "true" : "false",
                       nvs.partitionBytes == EXPECTED_NVS_PARTITION_BYTES ? "true" : "false",
                       static_cast<unsigned long>(nvs.partitionBytes),
                       static_cast<unsigned long>(nvs.usedEntries),
                       static_cast<unsigned long>(nvs.availableEntries),
                       static_cast<unsigned long>(nvs.freeEntries),
                       static_cast<unsigned long>(nvs.totalEntries),
                       static_cast<unsigned long>(nvs.namespaceCount),
                       static_cast<unsigned long>(nvs.failureCount),
                       static_cast<unsigned long>(flashIoLockTimeouts()));
      if (n > 0 && static_cast<size_t>(n) < NetworkWorkBuf::kHistoryJson)
        used = static_cast<size_t>(n);
      if (nvs.lastFailure.present) {
        snprintf(g_work->historyJson + used, NetworkWorkBuf::kHistoryJson - used,
                 "{\"subsystem\":\"%s\",\"operation\":\"%s\",\"errorName\":\"%s\"}}",
                 nvsSubsystemName(nvs.lastFailure.subsystem),
                 nvsOperationName(nvs.lastFailure.operation),
                 nvsErrorName(nvs.lastFailure.errorCode));
      } else {
        snprintf(g_work->historyJson + used, NetworkWorkBuf::kHistoryJson - used, "null}");
      }
      telemetry.field("nvs", "%s", g_work->historyJson);
    }
#if OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION == OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION_LA_MARZOCCO_CLOUD
    {
      const LaMarzoccoWebSocketStatus ws = machineIntegrationWebSocketStatus();
      char safeReason[48] = {};
      sanitizeJsonEmbed(ws.reason, safeReason, sizeof(safeReason));
      telemetry.field("laMarzocco.sampleAgeMs", static_cast<unsigned long>(sampleAgeMs));
      telemetry.field("laMarzocco.boiler.sampleAgeMs", static_cast<unsigned long>(boilerAgeMs));
      // Whole seconds: the UI derives ages from nowMs locally.
      telemetry.field("laMarzocco.websocket.nowMs", static_cast<unsigned long>(now) / 1000 * 1000);
      telemetry.field("laMarzocco.websocket.state", "\"%s\"", laMarzoccoSocketStateName(ws.state));
      telemetry.field("laMarzocco.websocket.reason", "\"%s\"", safeReason);
      telemetry.field("laMarzocco.websocket.subscribed", bool(ws.subscribed));
      telemetry.field("laMarzocco.websocket.live", bool(ws.live));
      telemetry.field("laMarzocco.websocket.machineConnectedKnown", bool(ws.machineConnectedKnown));
      telemetry.field("laMarzocco.websocket.machineConnected", bool(ws.machineConnected));
      telemetry.field("laMarzocco.websocket.messageAtMs", "%u",
                      static_cast<unsigned>(ws.messageAtMs));
      telemetry.field("laMarzocco.websocket.powerAtMs", "%u",
                      static_cast<unsigned>(ws.powerAtMs));
      telemetry.field("laMarzocco.websocket.pongAtMs", "%u",
                      static_cast<unsigned>(ws.pongAtMs));
      telemetry.field("laMarzocco.websocket.retryRemainingMs", "%u",
                      static_cast<unsigned>(!ws.retryAtMs || tickReached(now, ws.retryAtMs) ? 0 : ws.retryAtMs - now));
      telemetry.field("laMarzocco.websocket.rxBytes", "%llu",
                      static_cast<unsigned long long>(ws.receiveBytes));
      telemetry.field("laMarzocco.websocket.txBytes", "%llu",
                      static_cast<unsigned long long>(ws.transmitBytes));
      telemetry.field("laMarzocco.websocket.rxBytesPerSecond", "%u",
                      static_cast<unsigned>(ws.receivePerSecond));
      telemetry.field("laMarzocco.websocket.txBytesPerSecond", "%u",
                      static_cast<unsigned>(ws.transmitPerSecond));
      telemetry.field("laMarzocco.websocket.rxBytesPerMinute", "%u",
                      static_cast<unsigned>(ws.receivePerMinute));
      telemetry.field("laMarzocco.websocket.txBytesPerMinute", "%u",
                      static_cast<unsigned>(ws.transmitPerMinute));
      telemetry.field("laMarzocco.websocket.messages", "%u",
                      static_cast<unsigned>(ws.messages));
      telemetry.field("laMarzocco.websocket.errors", "%u",
                      static_cast<unsigned>(ws.errors));
      telemetry.field("laMarzocco.websocket.plannedConnections", "%u",
                      static_cast<unsigned>(ws.plannedConnections));
      telemetry.field("laMarzocco.websocket.unexpectedConnections", "%u",
                      static_cast<unsigned>(ws.unexpectedConnections));
      telemetry.field("laMarzocco.websocket.retainedBytes", "%u",
                      static_cast<unsigned>(ws.retainedBytes));
      telemetry.field("laMarzocco.websocket.stoppedLatencyMs", "%u",
                      static_cast<unsigned>(ws.stoppedLatencyMs));
      telemetry.field("laMarzocco.websocket.maxStoppedLatencyMs", "%u",
                      static_cast<unsigned>(ws.maxStoppedLatencyMs));
      telemetry.field("laMarzocco.websocket.allocationFailures", "%u",
                      static_cast<unsigned>(ws.allocationFailures));
      telemetry.field("laMarzocco.websocket.connectFreeDelta", "%ld",
                      static_cast<long>(ws.heap.lastDelta.freeBytes));
      telemetry.field("laMarzocco.websocket.connectLargestDelta", "%ld",
                      static_cast<long>(ws.heap.lastDelta.largestBlock));
      telemetry.field("laMarzocco.websocket.stopFreeDelta", "%ld",
                      static_cast<long>(ws.stopHeap.lastDelta.freeBytes));
      telemetry.field("laMarzocco.websocket.stopLargestDelta", "%ld",
                      static_cast<long>(ws.stopHeap.lastDelta.largestBlock));
      telemetry.field("laMarzocco.websocket.cleaningAtMs", "%u",
                      static_cast<unsigned>(ws.cleaningAtMs));
    }
#endif
    if (!telemetry.ok || !statusJsonAppend(&telemetry.used, "}}")) return false;
    if (telemetry.changed) {
      if (!sendUiStreamFrame(session, telemetry.used, session.diagResync)) return false;
      if (session.diagResync) return true;
    }
    // Task profiler and scale profile: verbatim REST builders on their own
    // fingerprinted frames (the record-stream no-change contract).
    {
      if (callbacks_.copyTaskProfiler != nullptr)
        callbacks_.copyTaskProfiler(g_work->taskProfiler);
      else
        g_work->taskProfiler = TaskProfilerSnapshot{};
      size_t used = 0;
      if (!statusJsonAppend(&used, "{\"type\":\"diagnostic\",\"changes\":{") ||
          !statusJsonAppendTaskProfiler(&used, g_work->taskProfiler) ||
          !statusJsonAppend(&used, "}}"))
        return false;
      const uint32_t fingerprint = crc32Update(0xFFFFFFFFU,
          reinterpret_cast<const uint8_t *>(g_work->statusJson), used);
      if (initial || fingerprint != session.diagTasksFingerprint) {
        if (!sendUiStreamFrame(session, used, session.diagResync)) return false;
        if (session.diagResync) return true;
        session.diagTasksFingerprint = fingerprint;
      }
    }
    {
      ScaleProfilerStatus scaleProfile{};
      if (callbacks_.copyScaleProfilerStatus != nullptr)
        callbacks_.copyScaleProfilerStatus(scaleProfile);
      size_t used = 0;
      if (!statusJsonAppend(&used, "{\"type\":\"diagnostic\",\"changes\":{") ||
          !statusJsonAppendScaleProfiler(&used, scaleProfile) ||
          !statusJsonAppend(&used, "}}"))
        return false;
      const uint32_t fingerprint = crc32Update(0xFFFFFFFFU,
          reinterpret_cast<const uint8_t *>(g_work->statusJson), used);
      if (initial || fingerprint != session.diagProfileFingerprint) {
        if (!sendUiStreamFrame(session, used, session.diagResync)) return false;
        if (session.diagResync) return true;
        session.diagProfileFingerprint = fingerprint;
      }
    }
    // Audit latch + durable window: fingerprinted frame in its own fragment.
    if (!sendAuditDiagFrame(session, initial)) return false;
    session.diagSlowAtMs = now;
  }
  session.diagBoot = control.bootId;
  session.diagResync = false;
  return true;
}

// Serial-log view subscription: a cheap ring watermark gates the page copy,
// so an idle log costs one mutex-protected sequence read per dispatch. Frames
// reuse the retired REST log payload shape (minus chunked delivery); hasMore
// pages the backlog across dispatches and a cursor reset refills from the
// oldest retained event so the client rebuilds its view without a round trip.
__attribute__((optimize("Os")))
bool OpenBrewByWeightNetwork::sendLogStream(UiStreamSession &session,
                                       const ControlStatusSnapshot &control) {
  uiStreamSendKind = "log";
  const uint32_t latest =
      callbacks_.debugLogLatestSequence ? callbacks_.debugLogLatestSequence() : 0;
  if (!session.logPush && latest == session.logAfter) return true;
  NetworkWorkBuf &work = *g_work;
  const size_t count = callbacks_.copyDebugEvents(
      session.logAfter, work.logBatch, LOG_BATCH_SIZE, &work.logMetadata);
  uint32_t lastSequence = session.logAfter;
  size_t used = 0;
  if (!statusJsonAppend(&used,
          "{\"v\":1,\"type\":\"log\",\"bootId\":%lu,"
          "\"historyOverwritten\":%lu,\"missedEvents\":%lu,"
          "\"serialDropped\":%lu,"
          "\"cursorInvalid\":%s,\"events\":[",
          static_cast<unsigned long>(control.bootId),
          static_cast<unsigned long>(work.logMetadata.historyOverwritten),
          static_cast<unsigned long>(work.logMetadata.missedEvents),
          static_cast<unsigned long>(work.logMetadata.serialDropped),
          work.logMetadata.cursorInvalid ? "true" : "false"))
    return false;
  bool budgetFull = false;
  for (size_t index = 0; index < count && !budgetFull; ++index) {
    const DebugEvent &event = work.logBatch[index];
    int16_t eventOffset = 0;
    if (event.wallSec != 0)
      (void)timeZoneOffsetAtOrUtc(control.config.timezoneId, event.wallSec,
                                  eventOffset);
    char text[128];
    formatDebugEventMessage(event, text, sizeof(text), FW_VERSION);
    escapeJsonString(text, work.jsonItem, NetworkWorkBuf::kJsonItem);
    // Append-only budget: an event that no longer fits ends this frame and
    // resumes on the next dispatch (logPush stays armed).
    if (used + strlen(work.jsonItem) + 256 > kUiStreamFrameBudget) {
      budgetFull = true;
      break;
    }
    if (!statusJsonAppend(&used,
            "%s{\"sequence\":%lu,\"atMs\":%lu,\"wallSec\":%lu,"
            "\"localSec\":%lu,\"level\":\"%s\",\"category\":\"%s\","
            "\"message\":\"%s\"}",
            index == 0 ? "" : ",",
            static_cast<unsigned long>(event.sequence),
            static_cast<unsigned long>(event.atMs),
            static_cast<unsigned long>(event.wallSec),
            static_cast<unsigned long>(event.wallSec) + static_cast<int32_t>(eventOffset) * 60,
            logLevelName(event.level), debugCategoryName(event.category),
            work.jsonItem)) {
      return false;
    }
    lastSequence = event.sequence;
  }
  const bool more = budgetFull || work.logMetadata.hasMore;
  if (!statusJsonAppend(&used, "],\"hasMore\":%s}", more ? "true" : "false")) return false;
  bool deferred = false;
  if (!sendUiStreamFrame(session, used, deferred)) return false;
  if (deferred) return true;
  session.logAfter = work.logMetadata.cursorInvalid ? 0 : lastSequence;
  session.logPush = more;
  return true;
}
