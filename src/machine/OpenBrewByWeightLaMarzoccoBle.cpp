#include "OpenBrewByWeightLaMarzoccoBle.h"

#include "OpenBrewByWeightJsonArena.h"
#include "OpenBrewByWeightLaMarzoccoBleProtocol.h"
#include "OpenBrewByWeightLaMarzoccoTiming.h"
#include "OpenBrewByWeightPowerManagement.h"
#include "OpenBrewByWeightPsram.h"
#include "OpenBrewByWeightTaskMutex.h"

#include <OpenBrewByWeightClock.h>
#include <OpenBrewByWeightBleLease.h>
#include <OpenBrewByWeightBleRuntime.h>
#include <freertos/FreeRTOS.h>
#include <host/ble_gap.h>
#include <host/ble_gatt.h>
#include <host/ble_hs.h>

#include <atomic>
#include <bit>
#include <cstring>
#include <new>

namespace openbrewbyweight {

using namespace la_marzocco_ble;
using State = LaMarzoccoBleState;
using Error = LaMarzoccoBleError;
namespace timing = la_marzocco_timing;

// The link is slow on purpose: 100 ms between exchanges leaves the radio to
// everyone else, and no reply of the machine is ever urgent.
static constexpr uint16_t kLinkIntervalUnits = 80;       // 1.25 ms each.
static constexpr uint16_t kLinkSupervisionUnits = 400;   // 10 ms each.
static constexpr uint16_t kConnectScanIntervalUnits = 160, kConnectScanWindowUnits = 80;  // 0.625 ms.

struct OpenBrewByWeightLaMarzoccoBle::Workspace {
  uint8_t answer[kAnswerCapacity + 1];
  char token[LA_MARZOCCO_BLE_TOKEN_CAPACITY];
};

namespace {

constexpr uint16_t kNoHandle = BLE_HS_CONN_HANDLE_NONE;
constexpr size_t kCharacteristics = static_cast<size_t>(Characteristic::COUNT);

portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;
// Shared with the host task, under gMux. Callbacks carry the number of the
// attempt or request they belong to: one that has ended is ignored.
struct Mailbox {
  char wantedSerial[LA_MARZOCCO_SERIAL_CAPACITY] = {};
  LaMarzoccoBleAddress found;
  OpenBrewByWeightLaMarzoccoBle::Heard heard;
  uint32_t attempt = 0, request = 0;  // 0: none.
  int32_t linkCode = 0, requestStatus = 0;
  uint8_t *answer = nullptr;
  uint16_t handle = kNoHandle;
  uint16_t values[kCharacteristics] = {};
  uint16_t length = 0;
  bool connected = false, ended = false, answered = false, closing = false;
  bool byService = false, named = false;
} gMail OBBW_GUARDED_BY(gMux);
uint32_t gLastNumber = 0;            // Client task only.
std::atomic<BleLease> gTurn{0};      // Returned from callbacks too.
std::atomic<void (*)()> gWake{nullptr};

uint32_t numberOf(void *arg) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(arg)); }
void *argument(uint32_t number) { return std::bit_cast<void *>(static_cast<uintptr_t>(number)); }
uint32_t nextNumber() {
  if (++gLastNumber == 0) ++gLastNumber;
  return gLastNumber;
}
void wake() {
  if (auto notify = gWake.load(std::memory_order_acquire)) notify();
}
bool reached(uint32_t now, uint32_t since, uint32_t ms) { return now - since >= ms; }

