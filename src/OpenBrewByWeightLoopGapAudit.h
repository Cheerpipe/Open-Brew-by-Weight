#pragma once

#include <algorithm>
#include <iterator>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "OpenBrewByWeightGapActivity.h"
#include "OpenBrewByWeightPowerPolicy.h"
#include "OpenBrewByWeightResetHistory.h"
#include "OpenBrewByWeightLoopPhase.h"

namespace openbrewbyweight {

// Binary audit extensions. A record that carries one keeps schema version 0,
// an empty text excerpt, and these bytes in the slot area the excerpt and its
// padding used to fill, so firmware without this decoder still accepts the
// record (the checksum already covered those bytes) and shows its arguments.
// Byte 0 names the layout; 0 means "no extension" (every older record).
constexpr size_t AUDIT_EXTENSION_BYTES = 37;
constexpr uint8_t AUDIT_LAYOUT_NONE = 0;
constexpr uint8_t AUDIT_LAYOUT_LOOP_GAP = 1;
constexpr uint8_t AUDIT_LAYOUT_LOOP_GAP_EPISODE = 2;
constexpr uint8_t AUDIT_LAYOUT_BOOT = 3;
constexpr uint8_t AUDIT_LAYOUT_CRASH = 4;
// Layout 3 bytes; arg2 holds the uptime the reset ended (s) instead of the
// packed firmware version, which the version text already carries.
constexpr uint8_t AUDIT_LAYOUT_BOOT_UPTIME = 5;
constexpr uint8_t AUDIT_LAYOUT_LOOP_STACK = 6;
// Layouts 7 to 11 live in OpenBrewByWeightLinkAudit.h.
constexpr uint8_t AUDIT_LAYOUT_WIFI_JOIN = 7;
constexpr uint8_t AUDIT_LAYOUT_WIFI_LOSS = 8;
constexpr uint8_t AUDIT_LAYOUT_SCALE_CONNECT = 9;
constexpr uint8_t AUDIT_LAYOUT_SCALE_DISCONNECT = 10;
constexpr uint8_t AUDIT_LAYOUT_LINK_SIGNAL = 11;
// Room for the longest rendering of any layout, whatever the record holds: a
// loop gap with every list full and every number saturated takes 750
// characters (audit_log_host_test measures it). Too much for a small stack.
constexpr size_t AUDIT_DETAIL_BYTES = 768;

// Tasks named in loop-gap records. Ids are persisted: never renumber or
// reuse one. The tick hook keys tasks by a hash of their FreeRTOS name, so it
// never keeps a task handle that could outlive its task.
enum class GapTask : uint8_t {
  NONE = 0,
  CONTROL = 1,
  SCALE_WORKER = 2,
  SETTINGS_PERSIST = 3,
  HEALTH = 4,
  NETWORK_MANAGER = 5,
  MDNS = 6,
  HTTPD = 7,
  OTA_WORKER = 8,
  WEBHOOK = 9,
  LM_CLOUD = 10,
  WEBSOCKET = 11,
  SERIAL_LOG = 12,
  IDLE = 13,
  IPC0 = 14,
  IPC1 = 15,
  ESP_TIMER = 16,
  TIMER_SERVICE = 17,
  TCPIP = 18,
  WIFI = 19,
  ARDUINO_EVENTS = 20,
  SYSTEM_EVENTS = 21,
  NIMBLE_HOST = 22,
  BT_CONTROLLER = 23,
  MAIN = 24,
  FW_UPDATE = 25,
  OTHER = 254,
};

struct GapTaskName {
  GapTask task;
  const char *name;
};

// FreeRTOS names (16-byte limit) of every task the firmware or ESP-IDF
// creates. The web contract test fails when firmware creates a task that is
// missing here.
constexpr GapTaskName GAP_TASK_NAMES[] = {
    {GapTask::CONTROL, "loopTask"},
    {GapTask::SCALE_WORKER, "scale_worker"},
    {GapTask::SETTINGS_PERSIST, "settings_persist"},
    {GapTask::HEALTH, "health"},
    {GapTask::NETWORK_MANAGER, "network_manager"},
    {GapTask::MDNS, "mdns"},
    {GapTask::HTTPD, "httpd"},
    {GapTask::OTA_WORKER, "ota_worker"},
    {GapTask::WEBHOOK, "webhook"},
    {GapTask::LM_CLOUD, "lm_cloud"},
    {GapTask::WEBSOCKET, "websocket_task"},
    {GapTask::SERIAL_LOG, "serial_log"},
    {GapTask::IDLE, "IDLE0"},
    {GapTask::IDLE, "IDLE1"},
    {GapTask::IPC0, "ipc0"},
    {GapTask::IPC1, "ipc1"},
    {GapTask::ESP_TIMER, "esp_timer"},
    {GapTask::TIMER_SERVICE, "Tmr Svc"},
    {GapTask::TCPIP, "tiT"},
    {GapTask::WIFI, "wifi"},
    // Arduino's event task, gone since ESP-IDF-only builds; kept so older
    // persisted records still name it.
    {GapTask::ARDUINO_EVENTS, "arduino_events"},
    {GapTask::SYSTEM_EVENTS, "sys_evt"},
    {GapTask::NIMBLE_HOST, "nimble_host"},
    {GapTask::BT_CONTROLLER, "btController"},
    {GapTask::MAIN, "main"},
    {GapTask::FW_UPDATE, "fw_update"},
};
constexpr size_t GAP_TASK_NAME_COUNT = sizeof(GAP_TASK_NAMES) / sizeof(GAP_TASK_NAMES[0]);
constexpr size_t GAP_TASK_NAME_LIMIT = 16;

// FNV-1a over at most the FreeRTOS name limit, folded to 16 bits. Pure
// arithmetic so the tick ISR can run it from IRAM on a name in DRAM.
constexpr uint16_t gapTaskNameHash(const char *name) {
  uint32_t hash = 2166136261U;
  for (size_t i = 0; name != nullptr && i < GAP_TASK_NAME_LIMIT && name[i] != '\0'; ++i) {
    hash = (hash ^ static_cast<uint8_t>(name[i])) * 16777619U;
  }
  return static_cast<uint16_t>((hash >> 16) ^ (hash & 0xFFFFU));
}

constexpr bool gapTaskHashesDistinct() {
  for (size_t i = 0; i < GAP_TASK_NAME_COUNT; ++i) {
    for (size_t j = i + 1; j < GAP_TASK_NAME_COUNT; ++j) {
      if (GAP_TASK_NAMES[i].task != GAP_TASK_NAMES[j].task &&
          gapTaskNameHash(GAP_TASK_NAMES[i].name) ==
              gapTaskNameHash(GAP_TASK_NAMES[j].name)) {
        return false;
      }
    }
  }
  return true;
}
static_assert(gapTaskHashesDistinct(), "two gap task names share a hash");

inline GapTask gapTaskForHash(uint16_t hash) {
  const GapTaskName *entry =
      std::find_if(std::begin(GAP_TASK_NAMES), std::end(GAP_TASK_NAMES),
                   [hash](const GapTaskName &item) { return gapTaskNameHash(item.name) == hash; });
  return entry != std::end(GAP_TASK_NAMES) ? entry->task : GapTask::OTHER;
}

inline const char *gapTaskLabel(uint8_t id) {
  if (id == static_cast<uint8_t>(GapTask::OTHER)) return "other task";
  if (id == static_cast<uint8_t>(GapTask::IDLE)) return "idle";
  const GapTaskName *entry =
      std::find_if(std::begin(GAP_TASK_NAMES), std::end(GAP_TASK_NAMES),
                   [id](const GapTaskName &item) { return static_cast<uint8_t>(item.task) == id; });
  return entry != std::end(GAP_TASK_NAMES) ? entry->name : "none";
}

// Per-core task occupancy over one control-loop gap, sampled by the FreeRTOS
// tick hook on that core: which task the tick interrupted, so every value is
// in ticks (1 ms at CONFIG_FREERTOS_HZ=1000). The loop starts a new window at
// every iteration start by advancing the shared epoch; the window it closes
// is exactly the gap that just ended. Two buffers alternate by epoch parity,
// so the loop reads the closed window while the hooks fill the next one.
constexpr uint8_t TICK_OCCUPANCY_SLOTS = 6;
constexpr uint8_t TICK_OCCUPANCY_CACHE = 8;

// ESP-IDF's tick interrupt makes up for the ticks it missed by running the
// hook once for each, back to back: a tick this soon after the last one is a
// late one, and the core took no interrupt when it was due.
constexpr uint32_t TICK_REPLAY_MAX_US = 250;

struct TickOccupancySlot {
  uint16_t hash = 0;
  uint16_t ticks = 0;
};

struct TickOccupancyWindow {
  uint32_t epoch = 0;
  uint16_t ticks = 0;
  uint16_t otherTicks = 0;
  uint16_t replayed = 0;  // ticks whose interrupt came late, delivered in a burst
  uint8_t used = 0;
  TickOccupancySlot slots[TICK_OCCUPANCY_SLOTS] = {};
};

// note() and hashOf_() run from IRAM by being always inlined into the IRAM
// tick hook. IRAM_ATTR on these header functions is not enough: when the
// optimizer keeps an out-of-line copy (-Os, -Og), its COMDAT literal pool is
// placed in flash, after the IRAM code, and the l32r relocations fail to link.
class TickOccupancyCore {
 public:
  // Called from the tick ISR with the interrupted task's handle and name;
  // the name is read only on a cache miss, while that task is current and so
  // cannot be freed. Handles are compared, never dereferenced, afterwards.
  [[gnu::always_inline]] void note(uint32_t epoch, const void *task,
                                   const char *(*nameOf)(const void *), uint32_t nowUs) {
    TickOccupancyWindow &window = windows_[epoch & 1U];
    if (window.epoch != epoch) {
      window.epoch = epoch;
      window.ticks = 0;
      window.otherTicks = 0;
      window.replayed = 0;
      window.used = 0;
    }
    if (window.ticks != UINT16_MAX) ++window.ticks;
    if (nowUs - lastTickUs_ < TICK_REPLAY_MAX_US && window.replayed != UINT16_MAX)
      ++window.replayed;
    lastTickUs_ = nowUs;
    const uint16_t hash = hashOf_(task, nameOf);
    for (uint8_t i = 0; i < window.used; ++i) {
      if (window.slots[i].hash == hash) {
        if (window.slots[i].ticks != UINT16_MAX) ++window.slots[i].ticks;
        return;
      }
    }
    if (window.used < TICK_OCCUPANCY_SLOTS) {
      window.slots[window.used].hash = hash;
      window.slots[window.used].ticks = 1;
      ++window.used;
    } else if (window.otherTicks != UINT16_MAX) {
      ++window.otherTicks;
    }
  }

