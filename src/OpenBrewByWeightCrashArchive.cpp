#include "OpenBrewByWeightCrashArchive.h"

#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST) || defined(OPEN_BREW_BY_WEIGHT_CRASH_HOST_TEST)
#ifndef OPEN_BREW_BY_WEIGHT_CRASH_HOST_TEST
#include "OpenBrewByWeightFlashIoScratch.h"
#include <esp_app_desc.h>
#include <esp_core_dump.h>
#include <esp_ipc.h>
#include <esp_partition.h>
#include <esp_rom_crc.h>
#include <psa/crypto.h>
#include <string.h>
#include <esp_cpu_utils.h>
#include <esp_debug_helpers.h>
#include <esp_memory_utils.h>
#include <xtensa_context.h>
#include <xtensa/corebits.h>
#include <xtensa/xtruntime.h>
#else
#include <string.h>
#endif

namespace openbrewbyweight {
namespace {

constexpr uint32_t kAddressMagic = 0x43524144;
constexpr uint32_t kEntryMagic = 0x43524153;
constexpr uint32_t kEntryVersion = 0;
RTC_NOINIT_ATTR volatile CrashAddressRecord g_panicRecord;
RTC_NOINIT_ATTR volatile uint32_t g_activeBootId;
RTC_NOINIT_ATTR volatile uint8_t g_activeElfSha[32];
CrashArchiveStatus g_status = {0, CrashArchiveState::UNSUPPORTED, {}, {}};
// Slots listed by scanHistory whose dump digest has not been re-verified
// since; crashArchiveStatus(true) verifies them before a download.
uint8_t g_unverifiedSlots = 0;

uint32_t IRAM_ATTR recordChecksum(const volatile CrashAddressRecord &record) {
  uint32_t checksum = 2166136261U;
  const volatile uint32_t *words = reinterpret_cast<const volatile uint32_t *>(&record);
  for (size_t i = 1; i < offsetof(CrashAddressRecord, checksum) / 4; ++i)
    checksum = (checksum ^ words[i]) * 16777619U;
  return checksum;
}

bool validRecord(const volatile CrashAddressRecord &record) {
  return record.magic == kAddressMagic &&
         record.count <= CRASH_ADDRESS_CAPACITY &&
         record.checksum == recordChecksum(record);
}

// Partition lookups allocate an iterator; the table is immutable, so each
// partition is looked up once.
const esp_partition_t *historyPartition() {
  static const esp_partition_t *const part = esp_partition_find_first(
      ESP_PARTITION_TYPE_DATA, static_cast<esp_partition_subtype_t>(0x40),
      "crashhist");
  return part && part->size == 2 * CRASH_HISTORY_SLOT_BYTES ? part : nullptr;
}

const esp_partition_t *capturePartition() {
  static const esp_partition_t *const part = esp_partition_find_first(
      ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, nullptr);
  return part;
}

size_t metaOffset(uint8_t slot) {
  return (slot + 1) * CRASH_HISTORY_SLOT_BYTES - 4096;
}

bool digestPartition(const esp_partition_t *part, ByteRange range,
                     uint8_t digest[32]) {
  // The shared scratch stages each chunk (a 1 KiB stack chunk here pushed the
  // Web UI factory reset past the network task stack). The recursive flash
  // lock is taken per chunk so a download-time verification never holds it
  // across the whole dump; boot callers already holding it simply nest.
  psa_hash_operation_t context = PSA_HASH_OPERATION_INIT;
  bool ok = psa_hash_setup(&context, PSA_ALG_SHA_256) == PSA_SUCCESS;
  for (size_t done = 0; ok && done < range.length; done += FLASH_IO_CHUNK_BYTES) {
    const size_t bytes = range.length - done < FLASH_IO_CHUNK_BYTES
                             ? range.length - done : FLASH_IO_CHUNK_BYTES;
    ok = tryLockFlashIo();
    if (!ok) break;
    uint8_t *chunk = flashIoScratchBytes();
    ok = esp_partition_read(part, range.offset + done, chunk, bytes) == ESP_OK &&
         psa_hash_update(&context, chunk, bytes) == PSA_SUCCESS;
    unlockFlashIo();
    feedFlashIoWatchdog();
  }
  size_t digestBytes = 0;
  if (ok) ok = psa_hash_finish(&context, digest, 32, &digestBytes) == PSA_SUCCESS &&
               digestBytes == 32;
  (void)psa_hash_abort(&context);
  return ok;
}

uint32_t entryChecksum(const CrashArchiveEntry &entry) {
  return esp_rom_crc32_le(0, reinterpret_cast<const uint8_t *>(&entry),
                          offsetof(CrashArchiveEntry, checksum));
}

bool decodeSha256(const uint8_t *text, uint8_t output[32]) {
  for (size_t i = 0; i < 32; ++i) {
    uint8_t value = 0;
    for (size_t j = 0; j < 2; ++j) {
      const uint8_t character = text[2 * i + j];
      if (character >= '0' && character <= '9') value = value * 16 + character - '0';
      else if (character >= 'a' && character <= 'f') value = value * 16 + character - 'a' + 10;
      else return false;
    }
    output[i] = value;
  }
  return true;
}

// The metadata checksum alone lists a record; the dump digest, verified when
// the record was committed, is re-checked only on request (verifyDump) so a
// boot does not re-read up to two 700 KiB dumps.
bool readEntry(const esp_partition_t *part, uint8_t slot,
               CrashArchiveEntry &entry, bool *ioError = nullptr,
               bool verifyDump = true) {
  if (esp_partition_read(part, metaOffset(slot), &entry, sizeof(entry)) != ESP_OK) {
    if (ioError) *ioError = true;
    return false;
  }
  if (entry.magic != kEntryMagic || entry.version != kEntryVersion ||
      entry.dumpBytes < 64 || entry.dumpBytes > CRASH_HISTORY_DATA_BYTES ||
      entry.checksum != entryChecksum(entry)) return false;
  if (!verifyDump) return true;
  uint8_t digest[32];
  if (!digestPartition(part, {slot * CRASH_HISTORY_SLOT_BYTES, entry.dumpBytes},
                       digest)) {
    if (ioError) *ioError = true;
    return false;
  }
  return memcmp(digest, entry.dumpSha256, sizeof(digest)) == 0;
}

bool eraseSectors(const esp_partition_t *part, ByteRange range) {
  for (size_t done = 0; done < range.length; done += 4096) {
    if (esp_partition_erase_range(part, range.offset + done, 4096) != ESP_OK)
      return false;
    feedFlashIoWatchdog();
    yieldFlashIo();
  }
  return true;
}

bool scanHistory(const esp_partition_t *part) {
  g_status.count = 0;
  g_unverifiedSlots = 0;
  bool ioError = false;
  for (uint8_t slot = 0; slot < 2; ++slot) {
    CrashArchiveEntry entry = {};
    if (!readEntry(part, slot, entry, &ioError, false)) continue;
    const uint8_t index = g_status.count++;
    g_status.entries[index] = entry;
    g_status.slots[index] = slot;
    g_unverifiedSlots |= static_cast<uint8_t>(1U << slot);
  }
  if (g_status.count == 2 &&
      g_status.entries[0].sequence < g_status.entries[1].sequence) {
    const CrashArchiveEntry entry = g_status.entries[0];
    g_status.entries[0] = g_status.entries[1];
    g_status.entries[1] = entry;
    const uint8_t slot = g_status.slots[0];
    g_status.slots[0] = g_status.slots[1];
    g_status.slots[1] = slot;
  }
  return !ioError;
}

}  // namespace

void crashArchivePrepareBoot() { g_activeBootId = 0; }
void crashArchiveSetBootId(uint32_t bootId) {
  const uint8_t *sha = esp_app_get_description()->app_elf_sha256;
  for (size_t i = 0; i < sizeof(g_activeElfSha); ++i)
    g_activeElfSha[i] = sha[i];
  g_activeBootId = bootId;
}

void IRAM_ATTR crashArchiveRecordPanic(const PanicInfo *info) {
  if (!info) return;
  g_panicRecord.magic = 0;
  g_panicRecord.bootId = g_activeBootId;
  g_panicRecord.core = static_cast<uint32_t>(info->core);
  g_panicRecord.pc = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(info->pc));
  g_panicRecord.count = info->backtrace_len < CRASH_ADDRESS_CAPACITY
                            ? info->backtrace_len : CRASH_ADDRESS_CAPACITY;
  g_panicRecord.flags = (info->backtrace_corrupt ? 1U : 0U) |
                        (info->backtrace_continues ||
                         info->backtrace_len > CRASH_ADDRESS_CAPACITY ? 2U : 0U);
  for (size_t i = 0; i < CRASH_ADDRESS_CAPACITY; ++i)
    g_panicRecord.addresses[i] =
        i < g_panicRecord.count ? info->backtrace[i] : 0;
  for (size_t i = 0; i < sizeof(g_activeElfSha); ++i)
    g_panicRecord.elfSha256[i] = g_activeElfSha[i];
  g_panicRecord.checksum = recordChecksum(g_panicRecord);
  g_panicRecord.magic = kAddressMagic;
}

