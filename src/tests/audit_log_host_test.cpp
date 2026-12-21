// Audit classification and RAM latch contracts (plan F1.A/F1.B): every ERROR
// is audit-worthy, WARNING codes enter through the curated allowlist, marked
// DEBUG codes only in verbose mode, and the latch ring rate-limits per code
// while common-ring behavior stays untouched.
#include "OpenBrewByWeightAuditLog.h"

#include <cassert>
#include <cstdio>
#include <cstring>

using namespace openbrewbyweight;

static void testClassification() {
  // ERROR and CRITICAL always qualify, regardless of the code.
  assert(auditWorthy(LogLevel::ERROR, DebugCode::CONFIG_ACCEPTED));
  assert(auditWorthy(LogLevel::CRITICAL, DebugCode::OTA_ROLLBACK_ARMED));
  // Allowlisted WARNING qualifies; an ordinary WARNING does not.
  assert(auditWorthy(LogLevel::WARNING, DebugCode::MACHINE_MUX_WAIT));
  assert(auditWorthy(LogLevel::WARNING, DebugCode::HEALTH_HEAP_LOW));
  assert(auditWorthy(LogLevel::WARNING, DebugCode::RELAY_GPIO_DESYNC));
  assert(!auditWorthy(LogLevel::WARNING, DebugCode::WEB_COMMAND_REJECTED));
  // Every listed code qualifies at the level its emitters log it with, or the
  // entry is dead. BOOT_RECOVERY_STACK alone picks its level when it is logged.
  for (const DebugCode code : AUDIT_WARNING_ALLOWLIST) {
    if (code != DebugCode::BOOT_RECOVERY_STACK)
      assert(auditWorthy(debugCodeDefaultLevel(code), code));
  }
  for (const DebugCode code : AUDIT_MILESTONES)
    assert(auditWorthy(debugCodeDefaultLevel(code), code));
  assert(auditWorthy(LogLevel::INFO, DebugCode::OTA_FLASH_COMMITTED));
  assert(!auditWorthy(LogLevel::NONE, DebugCode::OTA_FLASH_COMMITTED));
  // Any other INFO never qualifies; DEBUG only when marked and verbose is active.
  assert(!auditWorthy(LogLevel::INFO, DebugCode::MACHINE_MUX_WAIT));
  assert(!auditWorthy(LogLevel::DEBUG, DebugCode::MAINTENANCE_RESERVED));
  assert(auditWorthy(LogLevel::DEBUG, DebugCode::MAINTENANCE_RESERVED, true));
  assert(!auditWorthy(LogLevel::DEBUG, DebugCode::SCALE_SCAN_WAITING, true));
  // NONE is never audited even for allowlisted codes.
  assert(!auditWorthy(LogLevel::NONE, DebugCode::MACHINE_MUX_WAIT, true));
}

static size_t retainedCount(const AuditLogLatch &latch) {
  AuditRecord all[AUDIT_RECORD_CAPACITY];
  return latch.copyAfter(0, all, AUDIT_RECORD_CAPACITY);
}

static void testLatchCaptureAndPaging() {
  AuditLogLatch latch;
  assert(retainedCount(latch) == 0);
  assert(latch.latestSequence() == 0);
  assert(latch.add({100, 1000}, LogLevel::WARNING, DebugCategory::NETWORK,
                   DebugCode::MACHINE_MUX_WAIT, 850000, 12000,
                   "micra mutex wait while backflush poll held it"));
  assert(latch.add({400, 1300}, LogLevel::ERROR, DebugCategory::CONFIG,
                   DebugCode::CONFIG_REJECTED, 7, 0, nullptr));
  AuditRecord page[8];
  assert(latch.copyAfter(0, page, 8) == 2);
  assert(page[0].code == static_cast<uint8_t>(DebugCode::MACHINE_MUX_WAIT));
  assert(page[0].sequence == 1);
  assert(page[0].argument1 == 850000);
  assert(page[0].textLen > 0 && page[0].textLen < AUDIT_EXCERPT_BYTES);
  assert(strncmp(page[0].text, "micra mutex wait", 16) == 0);
  assert(page[1].sequence == 2);
  assert(page[1].textLen == 0 && page[1].text[0] == '\0');
  // Sequence paging mirrors the common ring: after=1 returns only newer.
  assert(latch.copyAfter(1, page, 8) == 1);
  assert(page[0].sequence == 2);
  assert(latch.latestSequence() == 2);
  // Zero-capacity and null-output reads are safe no-ops.
  assert(latch.copyAfter(0, nullptr, 0) == 0);
  assert(latch.copyAfter(0, page, 0) == 0);
}