  // Copies the window of `epoch`; an empty window when no tick landed in it.
  TickOccupancyWindow read(uint32_t epoch) const {
    const TickOccupancyWindow &window = windows_[epoch & 1U];
    if (window.epoch != epoch) {
      TickOccupancyWindow empty;
      empty.epoch = epoch;
      return empty;
    }
    return window;
  }

 private:
  [[gnu::always_inline]] uint16_t hashOf_(const void *task,
                                          const char *(*nameOf)(const void *)) {
    for (uint8_t i = 0; i < TICK_OCCUPANCY_CACHE; ++i) {
      if (cacheTask_[i] == task && task != nullptr) return cacheHash_[i];
    }
    const char *name = nameOf != nullptr ? nameOf(task) : nullptr;
    uint32_t hash = 2166136261U;
    for (size_t i = 0; name != nullptr && i < GAP_TASK_NAME_LIMIT && name[i] != '\0'; ++i) {
      hash = (hash ^ static_cast<uint8_t>(name[i])) * 16777619U;
    }
    const uint16_t folded = static_cast<uint16_t>((hash >> 16) ^ (hash & 0xFFFFU));
    cacheTask_[cacheNext_] = task;
    cacheHash_[cacheNext_] = folded;
    cacheNext_ = static_cast<uint8_t>((cacheNext_ + 1U) % TICK_OCCUPANCY_CACHE);
    return folded;
  }