#ifndef OPEN_BREW_BY_WEIGHT_CRASH_HOST_TEST
void IRAM_ATTR crashArchiveRecordPanicFrame(const panic_info_t &panic) {
  PanicInfo info;
  info.core = panic.core;
  info.pc = panic.addr;
  const XtExcFrame *exception = static_cast<const XtExcFrame *>(panic.frame);
  esp_backtrace_frame_t walk = {.pc = uint32_t(exception->pc), .sp = uint32_t(exception->a1),
                                .next_pc = uint32_t(exception->a0),
                                .exc_frame = const_cast<XtExcFrame *>(exception)};
  uint32_t address = esp_cpu_process_stack_pc(walk.pc);
  info.backtrace[info.backtrace_len++] = address;
  // The first PC may be bad on an instruction fetch fault; that alone does
  // not make the backtrace corrupt.
  bool corrupt = !(esp_stack_ptr_is_sane(walk.sp) &&
                   (esp_ptr_executable(__builtin_bit_cast(void *, address)) ||
                    exception->exccause == EXCCAUSE_INSTR_PROHIBITED));
  for (uint32_t frames = 100; frames-- > 0 && walk.next_pc != 0 && !corrupt;) {
    if (!esp_backtrace_get_next_frame(&walk)) corrupt = true;
    address = esp_cpu_process_stack_pc(walk.pc);
    if (esp_ptr_executable(__builtin_bit_cast(void *, address))) {
      info.backtrace[info.backtrace_len++] = address;
      if (info.backtrace_len == CRASH_ADDRESS_CAPACITY) break;
    }
  }
  info.backtrace_corrupt = corrupt;
  info.backtrace_continues = !corrupt && walk.next_pc != 0;
  crashArchiveRecordPanic(&info);
}
#endif

