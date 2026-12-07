#pragma once

// Activation-history ring store: PSRAM working copy with deferred dual-slot
// flash persistence in the dedicated `history` data partition. The flash
// mechanics live in OpenBrewByWeightDualSlotFlashLog.h; this header owns the
// activation-history schema hooks and the record-level API.

#include "OpenBrewByWeightDualSlotFlashLog.h"
#include "OpenBrewByWeightHistoryTypes.h"
#include "OpenBrewByWeightNvsDualSlot.h"

namespace openbrewbyweight {

// Two 16 KiB slots fill the dedicated history data partition.
constexpr size_t HISTORY_FLASH_SLOT_BYTES = 16384;
constexpr size_t HISTORY_FLASH_SLOT_COUNT = 2;

inline uint32_t historyRecordId(const HistoryRecord &record) {
  return record.id;
}

template <>
struct DualSlotFlashLogTraits<HistoryStore> {
  static constexpr const char *kPartitionName = "history";
  static constexpr size_t kSlotBytes = HISTORY_FLASH_SLOT_BYTES;
  static constexpr size_t kSlotCount = HISTORY_FLASH_SLOT_COUNT;
  static constexpr size_t kHeaderBytes = sizeof(HistoryHeader);
  static constexpr void (*reset)(HistoryStore &) = resetHistoryStore;
  static constexpr void (*widen)(HistoryStore &) = loadedHistoryStore;
  using Record = HistoryRecord;
  static constexpr size_t kCapacity = HISTORY_CAPACITY;
  static constexpr uint32_t (*recordIdOf)(const HistoryRecord &) =
      historyRecordId;
};

class HistoryLog
    : public DualSlotFlashLog<HistoryStore, validHistoryStore,
                              compactHistoryStore, finalizeHistoryStore> {
 public:

  // `user`: a Clear the user asked for, which the clear count records (a
  // factory reset keeps the count).
  bool clear(bool persistNow = true, bool user = false) {
    // Keep the monotonic generation: a regressed generation would make the
    // pre-clear slot look newer on the next load.
    const uint32_t keptGeneration = store_.header.generation;
    const uint32_t clears = store_.marks.clears + (user ? 1U : 0U);
    resetHistoryStore(store_);
    store_.header.generation = keptGeneration;
    store_.marks.clears = clears;
    return persistMutation(persistNow);
  }

  size_t count() const { return store_.header.count; }

  uint32_t nextRecordId() const { return store_.header.nextRecordId; }

  // Change epoch for stream gating: one CRC over the header words every
  // mutation moves. On a full ring an append only advances nextRecordId, so
  // generation+count alone would miss it. Caller holds the store mutex.
  uint32_t epoch() const { return dualSlotHeaderEpoch(store_.header); }
  // The write counter: it only grows, Clear keeps it (nextRecordId restarts).
  uint32_t generation() const { return store_.header.generation; }

  // Fills one bounded page (see HistoryPage) of the records whose HistoryType
  // bit is set in `types` (0 = every type); total, offset, and hasMore count
  // those matches only. offset counts from the newest record for Desc and
  // from the oldest for Asc. Caller holds the store mutex.
  void copyPage(HistoryPage &page, size_t offset, size_t limit,
                ShotLogSortDir dir, uint8_t types = 0) const {
    const size_t stored = store_.header.count;
    const size_t oldest =
        (store_.header.writeIndex + HISTORY_CAPACITY - stored) % HISTORY_CAPACITY;
    limit = historyClampPageLimit(limit);
    page.total = page.count = 0;
    for (size_t step = 0; step < stored; ++step) {
      const HistoryRecord &record = store_.records[
          (oldest + (dir == ShotLogSortDir::Desc ? stored - 1U - step : step)) %
          HISTORY_CAPACITY];
      if (types && (record.type > 7 || !((types >> record.type) & 1U))) continue;
      if (page.total >= offset && page.count < limit)
        page.records[page.count++] = record;
      ++page.total;
    }
    page.start = offset < page.total ? offset : page.total;
    page.hasMore = page.start + page.count < page.total;
  }

  // Copies the newest record whose HistoryType bit is set in `types` (0 =
  // any) without materializing a HistoryPage. Caller holds the store mutex.
  bool copyNewest(HistoryRecord &record, uint8_t types = 0) const {
    for (size_t step = 1; step <= store_.header.count; ++step) {
      const HistoryRecord &candidate = store_.records[
          (store_.header.writeIndex + HISTORY_CAPACITY - step) % HISTORY_CAPACITY];
      if (types && (candidate.type > 7 || !((types >> candidate.type) & 1U))) continue;
      record = candidate;
      return true;
    }
    return false;
  }
};

}  // namespace openbrewbyweight