// Host task. Runs for every advertisement while an address is wanted.
void onAdvertisement(const OpenBrewByWeightBleAdvertisement &advertisement) {
  const bool machine = advertisesService(advertisement.data, advertisement.length);
  portENTER_CRITICAL(&gMux);
  ++gMail.heard.all;
  if (machine) {
    ++gMail.heard.machines;
    gMail.heard.rssi = advertisement.rssi;
  }
  const bool named = advertisesMachine(advertisement.name, advertisement.nameLength, gMail.wantedSerial);
  if (!gMail.named && (named || (machine && gMail.byService && advertisement.nameLength == 0 && !gMail.found.known))) {
    std::memcpy(gMail.found.value, advertisement.address, sizeof(gMail.found.value));
    gMail.found.type = advertisement.addressType;
    gMail.found.known = 1;
    gMail.named = named;
  }
  portEXIT_CRITICAL(&gMux);
}

// Host task. The turn goes back here, not from the client: whatever keeps its
// task busy must not keep the radio from others.
int onLink(ble_gap_event *event, void *arg) {
  const uint32_t number = numberOf(arg);
  switch (event->type) {
    case BLE_GAP_EVENT_CONNECT: {
      const bool connected = event->connect.status == 0;
      portENTER_CRITICAL(&gMux);
      const bool current = number == gMail.attempt;
      const bool unwanted = !current || gMail.closing;
      if (current) {
        gMail.connected = connected;
        gMail.ended = !connected;
        gMail.handle = connected ? event->connect.conn_handle : kNoHandle;
        gMail.linkCode = event->connect.status;
      }
      portEXIT_CRITICAL(&gMux);
      if (current) bleLeaseRelease(gTurn.exchange(0));
      // Nobody waits for it any more, or it connected while it was being
      // canceled: closed here, however busy the client's task is.
      if (connected && unwanted) (void)ble_gap_terminate(event->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
      break;
    }
    case BLE_GAP_EVENT_DISCONNECT: {
      portENTER_CRITICAL(&gMux);
      const bool current = number == gMail.attempt;
      if (current) {
        gMail.connected = false;
        gMail.ended = true;
        gMail.handle = kNoHandle;
        gMail.linkCode = event->disconnect.reason;
      }
      portEXIT_CRITICAL(&gMux);
      if (current) bleLeaseRelease(gTurn.exchange(0));
      break;
    }
    case BLE_GAP_EVENT_CONN_UPDATE_REQ:
    case BLE_GAP_EVENT_L2CAP_UPDATE_REQ: {
      // The machine may not make the link any faster. An L2CAP request has no
      // reply of its own: the host applies the very values it passes.
      ble_gap_upd_params *params = event->conn_update_req.self_params != nullptr
          ? event->conn_update_req.self_params
          : const_cast<ble_gap_upd_params *>(event->conn_update_req.peer_params);
      if (params != nullptr) {
        params->itvl_min = params->itvl_max = kLinkIntervalUnits;
        params->latency = 0;
        params->supervision_timeout = kLinkSupervisionUnits;
      }
      return 0;
    }
    default: return 0;
  }
  wake();
  return 0;
}

// A host or ATT error code; 0 for success.
struct GattResult {
  int32_t status;
};

// Marks the running request as answered; false when it is no longer the one.
bool finishRequest(uint32_t number, GattResult result) {
  portENTER_CRITICAL(&gMux);
  const bool current = number == gMail.request;
  if (current) {
    gMail.requestStatus = result.status;
    gMail.answered = true;
    gMail.request = 0;
  }
  portEXIT_CRITICAL(&gMux);
  if (current) wake();
  return current;
}

// Any value but 0 ends a discovery or a long read with no further callback.
int onCharacteristic(uint16_t, const ble_gatt_error *error, const ble_gatt_chr *characteristic, void *arg) {
  const uint32_t number = numberOf(arg);
  if (error->status != 0) {
    (void)finishRequest(number, {error->status == BLE_HS_EDONE ? 0 : error->status});
    return 0;
  }
  if (characteristic->uuid.u.type != BLE_UUID_TYPE_128) return 0;
  const Characteristic found = characteristicFor(characteristic->uuid.u128.value);
  if (found == Characteristic::COUNT) return 0;
  portENTER_CRITICAL(&gMux);
  const bool current = number == gMail.request;
  bool complete = current;
  if (current) gMail.values[static_cast<size_t>(found)] = characteristic->val_handle;
  for (const uint16_t value : gMail.values) complete = complete && value != 0;
  portEXIT_CRITICAL(&gMux);
  if (complete) (void)finishRequest(number, {0});
  return current && !complete ? 0 : BLE_HS_EDONE;
}

int onWritten(uint16_t, const ble_gatt_error *error, ble_gatt_attr *, void *arg) {
  (void)finishRequest(numberOf(arg), {error->status});
  return 0;
}

int onRead(uint16_t, const ble_gatt_error *error, ble_gatt_attr *value, void *arg) {
  const uint32_t number = numberOf(arg);
  if (error->status != 0 || value == nullptr) {
    portENTER_CRITICAL(&gMux);
    const bool some = number == gMail.request && gMail.length != 0;
    portEXIT_CRITICAL(&gMux);
    // A value that fills its last packet ends with one of these two refusals.
    const bool end = error->status == BLE_HS_EDONE ||
        (some && (error->status == BLE_HS_ATT_ERR(BLE_ATT_ERR_INVALID_OFFSET) ||
                  error->status == BLE_HS_ATT_ERR(BLE_ATT_ERR_ATTR_NOT_LONG)));
    (void)finishRequest(number, {end ? 0 : error->status});
    return 0;
  }
  const uint16_t count = OS_MBUF_PKTLEN(value->om);
  portENTER_CRITICAL(&gMux);
  const bool current = number == gMail.request && gMail.answer != nullptr;
  const bool fits = current && value->offset == gMail.length && gMail.length + count <= kAnswerCapacity;
  if (fits) {
    (void)os_mbuf_copydata(value->om, 0, count, gMail.answer + gMail.length);
    gMail.length = static_cast<uint16_t>(gMail.length + count);
  }
  portEXIT_CRITICAL(&gMux);
  if (current && !fits) (void)finishRequest(number, {BLE_HS_EMSGSIZE});
  return fits ? 0 : BLE_HS_EDONE;
}

}  // namespace

