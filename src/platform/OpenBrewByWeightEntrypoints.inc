// Entry points: app_main starts the control task, which runs setup() once
// and then loop().
// ---------------------------------------------------------------------------

bool usbConsoleJumperPresent() {
  if (!USB_CONSOLE_JUMPER_PRESENT) {
    return false;
  }
  pinMode(USB_CONSOLE_GPIO, INPUT_PULLUP);
  return digitalRead(USB_CONSOLE_GPIO) == USB_CONSOLE_ACTIVE_LEVEL;
}

void serviceHealthProfiler(uint32_t now) {
  const HealthProfilerRequest profiler =
      healthProfilerRequest.exchange(HealthProfilerRequest::NONE,
                                     std::memory_order_acq_rel);
  if (profiler == HealthProfilerRequest::START) {
    (void)taskProfiler.start(now);
  } else if (profiler == HealthProfilerRequest::STOP) {
    (void)taskProfiler.stop(now);
  }
  taskProfiler.service(now);
}

// Bounded capture-context snapshot taken when a recording starts. Only
// lock-protected snapshots are read; control characters are stripped so user
// text can never inject extra TXT lines.
uint32_t composeScaleProfileContext(char *text, size_t capacity) {
  if (text == nullptr || capacity == 0) return 0;
  // The ~7.4 KiB snapshot fits neither the 4 KiB health stack (it overflowed
  // into adjacent heap TCBs; see
  // docs/audits/2026-10-02-scale-profile-start-panic.md) nor the internal-DRAM
  // budget as a static, so stage it in PSRAM for this once-per-Start call.
  // An empty context is the accepted degradation when PSRAM is exhausted.
  auto *control = static_cast<ControlStatusSnapshot *>(allocExternal(
      sizeof(ControlStatusSnapshot)));
  if (control == nullptr) return 0;
  copyControlStatus(*control);
  const ScaleLinkSnapshot link = getScaleLinkSnapshot();
  int used = snprintf(text, capacity,
                      "firmware=%s\nboard=%s\nmachine=%s / %s\n", FW_VERSION,
                      OPEN_BREW_BY_WEIGHT_HARDWARE_PROFILE_ID,
                      OPEN_BREW_BY_WEIGHT_MACHINE_BRAND, OPEN_BREW_BY_WEIGHT_MACHINE_MODEL);
  if (used > 0 && static_cast<size_t>(used) < capacity) {
    used += snprintf(text + used, capacity - used, "scale=%s name=%s\n",
                     link.protocolName, link.shotScaleName);
  }
  if (used > 0 && static_cast<size_t>(used) < capacity) {
    used += snprintf(
        text + used, capacity - used,
        "settings=goalG:%.1f offsetG:%.2f autoTare:%d autoRetare:%d cupProt:%d "
        "stopIfRemoved:%d requireCup:%d touch:%d graceMs:%lu dripMs:%lu/%u/%u\n",
        static_cast<double>(goalWeightDgToGrams(control->config.goalWeightDg)),
        static_cast<double>(control->config.weightOffsetG),
        control->config.autoTare ? 1 : 0, control->config.autoRetare ? 1 : 0,
        control->config.cupProtectionEnabled ? 1 : 0,
        control->config.stopIfCupRemoved ? 1 : 0,
        control->config.requireCupToStart ? 1 : 0,
        control->config.avoidAccidentalTouchEnabled ? 1 : 0,
        static_cast<unsigned long>(control->config.postTareBaselineGraceMs),
        static_cast<unsigned long>(control->config.dripDelayMs),
        static_cast<unsigned>(control->config.dripSettleMs),
        static_cast<unsigned>(control->config.dripMaxWaitMs));
  }
  if (used > 0 && static_cast<size_t>(used) < capacity) {
    snprintf(text + used, capacity - used,
             "state=cupPresent:%d weightControl:%d\n",
             control->cupPresent ? 1 : 0,
             static_cast<int>(control->weightControlState));
  }
  heapCapsFree(control);
  for (char *c = text; *c != '\0'; ++c) {
    // Keep newlines: the TXT emitter controls line boundaries and splits on
    // them. Strip every other control character.
    if (*c != '\n' &&
        (static_cast<unsigned char>(*c) < 0x20 || *c == 0x7f)) {
      *c = ' ';
    }
  }
  return g_wallClock.synced() ? g_wallClock.nowUtcSec(millis()) : 0;
}

// The in-flight shot trace of the boot that crashed (header fields only).
void recoverShotTraceAtBoot(uint32_t resetReason) {
  uint32_t interruptedBootId = 0;
  if (shotTrace().recoverAtBoot(resetReason, interruptedBootId))
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::BOOT,
                         "Shot trace of boot %lu recovered as interrupted, pending verification",
                         static_cast<unsigned long>(interruptedBootId));
}

// Automatic sessions decide once per scale connection and log the outcome to
// the Web UI log. A restart the busy profiler refuses (a download streams, a
// flash step runs) is retried on the next tick; a user request goes first.
void serviceScaleProfiler(uint32_t now) {
  static ScaleProfileAutoSession autoSession;
  ScaleProfilerRequest request = scaleProfileRequest.exchange(
      ScaleProfilerRequest::NONE, std::memory_order_acq_rel);
  ScaleProfileAutoReason decision = ScaleProfileAutoReason::NONE;
  uint32_t connection = 0;
  {
    const ScaleLinkSnapshot link = getScaleLinkSnapshot();
    ControlGateSnapshot gate;
    copyControlGate(gate);
    connection = link.connectionGeneration;
    decision = autoSession.observe({.connected = link.state == ScaleLinkState::CONNECTED,
                                    .generation = connection,
                                    .disconnectReason = link.lastDisconnectReason},
                                   scaleProfiler().recording(), gate.activeCycle, now);
  }
  const bool autoOn = scaleProfiler().autoStart();
  const bool restart = autoOn && scaleProfileAutoRestarts(decision) &&
                       request == ScaleProfilerRequest::NONE;
  const uint32_t sessionBefore = restart ? scaleProfiler().status(now).sessionId : 0;
  // A session that saw its scale leave ends there, automatic or not; it
  // repeats each tick until a free tick serves it.
  const bool ended = decision == ScaleProfileAutoReason::ENDED &&
                     request == ScaleProfilerRequest::NONE;
  if (restart) request = ScaleProfilerRequest::RESTART;
  if (ended) request = ScaleProfilerRequest::END;
  const ScaleProfilerWork work = scaleProfiler().service(request, now);
  if (work != ScaleProfilerWork::NONE && !dispatchScaleProfileWork()) {
    scaleProfiler().noteWorkDispatchFailed();
  }
  if (ended)
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::SCALE,
                         "Scale recording stopped: the scale %s",
                         autoSession.downReason() == SCALE_PROFILE_POWER_OFF_REASON
                             ? "switched off" : "has been away for 30 minutes");
  if (decision == ScaleProfileAutoReason::NONE ||
      decision == ScaleProfileAutoReason::ENDED)
    return;
  const unsigned long id = connection;
  if (restart) {
    const ScaleProfilerStatus after = scaleProfiler().status(now);
    const bool started = after.state == ScaleProfilerState::PREPARING ||
                         after.sessionId != sessionBefore;
    if (!started && after.lastError == ScaleProfilerError::BUSY) return;
    if (started)
      serialTraceCategoryf(LogLevel::INFO, DebugCategory::SCALE,
                           "Scale recording started automatically (scale connection "
                           "%lu, reason: %s)", id, scaleProfileAutoReasonName(decision));
    else
      serialTraceCategoryf(LogLevel::WARNING, DebugCategory::SCALE,
                           "Scale recording could not start automatically (scale "
                           "connection %lu): %s", id, scaleProfilerErrorName(after.lastError));
  } else if (autoOn && scaleProfileAutoRestarts(decision)) {
    return;  // A user request went first; decide again on the next tick.
  } else if (decision == ScaleProfileAutoReason::BREWING && autoOn) {
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::SCALE,
                         "Scale recording not restarted: scale connection %lu "
                         "arrived during a brew cycle", id);
  } else if (autoOn) {
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::SCALE,
                         "Scale recording continued across a lost link (scale "
                         "connection %lu, %s)", id,
                         scaleDisconnectReasonDebugName(autoSession.downReason()));
  }
  autoSession.served(connection);
}