static void testExcerptTruncation() {
  AuditLogLatch latch;
  const char *longDetail =
      "0123456789012345678901234567890123456789012345678901234567890123";
  assert(latch.add({10, 10}, LogLevel::ERROR, DebugCategory::SYSTEM,
                   DebugCode::INITIALIZATION_FAILED, 0, 0, longDetail));
  AuditRecord record;
  assert(latch.copyAfter(0, &record, 1) == 1);
  assert(record.textLen == AUDIT_EXCERPT_BYTES - 1);
  assert(record.text[AUDIT_EXCERPT_BYTES - 1] == '\0');
}

static void testPerCodeRateLimit() {
  AuditLogLatch latch;
  uint32_t atMs = 5000;
  for (uint8_t i = 0; i < AUDIT_RATE_LIMIT; ++i) {
    assert(latch.add({atMs, 100}, LogLevel::WARNING, DebugCategory::NETWORK,
                     DebugCode::MACHINE_MUX_WAIT, i, 0, nullptr));
  }
  assert(retainedCount(latch) == AUDIT_RATE_LIMIT);
  // The 11th event of the same code inside the window is suppressed.
  assert(!latch.add({atMs + 100, 100}, LogLevel::WARNING, DebugCategory::NETWORK,
                    DebugCode::MACHINE_MUX_WAIT, 10, 0, nullptr));
  assert(retainedCount(latch) == AUDIT_RATE_LIMIT);
  assert(latch.rateLimited() == 1);
  // A different code is unaffected by the saturated slot.
  assert(latch.add({atMs + 100, 100}, LogLevel::WARNING, DebugCategory::RELAY,
                   DebugCode::RELAY_GPIO_DESYNC, 1, 0, nullptr));
  // After the window rolls over the same code is admitted again.
  atMs += AUDIT_RATE_WINDOW_MS + 1;
  assert(latch.add({atMs, 100}, LogLevel::WARNING, DebugCategory::NETWORK,
                   DebugCode::MACHINE_MUX_WAIT, 20, 0, nullptr));
  assert(latch.rateLimited() == 1);
}

static void testRingWrapAndClear() {
  AuditLogLatch latch;
  // Spacing stays under ten events per rate window so every add is admitted.
  for (uint32_t i = 0; i < AUDIT_RECORD_CAPACITY + 10; ++i) {
    assert(latch.add({i * 6010, i}, LogLevel::ERROR, DebugCategory::SYSTEM,
                     DebugCode::INITIALIZATION_FAILED, static_cast<int32_t>(i),
                     0, nullptr));
  }
  assert(retainedCount(latch) == AUDIT_RECORD_CAPACITY);
  assert(latch.overwritten() == 10);
  AuditRecord page[AUDIT_RECORD_CAPACITY];
  assert(latch.copyAfter(0, page, AUDIT_RECORD_CAPACITY) ==
         AUDIT_RECORD_CAPACITY);
  assert(page[0].argument1 == 10);
  assert(page[AUDIT_RECORD_CAPACITY - 1].argument1 ==
          static_cast<int32_t>(AUDIT_RECORD_CAPACITY + 9));
  latch.clear();
  assert(retainedCount(latch) == 0);
  assert(latch.overwritten() == 0);
  assert(latch.rateLimited() == 0);
  assert(latch.latestSequence() == 0);
}

