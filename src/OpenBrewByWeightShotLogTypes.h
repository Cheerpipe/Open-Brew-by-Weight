#pragma once

// Fixed v1 shot-log schema and domain helpers. No Preferences / NVS:
// persistence lives in the dedicated shotlog flash partition (dual slot).

#include "OpenBrewByWeightCorridor.h"
#include "OpenBrewByWeightDomain.h"

#include <cmath>
#include <cstdlib>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>

namespace openbrewbyweight {

constexpr uint32_t SHOT_LOG_MAGIC = 0x534C4F47U;  // "SLOG"
// Schema 2 appends the machine target temp, preset dose, and brew ratio
// snapshots to the schema 1 record; older slots are discarded. Within schema
// 2 records grow only by appending fields: a store keeps its record size, a
// later image widens shorter records on load, and the schema changes only for
// a change appending cannot express.
constexpr uint16_t SHOT_LOG_SCHEMA_VERSION = 2;
// Record size of the first schema-2 image; never changes.
constexpr uint16_t SHOT_LOG_MIN_RECORD_BYTES = 124;
constexpr size_t SHOT_LOG_CAPACITY = 1000;
constexpr size_t SHOT_LOG_PAGE_DEFAULT = 10;
// Maximum number of records in each independent read-time Stats window.
constexpr size_t SHOT_LOG_STATS_WINDOW = 10;
// Windows the Web UI Stats panel can select; the first is the default.
constexpr size_t SHOT_LOG_STATS_WINDOWS[] = {SHOT_LOG_STATS_WINDOW, 25, 50, 100};
constexpr size_t SHOT_LOG_STATS_WINDOW_MAX = 100;
// Options per Shots-list filter group, and the facets the Stats header lists.
constexpr size_t SHOT_LIST_FILTER_MAX = 8;

enum class ShotLogSort : uint8_t { Date = 0, Rating = 1 };
enum class ShotLogSortDir : uint8_t { Desc = 0, Asc = 1 };

inline ShotLogSort shotLogSortFromName(const char *name) {
  if (name != nullptr && strcmp(name, "rating") == 0) {
    return ShotLogSort::Rating;
  }
  return ShotLogSort::Date;
}

inline ShotLogSortDir shotLogSortDirFromName(const char *name) {
  if (name != nullptr && strcmp(name, "asc") == 0) {
    return ShotLogSortDir::Asc;
  }
  return ShotLogSortDir::Desc;
}

inline size_t shotLogClampPageLimit(size_t limit) {
  if (limit < 1U) {
    return 1U;
  }
  if (limit > SHOT_LOG_CAPACITY) {
    return SHOT_LOG_CAPACITY;
  }
  return limit;
}

// A requested page: at most `limit` records from records[offset..).
struct ShotLogPageRequest {
  size_t offset, limit;
};

// Newest-first page into records[page.offset..). Returns hasMore.
inline bool shotLogPageSlice(size_t total, ShotLogPageRequest page,
                             size_t &start, size_t &pageCount) {
  page.limit = shotLogClampPageLimit(page.limit);
  if (page.offset > total) {
    page.offset = total;
  }
  start = page.offset;
  const size_t remaining = total - page.offset;
  pageCount = remaining < page.limit ? remaining : page.limit;
  return (start + pageCount) < total;
}

constexpr float MIN_SHOT_LOG_WEIGHT_G = 2.0f;
constexpr uint32_t MIN_SHOT_LOG_DURATION_MS = 12000U;
// INT16_MIN leaves the full positive int16 centigram range usable.
constexpr int16_t SHOT_LOG_WEIGHT_MISSING = INT16_MIN;
constexpr uint16_t SHOT_LOG_METRIC_MISSING = UINT16_MAX;

inline bool shotLogWeightIsMissing(int16_t centigrams) {
  return centigrams == SHOT_LOG_WEIGHT_MISSING;
}

enum class ShotLogType : uint8_t {
  AUTO = 0,
  TIMER_ONLY = 1,
  MANUAL = 2
};

enum class ShotLogCut : uint8_t {
  AUTO = 0,
  MANUAL = 1,
  LIMIT = 2
};

enum class ShotLogStopDetail : uint8_t {
  NORMAL_TARGET = 0,
  // 1 is retired (wire name "prediction"); never reuse it.
  EXTENDED_MAX_WEIGHT = 2,
  EXTENDED_MIN_TIME = 3,
  AUTO_TO_MANUAL = 4,
  SLOW_MAX_TIME = 5,
  SLOW_MIN_WEIGHT = 6,
  CUP_REMOVED = 7,
  ACTIVATOR = 8,
  WEB_STOP = 9,
  PHYSICAL_OVERRIDE = 10,
  WEB_HEARTBEAT = 11,
  HARD_LIMIT = 12,
  WALL_LIMIT = 13,
  RELAY_SAFETY = 14,
  WEIGHT_ANOMALY = 15,
  TOUCH_WEIGHT_FALLBACK = 16,
  OTHER = 255
};

constexpr uint8_t SHOT_LOG_FAST_GUARD_BIT = 0x01;
constexpr uint8_t SHOT_LOG_SLOW_GUARD_BIT = 0x02;
constexpr uint8_t SHOT_LOG_FAST_EXTENDED_BIT = 0x01;
constexpr uint8_t SHOT_LOG_SLOW_EXTENDED_BIT = 0x02;
// User rating 0–5 is packed into sideFlags. Bits 0–1 are the fast/slow side
// switches in force for the shot.
constexpr uint8_t SHOT_LOG_RATING_SHIFT = 2;
constexpr uint8_t SHOT_LOG_RATING_MASK = 0x1C;
constexpr uint8_t SHOT_LOG_RATING_MAX = 5;

inline uint8_t shotLogPackGuardFlags(bool fastEnabled, bool slowEnabled) {
  return static_cast<uint8_t>((fastEnabled ? SHOT_LOG_FAST_GUARD_BIT : 0) |
                              (slowEnabled ? SHOT_LOG_SLOW_GUARD_BIT : 0));
}

inline uint8_t shotLogPackExtendedFlags(bool fastExtended, bool slowExtended) {
  return static_cast<uint8_t>((fastExtended ? SHOT_LOG_FAST_EXTENDED_BIT : 0) |
                              (slowExtended ? SHOT_LOG_SLOW_EXTENDED_BIT : 0));
}

inline bool shotLogFastGuardEnabled(uint8_t flags) {
  return (flags & SHOT_LOG_FAST_GUARD_BIT) != 0;
}

inline bool shotLogSlowGuardEnabled(uint8_t flags) {
  return (flags & SHOT_LOG_SLOW_GUARD_BIT) != 0;
}

inline bool shotLogFastExtended(uint8_t flags) {
  return (flags & SHOT_LOG_FAST_EXTENDED_BIT) != 0;
}

inline bool shotLogSlowExtended(uint8_t flags) {
  return (flags & SHOT_LOG_SLOW_EXTENDED_BIT) != 0;
}

inline uint8_t shotLogRating(uint8_t flags) {
  return static_cast<uint8_t>((flags & SHOT_LOG_RATING_MASK) >>
                              SHOT_LOG_RATING_SHIFT);
}

inline uint8_t shotLogPackRating(uint8_t flags, uint8_t rating) {
  if (rating > SHOT_LOG_RATING_MAX) {
    rating = SHOT_LOG_RATING_MAX;
  }
  return static_cast<uint8_t>((flags & static_cast<uint8_t>(~SHOT_LOG_RATING_MASK)) |
                              (rating << SHOT_LOG_RATING_SHIFT));
}

inline const char *shotLogStopDetailName(ShotLogStopDetail detail) {
  switch (detail) {
    case ShotLogStopDetail::NORMAL_TARGET: return "normal_target";
    case ShotLogStopDetail::EXTENDED_MAX_WEIGHT: return "extended_max_weight";
    case ShotLogStopDetail::EXTENDED_MIN_TIME: return "extended_min_time";
    case ShotLogStopDetail::AUTO_TO_MANUAL: return "auto_to_manual";
    case ShotLogStopDetail::SLOW_MAX_TIME: return "slow_max_time";
    case ShotLogStopDetail::SLOW_MIN_WEIGHT: return "slow_min_weight";
    case ShotLogStopDetail::CUP_REMOVED: return "cup_removed";
    case ShotLogStopDetail::ACTIVATOR: return "activator";
    case ShotLogStopDetail::WEB_STOP: return "web_stop";
    case ShotLogStopDetail::PHYSICAL_OVERRIDE: return "physical_override";
    case ShotLogStopDetail::WEB_HEARTBEAT: return "web_heartbeat";
    case ShotLogStopDetail::HARD_LIMIT: return "hard_limit";
    case ShotLogStopDetail::WALL_LIMIT: return "wall_limit";
    case ShotLogStopDetail::RELAY_SAFETY: return "relay_safety";
    case ShotLogStopDetail::WEIGHT_ANOMALY: return "weight_anomaly";
    case ShotLogStopDetail::TOUCH_WEIGHT_FALLBACK: return "touch_weight_fallback";
    case ShotLogStopDetail::OTHER: return "other";
  }
  return "unknown";
}

// One preset's shot statistics for the Web UI (plan §4.10).
struct PresetShotStats {
  corridor::ArrivalStats stats;
  int32_t arrivalsMs[corridor::STATS_MAX_SHOTS] = {};
  // The preset's own first drops; without any, medianMs is the other presets'.
  corridor::FirstDropStats firstDrop;
  corridor::GrindHintV2 grindHint;  // NONE while the preset's hints are off

