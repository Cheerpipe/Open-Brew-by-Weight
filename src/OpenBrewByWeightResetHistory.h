#pragma once

#include <stdint.h>
#include <stdio.h>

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

// "7h 18m 1s", "18m 1s" or "1s": the uptime a reset ended.
inline void formatResetUptime(uint32_t seconds, char *output, size_t capacity) {
  const unsigned long h = seconds / 3600UL, m = seconds / 60UL % 60UL, s = seconds % 60UL;
  if (h > 0) snprintf(output, capacity, "%luh %lum %lus", h, m, s);
  else if (m > 0) snprintf(output, capacity, "%lum %lus", m, s);
  else snprintf(output, capacity, "%lus", s);
}

}  // namespace openbrewbyweight