// The JSON surfaces rebuild the full detail from the stored whole-gram args
// plus the emit-time excerpt, so even records already on flash (arg-only)
// render with meaningful text instead of an empty column.
static void testFormatAuditRecordDetail() {
  char detail[128];
  AuditRecord record;
  record.code = static_cast<uint8_t>(DebugCode::HEALTH_HEAP_LOW);
  record.argument1 = 31000;
  record.argument2 = 12000;
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strcmp(detail,
                "health heap low free=31000 largest=12000"
                " (limits 49152/16384 bytes)") == 0);

  record = AuditRecord{};
  record.code = static_cast<uint8_t>(DebugCode::HEALTH_LOOP_GAP);
  record.argument1 = 320;
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strcmp(detail, "health loop gap high max=320 ms (limit 200 ms)") == 0);
  record.argument2 = 1500;
  record.textLen = 22;
  memcpy(record.text, "idle=300000 us flash=1", 22);
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strcmp(detail, "health loop gap high max=320 ms (limit 200 ms)"
                        " loop cpu=1500 us idle=300000 us flash=1") == 0);

  record = AuditRecord{};
  record.code = static_cast<uint8_t>(DebugCode::MACHINE_MUX_WAIT);
  record.argument1 = 25000;
  record.argument2 = 30000;
  record.textLen = 10;
  memcpy(record.text, "holder=net", 10);
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strcmp(detail,
                "machine service mux wait=25000 us hold=30000 us"
                " holder=net") == 0);

  record = AuditRecord{};
  record.code = static_cast<uint8_t>(DebugCode::STA_FAILED);
  record.argument1 = 6;
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strcmp(detail, "station connection failed: disconnected (status 6)") ==
         0);
  record.argument1 = 42;
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strcmp(detail, "station connection failed: unknown (status 42)") == 0);
  record.argument1 = 254;
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strcmp(detail, "station connection failed: stopped (status 254)") == 0);
  record.argument1 = 5;
  record.argument2 = packStaDisconnectDetail(200, -79);
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strcmp(detail, "station connection failed: connection lost (status 5)"
                        " reason=200 beacon timeout rssi=-79 dBm") == 0);
  record.argument1 = 6;
  record.argument2 = packStaDisconnectDetail(23, -61);
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strcmp(detail, "station connection failed: disconnected (status 6)"
                        " reason=23 rssi=-61 dBm") == 0);

  // Codes without a dedicated formatter still expose their recorded args.
  record = AuditRecord{};
  record.code = static_cast<uint8_t>(DebugCode::RELAY_GPIO_DESYNC);
  record.argument1 = 7;
  record.argument2 = -2;
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strcmp(detail, "arg1=7 arg2=-2") == 0);

  // Nothing recorded beyond the classification: empty detail, not invented.
  record = AuditRecord{};
  record.code = static_cast<uint8_t>(DebugCode::SAFETY_LOCKOUT_ACTIVE);
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(detail[0] == '\0');
  // Ring and last-words lines keep the headline ahead of the emitter's detail;
  // a detail-only code still renders its text alone.
  DebugEvent event;
  event.code = DebugCode::HEALTH_LOOP_GAP;
  event.argument1 = 505;
  event.argument2 = 1305;
  copyCString(event.text, sizeof(event.text), "idle=5119 us flash=0");
  formatDebugEventMessage(event, detail, sizeof(detail), "");
  assert(strcmp(detail, "health loop gap high max=505 ms (limit 200 ms)"
                        " loop cpu=1305 us idle=5119 us flash=0") == 0);
  event.code = DebugCode::SCALE_STALE_EVENT_REJECTED;
  formatDebugEventMessage(event, detail, sizeof(detail), "");
  assert(strcmp(detail, "idle=5119 us flash=0") == 0);
  // A short output buffer truncates safely instead of overflowing.
  char small[16];
  record.code = static_cast<uint8_t>(DebugCode::HEALTH_LOOP_GAP);
  record.argument1 = 320;
  formatAuditRecordDetail(record, small, sizeof(small));
  assert(strlen(small) < sizeof(small));
}

static const char *fakeTaskName(const void *task) {
  return static_cast<const char *>(task);
}

static int fakeNameLookups = 0;
static const char *countingTaskName(const void *task) {
  ++fakeNameLookups;
  return static_cast<const char *>(task);
}

