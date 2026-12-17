// The scale client beside another client of the radio: when it waits, when it
// wins and when the radio is free again.
#define main() unusedMain = 0; void nimbleClientMain()
#include "nimble_client_test.cpp"
#undef main

namespace {
struct NimbleRadioTurnTest {
  using Client = NimbleScaleClient;
  using Base = NimbleScaleClientTest;
  Client c{false};

  NimbleRadioTurnTest() {
    Base::resetHost();
    bleLeaseReset();
    testConnectStatus = testGattDiscoveryStatus = 0;
    testDiscoveryActive = true;
  }
  void run(uint32_t ms) {
    for (uint32_t elapsed = 0; elapsed < ms; elapsed += 10) {
      (void)c.poll();
      testNowMs += 10;
    }
    (void)c.poll();
  }
  bool search() {
    return c.startScan(nullptr, false, BLE_SCAN_BALANCED_INTERVAL, BLE_SCAN_BALANCED_WINDOW, false);
  }
  static bool discovering() { return testPending(TestProcedureKind::Discovery); }
  // Whether another client could connect right now; gives the turn back.
  static bool radioFree() {
    const BleLease lease = bleLeaseTryAcquire(false);
    if (lease == 0) bleLeaseWithdraw();
    bleLeaseRelease(lease);
    return lease != 0;
  }
  void startConnecting() {
    CHECK(search() && discovering());
    Base::advertise(c, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND);
    (void)c.poll();
    CHECK(c.state_ == Client::State::Connecting && !radioFree());
  }