bool crashArchivePromote(uint32_t resetReason) {
#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH
  const esp_partition_t *history = historyPartition();
  const esp_partition_t *capture = capturePartition();
  g_status.state = history && capture && capture->size == 0xA0000
                       ? CrashArchiveState::READY : CrashArchiveState::UNSUPPORTED;
  if (g_status.state != CrashArchiveState::READY) return false;
  if (!tryLockFlashIo()) {
    g_status.state = CrashArchiveState::IO_ERROR;
    return false;
  }
  if (!scanHistory(history)) {
    g_status.state = CrashArchiveState::IO_ERROR;
    unlockFlashIo();
    return false;
  }
  size_t address = 0, length = 0;
  const esp_err_t found = esp_core_dump_image_get(&address, &length);
  if (found == ESP_ERR_NOT_FOUND) {
    unlockFlashIo();
    return false;
  }
  if (found != ESP_OK || address != capture->address ||
      esp_core_dump_image_check() != ESP_OK) {
    g_status.state = CrashArchiveState::INVALID_CAPTURE;
    unlockFlashIo();
    return false;
  }
  if (length > CRASH_HISTORY_DATA_BYTES) {
    g_status.state = CrashArchiveState::TOO_LARGE;
    unlockFlashIo();
    return false;
  }
  const bool hasPanicRecord =
      validRecord(g_panicRecord) && g_panicRecord.bootId != 0;
  const uint32_t currentBootId = g_activeBootId;
  const uint32_t crashBootId = hasPanicRecord
                                   ? g_panicRecord.bootId
                                   : currentBootId > 1 ? currentBootId - 1 : 0;
  if (crashBootId == 0) {
    g_status.state = CrashArchiveState::BOOT_ID_UNAVAILABLE;
    unlockFlashIo();
    return false;
  }
  uint8_t digest[32];
  if (!digestPartition(capture, {0, length}, digest)) {
    g_status.state = CrashArchiveState::IO_ERROR;
    unlockFlashIo();
    return false;
  }
  for (uint8_t i = 0; i < g_status.count; ++i) {
    const CrashArchiveEntry &old = g_status.entries[i];
    if (old.dumpBytes == length &&
        memcmp(old.dumpSha256, digest, sizeof(digest)) == 0 &&
        !hasPanicRecord && old.bootId != crashBootId) {
      g_status.state = CrashArchiveState::BOOT_ID_UNAVAILABLE;
      unlockFlashIo();
      return false;
    }
    if (old.bootId == crashBootId && old.dumpBytes == length &&
        memcmp(old.dumpSha256, digest, sizeof(digest)) == 0) {
      if (!eraseSectors(capture, {0, 4096})) {
        g_status.state = CrashArchiveState::IO_ERROR;
      } else {
        g_panicRecord.magic = 0;
      }
      unlockFlashIo();
      return false;
    }
  }
  const uint8_t slot = g_status.count == 2 ? g_status.slots[1]
                         : g_status.count == 1 ? 1 - g_status.slots[0] : 0;
  CrashArchiveEntry entry = {};
  entry.magic = kEntryMagic;
  entry.version = kEntryVersion;
  entry.sequence = g_status.count ? g_status.entries[0].sequence + 1 : 1;
  entry.bootId = crashBootId;
  entry.resetReason = resetReason;
  entry.dumpBytes = length;
  memcpy(entry.dumpSha256, digest, sizeof(digest));
  esp_core_dump_summary_t summary = {};
  bool summaryIdentity = false;
  if (esp_core_dump_get_summary(&summary) == ESP_OK) {
    memcpy(entry.crashedTask, summary.exc_task, sizeof(entry.crashedTask));
    entry.crashedPc = summary.exc_pc;
    summaryIdentity = decodeSha256(summary.app_elf_sha256, entry.elfSha256);
  }
  if (validRecord(g_panicRecord) && g_panicRecord.bootId == crashBootId) {
    const volatile uint8_t *source =
        reinterpret_cast<const volatile uint8_t *>(&g_panicRecord);
    uint8_t *dest = reinterpret_cast<uint8_t *>(&entry.addresses);
    for (size_t i = 0; i < sizeof(entry.addresses); ++i) dest[i] = source[i];
    if (!summaryIdentity)
      memcpy(entry.elfSha256, entry.addresses.elfSha256,
             sizeof(entry.elfSha256));
  }
  bool ok = eraseSectors(history, {slot * CRASH_HISTORY_SLOT_BYTES,
                                  CRASH_HISTORY_SLOT_BYTES});
  uint8_t chunk[1024];
  for (size_t done = 0; ok && done < length; done += sizeof(chunk)) {
    const size_t bytes = length - done < sizeof(chunk)
                             ? length - done : sizeof(chunk);
    const size_t target = slot * CRASH_HISTORY_SLOT_BYTES + done;
    ok = esp_partition_read(capture, done, chunk, bytes) == ESP_OK &&
         esp_partition_write(history, target, chunk, bytes) == ESP_OK;
    feedFlashIoWatchdog();
    yieldFlashIo();
  }
  if (ok) ok = digestPartition(history, {slot * CRASH_HISTORY_SLOT_BYTES, length},
                               chunk) &&
               memcmp(chunk, digest, sizeof(digest)) == 0;
  entry.checksum = entryChecksum(entry);
  if (ok) ok = esp_partition_write(history, metaOffset(slot), &entry,
                                   sizeof(entry)) == ESP_OK;
  CrashArchiveEntry verified = {};
  if (ok) ok = readEntry(history, slot, verified);
  if (ok) {
    ok = scanHistory(history);
    g_unverifiedSlots &= static_cast<uint8_t>(~(1U << slot));
    if (ok) ok = eraseSectors(capture, {0, 4096});
    if (ok) g_panicRecord.magic = 0;
  }
  if (!ok) g_status.state = CrashArchiveState::IO_ERROR;
  unlockFlashIo();
  return ok;
#else
  (void)resetReason;
  return false;
#endif
}