const char *laMarzoccoBleStateName(State state) {
  static constexpr const char *names[] = {"idle", "waiting_radio", "connecting", "preparing", "authenticating",
                                          "ready", "busy", "closing", "lost"};
  return names[static_cast<uint8_t>(state)];
}

const char *laMarzoccoBleErrorName(Error error) {
  static constexpr const char *names[] = {"none", "radio_busy", "connect_failed", "connect_timeout", "link_lost",
                                          "unsupported", "token_refused", "no_answer", "bad_answer", "no_memory",
                                          "host_reset"};
  return names[static_cast<uint8_t>(error)];
}

void OpenBrewByWeightLaMarzoccoBle::learnAddress(const char *serial, bool byService) {
  portENTER_CRITICAL(&gMux);
  if (std::strncmp(gMail.wantedSerial, serial, sizeof(gMail.wantedSerial)) != 0) {
    std::strncpy(gMail.wantedSerial, serial, sizeof(gMail.wantedSerial) - 1);
    gMail.found = {};
    gMail.named = false;
    gMail.heard = {};
  }
  gMail.byService = byService;
  portEXIT_CRITICAL(&gMux);
  openBrewByWeightBleRuntimeListen(onAdvertisement);
}

void OpenBrewByWeightLaMarzoccoBle::stopLearning() {
  openBrewByWeightBleRuntimeListen(nullptr);
  portENTER_CRITICAL(&gMux);
  gMail.wantedSerial[0] = '\0';
  portEXIT_CRITICAL(&gMux);
}

bool OpenBrewByWeightLaMarzoccoBle::takeAddress(LaMarzoccoBleAddress &address, bool &named) {
  portENTER_CRITICAL(&gMux);
  const bool found = gMail.found.known != 0;
  if (found) address = gMail.found;
  named = gMail.named;
  portEXIT_CRITICAL(&gMux);
  if (found) stopLearning();
  return found;
}