// Reads the stack a blocked control loop saved at its last switch-out, the
// way esp_backtrace_print_all_tasks() reads other tasks, but without stalling
// core 1: memory reads only, each frame checked before use, and the read
// counts only if the loop is still blocked, in the iteration that began at
// `started`, with the same saved stack pointer afterwards. Returns why there
// is no read, NONE when there is.
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
LoopStackMiss readBlockedLoopStack(uint32_t started, LoopStackAudit &out) {
  const auto blockedTop = []() -> const void * {
    TaskSnapshot_t snapshot = {};
    return eTaskGetState(controlTaskHandle) == eBlocked &&
                   vTaskGetSnapshot(controlTaskHandle, &snapshot) == pdTRUE
               ? snapshot.pxTopOfStack : nullptr;
  };
  out = LoopStackAudit{};
  if (controlTaskHandle == nullptr) return LoopStackMiss::UNREADABLE;
  const eTaskState state = eTaskGetState(controlTaskHandle);
  if (state == eRunning) return LoopStackMiss::RUNNING;
  if (state == eReady) return LoopStackMiss::READY;
  const void *top = blockedTop();
  if (top == nullptr || !esp_stack_ptr_is_sane(reinterpret_cast<uint32_t>(top)))
    return LoopStackMiss::UNREADABLE;
  const XtExcFrame *saved = static_cast<const XtExcFrame *>(top);
  esp_backtrace_frame_t frame = {static_cast<uint32_t>(saved->pc),
                                 static_cast<uint32_t>(saved->a1),
                                 static_cast<uint32_t>(saved->a0), nullptr};
  bool sane = esp_stack_ptr_is_sane(frame.sp) &&
              esp_ptr_executable(std::bit_cast<void *>(esp_cpu_process_stack_pc(frame.pc)));
  while (sane && out.count < LOOP_STACK_AUDIT_FRAMES) {
    out.frames[out.count++] = esp_cpu_process_stack_pc(frame.pc);
    if (frame.next_pc == 0) break;
    if (out.count == LOOP_STACK_AUDIT_FRAMES) out.flags |= CRASH_FLAG_TRUNCATED;
    else sane = esp_backtrace_get_next_frame(&frame);
  }
  if (!sane) out.flags |= CRASH_FLAG_CORRUPT;
  return out.count > 0 && blockedTop() == top &&
                 controlIterationStartedAtMs.load(std::memory_order_acquire) == started
             ? LoopStackMiss::NONE : LoopStackMiss::UNREADABLE;
}
#else
LoopStackMiss readBlockedLoopStack(uint32_t, LoopStackAudit &) { return LoopStackMiss::RUNNING; }
#endif

// Health task: one read per blocked iteration, LOOP_STACK_CAPTURE_MS into it,
// so the 100 ms task period still catches a loop that blocks past the
// 200 ms limit. A look that reads nothing keeps its reason and is repeated.
constexpr uint32_t LOOP_STACK_CAPTURE_MS = 100;
void serviceLoopStackCapture() {
  const uint32_t started = controlIterationStartedAtMs.load(std::memory_order_acquire);
  if (started == 0 || elapsedMs(started) < LOOP_STACK_CAPTURE_MS) return;
  {
    TaskLockGuard lock(loopStackMutex);
    if (loopStackCapture.iterationStartedAtMs == started &&
        loopStackCapture.miss == LoopStackMiss::NONE) return;
  }
  LoopStackCapture capture;
  capture.miss = readBlockedLoopStack(started, capture.stack);
  capture.iterationStartedAtMs = started;
  capture.elapsedMs = elapsedMs(started);
  TaskLockGuard lock(loopStackMutex);
  loopStackCapture = capture;
}

void healthWorkerTask(void *) {
  hwmon.begin();
  uint32_t version = 0;
  uint32_t sampledAtMs = 0;
  uint32_t heapLowSinceMs = 0;
  for (;;) {
    const uint32_t now = millis();
    serviceBootHeap(now);
    serviceLoopStackCapture();
    serviceHealthProfiler(now);
    serviceScaleProfiler(now);
    if (sampledAtMs == 0 || elapsedMs(sampledAtMs) >= HEALTH_TELEMETRY_INTERVAL_MS) {
      HealthWorkerSample sample;
      version = version == UINT32_MAX ? 1 : version + 1;
      sample.version = version;
      sample.sampledAtMs = now;
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
      // The heap walk holds the heap locks a loop allocation would wait on.
      noteGapActivity(GapActivity::HEAP_WALK, true, now);
      sample.heap = sampleHeapCaps();
      noteGapActivity(GapActivity::HEAP_WALK, false, millis());
      sample.heapValid = true;
      const OpenBrewByWeightBleHealth ble = openBrewByWeightBleRuntimeHealth(false);
      sample.bleRuntimeState = static_cast<uint8_t>(ble.state);
      sample.bleRuntimeLastError = ble.lastError;
      sample.bleRuntimeLastResetReason = ble.lastResetReason;
      sample.bleRuntimeSyncGeneration = ble.syncGeneration;
      sample.bleRuntimeResetCount = ble.resetCount;
      sample.bleRuntimeHostStackMinBytes = ble.hostTaskStackHighWaterBytes;
      sample.hwmon = hwmon.sample(
          sampledAtMs == 0 ? HEALTH_TELEMETRY_INTERVAL_MS
                           : static_cast<uint32_t>(now - sampledAtMs),
          &sample.heap);
#else
      sample.heapValid = true;
      sample.heap.internalFree = freeHeapBytes;
      sample.heap.internalLargest = largestFreeHeapBlockBytes;
      sample.hwmon = hwmon.sample(HEALTH_TELEMETRY_INTERVAL_MS);
#endif
      PsramEccErrors ecc;
      if (hwmon.takePsramEccReport(ecc))
        serialTraceCategoryf(LogLevel::WARNING, DebugCategory::SYSTEM,
                             "PSRAM ECC detected %s%lu memory error(s), first at 0x%08lx; "
                             "%lu since boot", ecc.saturated ? "at least " : "",
                             static_cast<unsigned long>(ecc.count),
                             static_cast<unsigned long>(ecc.firstAddress),
                             static_cast<unsigned long>(sample.hwmon.psramEccErrors));
      const bool heapLow =
          sample.heapValid &&
          (sample.heap.internalFree < HEALTH_HEAP_FREE_ALERT_BYTES ||
           sample.heap.internalLargest < HEALTH_HEAP_LARGEST_ALERT_BYTES);
      if (heapLow) {
        if (heapLowSinceMs == 0) heapLowSinceMs = now;
        sample.restartRequested =
            elapsedMs(heapLowSinceMs) >= HEALTH_HEAP_LOW_RESTART_MS;
      } else {
        heapLowSinceMs = 0;
      }
      (void)xQueueOverwrite(healthSampleQueue, &sample);
      sampledAtMs = now;
    }
    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

bool initializeHealthWorker() {
  if (healthSampleQueue != nullptr && healthTaskHandle != nullptr) return true;
  controlTaskHandle = xTaskGetCurrentTaskHandle();  // setup() runs on the control task
  healthSampleQueue = xQueueCreate(1, sizeof(HealthWorkerSample));
  if (healthSampleQueue == nullptr) return false;
  if (xTaskCreatePinnedToCore(healthWorkerTask, "health", 4096, nullptr,
                              tskIDLE_PRIORITY + HEALTH_TASK_PRIORITY_OFFSET,
                              &healthTaskHandle, 0) != pdPASS ||
      healthTaskHandle == nullptr) {
    vQueueDelete(healthSampleQueue);
    healthSampleQueue = nullptr;
    return false;
  }
  return true;
}

void receiveHealthWorkerSample() {
  HealthWorkerSample sample;
  if (xQueueReceive(healthSampleQueue, &sample, 0) != pdTRUE) return;
  healthSnapshotVersion = sample.version;
  healthSnapshotAtMs = sample.sampledAtMs;
  healthSnapshotValid = sample.heapValid && sample.version != 0 &&
      elapsedMs(sample.sampledAtMs) <= HEALTH_SAMPLE_STALE_MS;
  freeHeapBytes = sample.heap.internalFree;
  minimumFreeHeapBytes = sample.heap.internalMinimum;
  largestFreeHeapBlockBytes = sample.heap.internalLargest;
  internalHeapAllocatedBlocks = sample.heap.internalAllocatedBlocks;
  internalHeapFreeBlocks = sample.heap.internalFreeBlocks;
  internalHeapFragmentationPermille = sample.heap.internalFragmentationPermille;
  psramSizeBytes = sample.heap.psramTotal;
  psramFreeBytes = sample.heap.psramFree;
  psramMinimumFreeBytes = sample.heap.psramMinimum;
  psramLargestFreeBlockBytes = sample.heap.psramLargest;
  bleRuntimeState = sample.bleRuntimeState;
  bleRuntimeLastError = sample.bleRuntimeLastError;
  bleRuntimeLastResetReason = sample.bleRuntimeLastResetReason;
  bleRuntimeSyncGeneration = sample.bleRuntimeSyncGeneration;
  bleRuntimeResetCount = sample.bleRuntimeResetCount;
  bleRuntimeHostStackMinBytes = sample.bleRuntimeHostStackMinBytes;
  hwmonSnapshot = sample.hwmon;
  loopStackMinBytes =
      static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr));
  serviceHealthThresholdAlerts(healthIntervalMaxGapMs);
  loopIntervalGapMs = healthIntervalMaxGapMs;
  loopPhaseProfiler.publishIntervalGap(loopIntervalGapMs);
  healthIntervalMaxGapMs = 0;
  if (healthSnapshotValid && sample.restartRequested && !healthHeapRestartLatched &&
      controlAllowsConfigurationNow() && !relayCircuitClosed()) {
    healthHeapRestartLatched = true;
    noteRestartCause(RestartCause::LOW_MEMORY);
    addDebugEvent(DebugCategory::SYSTEM, DebugCode::HEALTH_HEAP_RESTART,
                  static_cast<int32_t>(freeHeapBytes),
                  static_cast<int32_t>(largestFreeHeapBlockBytes));
    requestSafeRestart();
  }
}

