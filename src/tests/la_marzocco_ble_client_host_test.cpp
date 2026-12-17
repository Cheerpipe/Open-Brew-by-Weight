// The machine's Bluetooth client against a simulated host, radio and machine.
#define OPEN_BREW_BY_WEIGHT_HOST_TEST
#include <esp_timer.h>
#include "la_marzocco_ble_sim.h"
#include "../../idf/components/OpenBrewByWeightBleRuntime/OpenBrewByWeightBleLease.cpp"
#include "machine/OpenBrewByWeightLaMarzoccoBle.cpp"

using namespace openbrewbyweight;

static uint64_t nowMs = 0xfffff000U;  // Across the clock's wraparound.
uint32_t millis() { return static_cast<uint32_t>(nowMs); }
uint32_t micros() { return static_cast<uint32_t>(nowMs * 1000); }
int64_t esp_timer_get_time() { return static_cast<int64_t>(nowMs * 1000); }
static unsigned wakes = 0;

struct Client {
  OpenBrewByWeightLaMarzoccoBle ble;
  static constexpr LaMarzoccoBleAddress address = {{1, 2, 3, 4, 5, 6}, 0, 1};

  Client() {
    nowMs += 100000;
    machine = {};
    blesim::reset();
    powerBleSleeping.store(false);
    powerBleClientBusy.store(false);
    wakes = 0;
    ble.begin([] { ++wakes; });
  }
  ~Client() {
    blesim::hostReset();
    ble.service();
    assert(ble.state() == State::IDLE && !powerBleClientBusy.load());
  }
  static std::string token() { return machine.token; }
  bool open(uint32_t turnLimitMs = 10000) { return ble.open(address, token().c_str(), turnLimitMs); }
  void run(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i += 10) {
      nowMs += 10;
      blesim::pump();
      ble.service();
    }
  }
  // Runs until the state is reached, and tells how long it took.
  uint32_t until(State state, uint32_t limitMs = 60000) {
    const uint64_t from = nowMs;
    while (ble.state() != state) {
      assert(nowMs - from <= limitMs);
      run(10);
    }
    return static_cast<uint32_t>(nowMs - from);
  }
  void connect() {
    assert(open());
    (void)until(State::READY);
    assert(ble.lastError() == Error::NONE);
  }
  void ended(Error error) {
    (void)until(State::IDLE);
    if (ble.lastError() != error) std::fprintf(stderr, "ended as %s\n", laMarzoccoBleErrorName(ble.lastError()));
    assert(ble.lastError() == error && radioFree() && !powerBleClientBusy.load());
  }
  static bool radioFree() {
    const BleLease lease = bleLeaseTryAcquire(true);
    bleLeaseRelease(lease);
    return lease != 0;
  }
};

static void aWholeSession() {
  Client c;
  assert(c.ble.state() == State::IDLE && !c.ble.readPower() && !c.ble.orderPower(true));
  c.connect();
  assert(wakes != 0 && powerBleClientBusy.load() && Client::radioFree());
  assert(c.ble.power() == LaMarzoccoPowerState::ON);  // Proven by a reading, not by the link.
  assert(!c.open());
  machine.on = false;
  assert(c.ble.readPower() && c.ble.state() == State::BUSY && !c.ble.readPower());
  (void)c.until(State::READY);
  assert(c.ble.power() == LaMarzoccoPowerState::OFF);
  assert(c.ble.orderPower(true));
  (void)c.until(State::READY);
  // F17: the answer proves nothing and the state stays as it was read.
  assert(machine.on && c.ble.power() == LaMarzoccoPowerState::OFF);
  assert(std::strstr(c.ble.orderAnswer(), "power on") != nullptr);
  assert(c.ble.orderBrewTarget(945) && !c.ble.orderBrewTarget(930));
  (void)c.until(State::READY);
  assert(!c.ble.orderBrewTarget(1200) && c.ble.state() == State::READY);
  assert(c.ble.readBrewTarget());
  (void)c.until(State::READY);
  assert(c.ble.brewTargetDeciC() == 945 && blesim::orders == 2);
  c.ble.close();
  c.ended(Error::NONE);
  c.connect();  // And again.
}