OpenBrewByWeightLaMarzoccoBle::Heard OpenBrewByWeightLaMarzoccoBle::heard() {
  portENTER_CRITICAL(&gMux);
  const Heard heard = gMail.heard;
  portEXIT_CRITICAL(&gMux);
  return heard;
}

const char *OpenBrewByWeightLaMarzoccoBle::orderAnswer() const {
  return request_ == Request::ORDER && work_ != nullptr ? reinterpret_cast<const char *>(work_->answer) : "";
}

void OpenBrewByWeightLaMarzoccoBle::enter(State state, uint32_t limitMs) {
  state_ = state;
  enteredAtMs_ = stepAtMs_ = millis();
  limitMs_ = limitMs;
}

uint32_t OpenBrewByWeightLaMarzoccoBle::searchWaits() { return bleLeaseYieldableRefusals(); }

void OpenBrewByWeightLaMarzoccoBle::returnTurn() { bleLeaseRelease(gTurn.exchange(0)); }

bool OpenBrewByWeightLaMarzoccoBle::open(const LaMarzoccoBleAddress &address, const char *token,
                                         uint32_t turnLimitMs) {
  if (state_ != State::IDLE || !address.known || !validToken(token)) return false;
  error_ = Error::NONE;
  code_ = 0;
  work_ = static_cast<Workspace *>(allocExternal(sizeof(Workspace)));
  if (work_ == nullptr) {
    error_ = Error::NO_MEMORY;
    return false;
  }
  new (work_) Workspace{};
  std::memcpy(work_->token, token, std::strlen(token) + 1);
  address_ = address;
  gWake.store(wake_, std::memory_order_release);
  syncGeneration_ = openBrewByWeightBleRuntimeSyncGeneration();
  power_ = LaMarzoccoPowerState::UNKNOWN;
  brewTarget_ = 0;
  request_ = Request::NONE;
  reading_ = rereading_ = false;
  // The owner of the radio's sleep reads this on its next pass.
  powerBleClientBusy.store(true, std::memory_order_release);
  enter(State::WAITING_TURN, turnLimitMs);
  service();
  return true;
}

void OpenBrewByWeightLaMarzoccoBle::enterIdle(Error error, int32_t code) {
  if (error_ == Error::NONE) {
    error_ = error;
    code_ = code;
  }
  bleLeaseWithdraw();
  returnTurn();
  portENTER_CRITICAL(&gMux);
  gMail.attempt = gMail.request = 0;
  gMail.connected = gMail.ended = gMail.answered = gMail.closing = false;
  gMail.handle = kNoHandle;
  gMail.answer = nullptr;
  portEXIT_CRITICAL(&gMux);
  if (work_ != nullptr) {
    volatile uint8_t *bytes = reinterpret_cast<volatile uint8_t *>(work_);
    for (size_t index = 0; index < sizeof(Workspace); ++index) bytes[index] = 0;
    heapCapsFree(work_);
    work_ = nullptr;
  }
  request_ = Request::NONE;
  powerBleClientBusy.store(false, std::memory_order_release);
  enter(State::IDLE, 0);
}

void OpenBrewByWeightLaMarzoccoBle::close() {
  switch (state_) {
    case State::IDLE:
    case State::CLOSING:
    case State::LOST: return;
    case State::WAITING_TURN: enterIdle(Error::NONE); return;
    default: beginClosing();
  }
}

void OpenBrewByWeightLaMarzoccoBle::fail(Error error, int32_t code) {
  error_ = error;
  code_ = code;
  beginClosing();
}