void serviceHealthWorkerSample() {
  // One sample arrives every few seconds: the other loops build none.
  if (healthSampleQueue != nullptr && uxQueueMessagesWaiting(healthSampleQueue) != 0)
    receiveHealthWorkerSample();
  healthSnapshotValid =
      healthSnapshotValid &&
      elapsedMs(healthSnapshotAtMs) <= HEALTH_SAMPLE_STALE_MS;
  if (!healthSnapshotValid) hwmonSnapshot.cpuLoadValid = false;
}

[[gnu::noinline]] void startAfterBootRecovery();

void setup() {
  bootStartedAtMs = millis();
  bootCapabilities = BootCapabilities{};
  bootState = BootState::BOOTING;
  bootDegraded = false;
  firmwareInitializationComplete = false;
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  // setup() and loop() run in loopTask; raise it before any worker exists.
  vTaskPrioritySet(nullptr, tskIDLE_PRIORITY + CONTROL_TASK_PRIORITY_OFFSET);
  // cJSON hooks are process-wide; install the external allocator before any
  // worker task can parse concurrently.
  initJsonParser();
#endif
#ifdef OPEN_BREW_BY_WEIGHT_HOST_TEST
  // Host tests may invoke setup() after constructing a ready harness. Its task
  // stub never runs, so tear down that synthetic worker before boot injection.
  releaseSettingsPersistenceWorkerForHost();
  delete relaySafetyTimer;
  delete operationalLimitTimer;
  relaySafetyTimer = nullptr;
  operationalLimitTimer = nullptr;
  independentSafetyTimer.resetForHost();
#endif
  // Safe OPEN before Serial, storage or BLE. The OPEN level is latched by
  // direct register write before the pin becomes an output.
  machineInitialize();
  configureCleaningProgram();
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  crashArchivePrepareBoot();
#endif
  initializeScaleConnectedLed();
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  panicHandlerArmed = true;
#endif
  safetyResetStatus = beginSafetyResetGuard();
  restoreLastWords(safetyResetStatus.reasonCode);
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  // Power-on and brownout lose the RTC; the other resets keep its NTP time, so
  // the boot's own records carry a date. NTP confirms it once Wi-Fi is up.
  const esp_reset_reason_t reset = esp_reset_reason();
  if (reset != ESP_RST_POWERON && reset != ESP_RST_BROWNOUT && reset != ESP_RST_UNKNOWN)
    g_wallClock.resume({millis(), static_cast<uint32_t>(time(nullptr))});
#endif

  if (SPEAKER_PRESENT) {
    localBuzzer.begin(BUZZER_GPIO);
  }

  // The image boots at 80 MHz (CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ_80); power
  // management holds it there.
  platformClockReady = applyPowerProfile(PowerProfile::OFF);
  relaySafetyTimersReady = initializeRelaySafetyTimer();
  taskWatchdogReady =
      configureTaskWatchdog() && subscribeCurrentTaskToWatchdog();
  initializeRelaySafetyStateAfterBoot();

  // cppcheck-suppress knownConditionTrueFalse ; no current hardware profile defines the circuit feedback GPIO; boards that do read a live input
  if (EXTERNAL_SAFETY_HARDWARE_PRESENT && readCircuitFeedbackClosed()) {
    tripRelaySafety(RelaySafetyFault::FEEDBACK_STUCK_CLOSED);
  }

#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  // A pending destructive operation always resumes before normal storage,
  // BLE, Wi-Fi or HTTP startup. A new gesture is accepted only on cold power.
  initializeSettingsSchemaWriteAdmission();
  resumePendingBootRecovery();
  maybeRunBootRecoveryGesture();
  machineOnActivatorReady();
#endif
  // Out of line: the rest of startup needs a ~1.4 KB frame that must not sit
  // under boot recovery on the 8 KiB loopTask (scripts/check_stack_depth.py).
  startAfterBootRecovery();
}

// Boot, after the presets: restores the drip learning memory. Never a
// readiness dependency: without a usable record learning starts empty, as on
// a fresh install. Out of line, so the record's stack copy is freed before
// the rest of startup.
[[gnu::noinline]] void bootBbwLearning(bool freshSettings) {
  BbwLearningRecord stored;
  const SettingsBlobLoad load = loadBbwLearning(stored);
  if (load == SettingsBlobLoad::LOADED && !freshSettings) {
    const unsigned saved = static_cast<unsigned>(std::count_if(
        std::begin(stored.entries), std::end(stored.entries),
        [](const BbwLearningEntry &entry) { return entry.presetId != 0; }));
    const unsigned restored = restoreBbwLearning(bbwLearningBank, stored, presetBank);
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::CONFIG,
                         "Drip learning memory restored for %u presets; %u stale entries dropped",
                         restored, saved - restored);
    return;
  }
  serialTraceCategoryf(load == SettingsBlobLoad::INVALID ? LogLevel::WARNING : LogLevel::INFO,
                       DebugCategory::CONFIG, "Drip learning memory %s; learning starts empty",
                       load == SettingsBlobLoad::LOADED    ? "ignored with factory settings"
                       : load == SettingsBlobLoad::MISSING ? "not saved"
                                                           : "unreadable or of another version");
}

