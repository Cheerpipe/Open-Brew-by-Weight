// Temporary: the Bluetooth test buttons, over the whole machine service.
#include "la_marzocco_service_harness.h"

namespace openbrewbyweight {
struct LaMarzoccoBleTestTest : LaMarzoccoServiceHarness {
  using Test = LaMarzoccoBleTest;
  using Refusal = LaMarzoccoBleTestRefusal;

  explicit LaMarzoccoBleTestTest(bool ready = true) {
    resetHost();
    boot();
    if (ready) {
      TaskLockGuard lock(service.mux_);
      std::strcpy(service.bleRecord_.token, machine.token.c_str());
      service.bleRecord_.address = {{1, 2, 3, 4, 5, 6}, 0, 1};
    }
    service.publishManualPower(true);
    run(10000);
    assert(status().assumedPower == LaMarzoccoAssumedPower::ON);
    cloud.requests.clear();
    blesim::calls.clear();
  }
  std::string press(Test test, uint32_t ms = 20000) {
    const Refusal refusal = service.startBleTest(test);
    assert(refusal == Refusal::NONE);
    run(ms);
    assert(!service.bleTestStatus().running);
    return service.bleTestStatus().result;
  }
  unsigned cloudOrders() const { return requested("POST CoffeeMachineChangeMode"); }

