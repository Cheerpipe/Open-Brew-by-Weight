// The one extra request the Bluetooth fallback makes while the cloud works.
#include "la_marzocco_service_harness.h"

namespace openbrewbyweight {
struct LaMarzoccoBleTokenTest : LaMarzoccoServiceHarness {
  static constexpr uint32_t kMinute = 60000, kHour = 60 * kMinute;
  static unsigned listings() { return requested("GET things"); }
  static bool storedToken() {
    LaMarzoccoBleRecord record;
    (void)loadLaMarzoccoBle(record);
    return machine.token == record.token;
  }
  static void nothingShowsTheToken() {
    for (const std::string &line : host::logs) assert(line.find(machine.token) == std::string::npos);
  }

  static void oneRequestPerInstallation() {  // C08
    for (const auto type : {LaMarzoccoConnectionType::WEBSOCKET, LaMarzoccoConnectionType::API}) {
      resetHost();
      auto settings = account();
      settings.connectionType = static_cast<uint8_t>(type);
      {
        LaMarzoccoBleTokenTest t;
        t.boot(settings);
        t.run(la_marzocco_timing::kCloudSteadyMs - 5000);
        assert(t.status().assumedPower == LaMarzoccoAssumedPower::ON && listings() == 0);
        t.run(2 * kMinute);
        assert(listings() == 1 && storedToken());
        assert(t.service.bleRecord_.targetMinDeciC == 800 && t.service.bleRecord_.targetMaxDeciC == 1000);
      }
      for (int restart = 0; restart < 3; ++restart) {
        LaMarzoccoBleTokenTest t;
        t.boot(settings);
        t.run(5 * kMinute);
        assert(t.status().assumedPower == LaMarzoccoAssumedPower::ON);
      }
      assert(listings() == 1);
      nothingShowsTheToken();
    }
  }
  static void atMostOneADayWithoutAToken() {
    resetHost();
    cloud.listsToken = false;
    LaMarzoccoBleTokenTest t;
    t.stepMs = 250;
    t.boot();
    t.run(23 * kHour);
    assert(listings() == 1 && host::logged("token not available") == 1);
    t.run(2 * kHour);
    assert(listings() == 2);
    cloud.listsToken = true;
    t.run(25 * kHour);
    assert(listings() == 3 && storedToken());
    t.run(25 * kHour);
    assert(listings() == 3);
  }
  static void neverWhileSomethingNeedsTheRadio() {
    resetHost();
    LaMarzoccoBleTokenTest t;
    t.boot();
    outboundShotActive.store(true);
    t.run(5 * kMinute);
    assert(listings() == 0);
    outboundShotActive.store(false);
    outboundAcquisitionHeld.store(true);
    t.run(5 * kMinute);
    assert(listings() == 0);
    outboundAcquisitionHeld.store(false);
    t.run(1000);
    assert(listings() == 1);
  }
  static void neverWhenTheFallbackIsOff() {
    resetHost();
    LaMarzoccoBleTokenTest t;
    t.boot();
    t.service.bleRecord_.fallback = 0;
    t.run(5 * kMinute);
    assert(listings() == 0);
  }
  static void onlyTheSelectedMachinesToken() {
    resetHost();
    LaMarzoccoBleTokenTest t;
    t.boot(account("MR009999"));
    t.run(5 * kMinute);
    assert(listings() == 1 && t.service.bleRecord_.token[0] == '\0');
  }
  static void aListingTheOwnerAsksForBringsItToo() {
    resetHost();
    LaMarzoccoBleTokenTest t;
    t.boot();
    t.run(10000);
    assert(t.service.queueRelist(7));
    t.run(5 * kMinute);
    assert(listings() == 1 && storedToken());
  }
};
}  // namespace openbrewbyweight

int main() {
  using Test = openbrewbyweight::LaMarzoccoBleTokenTest;
  Test::oneRequestPerInstallation();
  Test::atMostOneADayWithoutAToken();
  Test::neverWhileSomethingNeedsTheRadio();
  Test::neverWhenTheFallbackIsOff();
  Test::onlyTheSelectedMachinesToken();
  Test::aListingTheOwnerAsksForBringsItToo();
}