void OpenBrewByWeightLaMarzoccoBle::beginClosing() {
  portENTER_CRITICAL(&gMux);
  gMail.request = 0;  // A late answer no longer counts.
  gMail.closing = true;
  const bool connected = gMail.connected;
  const uint16_t handle = gMail.handle;
  portEXIT_CRITICAL(&gMux);
  enter(State::CLOSING, timing::kBleCloseMs);
  // The answer is the final event either way; without one the link is LOST.
  if (connected) (void)ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
  else if (bleLeaseKeep(gTurn.load())) (void)ble_gap_conn_cancel();  // Never another client's.
}

void OpenBrewByWeightLaMarzoccoBle::connect() {
  const uint32_t attempt = nextNumber();
  portENTER_CRITICAL(&gMux);
  gMail.attempt = attempt;
  gMail.request = 0;
  gMail.connected = gMail.ended = gMail.answered = gMail.closing = false;
  gMail.handle = kNoHandle;
  gMail.answer = work_->answer;
  std::memset(gMail.values, 0, sizeof(gMail.values));
  portEXIT_CRITICAL(&gMux);
  ble_gap_conn_params params = {};
  params.scan_itvl = kConnectScanIntervalUnits;
  params.scan_window = kConnectScanWindowUnits;
  params.itvl_min = params.itvl_max = kLinkIntervalUnits;
  params.supervision_timeout = kLinkSupervisionUnits;
  ble_addr_t peer = {};
  peer.type = address_.type;
  std::memcpy(peer.val, address_.value, sizeof(peer.val));
  enter(State::CONNECTING, timing::kBleConnectLimitMs);
  const int status = ble_gap_connect(openBrewByWeightBleRuntimeOwnAddressType(), &peer,
                                     static_cast<int32_t>(timing::kBleConnectMs), &params, onLink,
                                     argument(attempt));
  if (status != 0)
    enterIdle(status == BLE_HS_ENOMEM ? Error::NO_MEMORY : Error::CONNECT_FAILED, status);
}

// A request the host did not take ends the link like one without an answer.
bool OpenBrewByWeightLaMarzoccoBle::submitted(int status) {
  stepAtMs_ = millis();
  if (status != 0) fail(status == BLE_HS_ENOMEM ? Error::NO_MEMORY : Error::LINK_LOST, status);
  return status == 0;
}

void OpenBrewByWeightLaMarzoccoBle::discover() {
  const uint32_t number = nextNumber();
  portENTER_CRITICAL(&gMux);
  gMail.request = number;
  gMail.answered = false;
  const uint16_t handle = gMail.handle;
  portEXIT_CRITICAL(&gMux);
  enter(State::PREPARING, timing::kBlePrepareMs);
  (void)submitted(ble_gattc_disc_all_chrs(handle, 1, 0xffff, onCharacteristic, argument(number)));
}

// Writes `text` where this request goes; its answer is then read from there.
bool OpenBrewByWeightLaMarzoccoBle::request(Request request, const char *text, size_t length) {
  const Characteristic where = request == Request::TOKEN ? Characteristic::AUTH
      : request == Request::ORDER ? Characteristic::WRITE : Characteristic::READ;
  const uint32_t number = nextNumber();
  request_ = request;
  reading_ = rereading_ = false;
  portENTER_CRITICAL(&gMux);
  gMail.request = number;
  gMail.answered = false;
  const uint16_t link = gMail.handle, value = gMail.values[static_cast<size_t>(where)];
  portEXIT_CRITICAL(&gMux);
  os_mbuf *bytes = ble_hs_mbuf_from_flat(text, static_cast<uint16_t>(length));
  // The long form splits what exceeds one packet: the global MTU also belongs
  // to any other link and stays as it is.
  return submitted(bytes == nullptr ? BLE_HS_ENOMEM
                                    : ble_gattc_write_long(link, value, 0, bytes, onWritten, argument(number)));
}