static void testTickOccupancy() {
  static const char loop[] = "loopTask", wifi[] = "wifi", idle[] = "IDLE1",
                    httpd[] = "httpd", unknown[] = "my_new_task";
  TickOccupancyCore core;
  uint32_t us = 0;
  const auto tick = [&us] { return us += 1000; };
  // Epoch 4: the loop holds the core for 3 ticks, Wi-Fi for 5, idle for 2.
  for (int i = 0; i < 3; ++i) core.note(4, loop, countingTaskName, tick());
  for (int i = 0; i < 5; ++i) core.note(4, wifi, countingTaskName, tick());
  for (int i = 0; i < 2; ++i) core.note(4, idle, countingTaskName, tick());
  // The handle cache reads each name once while its task is current.
  assert(fakeNameLookups == 3);
  const TickOccupancyWindow window = core.read(4);
  assert(window.ticks == 10 && window.used == 3);
  TickOccupancySummary summary = summarizeTickOccupancy(window);
  // The control loop and idle never count as the busiest other task.
  assert(summary.topTask == static_cast<uint8_t>(GapTask::WIFI));
  assert(summary.topTicks == 5 && summary.idleTicks == 2 && summary.ticks == 10);
  assert(summary.replayed == 0);
  // An unknown name maps to OTHER and keeps its own slot.
  core.note(4, unknown, fakeTaskName, tick());
  assert(gapTaskForHash(core.read(4).slots[3].hash) == GapTask::OTHER);
  // The next epoch writes the other buffer: the closed window stays readable.
  core.note(5, httpd, fakeTaskName, tick());
  assert(core.read(4).ticks == 11 && core.read(5).ticks == 1);
  // Epoch 6 reuses epoch 4's buffer and starts empty; epoch 4 now reads empty.
  core.note(6, httpd, fakeTaskName, tick());
  assert(core.read(6).ticks == 1 && core.read(4).ticks == 0);
  // A window with no tick reads empty instead of returning stale counts.
  assert(core.read(9).ticks == 0 && core.read(9).used == 0);

  // A core that masks its tick for 300 ms gets the 299 late ones in a burst:
  // the window has every tick, and counts them as missed all the same.
  TickOccupancyCore masked;
  masked.note(8, wifi, fakeTaskName, us);
  us += 300000;
  for (int i = 0; i < 300; ++i) masked.note(8, wifi, fakeTaskName, us += 12);
  summary = summarizeTickOccupancy(masked.read(8));
  assert(summary.ticks == 301 && summary.replayed == 299);
  masked.note(10, wifi, fakeTaskName, tick());  // the buffer starts over
  assert(masked.read(10).replayed == 0);

  // More distinct tasks than slots overflow into otherTicks.
  static const char *const names[] = {"mdns", "httpd", "ota_worker", "webhook",
                                      "lm_cloud", "serial_log", "tiT", "sys_evt"};
  TickOccupancyCore busy;
  for (const char *name : names) busy.note(1, name, fakeTaskName, tick());
  for (int i = 0; i < 4; ++i) busy.note(1, names[7], fakeTaskName, tick());
  const TickOccupancyWindow full = busy.read(1);
  assert(full.used == TICK_OCCUPANCY_SLOTS && full.ticks == 12);
  assert(full.otherTicks == 12 - TICK_OCCUPANCY_SLOTS);
  summary = summarizeTickOccupancy(full);
  assert(summary.topTask == static_cast<uint8_t>(GapTask::OTHER));
}

static void testLoopGapEpisodes() {
  LoopGapEpisodeTracker tracker;
  bool latched = false;
  const uint32_t hour = LOOP_GAP_EPISODE_SUMMARY_MS;
  // Below the limit nothing opens.
  LoopGapWindowDecision decision = tracker.onWindow(latched, 1000, {150, 0}, {200, 80});
  assert(!latched && !decision.detail && !decision.summary);
  // The first window at the limit opens the episode with a detail record.
  decision = tracker.onWindow(latched, 2000, {300, 2}, {200, 80});
  assert(latched && decision.detail && !decision.summary);
  // A worse gap that misses the 25 % and 50 ms step is not recorded again.
  decision = tracker.onWindow(latched, 3000, {349, 1}, {200, 80});
  assert(!decision.detail);
  decision = tracker.onWindow(latched, 4000, {375, 1}, {200, 80});
  assert(decision.detail);
  // Between the clear and alert levels the episode stays open.
  decision = tracker.onWindow(latched, 5000, {120, 0}, {200, 80});
  assert(latched && !decision.detail && !decision.summary);
  // An hour after it opened, an ongoing summary follows, once.
  decision = tracker.onWindow(latched, 2000 + hour, {210, 1}, {200, 80});
  assert(decision.summary && decision.episode.ongoing == 1 && !decision.detail);
  assert(decision.maxGapMs == 375 && decision.durationS == hour / 1000U);
  decision = tracker.onWindow(latched, 3000 + hour, {210, 1}, {200, 80});
  assert(!decision.summary);
  // Clearing closes the episode with the final summary.
  decision = tracker.onWindow(latched, 4000 + hour, {40, 0}, {200, 80});
  assert(!latched && decision.summary && decision.episode.ongoing == 0);
  assert(decision.episode.windows == 5 && decision.episode.gaps == 6);
  assert(decision.episode.records == 2 && decision.episode.limitMs == 200);
  assert(decision.maxGapMs == 375);
  // The summary extension renders through the shared formatter.
  uint8_t extension[AUDIT_EXTENSION_BYTES] = {};
  encodeLoopGapEpisodeAudit(decision.episode, extension);
  char text[AUDIT_DETAIL_BYTES];
  size_t used = 0;
  text[0] = '\0';
  assert(formatAuditExtension(extension, 0, text, sizeof(text), used) && used > 0);
  // A new episode starts from scratch and records its first window.
  decision = tracker.onWindow(latched, 9000 + hour, {220, 1}, {200, 80});
  assert(latched && decision.detail);
}