  bool operator==(const PresetShotStats &) const = default;
};

// JSON values (quoted, or null) of the packed corridor verdict byte.
inline const char *shotLogVerdictJson(uint8_t packed) {
  switch (packed & 3) {
    case 0: return "\"on_recipe\"";
    case 1: return "\"fast\"";
    case 2: return "\"slow\"";
    default: return "null";
  }
}

inline const char *shotLogScaleLossSourceJson(uint8_t packed) {
  switch ((packed >> 3) & 3) {
    case 0: return "\"projection\"";
    case 1: return "\"history\"";
    case 2: return "\"window\"";
    default: return "\"fixed\"";
  }
}

constexpr const char *actualWeightSourceName(ActualWeightSource source) {
  switch (source) {
    case ActualWeightSource::NONE: return "none";
    case ActualWeightSource::POST_DRIP: return "post_drip";
    case ActualWeightSource::LAST_KNOWN: return "last_known";
  }
  return "unknown";
}
static_assert(constexprTextEquals(actualWeightSourceName(static_cast<ActualWeightSource>(
                                      ACTUAL_WEIGHT_SOURCE_COUNT)), "unknown") &&
                  !constexprTextEquals(actualWeightSourceName(static_cast<ActualWeightSource>(
                                           ACTUAL_WEIGHT_SOURCE_COUNT - 1U)), "unknown"),
              "ACTUAL_WEIGHT_SOURCE_COUNT must follow the last named ActualWeightSource");

inline ShotLogStopDetail shotLogStopDetailFromEndReason(
    EndReason reason, bool extractionGuardEnabled, bool extractionExtended) {
  (void)extractionGuardEnabled;
  (void)extractionExtended;
  switch (reason) {
    case EndReason::FAST_EXTRACTION_MAX_WEIGHT:
      return ShotLogStopDetail::EXTENDED_MAX_WEIGHT;
    case EndReason::FAST_EXTRACTION_MIN_TIME:
      return ShotLogStopDetail::EXTENDED_MIN_TIME;
    case EndReason::SLOW_EXTRACTION_MAX_TIME:
      return ShotLogStopDetail::SLOW_MAX_TIME;
    case EndReason::SLOW_EXTRACTION_MIN_WEIGHT:
      return ShotLogStopDetail::SLOW_MIN_WEIGHT;
    case EndReason::AUTO_TO_MANUAL_GUARD:
      return ShotLogStopDetail::AUTO_TO_MANUAL;
    case EndReason::CUP_REMOVED:
      return ShotLogStopDetail::CUP_REMOVED;
    case EndReason::SCALE_THRESHOLD:
      return ShotLogStopDetail::NORMAL_TARGET;
    case EndReason::WEIGHT_ANOMALY:
      return ShotLogStopDetail::WEIGHT_ANOMALY;
    case EndReason::TOUCH_WEIGHT_FALLBACK:
      return ShotLogStopDetail::TOUCH_WEIGHT_FALLBACK;
    case EndReason::ACTIVATOR:
      return ShotLogStopDetail::ACTIVATOR;
    case EndReason::WEB_STOP:
      return ShotLogStopDetail::WEB_STOP;
    case EndReason::PHYSICAL_OVERRIDE:
      return ShotLogStopDetail::PHYSICAL_OVERRIDE;
    case EndReason::WEB_HEARTBEAT_TIMEOUT:
      return ShotLogStopDetail::WEB_HEARTBEAT;
    case EndReason::GLOBAL_LIMIT:
      return ShotLogStopDetail::HARD_LIMIT;
    case EndReason::CONFIGURED_WALL_LIMIT:
      return ShotLogStopDetail::WALL_LIMIT;
    case EndReason::RELAY_SAFETY_FAILURE:
      return ShotLogStopDetail::RELAY_SAFETY;
    case EndReason::NONE:
    case EndReason::SHORT_SHOT:
    case EndReason::RINSE_COMPLETE:
    case EndReason::UNCONFIRMED_START:
      return ShotLogStopDetail::OTHER;
  }
  return ShotLogStopDetail::OTHER;
}

inline const char *shotLogTypeName(ShotLogType type) {
  switch (type) {
    case ShotLogType::AUTO: return "auto";
    case ShotLogType::TIMER_ONLY: return "timer_only";
    case ShotLogType::MANUAL: return "manual";
  }
  return "unknown";
}

inline const char *shotLogCutName(ShotLogCut cut) {
  switch (cut) {
    case ShotLogCut::AUTO: return "auto";
    case ShotLogCut::MANUAL: return "manual";
    case ShotLogCut::LIMIT: return "limit";
  }
  return "unknown";
}

inline ShotLogCut shotLogCutFromEndReason(EndReason reason) {
  switch (reason) {
    case EndReason::SCALE_THRESHOLD:
    case EndReason::WEIGHT_ANOMALY:
    case EndReason::TOUCH_WEIGHT_FALLBACK:
    case EndReason::FAST_EXTRACTION_MAX_WEIGHT:
    case EndReason::FAST_EXTRACTION_MIN_TIME:
    case EndReason::SLOW_EXTRACTION_MAX_TIME:
    case EndReason::SLOW_EXTRACTION_MIN_WEIGHT:
    case EndReason::CUP_REMOVED:
      return ShotLogCut::AUTO;
    case EndReason::ACTIVATOR:
    case EndReason::WEB_STOP:
    case EndReason::WEB_HEARTBEAT_TIMEOUT:
    case EndReason::PHYSICAL_OVERRIDE:
      return ShotLogCut::MANUAL;
    default:
      return ShotLogCut::LIMIT;
  }
}

inline bool shotLogEligible(EndReason reason, uint32_t durationMs) {
  if (reason == EndReason::SHORT_SHOT ||
      reason == EndReason::RINSE_COMPLETE ||
      brewEndIsAbandonedStart(reason)) {
    return false;
  }
  return durationMs > MIN_SHOT_LOG_DURATION_MS;
}

// A yield the record cannot hold is stored as missing, so it is not good.
inline bool shotLogWeightEligible(float weightG, bool valid) {
  return valid && std::isfinite(weightG) && weightG > MIN_SHOT_LOG_WEIGHT_G &&
         weightToCentigrams(weightG) <= INT16_MAX;
}

inline bool shotLogBbwEligible(bool startedWithScale, bool timerOnly,
                               bool automaticBrew) {
  return startedWithScale && !timerOnly && automaticBrew;
}

inline ShotLogType shotLogTypeFromCycle(StopperState finalState,
                                        bool startedWithScale, bool timerOnly,
                                        bool automaticBrew) {
  if (finalState == StopperState::MANUAL_NO_SCALE || !startedWithScale) {
    return ShotLogType::MANUAL;
  }
  if (timerOnly) {
    return ShotLogType::TIMER_ONLY;
  }
  if (automaticBrew) {
    return ShotLogType::AUTO;
  }
  return ShotLogType::MANUAL;
}

// A summary's identity, which an id reused after a clear never repeats: the
// id with its boot and end time. Shot records and traces carry it.
struct ShotKey {
  uint32_t shotId, bootId, endedAtMs;
};

// A rating (0: none, up to SHOT_LOG_RATING_MAX) for the summary with the id.
struct ShotLogRating {
  uint32_t id;
  uint8_t rating;
};

struct ShotLogRecord {
  uint32_t id;
  uint32_t bootId;
  uint32_t endedAtMs;
  uint32_t endedAtUnixSec;
  uint32_t endedAtLocalSec;
  int16_t timezoneOffsetMinutesAtCommit;
  uint16_t durationDs;
  uint16_t goalWeightDg;
  uint8_t hasWallTime;
  uint8_t verdict;  // corridor::packVerdict: verdict, channeling, scale loss.
  int16_t actualWeightCg;
  int16_t errorCg;
  int16_t offsetUsedCg;
  uint16_t firstDropDs;
  uint16_t avgFlowCgS;
  uint8_t shotType;  // Bits 0–1: type; 2–7: preset ID low six bits.
  uint8_t cutType;   // Bits 0–1: cut; 2–3: preset ID high bits; 4–7: alpha high bits.
  // Bits 0–1: fast/slow side on; 2–4: rating; 5–7: BBW profile.
  uint8_t sideFlags;
  // Bits 0–1: cut line above/below the target at the cut; 2–4: alpha low
  // bits; 5–6: learning status.
  uint8_t extractionExtended;
  uint8_t stopDetail;
  uint8_t actualWeightSource;
  int16_t cutLineCg;     // Cut line f at the stop command; MISSING if none.
  uint16_t fastBeforeDs;  // Shot time window start t1.
  uint16_t arrivalDs;     // When the shot reached (or would reach) the target.
  // Deciseconds from the shot anchor to the late tare; MISSING = no tare.
  uint16_t tareAtDs;
  char presetName[SHOT_PRESET_NAME_CAPACITY];
  // Friendly name if set, else the BLE name, truncated; by value, empty = none.
  char scaleName[SCALE_FRIENDLY_NAME_MAX_LEN + 1];
  // The rest of the cut parameters in force for this shot: every record is a
  // self-contained snapshot, read without the (editable) preset.
  uint16_t slowAfterDs;   // Shot time window end t2.
  uint16_t delayDs;       // Weight-cut delay.
  uint16_t wallDs;        // Max shot time.
  uint8_t fastMarginDg;   // Relative to the target; meaningful with the side on.
  uint8_t slowMarginDg;
  uint8_t cutRampDs;      // Fast ramp length D (0 = step).
  // Drip wait the shot held + 1 ds; 0 = unknown.
  uint8_t dripDelayCode;
  // Machine integration's live coffee target at the shot's end; 0 = the
  // integration reported none.
  uint16_t targetTempDeciC;
  uint16_t doseDg;      // Active preset's dose; 0 = unknown.
  uint16_t ratioX100;   // Recorded yield / dose, hundredths; 0 = not computable.
  // Slow ramp length + 1 ds; 0 = an earlier record, whose single ramp length
  // (cutRampDs) applied to both sides.
  uint16_t slowRampCode;
  // corridor::RAMP_CURVES index per side; an earlier record reads 0, the
  // smoothstep both sides used.
  uint8_t fastCurve;
  uint8_t slowCurve;
  // Good shots count 1, 2, 3… in the order stored; 0 = a bad shot, which
  // takes no number. The id stays the record's identity.
  uint32_t shotNumber;
};

// Appended fields read as zero in records widened from an earlier image, so
// zero must mean "missing" for them, or the widening must set their default.
static_assert(sizeof(ShotLogRecord) == 132, "Shot-log schema 2 record size");
static_assert(MAX_RAMP_MS / 100 <= UINT8_MAX, "cutRampDs holds the longest ramp");
static_assert(MAX_SIDE_MARGIN_DG <= UINT8_MAX, "the margin bytes hold the largest margin");
static_assert(offsetof(ShotLogRecord, verdict) == 27, "schema 1 verdict byte");
static_assert(offsetof(ShotLogRecord, slowAfterDs) == 108, "schema 1 snapshot tail");
static_assert(offsetof(ShotLogRecord, dripDelayCode) == 117, "schema 1 drip delay byte");
static_assert(offsetof(ShotLogRecord, targetTempDeciC) == 118,
              "schema 2 snapshot tail");
static_assert(offsetof(ShotLogRecord, ratioX100) == 122, "schema 2 ratio");
static_assert(offsetof(ShotLogRecord, slowCurve) == 127, "schema 2 per-side transitions");
static_assert(offsetof(ShotLogRecord, shotNumber) == 128, "schema 2 shot number");

inline uint16_t shotLogSlowRampDs(const ShotLogRecord &record) {
  return record.slowRampCode == 0 ? record.cutRampDs
                                  : static_cast<uint16_t>(record.slowRampCode - 1U);
}

inline ShotLogType shotLogType(const ShotLogRecord &record);

// A stored shot is good when it lasted over 12 s with a settled yield over
// 2 g; otherwise it is bad, and this names why. Bad shots are only listed:
// no statistic, aggregate or learning reads them.
inline const char *shotLogBadReason(const ShotLogRecord &record) {
  return record.durationDs <= MIN_SHOT_LOG_DURATION_MS / 100U ? "short"
         : shotLogWeightIsMissing(record.actualWeightCg)      ? "no_yield"
         : record.actualWeightCg <= 200                        ? "low_yield"
                                                               : nullptr;
}

inline bool shotLogRecordEligible(const ShotLogRecord &record) {
  return shotLogBadReason(record) == nullptr;
}

inline bool shotLogBbwErrorEligible(const ShotLogRecord &record) {
  const ShotLogStopDetail detail =
      static_cast<ShotLogStopDetail>(record.stopDetail);
  // Every weight cut counts: target, raised or lowered segment.
  return shotLogType(record) == ShotLogType::AUTO && record.goalWeightDg > 0 &&
         (detail == ShotLogStopDetail::NORMAL_TARGET ||
          detail == ShotLogStopDetail::EXTENDED_MAX_WEIGHT ||
          detail == ShotLogStopDetail::SLOW_MIN_WEIGHT);
}

// Error in tenths of a percent against the planned stop (the cut line).
inline uint32_t shotLogBbwErrorTenths(const ShotLogRecord &record) {
  const int32_t plannedCg = record.cutLineCg > 0
      ? record.cutLineCg : static_cast<int32_t>(record.goalWeightDg) * 10;
  const int32_t error = static_cast<int32_t>(record.actualWeightCg) - plannedCg;
  return static_cast<uint32_t>(error < 0 ? -error : error) * 1000U /
         static_cast<uint32_t>(plannedCg > 0 ? plannedCg : 1);
}

inline uint8_t shotLogPresetId(const ShotLogRecord &record);

// A stored shot as the corridor statistics see it: weight cuts carry their
// segment's EndReason; time limits and manual stops of automatic shots carry
// theirs for the grind hint's censored shots; everything else is NONE.
inline corridor::ArrivalRecord shotLogArrivalRecord(const ShotLogRecord &record) {
  corridor::ArrivalRecord out;
  out.recordId = record.id;
  out.presetId = shotLogPresetId(record);
  const auto detail = static_cast<ShotLogStopDetail>(record.stopDetail);
  const bool automatic = shotLogType(record) == ShotLogType::AUTO;
  out.endReason = static_cast<uint8_t>(
      detail == ShotLogStopDetail::NORMAL_TARGET ? EndReason::SCALE_THRESHOLD
      : detail == ShotLogStopDetail::EXTENDED_MAX_WEIGHT
          ? EndReason::FAST_EXTRACTION_MAX_WEIGHT
      : detail == ShotLogStopDetail::SLOW_MIN_WEIGHT
          ? EndReason::SLOW_EXTRACTION_MIN_WEIGHT
      : !automatic ? EndReason::NONE
      : detail == ShotLogStopDetail::WALL_LIMIT ? EndReason::CONFIGURED_WALL_LIMIT
      : detail == ShotLogStopDetail::HARD_LIMIT ? EndReason::GLOBAL_LIMIT
      : detail == ShotLogStopDetail::SLOW_MAX_TIME ? EndReason::SLOW_EXTRACTION_MAX_TIME
      : detail == ShotLogStopDetail::ACTIVATOR ? EndReason::ACTIVATOR
      : detail == ShotLogStopDetail::WEB_STOP ? EndReason::WEB_STOP
      : detail == ShotLogStopDetail::PHYSICAL_OVERRIDE ? EndReason::PHYSICAL_OVERRIDE
          : EndReason::NONE);
  out.durationMs = static_cast<int32_t>(record.durationDs) * 100;
  out.finalWeightDg = shotLogWeightIsMissing(record.actualWeightCg)
      ? 0 : record.actualWeightCg / 10;
  out.verdict = record.verdict;
  out.arrivalMs = record.arrivalDs == SHOT_LOG_METRIC_MISSING
      ? 0 : static_cast<int32_t>(record.arrivalDs) * 100;
  out.firstDropMs = record.firstDropDs == SHOT_LOG_METRIC_MISSING
      ? 0 : static_cast<int32_t>(record.firstDropDs) * 100;
  out.fastBeforeMs = static_cast<int32_t>(record.fastBeforeDs) * 100;
  out.slowAfterMs = static_cast<int32_t>(record.slowAfterDs) * 100;
  out.goalDg = record.goalWeightDg;
  out.avgFlowCgS = record.avgFlowCgS == SHOT_LOG_METRIC_MISSING
                       ? 0 : record.avgFlowCgS;
  return out;
}

// A stored shot with the cycle metadata of the last (or last good) shot
// linked to it, as Home and the integration show it.
inline PersistedLastShot shotLogProjectLastShot(
    const ShotLogRecord &record, const PersistedLastShot &linked,
    const PersistedLastShot &linkedGood = PersistedLastShot{}) {
  PersistedLastShot projected = linked.shotLogId == record.id       ? linked
                                : linkedGood.shotLogId == record.id ? linkedGood
                                                                    : PersistedLastShot{};
  projected.valid = true;
  projected.shotLogId = record.id;
  projected.endedAtUptimeMs = record.endedAtMs;
  projected.endedAtUnixSec = record.endedAtUnixSec;
  projected.endedAtLocalSec = record.endedAtLocalSec;
  projected.hasWallTime = record.hasWallTime;
  projected.durationMs = static_cast<uint32_t>(record.durationDs) * 100U;
  projected.currentWeightG = static_cast<float>(record.actualWeightCg) / 100.0f;
  projected.weightValid = true;
  // Only good shots are projected: a measured yield, so every one had a scale.
  projected.scaleAvailable = true;
  projected.goalWeightDg = record.goalWeightDg;
  projected.presetId = shotLogPresetId(record);
  copyCString(projected.presetName, sizeof(projected.presetName), record.presetName);
  projected.shotType = static_cast<uint8_t>(shotLogType(record));
  projected.firstDropElapsedMs = record.firstDropDs == SHOT_LOG_METRIC_MISSING
      ? 0U : static_cast<uint32_t>(record.firstDropDs) * 100U;
  projected.tareElapsedMs = record.tareAtDs == SHOT_LOG_METRIC_MISSING
      ? 0U : static_cast<uint32_t>(record.tareAtDs) * 100U;
  copyCString(projected.scaleName, sizeof(projected.scaleName), record.scaleName);
  projected.averageFlowValid = record.avgFlowCgS != SHOT_LOG_METRIC_MISSING;
  projected.averageFlowGps = projected.averageFlowValid
      ? static_cast<float>(record.avgFlowCgS) / 100.0f : 0.0f;
  projected.fastExtractionGuardEnabled =
      shotLogFastGuardEnabled(record.sideFlags);
  projected.slowExtractionGuardEnabled =
      shotLogSlowGuardEnabled(record.sideFlags);
  projected.extractionExtended = shotLogFastExtended(record.extractionExtended);
  projected.slowExtractionExtended = shotLogSlowExtended(record.extractionExtended);
  projected.rating = shotLogRating(record.sideFlags);
  projected.verdict = record.verdict & 3;
  projected.arrivalMs = record.arrivalDs == SHOT_LOG_METRIC_MISSING
      ? 0U : static_cast<uint32_t>(record.arrivalDs) * 100U;
  if (!shotLogWeightIsMissing(record.cutLineCg))
    projected.activeStopWeightG = static_cast<float>(record.cutLineCg) / 100.0f;
  return projected;
}

inline ShotLogType shotLogType(const ShotLogRecord &record) {
  return static_cast<ShotLogType>(record.shotType & 3);
}
inline ShotLogCut shotLogCut(const ShotLogRecord &record) {
  return static_cast<ShotLogCut>(record.cutType & 3);
}
inline uint8_t shotLogPresetId(const ShotLogRecord &record) {
  return (record.shotType >> 2) | ((record.cutType & 12) << 4);
}
inline void shotLogSetPresetId(ShotLogRecord &record, uint8_t id) {
  record.shotType = (record.shotType & 3) | ((id & 63) << 2);
  record.cutType = (record.cutType & 0xf3) | ((id >> 6) << 2);
}

// The list's result: the verdict of a timed shot (0 on recipe, 1 fast,
// 2 slow); 3 = none, as for every shot without a time to target.
inline uint8_t shotLogResult(const ShotLogRecord &record) {
  return record.arrivalDs == 0 || record.arrivalDs == SHOT_LOG_METRIC_MISSING
             ? 3 : record.verdict & 3;
}

// A scale named by value, keyed for the list filter.
inline uint32_t shotLogScaleKey(const ShotLogRecord &record) {
  return crc32Update(0xFFFFFFFFU, reinterpret_cast<const uint8_t *>(record.scaleName),
                     strnlen(record.scaleName, sizeof(record.scaleName)));
}

// Shots-list filter: an empty group does not restrict, groups combine with
// AND and the options of a group with OR. Results are shotLogResult bits.
// Every page and export holds good shots only unless includeBad also lists
// the bad ones.
struct ShotListFilter {
  uint8_t results = 0, presetCount = 0, scaleCount = 0;
  bool includeBad = false;
  uint8_t presets[SHOT_LIST_FILTER_MAX] = {};
  uint32_t scales[SHOT_LIST_FILTER_MAX] = {};
};

inline bool shotListFilterMatches(const ShotListFilter &filter,
                                  const ShotLogRecord &record) {
  const uint8_t result = shotLogResult(record);
  if (filter.results && (result > 2 || !((filter.results >> result) & 1U)))
    return false;
  if (!filter.includeBad && !shotLogRecordEligible(record)) return false;
  bool presetMatches = filter.presetCount == 0, scaleMatches = filter.scaleCount == 0;
  for (size_t i = 0; i < filter.presetCount; ++i)
    presetMatches = presetMatches || filter.presets[i] == shotLogPresetId(record);
  const uint32_t key = scaleMatches ? 0 : shotLogScaleKey(record);
  for (size_t i = 0; i < filter.scaleCount; ++i)
    scaleMatches = scaleMatches || filter.scales[i] == key;
  return presetMatches && scaleMatches;
}

// Identity of a filter for the page cache and the stream fingerprint.
inline uint32_t shotListFilterHash(const ShotListFilter &filter) {
  const uint8_t head[4] = {filter.results, filter.presetCount, filter.scaleCount,
                           filter.includeBad};
  uint32_t hash = crc32Update(0xFFFFFFFFU, head, sizeof(head));
  hash = crc32Update(hash, filter.presets, filter.presetCount);
  return crc32Update(hash, reinterpret_cast<const uint8_t *>(filter.scales),
                     filter.scaleCount * sizeof(filter.scales[0]));
}

// Profile 0 unknown, 5 smooth cut (corridor) v1; 1–4 are retired and never
// written. Alpha 0 unknown, 1–100 hundredths.
inline uint8_t shotLogBbwProfile(const ShotLogRecord &record) {
  return record.sideFlags >> 5;
}
inline const char *shotLogBbwAlgorithm(const ShotLogRecord &record) {
  return shotLogBbwProfile(record) == 5 ? "corridor" : "unknown";
}
inline const char *shotLogBbwVersion(const ShotLogRecord &record) {
  return shotLogBbwProfile(record) == 5 ? "1" : "null";
}
inline uint8_t shotLogBbwAlpha(const ShotLogRecord &record) {
  const uint8_t alpha = ((record.extractionExtended >> 2) & 7) | ((record.cutType >> 4) << 3);
  return validBbwAlpha(alpha) ? alpha : 0;
}
inline const char *shotLogBbwLearningApplied(const ShotLogRecord &record) {
  const uint8_t code = (record.extractionExtended >> 5) & 3;
  return code == 1 ? "false" : code == 2 ? "true" : "null";
}
// actualWeightSource bits 0–1: ActualWeightSource; 2–6: DripLearnNote, which
// reads NONE in earlier records.
inline ActualWeightSource shotLogWeightSource(const ShotLogRecord &record) {
  return static_cast<ActualWeightSource>(record.actualWeightSource & 3);
}
inline uint8_t shotLogDripLearnNote(const ShotLogRecord &record) {
  return static_cast<uint8_t>(record.actualWeightSource >> 2 & 31);
}
// The BBW model a shot ran with, as its summary records it.
struct ShotLogBbw {
  uint8_t algorithm, version, alpha;
  bool learningApplied;
};
inline void shotLogSetBbw(ShotLogRecord &record, const ShotLogBbw &bbw) {
  const uint8_t alpha = validBbwAlpha(bbw.alpha) ? bbw.alpha : uint8_t{0};
  const uint8_t profile = bbw.version == BBW_PROFILE_VERSION && bbw.algorithm == 1 ? 5 : 0;
  record.cutType = (record.cutType & 15) | ((alpha >> 3) << 4);
  record.sideFlags = (record.sideFlags & 0x1f) | (profile << 5);
  record.extractionExtended = (record.extractionExtended & 3) |
      ((alpha & 7) << 2) | ((bbw.learningApplied ? 2 : 1) << 5);
}

inline int shotLogCompareRatingOrder(const ShotLogRecord &left,
                                     const ShotLogRecord &right,
                                     ShotLogSortDir dir) {
  const uint8_t leftRating = shotLogRating(left.sideFlags);
  const uint8_t rightRating = shotLogRating(right.sideFlags);
  const bool leftUnrated = leftRating == 0;
  const bool rightUnrated = rightRating == 0;
  if (leftUnrated != rightUnrated) {
    return leftUnrated ? 1 : -1;
  }
  if (leftRating != rightRating) {
    if (dir == ShotLogSortDir::Desc) {
      return leftRating > rightRating ? -1 : 1;
    }
    return leftRating < rightRating ? -1 : 1;
  }
  if (left.id != right.id) {
    return left.id > right.id ? -1 : 1;
  }
  return 0;
}

// The requested order as an index permutation over newest-first records
// (copyNewestFirst): date/desc is the store order, date/asc its reverse,
// rating a stable insertion sort of indices.
inline void shotLogSortOrder(const ShotLogRecord *records, uint16_t *order, size_t count,
                             ShotLogSort sort, ShotLogSortDir dir) {
  for (size_t index = 0; index < count; ++index) order[index] = static_cast<uint16_t>(index);
  if (sort == ShotLogSort::Rating) {
    for (size_t i = 1; i < count; ++i) {
      const uint16_t key = order[i];
      size_t j = i;
      while (j > 0 && shotLogCompareRatingOrder(records[order[j - 1U]], records[key], dir) > 0) {
        order[j] = order[j - 1U];
        --j;
      }
      order[j] = key;
    }
  } else if (dir == ShotLogSortDir::Asc) {
    for (size_t index = 0; index < count / 2; ++index) {
      const uint16_t swapped = order[index];
      order[index] = order[count - 1U - index];
      order[count - 1U - index] = swapped;
    }
  }
}

struct ShotLogHeader {
  uint32_t magic;
  uint16_t schemaVersion;
  uint16_t recordSize;
  uint32_t generation;
  uint32_t nextRecordId;
  uint16_t count;
  uint16_t writeIndex;
  uint32_t checksum;
};
static_assert(sizeof(ShotLogHeader) == 24, "shot-log header layout changed");

// What the companion's copy follows of the user's deletions in a record
// store (docs/COMPANION_LINK.md, "Record index"): how many times the user
// cleared it (only grows; a factory reset keeps the count) and the ids the
// user deleted since the store was last emptied, newest first. It follows
// the records, outside the header and its checksum, so an earlier image
// still reads the store; it is bound to the header generation of the save
// that wrote it, so whatever an earlier image left there reads as none.
constexpr uint32_t RECORD_MARKS_MAGIC = 0x4B52414DU;  // "MARK"
constexpr size_t RECORD_MARKS_GONE = 16;
struct RecordStoreMarks {
  uint32_t magic;
  uint32_t generation;
  uint32_t clears;
  uint32_t goneCount;
  uint32_t gone[RECORD_MARKS_GONE];
};
static_assert(sizeof(RecordStoreMarks) == 80, "record marks layout changed");

inline void recordMarksLoaded(RecordStoreMarks &marks, uint32_t generation) {
  if (marks.magic != RECORD_MARKS_MAGIC || marks.generation != generation ||
      marks.goneCount > RECORD_MARKS_GONE)
    marks = {};
}

inline void recordMarksGone(RecordStoreMarks &marks, uint32_t id) {
  const uint32_t kept = marks.goneCount < RECORD_MARKS_GONE ? marks.goneCount : RECORD_MARKS_GONE - 1;
  memmove(&marks.gone[1], &marks.gone[0], kept * sizeof(marks.gone[0]));
  marks.gone[0] = id;
  marks.goneCount = kept + 1;
}

// Read-time view; stats are derived from shot records and never persisted.
struct ShotStatsView {
  uint32_t shotCount = 0;
  uint32_t flowCount = 0;
  uint32_t bbwCount = 0;
  uint32_t timedCount = 0;
  uint32_t durationDsSum = 0;
  uint32_t actualCgSum = 0;
  uint32_t errorPctTenthsSum = 0;
  uint32_t flowCgSx100Sum = 0;
  uint32_t daysSpan = 0;
  uint16_t durationsDs[SHOT_LOG_STATS_WINDOW] = {};
};

// A Stats scope: a window of the newest shots (at most
// SHOT_LOG_STATS_WINDOW_MAX), or a range of local days since 1970-01-01, both
// inclusive, packed as since << 16 | until (since >= 1, so above any window),
// which covers the range's newest SHOT_LOG_STATS_WINDOW_MAX shots.
inline size_t shotLogStatsDays(uint16_t since, uint16_t until) {
  return static_cast<size_t>(since) << 16 | until;
}
inline size_t shotLogStatsWindow(size_t scope) {
  return scope < SHOT_LOG_STATS_WINDOW_MAX ? scope : SHOT_LOG_STATS_WINDOW_MAX;
}
inline bool shotLogStatsInScope(const ShotLogRecord &record, size_t scope) {
  return scope <= SHOT_LOG_STATS_WINDOW_MAX ||
         (record.hasWallTime && record.endedAtLocalSec != 0 &&
          record.endedAtLocalSec / 86400U >= scope >> 16 &&
          record.endedAtLocalSec / 86400U <= (scope & 0xFFFFU));
}

// The aggregate over the newest `window` eligible records of `count` in a
// scope (shotLogStatsWindow), where at(n) is the n-th newest. The BBW error
// averages the newest `window` weight cuts, which may reach past that window.
// Only the first ten durations are kept: they feed the integration's ten-shot
// chart.
template <typename At>
inline ShotStatsView shotLogStatsView(size_t count, size_t scope, At at) {
  const size_t window = shotLogStatsWindow(scope);
  ShotStatsView stats = {};
  int32_t newestDay = -1;
  int32_t oldestDay = -1;
  for (size_t n = 0;
       n < count && (stats.shotCount < window || stats.bbwCount < window); ++n) {
    const ShotLogRecord &record = at(n);
    if (!shotLogRecordEligible(record) || !shotLogStatsInScope(record, scope)) continue;
    if (stats.bbwCount < window && shotLogBbwErrorEligible(record)) {
      ++stats.bbwCount;
      stats.errorPctTenthsSum += shotLogBbwErrorTenths(record);
    }
    if (stats.shotCount >= window) continue;
    if (stats.shotCount < SHOT_LOG_STATS_WINDOW)
      stats.durationsDs[stats.shotCount] = record.durationDs;
    ++stats.shotCount;
    stats.durationDsSum += record.durationDs;
    stats.actualCgSum += static_cast<uint32_t>(record.actualWeightCg);
    if (record.avgFlowCgS != SHOT_LOG_METRIC_MISSING) {
      ++stats.flowCount;
      stats.flowCgSx100Sum += static_cast<uint32_t>(record.avgFlowCgS) * 100U;
    }
    if (record.hasWallTime && record.endedAtLocalSec != 0) {
      ++stats.timedCount;
      const int32_t day = static_cast<int32_t>(record.endedAtLocalSec / 86400U);
      if (newestDay < day) newestDay = day;
      if (oldestDay < 0 || oldestDay > day) oldestDay = day;
    }
  }
  // A range of days averages over all its days, shot or not, back to the
  // oldest covered shot's day when it holds more shots than the window.
  if (scope > SHOT_LOG_STATS_WINDOW_MAX)
    stats.daysSpan = static_cast<uint32_t>(
        (scope & 0xFFFFU) - (stats.shotCount < window || oldestDay < 0
                                 ? scope >> 16 : static_cast<size_t>(oldestDay)));
  else if (newestDay >= 0 && oldestDay >= 0)
    stats.daysSpan = static_cast<uint32_t>(newestDay - oldestDay);
  return stats;
}

struct ShotLogStore {
  ShotLogHeader header;
  ShotLogRecord records[SHOT_LOG_CAPACITY];
  RecordStoreMarks marks;
};

inline uint32_t shotLogLocalSecFromUtc(uint32_t utcSec, int16_t offsetMinutes) {
  return utcSec + static_cast<int32_t>(offsetMinutes) * 60;
}

inline uint32_t shotLogChecksum(const ShotLogStore &store) {
  uint32_t crc = crc32Update(
      0xFFFFFFFFU, reinterpret_cast<const uint8_t *>(&store.header),
      offsetof(ShotLogHeader, checksum));
  if (store.header.count > 0) {
    crc = crc32Update(crc, reinterpret_cast<const uint8_t *>(store.records),
                      static_cast<size_t>(store.header.count) *
                          store.header.recordSize);
  }
  return ~crc;
}

inline void finalizeShotLogStore(ShotLogStore &store) {
  store.header.magic = SHOT_LOG_MAGIC;
  store.header.schemaVersion = SHOT_LOG_SCHEMA_VERSION;
  store.header.recordSize = sizeof(ShotLogRecord);
  store.header.checksum = 0;
  store.header.checksum = shotLogChecksum(store);
  store.marks.magic = RECORD_MARKS_MAGIC;
  store.marks.generation = store.header.generation;
}

inline bool validShotLogStore(const ShotLogStore &store) {
  if (store.header.magic != SHOT_LOG_MAGIC ||
      store.header.schemaVersion != SHOT_LOG_SCHEMA_VERSION ||
      store.header.recordSize < SHOT_LOG_MIN_RECORD_BYTES ||
      store.header.recordSize > sizeof(ShotLogRecord) ||
      store.header.count > SHOT_LOG_CAPACITY ||
      store.header.writeIndex >= SHOT_LOG_CAPACITY ||
      store.header.checksum != shotLogChecksum(store)) {
    return false;
  }
  return true;
}

// Re-strides the records of a valid store written with shorter records to
// the current size; appended fields read as zero, and the good shots take
// their numbers oldest first. Every save compacts the ring (records[0..count)
// oldest first), so the write index follows from the count; one an image of
// smaller capacity wrote (500 records at index 0) would otherwise point past
// the live records. The marks follow that image's records; marks it did not
// write read as none.
inline void widenShotLogRecords(ShotLogStore &store) {
  store.header.writeIndex = static_cast<uint16_t>(store.header.count % SHOT_LOG_CAPACITY);
  const size_t stored = store.header.recordSize;
  if (stored < sizeof(ShotLogRecord)) {
    const uint8_t *packed = reinterpret_cast<const uint8_t *>(store.records);
    memcpy(&store.marks, packed + SHOT_LOG_CAPACITY * stored, sizeof(store.marks));
    uint32_t number = 0;
    for (size_t i = store.header.count; i-- > 0;) {
      auto *record = reinterpret_cast<uint8_t *>(&store.records[i]);
      memmove(record, packed + i * stored, stored);
      memset(record + stored, 0, sizeof(ShotLogRecord) - stored);
    }
    for (size_t i = 0; i < store.header.count; ++i)
      if (shotLogRecordEligible(store.records[i])) store.records[i].shotNumber = ++number;
    store.header.recordSize = sizeof(ShotLogRecord);
  }
  recordMarksLoaded(store.marks, store.header.generation);
}

inline void resetShotLogStore(ShotLogStore &store) {
  memset(&store, 0, sizeof(store));
  store.header.generation = 1;
  store.header.nextRecordId = 1;
  finalizeShotLogStore(store);
}

// Rotate a record ring in place so the `count` live records (oldest first,
// ending just before `writeIndex`) occupy records[0..count) and the tail is
// zero-filled. Triple-reversal rotation: no workspace, safe for any overlap.
// Shared by the shot-log, shot-curve, and activation-history stores, whose
// live copies sit in PSRAM. Callers must guarantee count <= capacity and
// writeIndex < capacity (both are part of each store's validity check).
// Returns the compacted writeIndex (count % capacity).
inline uint16_t compactRecordRing(void *records, size_t capacity,
                                  size_t recordBytes, uint16_t count,
                                  uint16_t writeIndex) {
  uint8_t *base = static_cast<uint8_t *>(records);
  if (count == 0) {
    memset(base, 0, capacity * recordBytes);
    return 0;
  }
  const size_t shift = (static_cast<size_t>(writeIndex) + capacity - count) %
                       capacity;
  if (shift != 0) {
    auto reverse = [base, recordBytes](size_t first, size_t last) {
      while (first + 1U < last) {
        --last;
        uint8_t *a = base + first * recordBytes;
        uint8_t *b = base + last * recordBytes;
        for (size_t i = 0; i < recordBytes; ++i) {
          const uint8_t byte = a[i];
          a[i] = b[i];
          b[i] = byte;
        }
        ++first;
      }
    };
    reverse(0, shift);
    reverse(shift, capacity);
    reverse(0, capacity);
  }
  memset(base + count * recordBytes, 0, (capacity - count) * recordBytes);
  return static_cast<uint16_t>(count % capacity);
}

// Pack the ring into records[0..count) (oldest first) in place so the flash
// slot always holds the used prefix and deletion is a memmove.
inline void compactShotLogStore(ShotLogStore &store) {
  store.header.writeIndex = compactRecordRing(
      store.records, SHOT_LOG_CAPACITY, sizeof(ShotLogRecord),
      store.header.count, store.header.writeIndex);
}

inline int16_t shotLogWeightToCentigrams(float weightG) {
  if (!std::isfinite(weightG)) {
    return SHOT_LOG_WEIGHT_MISSING;
  }
  const int32_t centigrams = weightToCentigrams(weightG);
  // INT16_MIN is reserved as the missing sentinel.
  if (centigrams == INT32_MAX || centigrams <= INT16_MIN ||
      centigrams > INT16_MAX) {
    return SHOT_LOG_WEIGHT_MISSING;
  }
  return static_cast<int16_t>(centigrams);
}

// The recorded yield over the snapshotted dose, rounded to hundredths (35.99 g
// over 18.0 g is 2.00, not 1.99); 0 when not computable. The positive-weight
// guard also rejects the missing sentinel and keeps the uint16 cast whole.
inline uint16_t shotLogRatioX100(const ShotLogRecord &record) {
  if (record.doseDg < MIN_DOSE_DG || record.actualWeightCg <= 0) return 0;
  return static_cast<uint16_t>(
      (static_cast<int32_t>(record.actualWeightCg) * 10 + record.doseDg / 2) / record.doseDg);
}

// Temporary boot migration. Images before the rounding fixes truncated
// weights, and Bookoo frames arrived truncated too, so a Bookoo shot (the
// scale weighs in tenths) could store 36.1 g as 36.09 or 36.08 g, its cut
// error a hundredth or two off, and any shot its ratio a hundredth low.
// Restores the tenth, recomputes the error against the reference the stored
// one was taken from (the cut line, or the target before records held one)
// and the ratio. A record already right is left as it is.
inline bool shotLogRestoreTruncatedWeights(ShotLogRecord &record) {
  const int32_t actual = record.actualWeightCg, error = record.errorCg;
  const uint16_t ratio = record.ratioX100;
  if (strncasecmp(record.scaleName, "bookoo", 6) == 0 && actual >= 205 &&
      actual <= INT16_MAX - 5) {
    record.actualWeightCg = static_cast<int16_t>((actual + 5) / 10 * 10);
    const int32_t goal = record.goalWeightDg * 10;
    const int32_t cut = shotLogWeightIsMissing(record.cutLineCg) ? goal : record.cutLineCg;
    const int32_t missCut = std::abs(error - (actual - cut)),
                  missGoal = std::abs(error - (actual - goal));
    const int32_t reference = missCut <= missGoal ? cut : goal;
    const int32_t restored = record.actualWeightCg - reference;
    if (!shotLogWeightIsMissing(record.errorCg) && (missCut <= 3 || missGoal <= 3) &&
        restored > INT16_MIN && restored <= INT16_MAX)
      record.errorCg = static_cast<int16_t>(restored);
  }
  if (ratio != 0) record.ratioX100 = shotLogRatioX100(record);
  return record.actualWeightCg != actual || record.errorCg != error ||
         record.ratioX100 != ratio;
}

}  // namespace openbrewbyweight
