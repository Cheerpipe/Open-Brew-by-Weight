#include "../OpenBrewByWeightCrashArchive.cpp"

#include <cstdlib>
#include <iostream>

using namespace openbrewbyweight;

void check(bool condition, const char *message) {
  if (!condition) {
    std::cerr << message << '\n';
    std::exit(1);
  }
}

void resetArchive() {
  std::fill(fakeCapture.bytes.begin(), fakeCapture.bytes.end(), 0xFF);
  std::fill(fakeHistory.bytes.begin(), fakeHistory.bytes.end(), 0xFF);
  fakeErases = fakeWrites = fakeReads = 0;
  fakeFailEraseAt = fakeFailWriteAt = fakeFailReadAt = 0;
  fakeCaptureValid = true;
  g_panicRecord.magic = 0;
  g_status = {0, CrashArchiveState::UNSUPPORTED, {}, {}};
}

void stageCrash(uint32_t bootId, uint8_t signature) {
  const uint32_t length = 5000;
  std::fill(fakeCapture.bytes.begin(), fakeCapture.bytes.end(), 0xFF);
  std::fill(fakeCapture.bytes.begin(), fakeCapture.bytes.begin() + length,
            signature);
  std::memcpy(fakeCapture.bytes.data(), &length, sizeof(length));
  crashArchivePrepareBoot();
  crashArchiveSetBootId(bootId);
  arduino_panic_info_t info;
  info.core = 1;
  info.pc = reinterpret_cast<void *>(0x42001234);
  info.backtrace_len = 2;
  info.backtrace[0] = 0x42001234;
  info.backtrace[1] = 0x42005678;
  crashArchiveRecordPanic(&info);
}

void boot(uint32_t bootId) {
  crashArchivePrepareBoot();
  crashArchiveSetBootId(bootId);
  crashArchivePromote(7);
}

