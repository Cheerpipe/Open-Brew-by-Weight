// Bluetooth as the source of the machine's state, over the whole service.
#include "la_marzocco_service_harness.h"
#include "machine/OpenBrewByWeightLaMarzoccoMachinePower.h"
#include "machine/OpenBrewByWeightLaMarzoccoAutoStandby.h"

namespace openbrewbyweight {
struct LaMarzoccoBleRouteTest : LaMarzoccoServiceHarness {
  explicit LaMarzoccoBleRouteTest(LaMarzoccoPersistedSettings settings = account()) {
    theLogNamesNoMachine();
    resetHost();
    cloud.meanwhile = blesim::pump;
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
  bool bluetoothLocked() const { return laMarzoccoPowerIsLocal(service.published_); }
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
    assert(host::logged("Bluetooth connection failed") == 1);
  }
  static void theOwnerCanFreeIt() {  // D17
    LaMarzoccoBleRouteTest t;
    const auto shown = [&t] { return std::string(t.service.bleStatus().route); };
    t.service.publishManualPower(true);
    assert(shown() == "cloud");
    t.service.requestBleRelease();  // With the cloud up it only stays away.
    t.run(1000);
    assert(shown() == "cloud");
    t.cut();
    t.run(5000);
    assert(shown() == "released");
    t.run(300000);
    assert(t.bluetooth() && shown() == "bluetooth");
    t.service.requestBleRelease();
    t.run(1000);
    assert(!blesim::link.connected && shown() == "released");
    const unsigned connects = blesim::called("connect");
    assert(t.ask(false));
    t.run(280000);
    assert(blesim::called("connect") == connects && machine.on && shown() == "released");
    t.run(60000);
    assert(t.bluetooth() && blesim::called("connect") > connects && shown() == "bluetooth");
    assert(host::logged("left free for 5 minutes") == 2 && host::logged("Bluetooth link lost") == 0);
    t.reconnect();
    t.run(30000);
    assert(shown() == "cloud");
  }
  static void diagnosticsCountWhatHappened() {  // C01, C03
    LaMarzoccoBleRouteTest t;
    const auto shown = [&t] { return t.service.bleStatus(); };
    const uint32_t waits = bleLeaseYieldableRefusals();  // Other cases share this process.
    t.service.publishManualPower(true);
    t.run(600000);  // Nothing happens over Bluetooth while the cloud delivers.
    assert(shown().links == 0 && shown().failures == 0 && shown().cloudUpAttempts == 0 && shown().scaleWaits == waits);
    assert(std::string(shown().command) == "none" && shown().rssi == 0);
    t.cut();
    t.run(60000);
    assert(t.bluetooth() && shown().links == 1 && shown().rssi == -61);
    assert(t.ask(false));
    t.run(3000);
    assert(std::string(shown().command) == "off" && std::string(shown().commandResult) == "done");
    blesim::faults.ignoresOrders = true;
    assert(t.ask(true));
    t.run(60000);
    assert(std::string(shown().command) == "on" && std::string(shown().commandResult) == "not_confirmed");
    blesim::faults = {};
    blesim::drop(8);
    t.run(60000);
    assert(t.bluetooth() && shown().links == 2 && shown().failures == 1);
    t.reconnect();
    t.run(600000);
    assert(!blesim::link.connected && shown().links == 2 && shown().cloudUpAttempts == 0);
    const BleLease scale = bleLeaseTryAcquire(false);
    assert(scale != 0 && bleLeaseTryAcquire(true) == 0);
    t.run(1000);
    assert(shown().scaleWaits == waits + 1);
    bleLeaseRelease(scale);
  }
  static void theLogTellsALongOutageBriefly() {
    LaMarzoccoBleRouteTest t;
    t.service.publishManualPower(true);
    t.cut();
    t.run(60000);
    assert(t.ask(false));
    t.run(3000);
    blesim::faults.absent = true;
    blesim::drop(8);
    const size_t lines = host::logs.size();
    t.run(6 * 3600000);
    assert(host::logged("Bluetooth link lost (link_lost, code ") == 1);
    assert(host::logged("failures in the last hour") == 6);
    assert(host::logged("Bluetooth connection failed (connect_failed") == 6);  // At first and after each count.
    assert(host::logs.size() - lines < 40);
    blesim::faults.absent = false;
    blesim::faults.withoutCharacteristics = true;  // Another cause is told at once.
    t.run(130000);
    assert(host::logged("Bluetooth connection failed (unsupported") == 1);
    blesim::faults = {};
    t.run(130000);
    assert(t.bluetooth() && host::logged("no longer needed") == 0);
    t.reconnect();
    t.run(600000);  // Until the cloud has been steady for a while.
    assert(host::logged("no longer needed after 2") == 1 && host::logged("commands=1 failures: ") == 1);
    assert(host::logged(" link_lost=1 ") == 1);
  }
  // Nothing that identifies the machine, or opens it, reaches the log.
  static void theLogNamesNoMachine() {
    for (const std::string &line : host::logs)
      for (const std::string &secret : {machine.token, std::string("MR001234"), std::string("06:05:04:03:02:01"),
                                        std::string("01:02:03:04:05:06"), std::string("010203040506")})
        assert(line.find(secret) == std::string::npos);
  }
  static void anAnswerThatNamesTheMachineIsHidden() {
    for (const std::string &secret : {std::string("MR001234"), machine.token}) {
      LaMarzoccoBleRouteTest t;
      t.service.publishManualPower(true);
      t.cut();
      t.run(60000);
      blesim::faults.orderAnswer = "{\"message\":\"" + secret + "\"}";
      assert(t.ask(false));
      t.run(3000);
      assert(!machine.on && host::logged("order answered: (hidden") == 1);
      theLogNamesNoMachine();
    }
  }
  static void aBusyRadioIsNotTheMachinesFault() {
    LaMarzoccoBleRouteTest t;
    BleLease scale = bleLeaseTryAcquire(false);
    t.cut();
    for (int turn = 0; turn < 120; ++turn) {  // One attempt of the scale after another.
      t.run(5000);
      bleLeaseRelease(scale);
      scale = bleLeaseTryAcquire(false);
    }
    blesim::advertise("MICRA_MR001234", 9);
    t.run(1000);
    assert(blesim::calls.empty() && host::logged("Bluetooth address learned") == 0);
    bleLeaseRelease(scale);
    t.run(25000);
    assert(t.bluetooth() && blesim::called("connect") == 1);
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
  static void aNeighboursMachineIsLeftForOurs() {
    LaMarzoccoBleRouteTest t;
    {
      TaskLockGuard lock(t.service.mux_);
      t.service.bleRecord_.address = {};
    }
    const std::string ours = machine.token;
    t.run(1000);
    blesim::advertiseService(8);
    t.run(1000);
    machine.token = std::string(64, 'b');
    t.cut();
    t.run(60000);
    assert(blesim::called("connect") == 1 && host::logged("refused the Bluetooth token") == 1);
    blesim::advertiseService(8);
    t.run(60000);
    assert(blesim::called("connect") == 1);
    machine.token = ours;
    blesim::advertise("MICRA_MR001234", 9);
    t.run(60000);  // No cloud was needed to get back.
    assert(t.bluetooth() && t.service.bleRecord_.address.value[5] == 9 && blesim::subscriber == nullptr);
  }
  static void nothingStartsDuringAShot() {  // F11
    LaMarzoccoBleRouteTest t;
    t.cut();
    outboundScaleConnected.store(true);
    outboundShotActive.store(true);
    t.network(false);
    t.run(60000);
    outboundScaleConnected.store(false);  // Lost: the radio is for getting it back.
    t.run(60000);
    assert(blesim::calls.empty());
    outboundShotActive.store(false);
    t.network(false);
    t.run(60000);
    assert(t.bluetooth());
    // The link closes with the shot and is back after it, with the setup
    // network open too, and the machine stays on Bluetooth for everyone else.
    const unsigned routes = host::logged("state route:");
    for (const bool setupNetwork : {false, true}) {
      for (auto *cycle : {&outboundShotActive, &outboundRinseActive}) {
        assert(blesim::link.connected);
        outboundScaleConnected.store(true);
        cycle->store(true);
        t.network(false, setupNetwork);
        t.run(1000);
        assert(!blesim::link.connected);
        const size_t calls = blesim::calls.size();
        t.run(90000);
        assert(blesim::calls.size() == calls);
        assert(t.status().assumedPower == LaMarzoccoAssumedPower::ON_STALE);
        cycle->store(false);
        t.network(false, setupNetwork);
        t.run(5000);
        assert(t.bluetooth() && host::logged("state route:") == routes && host::logged("connection failed") == 0);
      }
    }
    // Without a scale the machine is still read, and only read.
    outboundScaleConnected.store(false);
    outboundShotActive.store(true);
    const unsigned read = blesim::called("write setting");
    t.run(60000);
    assert(t.bluetooth() && blesim::called("write setting") > read && blesim::orders == 0);
    outboundScaleConnected.store(true);
    // A machine that does not come back is not taken for one that is there.
    t.run(1000);
    assert(!blesim::link.connected);
    blesim::faults.absent = true;
    outboundShotActive.store(false);
    t.run(15000);
    assert(!t.bluetooth());
  }
  static void aShotStopsLookingForTheMachine() {
    for (auto *cycle : {&outboundShotActive, &outboundRinseActive}) {
      LaMarzoccoBleRouteTest t;
      t.cut();
      blesim::connectMs = 4000;
      outboundScaleConnected.store(true);
      while (blesim::called("connect") == 0) t.run(100);
      cycle->store(true);  // With the connection half open.
      t.run(200);
      assert(!blesim::link.attempting && !blesim::link.connected);
      const size_t calls = blesim::calls.size();
      t.run(60000);
      assert(blesim::calls.size() == calls);
      cycle->store(false);
      t.run(15000);
      assert(t.bluetooth() && blesim::called("connect") == 2 && host::logged("connection failed") == 0);
    }
    LaMarzoccoBleRouteTest t;
    {
      TaskLockGuard lock(t.service.mux_);
      t.service.bleRecord_.address = {};
    }
    t.run(1000);
    assert(blesim::subscriber != nullptr);
    outboundShotActive.store(true);
    t.run(200);
    assert(blesim::subscriber != nullptr);
    outboundScaleConnected.store(true);
    t.run(200);
    assert(blesim::subscriber == nullptr && !t.service.bleRecord_.address.known);
    outboundShotActive.store(false);
    t.run(1000);
    blesim::advertiseService(9);
    t.run(1000);
    assert(t.service.bleRecord_.address.known);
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
      assert(host::logged("Power conflict: ") == 0);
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
      assert(host::logged("Power conflict: ") == 1);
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
  static void offlineWithTheCloudUpIsAsToday() {  // D13
    for (const auto &settings : {account(), polling()}) {
      LaMarzoccoBleRouteTest t(settings);
      cloud.online = false;
      t.run(600000);
      assert(blesim::calls.empty() && t.status().assumedPower == LaMarzoccoAssumedPower::ON_STALE);
    }
  }
  static void theWakeGesture() {
    LaMarzoccoBleRouteTest t;
    machine.on = false;
    t.cut();
    t.run(60000);
    assert(t.bluetooth() && t.status().assumedPower == LaMarzoccoAssumedPower::OFF);
    machine.on = true;  // The paddle wakes it.
    assert(t.service.physicalStart() == MachinePhysicalStartDisposition::WAKE_PASSTHROUGH);
    assert(t.status().optimisticOn && t.status().effectiveOn);
    for (int i = 0; i < 90; ++i) {
      t.run(1000);
      assert(t.status().effectiveOn);
    }
    assert(t.bluetooth() && t.status().assumedPower == LaMarzoccoAssumedPower::ON);
    assert(t.service.physicalStart() == MachinePhysicalStartDisposition::NORMAL);  // The next one is a shot.
    assert(host::logged("Power state: standby -> on, cause=wake_gesture") == 1);
  }
  // What the control task derives from the state: the scale goes off once per
  // real standby, and its search follows the machine.
  static void theScaleFollowsTheMachine() {
    LaMarzoccoBleRouteTest t;
    LaMarzoccoMachinePowerTracker tracker;
    unsigned scaleOffs = 0;
    const auto follow = [&](uint32_t ms) {
      for (uint32_t done = 0; done < ms; done += 250) {
        t.run(250);
        scaleOffs += tracker.service(t.status(), LA_MARZOCCO_SCALE_OFF_WITH_MACHINE, true);
      }
      return laMarzoccoScanOverride(t.status(), LA_MARZOCCO_SCALE_SCAN_BOOST_WHEN_ON |
                                                    LA_MARZOCCO_SCALE_SCAN_RELAX_WHEN_OFF);
    };
    assert(follow(1000) == LaMarzoccoScanOverride::AGGRESSIVE);
    t.cut();
    assert(follow(60000) == LaMarzoccoScanOverride::AGGRESSIVE && t.bluetooth());
    cloud.dashboard = [] { return machineDashboard(false, 930); };
    t.reconnect();
    assert(follow(320000) == LaMarzoccoScanOverride::AGGRESSIVE && scaleOffs == 0);
    assert(follow(60000) == LaMarzoccoScanOverride::NONE && scaleOffs == 0);  // Unknown moves nothing.
    cloud.dashboard = {};
    assert(follow(35000) == LaMarzoccoScanOverride::AGGRESSIVE);
    t.cut();
    (void)follow(60000);
    machine.on = false;
    assert(follow(12000) == LaMarzoccoScanOverride::RELAXED && scaleOffs == 1);
    t.reconnect();
    (void)follow(120000);
    assert(scaleOffs == 1);
  }
  // A double flick's standby, over each route: the machine's state then drives
  // everything tied to it as any other standby does.
  static void theDoubleFlickTurnsItOff() {
    enum class Via { CLOUD, COMPANION, BLUETOOTH };
    for (const Via via : {Via::CLOUD, Via::COMPANION, Via::BLUETOOTH}) {
      auto settings = account();
      settings.standbyAfterShot = settings.standbyWhenIdle = true;
      LaMarzoccoBleRouteTest t(settings);
      t.service.publishManualPower(false, true);  // Machine control stays off.
      if (via == Via::BLUETOOTH) {
        t.cut();
        t.run(60000);
      } else if (via == Via::COMPANION) {
        t.service.companionLink(true, true);
        t.service.companionCredentials(t.service.companionOutbox().credentialsGeneration, true);
        t.service.companionUpstream({true, 7, 3000});
        uint32_t frame = 0;
        const auto full = [&t, &frame] {
          cJSON *state = cJSON_Parse(machineDashboard(machine.on, 930).c_str());
          assert(t.service.companionState(LaMarzoccoCompanionStateKind::FULL, {7, frame++}, state,
                                          t.service.companionIngress()));
          cJSON_Delete(state);
        };
        host::onWait = [&t, full, handled = uint32_t{0}]() mutable {
          t.service.companionPing(true);
          const auto box = t.service.companionOutbox();
          if (box.commandId == 0 || box.commandId == handled) return;
          assert(box.commandOp == LaMarzoccoCompanionCommandOp::STANDBY);
          handled = box.commandId;
          machine.on = false;
          t.service.companionCommandResult(handled, true, 0);
          full();
        };
        for (int i = 0; i < 30 && t.service.companionRouteStatus().route != LaMarzoccoCompanionRoute::PENDING; ++i)
          t.run(1000);
        full();
        t.run(10000);
        assert(t.service.companionRouteStatus().route == LaMarzoccoCompanionRoute::COMPANION);
      }
      assert(t.status().assumedPower == LaMarzoccoAssumedPower::ON);
      constexpr uint8_t kScale = LA_MARZOCCO_SCALE_OFF_WITH_MACHINE | LA_MARZOCCO_SCALE_SCAN_BOOST_WHEN_ON |
          LA_MARZOCCO_SCALE_SCAN_RELAX_WHEN_OFF;
      LaMarzoccoMachinePowerTracker scale;
      LaMarzoccoAutoStandbyTracker rules;
      unsigned scaleOffs = 0;
      const auto follow = [&](uint32_t ms) {
        LaMarzoccoRequestOrigin rule = LaMarzoccoRequestOrigin::SCALE;
        for (uint32_t done = 0; done < ms; done += 250) {
          t.run(250);
          scaleOffs += scale.service(t.status(), kScale, true);
          (void)rules.service(millis(), {t.status().assumedPower}, 15, 60, rule);
        }
      };
      follow(1000);
      rules.activity(millis(), HistoryType::RINSE);
      assert(rules.idleArmed() && laMarzoccoScanOverride(t.status(), kScale) == LaMarzoccoScanOverride::AGGRESSIVE);
      const unsigned before = cloudOrders() + blesim::orders;
      assert(t.ask(false, LaMarzoccoRequestOrigin::DOUBLE_FLICK));
      follow(40000);
      assert(!machine.on && !t.waiting() &&
             cloudOrders() + blesim::orders == before + (via == Via::COMPANION ? 0U : 1U));
      assert((via == Via::BLUETOOTH) == (blesim::orders == 1));
      // Home, Home Assistant, the webhook, idle saving and the scale's
      // keep-awake read this one state.
      assert(t.status().assumedPower == LaMarzoccoAssumedPower::OFF && !t.status().effectiveOn &&
             laMarzoccoMachinePower(t.status().assumedPower) == MachinePower::OFF);
      assert(host::logged("cause=double_flick") == 1 && host::logged("cause=external") == 0);
      // The scale goes off once, its search slows down, and both standby
      // counts end, so nothing says the machine may still be on.
      assert(scaleOffs == 1 && laMarzoccoScanOverride(t.status(), kScale) == LaMarzoccoScanOverride::RELAXED);
      assert(!rules.idleArmed() && !rules.afterShotArmed() && !rules.undelivered());
      // The next paddle ON only wakes the machine.
      machine.on = true;
      assert(t.service.physicalStart() == MachinePhysicalStartDisposition::WAKE_PASSTHROUGH);
      assert(t.status().effectiveOn);
      host::onWait = {};
    }
  }
  static void supervisedBackflushWaitsForTheCloud() {
    LaMarzoccoBleRouteTest t;
    t.cut();
    t.run(60000);
    TaskLockGuard lock(t.service.mux_);
    assert(t.bluetoothLocked() && !t.service.observationFence_.synchronized && !t.service.backflushReadyLocked());
  }
  static void theSetupNetwork() {  // F26, D10c
    LaMarzoccoBleRouteTest t;
    t.cut();
    t.network(false, true);
    t.run(120000);
    assert(blesim::calls.empty());  // Nothing new starts while it is open.
    t.network(false);
    t.run(5000);
    assert(t.bluetooth());
    t.network(false, true);
    t.run(120000);
    assert(t.bluetooth() && blesim::called("connect") == 1);  // An open link stays, and is read.
  }
  static void aStartWithoutWifi() {
    LaMarzoccoBleRouteTest t;  // Fills the record's token and address.
    LaMarzoccoBleRecord record = t.service.bleRecord_;
    resetHost();
    const uint64_t later = host::nowMs;
    host::nowMs = 3000;
    {
      LaMarzoccoServiceHarness start;
      start.boot(account());
      start.network(false);
      {
        TaskLockGuard lock(start.service.mux_);
        start.service.bleRecord_ = record;
      }
      start.stepMs = 50;
      start.run(11000);
      assert(blesim::calls.empty());
      start.run(7000);
      assert(blesim::called("connect") == 1 && start.status().assumedPower == LaMarzoccoAssumedPower::ON);
    }
    host::nowMs = later;
    current = &t;
  }
  static void turningItOffClosesTheLink() {  // F27
    LaMarzoccoBleRouteTest t;
    t.cut();
    t.run(60000);
    assert(t.bluetooth());
    assert(t.service.setBleFallback(false));
    t.run(2000);
    assert(!blesim::link.connected);
    t.run(600000);
    assert(blesim::called("connect") == 1);
    assert(t.service.setBleFallback(true));
    t.run(60000);
    assert(t.bluetooth());
  }
  static void anUpdateTakesTheRadio() {  // F28
    LaMarzoccoBleRouteTest t;
    t.cut();
    t.run(60000);
    outboundMaintenance.store(true);  // A Wi-Fi search, say: the link stays.
    t.run(20000);
    assert(blesim::link.connected);
    outboundMaintenance.store(false);
    for (int i = 0; i < 12; ++i) {
      outboundFirmwareUpdateAtMs.store(millis());
      t.run(i == 0 ? 1000 : 10000);
      assert(!blesim::link.connected && t.service.ble_.state() == LaMarzoccoBleState::IDLE);
    }
    assert(blesim::called("connect") == 1);
    assert(t.service.bleStatus().failures == 0 && host::logged("link lost") == 0);  // It closed the link itself.
    t.run(40000);  // Abandoned.
    assert(t.bluetooth());
  }
  bool ask(bool on, LaMarzoccoRequestOrigin origin = LaMarzoccoRequestOrigin::MANUAL) {
    LaMarzoccoRequest request;
    request.type = on ? LaMarzoccoRequestType::SET_POWER_ON : LaMarzoccoRequestType::SET_STANDBY;
    request.origin = origin;
    return service.queue(request);
  }
  bool waiting() const { return service.desiredPower_.present; }
  static unsigned cloudOrders() { return requested("POST CoffeeMachineChangeMode"); }
  static void ordersGoOverBluetooth() {
    for (const auto origin : {LaMarzoccoRequestOrigin::MANUAL, LaMarzoccoRequestOrigin::SCALE}) {
      LaMarzoccoBleRouteTest t;
      t.service.publishManualPower(true);
      t.cut();
      t.run(60000);
      assert(t.ask(false, origin));
      t.run(2000);
      assert(!machine.on && !t.waiting() && blesim::orders == 1 && t.status().assumedPower == LaMarzoccoAssumedPower::OFF);
      assert(t.ask(true, origin));
      t.run(2000);
      assert(machine.on && !t.waiting() && blesim::orders == 2 && t.status().assumedPower == LaMarzoccoAssumedPower::ON);
      assert(t.ask(true, origin));  // Already there: read, not written.
      t.run(2000);
      assert(!t.waiting() && blesim::orders == 2 && host::logged("not needed over Bluetooth") == 1);
      assert(cloudOrders() == 0 && host::logged("cause=external") == 0);
    }
  }
  // Without Wi-Fi a command does not wait for the 20 s; with Wi-Fi and no
  // internet the cloud is tried first, once.
  static void anOrderOpensTheLinkAtOnce() {
    for (const bool wifi : {false, true})
      for (const bool observing : {true, false}) {
        auto settings = account();
        if (!observing) settings.options &= ~LA_MARZOCCO_OBSERVE_STATE;
        LaMarzoccoBleRouteTest t(settings);
        t.service.publishManualPower(true);
        cloud.reachable = false;
        if (hostSocket != nullptr) socketEvent(WEBSOCKET_EVENT_DISCONNECTED);
        t.network(wifi);
        t.run(500);
        assert(blesim::calls.empty() && t.ask(false));
        const uint64_t asked = host::nowMs;
        while (machine.on && host::nowMs - asked < 30000) t.run(50);
        assert(!machine.on && host::nowMs - asked < (wifi ? 12000U : 4000U));
        t.run(4000);
        assert(!t.waiting() && blesim::orders == 1);
        if (!observing) {
          t.run(1000);
          assert(!blesim::link.connected && blesim::called("connect") == 1);
          t.run(600000);
          assert(blesim::called("connect") == 1);
        }
      }
  }
  static void aShotStopsAnOrder() {  // F11, F12
    unsigned stopped = 0;
    for (uint32_t after = 0; after <= 700; after += 50) {
      LaMarzoccoBleRouteTest t;
      t.service.publishManualPower(true);
      t.cut();
      t.run(60000);
      assert(t.ask(false));
      t.run(after);
      const unsigned written = blesim::called("write order");
      stopped += written == 0 && after != 0;
      outboundShotActive.store(true);
      t.service.publishNetworkState(false, false, true, false);
      t.run(60000);
      assert(blesim::called("write order") == written && !t.waiting());
      if (written == 0) assert(machine.on);
      outboundShotActive.store(false);
      t.network(false);
      t.run(60000);
      assert(blesim::called("write order") == written && t.bluetooth());
      assert(t.status().assumedPower == (machine.on ? LaMarzoccoAssumedPower::ON : LaMarzoccoAssumedPower::OFF));
    }
    assert(stopped >= 3);  // Some shots started while the state was being read.
  }
  static void aRinseHoldsAnOrder() {
    LaMarzoccoBleRouteTest t;
    t.service.publishManualPower(true);
    t.cut();
    t.run(60000);
    outboundRinseActive.store(true);
    assert(t.ask(false));
    t.run(10000);
    assert(blesim::called("write order") == 0 && t.waiting());
    outboundRinseActive.store(false);
    t.run(10000);
    assert(!machine.on && !t.waiting());
  }
  static void theScaleComesFirst() {  // F15
    LaMarzoccoBleRouteTest t;
    machine.on = false;
    t.cut();
    t.run(60000);
    t.service.publishNetworkState(false, false, false, true);  // The scale is connecting.
    assert(t.ask(true, LaMarzoccoRequestOrigin::SCALE));
    t.run(5000);
    assert(!machine.on && blesim::orders == 0 && host::logged("withdrawn") == 0);
    t.network(false);
    t.run(3000);
    assert(machine.on && blesim::orders == 1);
    assert(t.ask(false, LaMarzoccoRequestOrigin::SCALE));
    t.run(100);  // It starts connecting while the state is being read.
    t.service.publishNetworkState(false, false, false, true);
    t.run(5000);
    assert(machine.on && blesim::called("write order") == 1 && t.waiting() && host::logged("withdrawn") == 1);
    t.network(false);
    t.run(3000);
    assert(!machine.on && !t.waiting());
  }
  static void wifiGoingAwayChangesNothing() {  // F33
    LaMarzoccoBleRouteTest t;
    t.service.publishManualPower(true);
    cloud.reachable = false;
    socketEvent(WEBSOCKET_EVENT_DISCONNECTED);
    t.run(90000);
    assert(t.bluetooth() && t.ask(false));
    t.run(150);
    t.network(false);
    t.run(3000);
    assert(!machine.on && !t.waiting() && blesim::orders == 1);
  }
  static void anUnansweredOrderIsBounded() {  // F04, F20
    LaMarzoccoBleRouteTest t;
    t.service.publishManualPower(true);
    blesim::faults.absent = true;
    t.cut();
    assert(t.ask(false));
    t.run(20 * 60000);
    assert(!t.waiting() && machine.on && host::logged("standby dropped (manual)") == 1);
    LaMarzoccoBleRouteTest u;
    u.service.publishManualPower(true);
    u.cut();
    u.run(60000);
    blesim::faults.ignoresOrders = true;
    assert(u.ask(false));
    u.run(20 * 60000);
    assert(!u.waiting() && machine.on && blesim::orders >= 1 && blesim::orders <= 4 && u.bluetooth());
  }
  static void aMachineThatReturnsGetsItsOrderSoon() {
    LaMarzoccoBleRouteTest t;
    t.service.publishManualPower(true);
    blesim::faults.absent = true;
    t.cut();
    t.run(600000);  // The waits are the longest by now.
    assert(t.ask(false));
    t.run(1000);
    blesim::faults.absent = false;
    t.run(25000);
    assert(!machine.on && !t.waiting());
  }
  static void theCloudReturnsDuringAnOrder() {  // F22
    for (const bool held : {true, false})
      for (uint32_t after = 0; after <= 10000; after += 250) {
        LaMarzoccoBleRouteTest t;
        t.service.publishManualPower(true);
        blesim::stepMs = 300;  // Slow enough for the cloud to overtake it.
        t.cut();
        t.run(held ? 60000 : 500);
        assert(t.ask(false));
        t.run(after);
        t.reconnect();
        t.run(30000);
        assert(!machine.on && !t.waiting() && blesim::called("write order") + cloudOrders() == 1);
      }
  }
  // Whoever took it first, the other route looks before it repeats it.
  static void anOrderThatChangesRouteIsNotRepeated() {  // F36
    for (const auto &settings : {account(), polling()}) {
      LaMarzoccoBleRouteTest t(settings);
      t.service.publishManualPower(true);
      cloud.dashboard = [] { return machineDashboard(true, 930); };  // It never confirms.
      assert(t.ask(false));
      while (cloudOrders() == 0) t.run(50);
      assert(!machine.on);
      t.cut();
      t.run(120000);
      assert(!t.waiting() && t.bluetooth() && t.status().assumedPower == LaMarzoccoAssumedPower::OFF);
      assert(cloudOrders() == 1 && blesim::orders == 0);
    }
    // The other way round the cloud is read first. What it says is enough when
    // the state was its own; against a Bluetooth state it may be old, and then
    // the order, harmless twice, goes out again.
    for (const auto &[held, obeyed] : {std::pair(false, true), {false, false}, {true, true}, {true, false}}) {
      LaMarzoccoBleRouteTest t;
      t.service.publishManualPower(true);
      t.cut();
      t.run(held ? 60000 : 500);
      blesim::faults.ignoresOrders = !obeyed;
      assert(t.ask(false));
      while (blesim::called(obeyed ? "read answer" : "write order") == 0) t.run(10);
      assert(machine.on != obeyed);
      blesim::faults.absent = true;
      blesim::drop(8);
      t.reconnect();
      t.run(120000);
      assert(!t.waiting() && !machine.on && cloudOrders() == (obeyed && !held ? 0U : 1U));
      assert(t.status().assumedPower == LaMarzoccoAssumedPower::OFF && t.fromCloud());
    }
  }
  static void aBlockedWorkerDelaysItWithinABound() {  // F25
    for (const auto &settings : {account(), polling()})
      for (uint32_t phase = 0; phase < 40000; phase += 500) {
        LaMarzoccoBleRouteTest t(settings);
        t.service.publishManualPower(true);
        cloud.reachable = false;
        cloud.failureMs = 10000;  // A dead DNS or connection, to the limit of a request.
        if (hostSocket != nullptr) socketEvent(WEBSOCKET_EVENT_DISCONNECTED);
        t.run(180000 + phase);
        const size_t requests = cloud.requests.size();
        const bool linked = blesim::link.connected;
        assert(t.ask(false));
        const uint64_t asked = host::nowMs;
        while (machine.on) t.run(50);
        // A request already under way ends first; none starts meanwhile.
        assert(host::nowMs - asked < 14000 && (!linked || cloud.requests.size() == requests));
      }
  }
  bool preset(uint16_t deciC) {
    LaMarzoccoRequest request;
    request.type = LaMarzoccoRequestType::APPLY_MACHINE_SETTINGS;
    request.presetId = 1;
    request.targetDeciC = deciC;
    request.configGeneration = 1;
    return service.queue(request);
  }
  static LaMarzoccoPersistedSettings presets() {
    LaMarzoccoPersistedSettings settings = account();
    settings.options |= LA_MARZOCCO_APPLY_MACHINE_SETTINGS;
    return settings;
  }
  static void theCoffeeTemperature() {
    LaMarzoccoBleRouteTest t(presets());
    t.cut();
    t.run(60000);
    const struct { uint16_t asked, set; unsigned orders; } cases[] = {{915, 915, 1}, {915, 915, 1}, {1040, 1000, 2}};
    for (const auto &c : cases) {
      assert(t.preset(c.asked));
      t.run(5000);
      assert(machine.targetDeciC == c.set && blesim::orders == c.orders);
      assert(t.status().targetDeciC == c.set && t.status().targetValid &&
             t.status().temperatureState == LaMarzoccoTemperatureState::CONFIRMED && !t.service.desiredTemperature_.present);
    }
    assert(machine.on && t.bluetooth() && t.status().assumedPower == LaMarzoccoAssumedPower::ON);
    // Without the machine's own range nothing is sent.
    {
      TaskLockGuard lock(t.service.mux_);
      t.service.bleRecord_.targetMinDeciC = t.service.bleRecord_.targetMaxDeciC = 0;
      t.service.published_.targetMinDeciC = t.service.published_.targetMaxDeciC = 0;
    }
    assert(t.preset(900));
    t.run(20 * 60000);
    assert(machine.targetDeciC == 1000 && blesim::orders == 2 && !t.service.desiredTemperature_.present);
  }
  static void aShotStopsTheTemperature() {
    for (uint32_t after = 0; after <= 700; after += 50) {
      LaMarzoccoBleRouteTest t(presets());
      t.cut();
      t.run(60000);
      assert(t.preset(915));
      t.run(after);
      const unsigned written = blesim::called("write order");
      outboundShotActive.store(true);
      t.service.publishNetworkState(false, false, true, false);
      t.run(60000);
      assert(blesim::called("write order") == written);
      outboundShotActive.store(false);
      t.network(false);
      t.run(60000);  // A preset is still wanted after the shot.
      assert(machine.targetDeciC == 915 && !t.service.desiredTemperature_.present);
    }
  }
  static void theScaleComesBeforeTheTemperature() {
    LaMarzoccoBleRouteTest t(presets());
    t.cut();
    t.run(60000);
    t.service.publishNetworkState(false, false, false, true);
    assert(t.preset(915));
    t.run(5000);
    assert(blesim::orders == 0 && t.status().temperatureState != LaMarzoccoTemperatureState::RUNNING);
    t.network(false);
    t.run(3000);
    assert(machine.targetDeciC == 915);
  }
  static void aShortDropLeavesThePresetToTheCloud() {  // F37
    LaMarzoccoBleRouteTest t(presets());
    socketEvent(WEBSOCKET_EVENT_DISCONNECTED);
    assert(t.preset(915));
    t.run(60000);
    assert(machine.targetDeciC == 915 && blesim::calls.empty() && !t.service.desiredTemperature_.present);
  }
  // Wi-Fi with no internet: the cloud is tried first, then handed over.
  static void theTemperatureIsHandedOver() {
    for (const bool observing : {true, false}) {
      auto settings = presets();
      if (!observing) settings.options &= ~LA_MARZOCCO_OBSERVE_STATE;
      LaMarzoccoBleRouteTest t(settings);
      assert(t.preset(930));  // The cloud's answer brings the machine's range.
      t.run(5000);
      assert(!t.service.desiredTemperature_.present && blesim::calls.empty());
      cloud.reachable = false;
      if (hostSocket != nullptr) socketEvent(WEBSOCKET_EVENT_DISCONNECTED);
      t.run(500);
      assert(t.preset(915));
      const uint64_t asked = host::nowMs;
      while (machine.targetDeciC != 915 && host::nowMs - asked < 60000) t.run(50);
      assert(host::nowMs - asked < 12000);
      t.run(4000);
      assert(blesim::orders == 1 && !t.service.desiredTemperature_.present);
    }
  }
  // Whatever withdraws a request, no order leaves after it, on any route.
  enum class Withdrawn { SHOT, CLEANING, PADDLE, PERMISSION, ACCOUNT };
  void withdraw(Withdrawn cause, LaMarzoccoPersistedSettings settings, bool wifi) {
    switch (cause) {
      case Withdrawn::SHOT:
        outboundShotActive.store(true);
        service.inhibitCloud();
        service.publishNetworkState(wifi, false, true, false);
        break;
      case Withdrawn::CLEANING: {
        TaskLockGuard lock(service.mux_);
        service.backflush_.observe(MachineBackflushPhase::INACTIVE, 0);
        service.backflush_.observe(MachineBackflushPhase::AWAITING, 0);
        assert(service.backflush_.status().busy());
        break;
      }
      case Withdrawn::PADDLE: service.withdrawAutomaticStandby(); break;
      case Withdrawn::PERMISSION:
        settings.options &= ~(LA_MARZOCCO_SHUTDOWN_WITH_SCALE | LA_MARZOCCO_APPLY_MACHINE_SETTINGS);
        settings.standbyWhenIdle = false;
        service.publishManualPower(false);
        service.publishConfig(settings, 2);
        break;
      case Withdrawn::ACCOUNT: service.publishConfig({}, 2); break;
    }
  }
  static unsigned sent() {
    return cloudOrders() + requested("POST CoffeeMachineSettingCoffeeBoilerTargetTemperature") +
           blesim::called("write order");
  }
  static void nothingLeavesAfterItIsWithdrawn() {
    using Origin = LaMarzoccoRequestOrigin;
    const struct { Withdrawn cause; std::vector<Origin> origins; bool temperature; } cases[] = {
        {Withdrawn::SHOT, {Origin::MANUAL, Origin::SCALE, Origin::AUTO_IDLE, Origin::DOUBLE_FLICK}, false},
        {Withdrawn::CLEANING, {Origin::MANUAL, Origin::SCALE, Origin::AUTO_IDLE, Origin::DOUBLE_FLICK}, false},
        {Withdrawn::PADDLE, {Origin::AUTO_IDLE, Origin::DOUBLE_FLICK}, false},
        {Withdrawn::PERMISSION, {Origin::MANUAL, Origin::SCALE, Origin::AUTO_IDLE, Origin::DOUBLE_FLICK}, true},
        {Withdrawn::ACCOUNT, {Origin::MANUAL, Origin::SCALE, Origin::AUTO_IDLE, Origin::DOUBLE_FLICK}, true}};
    auto settings = presets();
    settings.standbyWhenIdle = true;
    for (const bool overBle : {false, true})
      for (const auto &c : cases) {
        unsigned stopped = 0;
        auto origins = c.origins;
        if (c.temperature) origins.push_back(Origin::AUTO_SHOT);  // Stands for a preset.
        for (const Origin origin : origins)
          for (uint32_t after = 0; after <= 600; after += 50) {
            LaMarzoccoBleRouteTest t(settings);
            t.service.publishManualPower(true, true);
            if (overBle) {
              t.cut();
              t.run(60000);
            }
            assert(origin == Origin::AUTO_SHOT ? t.preset(915) : t.ask(false, origin));
            if (after != 0) t.run(after);  // Even 0 gives the worker one pass.
            const unsigned before = sent();
            stopped += before == 0;
            t.withdraw(c.cause, settings, !overBle);
            t.run(400000);
            assert(sent() == before && !t.waiting() && !t.service.bleOrdering_);
            assert(before != 0 || (machine.on && machine.targetDeciC == 930));
          }
        assert(stopped != 0);
      }
  }
  // A machine already as asked still gets the order when one that was
  // canceled on its way may change it.
  static void anOrderOnItsWayIsAnswered() {  // F36
    LaMarzoccoBleRouteTest t;
    t.service.publishManualPower(true);
    t.cut();
    t.run(60000);
    assert(t.ask(true));
    t.service.desiredPower_.canceledInFlight = true;  // A cloud standby was under way.
    t.run(3000);
    assert(blesim::orders == 1 && machine.on && !t.waiting());
  }
  static void aCommandThatWaitsHoldsNoCloud() {
    LaMarzoccoBleRouteTest t;
    t.service.publishManualPower(true);
    t.cut();
    t.run(60000);
    blesim::faults.ignoresOrders = true;
    assert(t.ask(false));
    t.run(5000);
    assert(blesim::orders == 1 && t.waiting());  // Not confirmed: tried again in a minute.
    t.reconnect();
    t.run(15000);
    assert(t.waiting() && t.service.websocketStatus(false).subscribed);
  }
  // The companion's feed is the cloud's: it takes the state back, and an old
  // OFF of its own is refused, like the controller's own connection.
  static void theCompanionBringsTheCloudBack() {  // F24
    for (const bool agrees : {true, false}) {
      LaMarzoccoBleRouteTest t;
      t.cut();
      t.run(60000);
      assert(t.bluetooth());
      host::onWait = [&t] { t.service.companionPing(true); };
      t.network(true);  // The controller's own way to the cloud stays closed.
      t.service.companionLink(true, true);
      t.service.companionCredentials(t.service.companionOutbox().credentialsGeneration, true);
      t.service.companionUpstream({true, 7, 3000});
      for (int i = 0; i < 30 && t.service.companionRouteStatus().route != LaMarzoccoCompanionRoute::PENDING; ++i) t.run(1000);
      assert(t.service.companionRouteStatus().route == LaMarzoccoCompanionRoute::PENDING);
      cJSON *full = cJSON_Parse(machineDashboard(agrees, 930).c_str());
      assert(t.service.companionState(LaMarzoccoCompanionStateKind::FULL, {7, 0}, full, t.service.companionIngress()));
      cJSON_Delete(full);
      t.run(10000);
      assert(t.service.companionRouteStatus().route == LaMarzoccoCompanionRoute::COMPANION);
      assert(t.status().assumedPower == LaMarzoccoAssumedPower::ON && t.fromCloud() == agrees);
      t.run(70000);
      assert(blesim::link.connected != agrees && t.status().effectiveOn);
      host::onWait = {};
    }
  }
  static void aStandbyWithdrawnWhileTheCloudIsRead() {
    auto settings = account();
    settings.standbyWhenIdle = true;
    LaMarzoccoBleRouteTest t(settings);
    t.cut();
    t.run(500);
    blesim::faults.ignoresOrders = true;
    assert(t.ask(false, LaMarzoccoRequestOrigin::AUTO_IDLE));
    while (blesim::called("write order") == 0) t.run(10);
    blesim::faults.absent = true;
    blesim::drop(8);
    t.reconnect();
    // The paddle moves while the cloud tells what became of that order.
    cloud.meanwhile = [] {
      if (cloud.requests.back() == "GET dashboard" && current->service.powerActive_.load())
        current->service.withdrawAutomaticStandby();
    };
    t.run(120000);
    cloud.meanwhile = nullptr;
    assert(machine.on && !t.waiting() && cloudOrders() == 0);
  }
  static void theLatestRequestWins() {
    for (const bool overBle : {false, true})
      for (uint32_t after = 0; after <= 2000; after += 50) {
        LaMarzoccoBleRouteTest t;
        blesim::faults.obeyMs = after % 100 == 0 ? 0 : 1500;
        t.service.publishManualPower(true);
        if (overBle) {
          t.cut();
          t.run(60000);
        }
        assert(t.ask(false));
        t.run(after);
        assert(t.ask(true));
        t.run(30000);
        assert(machine.on && !t.waiting() && t.status().assumedPower == LaMarzoccoAssumedPower::ON);
      }
  }
  static void anOldRequestExpires() {
    for (const bool overBle : {false, true})
      for (const bool on : {true, false}) {
        LaMarzoccoBleRouteTest t;
        machine.on = !on;
        t.service.publishManualPower(true);
        if (overBle) t.cut();
        t.run(60000);
        t.service.publishNetworkState(!overBle, false, false, true);  // The scale never stops connecting.
        assert(t.ask(on));
        t.run(20 * 60000);
        assert(!t.waiting());
        t.network(!overBle);
        t.run(120000);
        assert(sent() == 0 && machine.on == !on);
      }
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
  Test::aBusyRadioIsNotTheMachinesFault();
  Test::theOwnerCanFreeIt();
  Test::diagnosticsCountWhatHappened();
  Test::theLogTellsALongOutageBriefly();
  Test::anAnswerThatNamesTheMachineIsHidden();
  Test::theAddressIsLearnedAgain();
  Test::aRefusedTokenStopsIt();
  Test::aNeighboursMachineIsLeftForOurs();
  Test::nothingStartsDuringAShot();
  Test::aShotStopsLookingForTheMachine();
  Test::anAgreeingCloudTakesTheStateBack();
  Test::anOldOffIsNeverInstalled();
  Test::aDisagreementThatEndsIsForgotten();
  Test::anOnThatLastsIsAccepted();
  Test::bluetoothLostWhileTheyDiffer();
  Test::aShotWaitsForTheAnswer();
  Test::offlineWithTheCloudUpIsAsToday();
  Test::theWakeGesture();
  Test::theScaleFollowsTheMachine();
  Test::theDoubleFlickTurnsItOff();
  Test::supervisedBackflushWaitsForTheCloud();
  Test::theSetupNetwork();
  Test::aStartWithoutWifi();
  Test::turningItOffClosesTheLink();
  Test::anUpdateTakesTheRadio();
  Test::ordersGoOverBluetooth();
  Test::anOrderOpensTheLinkAtOnce();
  Test::aShotStopsAnOrder();
  Test::aRinseHoldsAnOrder();
  Test::theScaleComesFirst();
  Test::wifiGoingAwayChangesNothing();
  Test::anUnansweredOrderIsBounded();
  Test::aMachineThatReturnsGetsItsOrderSoon();
  Test::theCloudReturnsDuringAnOrder();
  Test::anOrderThatChangesRouteIsNotRepeated();
  Test::aBlockedWorkerDelaysItWithinABound();
  Test::theCoffeeTemperature();
  Test::aShotStopsTheTemperature();
  Test::theScaleComesBeforeTheTemperature();
  Test::theTemperatureIsHandedOver();
  Test::aShortDropLeavesThePresetToTheCloud();
  Test::nothingLeavesAfterItIsWithdrawn();
  Test::anOrderOnItsWayIsAnswered();
  Test::aStandbyWithdrawnWhileTheCloudIsRead();
  Test::theCompanionBringsTheCloudBack();
  Test::aCommandThatWaitsHoldsNoCloud();
  Test::theLatestRequestWins();
  Test::anOldRequestExpires();
  Test::whatKeepsItOff();
}