void OpenBrewByWeightLaMarzoccoBle::read() {
  const Characteristic where = request_ == Request::TOKEN ? Characteristic::AUTH
      : request_ == Request::ORDER ? Characteristic::WRITE : Characteristic::READ;
  const uint32_t number = nextNumber();
  reading_ = true;
  rereading_ = false;
  readAtMs_ = millis();
  portENTER_CRITICAL(&gMux);
  gMail.request = number;
  gMail.answered = false;
  gMail.length = 0;
  const uint16_t link = gMail.handle, value = gMail.values[static_cast<size_t>(where)];
  portEXIT_CRITICAL(&gMux);
  (void)submitted(ble_gattc_read_long(link, value, 0, onRead, argument(number)));
}

bool OpenBrewByWeightLaMarzoccoBle::readPower() {
  if (state_ != State::READY) return false;
  enter(State::BUSY, 0);
  return request(Request::MODE, kMachineMode, sizeof(kMachineMode));
}

bool OpenBrewByWeightLaMarzoccoBle::readBrewTarget() {
  if (state_ != State::READY) return false;
  enter(State::BUSY, 0);
  return request(Request::BOILERS, kBoilers, sizeof(kBoilers));
}

bool OpenBrewByWeightLaMarzoccoBle::orderPower(bool on) {
  if (state_ != State::READY) return false;
  char command[kCommandCapacity];
  const size_t length = encodePower(command, on);
  enter(State::BUSY, 0);
  return request(Request::ORDER, command, length);
}

bool OpenBrewByWeightLaMarzoccoBle::orderBrewTarget(uint16_t deciC) {
  char command[kCommandCapacity];
  const size_t length = encodeBrewTarget(command, deciC);
  if (state_ != State::READY || length == 0) return false;
  enter(State::BUSY, 0);
  return request(Request::ORDER, command, length);
}

// The whole answer to the running request is in the workspace.
void OpenBrewByWeightLaMarzoccoBle::answered() {
  portENTER_CRITICAL(&gMux);
  const size_t length = gMail.length;
  const uint16_t link = gMail.handle;
  portEXIT_CRITICAL(&gMux);
  work_->answer[length] = '\0';
  switch (request_) {
    case Request::TOKEN:
      if (length == 1 && work_->answer[0] == 1) {
        enter(State::AUTHENTICATING, timing::kBleAuthenticateMs);  // The first reading has its own time.
        (void)request(Request::MODE, kMachineMode, sizeof(kMachineMode));
      } else {
        // The machine takes a moment to check it; the state's limit decides.
        deniedAgain_ = denied_;
        rereading_ = denied_ = true;
      }
      return;
    case Request::MODE: {
      const LaMarzoccoPowerState power = decodeMachineMode(work_->answer, length);
      if (power == LaMarzoccoPowerState::UNKNOWN) {
        fail(Error::BAD_ANSWER, static_cast<int32_t>(length));
        return;
      }
      power_ = power;
      if (ble_gap_conn_rssi(link, &rssi_) != 0) rssi_ = 0;
      break;
    }
    case Request::BOILERS: {
      cJSON *boilers = parseJsonDocumentWithinLimits(reinterpret_cast<const char *>(work_->answer),
                                                     kAnswerCapacity, 64);
      brewTarget_ = decodeBrewTarget(boilers);
      cJSON_Delete(boilers);
      if (brewTarget_ == 0) {
        fail(Error::BAD_ANSWER, static_cast<int32_t>(length));
        return;
      }
      break;
    }
    case Request::ORDER:
    case Request::NONE: break;
  }
  enter(State::READY, 0);
}

