// Bluetooth as the source of the machine's state, over the whole service.
#include "la_marzocco_service_harness.h"

namespace openbrewbyweight {
struct LaMarzoccoBleRouteTest : LaMarzoccoServiceHarness {
  explicit LaMarzoccoBleRouteTest(LaMarzoccoPersistedSettings settings = account()) {
    resetHost();
    boot(settings);
    {
      TaskLockGuard lock(service.mux_);
      std::strcpy(service.bleRecord_.token, machine.token.c_str());
      service.bleRecord_.address = {{1, 2, 3, 4, 5, 6}, 0, 1};
    }
    stepMs = 50;
    run(10000);
    cloud.requests.clear();
    blesim::calls.clear();
  }
  static LaMarzoccoPersistedSettings polling() {
    LaMarzoccoPersistedSettings settings = account();
    settings.connectionType = static_cast<uint8_t>(LaMarzoccoConnectionType::API);
    return settings;
  }
  bool bluetooth() const {
    return service.routePolicy_.route() == LaMarzoccoRoute::BLUETOOTH &&
        status().powerSource == LaMarzoccoObservationSource::BLUETOOTH &&
        status().quality == LaMarzoccoObservationQuality::CURRENT;
  }
  void cut() {
    cloud.reachable = false;
    network(false);
  }

