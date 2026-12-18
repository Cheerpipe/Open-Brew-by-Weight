#pragma once

#include <stddef.h>
#include <stdint.h>

#include <atomic>
#include <type_traits>

#include "OpenBrewByWeightLoopGapAudit.h"

#ifdef OPEN_BREW_BY_WEIGHT_CRASH_HOST_TEST
#include "tests/crash_archive_host_stubs.h"
#elif !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST) && !defined(OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST)
#include <OpenBrewByWeightClock.h>
#include <esp_attr.h>
#include <esp_private/panic_internal.h>
#endif

namespace openbrewbyweight {

constexpr size_t CRASH_ADDRESS_CAPACITY = 60;

// One panic as the panic handler sees it: the faulting core and instruction
// and the backtrace walked from the exception frame.
struct PanicInfo {
  int core = 0;
  const void *pc = nullptr;
  bool backtrace_corrupt = false;
  bool backtrace_continues = false;
  unsigned backtrace_len = 0;
  unsigned backtrace[CRASH_ADDRESS_CAPACITY] = {};
};
constexpr size_t CRASH_HISTORY_SLOT_BYTES = 0xB0000;
constexpr size_t CRASH_HISTORY_DATA_BYTES = CRASH_HISTORY_SLOT_BYTES - 4096;

struct CrashAddressRecord {
  uint32_t magic;
  uint32_t bootId;
  uint32_t core;
  uint32_t pc;
  uint32_t count;
  uint32_t flags;
  uint32_t addresses[CRASH_ADDRESS_CAPACITY];
  uint8_t elfSha256[32];
  uint32_t checksum;
};
// Lives in RTC no-init memory: a constructor would run at boot and erase it.
static_assert(std::is_trivially_default_constructible_v<CrashAddressRecord>);

struct CrashArchiveEntry {
  uint32_t magic;
  uint32_t version;
  uint32_t sequence;
  uint32_t bootId;
  uint32_t resetReason;
  uint32_t dumpBytes;
  uint8_t dumpSha256[32];
  uint8_t elfSha256[32];
  char crashedTask[16];
  uint32_t crashedPc;
  CrashAddressRecord addresses;
  uint32_t checksum;
};

enum class CrashArchiveState : uint8_t {
  READY, UNSUPPORTED, INVALID_CAPTURE, TOO_LARGE, IO_ERROR,
  BOOT_ID_UNAVAILABLE
};

struct CrashArchiveStatus {
  uint8_t count;
  CrashArchiveState state;
  CrashArchiveEntry entries[2];
  uint8_t slots[2];
};

// The CRASH_CAPTURE records a boot writes about the previous crash: a summary
// of the capture outcome, then the RTC backtrace when no dump keeps it.
// records == 0: nothing to report. panic is the record taken from RTC memory;
// without one the crash belongs to previousBootId (0 when unknown).
struct CrashReport {
  uint8_t records = 0;
  int32_t bootId = 0;
  int32_t pc = 0;
  CrashAudit audit[CRASH_AUDIT_RECORDS];
};

inline uint32_t crashElfPrefix(const uint8_t *sha) {
  return static_cast<uint32_t>(sha[0]) << 24 | static_cast<uint32_t>(sha[1]) << 16 |
         static_cast<uint32_t>(sha[2]) << 8 | sha[3];
}

inline CrashReport composeCrashReport(uint32_t resetReason, uint8_t romReason, bool saved,
                                      const CrashArchiveStatus &archive,
                                      const CrashAddressRecord *panic,
                                      uint32_t previousBootId) {
  CrashReport report;
  CrashAudit &summary = report.audit[0];
  // Panic and the interrupt, task and other watchdogs.
  const bool crashReset = resetReason >= 4 && resetReason <= 7;
  if (saved && archive.count > 0) {
    const CrashArchiveEntry &entry = archive.entries[0];
    report.records = 1;
    report.bootId = static_cast<int32_t>(entry.bootId);
    report.pc = static_cast<int32_t>(entry.crashedPc);
    summary.outcome = static_cast<uint8_t>(CrashOutcome::SAVED);
    summary.resetReason = saturate8(entry.resetReason);
    summary.elfPrefix = crashElfPrefix(entry.elfSha256);
    for (size_t i = 0; i < sizeof(entry.crashedTask) && entry.crashedTask[i] != '\0'; ++i)
      summary.task[i] = entry.crashedTask[i];
    return report;
  }
  const bool refused = archive.state != CrashArchiveState::READY &&
                       archive.state != CrashArchiveState::UNSUPPORTED;
  if (!crashReset && (refused || panic == nullptr)) return report;
  switch (archive.state) {
    case CrashArchiveState::INVALID_CAPTURE: summary.outcome = uint8_t(CrashOutcome::INVALID); break;
    case CrashArchiveState::TOO_LARGE: summary.outcome = uint8_t(CrashOutcome::TOO_LARGE); break;
    case CrashArchiveState::IO_ERROR: summary.outcome = uint8_t(CrashOutcome::IO_ERROR); break;
    case CrashArchiveState::BOOT_ID_UNAVAILABLE:
      summary.outcome = uint8_t(CrashOutcome::BOOT_ID_UNAVAILABLE);
      break;
    default: summary.outcome = uint8_t(CrashOutcome::NOT_WRITTEN); break;
  }
  // A record left by an earlier boot does not know this reset's cause.
  summary.resetReason = crashReset ? saturate8(resetReason) : 0;
  // A watchdog that reset the chip itself never let the panic handler write
  // the dump (an Interrupt WDT's second stage, for one).
  if (crashReset && resetReason != 4 && romReason != 0 && !romResetIsSoftware(romReason))
    summary.outcome |= CRASH_FLAG_HARDWARE;
  report.records = 1;
  report.bootId = static_cast<int32_t>(panic != nullptr ? panic->bootId : previousBootId);
  if (panic == nullptr) return report;
  report.pc = static_cast<int32_t>(panic->pc);
  summary.elfPrefix = crashElfPrefix(panic->elfSha256);
  constexpr uint32_t kKept = (CRASH_AUDIT_RECORDS - 1U) * CRASH_AUDIT_FRAMES;
  const uint32_t frames = panic->count < kKept ? panic->count : kKept;
  summary.count = static_cast<uint8_t>(frames);
  summary.outcome |= static_cast<uint8_t>((panic->core == 1 ? CRASH_FLAG_CORE1 : 0) |
                                          ((panic->flags & 1U) ? CRASH_FLAG_CORRUPT : 0) |
                                          ((panic->flags & 2U) || panic->count > kKept
                                               ? CRASH_FLAG_TRUNCATED : 0));
  // A dump still waiting in the capture partition keeps its own backtrace.
  if (refused) return report;
  for (uint32_t first = 0; first < frames; first += CRASH_AUDIT_FRAMES) {
    CrashAudit &record = report.audit[report.records++];
    record = summary;
    record.first = static_cast<uint8_t>(first + 1U);
    record.count = static_cast<uint8_t>(frames - first < CRASH_AUDIT_FRAMES
                                            ? frames - first : CRASH_AUDIT_FRAMES);
    for (uint8_t i = 0; i < record.count; ++i) record.frames[i] = panic->addresses[first + i];
  }
  return report;
}

void crashArchivePrepareBoot();
void crashArchiveSetBootId(uint32_t bootId);
#if defined(OPEN_BREW_BY_WEIGHT_CRASH_HOST_TEST) || (!defined(OPEN_BREW_BY_WEIGHT_HOST_TEST) && !defined(OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST))
void crashArchiveRecordPanic(const PanicInfo *info);
#endif
#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST) && !defined(OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST) && !defined(OPEN_BREW_BY_WEIGHT_CRASH_HOST_TEST)
// Walks the backtrace of the exception frame (Xtensa) into the panic record.
void crashArchiveRecordPanicFrame(const panic_info_t &panic);
#endif
// Promotes a pending core dump of the previous boot; call it after
// crashArchiveSetBootId has recorded the current boot. True when this call
// archived a new dump.
bool crashArchivePromote(uint32_t resetReason);
// Copies the panic record a crash left in RTC memory when it is valid; with
// consume, it is then dropped so the next boot does not report it again.
bool crashArchiveTakePanicRecord(CrashAddressRecord &out, bool consume);
// verifyDumps re-checks each listed dump against its stored SHA-256 (reading
// it chunk by chunk under the flash lock) and drops records that fail; call it
// before serving dumps, never from the periodic streams.
CrashArchiveStatus crashArchiveStatus(bool verifyDumps = false);
bool crashArchiveRead(uint8_t slot, size_t offset, void *output, size_t length);
bool crashArchiveClear();

// An Admin crash test: armed by the Web handler, which then queues a planned
// restart; the restart point takes it and crashes instead of restarting.
inline std::atomic<uint8_t> g_crashTestMode{0};
inline bool crashTestArm(CrashTestMode mode) {
  uint8_t none = 0;
  return mode != CrashTestMode::NONE &&
         g_crashTestMode.compare_exchange_strong(none, static_cast<uint8_t>(mode));
}
inline CrashTestMode crashTestArmed() { return static_cast<CrashTestMode>(g_crashTestMode.load()); }
inline CrashTestMode crashTestTake() { return static_cast<CrashTestMode>(g_crashTestMode.exchange(0)); }
// Returns only for NONE.
void crashTestRun(CrashTestMode mode);

}  // namespace openbrewbyweight