int main() {
  resetArchive();
  arduino_panic_info_t oversized;
  oversized.backtrace_len = 70;
  oversized.backtrace_corrupt = true;
  crashArchiveRecordPanic(&oversized);
  check(validRecord(g_panicRecord) &&
            g_panicRecord.count == CRASH_ADDRESS_CAPACITY &&
            g_panicRecord.flags == 3,
        "panic address bounds or flags were lost");
  stageCrash(1, 0x11);
  boot(2);
  auto status = crashArchiveStatus();
  check(status.count == 1 && status.entries[0].bootId == 1,
        "first crash was not promoted");
  check(status.entries[0].addresses.count == 2 &&
            fakeCapture.bytes[0] == 0xFF,
        "address pair or capture cleanup failed");
  const size_t writes = fakeWrites, erases = fakeErases;
  size_t reads = fakeReads;
  boot(3);
  check(fakeWrites == writes && fakeErases == erases,
        "ordinary reboot rewrote history");
  check(fakeReads == reads + 2, "ordinary reboot re-read a stored dump");
  reads = fakeReads;
  check(crashArchiveStatus(true).count == 1 && fakeReads > reads,
        "download verification skipped the stored dump");
  reads = fakeReads;
  check(crashArchiveStatus(true).count == 1 && fakeReads == reads,
        "verified dump was hashed again");

  stageCrash(3, 0x22);
  fakeFailWriteAt = fakeWrites + 2;
  boot(4);
  check(crashArchiveStatus().count == 1 && fakeCapture.bytes[0] != 0xFF,
        "interrupted copy discarded its capture or prior record");
  fakeFailWriteAt = 0;
  boot(5);
  check(crashArchiveStatus().count == 2 &&
            crashArchiveStatus().entries[0].bootId == 3,
        "interrupted copy was not retried");

  stageCrash(5, 0x33);
  fakeFailReadAt = fakeReads + 1;
  const size_t beforeReadFailure = fakeErases;
  boot(6);
  check(crashArchiveStatus().state == CrashArchiveState::IO_ERROR &&
            fakeErases == beforeReadFailure && fakeCapture.bytes[0] != 0xFF,
        "history read failure evicted a record or capture");
  fakeFailReadAt = 0;
  fakeFailEraseAt = fakeErases + CRASH_HISTORY_SLOT_BYTES / 4096 + 1;
  boot(6);
  status = crashArchiveStatus();
  check(status.count == 2 && status.entries[0].bootId == 5 &&
            status.entries[1].bootId == 3 && fakeCapture.bytes[0] != 0xFF,
        "commit-before-capture-erase recovery setup failed");
  const uint32_t sequence = status.entries[0].sequence;
  fakeFailEraseAt = 0;
  boot(7);
  status = crashArchiveStatus();
  check(status.count == 2 && status.entries[0].sequence == sequence &&
            fakeCapture.bytes[0] == 0xFF,
        "same capture was promoted twice after reboot");

  stageCrash(7, 0x33);
  boot(8);
  status = crashArchiveStatus();
  check(status.count == 2 && status.entries[0].bootId == 7 &&
            status.entries[1].bootId == 5,
        "identical later crash was mistaken for stale capture");

  stageCrash(8, 0x33);
  g_panicRecord.magic = 0;
  boot(9);
  check(crashArchiveStatus().state == CrashArchiveState::BOOT_ID_UNAVAILABLE &&
            fakeCapture.bytes[0] != 0xFF,
        "ambiguous missing-RTC capture was discarded");
  fakeFailEraseAt = fakeErases + fakeCapture.size / 4096 + 1;
  check(!crashArchiveClear() && crashArchiveStatus().count == 2 &&
            crashArchiveStatus().state == CrashArchiveState::IO_ERROR,
        "partial clear miscounted retained records");
  fakeFailEraseAt = 0;
  boot(10);
  check(crashArchiveStatus().count == 2 && fakeCapture.bytes[0] == 0xFF,
        "partial clear resurrected a capture");
  check(crashArchiveClear() && crashArchiveStatus().count == 0,
        "retry after partial clear failed");

  resetArchive();
  stageCrash(11, 0x44);
  fakeCaptureValid = false;
  boot(12);
  check(crashArchiveStatus().count == 0 &&
            crashArchiveStatus().state == CrashArchiveState::INVALID_CAPTURE,
        "invalid ESP-IDF capture was accepted");
  fakeCaptureValid = true;
  boot(13);
  check(crashArchiveStatus().count == 1, "validated capture was not retained");
  fakeHistory.bytes[0] ^= 1;
  boot(14);
  check(crashArchiveStatus().count == 1 && crashArchiveStatus(true).count == 0 &&
            crashArchiveStatus().count == 0,
        "corrupted committed dump survived download verification");
  check(crashArchiveClear() && crashArchiveStatus().count == 0,
        "confirmed archive clear failed");

  // Boot reports. A saved dump names its task and PC in one record.
  resetArchive();
  stageCrash(20, 0x55);
  crashArchivePrepareBoot();
  crashArchiveSetBootId(21);
  check(crashArchivePromote(5), "a promoted dump was not reported as saved");
  CrashAddressRecord panic;
  check(!crashArchiveTakePanicRecord(panic, false),
        "a saved dump left its panic record behind");
  CrashReport report = composeCrashReport(5, 0x0C, true, crashArchiveStatus(), nullptr, 41);
  check(report.records == 1 && report.bootId == 20 &&
            report.audit[0].outcome == uint8_t(CrashOutcome::SAVED) &&
            report.audit[0].resetReason == 5,
        "saved dump report");

  // A blank capture partition: the summary plus the RTC backtrace, which
  // the boot then consumes.
  resetArchive();
  stageCrash(22, 0x66);
  std::fill(fakeCapture.bytes.begin(), fakeCapture.bytes.end(), 0xFF);
  arduino_panic_info_t deep;
  deep.core = 0;
  deep.pc = reinterpret_cast<void *>(0x40378000);
  deep.backtrace_len = 30;
  for (uint32_t i = 0; i < 30; ++i) deep.backtrace[i] = 0x42000000 + i;
  crashArchiveRecordPanic(&deep);
  crashArchivePrepareBoot();
  crashArchiveSetBootId(23);
  check(!crashArchivePromote(5) && crashArchiveStatus().state == CrashArchiveState::READY,
        "a blank capture was promoted");
  check(crashArchiveTakePanicRecord(panic, true) && !crashArchiveTakePanicRecord(panic, false),
        "the panic record was not consumed");
  report = composeCrashReport(5, 0x0C, false, crashArchiveStatus(), &panic, 41);
  const uint8_t kept = (CRASH_AUDIT_RECORDS - 1) * CRASH_AUDIT_FRAMES;
  check(report.records == CRASH_AUDIT_RECORDS && report.bootId == 22 &&
            report.pc == 0x40378000 &&
            report.audit[0].outcome ==
                (uint8_t(CrashOutcome::NOT_WRITTEN) | CRASH_FLAG_TRUNCATED) &&
            report.audit[0].count == kept && report.audit[0].elfPrefix == 0x01000000 &&
            report.audit[1].first == 1 && report.audit[1].frames[0] == 0x42000000 &&
            report.audit[3].first == 15 && report.audit[3].count == CRASH_AUDIT_FRAMES &&
            report.audit[3].frames[6] == 0x42000000 + kept - 1,
        "blank capture report");
  // A record an earlier boot left behind is reported even after a planned
  // restart, without claiming this reset's cause.
  report = composeCrashReport(3, 0x0C, false, crashArchiveStatus(), &panic, 41);
  check(report.records == CRASH_AUDIT_RECORDS && report.audit[0].resetReason == 0,
        "stale panic record report");
  check(composeCrashReport(3, 0x0C, false, crashArchiveStatus(), nullptr, 41).records == 0,
        "an ordinary boot reported a crash");
  report = composeCrashReport(6, 0x0C, false, crashArchiveStatus(), nullptr, 41);
  check(report.records == 1 && report.bootId == 41 && report.audit[0].count == 0,
        "a watchdog reset without a record must still report the missing dump of the previous boot");

  // An Interrupt WDT whose second stage reset the chip: the panic handler
  // never ran, so no dump and no record.
  report = composeCrashReport(5, 0x08, false, crashArchiveStatus(), nullptr, 41);
  check(report.records == 1 && (report.audit[0].outcome & CRASH_FLAG_HARDWARE) &&
            (report.audit[0].outcome & 0x0F) == uint8_t(CrashOutcome::NOT_WRITTEN),
        "a hardware watchdog reset was not flagged");
  check(!(composeCrashReport(4, 0x08, false, crashArchiveStatus(), nullptr, 41).audit[0].outcome &
          CRASH_FLAG_HARDWARE),
        "a panic reset was flagged as hardware");

  // A refused capture keeps its panic record and reports one summary.
  resetArchive();
  stageCrash(24, 0x77);
  fakeCaptureValid = false;
  crashArchivePrepareBoot();
  crashArchiveSetBootId(25);
  check(!crashArchivePromote(4), "an invalid capture was promoted");
  check(crashArchiveTakePanicRecord(panic, false) && crashArchiveTakePanicRecord(panic, false),
        "a pending capture lost its panic record");
  report = composeCrashReport(4, 0x0C, false, crashArchiveStatus(), &panic, 41);
  check(report.records == 1 && (report.audit[0].outcome & 0x0F) == uint8_t(CrashOutcome::INVALID) &&
            (report.audit[0].outcome & CRASH_FLAG_CORE1) && report.audit[0].count == 2,
        "refused capture report");
  check(composeCrashReport(3, 0x0C, false, crashArchiveStatus(), &panic, 41).records == 0,
        "a refused capture was reported again after a planned restart");
  return 0;
}