bool crashArchiveTakePanicRecord(CrashAddressRecord &out, bool consume) {
  if (!validRecord(g_panicRecord) || g_panicRecord.bootId == 0) return false;
  const volatile uint8_t *source = reinterpret_cast<const volatile uint8_t *>(&g_panicRecord);
  uint8_t *dest = reinterpret_cast<uint8_t *>(&out);
  for (size_t i = 0; i < sizeof(out); ++i) dest[i] = source[i];
  if (consume) g_panicRecord.magic = 0;
  return true;
}

CrashArchiveStatus crashArchiveStatus(bool verifyDumps) {
  const esp_partition_t *history = historyPartition();
  for (uint8_t i = 0; verifyDumps && history && i < g_status.count;) {
    const uint8_t bit = static_cast<uint8_t>(1U << g_status.slots[i]);
    uint8_t digest[32];
    if (!(g_unverifiedSlots & bit)) {
      ++i;
      continue;
    }
    if (!digestPartition(history, {g_status.slots[i] * CRASH_HISTORY_SLOT_BYTES,
                                   g_status.entries[i].dumpBytes},
                         digest)) {
      // A read or flash-lock failure fails this download only; the record
      // stays listed and unverified for the next attempt.
      g_status.state = CrashArchiveState::IO_ERROR;
      ++i;
      continue;
    }
    if (memcmp(digest, g_status.entries[i].dumpSha256, sizeof(digest)) == 0) {
      g_unverifiedSlots &= static_cast<uint8_t>(~bit);
      ++i;
      continue;
    }
    // Mismatching dump: drop the record from the list, as a boot-time scan
    // did before the digest became lazy.
    --g_status.count;
    g_status.entries[i] = g_status.entries[g_status.count];
    g_status.slots[i] = g_status.slots[g_status.count];
    g_unverifiedSlots &= static_cast<uint8_t>(~bit);
  }
  return g_status;
}

