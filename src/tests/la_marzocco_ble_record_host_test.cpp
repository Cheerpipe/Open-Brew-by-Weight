// What the controller stores to reach the machine over Bluetooth, and when
// that record is written, kept and erased.
#include "la_marzocco_service_harness.h"

namespace openbrewbyweight {
struct LaMarzoccoBleRecordTest : LaMarzoccoServiceHarness {
  static LaMarzoccoBleRecord stored() {
    LaMarzoccoBleRecord record;
    (void)loadLaMarzoccoBle(record);
    return record;
  }
  static bool present() { return persistence_host::records.count(std::string(SETTINGS_NAMESPACE) + "/micraBle") != 0; }
  static LaMarzoccoBleRecord complete(const char *serial = "MR001234") {
    LaMarzoccoBleRecord record;
    std::strcpy(record.serial, serial);
    std::memset(record.token, 'a', 64);
    record.address = {{1, 2, 3, 4, 5, 6}, 0, 1};
    record.targetMinDeciC = 800;
    record.targetMaxDeciC = 1000;
    assert(validLaMarzoccoBleRecord(record));
    return record;
  }
  static bool same(const LaMarzoccoBleRecord &a, const LaMarzoccoBleRecord &b) {
    return std::memcmp(&a, &b, sizeof(a)) == 0;
  }