void OpenBrewByWeightLaMarzoccoBle::service() {
  if (state_ == State::IDLE) return;
  if (!openBrewByWeightBleRuntimeReady() ||
      syncGeneration_ != openBrewByWeightBleRuntimeSyncGeneration()) {
    // The host ended every link and procedure: nothing is left to close.
    error_ = Error::NONE;
    enterIdle(Error::HOST_RESET);
    return;
  }
  const uint32_t now = millis();
  if (state_ == State::WAITING_TURN) {
    if (!powerBleSleeping.load(std::memory_order_acquire)) gTurn.store(bleLeaseTryAcquire(false));
    if (gTurn.load() != 0) connect();
    else if (reached(now, enteredAtMs_, limitMs_)) enterIdle(Error::RADIO_BUSY);
    return;
  }
  portENTER_CRITICAL(&gMux);
  const bool connected = gMail.connected, ended = gMail.ended;
  const bool answeredNow = gMail.answered;
  const int32_t linkCode = gMail.linkCode, status = gMail.requestStatus;
  const uint16_t received = gMail.length;
  bool complete = true;
  for (const uint16_t value : gMail.values) complete = complete && value != 0;
  gMail.answered = false;
  portEXIT_CRITICAL(&gMux);
  if (ended) {
    enterIdle(state_ == State::CLOSING || state_ == State::LOST ? Error::NONE
              : state_ == State::CONNECTING ? Error::CONNECT_FAILED : Error::LINK_LOST, linkCode);
    return;
  }
  switch (state_) {
    case State::CONNECTING:
      if (connected) discover();
      else if (reached(now, enteredAtMs_, limitMs_)) fail(Error::CONNECT_TIMEOUT);
      return;
    case State::CLOSING:
      if (reached(now, enteredAtMs_, limitMs_)) {
        enter(State::LOST, 0);
        lookedUpAtMs_ = now - timing::kBleCloseMs;
      }
      return;
    case State::LOST: {
      if (!reached(now, lookedUpAtMs_, timing::kBleCloseMs)) return;
      lookedUpAtMs_ = now;
      ble_addr_t peer = {};
      peer.type = address_.type;
      std::memcpy(peer.val, address_.value, sizeof(peer.val));
      ble_gap_conn_desc link = {};
      if (ble_gap_conn_find_by_addr(&peer, &link) != 0) enterIdle(Error::NO_ANSWER);
      else (void)ble_gap_terminate(link.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
      return;
    }
    case State::READY:
    case State::IDLE:
    case State::WAITING_TURN: return;
    case State::PREPARING:
    case State::AUTHENTICATING:
    case State::BUSY: break;
  }
  if (received != received_) stepAtMs_ = now;  // Each packet of a long answer counts.
  received_ = received;
  if (answeredNow) {
    if (status != 0) {
      fail(status == BLE_HS_EMSGSIZE ? Error::BAD_ANSWER : status == BLE_HS_ENOMEM ? Error::NO_MEMORY
                                                                                   : Error::LINK_LOST, status);
    } else if (state_ == State::PREPARING) {
      if (!complete) {
        fail(Error::UNSUPPORTED);
        return;
      }
      enter(State::AUTHENTICATING, timing::kBleAuthenticateMs);
      denied_ = deniedAgain_ = false;
      (void)request(Request::TOKEN, work_->token, std::strlen(work_->token));
    } else if (!reading_) {
      read();
    } else {
      answered();
    }
    return;
  }
  if (limitMs_ != 0 && reached(now, enteredAtMs_, limitMs_)) {
    // Refused means that it still says so when asked again once its time is
    // over: a task kept busy meanwhile may hold an old answer, or its first.
    if (rereading_ && deniedAgain_ && reached(readAtMs_, enteredAtMs_, limitMs_)) fail(Error::TOKEN_REFUSED);
    else if (rereading_) read();
    else if (!denied_ || reached(now, stepAtMs_, timing::kBleAuthenticateMs / 4)) fail(Error::NO_ANSWER);
  } else if (rereading_) {
    if (reached(now, readAtMs_, timing::kBleTokenRereadMs)) read();
  } else if (limitMs_ == 0 && reached(now, stepAtMs_, timing::kBleStepMs)) {
    // The host keeps an unanswered operation for 30 s: only closing ends it.
    fail(Error::NO_ANSWER);
  }
}

}  // namespace openbrewbyweight