void startAfterBootRecovery() {
  // Default builds keep the USB Serial/JTAG console off until GPIO4 is
  // jumpered to GND; Serial is the native USB console (OpenBrewByWeightConsole.h).
  // -DOPEN_BREW_BY_WEIGHT_ENABLE_JTAG=1 starts it at boot (OpenOCD + CLI, no jumper).
  // Latch the enable source for Diagnostic; live IO4 is re-read each status.
  if (OPEN_BREW_BY_WEIGHT_ENABLE_JTAG == 1) {
    usbSerialEnableSource = UsbSerialEnableSource::COMPILE_FLAG;
  } else if (usbConsoleJumperPresent()) {
    usbSerialEnableSource = UsbSerialEnableSource::JUMPER;
  }
  // cppcheck-suppress knownConditionTrueFalse ; --development builds set OPEN_BREW_BY_WEIGHT_ENABLE_JTAG=1; release builds read the GPIO4 jumper
  const bool usbSerial = usbSerialEnableSource != UsbSerialEnableSource::OFF;
  // cppcheck-suppress knownConditionTrueFalse ; --development builds set OPEN_BREW_BY_WEIGHT_ENABLE_JTAG=1; release builds read the GPIO4 jumper
  if (usbSerial) Serial.begin();
  installEspLogSink(usbSerial);

  persistenceReady = nvsReadyAtBoot;
  bool flashIoReady = true;
  bool settingsLoaded = false;
  bool settingsDurable = false;
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  flashIoReady = ensureFlashIoMutex();
  if (!flashIoReady) {
    addDebugEvent(DebugCategory::CONFIG, DebugCode::INITIALIZATION_FAILED,
                  BOOT_SUBSYSTEM_PERSISTENCE);
  }
  // Field-visible degradation: a QIO build whose flash chip did not accept
  // the QE bit keeps running DIO (the bootloader logs it on USB only).
  if (flashReadModeDegraded()) {
    serialTraceCategoryf(
        LogLevel::WARNING, DebugCategory::BOOT,
        "Flash read mode is %s but the image was built for %s",
        flashReadModeName(), flashReadModeBuiltName());
  }
  // RTC captures the prior uptime immediately across warm resets; NVS keeps
  // the history when RTC memory is lost (for example after power loss).
  persistResetHistoryAfterBoot(safetyResetStatus);
  bool freshSettings = false;
  bool settingsRepaired = false;
  if (persistenceReady && loadPersistedSettings(persistedSettings, &settingsRepaired)) {
    settingsLoaded = true;
    settingsDurable = true;
    noteDurableStorageRevision(persistedSettings.storageRevision);
    resolveSetupIntent(persistedSettings);
    if (settingsRepaired) {
      addDebugEvent(DebugCategory::CONFIG, DebugCode::CONFIG_REJECTED);
      // Not saved here: a trial boot must not write, and every boot repairs
      // the same blob the same way until the next settings save stores it.
      serialTraceCategory(LogLevel::WARNING, DebugCategory::CONFIG,
                          "Saved settings repaired: invalid sections reset to factory values");
    }
  } else if (persistenceReady) {
    if (initializeDefaultSettings(persistedSettings)) {
      settingsLoaded = true;
      freshSettings = true;
      settingsDurable = savePersistedSettings(persistedSettings);
      if (!settingsDurable) {
        addDebugEvent(DebugCategory::CONFIG, DebugCode::INITIALIZATION_FAILED,
                      BOOT_SUBSYSTEM_SETTINGS_SAVE);
      }
    }
  }
  // Master switch: read before any subsystem init so BLE, Micra, NTP, and the
  // control machine all see the final boot-scoped mode.
  bool firmwareModeDamaged = false;
  firmwareModeRaw = static_cast<uint8_t>(loadFirmwareMode(&firmwareModeDamaged));
  if (firmwareModeDamaged) {
    serialTraceCategory(LogLevel::WARNING, DebugCategory::CONFIG,
                        "Firmware mode record unreadable; running as enabled, with relay limits");
  }
  if (!loadBleScanSettings(bleScanPersistedSettings)) {
    bleScanPersistedSettings = BleScanPersistedSettings{};
    if (!saveBleScanSettings(bleScanPersistedSettings)) {
      addDebugEvent(DebugCategory::CONFIG, DebugCode::INITIALIZATION_FAILED,
                    BOOT_SUBSYSTEM_SETTINGS_SAVE);
    }
  }
  applyLiveBleScanIntensity(clampBleScanIntensity(
      bleScanPersistedSettings.scanIntensity));
  // Compatibility mode keeps the BLE stack parked regardless of the persisted
  // Bluetooth setting; re-enabling the firmware restores it untouched.
  applyLiveBleEnabled(!firmwareCompatibilityMode() &&
                      bleScanPersistedSettings.enabled != 0);
  scaleProfiler().setAutoStart(bleScanPersistedSettings.autoScaleRecord ==
                               BLE_SCAN_AUTO_SCALE_RECORD_ON);
  if (settingsLoaded) {
    runtimeConfig = persistedSettings.runtime;
    {
      TaskLockGuard lock(bullseyeConfigMux);
      bullseyeMelodyConfig = persistedSettings.bullseyeMelody;
    }
    presetBank = persistedSettings.presets;
    ensureShotPresetBank(presetBank, runtimeConfig.retareWindowMs,
                         runtimeConfig.autoRetare);
    addMissingRistrettoShotPreset(presetBank);
    // A stored default preset that no longer resolves (deleted custom preset,
    // factory reset, corrupted blob) keeps the last preset: revert to off. Not
    // saved here — every boot repairs the same way until the next settings save.
    repairDefaultPresetId(runtimeConfig, presetBank);
    QuickStartRecord storedQuickStart;
    if (bootQuickStart(bbwQuickStart, freshSettings, presetBank,
                       loadQuickStart(storedQuickStart) ? &storedQuickStart : nullptr))
      stageBbwQuickStart();
    bootBbwLearning(freshSettings);
    // Stop mode follows the active preset only.
    runtimeConfig.timerOnly = !activeShotPreset(presetBank).brewByWeight;
    scaleWorkerLoadPreferred(persistedSettings.preferredScaleMac,
                             persistedSettings.preferredScaleName,
                             persistedSettings.scaleHistory);
    publishMachineIntegrationConfig(persistedSettings,
                                    persistedSettings.storageRevision);
    publishMachineIntegrationPowerPermissions(runtimeConfig.machinePowerControlEnabled,
                                              rinseDoubleFlickAllowed(runtimeConfig));
    publishMachineIntegrationRinse(machineRinses(runtimeConfig));
  }
#else
  settingsLoaded = settingsDurable = persistenceReady;
  runtimeConfig = RuntimeConfig{};
  bullseyeMelodyConfig = BullseyeMelodyConfig{};
  seedDefaultShotPresetBank(presetBank);
#endif
  assertSoleWriter(bullseyeConfigMux);
  (void)localBuzzer.configureBullseyeRtttl(bullseyeMelodyConfig.rtttl);
  publishLogLevels(runtimeConfig);
  configureEspLogRuntime();
  publishRecipeState();
  publishScaleWorkerPolicy(runtimeConfig, false);

  logEmit(safetyResetStatus.unsafeReset ? LogLevel::WARNING : LogLevel::INFO,
          DebugCategory::BOOT, DebugCode::BOOT_RESET_REASON,
          static_cast<int32_t>((safetyResetStatus.reasonCode & 0xFFU) |
                               (uint32_t(safetyResetStatus.romReasonCode) << 8) |
                               (uint32_t(safetyResetStatus.restartCause) << 16)),
          safetyResetUptimeSec(safetyResetStatus));
  logEmit(relaySafetyTimersReady ? LogLevel::INFO : LogLevel::CRITICAL,
          DebugCategory::BOOT, DebugCode::BOOT_SUBSYSTEM,
          BOOT_SUBSYSTEM_RELAY_TIMERS, relaySafetyTimersReady ? 1 : 0);
  logEmit(platformClockReady ? LogLevel::INFO : LogLevel::CRITICAL,
          DebugCategory::BOOT, DebugCode::BOOT_SUBSYSTEM, BOOT_SUBSYSTEM_CPU,
          platformClockReady ? 1 : 0);
  if (!platformClockReady) {
    addDebugEvent(DebugCategory::BOOT, DebugCode::INITIALIZATION_FAILED,
                  BOOT_SUBSYSTEM_CPU);
  }
  logEmit(taskWatchdogReady ? LogLevel::INFO : LogLevel::CRITICAL,
          DebugCategory::BOOT, DebugCode::BOOT_SUBSYSTEM,
          BOOT_SUBSYSTEM_TASK_WDT, taskWatchdogReady ? 1 : 0);

#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  bool bootIdentityDurable = false;
  {
    // ActivationStores owns the shot log and the activation history:
    // finish every load before the network task can serve endpoints.
    TaskLockGuard storeLock(shotStoreMutex);
    bootIdentityDurable = activationStores.begin();
    lastShotStore.load();
    lastShotNvsDirty = false;
  }
  if (!bootIdentityDurable)
    addDebugEvent(DebugCategory::CONFIG, DebugCode::INITIALIZATION_FAILED,
                  BOOT_SUBSYSTEM_PERSISTENCE);
#else
  {
    TaskLockGuard storeLock(shotStoreMutex);
    activationStores.begin();
    lastShotStore.load();
    lastShotNvsDirty = false;
  }
#endif

  bool crashSaved = false;
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  if (bootRecoveryAbandoned)
    logEmit(LogLevel::CRITICAL, DebugCategory::BOOT, DebugCode::BOOT_SUBSYSTEM,
            BOOT_SUBSYSTEM_RECOVERY, 0);
  publishBootRecoveryStack();
  crashArchiveSetBootId(bootIdentityDurable ? activationStores.bootId() : 0);
  crashSaved = crashArchivePromote(safetyResetStatus.reasonCode);
  // A planned restart resets through esp_restart(): write the trace back too.
  if (esp_register_shutdown_handler(&shotTraceWriteBackOnShutdown) != ESP_OK)
    serialTraceCategory(LogLevel::WARNING, DebugCategory::BOOT,
                        "Shot trace write-back on restart unavailable");
  // Read only the profiler's durable header at boot; records stay in flash
  // until a download streams them.
  scaleProfiler().bootInit();
  // Recover the durable audit window into the RAM latch before any producer
  // can emit; a missing partition degrades to latch-only auditing.
  {
    uint32_t auditPendingAfter = 0;
    auditStoreBootOpen([](const AuditRecord &record) {
      TaskLockGuard lock(debugLogMutex);
      auditLog.adopt(record);
    }, auditPendingAfter);
    if (auditStoreStatus().state == AuditStoreState::UNSUPPORTED) {
      logEmit(LogLevel::INFO, DebugCategory::SYSTEM,
              DebugCode::BOOT_SUBSYSTEM, BOOT_SUBSYSTEM_PERSISTENCE, 2);
    }
  }
#endif
  // After the audit window is recovered, so the boot record takes the next
  // durable sequence.
  emitBootAuditRecord();
  emitCrashCaptureRecords(crashSaved);
  recoverShotTraceAtBoot(safetyResetStatus.reasonCode);
  scaleProfiler().setContextProvider(&composeScaleProfileContext);

  if (!persistenceReady) {
    addDebugEvent(DebugCategory::CONFIG, DebugCode::INITIALIZATION_FAILED,
                  BOOT_SUBSYSTEM_PERSISTENCE);
    logEmit(LogLevel::ERROR, DebugCategory::BOOT, DebugCode::BOOT_SUBSYSTEM,
            BOOT_SUBSYSTEM_PERSISTENCE, 0);
  } else {
    logEmit(LogLevel::INFO, DebugCategory::BOOT, DebugCode::BOOT_SUBSYSTEM,
            BOOT_SUBSYSTEM_PERSISTENCE, 1);
  }

  addDebugEvent(DebugCategory::BOOT, DebugCode::BOOT_RUNTIME_CONFIG,
                weightToCentigrams(
                    goalWeightDgToGrams(runtimeConfig.goalWeightDg)),
                weightToCentigrams(runtimeConfig.weightOffsetG));

#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  ScaleWorkerBridgeCallbacks scaleBridge;
  scaleBridge.notifyAcquisition = notifyScaleAcquisition;
  scaleBridge.syncNetworkRf = syncScaleWorkerNetworkRf;
  scaleBridge.notifyWeightSample = [] { networkManager.noteScaleSample(); };
  const bool scaleBridgeOk = configureScaleWorkerBridge(scaleBridge);
#else
  const bool scaleBridgeOk = true;
#endif
  const bool machineIntegrationOk = initializeMachineIntegration();
  const bool scaleWorkerOk = scaleBridgeOk && initializeScaleWorker();
  if (!machineIntegrationOk) {
    logEmit(LogLevel::WARNING, DebugCategory::BOOT,
            DebugCode::INITIALIZATION_FAILED,
            BOOT_SUBSYSTEM_MACHINE_INTEGRATION);
  }
  if (!scaleWorkerOk) {
    logEmit(LogLevel::ERROR, DebugCategory::BOOT, DebugCode::BOOT_SUBSYSTEM,
            BOOT_SUBSYSTEM_SCALE_WORKER, 0);
  } else {
    logEmit(LogLevel::INFO, DebugCategory::BOOT, DebugCode::BOOT_SUBSYSTEM,
            BOOT_SUBSYSTEM_SCALE_WORKER, 1);
  }

  webCommandQueue =
      xQueueCreate(WEB_COMMAND_QUEUE_LENGTH, sizeof(WebCommand));
  const bool webQueueOk = webCommandQueue != nullptr;
  if (!webQueueOk) {
    logEmit(LogLevel::ERROR, DebugCategory::BOOT, DebugCode::BOOT_SUBSYSTEM,
            BOOT_SUBSYSTEM_WEB_QUEUE, 0);
  } else {
    logEmit(LogLevel::INFO, DebugCategory::BOOT, DebugCode::BOOT_SUBSYSTEM,
            BOOT_SUBSYSTEM_WEB_QUEUE, 1);
  }

  const bool settingsPersistenceOk = initializeSettingsPersistenceWorker();
  if (!settingsPersistenceOk) {
    logEmit(LogLevel::WARNING, DebugCategory::BOOT, DebugCode::BOOT_SUBSYSTEM,
            BOOT_SUBSYSTEM_SETTINGS_SAVE, 0);
  } else {
    logEmit(LogLevel::INFO, DebugCategory::BOOT, DebugCode::BOOT_SUBSYSTEM,
            BOOT_SUBSYSTEM_SETTINGS_SAVE, 1);
  }

  const bool healthWorkerOk = initializeHealthWorker();
  if (!healthWorkerOk) {
    logEmit(LogLevel::WARNING, DebugCategory::BOOT,
            DebugCode::INITIALIZATION_FAILED, BOOT_SUBSYSTEM_CPU);
  }
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  // Diagnostic only: without the hooks, loop-gap records name no task.
  tickOccupancyActive = registerTickOccupancyHooks();
  if (!tickOccupancyActive)
    serialTraceCategory(LogLevel::WARNING, DebugCategory::BOOT,
                        "Loop-gap task attribution unavailable (tick hook not registered)");
#endif
  publishControlStatus();
  bool networkOk = true;
  bool psramOk = true;
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  // Runs before the network task so the OTA slot pair and this boot's
  // pending-verify state are known the first time the Web UI is served.
  openbrewbyweight::OpenBrewByWeightOta::instance().begin();
  if (settingsLoaded && webCommandQueue != nullptr) {
    NetworkBridgeCallbacks callbacks;
    callbacks.copyControlStatus = copyControlStatus;
    callbacks.copyControlGate = copyControlGate;
    callbacks.refreshControlStatus = refreshControlStatus;
    callbacks.enqueueWebCommand = enqueueWebCommand;
    callbacks.copyDebugEvents = copyDebugEvents;
    callbacks.copyAuditEvents = copyAuditEvents;
    callbacks.auditLogLatestSequence = auditLogLatestSequence;
    callbacks.debugLogLatestSequence = debugLogLatestSequence;
    callbacks.debugLogLatestAlarmSequence = debugLogLatestAlarmSequence;
    callbacks.debugLogBootId = debugLogBootId;
    callbacks.copyAuditStoreStatus = copyAuditStoreStatus;
    callbacks.setAuditVerbose = setAuditVerbose;
    callbacks.auditVerboseDeadline = auditVerboseDeadline;
    callbacks.addDebugEvent = addDebugEvent;
    callbacks.addLinkEvent = addLinkEvent;
    callbacks.reportTaskWatchdogFault = reportTaskWatchdogFault;
    callbacks.requestSafeRestart = requestSafeRestart;
    callbacks.copyShotRecords = copyShotRecords;
    callbacks.copyShotStatsRecords = copyShotStatsRecords;
    callbacks.copyShotCurveById = copyShotCurveById;
    callbacks.copyHomeShot = copyHomeShot;
    callbacks.streamShotTrace = streamShotTrace;
    callbacks.copyShotStorage = copyShotStorage;
    callbacks.shotLogSavePending = shotLogSavePending;
    callbacks.recordStoresSavePending = recordStoresSavePending;
    callbacks.bootId = currentBootId;
    callbacks.copyHistoryPage = copyHistoryPage;
    callbacks.historyEpoch = copyHistoryEpoch;
    callbacks.shotLogEpoch = copyShotLogEpoch;
    callbacks.recordStoreCounters = copyRecordStoreCounters;
    callbacks.copyShotStats = copyShotStats;
    callbacks.deleteHistoryRecord = deleteHistoryRecord;
    callbacks.clearHistoryLog = clearHistoryLog;
    callbacks.deleteShotRecord = deleteShotRecord;
    callbacks.rateShotRecord = rateShotRecord;
    callbacks.rateLastShot = rateLastShot;
    callbacks.clearShotLog = clearShotLog;
    callbacks.clearResetHistory = clearPersistedResetHistory;
    callbacks.resetAllDurableStores = resetAllDurableStoresForNetwork;
    callbacks.releaseNvsSpaceForFactoryReset =
        releaseNvsSpaceForFactoryResetForNetwork;
    callbacks.copyPreferredScaleMac = copyPreferredScaleMac;
    callbacks.copyPreferredScaleName = copyPreferredScaleName;
    callbacks.copyScaleHistory = copyScaleHistory;
    callbacks.copyRecipeSnapshot = copyRecipeSnapshot;
    callbacks.copyPresetBank = copyPresetBank;
    callbacks.copyPresetShotStats = copyPresetShotStats;
    callbacks.copyRuntimeConfig = copyRuntimeConfig;
    callbacks.copyBullseyeConfig = copyBullseyeConfig;
    callbacks.stageBullseyeConfig = stageBullseyeConfig;
    callbacks.copyDebugExportExtras = copyDebugExportExtras;
    callbacks.copyTaskProfiler = copyTaskProfiler;
    callbacks.copyScaleProfilerStatus = copyScaleProfilerStatus;
    callbacks.requestLoopMaxReset = requestLoopMaxReset;
    callbacks.requestScaleGapMaxReset = requestScaleGapMaxReset;
    callbacks.reportStationIpChange = reportStationIpChange;
    if (!networkManager.begin(persistedSettings, callbacks)) {
      networkOk = false;
      logEmit(LogLevel::WARNING, DebugCategory::BOOT, DebugCode::BOOT_SUBSYSTEM,
              BOOT_SUBSYSTEM_NETWORK, 0);
    } else {
      logEmit(LogLevel::INFO, DebugCategory::BOOT, DebugCode::BOOT_SUBSYSTEM,
              BOOT_SUBSYSTEM_NETWORK, 1);
    }
  } else if (!settingsLoaded) {
    networkOk = false;
    logEmit(LogLevel::WARNING, DebugCategory::BOOT, DebugCode::BOOT_SUBSYSTEM,
            BOOT_SUBSYSTEM_NETWORK, 0);
  }
  psramOk = esp_psram_is_initialized() && (!settingsLoaded || workBufIsExternal());
  logEmit(psramOk ? LogLevel::INFO : LogLevel::CRITICAL, DebugCategory::BOOT,
          DebugCode::BOOT_SUBSYSTEM, BOOT_SUBSYSTEM_PSRAM, psramOk ? 1 : 0);
#endif

  bootCapabilities.evaluated = true;
  bootCapabilities.platformClock = platformClockReady;
  bootCapabilities.relaySafetyTimers = relaySafetyTimersReady;
  bootCapabilities.taskWatchdog = taskWatchdogReady;
  bootCapabilities.persistentStorage = persistenceReady && flashIoReady;
  bootCapabilities.settingsLoaded = settingsLoaded && settingsDurable;
  bootCapabilities.settingsPersistenceWorker = settingsPersistenceOk;
  bootCapabilities.scaleWorker = scaleWorkerOk;
  bootCapabilities.webCommandQueue = webQueueOk;
  bootCapabilities.network = networkOk;
  bootCapabilities.psram = psramOk;
  bootCapabilities.criticalFaultLatched =
      criticalTaskWatchdogFaulted() ||
      getRelaySafetySnapshot().state == RelaySafetyState::LOCKOUT;
  bootState = bootCapabilities.state();
  bootDegraded = bootState == BootState::DEGRADED_SAFE ||
                 bootState == BootState::FAULT_LATCHED;
  firmwareInitializationComplete = bootState == BootState::READY;
  publishScaleWorkerPolicy(runtimeConfig, firmwareInitializationComplete);
  if (firmwareInitializationComplete) {
    addDebugEvent(DebugCategory::BOOT, DebugCode::BOOT_READY);
  } else {
    int32_t failedSubsystem = BOOT_SUBSYSTEM_SCALE_WORKER;
    if (!bootCapabilities.mandatorySafetyReady()) {
      failedSubsystem = !bootCapabilities.platformClock
                            ? BOOT_SUBSYSTEM_CPU
                            : (!bootCapabilities.relaySafetyTimers
                                   ? BOOT_SUBSYSTEM_RELAY_TIMERS
                                   : BOOT_SUBSYSTEM_TASK_WDT);
    } else if (!bootCapabilities.mandatoryDurabilityReady()) {
      failedSubsystem = !bootCapabilities.persistentStorage
                            ? BOOT_SUBSYSTEM_PERSISTENCE
                            : BOOT_SUBSYSTEM_SETTINGS_SAVE;
    }
    addDebugEvent(DebugCategory::BOOT, DebugCode::INITIALIZATION_FAILED,
                  failedSubsystem, static_cast<int32_t>(bootState));
  }
  publishControlStatus();
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  // The started event carries the boot identity: only a durable one is sent.
  controllerStartedPending = networkOk && settingsLoaded && bootIdentityDurable;
  (void)enqueueControllerStartedWebhook();
  // Boot-time reads/writes are complete. Any later flash call from loopTask
  // is an ownership violation and must fail rather than stall control.
  forbidFlashIoFromCurrentTask();
#endif
  serviceScaleConnectedLed();
}