  static void aSearchWaitsForItsTurn() {
    NimbleRadioTurnTest t;
    const BleLease other = bleLeaseTryAcquire(false);
    const unsigned procedures = testRadioProcedures;
    CHECK(t.search());
    t.run(3000);
    // "Later" is no failure: the search stands, with nothing sent or counted.
    CHECK(t.c.isScanning() && t.c.state_ == Client::State::Scanning);
    CHECK(testRadioProcedures == procedures && t.c.lastReason() == ScaleDisconnectReason::NONE);
    CHECK(t.c.scanStarts_ == 1 && t.c.backoffCount_ == 0);
    CHECK(t.search() && t.c.scanStarts_ == 1);
    bleLeaseRelease(other);
    t.run(10);
    CHECK(discovering() && t.c.isScanning() && t.c.scanStarts_ == 1);
  }
  static void theSearchLendsTheRadio() {  // F01
    NimbleRadioTurnTest t;
    CHECK(t.search());
    t.run(1000);
    const auto enteredAt = t.c.stateEnteredAtMs_;
    const auto startedAt = t.c.scanStartedAt_;
    for (int turn = 0; turn < 3; ++turn) {
      CHECK(bleLeaseTryAcquire(false) == 0);
      t.run(10);
      CHECK(!discovering() && t.c.isScanning());
      const BleLease other = bleLeaseTryAcquire(false);
      CHECK(other != 0);
      t.run(5000);
      CHECK(!discovering() && t.c.isScanning());
      bleLeaseRelease(other);
      t.run(10);
      CHECK(discovering());
    }
    CHECK(t.c.state_ == Client::State::Scanning && t.c.stateEnteredAtMs_ == enteredAt &&
          t.c.scanStartedAt_ == startedAt && t.c.scanStarts_ == 1 && t.c.scanRestarts_ == 0 &&
          t.c.backoffCount_ == 0 && t.c.lastReason() == ScaleDisconnectReason::NONE);
    Base::advertise(t.c, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND);
    (void)t.c.poll();
    CHECK(t.c.state_ == Client::State::Connecting);
  }
  static void aScaleInSightKeepsTheRadio() {  // F02
    NimbleRadioTurnTest t;
    CHECK(t.search());
    Base::advertise(t.c, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND);
    CHECK(bleLeaseTryAcquire(false) == 0);
    (void)t.c.poll();
    CHECK(t.c.state_ == Client::State::Connecting && bleLeaseTryAcquire(false) == 0);
    testConnectOutcome(testTake(TestProcedureKind::Connect), BLE_HS_ETIMEOUT, 0xffff);
    CHECK(bleLeaseTryAcquire(false) != 0);
  }
  static void aLateAdvertisementAfterThePauseIsIgnored() {  // F02
    NimbleRadioTurnTest t;
    CHECK(t.search());
    const TestProcedure discovery = testFind(TestProcedureKind::Discovery);
    const uint32_t seen = t.c.scanOperationId_;
    CHECK(bleLeaseTryAcquire(false) == 0);
    (void)t.c.poll();
    CHECK(!discovering() && t.c.scanOperationId_ != seen);
    ble_gap_event late = {};
    late.type = BLE_GAP_EVENT_DISC;
    testGap(discovery, late);
    (void)t.c.poll();
    CHECK(t.c.isScanning() && !t.c.acquisitionHeld_ && !testPending(TestProcedureKind::Connect));
  }
  static void aRequestNobodyServesExpires() {  // F03
    NimbleRadioTurnTest t;
    CHECK(t.search());
    CHECK(bleLeaseTryAcquire(false) == 0);
    testNowMs += kBleLeaseRequestMs;  // The scale's worker was busy meanwhile.
    const unsigned procedures = testRadioProcedures;
    t.run(100);
    CHECK(discovering() && testRadioProcedures == procedures);
  }
  static void aPauseDuringTheBackoff() {
    NimbleRadioTurnTest t;
    t.startConnecting();
    testConnectOutcome(testTake(TestProcedureKind::Connect), BLE_HS_ETIMEOUT, 0xffff);
    (void)t.c.poll();
    CHECK(t.c.state_ == Client::State::Backoff && discovering());
    CHECK(bleLeaseTryAcquire(false) == 0);
    (void)t.c.poll();
    const BleLease other = bleLeaseTryAcquire(false);
    CHECK(other != 0 && !discovering());
    t.run(5000);
    CHECK(t.c.state_ == Client::State::Scanning && !discovering());
    bleLeaseRelease(other);
    t.run(10);
    CHECK(discovering());
  }
  static void aWaitingSearchCanEnd() {
    NimbleRadioTurnTest t;
    const BleLease other = bleLeaseTryAcquire(false);
    const unsigned procedures = testRadioProcedures;
    CHECK(t.search());
    t.c.disconnect();
    CHECK(!t.c.isScanning() && testRadioProcedures == procedures);
    bleLeaseRelease(other);
    t.run(1000);
    CHECK(!discovering() && radioFree());
  }
  static void aLeakedTurnDoesNotStopTheSearch() {  // F43
    NimbleRadioTurnTest t;
    CHECK(bleLeaseTryAcquire(false) != 0);
    CHECK(t.search());
    t.run(kBleFirmLeaseMs - 10);
    CHECK(!discovering());
    t.run(20);
    CHECK(discovering());
  }
  static void aConnectionFreesTheRadioFromItsCallback() {
    NimbleRadioTurnTest t;
    t.startConnecting();
    TestProcedure &link = testFind(TestProcedureKind::Connect);
    link.connected = true;
    link.connHandle = 1;
    const TestProcedure established = link;
    testConnectOutcome(established, 0, 1);
    CHECK(radioFree());  // The worker has not run yet.
  }
  static void everyFailedAttemptFreesTheRadio() {
    {
      NimbleRadioTurnTest t;
      t.startConnecting();
      testConnectOutcome(testTake(TestProcedureKind::Connect), BLE_HS_ETIMEOUT, 0xffff);
      CHECK(radioFree());
    }
    {
      NimbleRadioTurnTest t;  // Lost while it was being established (0x3E), until it gives up.
      t.startConnecting();
      for (uint16_t handle = 1; handle <= 4; ++handle) {
        CHECK(!radioFree());
        TestProcedure &link = testFind(TestProcedureKind::Connect);
        link.connected = true;
        link.connHandle = handle;
        testDisconnect(handle, BLE_HS_HCI_ERR(BLE_ERR_CONN_ESTABLISHMENT));
      }
      CHECK(radioFree());
    }
    {
      NimbleRadioTurnTest t;  // Canceled by its own limit, and the host answers later.
      t.startConnecting();
      t.run(3000);
      CHECK(t.c.linkCleanupPending() && !radioFree());
      testConnectOutcome(testTake(TestProcedureKind::Connect), BLE_HS_EAPP, 0xffff);
      CHECK(radioFree());
    }
    {
      NimbleRadioTurnTest t;  // The host never answers.
      t.startConnecting();
      t.run(kBleFirmLeaseMs);
      CHECK(radioFree());
    }
    {
      NimbleRadioTurnTest t;  // The host refuses to start.
      testConnectStatus = BLE_HS_EBUSY;
      CHECK(t.search());
      Base::advertise(t.c, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND);
      (void)t.c.poll();
      CHECK(t.c.state_ == Client::State::Backoff && t.c.connectionFailures_ == 1);
      t.c.disconnect();
      CHECK(radioFree());
    }
    {
      NimbleRadioTurnTest t;  // The client goes away in the middle.
      t.startConnecting();
    }
    CHECK(radioFree());
  }
  static void runAll() {
    aSearchWaitsForItsTurn();
    theSearchLendsTheRadio();
    aScaleInSightKeepsTheRadio();
    aLateAdvertisementAfterThePauseIsIgnored();
    aRequestNobodyServesExpires();
    aPauseDuringTheBackoff();
    aWaitingSearchCanEnd();
    aLeakedTurnDoesNotStopTheSearch();
    aConnectionFreesTheRadioFromItsCallback();
    everyFailedAttemptFreesTheRadio();
  }
};
}  // namespace

int main() { NimbleRadioTurnTest::runAll(); }
