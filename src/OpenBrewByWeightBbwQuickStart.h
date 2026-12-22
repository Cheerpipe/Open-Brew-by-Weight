#pragma once

// Drip quick start: right after the drip is set (or in a preset without
// history), the next three learning-eligible shots set the drip at once: the
// first to what it needed, the second to the mean of both, and the third to
// the median of the three, so one odd shot never decides. Normal learning
// carries on from there. The record lives in its own NVS key, outside the
// settings blob; an absent record (fresh install, factory reset) arms every
// preset still at its starting drip.

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <cmath>
#include <type_traits>

#include "OpenBrewByWeightPresets.h"
#include "OpenBrewByWeightShotLogTypes.h"

namespace openbrewbyweight {

constexpr uint8_t QUICK_START_SHOTS = 3;
// Shots farther apart than this are reported as varied (DISAGREED); the drip is
// their median either way.
constexpr int16_t QUICK_START_SPREAD_CG = 40;
constexpr uint32_t QUICK_START_MAGIC = 0x51535442;  // "BTSQ"
constexpr uint16_t QUICK_START_VERSION = 1;
constexpr const char *QUICK_START_KEY = "bbwQs";

enum class QuickStartState : uint8_t { OFF = 0, ARMED, APPLIED, DISAGREED };

struct QuickStartEntry {
  uint8_t presetId = 0;
  uint8_t state = 0;  // QuickStartState
  uint8_t count = 0;
  uint8_t reserved = 0;
  int16_t observedCg[QUICK_START_SHOTS] = {};
  int16_t setCg = 0;    // Drip the owner set; meaningful with setAtId.
  int16_t quickCg = 0;  // Drip the quick start chose.
  uint16_t reserved2 = 0;  // Names the alignment gap: every stored byte is defined.
  uint32_t setAtId = 0;    // First shot-log id after the set; 0 = no marker.
  uint32_t quickAtId = 0;  // Shot-log id of the deciding shot.
};

struct QuickStartRecord {
  uint32_t magic = QUICK_START_MAGIC;
  uint16_t version = QUICK_START_VERSION;
  uint16_t size = 0;
  QuickStartEntry entries[MAX_SHOT_PRESETS];
  uint32_t checksum = 0;
};
static_assert(sizeof(QuickStartRecord) == 204, "quick start record layout changed");
// The write check compares the stored bytes, so the record has no padding.
static_assert(std::has_unique_object_representations_v<QuickStartRecord>);

inline uint32_t quickStartChecksum(const QuickStartRecord &record) {
  const uint8_t *bytes = reinterpret_cast<const uint8_t *>(&record);
  uint32_t hash = 2166136261U;
  for (size_t i = 0; i < offsetof(QuickStartRecord, checksum); ++i) {
    hash = (hash ^ bytes[i]) * 16777619U;
  }
  return hash;
}

inline void finalizeQuickStart(QuickStartRecord &record) {
  record.magic = QUICK_START_MAGIC;
  record.version = QUICK_START_VERSION;
  record.size = sizeof(QuickStartRecord);
  record.checksum = quickStartChecksum(record);
}

inline bool validQuickStart(const QuickStartRecord &record) {
  return record.magic == QUICK_START_MAGIC &&
         record.version == QUICK_START_VERSION &&
         record.size == sizeof(QuickStartRecord) &&
         record.checksum == quickStartChecksum(record);
}

// The preset's entry; with create, a free slot or one of a deleted preset.
inline QuickStartEntry *quickStartEntry(QuickStartRecord &record,
                                        const ShotPresetBank &bank,
                                        uint8_t presetId, bool create) {
  QuickStartEntry *const end = std::end(record.entries);
  QuickStartEntry *found = std::find_if(
      std::begin(record.entries), end, [presetId](const QuickStartEntry &entry) {
        return entry.presetId == presetId && presetId != 0;
      });
  if (found != end) return found;
  if (!create) return nullptr;
  found = std::find_if(std::begin(record.entries), end, [&bank](const QuickStartEntry &entry) {
    return entry.presetId == 0 || findShotPresetIndex(bank, entry.presetId) < 0;
  });
  if (found == end) return nullptr;
  *found = QuickStartEntry{};
  found->presetId = presetId;
  return found;
}

// A drip to quick start from and the first shot-log id it applies to
// (0 = no "set" marker).
struct QuickStartDrip {
  float dripG;
  uint32_t setAtId;
};

inline void armQuickStart(QuickStartRecord &record, const ShotPresetBank &bank,
                          uint8_t presetId, QuickStartDrip drip) {
  QuickStartEntry *entry = quickStartEntry(record, bank, presetId, true);
  if (entry == nullptr) return;
  *entry = QuickStartEntry{};
  entry->presetId = presetId;
  entry->state = static_cast<uint8_t>(QuickStartState::ARMED);
  entry->setCg = static_cast<int16_t>(std::lround(drip.dripG * 100.0f));
  entry->setAtId = drip.setAtId;
}

// A preset without history: it never had a quick start, its drip is still the
// starting one and no shot trained it. However it got here, its first learning
// shot starts one; a drip learned before quick start existed is left alone.
inline bool quickStartDue(QuickStartRecord &record, const ShotPresetBank &bank,
                          const ShotPreset &preset, uint8_t evidenceCount) {
  return evidenceCount == 0 && preset.bbwEwmaOffsetG == preset.weightOffsetBaselineG &&
         quickStartEntry(record, bank, preset.id, false) == nullptr;
}

// No record: every brew-by-weight preset still at its starting drip quick
// starts from it (no "set" marker). On a fresh or factory-reset controller
// that is all of them; when only the record was lost, learned drips stay.
inline QuickStartRecord armedQuickStart(const ShotPresetBank &bank) {
  QuickStartRecord record;
  for (uint8_t i = 0; i < bank.count; ++i)
    if (bank.presets[i].brewByWeight &&
        bank.presets[i].bbwEwmaOffsetG == bank.presets[i].weightOffsetBaselineG)
      armQuickStart(record, bank, bank.presets[i].id, {bank.presets[i].bbwEwmaOffsetG, 0});
  return record;
}

// Boot: fresh settings or no valid stored record (fresh install, factory
// reset, lost record) quick starts the presets armedQuickStart() picks and
// returns true (the record must be saved); otherwise the stored one is kept.
inline bool bootQuickStart(QuickStartRecord &out, bool freshSettings,
                           const ShotPresetBank &bank,
                           const QuickStartRecord *stored) {
  const bool arm = freshSettings || stored == nullptr;
  out = arm ? armedQuickStart(bank) : *stored;
  return arm;
}

// One eligible observation (offset used + final − cut line, raw) and the
// shot-log record it came from.
struct QuickStartObservation {
  int16_t cg;
  uint32_t recordId;
};

// Records one observation of an armed preset and returns true; jumpCg becomes
// the drip to use next instead of the EWMA step: the observation itself, the
// mean of two, then the median of three.
inline bool observeQuickStart(QuickStartRecord &record, const ShotPresetBank &bank,
                              uint8_t presetId, QuickStartObservation observation,
                              int16_t &jumpCg) {
  QuickStartEntry *entry = quickStartEntry(record, bank, presetId, false);
  if (entry == nullptr || entry->count >= QUICK_START_SHOTS ||
      entry->state != static_cast<uint8_t>(QuickStartState::ARMED)) return false;
  entry->observedCg[entry->count++] = observation.cg;
  const int16_t *o = entry->observedCg;
  const auto clampDrip = [](int cg) {
    return static_cast<int16_t>(std::clamp(cg, 0, static_cast<int>(MAX_OFFSET_G * 100.0f)));
  };
  if (entry->count < QUICK_START_SHOTS) {
    jumpCg = clampDrip(entry->count == 1 ? o[0] : (o[0] + o[1]) / 2);
    return true;
  }
  const int16_t lo = o[0] < o[1] ? (o[0] < o[2] ? o[0] : o[2]) : (o[1] < o[2] ? o[1] : o[2]);
  const int16_t hi = o[0] > o[1] ? (o[0] > o[2] ? o[0] : o[2]) : (o[1] > o[2] ? o[1] : o[2]);
  entry->quickAtId = observation.recordId;
  jumpCg = clampDrip(o[0] + o[1] + o[2] - lo - hi);
  entry->quickCg = jumpCg;
  entry->state = static_cast<uint8_t>(hi - lo > QUICK_START_SPREAD_CG ? QuickStartState::DISAGREED
                                                                      : QuickStartState::APPLIED);
  return true;
}

// The drip chart fields of the settings status: quick start, marker positions
// (-1 = none), the newest needed drips (null = no computable value), the
// bitmask of shots that did not train the drip (bit i matches bbwRecentG[i];
// skipped shots with a value draw hatched in the chart; one at or below zero
// measured no drip and goes as null), each shot's DripLearnNote, and each
// shot's details for the chart's pill: [local time s (0 = none), duration ds,
// yield cg (null = missing), target dg, drip used cg]. Returns the length
// written, or 0 when the buffer is too small.
inline size_t formatDripChartJson(char *out, size_t cap, const ControlStatusSnapshot &c) {
  static const char *const states[] = {"off", "armed", "applied", "disagreed"};
  const uint8_t n = std::min<uint8_t>(c.bbwRecentCount, 10);
  size_t used = 0;
  const auto put = [&](int written) {
    if (written < 0 || used + static_cast<size_t>(written) >= cap) used = cap;
    else used += static_cast<size_t>(written);
  };
  put(snprintf(out, cap,
               ",\"bbwQuickStart\":{\"state\":\"%s\",\"count\":%u,\"setG\":%.2f,"
               "\"quickG\":%.2f},\"bbwRecentAfterSet\":%d,\"bbwRecentAfterQuick\":%d,"
               "\"bbwRecentG\":[",
               states[c.bbwQuickState < 4 ? c.bbwQuickState : 0], c.bbwQuickCount,
               c.bbwQuickSetCg / 100.0, c.bbwQuickCg / 100.0,
               c.bbwRecentAfterSet == 0xFF ? -1 : c.bbwRecentAfterSet,
               c.bbwRecentAfterQuick == 0xFF ? -1 : c.bbwRecentAfterQuick));
  for (uint8_t i = 0; used < cap && i < n; ++i)
    put(((c.bbwRecentSkipped >> i) & 1U) && c.bbwRecent[i].neededCg <= 0
            ? snprintf(out + used, cap - used, "%snull", i ? "," : "")
            : snprintf(out + used, cap - used, "%s%.2f", i ? "," : "",
                       c.bbwRecent[i].neededCg / 100.0));
  if (used < cap)
    put(snprintf(out + used, cap - used, "],\"bbwRecentSkipped\":%u",
                 static_cast<unsigned>(n < 10 ? c.bbwRecentSkipped & ((1U << n) - 1U)
                                              : c.bbwRecentSkipped)));
  for (uint8_t i = 0; used < cap && i < n; ++i)
    put(snprintf(out + used, cap - used, "%s%u", i ? "," : ",\"bbwRecentNote\":[",
                 static_cast<unsigned>(c.bbwRecent[i].note)));
  for (uint8_t i = 0; used < cap && i < n; ++i) {
    const DripChartShot &recent = c.bbwRecent[i];
    char yieldText[8] = "null";
    if (!shotLogWeightIsMissing(recent.yieldCg))
      snprintf(yieldText, sizeof(yieldText), "%d", recent.yieldCg);
    put(snprintf(out + used, cap - used, "%s[%lu,%lu,%u,%s,%u,%d]",
                 i ? "," : "],\"bbwRecentShot\":[", static_cast<unsigned long>(recent.number),
                 static_cast<unsigned long>(recent.localSec),
                 static_cast<unsigned>(recent.durationDs), yieldText,
                 static_cast<unsigned>(recent.goalDg), recent.usedCg));
  }
  if (used < cap && n > 0) put(snprintf(out + used, cap - used, "]"));
  return used < cap ? used : 0;
}

}  // namespace openbrewbyweight