void serviceHealthThresholdAlerts(uint32_t intervalMaxGapMs) {
  const bool heapLow =
      healthSnapshotValid &&
      (freeHeapBytes < HEALTH_HEAP_FREE_ALERT_BYTES ||
       largestFreeHeapBlockBytes < HEALTH_HEAP_LARGEST_ALERT_BYTES);
  const bool heapClear =
      healthSnapshotValid &&
      freeHeapBytes >= HEALTH_HEAP_FREE_CLEAR_BYTES &&
      largestFreeHeapBlockBytes >= HEALTH_HEAP_LARGEST_CLEAR_BYTES;
  if (heapLow) {
    if (!healthHeapAlertLatched) {
      healthHeapAlertLatched = true;
      addDebugEvent(DebugCategory::SYSTEM, DebugCode::HEALTH_HEAP_LOW,
                    static_cast<int32_t>(freeHeapBytes),
                    static_cast<int32_t>(largestFreeHeapBlockBytes));
    }
  } else if (heapClear) {
    healthHeapAlertLatched = false;
    healthHeapRestartLatched = false;
  }

  uint32_t worstStackBytes = UINT32_MAX;
  if (loopStackMinBytes < worstStackBytes) {
    worstStackBytes = loopStackMinBytes;
  }
  const uint32_t scaleStackMinBytes = scaleWorkerStackMinBytesValue();
  if (scaleStackMinBytes < worstStackBytes) {
    worstStackBytes = scaleStackMinBytes;
  }
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  const NetworkStatusSnapshot network = networkManager.snapshot();
  if (network.taskStackMinBytes < worstStackBytes) {
    worstStackBytes = network.taskStackMinBytes;
  }
#endif
  const bool stackLow =
      worstStackBytes != UINT32_MAX &&
      worstStackBytes < HEALTH_STACK_MIN_ALERT_BYTES;
  const bool stackClear =
      worstStackBytes == UINT32_MAX ||
      worstStackBytes >= HEALTH_STACK_MIN_CLEAR_BYTES;
  if (stackLow && !healthStackAlertLatched) {
    healthStackAlertLatched = true;
    addDebugEvent(DebugCategory::SYSTEM, DebugCode::HEALTH_STACK_LOW,
                  static_cast<int32_t>(loopStackMinBytes),
                  static_cast<int32_t>(scaleStackMinBytes));
  } else if (stackClear) {
    healthStackAlertLatched = false;
  }

  // Latched episodes (LoopGapEpisodeTracker): detailed records for the first
  // and each clearly larger gap, hourly and closing summaries.
  const LoopGapWindowDecision gap = healthLoopGapEpisode.onWindow(
      healthLoopGapAlertLatched, millis(), {intervalMaxGapMs, healthIntervalHighGaps},
      {healthLoopGapLimitMs, HEALTH_LOOP_GAP_CLEAR_MS});
  if (gap.detail) {
    LoopGapAudit audit = healthIntervalGap;
    audit.windowHighGaps = healthIntervalHighGaps;
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
    audit.rssi = network.staRssi;
    audit.wifi = static_cast<uint8_t>((static_cast<uint8_t>(network.staState) + 1U) |
                                      (static_cast<uint8_t>(network.wifiPs) << 4));
#endif
    uint8_t extension[AUDIT_EXTENSION_BYTES] = {};
    encodeLoopGapAudit(audit, extension);
    // The ring and serial keep the short form; the audit record carries the
    // extension. The 5 s task watchdog keeps each value within four digits.
    char detail[AUDIT_EXCERPT_BYTES];
    snprintf(detail, sizeof(detail), "idle=%u dly=%u fl=%u",
             std::min<unsigned>(audit.idleMs, 9999U),
             std::min<unsigned>(audit.delayMs, 9999U),
             (audit.activity & GAP_ACTIVITY_FLASH_IO) ? 1U : 0U);
    addDebugEventAudit(DebugCategory::SYSTEM, DebugCode::HEALTH_LOOP_GAP,
                       static_cast<int32_t>(intervalMaxGapMs),
                       static_cast<int32_t>(healthIntervalGapCpuUs), detail, extension);
    if (healthIntervalStack.iterationStartedAtMs != 0) {
      uint8_t stack[AUDIT_EXTENSION_BYTES] = {};
      encodeLoopStackAudit(healthIntervalStack.stack, stack);
      addDebugEventAudit(DebugCategory::SYSTEM, DebugCode::HEALTH_LOOP_GAP_STACK,
                         static_cast<int32_t>(intervalMaxGapMs),
                         static_cast<int32_t>(healthIntervalStack.elapsedMs), nullptr, stack);
    }
  }
  if (gap.summary) {
    uint8_t extension[AUDIT_EXTENSION_BYTES] = {};
    encodeLoopGapEpisodeAudit(gap.episode, extension);
    addDebugEventAudit(DebugCategory::SYSTEM, DebugCode::HEALTH_LOOP_GAP_EPISODE,
                       static_cast<int32_t>(gap.maxGapMs),
                       static_cast<int32_t>(gap.durationS), nullptr, extension);
  }
  healthIntervalHighGaps = 0;
  healthLoopGapLimitMs = auditVerboseActive() ? HEALTH_LOOP_GAP_HUNT_ALERT_MS
                                              : HEALTH_LOOP_GAP_ALERT_MS;
}