  TickOccupancyWindow windows_[2] = {};
  const void *cacheTask_[TICK_OCCUPANCY_CACHE] = {};
  uint16_t cacheHash_[TICK_OCCUPANCY_CACHE] = {};
  uint8_t cacheNext_ = 0;
  uint32_t lastTickUs_ = 0;
};

// The busiest task in a window other than idle and the control loop itself
// (its own CPU is reported separately), and the window's idle ticks.
struct TickOccupancySummary {
  uint8_t topTask = 0;
  uint16_t topTicks = 0;
  uint16_t idleTicks = 0;
  uint16_t ticks = 0;
  uint16_t replayed = 0;
};

inline TickOccupancySummary summarizeTickOccupancy(const TickOccupancyWindow &window) {
  TickOccupancySummary out;
  out.ticks = window.ticks;
  out.replayed = window.replayed;
  for (uint8_t i = 0; i < window.used && i < TICK_OCCUPANCY_SLOTS; ++i) {
    const GapTask task = gapTaskForHash(window.slots[i].hash);
    if (task == GapTask::IDLE) {
      out.idleTicks = static_cast<uint16_t>(out.idleTicks + window.slots[i].ticks);
    } else if (task != GapTask::CONTROL && window.slots[i].ticks > out.topTicks) {
      out.topTask = static_cast<uint8_t>(task);
      out.topTicks = window.slots[i].ticks;
    }
  }
  if (window.otherTicks > out.topTicks) {
    out.topTask = static_cast<uint8_t>(GapTask::OTHER);
    out.topTicks = window.otherTicks;
  }
  return out;
}

// Mutexes whose last wait a loop-gap record carries. Persisted ids.
enum class GapMutex : uint8_t {
  NONE = 0,
  MICRA_BACKFLUSH = 1,
  SCALE_EVENTS = 2,
  SHOT_STORE = 3,
  CONTROL_STATUS = 4,
};

inline const char *gapMutexLabel(uint8_t id) {
  switch (static_cast<GapMutex>(id)) {
    case GapMutex::MICRA_BACKFLUSH: return "Micra backflush";
    case GapMutex::SCALE_EVENTS: return "scale events";
    case GapMutex::SHOT_STORE: return "shot store";
    case GapMutex::CONTROL_STATUS: return "control status";
    case GapMutex::NONE: break;
  }
  return "none";
}

// Machine and power context at capture. Persisted bit positions.
constexpr uint8_t GAP_CONTEXT_MACHINE_ON = 1U << 0;
constexpr uint8_t GAP_CONTEXT_RELAY_CLOSED = 1U << 1;
constexpr uint8_t GAP_CONTEXT_SHOT_ACTIVE = 1U << 2;
constexpr uint8_t GAP_CONTEXT_BACKFLUSH = 1U << 3;
constexpr uint8_t GAP_CONTEXT_SCALE_CONNECTED = 1U << 4;
constexpr uint8_t GAP_CONTEXT_WEB_ACTIVE = 1U << 5;
constexpr uint8_t GAP_CONTEXT_IDLE_SAVING = 1U << 6;
constexpr uint8_t GAP_CONTEXT_PERFORMANCE_BOOST = 1U << 7;

// Station link state persisted in the low nibble of the Wi-Fi byte
// (StaState + 1; 0 = unknown), power-save mode (WifiPsLive) in the high one.
inline const char *gapWifiLinkLabel(uint8_t value) {
  switch (value & 0x0FU) {
    case 1: return "not configured";
    case 2: return "connecting";
    case 3: return "connected";
    case 4: return "failed";
    case 5: return "disconnected";
    default: return "unknown";
  }
}

inline const char *gapWifiPsLabel(uint8_t value) {
  switch (value >> 4) {
    case 1: return "off";
    case 2: return "min modem";
    case 3: return "max modem";
    default: return "unknown";
  }
}

constexpr uint8_t GAP_PHASE_NONE = 0xFF;
constexpr uint8_t GAP_TOP_PHASES = 3;

// Layout 1: one HEALTH_LOOP_GAP record. arg1 = gap ms, arg2 = loop CPU us.
struct LoopGapAudit {
  uint16_t idleMs = 0;        // loop-core idle task inside the gap
  uint16_t delayMs = 0;       // the loop's own delay call
  uint16_t dispatchMs = 0;    // delay return to the next loop start
  uint16_t core0IdleMs = 0;   // core-0 idle ticks inside the gap
  uint8_t powerProfile = 0;   // PowerProfile applied at capture
  uint8_t cpuMhz = 0;
  uint8_t phase[GAP_TOP_PHASES] = {GAP_PHASE_NONE, GAP_PHASE_NONE, GAP_PHASE_NONE};
  uint16_t phase100us[GAP_TOP_PHASES] = {};  // 0.1 ms units
  uint16_t activity = 0;      // GAP_ACTIVITY_* bits, LoopStackMiss in bits 10-12
  uint8_t mutex = 0;          // GapMutex with the longest last wait
  uint16_t mutex100us = 0;    // 0.1 ms units
  uint8_t core0Task = 0;      // GapTask
  uint16_t core0TaskMs = 0;
  uint8_t core1Task = 0;
  uint16_t core1TaskMs = 0;
  uint8_t context = 0;        // GAP_CONTEXT_* bits
  int8_t rssi = 0;
  uint8_t wifi = 0;
  uint8_t windowHighGaps = 0; // gaps at or above the alert limit this window
  uint8_t core1MissedTicks4ms = 0;  // gap ms without a core-1 tick when due, /4
  uint8_t core0MissedTicks4ms = 0;
};

// Layout 2: HEALTH_LOOP_GAP_EPISODE. arg1 = episode max gap ms, arg2 =
// episode duration s.
struct LoopGapEpisodeAudit {
  uint16_t windows = 0;       // health windows at or above the limit
  uint16_t gaps = 0;          // single gaps at or above the limit
  uint8_t records = 0;        // full gap records written for the episode
  uint8_t ongoing = 0;        // 1: hourly summary, 0: the episode cleared
  uint16_t limitMs = 0;
};

// Layouts 3 and 5: the audited boot record (BOOT_BANNER). arg1 = bootId,
// arg2 = packed firmware version (3) or the uptime the reset ended, s (5).
constexpr size_t BOOT_AUDIT_VERSION_BYTES = 20;
constexpr size_t BOOT_AUDIT_MACHINE_BYTES = 14;
constexpr uint8_t BOOT_AUDIT_ROM_REASON_MASK = 0x3F;
struct BootAudit {
  bool hasUptime = false;     // layout 5
  char version[BOOT_AUDIT_VERSION_BYTES + 1] = {};
  uint8_t resetReason = 0;    // esp_reset_reason_t | RestartCause << 4
  uint8_t settings = 0;       // GAP_CONTEXT_* power bits | chip reset cause (bits 0-5)
  char machine[BOOT_AUDIT_MACHINE_BYTES + 1] = {};
};

// Layout 4: CRASH_CAPTURE. arg1 = crashed bootId, arg2 = PC. A summary
// record (first == 0) names the outcome; up to CRASH_AUDIT_RECORDS - 1
// backtrace records follow it with CRASH_AUDIT_FRAMES frames each.
// Outcome ids are persisted: never renumber or reuse one.
enum class CrashOutcome : uint8_t {
  SAVED = 1,                // core dump kept in the crash archive
  NOT_WRITTEN = 2,          // ESP-IDF left the capture partition blank
  INVALID = 3,              // capture present but failed its check
  TOO_LARGE = 4,
  IO_ERROR = 5,
  BOOT_ID_UNAVAILABLE = 6,
};
constexpr uint8_t CRASH_AUDIT_FRAMES = 7;
constexpr uint8_t CRASH_AUDIT_RECORDS = 4;
constexpr uint8_t CRASH_AUDIT_TASK_BYTES = CRASH_AUDIT_FRAMES * 4;
constexpr uint8_t CRASH_FLAG_CORE1 = 0x10;
constexpr uint8_t CRASH_FLAG_CORRUPT = 0x20;     // backtrace ended corrupt
constexpr uint8_t CRASH_FLAG_TRUNCATED = 0x40;   // more frames than recorded
constexpr uint8_t CRASH_FLAG_HARDWARE = 0x80;    // a watchdog reset the chip, not the panic handler
struct CrashAudit {
  uint8_t outcome = 0;        // CrashOutcome | CRASH_FLAG_* bits
  uint8_t resetReason = 0;
  uint32_t elfPrefix = 0;     // first 4 bytes of the crashed image's ELF SHA-256
  uint8_t first = 0;          // 0: summary; else the first frame (1-based)
  uint8_t count = 0;          // summary: frames recorded; else frames here
  uint32_t frames[CRASH_AUDIT_FRAMES] = {};
  char task[CRASH_AUDIT_TASK_BYTES + 1] = {};  // summary of a saved dump
};

// Layout 6: HEALTH_LOOP_GAP_STACK, right after the detailed record of the gap
// it explains. arg1 = that gap, ms; arg2 = how long the iteration had run when
// the health task read the blocked loop's stack, ms. Frames newest first.
constexpr uint8_t LOOP_STACK_AUDIT_FRAMES = 8;
struct LoopStackAudit {
  uint8_t flags = 0;  // CRASH_FLAG_CORRUPT | CRASH_FLAG_TRUNCATED
  uint8_t count = 0;
  uint32_t frames[LOOP_STACK_AUDIT_FRAMES] = {};
};

// Why a loop gap has no stack record. Persisted ids (LoopGapAudit::activity).
enum class LoopStackMiss : uint8_t {
  NONE = 0,         // the stack was read, or the gap is too short to expect one
  NOT_SAMPLED = 1,  // the health task never ran while the iteration lasted
  RUNNING = 2,      // the loop held its core instead of waiting
  READY = 3,        // the loop could run, but another task held its core
  UNREADABLE = 4,   // the loop moved on during the read
};
constexpr uint8_t GAP_STACK_MISS_SHIFT = 10;
constexpr uint16_t GAP_STACK_MISS_MASK = 7U << GAP_STACK_MISS_SHIFT;

inline const char *loopStackMissLabel(LoopStackMiss miss) {
  switch (miss) {
    case LoopStackMiss::NONE: break;
    case LoopStackMiss::NOT_SAMPLED: return "health task never ran";
    case LoopStackMiss::RUNNING: return "loop was running";
    case LoopStackMiss::READY: return "loop was kept off its core";
    case LoopStackMiss::UNREADABLE: return "loop moved on";
  }
  return "unknown";
}

// One health-task look at the control loop's stack.
struct LoopStackCapture {
  uint32_t iterationStartedAtMs = 0;  // the loop iteration it belongs to; 0: none
  uint32_t elapsedMs = 0;             // how long that iteration had run
  LoopStackAudit stack;
  LoopStackMiss miss = LoopStackMiss::NONE;
};

namespace loop_gap_audit_detail {

inline void put16(uint8_t *&cursor, uint16_t value) {
  *cursor++ = static_cast<uint8_t>(value);
  *cursor++ = static_cast<uint8_t>(value >> 8);
}

inline uint16_t get16(const uint8_t *&cursor) {
  const uint16_t value = static_cast<uint16_t>(cursor[0] | (cursor[1] << 8));
  cursor += 2;
  return value;
}

inline void putText(uint8_t *&cursor, const char *text, size_t width) {
  size_t i = 0;
  for (; text != nullptr && i < width && text[i] != '\0'; ++i) {
    *cursor++ = static_cast<uint8_t>(text[i]);
  }
  for (; i < width; ++i) *cursor++ = 0;
}

inline void getText(const uint8_t *&cursor, char *text, size_t width) {
  for (size_t i = 0; i < width; ++i) {
    const uint8_t value = *cursor++;
    text[i] = value >= 0x20U && value < 0x7FU ? static_cast<char>(value) : '\0';
  }
  text[width] = '\0';
}

// Appends printf output, keeping the buffer terminated when it runs out.
inline void append(char *output, size_t capacity, size_t &used, const char *format, ...)
    __attribute__((format(printf, 4, 5)));
inline void append(char *output, size_t capacity, size_t &used, const char *format, ...) {
  if (used + 1 >= capacity) return;
  va_list args;
  va_start(args, format);
  const int written = vsnprintf(output + used, capacity - used, format, args);
  va_end(args);
  if (written > 0) used = used + static_cast<size_t>(written) < capacity
                              ? used + static_cast<size_t>(written) : capacity - 1;
}

}  // namespace loop_gap_audit_detail

inline uint16_t saturate16(uint32_t value) {
  return value > UINT16_MAX ? UINT16_MAX : static_cast<uint16_t>(value);
}

inline uint8_t saturate8(uint32_t value) {
  return value > UINT8_MAX ? UINT8_MAX : static_cast<uint8_t>(value);
}

inline void encodeLoopGapAudit(const LoopGapAudit &in, uint8_t *out) {
  using namespace loop_gap_audit_detail;
  uint8_t *cursor = out;
  *cursor++ = AUDIT_LAYOUT_LOOP_GAP;
  put16(cursor, in.idleMs);
  put16(cursor, in.delayMs);
  put16(cursor, in.dispatchMs);
  put16(cursor, in.core0IdleMs);
  *cursor++ = in.powerProfile;
  *cursor++ = in.cpuMhz;
  for (uint8_t i = 0; i < GAP_TOP_PHASES; ++i) {
    *cursor++ = in.phase[i];
    put16(cursor, in.phase100us[i]);
  }
  put16(cursor, in.activity);
  *cursor++ = in.mutex;
  put16(cursor, in.mutex100us);
  *cursor++ = in.core0Task;
  put16(cursor, in.core0TaskMs);
  *cursor++ = in.core1Task;
  put16(cursor, in.core1TaskMs);
  *cursor++ = in.context;
  *cursor++ = static_cast<uint8_t>(in.rssi);
  *cursor++ = in.wifi;
  *cursor++ = in.windowHighGaps;
  *cursor++ = in.core1MissedTicks4ms;
  *cursor++ = in.core0MissedTicks4ms;
}

inline bool decodeLoopGapAudit(const uint8_t *in, LoopGapAudit &out) {
  using namespace loop_gap_audit_detail;
  out = LoopGapAudit{};
  if (in[0] != AUDIT_LAYOUT_LOOP_GAP) return false;
  const uint8_t *cursor = in + 1;
  out.idleMs = get16(cursor);
  out.delayMs = get16(cursor);
  out.dispatchMs = get16(cursor);
  out.core0IdleMs = get16(cursor);
  out.powerProfile = *cursor++;
  out.cpuMhz = *cursor++;
  for (uint8_t i = 0; i < GAP_TOP_PHASES; ++i) {
    out.phase[i] = *cursor++;
    out.phase100us[i] = get16(cursor);
  }
  out.activity = get16(cursor);
  out.mutex = *cursor++;
  out.mutex100us = get16(cursor);
  out.core0Task = *cursor++;
  out.core0TaskMs = get16(cursor);
  out.core1Task = *cursor++;
  out.core1TaskMs = get16(cursor);
  out.context = *cursor++;
  out.rssi = static_cast<int8_t>(*cursor++);
  out.wifi = *cursor++;
  out.windowHighGaps = *cursor++;
  out.core1MissedTicks4ms = *cursor++;
  out.core0MissedTicks4ms = *cursor++;
  return true;
}

inline void encodeLoopGapEpisodeAudit(const LoopGapEpisodeAudit &in, uint8_t *out) {
  using namespace loop_gap_audit_detail;
  uint8_t *cursor = out;
  *cursor++ = AUDIT_LAYOUT_LOOP_GAP_EPISODE;
  put16(cursor, in.windows);
  put16(cursor, in.gaps);
  *cursor++ = in.records;
  *cursor++ = in.ongoing;
  put16(cursor, in.limitMs);
}

inline bool decodeLoopGapEpisodeAudit(const uint8_t *in, LoopGapEpisodeAudit &out) {
  using namespace loop_gap_audit_detail;
  out = LoopGapEpisodeAudit{};
  if (in[0] != AUDIT_LAYOUT_LOOP_GAP_EPISODE) return false;
  const uint8_t *cursor = in + 1;
  out.windows = get16(cursor);
  out.gaps = get16(cursor);
  out.records = *cursor++;
  out.ongoing = *cursor++;
  out.limitMs = get16(cursor);
  return true;
}

inline void encodeBootAudit(const BootAudit &in, uint8_t *out) {
  using namespace loop_gap_audit_detail;
  uint8_t *cursor = out;
  *cursor++ = AUDIT_LAYOUT_BOOT_UPTIME;
  putText(cursor, in.version, BOOT_AUDIT_VERSION_BYTES);
  *cursor++ = in.resetReason;
  *cursor++ = in.settings;
  putText(cursor, in.machine, BOOT_AUDIT_MACHINE_BYTES);
}

inline bool decodeBootAudit(const uint8_t *in, BootAudit &out) {
  using namespace loop_gap_audit_detail;
  out = BootAudit{};
  if (in[0] != AUDIT_LAYOUT_BOOT && in[0] != AUDIT_LAYOUT_BOOT_UPTIME) return false;
  out.hasUptime = in[0] == AUDIT_LAYOUT_BOOT_UPTIME;
  const uint8_t *cursor = in + 1;
  getText(cursor, out.version, BOOT_AUDIT_VERSION_BYTES);
  out.resetReason = *cursor++;
  out.settings = *cursor++;
  getText(cursor, out.machine, BOOT_AUDIT_MACHINE_BYTES);
  return true;
}

static_assert(1 + 4 * 2 + 2 + GAP_TOP_PHASES * 3 + 2 + 3 + 3 + 3 + 6 <=
                  AUDIT_EXTENSION_BYTES,
              "loop-gap layout outgrew the audit extension");
static_assert(1 + BOOT_AUDIT_VERSION_BYTES + 2 + BOOT_AUDIT_MACHINE_BYTES <=
                  AUDIT_EXTENSION_BYTES,
              "boot layout outgrew the audit extension");

inline void encodeCrashAudit(const CrashAudit &in, uint8_t *out) {
  using namespace loop_gap_audit_detail;
  uint8_t *cursor = out;
  *cursor++ = AUDIT_LAYOUT_CRASH;
  *cursor++ = in.outcome;
  *cursor++ = in.resetReason;
  put16(cursor, static_cast<uint16_t>(in.elfPrefix));
  put16(cursor, static_cast<uint16_t>(in.elfPrefix >> 16));
  *cursor++ = in.first;
  *cursor++ = in.count;
  if (in.first == 0) {
    putText(cursor, in.task, CRASH_AUDIT_TASK_BYTES);
    return;
  }
  for (const uint32_t frame : in.frames) {
    put16(cursor, static_cast<uint16_t>(frame));
    put16(cursor, static_cast<uint16_t>(frame >> 16));
  }
}

inline void encodeLoopStackAudit(const LoopStackAudit &in, uint8_t *out) {
  using namespace loop_gap_audit_detail;
  uint8_t *cursor = out;
  *cursor++ = AUDIT_LAYOUT_LOOP_STACK;
  *cursor++ = static_cast<uint8_t>(in.flags | std::min(in.count, LOOP_STACK_AUDIT_FRAMES));
  for (const uint32_t frame : in.frames) {
    put16(cursor, static_cast<uint16_t>(frame));
    put16(cursor, static_cast<uint16_t>(frame >> 16));
  }
}

inline bool decodeLoopStackAudit(const uint8_t *in, LoopStackAudit &out) {
  using namespace loop_gap_audit_detail;
  out = LoopStackAudit{};
  if (in[0] != AUDIT_LAYOUT_LOOP_STACK) return false;
  const uint8_t *cursor = in + 1;
  out.flags = static_cast<uint8_t>(*cursor & (CRASH_FLAG_CORRUPT | CRASH_FLAG_TRUNCATED));
  out.count = std::min(static_cast<uint8_t>(*cursor++ & 0x0F), LOOP_STACK_AUDIT_FRAMES);
  for (uint32_t &frame : out.frames) {
    frame = get16(cursor);
    frame |= static_cast<uint32_t>(get16(cursor)) << 16;
  }
  return true;
}

static_assert(2 + LOOP_STACK_AUDIT_FRAMES * 4 <= AUDIT_EXTENSION_BYTES &&
                  LOOP_STACK_AUDIT_FRAMES <= 0x0F,
              "loop-stack layout outgrew the audit extension");

inline bool decodeCrashAudit(const uint8_t *in, CrashAudit &out) {
  using namespace loop_gap_audit_detail;
  out = CrashAudit{};
  if (in[0] != AUDIT_LAYOUT_CRASH) return false;
  const uint8_t *cursor = in + 1;
  out.outcome = *cursor++;
  out.resetReason = *cursor++;
  out.elfPrefix = get16(cursor);
  out.elfPrefix |= static_cast<uint32_t>(get16(cursor)) << 16;
  out.first = *cursor++;
  out.count = *cursor++;
  if (out.first == 0) {
    getText(cursor, out.task, CRASH_AUDIT_TASK_BYTES);
    return true;
  }
  if (out.count > CRASH_AUDIT_FRAMES) out.count = CRASH_AUDIT_FRAMES;
  for (uint32_t &frame : out.frames) {
    frame = get16(cursor);
    frame |= static_cast<uint32_t>(get16(cursor)) << 16;
  }
  return true;
}

static_assert(1 + 2 + 4 + 2 + CRASH_AUDIT_TASK_BYTES <= AUDIT_EXTENSION_BYTES,
              "crash layout outgrew the audit extension");

inline void formatLoopGapAudit(const LoopGapAudit &gap, char *output, size_t capacity,
                               size_t &used) {
  using loop_gap_audit_detail::append;
  append(output, capacity, used,
         "; idle %u ms (core 0: %u ms), delay %u ms, dispatch %u ms",
         gap.idleMs, gap.core0IdleMs, gap.delayMs, gap.dispatchMs);
  if (gap.core0MissedTicks4ms != 0 || gap.core1MissedTicks4ms != 0) {
    append(output, capacity, used, ", missed ticks core 0: %u ms, core 1: %u ms",
           gap.core0MissedTicks4ms * 4U, gap.core1MissedTicks4ms * 4U);
  }
  append(output, capacity, used, "; CPU %u MHz, profile %s", gap.cpuMhz,
         gap.powerProfile <= static_cast<uint8_t>(PowerProfile::MACHINE_ON)
             ? powerProfileName(static_cast<PowerProfile>(gap.powerProfile))
             : "unknown");
  append(output, capacity, used, "; phases");
  for (uint8_t i = 0; i < GAP_TOP_PHASES && gap.phase[i] != GAP_PHASE_NONE; ++i) {
    if (i > 0 && gap.phase100us[i] < 10) break;  // sorted: the rest explain nothing
    append(output, capacity, used, "%s %s %u.%u ms", i == 0 ? "" : ",",
           loopPhaseNameFor(gap.phase[i]), gap.phase100us[i] / 10U,
           gap.phase100us[i] % 10U);
  }
  if (gap.core0TaskMs != 0)
    append(output, capacity, used, "; core 0 ran %s %u ms", gapTaskLabel(gap.core0Task),
           gap.core0TaskMs);
  if (gap.core1TaskMs != 0)
    append(output, capacity, used, "; core 1 ran %s %u ms", gapTaskLabel(gap.core1Task),
           gap.core1TaskMs);
  if ((gap.activity & ~GAP_STACK_MISS_MASK) != 0) {
    static constexpr struct {
      uint16_t bit;
      const char *label;
    } kActivities[] = {
        {GAP_ACTIVITY_FLASH_IO, "flash"},
        {GAP_ACTIVITY_AUDIT_APPEND, "audit write"},
        {GAP_ACTIVITY_HEAP_WALK, "heap walk"},
        {GAP_ACTIVITY_TASK_SNAPSHOT, "task snapshot"},
        {GAP_ACTIVITY_OTA_VERIFY, "OTA verify"},
        {GAP_ACTIVITY_OTA_WRITE, "OTA write"},
        {GAP_ACTIVITY_PROFILER_SESSION, "profiler"},
        {GAP_ACTIVITY_HUNT_SESSION, "hunt"},
    };
    append(output, capacity, used, "; during");
    bool first = true;
    for (const auto &activity : kActivities) {
      if ((gap.activity & activity.bit) == 0) continue;
      append(output, capacity, used, "%s %s", first ? "" : ",", activity.label);
      first = false;
    }
  }
  if ((gap.activity & GAP_STACK_MISS_MASK) != 0) {
    append(output, capacity, used, "; no stack: %s",
           loopStackMissLabel(static_cast<LoopStackMiss>(
               (gap.activity & GAP_STACK_MISS_MASK) >> GAP_STACK_MISS_SHIFT)));
  }
  if (gap.mutex != 0) {
    append(output, capacity, used, "; last wait %s %u.%u ms", gapMutexLabel(gap.mutex),
           gap.mutex100us / 10U, gap.mutex100us % 10U);
  }
  append(output, capacity, used, "; machine %s, relay %s%s%s, scale %s%s%s%s",
         (gap.context & GAP_CONTEXT_MACHINE_ON) ? "on" : "off",
         (gap.context & GAP_CONTEXT_RELAY_CLOSED) ? "closed" : "open",
         (gap.context & GAP_CONTEXT_SHOT_ACTIVE) ? ", shot" : "",
         (gap.context & GAP_CONTEXT_BACKFLUSH) ? ", backflush" : "",
         (gap.context & GAP_CONTEXT_SCALE_CONNECTED) ? "linked" : "off",
         (gap.context & GAP_CONTEXT_WEB_ACTIVE) ? ", web open" : "",
         (gap.context & GAP_CONTEXT_IDLE_SAVING) ? ", idle saving" : "",
         (gap.context & GAP_CONTEXT_PERFORMANCE_BOOST) ? ", boost" : "");
  append(output, capacity, used, "; Wi-Fi %s %d dBm, power save %s; gaps this window %u",
         gapWifiLinkLabel(gap.wifi), gap.rssi, gapWifiPsLabel(gap.wifi),
         gap.windowHighGaps);
}

inline void formatLoopGapEpisodeAudit(const LoopGapEpisodeAudit &episode, char *output,
                                      size_t capacity, size_t &used) {
  loop_gap_audit_detail::append(
      output, capacity, used,
      "; %s, limit %u ms, %u windows and %u gaps above it, %u detailed records",
      episode.ongoing ? "still ongoing" : "cleared", episode.limitMs, episode.windows,
      episode.gaps, episode.records);
}

inline void formatBootAudit(const BootAudit &boot, int32_t argument2, char *output,
                            size_t capacity, size_t &used) {
  char reason[112] = {};
  formatResetReasonLine((boot.resetReason & 0x0F) |
                            (boot.settings & BOOT_AUDIT_ROM_REASON_MASK) << 8 |
                            (boot.resetReason >> 4) << 16,
                        boot.hasUptime ? argument2 : 0, reason, sizeof(reason));
  loop_gap_audit_detail::append(
      output, capacity, used, "; firmware %s, machine %s, %s, idle saving %s, boost %s",
      boot.version, boot.machine[0] != '\0' ? boot.machine : "unknown", reason,
      (boot.settings & GAP_CONTEXT_IDLE_SAVING) ? "on" : "off",
      (boot.settings & GAP_CONTEXT_PERFORMANCE_BOOST) ? "on" : "off");
}

inline const char *crashOutcomeName(uint8_t outcome) {
  switch (static_cast<CrashOutcome>(outcome & 0x0F)) {
    case CrashOutcome::SAVED: return "core dump saved";
    case CrashOutcome::NOT_WRITTEN: return "no core dump was written";
    case CrashOutcome::INVALID: return "core dump failed its check";
    case CrashOutcome::TOO_LARGE: return "core dump too large to keep";
    case CrashOutcome::IO_ERROR: return "core dump not copied (flash error)";
    case CrashOutcome::BOOT_ID_UNAVAILABLE: return "core dump not matched to a boot";
  }
  return "unknown outcome";
}

// Starts with "; " like every layout; the Web UI log line skips those two.
inline void formatCrashAudit(const CrashAudit &crash, char *output, size_t capacity,
                             size_t &used) {
  using loop_gap_audit_detail::append;
  if (crash.first != 0) {
    append(output, capacity, used, "; frames %u-%u:", crash.first,
           crash.first + crash.count - 1U);
    for (uint8_t i = 0; i < crash.count; ++i)
      append(output, capacity, used, " 0x%08lx", static_cast<unsigned long>(crash.frames[i]));
    return;
  }
  append(output, capacity, used, "; %s", crashOutcomeName(crash.outcome));
  if (crash.resetReason != 0)
    append(output, capacity, used, ", reset %s", safetyResetReasonName(crash.resetReason));
  if (crash.elfPrefix != 0)
    append(output, capacity, used, ", core %u, ELF %08lx",
           (crash.outcome & CRASH_FLAG_CORE1) ? 1U : 0U,
           static_cast<unsigned long>(crash.elfPrefix));
  if (crash.task[0] != '\0') append(output, capacity, used, ", task %s", crash.task);
  if (crash.count > 0) append(output, capacity, used, ", %u frames", crash.count);
  if (crash.outcome & CRASH_FLAG_TRUNCATED) append(output, capacity, used, " (more not kept)");
  if (crash.outcome & CRASH_FLAG_CORRUPT) append(output, capacity, used, ", backtrace corrupt");
  if (crash.outcome & CRASH_FLAG_HARDWARE)
    append(output, capacity, used, ", the watchdog reset the chip before the panic handler finished");
}

inline void formatLoopStackAudit(const LoopStackAudit &stack, char *output, size_t capacity,
                                 size_t &used) {
  using loop_gap_audit_detail::append;
  append(output, capacity, used, "; backtrace");
  for (uint8_t i = 0; i < stack.count; ++i)
    append(output, capacity, used, " 0x%08lx", static_cast<unsigned long>(stack.frames[i]));
  if (stack.flags & CRASH_FLAG_TRUNCATED) append(output, capacity, used, " (more not kept)");
  if (stack.flags & CRASH_FLAG_CORRUPT) append(output, capacity, used, ", backtrace corrupt");
}

// Latched loop-gap episodes (one health window per call). The first window at
// or above the limit opens an episode and gets a detailed record; later
// windows get one only when they beat the largest recorded gap by 25 % and
// 50 ms, which bounds an episode from 200 ms to the 5 s watchdog to about 15
// records. A summary follows every hour while the episode lasts and once
// when a window falls to the clear level. The latch flag stays external so
// diagnostics keep exporting it.
constexpr uint32_t LOOP_GAP_EPISODE_SUMMARY_MS = 60UL * 60UL * 1000UL;
constexpr uint32_t LOOP_GAP_EPISODE_MIN_STEP_MS = 50;

struct LoopGapWindowDecision {
  bool detail = false;
  bool summary = false;
  uint32_t maxGapMs = 0;   // episode maximum, for the summary's argument1
  uint32_t durationS = 0;  // episode length, for the summary's argument2
  LoopGapEpisodeAudit episode = {};
};

struct LoopGapWindow {
  uint32_t maxGapMs = 0;
  uint8_t highGaps = 0;
};

// A window at limitMs or above opens or continues an episode; one at clearMs
// or below ends it.
struct LoopGapThresholds {
  uint32_t limitMs = 0;
  uint32_t clearMs = 0;
};

class LoopGapEpisodeTracker {
 public:
  LoopGapWindowDecision onWindow(bool &latched, uint32_t nowMs, LoopGapWindow window,
                                 LoopGapThresholds thresholds) {
    const uint32_t maxGapMs = window.maxGapMs;
    LoopGapWindowDecision out;
    if (maxGapMs >= thresholds.limitMs) {
      if (!latched) {
        latched = true;
        *this = LoopGapEpisodeTracker{};
        startedAtMs_ = summaryAtMs_ = nowMs;
      }
      windows_ = saturate16(windows_ + 1U);
      gaps_ = saturate16(gaps_ + window.highGaps);
      if (maxGapMs > maxGapMs_) maxGapMs_ = maxGapMs;
      limitMs_ = saturate16(thresholds.limitMs);
      if (recordedMs_ == 0 || (uint64_t(maxGapMs) * 4U >= uint64_t(recordedMs_) * 5U &&
                               maxGapMs >= recordedMs_ + LOOP_GAP_EPISODE_MIN_STEP_MS)) {
        out.detail = true;
        recordedMs_ = maxGapMs;
        records_ = saturate8(records_ + 1U);
      }
    } else if (latched && maxGapMs <= thresholds.clearMs) {
      latched = false;
      return summarize_(out, nowMs, false);
    }
    if (latched && nowMs - summaryAtMs_ >= LOOP_GAP_EPISODE_SUMMARY_MS) {
      summaryAtMs_ = nowMs;
      summarize_(out, nowMs, true);
    }
    return out;
  }