  static void theStateFollowsTheMachine() {
    for (const auto &settings : {account(), polling()}) {
      LaMarzoccoBleRouteTest t(settings);
      assert(t.status().assumedPower == LaMarzoccoAssumedPower::ON);
      t.cut();
      t.run(15000);
      assert(blesim::calls.empty() && !t.bluetooth());
      t.run(45000);
      assert(t.bluetooth() && t.status().assumedPower == LaMarzoccoAssumedPower::ON);
      assert(blesim::called("connect") == 1 && host::logged("state route: none -> bluetooth") == 1);
      assert(t.status().coffeeBoiler == LaMarzoccoBoilerState::READY);
      machine.on = false;  // By hand, at the machine.
      t.run(12000);
      assert(t.bluetooth() && t.status().assumedPower == LaMarzoccoAssumedPower::OFF && t.service.powerOff_.load());
      assert(t.status().coffeeBoiler == LaMarzoccoBoilerState::UNKNOWN);
      machine.on = true;
      t.run(12000);
      assert(t.bluetooth() && t.status().assumedPower == LaMarzoccoAssumedPower::ON);
      t.run(3600000);
      assert(t.bluetooth() && blesim::called("connect") == 1 && blesim::orders == 0);
    }
  }
  static void aFailingCloudChangesNothing() {  // F34, F35
    for (const auto &settings : {account(), polling()}) {
      LaMarzoccoBleRouteTest t(settings);
      cloud.online = false;  // "Machine offline", then the internet goes.
      t.run(35000);
      cloud.reachable = false;
      if (hostSocket != nullptr) socketEvent(WEBSOCKET_EVENT_DISCONNECTED);
      t.run(120000);
      assert(t.bluetooth());
      for (int i = 0; i < 600; ++i) {
        t.run(1000);
        assert(t.bluetooth() && t.status().assumedPower == LaMarzoccoAssumedPower::ON);
      }
      assert(!cloud.requests.empty());
    }
  }
  static void aLostLinkIsHeldFromItsLastReading() {
    LaMarzoccoBleRouteTest t;
    t.cut();
    t.run(60000);
    machine.on = false;
    t.run(12000);
    assert(t.status().assumedPower == LaMarzoccoAssumedPower::OFF);
    blesim::faults.absent = true;
    blesim::drop(8);
    t.run(45000);
    assert(t.status().assumedPower == LaMarzoccoAssumedPower::OFF_STALE && !t.bluetooth());
    t.run(13 * 60000);
    assert(t.status().assumedPower == LaMarzoccoAssumedPower::OFF_STALE);
    t.run(2 * 60000);
    assert(t.status().assumedPower == LaMarzoccoAssumedPower::UNKNOWN);
    blesim::faults.absent = false;
    t.run(80000);
    assert(t.bluetooth() && t.status().assumedPower == LaMarzoccoAssumedPower::OFF);
  }
  static void waitsGrow() {  // F04
    LaMarzoccoBleRouteTest t;
    blesim::faults.absent = true;
    t.cut();
    std::vector<uint64_t> attempts;
    for (int i = 0; i < 6000; ++i) {
      const unsigned before = blesim::called("connect");
      t.run(100);
      if (blesim::called("connect") != before) attempts.push_back(host::nowMs);
    }
    assert(attempts.size() >= 8 && attempts.size() <= 12);
    for (size_t i = 1; i < attempts.size(); ++i) {
      const uint64_t gap = attempts[i] - attempts[i - 1];
      assert(gap >= 10000 && gap <= 70000 && (i < 4 || gap >= 60000));
    }
    assert(host::logged("Bluetooth connection failed") == 3);
  }
  static void theAddressIsLearnedAgain() {  // F31
    LaMarzoccoBleRouteTest t;
    blesim::faults.absent = true;
    t.cut();
    t.run(40000);
    blesim::advertise("MICRA_MR001234", 9);
    t.run(1000);
    assert(host::logged("Bluetooth address learned") == 0);
    t.run(60000);
    blesim::advertise("MICRA_MR001234", 9);
    blesim::faults.absent = false;
    t.run(70000);
    assert(t.bluetooth() && host::logged("Bluetooth address learned") == 1);
  }
  static void aRefusedTokenStopsIt() {  // F16
    LaMarzoccoBleRouteTest t;
    {
      TaskLockGuard lock(t.service.mux_);
      std::strcpy(t.service.bleRecord_.token, "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=");
    }
    t.cut();
    t.run(3600000);
    assert(blesim::called("connect") == 1 && host::logged("refused the Bluetooth token") == 1);
    cloud.reachable = true;
    t.network(true);
    t.run(120000);
    assert(requested("GET things") == 1 && machine.token == t.service.bleRecord_.token);
    t.cut();
    t.run(60000);
    assert(t.bluetooth());
  }
  static void nothingStartsDuringAShot() {  // F11
    LaMarzoccoBleRouteTest t;
    t.cut();
    outboundShotActive.store(true);
    t.network(false);
    t.run(120000);
    assert(blesim::calls.empty());
    outboundShotActive.store(false);
    t.network(false);
    t.run(60000);
    assert(t.bluetooth());
    outboundShotActive.store(true);
    t.network(false);
    t.run(1000);
    const size_t calls = blesim::calls.size();
    t.run(90000);
    assert(blesim::calls.size() == calls && blesim::link.connected);
    assert(t.status().assumedPower == LaMarzoccoAssumedPower::ON_STALE);
    outboundShotActive.store(false);
    t.network(false);
    t.run(2000);
    assert(t.bluetooth());
  }
  void reconnect() {
    cloud.reachable = true;
    network(true);
  }
  // The cloud is lost with the machine on, and comes back saying this.
  void returnSaying(bool on) {
    cut();
    run(60000);
    assert(bluetooth());
    machine.on = !on;
    run(12000);
    cloud.dashboard = [on] { return machineDashboard(on, 930); };
    host::logs.clear();
    reconnect();
  }
  bool fromCloud() const {
    return status().powerSource != LaMarzoccoObservationSource::BLUETOOTH &&
        status().powerSource != LaMarzoccoObservationSource::NONE;
  }
  static void anAgreeingCloudTakesTheStateBack() {
    for (const auto &settings : {account(), polling()}) {
      LaMarzoccoBleRouteTest t(settings);
      t.cut();
      t.run(60000);
      assert(t.bluetooth());
      t.reconnect();
      t.run(40000);
      assert(t.fromCloud() && t.status().quality == LaMarzoccoObservationQuality::CURRENT);
      assert(t.service.routePolicy_.route() == LaMarzoccoRoute::CLOUD && blesim::link.connected);
      if (settings.connectionType == static_cast<uint8_t>(LaMarzoccoConnectionType::WEBSOCKET))
        assert(t.service.observationFence_.powerTrusted && t.service.observationFence_.synchronized);
      const unsigned reads = blesim::called("read setting");
      t.run(70000);
      assert(!blesim::link.connected && blesim::called("read setting") == reads && t.fromCloud());
      assert(host::logged("power state: ") == 0);
      machine.on = false;
      t.run(35000);
      assert(t.status().assumedPower == LaMarzoccoAssumedPower::OFF && t.fromCloud());
    }
  }
  static void anOldOffIsNeverInstalled() {  // F24, F41
    for (const auto &settings : {account(), polling()}) {
      LaMarzoccoBleRouteTest t(settings);
      t.returnSaying(false);
      for (int i = 0; i < 320; ++i) {
        t.run(1000);
        assert(t.status().assumedPower == LaMarzoccoAssumedPower::ON && !t.service.powerOff_.load() && t.bluetooth());
        assert(!t.service.observationFence_.powerTrusted);
      }
      if (settings.connectionType == static_cast<uint8_t>(LaMarzoccoConnectionType::WEBSOCKET))
        assert(requested("GET dashboard") == 3);  // On subscribing, and after one and five minutes.
      t.run(50000);
      assert(t.status().assumedPower == LaMarzoccoAssumedPower::UNKNOWN && !blesim::link.connected);
      assert(host::logged("cloud says off, Bluetooth on") == 1 && host::logged("could not be confirmed") == 1);
      cloud.requests.clear();
      t.run(600000);
      assert(t.status().assumedPower == LaMarzoccoAssumedPower::UNKNOWN && requested("GET dashboard") <= 21);
      cloud.dashboard = {};
      t.run(35000);
      assert(t.status().assumedPower == LaMarzoccoAssumedPower::ON && t.fromCloud());
      machine.on = false;  // From then on it is believed as always.
      t.run(35000);
      assert(t.status().assumedPower == LaMarzoccoAssumedPower::OFF);
    }
  }
  static void aDisagreementThatEndsIsForgotten() {
    for (const auto &settings : {account(), polling()}) {
      {
        LaMarzoccoBleRouteTest t(settings);
        t.returnSaying(false);
        t.run(90000);
        cloud.dashboard = {};  // The cloud catches up.
        t.run(35000);
        assert(t.fromCloud() && t.status().assumedPower == LaMarzoccoAssumedPower::ON);
      }
      LaMarzoccoBleRouteTest t(settings);
      t.returnSaying(false);
      t.run(90000);
      machine.on = false;  // The machine does, by hand: the cloud's word holds now.
      t.run(12000);
      assert(t.fromCloud() && t.status().assumedPower == LaMarzoccoAssumedPower::OFF);
      t.run(600000);
      assert(t.status().assumedPower == LaMarzoccoAssumedPower::OFF && !blesim::link.connected);
      assert(host::logged("power state: ") == 1);
    }
  }
  static void anOnThatLastsIsAccepted() {
    LaMarzoccoBleRouteTest t;
    t.returnSaying(true);
    t.run(320000);
    assert(t.bluetooth() && t.status().assumedPower == LaMarzoccoAssumedPower::OFF);
    t.run(30000);
    assert(t.fromCloud() && t.status().assumedPower == LaMarzoccoAssumedPower::ON);
  }
  static void bluetoothLostWhileTheyDiffer() {  // F42
    LaMarzoccoBleRouteTest t;
    t.returnSaying(false);
    t.run(30000);
    blesim::faults.absent = true;
    blesim::drop(8);
    for (int i = 0; i < 1200; ++i) {
      t.run(1000);
      assert(!t.service.powerOff_.load() && t.status().effectiveOn);
    }
    assert(t.status().assumedPower == LaMarzoccoAssumedPower::UNKNOWN);
  }
  static void aShotWaitsForTheAnswer() {
    LaMarzoccoBleRouteTest t;
    t.returnSaying(false);
    t.run(30000);
    outboundShotActive.store(true);
    t.network(true);
    for (int i = 0; i < 400; ++i) {
      t.run(1000);
      assert(!t.service.powerOff_.load() && t.status().effectiveOn && t.service.observationFence_.refusesOff == false);
    }
    outboundShotActive.store(false);
    t.network(true);
  }
  static void whatKeepsItOff() {
    for (int reason = 0; reason < 4; ++reason) {
      LaMarzoccoBleRouteTest t;
      {
        TaskLockGuard lock(t.service.mux_);
        if (reason == 0) t.service.bleRecord_.token[0] = '\0';
        if (reason == 1) t.service.bleRecord_.address = {};
        if (reason == 2) t.service.bleRecord_.fallback = 0;
        if (reason == 3) t.service.config_.options &= ~LA_MARZOCCO_OBSERVE_STATE;
      }
      t.cut();
      t.run(600000);
      assert(blesim::calls.empty() && t.service.ble_.state() == LaMarzoccoBleState::IDLE);
    }
  }
};
}  // namespace openbrewbyweight

int main() {
  using Test = openbrewbyweight::LaMarzoccoBleRouteTest;
  Test::theStateFollowsTheMachine();
  Test::aFailingCloudChangesNothing();
  Test::aLostLinkIsHeldFromItsLastReading();
  Test::waitsGrow();
  Test::theAddressIsLearnedAgain();
  Test::aRefusedTokenStopsIt();
  Test::nothingStartsDuringAShot();
  Test::anAgreeingCloudTakesTheStateBack();
  Test::anOldOffIsNeverInstalled();
  Test::aDisagreementThatEndsIsForgotten();
  Test::anOnThatLastsIsAccepted();
  Test::bluetoothLostWhileTheyDiffer();
  Test::aShotWaitsForTheAnswer();
  Test::whatKeepsItOff();
}