// Fills healthIntervalGap for a new window maximum: what the loop measured,
// what each core's tick hook saw inside the gap (epoch = the window the loop
// start just closed), and the state around it. Runs only when the maximum
// rises, never on an ordinary iteration.
void captureLoopGapAudit(const LoopGap &gap, uint32_t epoch) {
  healthIntervalStack = LoopStackCapture{};
  // The health task owes a look at every iteration this long; a gap spent in
  // the loop's own delay has none to explain.
  LoopStackMiss stackMiss = gap.ms >= gap.delayUs / 1000U + 2 * LOOP_STACK_CAPTURE_MS
                                ? LoopStackMiss::NOT_SAMPLED : LoopStackMiss::NONE;
  if (loopStackMutex.tryLock()) {  // never waits behind the health task
    if (loopStackCapture.iterationStartedAtMs == lastLoopAtMs) {
      stackMiss = loopStackCapture.miss;
      if (stackMiss == LoopStackMiss::NONE) healthIntervalStack = loopStackCapture;
    }
    loopStackMutex.unlock();
  }
  LoopGapAudit &out = healthIntervalGap;
  out = LoopGapAudit{};
  out.idleMs = saturate16(gap.idleUs / 1000U);
  out.delayMs = saturate16(gap.delayUs / 1000U);
  out.dispatchMs = saturate16(gap.dispatchUs / 1000U);
  if (tickOccupancyActive) {
    const TickOccupancySummary core0 = summarizeTickOccupancy(tickOccupancy[0].read(epoch));
    const TickOccupancySummary core1 = summarizeTickOccupancy(tickOccupancy[1].read(epoch));
    out.core0IdleMs = core0.idleTicks;
    out.core0Task = core0.topTask;
    out.core0TaskMs = core0.topTicks;
    out.core1Task = core1.topTask;
    out.core1TaskMs = core1.topTicks;
    // One tick per millisecond per core: a tick replayed late, or not here
    // yet, means that core's tick interrupt was masked (a long critical
    // section or a flash operation).
    const auto missed4ms = [&gap](const TickOccupancySummary &core) {
      return saturate8((core.replayed + (gap.ms > core.ticks ? gap.ms - core.ticks : 0U)) / 4U);
    };
    out.core0MissedTicks4ms = missed4ms(core0);
    out.core1MissedTicks4ms = missed4ms(core1);
  }
  out.powerProfile = static_cast<uint8_t>(powerAppliedProfile.load(std::memory_order_relaxed));
  out.cpuMhz = saturate8(cpuFrequencyMhz());
  uint32_t phaseUs[GAP_TOP_PHASES] = {};
  loopPhaseProfiler.topIterationPhases(out.phase, phaseUs, GAP_TOP_PHASES);
  for (uint8_t i = 0; i < GAP_TOP_PHASES; ++i) out.phase100us[i] = saturate16(phaseUs[i] / 100U);
  out.activity = static_cast<uint16_t>(
      gapActivitiesSince(lastLoopAtMs) |
      (static_cast<uint16_t>(stackMiss) << GAP_STACK_MISS_SHIFT) |
      (loopPhaseProfiler.active() ? GAP_ACTIVITY_PROFILER_SESSION : 0U) |
      (auditVerboseActive() ? GAP_ACTIVITY_HUNT_SESSION : 0U));
  const struct {
    GapMutex mutex;
    uint32_t us;
  } waits[] = {
      {GapMutex::MICRA_BACKFLUSH,
       laMarzoccoBackflushWaitStat().lastUs.load(std::memory_order_relaxed)},
      {GapMutex::SCALE_EVENTS,
       scaleCriticalEventWaitStat().lastUs.load(std::memory_order_relaxed)},
      {GapMutex::SHOT_STORE, shotStoreWait.lastUs.load(std::memory_order_relaxed)},
      {GapMutex::CONTROL_STATUS, controlStatusWait.lastUs.load(std::memory_order_relaxed)},
  };
  for (const auto &wait : waits) {
    const uint16_t value = saturate16(wait.us / 100U);
    if (value > out.mutex100us) {
      out.mutex = static_cast<uint8_t>(wait.mutex);
      out.mutex100us = value;
    }
  }
  out.context = static_cast<uint8_t>(
      (machineIntegrationConfirmedOn() ? GAP_CONTEXT_MACHINE_ON : 0U) |
      (relayCircuitClosed() ? GAP_CONTEXT_RELAY_CLOSED : 0U) |
      (session.active ? GAP_CONTEXT_SHOT_ACTIVE : 0U) |
      (backflushObservation.busy() ? GAP_CONTEXT_BACKFLUSH : 0U) |
      (getScaleLinkSnapshot().state == ScaleLinkState::CONNECTED
           ? GAP_CONTEXT_SCALE_CONNECTED : 0U) |
      (powerWebActive(millis()) ? GAP_CONTEXT_WEB_ACTIVE : 0U) |
      (runtimeConfig.idlePowerSavingEnabled ? GAP_CONTEXT_IDLE_SAVING : 0U) |
      (runtimeConfig.performanceBoostEnabled ? GAP_CONTEXT_PERFORMANCE_BOOST : 0U));
}

