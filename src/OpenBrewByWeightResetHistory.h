#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace openbrewbyweight {

constexpr uint8_t RESET_HISTORY_CAPACITY = 10;

// Trivial on purpose: SafetyResetRecord keeps these entries in RTC no-init
// memory, where a default member initializer becomes a constructor that runs
// at every boot and erases them. Value-initialize ({}) everywhere else.
struct ResetHistoryEntry {
  uint32_t reasonCode;
  uint32_t uptimeMs;
};

// FNV-style mix over the history entries, seeded per persisted record (seed
// first, as in esp_rom_crc32_le). The byte-exact mix order is part of on-boot
// checksum validation; compute persisted checksums only through this helper.
// Takes a volatile pointer so callers reading RTC/NOINIT memory keep volatile
// semantics.
inline uint32_t resetHistoryChecksum(uint32_t seed,
                                     const volatile ResetHistoryEntry *history,
                                     uint32_t count) {
  uint32_t checksum = seed;
  for (uint32_t i = 0; i < count; ++i) {
    checksum = (checksum * 16777619UL) ^ history[i].reasonCode;
    checksum = (checksum * 16777619UL) ^ history[i].uptimeMs;
  }
  return checksum;
}

inline const char *safetyResetReasonName(uint32_t code) {
  switch (code) {
    case 0: return "Unknown";
    case 1: return "Power-on";
    case 2: return "External";
    case 3: return "Software";
    case 4: return "Panic";
    case 5: return "Interrupt WDT";
    case 6: return "Task WDT";
    case 7: return "Watchdog";
    case 8: return "Deep sleep";
    case 9: return "Brownout";
    case 10: return "SDIO";
    case 11: return "USB";
    case 12: return "JTAG";
    case 13: return "eFuse";
    case 14: return "Power glitch";
    case 15: return "CPU lockup";
    default: return "Unknown";
  }
}

// What asked for a software restart, carried across it in RTC memory. The
// audit log stores it in four bits: append only, 15 at most.
enum class RestartCause : uint8_t {
  NONE, UPDATE, ADMIN, INTEGRATION, SCHEDULED, USB_COMMAND, SETTINGS,
  FACTORY_RESET, ROLLBACK, LOW_MEMORY, FAULT, RECOVERY
};

inline const char *restartCauseName(uint8_t cause) {
  switch (static_cast<RestartCause>(cause)) {
    case RestartCause::NONE: break;
    case RestartCause::UPDATE: return "firmware update";
    case RestartCause::ADMIN: return "requested in Admin";
    case RestartCause::INTEGRATION: return "requested by an integration";
    case RestartCause::SCHEDULED: return "scheduled restart";
    case RestartCause::USB_COMMAND: return "USB command";
    case RestartCause::SETTINGS: return "settings change";
    case RestartCause::FACTORY_RESET: return "factory reset";
    case RestartCause::ROLLBACK: return "firmware rollback";
    case RestartCause::LOW_MEMORY: return "low memory";
    case RestartCause::FAULT: return "internal fault";
    case RestartCause::RECOVERY: return "boot recovery";
  }
  return "unknown cause";
}

// The ESP32-S3 chip reset cause behind esp_reset_reason(): it tells a
// software restart after a finished panic (3, 12) from a watchdog that reset
// the chip in hardware. 0 when unknown.
inline const char *romResetReasonName(uint8_t code) {
  switch (code) {
    case 0x01: return "power-on";
    case 0x03: return "software, core";
    case 0x05: return "deep sleep";
    case 0x07: return "TIMG0 watchdog, core";
    case 0x08: return "TIMG1 watchdog, core";
    case 0x09: return "RTC watchdog, core";
    case 0x0B: return "TIMG0 watchdog, CPU";
    case 0x0C: return "software, CPU";
    case 0x0D: return "RTC watchdog, CPU";
    case 0x0F: return "brownout";
    case 0x10: return "RTC watchdog, system";
    case 0x11: return "TIMG1 watchdog, CPU";
    case 0x12: return "super watchdog";
    case 0x13: return "clock glitch";
    case 0x14: return "eFuse CRC";
    case 0x15: return "USB UART";
    case 0x16: return "USB JTAG";
    case 0x17: return "power glitch";
    default: return "unknown";
  }
}

inline bool romResetIsSoftware(uint8_t code) { return code == 0x03 || code == 0x0C; }

// "7h 18m 1s", "18m 1s" or "1s": the uptime a reset ended.
inline void formatResetUptime(uint32_t seconds, char *output, size_t capacity) {
  const unsigned long h = seconds / 3600UL, m = seconds / 60UL % 60UL, s = seconds % 60UL;
  if (h > 0) snprintf(output, capacity, "%luh %lum %lus", h, m, s);
  else if (m > 0) snprintf(output, capacity, "%lum %lus", m, s);
  else snprintf(output, capacity, "%lus", s);
}

// "reset reason Interrupt WDT (chip: TIMG1 watchdog, core) after 7h 18m 1s".
// or "reset reason Software: firmware update (chip: software, CPU) after 18m 1s".
// packed: reason | chip cause << 8 | RestartCause << 16; zeros are left out.
inline void formatResetReasonLine(int32_t packed, int32_t uptimeSec, char *output,
                                  size_t capacity) {
  char uptime[24] = {};
  formatResetUptime(static_cast<uint32_t>(uptimeSec), uptime, sizeof(uptime));
  const uint8_t rom = static_cast<uint8_t>(packed >> 8);
  const uint8_t cause = static_cast<uint8_t>(packed >> 16);
  snprintf(output, capacity, "reset reason %s%s%s%s%s%s%s%s",
           safetyResetReasonName(static_cast<uint32_t>(packed & 0xFF)),
           cause != 0 ? ": " : "", cause != 0 ? restartCauseName(cause) : "",
           rom != 0 ? " (chip: " : "", rom != 0 ? romResetReasonName(rom) : "",
           rom != 0 ? ")" : "", uptimeSec > 0 ? " after " : "", uptimeSec > 0 ? uptime : "");
}

// The CRASH_CAPTURE headline: "crash of boot 341, PC 0x4201abcd" (no PC at 0;
// "the previous boot" when its id is unknown).
struct CrashHeadline {
  int32_t bootId, pc;
};
inline void formatCrashHeadline(CrashHeadline crash, char *output, size_t capacity) {
  const int used = crash.bootId != 0
      ? snprintf(output, capacity, "crash of boot %ld", static_cast<long>(crash.bootId))
      : snprintf(output, capacity, "crash of the previous boot");
  if (crash.pc != 0 && used > 0 && static_cast<size_t>(used) < capacity)
    snprintf(output + used, capacity - used, ", PC 0x%08lx",
             static_cast<unsigned long>(static_cast<uint32_t>(crash.pc)));
}

// The watchdog an Admin crash test trips; the value is CRASH_TEST argument1
// in the audit log: append only.
enum class CrashTestMode : uint8_t { NONE, INTERRUPT_WATCHDOG, HARDWARE_WATCHDOG };
inline const char *crashTestModeName(int32_t mode) {
  return mode == 1 ? "interrupt watchdog" : mode == 2 ? "hardware watchdog" : "unknown";
}
inline CrashTestMode crashTestModeFromName(const char *name) {
  if (name == nullptr) return CrashTestMode::NONE;
  if (strcmp(name, "interrupt_watchdog") == 0) return CrashTestMode::INTERRUPT_WATCHDOG;
  return strcmp(name, "hardware_watchdog") == 0 ? CrashTestMode::HARDWARE_WATCHDOG
                                                : CrashTestMode::NONE;
}

}  // namespace openbrewbyweight
