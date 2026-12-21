#pragma once

#include <atomic>
#include <stdint.h>

namespace openbrewbyweight {

// Work that can stall the control loop from another task, marked by its only
// writer so a loop-gap record can say what overlapped the gap. Bits 0-7 are
// these overlap marks; bits 8-15 are states the loop reads at capture (10-12
// hold a LoopStackMiss, see OpenBrewByWeightLoopGapAudit.h).
// Persisted bit positions: never renumber.
constexpr uint16_t GAP_ACTIVITY_FLASH_IO = 1U << 0;
constexpr uint16_t GAP_ACTIVITY_AUDIT_APPEND = 1U << 1;
constexpr uint16_t GAP_ACTIVITY_HEAP_WALK = 1U << 2;
constexpr uint16_t GAP_ACTIVITY_TASK_SNAPSHOT = 1U << 3;
// A full OTA image verification: ESP-IDF blocks every flash write meanwhile.
constexpr uint16_t GAP_ACTIVITY_OTA_VERIFY = 1U << 4;
constexpr uint16_t GAP_ACTIVITY_OTA_WRITE = 1U << 5;  // one erased and written sector
constexpr uint16_t GAP_ACTIVITY_PROFILER_SESSION = 1U << 8;
constexpr uint16_t GAP_ACTIVITY_HUNT_SESSION = 1U << 9;

enum class GapActivity : uint8_t {
  FLASH_IO, AUDIT_APPEND, HEAP_WALK, TASK_SNAPSHOT, OTA_VERIFY, OTA_WRITE, COUNT
};

// heldSinceMs is nonzero while held and releasedAtMs is the last release;
// depth lets the flash lock nest. One writer per activity.
struct GapActivityMark {
  std::atomic<uint32_t> heldSinceMs{0}, releasedAtMs{0};
  uint8_t depth = 0;
};

inline GapActivityMark &gapActivityMark(GapActivity activity) {
  static GapActivityMark marks[static_cast<uint8_t>(GapActivity::COUNT)];
  return marks[static_cast<uint8_t>(activity)];
}

inline void noteGapActivity(GapActivity activity, bool held, uint32_t nowMs) {
  GapActivityMark &mark = gapActivityMark(activity);
  if (held) {
    if (mark.depth++ != 0) return;
  } else {
    if (mark.depth == 0) return;
    --mark.depth;
    if (mark.depth != 0) return;
    mark.releasedAtMs.store(nowMs, std::memory_order_relaxed);
  }
  mark.heldSinceMs.store(held ? nowMs | 1U : 0U, std::memory_order_release);
}

// Marks of every activity held now or released at or after sinceMs.
inline uint16_t gapActivitiesSince(uint32_t sinceMs) {
  uint16_t bits = 0;
  for (uint8_t i = 0; i < static_cast<uint8_t>(GapActivity::COUNT); ++i) {
    const GapActivityMark &mark = gapActivityMark(static_cast<GapActivity>(i));
    const uint32_t released = mark.releasedAtMs.load(std::memory_order_relaxed);
    if (mark.heldSinceMs.load(std::memory_order_acquire) != 0 ||
        (released != 0 && static_cast<int32_t>(released - sinceMs) >= 0)) {
      bits = static_cast<uint16_t>(bits | (1U << i));
    }
  }
  return bits;
}

}  // namespace openbrewbyweight