bool crashArchiveRead(uint8_t slot, size_t offset, void *output, size_t length) {
  const esp_partition_t *part = historyPartition();
  if (!part || slot > 1 || offset > CRASH_HISTORY_DATA_BYTES ||
      length > CRASH_HISTORY_DATA_BYTES - offset || !tryLockFlashIo())
    return false;
  const bool ok = esp_partition_read(part, slot * CRASH_HISTORY_SLOT_BYTES +
                                              offset, output, length) == ESP_OK;
  unlockFlashIo();
  return ok;
}

bool crashArchiveClear() {
  const esp_partition_t *history = historyPartition();
  const esp_partition_t *capture = capturePartition();
  if (!history) return true;
  if (!capture || !tryLockFlashIo()) return false;
  const bool ok = eraseSectors(capture, {0, capture->size}) &&
                  eraseSectors(history, {0, history->size});
  const bool scanned = scanHistory(history);
  g_status.state = ok && scanned ? CrashArchiveState::READY
                                  : CrashArchiveState::IO_ERROR;
  if (ok) {
    g_panicRecord.magic = 0;
  }
  unlockFlashIo();
  return ok && scanned;
}

#ifndef OPEN_BREW_BY_WEIGHT_CRASH_HOST_TEST
namespace {
// Level 3 (portDISABLE_INTERRUPTS) leaves the level-4 interrupt watchdog live,
// so it panics and the core dump runs. Level 5 masks it too: with both cores
// parked there, its second stage resets the chip before any panic handler.
// cppcheck-suppress constParameterCallback ; esp_ipc_func_t fixes this non-const signature
[[noreturn]] void crashTestSpin(void *aboveWatchdog) {
  if (aboveWatchdog != nullptr) (void)XTOS_SET_INTLEVEL(5);
  else portDISABLE_INTERRUPTS();
  for (;;) __asm__ __volatile__("nop");
}
}  // namespace

void crashTestRun(CrashTestMode mode) {
  if (mode == CrashTestMode::NONE) return;
  static uint8_t token;
  void *const above = mode == CrashTestMode::HARDWARE_WATCHDOG ? &token : nullptr;
  if (above != nullptr) (void)esp_ipc_call(xPortGetCoreID() ^ 1U, crashTestSpin, above);
  crashTestSpin(above);
}
#endif

}  // namespace openbrewbyweight
#endif