  static void storage() {
    resetHost();
    LaMarzoccoBleRecord record = complete(), loaded;
    assert(loadLaMarzoccoBle(loaded) == SettingsBlobLoad::MISSING && loaded.isDefault() && loaded.fallback == 1);
    assert(saveLaMarzoccoBle(record) && loadLaMarzoccoBle(loaded) == SettingsBlobLoad::LOADED && same(loaded, record));
    assert(persistence_host::corrupt(SETTINGS_NAMESPACE, LA_MARZOCCO_BLE_KEY, 60));
    assert(loadLaMarzoccoBle(loaded) == SettingsBlobLoad::INVALID && loaded.isDefault());
    // Only what differs from a new installation is stored.
    record.forgetMachine();
    std::memset(record.serial, 0, sizeof(record.serial));
    assert(saveLaMarzoccoBle(record) && !present());
    record.fallback = 0;
    assert(saveLaMarzoccoBle(record) && present() && stored().fallback == 0);
    auto broken = complete();
    broken.serial[0] = '\0';
    assert(!validLaMarzoccoBleRecord(broken));
    broken = complete();
    broken.targetMaxDeciC = 700;
    assert(!validLaMarzoccoBleRecord(broken));
  }
  static void aRestartKeepsTheMachine() {
    resetHost();
    assert(saveLaMarzoccoBle(complete()));
    LaMarzoccoBleRecordTest t;
    t.boot();
    t.run(1000);
    assert(same(stored(), complete()) && same(t.service.bleRecord_, complete()));
  }
  static void itIsSavedAfterMonthsOfUptime() {
    resetHost();
    const uint64_t before = host::nowMs;
    host::nowMs = 0x90000000U;  // Past half of the clock's range.
    {
      LaMarzoccoBleRecordTest t;
      t.boot();
      t.run(1000);
      assert(t.service.setBleFallback(false));
      t.run(1000);
      assert(stored().fallback == 0);
    }
    host::nowMs = before;
  }
  static void switchedOffItIsKept() {  // F40
    resetHost();
    assert(saveLaMarzoccoBle(complete()));
    firmwareModeRaw = static_cast<uint8_t>(FirmwareMode::COMPATIBILITY);
    {
      LaMarzoccoBleRecordTest t;
      t.boot();
      t.run(1000);
      assert(!t.service.config_.accountConfigured && same(stored(), complete()));
    }
    firmwareModeRaw = static_cast<uint8_t>(FirmwareMode::FULL);
    LaMarzoccoBleRecordTest t;
    t.boot();
    t.run(1000);
    assert(same(stored(), complete()));
  }
  static void theOptionIsKept() {  // D16
    resetHost();
    assert(saveLaMarzoccoBle(complete()));
    {
      LaMarzoccoBleRecordTest t;
      assert(!t.service.setBleFallback(false));  // Not read yet: nothing to change.
      t.boot();
      t.run(1000);
      assert(t.service.bleStatus().fallback && t.service.setBleFallback(false) && !t.service.bleStatus().fallback);
      t.run(1000);
      assert(stored().fallback == 0 && stored().token[0] == 'a');
      assert(t.service.setBleFallback(false) && host::logged("when the cloud is down: off") == 1);
    }
    LaMarzoccoBleRecordTest t;
    t.boot();
    t.run(1000);
    assert(!t.service.bleStatus().fallback && t.service.setBleFallback(true));
    t.run(1000);
    assert(same(stored(), complete()));
  }
  static void anotherMachineErasesIt() {  // F29
    resetHost();
    auto record = complete();
    record.fallback = 0;
    assert(saveLaMarzoccoBle(record));
    LaMarzoccoBleRecordTest t;
    t.boot();
    t.run(1000);
    t.service.publishConfig(account("MR009999"), 2);
    assert(t.service.bleRecord_.token[0] == '\0' && !t.service.bleRecord_.address.known);
    t.run(1000);
    assert(std::strcmp(stored().serial, "MR009999") == 0 && stored().token[0] == '\0' && stored().fallback == 0);
    auto removed = account();
    disconnectLaMarzocco(removed);
    t.service.publishConfig(removed, 3);
    t.run(1000);
    assert(stored().serial[0] == '\0' && stored().token[0] == '\0' && stored().fallback == 0);
  }
  static void anAccountRemovedBeforeItWasErased() {
    resetHost();
    assert(saveLaMarzoccoBle(complete()));
    LaMarzoccoBleRecordTest t;
    t.boot(LaMarzoccoPersistedSettings{});
    t.run(1000);
    assert(!present());
  }
  static void itIsWrittenOnlyWhileIdle() {
    resetHost();
    LaMarzoccoBleRecordTest t;
    t.boot();
    outboundShotActive.store(true);
    t.run(2000);
    assert(!present());
    outboundShotActive.store(false);
    persistence_host::failNextWriteForKey = LA_MARZOCCO_BLE_KEY;
    t.run(1000);
    assert(!present() && host::logged("Bluetooth record not saved") == 1);
    t.run(la_marzocco_timing::kExhaustedCooldownMs);
    assert(present() && host::logged("Bluetooth record not saved") == 1);
  }
  static void theAddressIsHeardNotSearched() {  // F30
    resetHost();
    {
      LaMarzoccoBleRecordTest t;
      t.boot();
      t.run(1000);
      blesim::advertise("MICRA_MR009999", 7);
      blesim::advertise("BOOKOO_SC", 8);
      t.run(1000);
      assert(!t.service.bleRecord_.address.known && blesim::subscriber != nullptr);
      blesim::advertise("MICRA_MR001234", 9, 1);
      blesim::advertise("MICRA_MR009999", 7);
      t.run(1000);
      const auto address = stored().address;
      assert(address.known && address.type == 1 && address.value[5] == 9);
      assert(blesim::subscriber == nullptr);  // Nothing listens once it is known.
    }
    LaMarzoccoBleRecordTest t;
    t.boot();
    t.run(1000);
    assert(blesim::subscriber == nullptr && t.service.bleRecord_.address.known);
    // Another machine is learned from the start.
    t.service.publishConfig(account("MR009999"), 2);
    t.run(1000);
    assert(blesim::subscriber != nullptr);
    blesim::advertise("MICRA_MR001234", 9);
    blesim::advertise("MICRA_MR009999", 7);
    t.run(1000);
    assert(stored().address.value[5] == 7);
    // The first machine heard serves until a name says which one is ours.
    t.service.publishConfig(account("MR001111"), 3);
    t.run(1000);
    blesim::advertise("MICRA_MR001234", 9);
    blesim::advertiseService(8);
    blesim::advertiseService(5);
    t.run(1000);
    assert(stored().address.known && stored().address.value[5] == 8 && blesim::subscriber != nullptr);
    assert(host::logged("address learned by its service after 3 advertisements, 2 of a La Marzocco, rssi=-70") == 1);
    blesim::advertiseService(5);
    t.run(1000);
    assert(stored().address.value[5] == 8);
    blesim::advertise("MICRA_MR001111", 5);
    t.run(1000);
    assert(stored().address.value[5] == 5 && blesim::subscriber == nullptr);
    // The log tells what is heard meanwhile, without filling up.
    t.service.publishConfig(account("MR002222"), 4);
    host::logs.clear();
    t.stepMs = 1000;
    t.run(3600000);
    assert(host::logged("looking for the machine") == 1 && host::logged("machine not found yet, 0 advertisements") == 5);
    // Off, nothing is heard.
    t.service.bleRecord_.forgetMachine();
    t.run(1000);
    assert(blesim::subscriber == nullptr);
  }
};
}  // namespace openbrewbyweight

int main() {
  using Test = openbrewbyweight::LaMarzoccoBleRecordTest;
  Test::storage();
  Test::aRestartKeepsTheMachine();
  Test::itIsSavedAfterMonthsOfUptime();
  Test::switchedOffItIsKept();
  Test::theOptionIsKept();
  Test::anotherMachineErasesIt();
  Test::anAccountRemovedBeforeItWasErased();
  Test::itIsWrittenOnlyWhileIdle();
  Test::theAddressIsHeardNotSearched();
}
