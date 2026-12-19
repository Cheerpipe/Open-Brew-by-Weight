#pragma once

// Shared internal-SRAM workspace for Preferences getBytes/putBytes and chunked
// partition transfers. XIP retains cache for most writes, but mapping and
// driver paths may still disable it and make PSRAM inaccessible. Settings
// dual-slot I/O, the last-shot blob, and per-chunk staging bytes reuse the same
// allocation; every path must hold
// tryLockFlashIo() for the whole use of the scratch.

#include "OpenBrewByWeightDomain.h"
#include "OpenBrewByWeightGapActivity.h"
#include "OpenBrewByWeightPersistedSettings.h"
#include "OpenBrewByWeightPsram.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST) &&                                        \
    !defined(OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST)
#include <esp_memory_utils.h>
#include <esp_partition.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#endif

namespace openbrewbyweight {

// One staged step of a partition-store transfer. Store sizes stay multiples
// of 4: IDF 6.1 plain (non-encrypted) writes accept any alignment, but
// word-sized chunks keep the transfer path uniform and fast.
constexpr size_t FLASH_IO_CHUNK_BYTES = 1024;
constexpr size_t FLASH_IO_SECTOR_BYTES = 4096;
// Settings slots are processed sequentially; the shared internal workspace
// therefore needs one encoded settings blob of the largest size any firmware
// may write, or one partition-transfer chunk, whichever is larger. Larger
// stores transfer in FLASH_IO_CHUNK_BYTES steps.
constexpr size_t FLASH_IO_SCRATCH_BYTES =
    PERSISTED_SETTINGS_NVS_BUDGET > FLASH_IO_CHUNK_BYTES
        ? PERSISTED_SETTINGS_NVS_BUDGET
        : FLASH_IO_CHUNK_BYTES;
static_assert(FLASH_IO_CHUNK_BYTES % 4 == 0,
              "Flash I/O chunks must stay 4-byte aligned");
static_assert(FLASH_IO_CHUNK_BYTES <= FLASH_IO_SCRATCH_BYTES,
              "Flash I/O chunks must stage through the scratch");
constexpr uint32_t FLASH_IO_LOCK_TIMEOUT_MS = 3000;
// Control-loop NVS must fail fast; the durable timeout itself retains two
// seconds of margin beneath the task watchdog budget.
constexpr uint32_t FLASH_IO_CONTROL_LOCK_TIMEOUT_MS = 50;

static_assert(FLASH_IO_CONTROL_LOCK_TIMEOUT_MS < FLASH_IO_LOCK_TIMEOUT_MS,
              "Control flash lock must be shorter than durable I/O");

inline uint8_t *&flashIoScratchBlock() {
  static uint8_t *block = nullptr;
  return block;
}

// Internal SRAM, heap-accounted. Do not use BSS: ALLOW_BSS would put this block in
// PSRAM (SET_WIFI load fails), and a forced .dram0.bss object can overlap the
// heap (IWDT on a malloc spinlock overwritten with settings-blob bytes).
inline uint8_t *flashIoScratchBytes() {
  return flashIoScratchBlock();
}

inline bool ensureFlashIoScratch() {
  uint8_t *&block = flashIoScratchBlock();
  if (block != nullptr) {
    return true;
  }
  block = static_cast<uint8_t *>(allocInternal(FLASH_IO_SCRATCH_BYTES));
  if (block == nullptr) {
    return false;
  }
#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST) &&                                        \
    !defined(OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST)
  if (!esp_ptr_internal(block)) {
    heapCapsFree(block);
    block = nullptr;
    return false;
  }
#endif
  memset(block, 0, FLASH_IO_SCRATCH_BYTES);
  return true;
}

inline std::atomic<uint32_t> &flashIoLockTimeoutCount() {
  static std::atomic<uint32_t> count{0};
  return count;
}

inline std::atomic<uint32_t> &flashIoForbiddenAttemptCount() {
  static std::atomic<uint32_t> count{0};
  return count;
}

inline uint32_t flashIoLockTimeouts() {
  return flashIoLockTimeoutCount().load(std::memory_order_relaxed);
}

// Flash I/O activity for loop-gap attribution, written by the lock holder.
inline void noteFlashIoHeld(bool held, uint32_t nowMs) {
  noteGapActivity(GapActivity::FLASH_IO, held, nowMs);
}

#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST) &&                                        \
    !defined(OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST)
inline SemaphoreHandle_t &flashIoMutexSlot() {
  static SemaphoreHandle_t handle = nullptr;
  return handle;
}

inline bool ensureFlashIoMutex() {
  SemaphoreHandle_t &handle = flashIoMutexSlot();
  if (handle != nullptr) {
    return true;
  }
  handle = xSemaphoreCreateRecursiveMutex();
  return handle != nullptr;
}

inline SemaphoreHandle_t flashIoMutexHandle() { return flashIoMutexSlot(); }

inline TaskHandle_t &flashIoForbiddenTaskSlot() {
  static TaskHandle_t task = nullptr;
  return task;
}

inline void forbidFlashIoFromCurrentTask() {
  flashIoForbiddenTaskSlot() = xTaskGetCurrentTaskHandle();
}

// Out of line: flash I/O sites are many and the activity note is not free.
[[gnu::noinline]] inline bool tryLockFlashIo(
    uint32_t timeoutMs = FLASH_IO_LOCK_TIMEOUT_MS) {
  if (flashIoForbiddenTaskSlot() == xTaskGetCurrentTaskHandle()) {
    flashIoForbiddenAttemptCount().fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  if (!ensureFlashIoMutex()) {
    return false;
  }
  SemaphoreHandle_t handle = flashIoMutexHandle();
  if (xSemaphoreTakeRecursive(handle, pdMS_TO_TICKS(timeoutMs)) == pdTRUE) {
    if (!ensureFlashIoScratch()) {
      xSemaphoreGiveRecursive(handle);
      return false;
    }
    noteFlashIoHeld(true, static_cast<uint32_t>(esp_timer_get_time() / 1000));
    return true;
  }
  flashIoLockTimeoutCount().fetch_add(1, std::memory_order_relaxed);
  return false;
}

[[gnu::noinline]] inline void unlockFlashIo() {
  SemaphoreHandle_t handle = flashIoMutexHandle();
  if (handle != nullptr) {
    noteFlashIoHeld(false, static_cast<uint32_t>(esp_timer_get_time() / 1000));
    xSemaphoreGiveRecursive(handle);
  }
}
#else
inline bool g_hostFlashIoMutexAvailable = true;

inline bool ensureFlashIoMutex() { return g_hostFlashIoMutexAvailable; }
inline void forbidFlashIoFromCurrentTask() {}

inline bool tryLockFlashIo(uint32_t = FLASH_IO_LOCK_TIMEOUT_MS) {
  if (!g_hostFlashIoMutexAvailable) {
    flashIoLockTimeoutCount().fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  return ensureFlashIoScratch();
}
inline void unlockFlashIo() {}
#endif

inline void yieldFlashIo() {
#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST) &&                                        \
    !defined(OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST)
  vTaskDelay(pdMS_TO_TICKS(1));
#endif
}

inline void feedFlashIoWatchdog() {
#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST) &&                                        \
    !defined(OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST)
  // HTTP workers are not TWDT subscribers. Resetting from them logs
  // "esp_task_wdt_reset: task not found" and does not feed loop/network/scale.
  if (esp_task_wdt_status(nullptr) == ESP_OK) {
    (void)esp_task_wdt_reset();
  }
#endif
}

// Compatibility alias used by existing call sites.
inline bool lockFlashIo() { return tryLockFlashIo(); }

// Preferences putBytes/getBytes must not touch PSRAM while flash cache is
// off. Caller must already hold the flash I/O lock so the scratch exists.
inline void *copyToFlashIoScratch(const void *source, size_t bytes) {
  if (source == nullptr || bytes == 0 || bytes > FLASH_IO_SCRATCH_BYTES) {
    return nullptr;
  }
  uint8_t *scratch = flashIoScratchBytes();
  if (scratch == nullptr) {
    return nullptr;
  }
  memcpy(scratch, source, bytes);
  return scratch;
}

// Bytes [offset, offset + length) of a partition or record.
struct ByteRange {
  size_t offset = 0;
  size_t length = 0;
};

enum class FlashStoreStepResult : uint8_t { MORE, COMPLETE, FAILED };

// A store's slot in its partition.
struct FlashStoreLayout {
  size_t targetOffset = 0;
  size_t headerBytes = 0;
  size_t totalBytes = 0;
};

struct FlashStoreTransaction {
  enum class Phase : uint8_t { IDLE, INVALIDATE, SECTOR, BODY, COMMIT };
  Phase phase = Phase::IDLE;
  FlashStoreLayout layout;
  size_t offset = 0;
};

inline void beginFlashStoreTransaction(FlashStoreTransaction &tx,
                                       const FlashStoreLayout &layout) {
  tx.phase = FlashStoreTransaction::Phase::INVALIDATE;
  tx.layout = layout;
  tx.offset = 0;
}

// One erase or one program operation of a slot's save, over `io`'s
// erase(offset), write(offset, bytes, length) and same(offset, bytes, length).
// The header's sector is erased first, so from then on the slot is invalid and
// a power cut leaves the other one in charge; a later sector that already
// holds its bytes is kept, which is most of them after one change; the header
// is written last, over a complete body.
template <typename Io>
inline FlashStoreStepResult flashStoreStep(Io &io, const uint8_t *source,
                                           FlashStoreTransaction &tx) {
  using Phase = FlashStoreTransaction::Phase;
  const FlashStoreLayout &slot = tx.layout;
  bool ok = false;
  switch (tx.phase) {
    case Phase::IDLE: return FlashStoreStepResult::FAILED;
    case Phase::INVALIDATE:
      ok = io.erase(slot.targetOffset);
      tx.phase = Phase::BODY;
      tx.offset = slot.headerBytes;
      break;
    case Phase::SECTOR: {
      const size_t length = std::min(FLASH_IO_SECTOR_BYTES, slot.totalBytes - tx.offset);
      if (io.same(slot.targetOffset + tx.offset, source + tx.offset, length)) {
        ok = true;
        tx.offset += length;
      } else {
        ok = io.erase(slot.targetOffset + tx.offset);
        tx.phase = Phase::BODY;
      }
      break;
    }
    case Phase::BODY: {
      const size_t sectorLeft = FLASH_IO_SECTOR_BYTES - tx.offset % FLASH_IO_SECTOR_BYTES;
      const size_t length =
          std::min({FLASH_IO_CHUNK_BYTES, sectorLeft, slot.totalBytes - tx.offset});
      ok = io.write(slot.targetOffset + tx.offset, source + tx.offset, length);
      tx.offset += length;
      if (tx.offset % FLASH_IO_SECTOR_BYTES == 0) tx.phase = Phase::SECTOR;
      break;
    }
    case Phase::COMMIT:
      ok = io.write(slot.targetOffset, source, slot.headerBytes);
      tx.phase = Phase::IDLE;
      return ok ? FlashStoreStepResult::COMPLETE : FlashStoreStepResult::FAILED;
  }
  if (!ok) {
    tx.phase = Phase::IDLE;
    return FlashStoreStepResult::FAILED;
  }
  if (tx.offset == slot.totalBytes) tx.phase = Phase::COMMIT;
  return FlashStoreStepResult::MORE;
}

#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST) &&                                        \
    !defined(OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST)
// Chunked partition transfer for PSRAM-backed stores larger than the scratch.
// Each step copies one chunk between PSRAM and the internal scratch while the
// flash cache is on; only the internal staging bytes are reachable inside the
// partition call while it is off. Caller must already hold the flash I/O lock
// for the whole transfer.
inline bool flashIoReadChunked(const esp_partition_t *part, size_t offset,
                               void *destination, size_t bytes) {
  uint8_t *scratch = flashIoScratchBytes();
  if (part == nullptr || destination == nullptr || scratch == nullptr) {
    return false;
  }
  uint8_t *out = static_cast<uint8_t *>(destination);
  for (size_t done = 0; done < bytes;) {
    const size_t chunk = bytes - done < FLASH_IO_CHUNK_BYTES
                             ? bytes - done
                             : FLASH_IO_CHUNK_BYTES;
    if (esp_partition_read(part, offset + done, scratch, chunk) != ESP_OK) {
      return false;
    }
    memcpy(out + done, scratch, chunk);
    done += chunk;
    yieldFlashIo();
    feedFlashIoWatchdog();
  }
  return true;
}

inline bool flashIoWriteChunked(const esp_partition_t *part, size_t offset,
                                const void *source, size_t bytes) {
  uint8_t *scratch = flashIoScratchBytes();
  if (part == nullptr || source == nullptr || scratch == nullptr) {
    return false;
  }
  const uint8_t *in = static_cast<const uint8_t *>(source);
  for (size_t done = 0; done < bytes;) {
    const size_t chunk = bytes - done < FLASH_IO_CHUNK_BYTES
                             ? bytes - done
                             : FLASH_IO_CHUNK_BYTES;
    memcpy(scratch, in + done, chunk);
    if (esp_partition_write(part, offset + done, scratch, chunk) != ESP_OK) {
      return false;
    }
    done += chunk;
    yieldFlashIo();
    feedFlashIoWatchdog();
  }
  return true;
}

// flashStoreStep's operations on a partition. Bytes go through the internal
// scratch in both directions; the caller holds the flash I/O lock.
struct FlashStorePartition {
  const esp_partition_t *part;

  bool erase(size_t offset) const {
    return esp_partition_erase_range(part, offset, FLASH_IO_SECTOR_BYTES) == ESP_OK;
  }
  bool write(size_t offset, const uint8_t *bytes, size_t length) const {
    const void *scratch = copyToFlashIoScratch(bytes, length);
    return scratch != nullptr && esp_partition_write(part, offset, scratch, length) == ESP_OK;
  }
  bool same(size_t offset, const uint8_t *bytes, size_t length) const {
    uint8_t *scratch = flashIoScratchBytes();
    for (size_t done = 0; done < length;) {
      const size_t chunk = std::min(FLASH_IO_CHUNK_BYTES, length - done);
      if (scratch == nullptr || esp_partition_read(part, offset + done, scratch, chunk) != ESP_OK ||
          memcmp(scratch, bytes + done, chunk) != 0)
        return false;
      done += chunk;
    }
    return true;
  }
};

inline FlashStoreStepResult flashIoStoreStep(
    const esp_partition_t *part, const void *source,
    FlashStoreTransaction &tx,
    uint32_t lockTimeoutMs = FLASH_IO_LOCK_TIMEOUT_MS) {
  if (part == nullptr || source == nullptr || !tryLockFlashIo(lockTimeoutMs)) {
    return FlashStoreStepResult::FAILED;
  }
  FlashStorePartition io{part};
  const FlashStoreStepResult result =
      flashStoreStep(io, static_cast<const uint8_t *>(source), tx);
  unlockFlashIo();
  feedFlashIoWatchdog();
  return result;
}
#endif

}  // namespace openbrewbyweight