  static void aWholeRound() {
    LaMarzoccoBleTestTest t;
    assert(t.press(Test::READ) == "not_connected" && blesim::calls.empty());
    assert(t.press(Test::CONNECT) == "ok" && t.service.bleStatus().readAtUtcSec != 0);
    assert(std::strcmp(t.service.bleTestStatus().power, "on") == 0 && t.service.bleTestStatus().durationMs > 500);
    assert(t.press(Test::POWER_OFF) == "ok" && !machine.on && blesim::orders == 1);
    assert(std::strcmp(t.service.bleTestStatus().power, "off") == 0);
    assert(t.press(Test::POWER_OFF) == "already" && blesim::orders == 1);
    assert(t.press(Test::POWER_ON) == "ok" && machine.on && t.press(Test::READ) == "ok");
    assert(t.press(Test::DISCONNECT) == "ok" && !blesim::link.connected && t.service.bleReleased_);
    // The cloud kept its subscription and carried nothing of this.
    assert(t.cloudOrders() == 0 && requested("WS") == 0 && t.service.websocketStatus(false).live);
    assert(host::logged("Bluetooth test off: ok in") == 1 && host::logged("Bluetooth order answered") == 2);
    for (const std::string &line : host::logs) assert(line.find(machine.token) == std::string::npos);
    assert(t.press(Test::CONNECT) == "ok" && !t.service.bleReleased_);
  }
  static void aFailureStaysAFailure() {
    LaMarzoccoBleTestTest t;
    blesim::faults.absent = true;
    assert(t.press(Test::CONNECT) == "connect_failed" && blesim::called("connect") == 1);
    blesim::faults.absent = false;
    assert(t.press(Test::CONNECT) == "ok");
    blesim::faults.ignoresOrders = true;
    assert(t.press(Test::POWER_OFF) == "not_confirmed" && machine.on && blesim::orders == 1);
    blesim::faults.ignoresOrders = false;
    blesim::faults.unanswered = blesim::requests + 1;
    assert(t.press(Test::POWER_OFF) == "no_answer" && machine.on && t.cloudOrders() == 0);
    t.run(60000);
    assert(blesim::orders == 1 && machine.on && t.cloudOrders() == 0);
  }
  static void whatIsRefused() {
    {
      LaMarzoccoBleTestTest t(false);
      assert(t.service.startBleTest(Test::CONNECT) == Refusal::NOT_READY);
    }
    LaMarzoccoBleTestTest t;
    assert(t.service.startBleTest(Test::NONE) == Refusal::NOT_READY);
    assert(laMarzoccoBleTestFor("reboot") == Test::NONE && laMarzoccoBleTestFor("") == Test::NONE &&
           laMarzoccoBleTestFor("none") == Test::NONE && laMarzoccoBleTestFor("off") == Test::POWER_OFF);
    assert(t.press(Test::CONNECT) == "ok");
    t.service.publishManualPower(false);
    assert(t.service.startBleTest(Test::POWER_OFF) == Refusal::POWER_DISABLED);
    assert(t.press(Test::READ) == "ok");
    t.service.publishManualPower(true);
    for (auto *flag : {&outboundShotActive, &outboundMaintenance, &outboundAcquisitionHeld}) {
      flag->store(true);
      assert(t.service.startBleTest(Test::POWER_OFF) == Refusal::CYCLE_ACTIVE);
      assert(t.service.startBleTest(Test::READ) == Refusal::CYCLE_ACTIVE);
      flag->store(false);
    }
    assert(t.service.startBleTest(Test::READ) == Refusal::NONE);
    assert(t.service.startBleTest(Test::READ) == Refusal::BUSY);
    t.run(5000);
    LaMarzoccoRequest request;
    request.type = LaMarzoccoRequestType::SET_STANDBY;
    request.origin = LaMarzoccoRequestOrigin::MANUAL;
    assert(t.service.queue(request) && t.service.startBleTest(Test::POWER_ON) == Refusal::BUSY);
    assert(machine.on && blesim::orders == 0);
  }
  static void aShotStopsTheOrder() {  // F12
    for (const bool permission : {false, true}) {
      LaMarzoccoBleTestTest t;
      assert(t.press(Test::CONNECT) == "ok");
      assert(t.service.startBleTest(Test::POWER_OFF) == Refusal::NONE);
      t.run(100);  // The state is being read.
      outboundScaleConnected.store(true);
      if (permission) t.service.publishManualPower(false);
      else outboundShotActive.store(true);
      t.run(5000);
      assert(std::strcmp(t.service.bleTestStatus().result, "canceled") == 0);
      assert(machine.on && blesim::orders == 0 && blesim::link.connected == permission);
      outboundShotActive.store(false);
    }
  }
  static void aForgottenLinkCloses() {
    LaMarzoccoBleTestTest t;
    t.stepMs = 50;
    assert(t.press(Test::CONNECT) == "ok");
    t.run(9 * 60000);
    assert(blesim::link.connected && t.press(Test::READ) == "ok");
    t.run(9 * 60000);
    assert(blesim::link.connected);
    t.run(2 * 60000);
    assert(!blesim::link.connected && t.service.ble_.state() == LaMarzoccoBleState::IDLE);
    assert(blesim::called("connect") == 1);
  }
  static void theRouteKeepsATestsLink() {
    LaMarzoccoBleTestTest t;
    t.stepMs = 50;
    assert(t.press(Test::CONNECT) == "ok");
    cloud.reachable = false;
    t.network(false);
    t.run(12 * 60000);
    assert(blesim::link.connected && blesim::called("connect") == 1);
  }
  static void nothingMovesWithoutAButton() {  // C01
    LaMarzoccoBleTestTest t;
    t.stepMs = 250;
    t.run(6 * 3600000);
    for (const bool scale : {false, true}) {  // Nor during a shot, while the cloud is up.
      outboundScaleConnected.store(scale);
      outboundShotActive.store(true);
      t.network(true);
      t.run(120000);
      outboundShotActive.store(false);
      t.network(true);
      t.run(120000);
    }
    assert(blesim::calls.empty() && !powerBleClientBusy.load() && bleLeaseYieldableRefusals() == 0);
  }
  static void setupStartsOver() {
    LaMarzoccoBleTestTest t;
    t.run(la_marzocco_timing::kCloudSteadyMs);
    const auto address = t.service.bleRecord_.address;
    assert(t.press(Test::CONNECT) == "ok" && requested("GET things") == 0);
    assert(t.service.startBleTest(Test::SETUP) == Refusal::NONE);
    // Diagnostics shows each step while it lasts, the token's first.
    static bool tokenShownMissing;
    tokenShownMissing = false;
    cloud.meanwhile = [] {
      if (requested("GET things") == 1 && !current->service.bleStatus().tokenPresent) tokenShownMissing = true;
    };
    t.run(90000);  // It asks for the token once and waits to hear the machine.
    cloud.meanwhile = nullptr;
    assert(tokenShownMissing && t.service.bleStatus().tokenPresent && !t.service.bleStatus().addressKnown);
    assert(!blesim::link.connected && requested("GET things") == 1 && t.service.bleTestStatus().running);
    assert(!t.service.bleRecord_.address.known && blesim::called("connect") == 1);
    assert(t.service.startBleTest(Test::SETUP) == Refusal::BUSY);
    blesim::advertiseService(9);
    t.run(1000);
    const LaMarzoccoBleTestStatus status = t.service.bleTestStatus();
    assert(!status.running && std::strcmp(status.result, "ok") == 0);
    assert(status.durationMs >= 90000 && status.durationMs < 92000);
    assert(t.service.bleRecord_.address.value[5] == 9 && t.service.bleRecord_.token == machine.token);
    assert(t.service.bleUsable_ && t.service.bleStatus().tokenPresent && t.service.bleStatus().addressKnown);

    // Without a new token the one it had still serves.
    t.service.bleRecord_.address = address;
    cloud.listsToken = false;
    assert(t.press(Test::SETUP) == "no_token" && t.service.bleRecord_.token == machine.token);
    blesim::advertise("MICRA_MR001234", 9);
    t.run(1000);
    assert(t.service.bleRecord_.address.known && t.service.bleUsable_);

    // Nothing is forgotten with the fallback off or the cloud down.
    assert(t.service.setBleFallback(false) && t.press(Test::SETUP) == "not_possible");
    assert(t.service.setBleFallback(true));
    cloud.reachable = false;
    t.network(false);
    t.run(1000);
    assert(t.press(Test::SETUP, 1000) == "no_token" && t.service.bleRecord_.address.known);
  }
  static void setupEndsWithItsMachine() {
    LaMarzoccoBleTestTest t(false);  // It can also be asked before the first one ends.
    assert(t.service.startBleTest(Test::SETUP) == Refusal::NONE);
    t.run(2000);
    assert(t.service.bleTestStatus().running);
    t.service.publishConfig(account("MR009999"), 2);
    t.run(2000);
    assert(std::strcmp(t.service.bleTestStatus().result, "canceled") == 0 && !t.service.bleTokenRefused_);
  }
  static void anotherMachineClosesIt() {  // F29
    LaMarzoccoBleTestTest t;
    assert(t.press(Test::CONNECT) == "ok");
    t.service.publishConfig(account("MR009999"), 2);
    t.run(2000);
    assert(!blesim::link.connected && t.service.startBleTest(Test::READ) == Refusal::NOT_READY);
  }
};
}  // namespace openbrewbyweight

int main() {
  using Test = openbrewbyweight::LaMarzoccoBleTestTest;
  Test::nothingMovesWithoutAButton();
  Test::aWholeRound();
  Test::aFailureStaysAFailure();
  Test::whatIsRefused();
  Test::aShotStopsTheOrder();
  Test::aForgottenLinkCloses();
  Test::theRouteKeepsATestsLink();
  Test::setupStartsOver();
  Test::setupEndsWithItsMachine();
  Test::anotherMachineClosesIt();
}