// What became of the previous boot's crash (OpenBrewByWeightCrashArchive.h);
// ESP-IDF reports a failed capture on the USB console only.
void emitCrashCaptureRecords(bool crashSaved) {
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  const CrashArchiveStatus archive = crashArchiveStatus();
  const bool pending = archive.state != CrashArchiveState::READY &&
                       archive.state != CrashArchiveState::UNSUPPORTED;
  CrashAddressRecord panic;
  const bool hasPanic = !crashSaved && crashArchiveTakePanicRecord(panic, !pending);
  const uint32_t bootId = currentBootId();
  const CrashReport report =
      composeCrashReport(safetyResetStatus.reasonCode, safetyResetStatus.romReasonCode,
                         crashSaved, archive, hasPanic ? &panic : nullptr,
                         bootId > 1 ? bootId - 1 : 0);
  for (uint8_t i = 0; i < report.records; ++i) {
    uint8_t extension[AUDIT_EXTENSION_BYTES] = {};
    encodeCrashAudit(report.audit[i], extension);
    char detail[DEBUG_EVENT_TEXT_CAPACITY] = {};
    size_t used = 0;
    formatCrashAudit(report.audit[i], detail, sizeof(detail), used);
    addDebugEventAudit(DebugCategory::BOOT, DebugCode::CRASH_CAPTURE, report.bootId,
                       report.pc, used > 2 ? detail + 2 : detail, extension);
  }
#else
  (void)crashSaved;
#endif
}

// One audited record per boot: the firmware, machine build, reset reason and
// power settings behind every later record (OpenBrewByWeightLoopGapAudit.h).
void emitBootAuditRecord() {
  BootAudit boot;
  copyCString(boot.version, sizeof(boot.version), FW_VERSION);
  copyCString(boot.machine, sizeof(boot.machine), FW_MACHINE_COMPAT);
  boot.resetReason = static_cast<uint8_t>(
      (safetyResetStatus.reasonCode & 0x0FU) |
      static_cast<uint32_t>(safetyResetStatus.restartCause) << 4);
  boot.settings = static_cast<uint8_t>(
      (safetyResetStatus.romReasonCode & BOOT_AUDIT_ROM_REASON_MASK) |
      (runtimeConfig.idlePowerSavingEnabled ? GAP_CONTEXT_IDLE_SAVING : 0U) |
      (runtimeConfig.performanceBoostEnabled ? GAP_CONTEXT_PERFORMANCE_BOOST : 0U));
  uint8_t extension[AUDIT_EXTENSION_BYTES] = {};
  encodeBootAudit(boot, extension);
  addDebugEventAudit(DebugCategory::BOOT, DebugCode::BOOT_BANNER,
                     static_cast<int32_t>(activationStores.bootId()),
                     safetyResetUptimeSec(safetyResetStatus), nullptr, extension);
  // The record has no room for the full names, which updates are matched by.
  serialTraceCategoryf(LogLevel::INFO, DebugCategory::BOOT, "Board %s / machine %s",
                       FW_HARDWARE_COMPAT, FW_MACHINE_COMPAT);
  serialTraceCategoryf(
      LogLevel::INFO, DebugCategory::BOOT, "%s build, %s, ESP-IDF %s, %s, buzzer %s%s%s%s%s",
      FW_UPDATE_REPOSITORY[0] != '\0' ? "Release" : "Own", FW_BOARD_ARCH,
      compiledIdfVersion(), compiledOptimizationId(), compiledBuzzerModeId(),
#ifdef CONFIG_SPIRAM_ECC_ENABLE
      ", PSRAM ECC",
#else
      "",
#endif
      OPEN_BREW_BY_WEIGHT_ENABLE_JTAG == 1 ? ", JTAG" : "",
      DEVELOPMENT_BUILD ? ", development" : "",
      REMOTE_MACHINE_CONTROL_ENABLED ? ", remote control" : "");
}

bool controlHousekeepingDue(uint32_t now) {
  if (lastControlHousekeepingAtMs != UINT32_MAX &&
      now - lastControlHousekeepingAtMs < CONTROL_HOUSEKEEPING_INTERVAL_MS) {
    return false;
  }
  lastControlHousekeepingAtMs = now;
  return true;
}