// The id below 255 whose label is the longest.
static uint8_t longestLabel(const char *(*labelOf)(uint8_t)) {
  uint8_t longest = 0;
  for (uint8_t id = 0; id < 255; ++id) {
    if (strlen(labelOf(id)) > strlen(labelOf(longest))) longest = id;
  }
  return longest;
}

// A loop-gap record carries the longest detail: no record may lose its end,
// whatever it holds, and its export line must hold all of it, past the 256
// characters that once ended the export.
void testExportLineHoldsTheLongestDetail() {
  LoopGapAudit gap;
  gap.idleMs = gap.delayMs = gap.dispatchMs = gap.core0IdleMs = 65535;
  gap.powerProfile = longestLabel([](uint8_t id) {
    return id <= static_cast<uint8_t>(PowerProfile::MACHINE_ON)
               ? powerProfileName(static_cast<PowerProfile>(id)) : "unknown";
  });
  gap.cpuMhz = 240;
  for (size_t i = 0; i < GAP_TOP_PHASES; ++i) {
    gap.phase[i] = longestLabel(loopPhaseNameFor);
    gap.phase100us[i] = 65535;
  }
  const uint8_t miss = longestLabel([](uint8_t id) {
    return id <= (GAP_STACK_MISS_MASK >> GAP_STACK_MISS_SHIFT)
               ? loopStackMissLabel(static_cast<LoopStackMiss>(id)) : "";
  });
  gap.activity = static_cast<uint16_t>((0xffff & ~GAP_STACK_MISS_MASK) |
                                       (miss << GAP_STACK_MISS_SHIFT));
  gap.mutex = longestLabel(gapMutexLabel);
  gap.mutex100us = gap.core0TaskMs = gap.core1TaskMs = 65535;
  gap.core0Task = gap.core1Task = longestLabel(gapTaskLabel);
  gap.context = 0xff;
  gap.rssi = -128;
  gap.wifi = static_cast<uint8_t>(longestLabel([](uint8_t id) {
    return id < 16 ? gapWifiLinkLabel(id) : "";
  }) | longestLabel([](uint8_t id) {
    return (id & 0x0F) == 0 ? gapWifiPsLabel(id) : "";
  }));
  gap.windowHighGaps = gap.core1MissedTicks4ms = gap.core0MissedTicks4ms = 255;
  AuditRecord record;
  record.code = static_cast<uint8_t>(DebugCode::HEALTH_LOOP_GAP);
  record.level = static_cast<uint8_t>(LogLevel::WARNING);
  record.argument1 = INT32_MIN;
  record.argument2 = INT32_MAX;
  encodeLoopGapAudit(gap, record.extension);
  char detail[AUDIT_DETAIL_BYTES];
  formatAuditRecordDetail(record, detail, sizeof(detail));
  char unbounded[2 * AUDIT_DETAIL_BYTES];
  formatAuditRecordDetail(record, unbounded, sizeof(unbounded));
  assert(strlen(unbounded) > 700 && strcmp(detail, unbounded) == 0);
  assert(strstr(detail, "; gaps this window 255") != nullptr);
  char line[AUDIT_EXPORT_LINE_BYTES];
  const size_t length = formatAuditExportLine(record, line, sizeof(line));
  assert(length > 256 && length == strlen(line));
  assert(strncmp(line, "unset\t", 6) == 0);
  assert(strcmp(line + length - strlen(detail), detail) == 0);
  record.wallSec = 1796515200;  // 2026-12-06 00:00:00 UTC
  assert(formatAuditExportLine(record, line, sizeof(line)) > length);
  assert(strncmp(line, "2026-12-06 00:00:00 UTC\t", 24) == 0);
}