 private:
  LoopGapWindowDecision &summarize_(LoopGapWindowDecision &out, uint32_t nowMs,
                                    bool ongoing) {
    out.summary = true;
    out.maxGapMs = maxGapMs_;
    out.durationS = (nowMs - startedAtMs_) / 1000U;
    out.episode.windows = windows_;
    out.episode.gaps = gaps_;
    out.episode.records = records_;
    out.episode.ongoing = ongoing ? 1 : 0;
    out.episode.limitMs = limitMs_;
    return out;
  }

  uint32_t startedAtMs_ = 0;
  uint32_t summaryAtMs_ = 0;
  uint32_t maxGapMs_ = 0;
  uint32_t recordedMs_ = 0;
  uint16_t windows_ = 0;
  uint16_t gaps_ = 0;
  uint16_t limitMs_ = 0;
  uint8_t records_ = 0;
};

// Renders any known extension after `used` bytes already in `output`.
inline bool formatAuditExtension(const uint8_t *extension, int32_t argument2, char *output,
                                 size_t capacity, size_t &used) {
  LoopGapAudit gap;
  LoopGapEpisodeAudit episode;
  BootAudit boot;
  CrashAudit crash;
  LoopStackAudit stack;
  if (decodeLoopGapAudit(extension, gap)) {
    formatLoopGapAudit(gap, output, capacity, used);
  } else if (decodeLoopGapEpisodeAudit(extension, episode)) {
    formatLoopGapEpisodeAudit(episode, output, capacity, used);
  } else if (decodeBootAudit(extension, boot)) {
    formatBootAudit(boot, argument2, output, capacity, used);
  } else if (decodeCrashAudit(extension, crash)) {
    formatCrashAudit(crash, output, capacity, used);
  } else if (decodeLoopStackAudit(extension, stack)) {
    formatLoopStackAudit(stack, output, capacity, used);
  } else {
    return false;
  }
  return true;
}

}  // namespace openbrewbyweight