void loop() {
  static uint32_t delayStartedAtUs = 0, delayReturnedAtUs = 0;
  static uint32_t lastLoopStartedAtUs = 0, requestedDelayMs = 0;
  const uint32_t loopStartedAtMs = millis();
  const uint32_t loopStartedAtUs = micros();
  controlIterationStartedAtMs.store(loopStartedAtMs != 0 ? loopStartedAtMs : 1U,
                                    std::memory_order_release);
  // Closes the tick-occupancy window of the gap that just ended.
  const uint32_t closedTickEpoch =
      tickOccupancyEpoch.fetch_add(1U, std::memory_order_relaxed);
  LoopGap gap;
  gap.us = loopStartedAtUs - lastLoopStartedAtUs;
  lastLoopStartedAtUs = loopStartedAtUs;
  gap.delayUs = delayReturnedAtUs - delayStartedAtUs;
  gap.dispatchUs = delayStartedAtUs == 0
                       ? 0 : loopStartedAtUs - delayReturnedAtUs;
  const bool resetLoopMax = loopPhaseProfiler.consumeReset();
  if (resetLoopMax) loopMaxGapMs = 0;
  const bool profileLoopPhases = taskProfiler.loopPhaseProfilingEnabled();
  loopPhaseStartedAtUs = loopStartedAtUs;
#if defined(ESP_PLATFORM) && !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
  static uint32_t lastLoopCpuUs = 0, lastLoopIdleUs = 0;
  loopPhaseCpuStartedUs = loopTaskCpuUs();
  const uint32_t loopIdleUs = loopCoreIdleUs();
  gap.cpuUs = loopPhaseCpuStartedUs - lastLoopCpuUs;
  gap.idleUs = loopIdleUs - lastLoopIdleUs;
  lastLoopCpuUs = loopPhaseCpuStartedUs;
  lastLoopIdleUs = loopIdleUs;
#endif
  recordResetUptime(loopStartedAtMs);
  if (lastLoopAtMs != 0) {
    gap.ms = loopStartedAtMs - lastLoopAtMs;
    shotTrace().noteLoopGap(gap.ms);
    if (!resetLoopMax && gap.ms > loopMaxGapMs) {
      loopMaxGapMs = gap.ms;
      loopPhaseProfiler.capturePeakGap(gap);
    }
    // The deadline bounds lateness beyond the requested delay; early-return
    // iterations request none.
    if (gap.ms > requestedDelayMs + CONTROL_SERVICE_DEADLINE_MS) {
      ++loopDeadlineMisses;
    }
    if (gap.ms >= healthLoopGapLimitMs && healthIntervalHighGaps != UINT8_MAX) {
      ++healthIntervalHighGaps;
    }
    if (gap.ms > healthIntervalMaxGapMs) {
      healthIntervalMaxGapMs = gap.ms;
      healthIntervalGapCpuUs = gap.cpuUs;
      captureLoopGapAudit(gap, closedTickEpoch);
      loopPhaseProfiler.captureIntervalGap(gap);
    }
  }
  lastLoopAtMs = loopStartedAtMs;
  requestedDelayMs = 0;
  loopPhaseProfiler.beginIteration(profileLoopPhases,
                                   {loopStartedAtUs, loopStartedAtMs});
  // Relay and paddle control never wait for BLE. The worker owns every scale,
  // heartbeat, packet, timer and connection operation. Restart before heap
  // walks: a failed Wi-Fi stop can leave TLSF unwalkable.
  serviceRelaySafety();
  if (safeRestartPending()) {
    const bool faultRestart =
        criticalTaskWatchdogFaulted();
    if (faultRestart ||
        (!session.active && !cleaning.active() && !relayCircuitClosed())) {
      machineRequestStop();
      serviceSafetyHeartbeat(false);
      if (faultRestart) noteRestartCause(RestartCause::FAULT);
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
      recordResetUptime(millis(), true);
      // An Admin crash test replaces a planned restart, never a fault one.
      const CrashTestMode crashTest = crashTestTake();
      if (!faultRestart) crashTestRun(crashTest);
      esp_restart();
#else
      (void)consumeSafeRestartRequest();
#endif
      return;
    }
    // Planned restart waits for the shot. Fault paths above still open K1
    // and reset immediately so a hung firmware cannot keep the group on.
  }
  serviceHealthWorkerSample();
  finishLoopPhase(LoopPhase::SAFETY_HEALTH);
  // One link snapshot per iteration; the two event drains below keep their
  // own fresh fetch by contract and must not take this copy.
  const ScaleLinkSnapshot loopScaleLink = getScaleLinkSnapshot();
  backflushObservation = machineIntegrationBackflush(true);
  if (backflushObservation.busy() && !session.active) {
    cancelPendingFinalize("Drip analysis ended before backflush", 2);
    setScaleCommandCycle(0);
    pendingScaleTimerStop = {};
    session.stopTimerRequested = false;
    cancelScaleCompletionBeep();
  }
  finishLoopPhase(LoopPhase::INPUT_BACKFLUSH);
  pushActivatorDrivePermission(loopScaleLink);
  machineSampleInput();
  finishLoopPhase(LoopPhase::INPUT_DRIVE_PERMISSION);
  processScaleWorkerEvents();
  finishLoopPhase(LoopPhase::INPUT_SCALE_EVENTS);
  observeMachineSenseFromSession(loopScaleLink);
  finishLoopPhase(LoopPhase::INPUT_MACHINE_SENSE);
  serviceMachine();
  fillLoopGuardsFromIntention(machinePollIntention(), loopScaleLink);
  finishLoopPhase(LoopPhase::INPUT_MACHINE_SERVICE);
  const MachineIntention powerIntention = machineLastIntention();
  const bool wakeGestureConsumed = serviceMachineWakeGesture(powerIntention);
  serviceBackflushReadyAlert();
  if (!wakeGestureConsumed) {
    serviceNoScaleShotGuard(loopGuardInputs);
    serviceCupStartGuard(loopGuardInputs);
  }
  finishLoopPhase(LoopPhase::GUARDS_BREW_START);
  // Machine integrations observe the scale link once per loop; the Micra owns
  // its scale power policy (explicit disconnect, grace, relay guard, and the
  // confirmed machine power edge).
  const bool loopMachineRuns = relayCircuitClosed() || machineOwnRinseRunning();
  const bool loopMachineBusy = loopMachineRuns || backflushObservation.busy();
  const bool loopScaleConnected =
      loopScaleLink.state == ScaleLinkState::CONNECTED;
  serviceMachineIntegrationScaleLink(
      loopStartedAtMs, loopScaleConnected, loopScaleLink.disconnectSequence,
      loopScaleLink.lastDisconnectReason, loopScaleLink.lastDisconnectCommanded,
      loopMachineBusy);
  serviceMachineIntegrationMachinePower(
      loopStartedAtMs, loopScaleConnected,
      loopScaleLink.features.has(ScaleFeaturePowerOff), loopMachineBusy,
      loopMachineRuns || cleaning.active() ||
          (backflushObservation.busy() && !backflushObservation.abandoned));
  const bool loopMachineOn = machineIntegrationConfirmedOn(true);
  publishScaleKeepAwake(runtimeConfig.bookooKeepAwakeWhileMachineOn &&
                        !loopMachineBusy && !session.active &&
                        machineRunState() == MachineRunState::IDLE && loopMachineOn);
  finishLoopPhase(LoopPhase::MACHINE_INTEGRATION);
  stateMachineTask();
  finishLoopPhase(LoopPhase::CONTROL_STATE_MACHINE);
  publishControlCriticalLoggingState();
  serviceWebhookBrewStart();
  machineOnBrewOutcome(session.active);
  finishLoopPhase(LoopPhase::CONTROL_EFFECTS);
  serviceExtendedPulseAlert();
  localBuzzer.service();
  serviceScaleCompletionBeep();
  finishLoopPhase(LoopPhase::ALERTS_AUDIO);
  servicePendingScaleTimerStop();
  serviceRemoteTimerStopRetry();
  serviceRemoteTimerCheck(loopScaleLink);
  finishLoopPhase(LoopPhase::ALERTS_TIMERS);
  pendingShotFinalizeTask();
  serviceScaleModeWatch(loopScaleLink, loopMachineBusy, loopMachineOn);
  finishLoopPhase(LoopPhase::SHOT_FINALIZE);
  publishControlGate();
  serviceMaintenanceCancellation();
  finishLoopPhase(LoopPhase::COMMANDS_GATE_MAINTENANCE);
  processWebCommands();
  serviceQuickSettingsRevert();
  serviceControlCommandResult();
  serviceMaintenanceLease();
  finishLoopPhase(LoopPhase::COMMANDS_WEB);
  // The iteration's link snapshot and machine status: they only select the
  // CPU power profile.
  servicePowerManagement(
      !wakeGestureConsumed &&
      (powerIntention.turnedOn || powerIntention.turnedOff), loopScaleLink,
      machineIntegrationPowerState(true));
  servicePendingResetHistoryClear();
  servicePendingPlannedRestart();
  serviceScheduledRestart();
  finishLoopPhase(LoopPhase::COMMANDS_POWER_RESTART);
  if (controlHousekeepingDue(loopStartedAtMs)) {
    serviceSerialLogDump();
    finishLoopPhase(LoopPhase::HOUSEKEEPING_SERIAL_LOG);
    serviceSerialCli();
    finishLoopPhase(LoopPhase::HOUSEKEEPING_SERIAL_CLI);
    serviceRuntimePersistence(loopScaleLink);
    finishLoopPhase(LoopPhase::HOUSEKEEPING_RUNTIME_PERSISTENCE);
    serviceShotStorePersistence();
    finishLoopPhase(LoopPhase::HOUSEKEEPING_SHOT_PERSISTENCE);
    servicePreferredScaleMacPersistence();
    finishLoopPhase(LoopPhase::HOUSEKEEPING_SCALE_PERSISTENCE);
    serviceWeightStreamTelemetry(loopScaleLink);
    finishLoopPhase(LoopPhase::HOUSEKEEPING_WEIGHT_TELEMETRY);
    // The status publish records its own contiguous sub-phases (gather,
    // store copy, lock+commit) on the shared phase timeline; a pass with no
    // publish records nothing, keeping the sub-phase averages comparable.
    serviceControlStatusPublish();
    serviceScaleConnectedLed(loopScaleLink);
    finishLoopPhase(LoopPhase::HOUSEKEEPING_LED);
  }
  static uint32_t watchdogFedAtMs = 0;
  if (watchdogFedAtMs == 0 ||
      elapsedMs(watchdogFedAtMs) >= TASK_WATCHDOG_FEED_INTERVAL_MS) {
    watchdogFedAtMs = loopStartedAtMs;
    if (!feedCurrentTaskWatchdog()) {
      reportTaskWatchdogFault();
      tripRelaySafety(RelaySafetyFault::TASK_WATCHDOG_FAILURE);
      requestSafeRestart();
      serviceSafetyHeartbeat(false);
      return;
    }
  }
  serviceSafetyHeartbeat(true);
  finishLoopPhase(LoopPhase::DIAGNOSTICS);
  processScaleWorkerEvents();
  finishLoopPhase(LoopPhase::FINAL_SCALE_DRAIN);
  const uint32_t executionUs = micros() - loopStartedAtUs;
  if (executionUs > loopMaxExecutionUs) {
    loopMaxExecutionUs = executionUs;
  }
  delayStartedAtUs = micros();
  controlIterationStartedAtMs.store(0, std::memory_order_release);
  requestedDelayMs = controlLoopTickDelayMs(loopScaleLink);
  vTaskDelay(pdMS_TO_TICKS(requestedDelayMs));
  delayReturnedAtUs = micros();
}

#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
// The control task. It starts at priority 1; setup() raises it before any
// worker exists.
void loopTask(void *) {
  setup();
  for (;;) loop();
}

// The image never confirms itself here: the bootloader rollback stays pending
// until OpenBrewByWeightNetwork has served its Web UI. A full or older-format
// NVS partition is erased and formatted before the control task starts.
extern "C" void app_main() {
  esp_err_t error = nvs_flash_init();
  if (error == ESP_ERR_NVS_NO_FREE_PAGES || error == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    const esp_partition_t *partition = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, nullptr);
    error = partition == nullptr ? ESP_ERR_NOT_FOUND
                                 : esp_partition_erase_range(partition, 0, partition->size);
    if (error == ESP_OK) error = nvs_flash_init();
  }
  nvsReadyAtBoot = error == ESP_OK;
  if (!nvsReadyAtBoot) ESP_LOGE("obbw.boot", "NVS init failed: %s", esp_err_to_name(error));
  xTaskCreatePinnedToCore(loopTask, "loopTask", CONTROL_TASK_STACK_SIZE, nullptr, 1, nullptr,
                          CONTROL_TASK_CORE);
}
#endif