static void itWaitsForTheRadio() {  // F39
  Client c;
  powerBleSleeping.store(true);
  assert(c.open());
  c.run(1000);
  assert(powerBleClientBusy.load() && c.ble.state() == State::WAITING_TURN && blesim::calls.empty());
  powerBleSleeping.store(false);
  const BleLease scale = bleLeaseTryAcquire(true);
  c.run(1000);
  assert(bleLeaseYieldWanted(scale) && blesim::calls.empty());
  bleLeaseRelease(scale);
  c.run(10);
  assert(c.ble.state() == State::CONNECTING && blesim::called("connect") == 1);
}
static void aBusyRadioEndsTheWait() {  // F03
  Client c;
  const BleLease scale = bleLeaseTryAcquire(false);
  assert(scale != 0 && c.open(2000));
  const uint32_t waited = c.until(State::IDLE);
  assert(waited == 2000 && c.ble.lastError() == Error::RADIO_BUSY && blesim::calls.empty());
  assert(!bleLeaseYieldWanted(scale));
  bleLeaseRelease(scale);
  // Given up by its caller.
  const BleLease again = bleLeaseTryAcquire(true);
  assert(c.open());
  c.ble.close();
  assert(c.ble.state() == State::IDLE && !bleLeaseYieldWanted(again));
  bleLeaseRelease(again);
}
static void anAbsentMachine() {  // F04
  Client c;
  blesim::faults.absent = true;
  assert(c.open());
  const uint32_t took = c.until(State::IDLE);
  assert(took <= la_marzocco_timing::kBleConnectLimitMs && c.ble.lastError() == Error::CONNECT_FAILED);
  c.ended(Error::CONNECT_FAILED);
}
static void anAttemptThatNeverEnds() {  // F05, F06
  Client c;
  blesim::faults.silentAttempt = true;
  assert(c.open());
  const uint32_t took = c.until(State::CLOSING);
  assert(took == la_marzocco_timing::kBleConnectLimitMs && blesim::called("cancel") == 1);
  // The scale has the radio back although nobody returned the turn.
  c.run(kBleFirmLeaseMs - la_marzocco_timing::kBleConnectLimitMs);
  assert(Client::radioFree());
  (void)c.until(State::LOST);
  c.ended(Error::CONNECT_TIMEOUT);
  assert(blesim::called("find") == 1 && blesim::called("connect") == 1);
}
static void aLateCloseLeavesTheScalesAttemptAlone() {
  Client c;
  blesim::faults.silentAttempt = true;
  assert(c.open());
  c.run(1000);
  nowMs += kBleFirmLeaseMs;  // The worker was busy and the turn ended by itself.
  const BleLease scale = bleLeaseTryAcquire(true);
  assert(scale != 0);
  c.ble.service();
  assert(c.ble.state() == State::CLOSING && blesim::called("cancel") == 0);
  bleLeaseRelease(scale);
}
static void aSlowLongAnswerIsNotSilence() {
  Client c;
  c.connect();
  blesim::stepMs = 500;  // Every packet well within the limit, the whole answer beyond it.
  assert(c.ble.readBrewTarget());
  c.run(5000);
  assert(c.ble.state() == State::READY && c.ble.brewTargetDeciC() == machine.targetDeciC);
}
static void aConnectionThatArrivesLate() {  // F07
  for (const bool whileClosing : {true, false}) {
    Client c;
    blesim::faults.silentAttempt = true;
    assert(c.open());
    (void)c.until(whileClosing ? State::CLOSING : State::IDLE);
    if (whileClosing) c.run(1000);
    blesim::connectEvent(0);
    c.run(500);
    assert(c.ble.state() == State::IDLE && !blesim::link.connected);
    assert(blesim::called("terminate") == 1 && blesim::called("discover") == 0);
  }
}
static void theHostRefuses() {  // F21
  Client c;
  blesim::faults.connectStatus = BLE_HS_ENOMEM;
  (void)c.open();
  assert(c.ble.state() == State::IDLE && c.ble.lastError() == Error::NO_MEMORY);
  blesim::faults.connectStatus = BLE_HS_EBUSY;
  (void)c.open();
  c.ended(Error::CONNECT_FAILED);
  blesim::faults.connectStatus = 0;
  blesim::faults.requestStatus = BLE_HS_ENOMEM;
  assert(c.open());
  c.ended(Error::NO_MEMORY);
  assert(!blesim::link.connected);
}
static void theTokenIsRefused() {  // F16
  Client c;
  const std::string other(64, 'b');
  assert(c.ble.open(Client::address, other.c_str(), 1000));
  c.ended(Error::TOKEN_REFUSED);
  assert(blesim::called("write setting") == 0);
  for (const char *bad : {"", "a\nb"}) assert(!c.ble.open(Client::address, bad, 1000));
  LaMarzoccoBleAddress unknown;
  assert(!c.ble.open(unknown, other.c_str(), 1000));
}
static void aBusyTaskIsNotARefusal() {
  // The client's task stops for longer than the whole check, at any moment of
  // it, as when attempts of the cloud block it, one after another.
  for (uint32_t after = 0; after < 3000; after += 10) {
    Client c;
    assert(c.open());
    while (blesim::called("write token") == 0) c.run(10);
    c.run(after);
    for (unsigned attempt = 0; attempt < 2; ++attempt) {
      for (uint32_t blocked = 0; blocked < 4000; blocked += 10) {
        nowMs += 10;
        blesim::pump();
      }
      c.ble.service();
    }
    while (c.ble.state() != State::READY && c.ble.state() != State::IDLE) c.run(10);
    assert(c.ble.lastError() == Error::NONE || c.ble.lastError() == Error::NO_ANSWER);
  }
  // Stopped after being told "not yet" twice: it asks again before giving up.
  Client c;
  blesim::faults.tokenChecks = 3;
  assert(c.open());
  while (blesim::called("read token") < 2) c.run(10);
  c.run(blesim::stepMs);
  nowMs += 4000;
  (void)c.until(State::READY);
}
static void theAttemptAfterARefusalStartsClean() {
  // Whatever the refusal interrupted, nothing is read before it is found.
  for (uint32_t stepMs = 50; stepMs < 200; stepMs += 10) {
    Client c;
    blesim::stepMs = stepMs;
    assert(c.ble.open(Client::address, std::string(64, 'b').c_str(), 1000));
    c.ended(Error::TOKEN_REFUSED);
    blesim::calls.clear();
    assert(c.open());
    while (blesim::called("write token") == 0) {
      c.run(10);
      assert(blesim::called("read token") == 0);
    }
    (void)c.until(State::READY);
  }
}
static void anotherDeviceAtThatAddress() {
  Client c;
  blesim::faults.withoutCharacteristics = true;
  assert(c.open());
  c.ended(Error::UNSUPPORTED);
  assert(blesim::called("write token") == 0);  // The token is never given to it.
}
static void noAnswerAtAnyStep() {
  // Discovery, token write and reads, first reading: each ends on its limit.
  for (unsigned request = 1; request <= 6; ++request) {
    Client c;
    blesim::faults.unanswered = request;
    assert(c.open());
    c.ended(Error::NO_ANSWER);
    assert(!blesim::link.connected);
  }
  for (const bool order : {false, true}) {
    Client c;
    c.connect();
    blesim::faults.unanswered = blesim::requests + 1;
    const uint64_t from = nowMs;
    assert(order ? c.ble.orderPower(false) : c.ble.readPower());
    c.ended(Error::NO_ANSWER);
    assert(nowMs - from < la_marzocco_timing::kBleStepMs + 200);
  }
}
static void onlyAKnownModeIsAReading() {  // F18
  for (const std::string &answer : {std::string("\"EcoMode\""), std::string("null"), std::string(1, '\0'),
                                    std::string(513, 'x'), std::string("\"StandB")}) {
    Client c;
    c.connect();
    blesim::faults.answer = answer;
    assert(c.ble.readPower());
    c.ended(Error::BAD_ANSWER);
    assert(c.ble.power() == LaMarzoccoPowerState::ON);
  }
  Client c;
  c.connect();
  blesim::faults.answer = "[{\"id\":\"CoffeeBoiler1\"}]";
  assert(c.ble.readBrewTarget());
  c.ended(Error::BAD_ANSWER);
  assert(c.ble.brewTargetDeciC() == 0);
}
static void aLateAnswerIsIgnored() {  // F08
  Client c;
  c.connect();
  blesim::stepMs = la_marzocco_timing::kBleStepMs + 20;
  blesim::faults.silentClose = true;
  machine.on = false;
  assert(c.ble.readPower());
  (void)c.until(State::CLOSING);
  c.run(1000);  // The answer arrives while the link is being closed.
  assert(c.ble.state() == State::CLOSING && c.ble.power() == LaMarzoccoPowerState::ON);
  assert(blesim::called("read setting") == 1);
}
static void theLinkDropsInEachState() {  // F10
  for (const State state : {State::PREPARING, State::AUTHENTICATING, State::READY, State::BUSY, State::CLOSING}) {
    Client c;
    blesim::faults.silentClose = true;
    if (state == State::READY || state == State::BUSY || state == State::CLOSING) c.connect();
    else assert(c.open());
    if (state == State::BUSY) assert(c.ble.readPower());
    if (state == State::CLOSING) c.ble.close();
    (void)c.until(state);
    blesim::drop(0x208);
    c.run(10);
    assert(c.ble.state() == State::IDLE && Client::radioFree());
    assert(c.ble.lastError() == (state == State::CLOSING ? Error::NONE : Error::LINK_LOST));
    c.run(1000);
    blesim::faults.silentClose = false;
    c.connect();
  }
}
static void theHostResetsInEachState() {  // F09
  for (const State state : {State::WAITING_TURN, State::CONNECTING, State::PREPARING, State::AUTHENTICATING,
                            State::READY, State::BUSY, State::CLOSING, State::LOST}) {
    Client c;
    blesim::faults.silentClose = state == State::CLOSING || state == State::LOST;
    const BleLease scale = state == State::WAITING_TURN ? bleLeaseTryAcquire(false) : 0;
    assert(c.open());
    if (state >= State::READY) (void)c.until(State::READY);
    if (state == State::BUSY) assert(c.ble.readPower());
    if (state >= State::CLOSING) c.ble.close();
    (void)c.until(state);
    blesim::hostReset();
    c.run(10);
    assert(c.ble.state() == State::IDLE && c.ble.lastError() == Error::HOST_RESET);
    bleLeaseRelease(scale);
    blesim::hostReady();
    c.run(1000);
    blesim::faults.silentClose = false;
    c.connect();
  }
}
static void aCloseTheHostNeverConfirms() {  // F06
  Client c;
  c.connect();
  blesim::faults.silentClose = true;
  c.ble.close();
  (void)c.until(State::LOST);
  c.run(100);
  // Still there when looked up: asked to close again, and not forgotten.
  assert(c.ble.state() == State::LOST && !c.open() && blesim::called("find") == 1);
  blesim::faults.silentClose = false;
  c.ended(Error::NONE);
  assert(!blesim::link.connected);
}
static void theMachineCannotSpeedUpTheLink() {
  Client c;
  c.connect();
  for (const int type : {BLE_GAP_EVENT_CONN_UPDATE_REQ, BLE_GAP_EVENT_L2CAP_UPDATE_REQ}) {
    ble_gap_upd_params wished = {6, 12, 0, 100, 0, 0}, reply = wished;
    ble_gap_event event = {};
    event.type = type;
    event.conn_update_req = {&wished, type == BLE_GAP_EVENT_CONN_UPDATE_REQ ? &reply : nullptr, 1};
    assert(blesim::link.callback(&event, blesim::link.argument) == 0);
    const auto &applied = type == BLE_GAP_EVENT_CONN_UPDATE_REQ ? reply : wished;
    assert(applied.itvl_min == 80 && applied.itvl_max == 80 && applied.latency == 0);
  }
}

int main() {
  initJsonParser();
  aWholeSession();
  itWaitsForTheRadio();
  aBusyRadioEndsTheWait();
  anAbsentMachine();
  anAttemptThatNeverEnds();
  aLateCloseLeavesTheScalesAttemptAlone();
  aSlowLongAnswerIsNotSilence();
  aConnectionThatArrivesLate();
  theHostRefuses();
  theTokenIsRefused();
  aBusyTaskIsNotARefusal();
  theAttemptAfterARefusalStartsClean();
  anotherDeviceAtThatAddress();
  noAnswerAtAnyStep();
  onlyAKnownModeIsAReading();
  aLateAnswerIsIgnored();
  theLinkDropsInEachState();
  theHostResetsInEachState();
  aCloseTheHostNeverConfirms();
  theMachineCannotSpeedUpTheLink();
}