#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST) ||                                      \
    defined(OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST)
#include "OpenBrewByWeightPersistence.h"
#include "OpenBrewByWeightPreferences.h"

namespace openbrewbyweight {

// False for an absent, unreadable or invalid record.
inline bool loadQuickStart(QuickStartRecord &record) {
  QuickStartRecord read;
  bool ok = false;
  if (lockSettingsNvs()) {
    OpenBrewByWeightPreferences preferences(NvsSubsystem::SETTINGS);
    if (preferences.begin(SETTINGS_NAMESPACE, true)) {
      ok = preferences.getBytesLength(QUICK_START_KEY) == sizeof(read) &&
           preferences.getBytes(QUICK_START_KEY, &read, sizeof(read)) ==
               sizeof(read) &&
           validQuickStart(read);
      preferences.end();
    }
    unlockSettingsNvs();
  }
  if (ok) record = read;
  return ok;
}

// Writes and read-back verifies the record. NVS replaces a key atomically,
// so a power cut leaves either the previous or the new record.
inline bool saveQuickStart(QuickStartRecord record) {
  finalizeQuickStart(record);
  if (!lockSettingsNvs()) return false;
  OpenBrewByWeightPreferences preferences(NvsSubsystem::SETTINGS);
  if (!preferences.begin(SETTINGS_NAMESPACE, false)) {
    unlockSettingsNvs();
    return false;
  }
  QuickStartRecord verified;
  const bool saved =
      preferences.putBytes(QUICK_START_KEY, &record, sizeof(record)) ==
          sizeof(record) &&
      preferences.getBytes(QUICK_START_KEY, &verified, sizeof(verified)) ==
          sizeof(verified) &&
      memcmp(&verified, &record, sizeof(record)) == 0;
  preferences.end();
  unlockSettingsNvs();
  return saved;
}

}  // namespace openbrewbyweight
#endif