// Boot records name the reset and the uptime it ended; layout-3 records keep
// arg2 as the packed version and show no uptime. Crash records spell the
// capture outcome and the backtrace.
void testBootAndCrashRecordDetail() {
  AuditRecord record;
  record.code = static_cast<uint8_t>(DebugCode::BOOT_BANNER);
  record.argument1 = 342;
  record.argument2 = 7 * 3600 + 18 * 60 + 1;
  BootAudit boot;
  snprintf(boot.version, sizeof(boot.version), "%s", "2.1.0+132763d");
  snprintf(boot.machine, sizeof(boot.machine), "%s", "la-marzocco-li");
  boot.resetReason = 5;
  boot.settings = GAP_CONTEXT_IDLE_SAVING | 0x08;
  encodeBootAudit(boot, record.extension);
  char detail[AUDIT_DETAIL_BYTES];
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strstr(detail, "firmware boot (bootId=342)") != nullptr);
  assert(strstr(detail, "reset reason Interrupt WDT (chip: TIMG1 watchdog, core) after "
                        "7h 18m 1s, idle saving on") != nullptr);
  // A software restart names what asked for it.
  boot.resetReason = 3 | static_cast<uint8_t>(RestartCause::UPDATE) << 4;
  boot.settings = 0x0C;
  encodeBootAudit(boot, record.extension);
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strstr(detail, "reset reason Software: firmware update (chip: software, CPU) after "
                        "7h 18m 1s, idle saving off") != nullptr);
  boot.resetReason = 5;
  boot.settings = GAP_CONTEXT_IDLE_SAVING | 0x08;
  encodeBootAudit(boot, record.extension);
  record.extension[0] = AUDIT_LAYOUT_BOOT;
  record.argument2 = 0x00020100;
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strstr(detail, "reset reason Interrupt WDT (chip: TIMG1 watchdog, core), idle") !=
         nullptr);

  record = AuditRecord{};
  record.code = static_cast<uint8_t>(DebugCode::BOOT_CLOCK_SET);
  record.argument1 = 383;
  record.argument2 = 14;
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strcmp(detail, "clock set 14 s after boot 383") == 0);

  record = AuditRecord{};
  record.code = static_cast<uint8_t>(DebugCode::CRASH_CAPTURE);
  record.argument1 = 341;
  record.argument2 = static_cast<int32_t>(0x4201abcdU);
  CrashAudit crash;
  crash.outcome = static_cast<uint8_t>(CrashOutcome::NOT_WRITTEN) | CRASH_FLAG_CORE1 |
                  CRASH_FLAG_TRUNCATED;
  crash.resetReason = 5;
  crash.elfPrefix = 0x1a2b3c4d;
  crash.count = 21;
  encodeCrashAudit(crash, record.extension);
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strcmp(detail, "crash of boot 341, PC 0x4201abcd; no core dump was written, "
                        "reset Interrupt WDT, core 1, ELF 1a2b3c4d, 21 frames "
                        "(more not kept)") == 0);
  crash.first = 8;
  crash.count = 2;
  crash.frames[0] = 0x40378000;
  crash.frames[1] = 0x4201abcd;
  encodeCrashAudit(crash, record.extension);
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strstr(detail, "; frames 8-9: 0x40378000 0x4201abcd") != nullptr);
  CrashAudit saved;
  saved.outcome = static_cast<uint8_t>(CrashOutcome::SAVED);
  snprintf(saved.task, sizeof(saved.task), "%s", "loopTask");
  encodeCrashAudit(saved, record.extension);
  CrashAudit decoded;
  assert(decodeCrashAudit(record.extension, decoded) &&
         strcmp(decoded.task, "loopTask") == 0 && decoded.first == 0);
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strstr(detail, "; core dump saved, task loopTask") != nullptr);
  record.argument1 = 0;
  record.argument2 = 0;
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strncmp(detail, "crash of the previous boot; core dump saved", 43) == 0);
  assert(auditWorthy(debugCodeDefaultLevel(DebugCode::CRASH_CAPTURE),
                     DebugCode::CRASH_CAPTURE));

  // A blocked control loop's stack, read by the health task (layout 6).
  record = AuditRecord{};
  record.code = static_cast<uint8_t>(DebugCode::HEALTH_LOOP_GAP_STACK);
  record.argument1 = 412;
  record.argument2 = 120;
  LoopStackAudit stack;
  stack.flags = CRASH_FLAG_TRUNCATED;
  stack.count = LOOP_STACK_AUDIT_FRAMES;
  for (uint8_t i = 0; i < LOOP_STACK_AUDIT_FRAMES; ++i) stack.frames[i] = 0x42000000U + i;
  encodeLoopStackAudit(stack, record.extension);
  LoopStackAudit stackBack;
  assert(decodeLoopStackAudit(record.extension, stackBack) &&
         stackBack.count == LOOP_STACK_AUDIT_FRAMES &&
         stackBack.flags == CRASH_FLAG_TRUNCATED && stackBack.frames[7] == 0x42000007U);
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strcmp(detail, "loop blocked 120 ms into a 412 ms gap; backtrace 0x42000000 "
                        "0x42000001 0x42000002 0x42000003 0x42000004 0x42000005 "
                        "0x42000006 0x42000007 (more not kept)") == 0);
  stack = LoopStackAudit{};
  stack.flags = CRASH_FLAG_CORRUPT;
  stack.count = 1;
  stack.frames[0] = 0x40378000;
  encodeLoopStackAudit(stack, record.extension);
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strstr(detail, "; backtrace 0x40378000, backtrace corrupt") != nullptr);
  assert(auditWorthy(debugCodeDefaultLevel(DebugCode::HEALTH_LOOP_GAP_STACK),
                     DebugCode::HEALTH_LOOP_GAP_STACK));

  // An OTA image verification inside the gap is named among its activities.
  record = AuditRecord{};
  record.code = static_cast<uint8_t>(DebugCode::HEALTH_LOOP_GAP);
  record.argument1 = 412;
  LoopGapAudit gap;
  gap.activity = GAP_ACTIVITY_OTA_VERIFY;
  encodeLoopGapAudit(gap, record.extension);
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strstr(detail, "during OTA verify") != nullptr);
  // So is a sector write, and a gap without a stack record says why. Tasks
  // that held no tick and phases under 1 ms after the longest are left out.
  gap.activity = GAP_ACTIVITY_OTA_WRITE |
                 static_cast<uint16_t>(LoopStackMiss::NOT_SAMPLED) << GAP_STACK_MISS_SHIFT;
  gap.phase[0] = gap.phase[1] = 0;
  gap.phase100us[0] = 3125;
  gap.phase100us[1] = 2;
  encodeLoopGapAudit(gap, record.extension);
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strstr(detail, "; phases safety/health 312.5 ms; during OTA write; "
                        "no stack: health task never ran; machine") != nullptr);
  gap.activity = static_cast<uint16_t>(LoopStackMiss::RUNNING) << GAP_STACK_MISS_SHIFT;
  encodeLoopGapAudit(gap, record.extension);
  formatAuditRecordDetail(record, detail, sizeof(detail));
  assert(strstr(detail, "during") == nullptr);
  assert(strstr(detail, "; no stack: loop was running; ") != nullptr);

  AuditRecord test{};
  test.code = static_cast<uint8_t>(DebugCode::CRASH_TEST);
  test.argument1 = static_cast<int32_t>(crashTestModeFromName("hardware_watchdog"));
  formatAuditRecordDetail(test, detail, sizeof(detail));
  assert(strcmp(detail, "hardware watchdog armed") == 0);
  assert(crashTestModeFromName("interrupt_watchdog") == CrashTestMode::INTERRUPT_WATCHDOG);
  assert(crashTestModeFromName("panic") == CrashTestMode::NONE);
  assert(auditWorthy(debugCodeDefaultLevel(DebugCode::CRASH_TEST), DebugCode::CRASH_TEST));
}

int main() {
  testClassification();
  testLatchCaptureAndPaging();
  testExcerptTruncation();
  testPerCodeRateLimit();
  testRingWrapAndClear();
  testFormatAuditRecordDetail();
  testTickOccupancy();
  testLoopGapEpisodes();
  testExportLineHoldsTheLongestDetail();
  testBootAndCrashRecordDetail();
  printf("audit_log_host_test PASSED\n");
  return 0;
}
