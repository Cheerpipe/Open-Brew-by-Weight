// Serial/ESP-log sink and debug-event pipeline: ESP-log tag and level
// mapping, the queue-backed serial writer, ring retention policy, and the
// logEmit/addDebugEvent entry points. Part of the openBrewByWeight control TU;
// included at the position of the original definitions.

bool lastWordsWorthy(LogLevel level) {
  return lastWordsArmed && logLevelAtMost(level, LogLevel::WARNING);
}

// Under debugLogMutex. The line is written back at once: a reset drops the
// PSRAM cache, and the panic handler writes back only the shot trace.
void noteLastWordsLocked(Instant at, LogLevel level, DebugCategory category, DebugCode code,
                         int32_t argument1, int32_t argument2, const char *text) {
  const LastWordsLine &line = noteLastWords(lastWords, ++lastWordsSequence, at, level,
                                            category, code, argument1, argument2, text);
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  (void)esp_cache_msync(const_cast<LastWordsLine *>(&line), sizeof(line),
                        ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
#else
  (void)line;
#endif
}

// Boot, before anything can log a warning: the previous boot's last warnings
// and errors go back into the WebUI ring whatever it retains, and the store
// starts over. Out of line: its frame must not sit under setup()'s.
[[gnu::noinline]] void restoreLastWords(uint32_t resetReason) {
  LastWordsLine lines[LAST_WORDS_CAPACITY];
  const size_t count =
      collectLastWords(lastWords, shotTraceResetKeepsPsram(resetReason), lines);
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  (void)esp_cache_msync(&lastWords, sizeof(lastWords),
                        ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
#endif
  for (size_t index = 0; index < count; ++index) {
    const LastWordsLine &line = lines[index];
    DebugEvent event;
    event.code = static_cast<DebugCode>(line.code);
    event.argument1 = line.argument1;
    event.argument2 = line.argument2;
    copyCString(event.text, sizeof(event.text), line.text);
    char message[DEBUG_EVENT_TEXT_CAPACITY], restored[DEBUG_EVENT_TEXT_CAPACITY];
    formatDebugEventMessage(event, message, sizeof(message), FW_VERSION);
    // The ring keeps 127 characters: a short prefix leaves the rest to the line.
    const int prefix = snprintf(restored, sizeof(restored), "Before restart, %lu s up: ",
                                static_cast<unsigned long>(line.atMs / 1000U));
    copyCString(restored + prefix, sizeof(restored) - prefix, message);
    TaskLockGuard lock(debugLogMutex);
    debugLog.add({millis(), line.wallSec}, static_cast<LogLevel>(line.level),
                 static_cast<DebugCategory>(line.category), DebugCode::LOG_TEXT, 0, 0, restored);
  }
  lastWordsArmed = true;
}

// Retains one text line in the WebUI ring when its level passes retention.
void retainLogText(LogLevel level, DebugCategory category, const char *message) {
  const bool toRing = logLevelAtMost(level, currentRingRetainLogLevel());
  const bool toLast = lastWordsWorthy(level);
  if (!toRing && !toLast) return;
  const uint32_t atMs = millis();
  const Instant at{atMs, g_wallClock.nowUtcSec(atMs)};
  TaskLockGuard lock(debugLogMutex);
  if (toLast) noteLastWordsLocked(at, level, category, DebugCode::LOG_TEXT, 0, 0, message);
  if (!toRing) return;
  debugLog.add(at, level, category, DebugCode::LOG_TEXT, 0, 0, message);
  __atomic_store_n(&debugLogDroppedSnapshot, debugLog.overwritten(),
                   __ATOMIC_RELAXED);
}

// Where an ESP-IDF component's line belongs; the others stay system. body is
// the retained "TAG: text". An entry with its colon is one tag, one without is
// a family of tags.
DebugCategory espLogCategory(const char *body) {
  static constexpr struct {
    const char *tag;
    DebugCategory category;
  } tags[] = {
      {"NimBLE:", DebugCategory::BLE}, {"BLE_INIT:", DebugCategory::BLE},
      {"BT_INIT:", DebugCategory::BLE}, {"BLE_LOG:", DebugCategory::BLE},
      {"ble_log:", DebugCategory::BLE}, {"bt_hci_log:", DebugCategory::BLE},
      {"HCI_UTIL:", DebugCategory::BLE}, {"hci_uart:", DebugCategory::BLE},
      {"bt_osi_config:", DebugCategory::BLE}, {"ble_svc_gap:", DebugCategory::BLE},
      {"scale.nimble:", DebugCategory::BLE},
      {"websocket_client:", DebugCategory::MACHINE_LINK},  // its only user
      {"wifidrv:", DebugCategory::NETWORK}, {"wifi:", DebugCategory::NETWORK},
      {"wifi_init", DebugCategory::NETWORK}, {"ui_stream:", DebugCategory::NETWORK},
      {"HTTP_CLIENT:", DebugCategory::NETWORK}, {"httpd", DebugCategory::NETWORK},
      {"esp-tls", DebugCategory::NETWORK}, {"transport_", DebugCategory::NETWORK},
      {"esp_netif", DebugCategory::NETWORK}, {"mdns", DebugCategory::NETWORK}};
  for (const auto &entry : tags) {
    if (strncmp(body, entry.tag, strlen(entry.tag)) == 0) return entry.category;
  }
  return DebugCategory::SYSTEM;
}

#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
constexpr size_t ESP_LOG_TAG_CAPACITY = 24;
void espLogTag(DebugCategory category, char (&tag)[ESP_LOG_TAG_CAPACITY]) {
  snprintf(tag, sizeof(tag), "obbw.%s", debugCategoryName(category));
}

esp_log_level_t espLogLevel(LogLevel level) {
  switch (level) {
    // ESP-IDF has no critical/fatal level. Keep that distinction in the
    // application record and mark it in the emitted message.
    case LogLevel::CRITICAL:
    case LogLevel::ERROR: return ESP_LOG_ERROR;
    case LogLevel::WARNING: return ESP_LOG_WARN;
    case LogLevel::INFO: return ESP_LOG_INFO;
    case LogLevel::DEBUG: return ESP_LOG_DEBUG;
    case LogLevel::NONE: return ESP_LOG_NONE;
  }
  return ESP_LOG_NONE;
}

// ESP-IDF component lines (esp-tls, HTTP_CLIENT, ...) reach only this hook and
// production has no USB console, so the WebUI ring retains them too. obbw.*
// lines are already there. Log v1 format: "E (1234) tag: text\n".
void retainEspLogLine(const char *text) {
  const char *body = strstr(text, ") ");
  if (text[1] != ' ' || text[2] != '(' || body == nullptr ||
      strncmp(body + 2, "obbw.", 5) == 0 || !xPortCanYield()) {
    return;
  }
  char message[DEBUG_EVENT_TEXT_CAPACITY];
  copyCString(message, sizeof(message), body + 2);
  if (strcspn(body + 2, "\r\n") >= sizeof(message)) markCutText(message, sizeof(message));
  message[strcspn(message, "\r\n")] = '\0';
  retainLogText(text[0] == 'E'   ? LogLevel::ERROR
                : text[0] == 'W' ? LogLevel::WARNING
                : text[0] == 'I' ? LogLevel::INFO
                                 : LogLevel::DEBUG,
                espLogCategory(message), message);
}

int openBrewByWeightEspLogVprintf(const char *format, va_list args) {
  if (format == nullptr) {
    return 0;
  }
  // esp_log may invoke this callback concurrently. Never perform USB I/O in
  // the caller: CDC can block indefinitely when the host stops draining.
  SerialLogLine line;
  va_list copy;
  va_copy(copy, args);
  const int formatted = vsnprintf(line.text, sizeof(line.text), format, copy);
  va_end(copy);
  if (formatted <= 0) {
    return formatted;
  }
  // Benign IDF lines. BLE_INIT warns that light sleep is blocked, but this
  // firmware never enters light sleep. A client resetting its socket
  // (ECONNRESET: tab closed, phone asleep) is a normal disconnect that httpd
  // already closes, on the read side and mid-write of a response, as is the
  // WS header-byte read that follows it on a live WebSocket; the generic
  // uri-handler echo joins them because every real handler failure carries
  // its own obbw.* line. All stay DEBUG traces on both sinks. A bound UI
  // stream sends through uiStreamSend, whose rate-limited ui_stream warning
  // already reports each failed WS send with size, timing, and errno. The
  // Mahlkönig client's connection attempts to a grinder that is off join them:
  // its own line in the Web UI log carries the same error codes, once.
  if (strstr(line.text,
             "HTTP_CLIENT: Connection timed out before data was ready!") !=
          nullptr ||
      strstr(line.text, "BLE_INIT: light sleep mode will not be able") !=
          nullptr) {
    return 0;
  }
  if (strstr(line.text, "httpd_sock_err: error in send : 104") != nullptr ||
      strstr(line.text, "httpd_sock_err: error in recv : 104") != nullptr ||
      strstr(line.text, "httpd_uri: uri handler execution failed") !=
          nullptr ||
      strstr(line.text, "httpd_ws_get_frame_type: Failed to read header") !=
          nullptr ||
      strstr(line.text, "httpd_ws_send_frame_async: Failed to send WS") !=
          nullptr ||
      // The Mahlkönig client's own transport attempts: it logs their codes once.
      espLogQuietTask.load(std::memory_order_acquire) == xTaskGetCurrentTaskHandle()) {
    line.text[0] = 'D';
  }
  retainEspLogLine(line.text);
  // Without the USB sink, keep IDF's default console output, if any.
  if (serialLogQueue == nullptr) {
#if CONFIG_ESP_CONSOLE_NONE
    return formatted;
#else
    return vprintf(format, args);
#endif
  }
  if (!__atomic_load_n(&serialLogSinkEnabled, __ATOMIC_ACQUIRE)) {
    return 0;
  }
  size_t length = static_cast<size_t>(formatted);
  if (length >= sizeof(line.text)) {
    length = sizeof(line.text) - 1;
    (void)__atomic_add_fetch(&serialLogQueueTruncated, 1U, __ATOMIC_RELAXED);
  }
  line.length = static_cast<uint16_t>(length);
  if (xQueueSend(serialLogQueue, &line, 0) != pdTRUE) {
    (void)__atomic_add_fetch(&serialLogQueueDropped, 1U, __ATOMIC_RELAXED);
    return 0;
  }
  return static_cast<int>(length);
}

void serialLogTask(void *) {
  SerialLogLine line;
  for (;;) {
    if (drainSerialCliOutput()) continue;
    if (xQueueReceive(serialLogQueue, &line, pdMS_TO_TICKS(10)) == pdTRUE &&
        line.length > 0) {
      (void)Serial.write(reinterpret_cast<const uint8_t *>(line.text),
                         line.length);
    }
  }
}

bool initializeSerialLogSink() {
  if (serialLogQueue != nullptr && serialLogTaskHandle != nullptr) {
    return true;
  }
  constexpr size_t queueBytes = SERIAL_LOG_QUEUE_DEPTH * sizeof(SerialLogLine);
  serialLogQueueBytes = static_cast<uint8_t *>(
      allocInternal(queueBytes));
  if (serialLogQueueBytes == nullptr || !esp_ptr_internal(serialLogQueueBytes)) {
    heapCapsFree(serialLogQueueBytes);
    serialLogQueueBytes = nullptr;
    return false;
  }
  serialLogQueue = xQueueCreateStatic(
      SERIAL_LOG_QUEUE_DEPTH, sizeof(SerialLogLine), serialLogQueueBytes,
      &serialLogQueueStorage);
  if (serialLogQueue == nullptr) {
    releaseSerialLogStorage();
    return false;
  }
  serialCliOutputBytes = static_cast<uint8_t *>(
      allocExternal(SERIAL_CLI_OUTPUT_CAPACITY));
  if (serialCliOutputBytes == nullptr) {
    releaseSerialLogStorage();
    return false;
  }
  if (xTaskCreatePinnedToCore(serialLogTask, "serial_log", 3072, nullptr,
                             tskIDLE_PRIORITY, &serialLogTaskHandle, 0) !=
      pdPASS) {
    releaseSerialLogStorage();
    serialLogTaskHandle = nullptr;
    return false;
  }
  return true;
}

// Installed in every build so the WebUI ring sees IDF lines; the USB queue
// exists only when the console is enabled.
void installEspLogSink(bool usbSerial) {
  if (usbSerial) (void)initializeSerialLogSink();
  if (!serialLogSinkInstalled) {
    (void)esp_log_set_vprintf(openBrewByWeightEspLogVprintf);
    serialLogSinkInstalled = true;
  }
}

void configureEspLogRuntime() {
  const LogLevel applicationLevel = currentSerialLogLevel();
  const bool enabled = applicationLevel != LogLevel::NONE;
  // Close the sink first when disabling so another task cannot emit under the
  // old tag level while this update is in progress.
  if (!enabled) {
    __atomic_store_n(&serialLogSinkEnabled, false, __ATOMIC_RELEASE);
  }
  const esp_log_level_t level = espLogLevel(applicationLevel);
  for (size_t category = 0; category < DEBUG_CATEGORY_COUNT; ++category) {
    char tag[ESP_LOG_TAG_CAPACITY];
    espLogTag(static_cast<DebugCategory>(category), tag);
    esp_log_level_set(tag, level);
  }
  if (enabled) {
    __atomic_store_n(&serialLogSinkEnabled, true, __ATOMIC_RELEASE);
  }
}
#else
void installEspLogSink(bool) {}
void configureEspLogRuntime() {}
#endif

void latchControlCriticalLogging() {
  controlCriticalForLogging.store(true, std::memory_order_release);
}

void publishControlCriticalLoggingState() {
  const bool critical = session.active || relayCircuitClosed();
  controlCriticalForLogging.store(critical, std::memory_order_release);
}

bool serialApplicationLogAllowed() {
#if defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
  // Portable tests directly manipulate the control-owned fixtures.
  return !session.active && !circuitClosed;
#elif CONFIG_ESP_CONSOLE_NONE
  // No USB sink and no console: an obbw line would be formatted for nothing;
  // the WebUI ring already holds it.
  return serialLogQueue != nullptr &&
         !controlCriticalForLogging.load(std::memory_order_acquire);
#else
  return !controlCriticalForLogging.load(std::memory_order_acquire);
#endif
}

void emitEspLog(LogLevel level, DebugCategory category, const char *message) {
  if (message == nullptr || level == LogLevel::NONE) {
    return;
  }
#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
  char tag[ESP_LOG_TAG_CAPACITY];
  espLogTag(category, tag);
  const char *criticalPrefix =
      level == LogLevel::CRITICAL ? "[CRITICAL] " : "";
  // ESP_LOG_LEVEL accepts a runtime level without the ESP_LOGx local-level
  // compile-out and adds the standard severity, timestamp, tag and newline.
  ESP_LOG_LEVEL(espLogLevel(level), tag, "%s%s", criticalPrefix, message);
#else
  (void)category;
  Serial.println(message);
#endif
}

void writeSerialLogLine(const DebugEvent &event) {
  char message[128];
  formatDebugEventMessage(event, message, sizeof(message), FW_VERSION);
  emitEspLog(event.level, event.category, message);
}

void logText(LogLevel level, DebugCategory category, const char *message) {
  if (message == nullptr || level == LogLevel::NONE) {
    return;
  }
  retainLogText(level, category, message);
  if (logLevelAtMost(level, currentSerialLogLevel()) &&
      serialApplicationLogAllowed()) {
    emitEspLog(level, category, message);
  }
}

// Ad-hoc diagnostics are application logs too: retained in the WebUI ring and
// forwarded to esp_log.
void serialTraceCategory(LogLevel level, DebugCategory category,
                         const char *message) {
  logText(level, category, message);
}

extern "C" void openBrewByWeightScaleLog(uint8_t severity, bool transport,
                                         const char *message) {
  LogLevel level = LogLevel::DEBUG;
  if (severity == 4) {
    level = LogLevel::INFO;
  } else if (severity == 1) {
    level = LogLevel::WARNING;
  } else if (severity >= 2) {
    level = LogLevel::ERROR;
  }
  serialTraceCategory(
      level, transport ? DebugCategory::BLE : DebugCategory::SCALE, message);
}

// Formats only when logText would keep the line: the per-sample DEBUG traces
// would otherwise pay soft-double %f formatting for a discarded line.
void logTextv(LogLevel level, DebugCategory category, const char *fmt,
              va_list args) {
  if (fmt == nullptr ||
      (!logLevelAtMost(level, currentRingRetainLogLevel()) && !lastWordsWorthy(level) &&
       !(logLevelAtMost(level, currentSerialLogLevel()) &&
         serialApplicationLogAllowed()))) {
    return;
  }
  char line[DEBUG_EVENT_TEXT_CAPACITY];
  if (vsnprintf(line, sizeof(line), fmt, args) >= static_cast<int>(sizeof(line)))
    markCutText(line, sizeof(line));
  logText(level, category, line);
}

void serialTraceCategoryf(LogLevel level, DebugCategory category,
                          const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  logTextv(level, category, fmt, args);
  va_end(args);
}

// Verbose audit hunt session (Diagnostics toggle): marked DEBUG codes join
// the latch while the wall-clock deadline holds. The session lives in RAM
// like a profiler run — a reboot ends the hunt, the records it captured stay.
constexpr uint32_t AUDIT_VERBOSE_SESSION_SEC = 30 * 60;
uint32_t auditVerboseUntilUtcSec = 0;
bool auditVerboseActive() {
  return auditVerboseUntilUtcSec != 0 &&
         g_wallClock.nowUtcSec(millis()) < auditVerboseUntilUtcSec;
}
bool setAuditVerbose(bool on) {
  if (!on) {
    auditVerboseUntilUtcSec = 0;
    return true;
  }
  const uint32_t now = g_wallClock.nowUtcSec(millis());
  if (now == 0) return false;  // a hunt deadline needs a synced wall clock
  auditVerboseUntilUtcSec = now + AUDIT_VERBOSE_SESSION_SEC;
  serialTraceCategoryf(LogLevel::INFO, DebugCategory::SYSTEM,
                       "audit verbose session armed for %u s", AUDIT_VERBOSE_SESSION_SEC);
  return true;
}
uint32_t auditVerboseDeadline() {
  return auditVerboseActive() ? auditVerboseUntilUtcSec : 0;
}

// auditExtension (see OpenBrewByWeightLoopGapAudit.h) replaces the detail
// excerpt in the audit record only; the ring and serial keep the detail text.
void logEmitDetail(LogLevel level, DebugCategory category, DebugCode code,
                   int32_t argument1, int32_t argument2,
                   const char *detail, const uint8_t *auditExtension = nullptr) {
  if (level == LogLevel::NONE) {
    return;
  }
  const bool toSerial =
      logLevelAtMost(level, currentSerialLogLevel());
  const bool toRing =
      logLevelAtMost(level, currentRingRetainLogLevel());
  // Audit capture is level-independent: curated events enter the latch even
  // when neither serial nor ring retains them.
  const bool toAudit = auditWorthy(level, code, auditVerboseActive());
  const bool toLast = lastWordsWorthy(level);
  if (!toSerial && !toRing && !toAudit && !toLast) {
    return;
  }
  const uint32_t atMs = millis();
  const Instant at{atMs, g_wallClock.nowUtcSec(atMs)};

  {
    TaskLockGuard lock(debugLogMutex);
    if (toRing) {
      debugLog.add(at, level, category, code, argument1, argument2, detail);
      __atomic_store_n(&debugLogDroppedSnapshot, debugLog.overwritten(),
                       __ATOMIC_RELAXED);
    }
    if (toAudit) {
      auditLog.add(at, level, category, code, argument1, argument2, detail,
                   auditExtension);
    }
    if (toLast) noteLastWordsLocked(at, level, category, code, argument1, argument2, detail);
  }

  // Target builds enqueue in the bounded serial sink; host builds emit
  // synchronously into the test stub.
  if (toSerial && serialApplicationLogAllowed()) {
    DebugEvent event;
    event.atMs = at.monotonicMs;
    event.wallSec = at.utcSec;
    event.level = level;
    event.category = category;
    event.code = code;
    event.argument1 = argument1;
    event.argument2 = argument2;
    if (detail != nullptr) {
      copyCString(event.text, sizeof(event.text), detail);
    }
    writeSerialLogLine(event);
  }
}

void logEmit(LogLevel level, DebugCategory category, DebugCode code,
             int32_t argument1 = 0, int32_t argument2 = 0) {
  logEmitDetail(level, category, code, argument1, argument2, nullptr);
}

// A debug event whose audit record carries a binary extension in place of
// the detail excerpt (the ring and serial still show the detail).
void addDebugEventAudit(DebugCategory category, DebugCode code, int32_t argument1,
                        int32_t argument2, const char *detail,
                        const uint8_t *auditExtension) {
  if (shotTrace().capturing()) shotTrace().noteDebug(code, argument1, argument2, millis());
  logEmitDetail(debugCodeDefaultLevel(code), category, code, argument1,
                argument2, detail, auditExtension);
}

// Every debug event also reaches the shot trace while its window is open,
// whatever the log levels retain.
void addDebugEventAt(LogLevel level, DebugCategory category, DebugCode code,
                     int32_t argument1, int32_t argument2) {
  if (shotTrace().capturing()) shotTrace().noteDebug(code, argument1, argument2, millis());
  logEmit(level, category, code, argument1, argument2);
}
void addDebugEvent(DebugCategory category, DebugCode code,
                   int32_t argument1 = 0, int32_t argument2 = 0) {
  addDebugEventAt(debugCodeDefaultLevel(code), category, code, argument1, argument2);
}

void addDebugEventDetail(DebugCategory category, DebugCode code,
                         int32_t argument1, int32_t argument2,
                         const char *detail) {
  addDebugEventAudit(category, code, argument1, argument2, detail, nullptr);
}

// A link event: the audit keeps its binary extension, and the log writes out
// the same fields and `logOnly`. A log line holds 127 characters, so a longer
// text goes on, from a comma, in lines of its own.
void addLinkEvent(DebugCategory category, DebugCode code, int32_t argument1,
                  int32_t argument2, const uint8_t *extension, const char *logOnly) {
  char text[384] = {};
  size_t used = 0;
  formatLinkAuditExtension(extension, argument2, text, sizeof(text), used);
  loop_gap_audit_detail::append(text, sizeof(text), used, "%s", logOnly);
  DebugEvent headline;
  headline.code = code;
  headline.argument1 = argument1;
  headline.argument2 = argument2;
  char line[DEBUG_EVENT_TEXT_CAPACITY];
  formatDebugEventMessage(headline, line, sizeof(line), FW_VERSION);
  size_t room = sizeof(line) - 1 - strlen(line);
  const char *rest = text;
  for (bool first = true; first || *rest != '\0'; first = false) {
    size_t length = strlen(rest);
    if (length > room) {
      for (length = room; length > 1 && rest[length] != ','; --length) {}
      if (length <= 1) length = room;
    }
    snprintf(line, sizeof(line), "%.*s", static_cast<int>(length), rest);
    if (first) {
      addDebugEventAudit(category, code, argument1, argument2, line, extension);
      room = sizeof(line) - 1 - strlen("... ");
    } else {
      serialTraceCategoryf(debugCodeDefaultLevel(code), category, "... %s", line);
    }
    rest += length;
    rest += strspn(rest, ", ");
  }
}

// Scale profile note path sinks (declared in OpenBrewByWeightScaleProfiler.h).
void openbrewbyweight::shotTraceNoteProfileEvent(const ScaleProfileRecord &event,
                                                 uint32_t nowMs) {
  shotTrace().noteProfile(event, nowMs);
}
void openbrewbyweight::shotTraceNoteDroppedFrame(bool stale) {
  shotTrace().noteDroppedFrame(stale);
}

#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
// Panic handler only: the raw ROM write-back, no locks (the other core is
// stopped). Tasks go through esp_cache_msync and its cache spinlock.
void IRAM_ATTR openbrewbyweight::shotTraceWriteBackForPanic() {
  Cache_WriteBack_Addr(reinterpret_cast<uint32_t>(&shotTraceStore), sizeof(shotTraceStore));
}
void openbrewbyweight::shotTraceWriteBack(const void *address, size_t bytes) {
  (void)esp_cache_msync(const_cast<void *>(address), bytes,
                        ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
}
void shotTraceWriteBackOnShutdown() {
  openbrewbyweight::shotTraceWriteBack(&shotTraceStore, sizeof(shotTraceStore));
}
#else
// Host spy: the magic of each header written back, in order.
uint32_t hostShotTraceWriteBackMagic[16] = {};
size_t hostShotTraceWriteBacks = 0;
void openbrewbyweight::shotTraceWriteBack(const void *address, size_t) {
  hostShotTraceWriteBackMagic[hostShotTraceWriteBacks++ % 16] =
      *static_cast<const uint32_t *>(address);
}
#endif
void openbrewbyweight::shotTraceLogRecoveryDropped(uint32_t crashedBootId) {
  serialTraceCategoryf(LogLevel::WARNING, DebugCategory::SYSTEM,
                       "Interrupted shot trace of boot %lu failed verification; dropped",
                       static_cast<unsigned long>(crashedBootId));
}

// Linea Micra WebSocket task hooks (declared in OpenBrewByWeightLaMarzoccoService.cpp).
void shotTraceNoteLaMarzoccoRx(uint32_t bytes) { shotTrace().noteLaMarzoccoRx(bytes); }
void shotTraceNoteLaMarzoccoSubscribed(bool subscribed) {
  shotTrace().noteLaMarzoccoSubscribed(subscribed);
}

uint32_t debugLogLatestSequence() {
  TaskLockGuard lock(debugLogMutex);
  return debugLog.latestSequence();
}

uint32_t debugLogLatestAlarmSequence() {
  TaskLockGuard lock(debugLogMutex);
  return debugLog.latestAlarmSequence();
}

size_t copyDebugEvents(uint32_t afterSequence, DebugEvent *output,
                       size_t capacity,
                       DebugLogReadMetadata *metadata = nullptr) {
  TaskLockGuard lock(debugLogMutex);
  const size_t copied =
      debugLog.copyAfter(afterSequence, output, capacity, metadata);
  if (metadata != nullptr) {
    metadata->serialDropped = serialLogDroppedCount();
    metadata->serialTruncated = serialLogTruncatedCount();
  }
  return copied;
}

size_t copyAuditEvents(uint32_t afterSequence, AuditRecord *output,
                       size_t capacity, AuditLosses *losses = nullptr) {
  if (losses != nullptr) {
    TaskLockGuard lock(debugLogMutex);
    *losses = {auditLog.overwritten(), auditLog.rateLimited()};
  }
  // Boot adoption mirrors every flushed record in the latch, so the durable
  // window only contributes records older than the latch's oldest page item;
  // both sources come back in ascending sequence order.
  AuditRecord probe[1];
  uint32_t latchOldest = 0;
  {
    TaskLockGuard lock(debugLogMutex);
    if (auditLog.copyAfter(afterSequence, probe, 1) > 0) {
      latchOldest = probe[0].sequence;
    }
  }
  size_t filled = 0;
  if (latchOldest == 0 || latchOldest > afterSequence + 1) {
    constexpr size_t kDurablePage = 4;  // stack-bound: records carry extensions
    AuditRecord durablePage[kDurablePage];
    uint32_t durableAfter = afterSequence;
    uint32_t resumeSlot = 0;
    while (filled < capacity) {
      const size_t count = auditStoreCopyAfter(durableAfter, durablePage,
                                               kDurablePage, &resumeSlot);
      if (count == 0) break;
      for (size_t index = 0; index < count && filled < capacity; ++index) {
        if (latchOldest != 0 && durablePage[index].sequence >= latchOldest) {
          continue;  // already mirrored in the latch page
        }
        output[filled++] = durablePage[index];
      }
      durableAfter = durablePage[count - 1].sequence;
      if (count < kDurablePage) break;
    }
  }
  {
    TaskLockGuard lock(debugLogMutex);
    if (filled < capacity) {
      filled += auditLog.copyAfter(afterSequence, output + filled,
                                   capacity - filled);
    }
  }
  return filled;
}

// Explicit clear (endpoint / factory reset): erase the durable store first,
// then drop the latch so both surfaces agree the history is empty.
uint32_t auditLogLatestSequence() {
  TaskLockGuard lock(debugLogMutex);
  return auditLog.latestSequence();
}

void copyAuditStoreStatus(AuditStoreStatus &output) { output = auditStoreStatus(); }

void clearAuditLatch() {
  TaskLockGuard lock(debugLogMutex);
  auditLog.clear();
}

// Explicit clear (endpoint / factory reset): erase the durable store first,
// then drop the latch so both surfaces agree the history is empty. Declared
// in OpenBrewByWeightAuditStore.h; this TU fragment is its single definition.
namespace openbrewbyweight {
bool clearAuditStores() {
  if (!auditStoreEraseAll()) return false;
  clearAuditLatch();
  return true;
}
}  // namespace openbrewbyweight
