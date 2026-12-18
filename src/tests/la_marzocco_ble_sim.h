#pragma once

// The Bluetooth side of the simulated controller: the radio runtime, the
// NimBLE host and the machine at the other end. Events queue up with their
// own delay and arrive in blesim::pump(), as from the host's task.
#include <OpenBrewByWeightClock.h>
#include <OpenBrewByWeightBleLease.h>
#include <OpenBrewByWeightBleRuntime.h>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <deque>
#include <freertos/FreeRTOS.h>
#include <functional>
#include <string>
#include <vector>

// The machine itself, whoever reaches it.
struct HostMachine {
  bool on = true;
  unsigned targetDeciC = 930;
  std::string token = std::string(64, 'a');
};
inline HostMachine machine;

constexpr int BLE_HS_ENOENT = 5, BLE_HS_ENOMEM = 6, BLE_HS_ENOTCONN = 7, BLE_HS_EALREADY = 2, BLE_HS_EAPP = 9,
              BLE_HS_EMSGSIZE = 4, BLE_HS_ETIMEOUT = 13, BLE_HS_EDONE = 14, BLE_HS_EBUSY = 15;
constexpr int BLE_ATT_ERR_INVALID_OFFSET = 7, BLE_ATT_ERR_ATTR_NOT_LONG = 11;
#define BLE_HS_ATT_ERR(code) (0x100 + (code))
constexpr uint16_t BLE_HS_CONN_HANDLE_NONE = 0xffff;
constexpr uint8_t BLE_ERR_REM_USER_CONN_TERM = 0x13;
constexpr int BLE_GAP_EVENT_CONNECT = 0, BLE_GAP_EVENT_DISCONNECT = 1, BLE_GAP_EVENT_CONN_UPDATE_REQ = 4,
              BLE_GAP_EVENT_L2CAP_UPDATE_REQ = 5, BLE_GAP_EVENT_LINK_ESTAB = 38;
constexpr uint8_t BLE_UUID_TYPE_16 = 16, BLE_UUID_TYPE_128 = 128;
struct ble_addr_t { uint8_t type, val[6]; };
struct ble_uuid_t { uint8_t type; };
struct ble_uuid128_t { ble_uuid_t u; uint8_t value[16]; };
union ble_uuid_any_t { ble_uuid_t u; ble_uuid128_t u128; };
struct os_mbuf { std::string bytes; };
#define OS_MBUF_PKTLEN(om) static_cast<uint16_t>((om)->bytes.size())
inline int os_mbuf_copydata(const os_mbuf *om, int offset, int length, void *out) {
  std::memcpy(out, om->bytes.data() + offset, static_cast<size_t>(length));
  return 0;
}
struct ble_gap_upd_params { uint16_t itvl_min, itvl_max, latency, supervision_timeout, min_ce_len, max_ce_len; };
struct ble_gap_conn_params {
  uint16_t scan_itvl, scan_window, itvl_min, itvl_max, latency, supervision_timeout, min_ce_len, max_ce_len;
};
struct ble_gap_conn_desc { uint16_t conn_handle; };
struct ble_gap_event {
  int type;
  struct { int status; uint16_t conn_handle; } connect;
  struct { int reason; ble_gap_conn_desc conn; } disconnect;
  struct { const ble_gap_upd_params *peer_params; ble_gap_upd_params *self_params; uint16_t conn_handle; } conn_update_req;
};
struct ble_gatt_error { uint16_t status, att_handle; };
struct ble_gatt_attr { uint16_t handle, offset; os_mbuf *om; };
struct ble_gatt_chr { uint16_t def_handle, val_handle; uint8_t properties; ble_uuid_any_t uuid; };
using ble_gap_event_fn = int(ble_gap_event *, void *);
using ble_gatt_chr_fn = int(uint16_t, const ble_gatt_error *, const ble_gatt_chr *, void *);
using ble_gatt_attr_fn = int(uint16_t, const ble_gatt_error *, ble_gatt_attr *, void *);

namespace blesim {
// What goes wrong, for a test to choose.
struct Faults {
  bool absent = false;        // Off or out of range: the host's own limit ends the attempt.
  bool silentAttempt = false; // The host never reports how an attempt ended.
  bool silentClose = false;   // ...or that a link did.
  bool slotTaken = false;     // Another central holds the machine's only slot.
  bool withoutCharacteristics = false;
  int connectStatus = 0, requestStatus = 0;  // Refused by the host at once.
  unsigned unanswered = 0;    // Requests left without an answer from this one on; 0 for none.
  unsigned tokenChecks = 2;   // Reads before the machine has checked the token.
  bool ignoresOrders = false;
  uint32_t obeyMs = 0;        // How long the machine takes to change after an order.
  std::string answer;         // Replaces the next setting read.
  std::string orderAnswer;    // Replaces what an order is answered.
};
inline Faults faults;
inline OpenBrewByWeightBleAdvertisementSubscriber subscriber = nullptr;
inline bool ready = true;
inline uint32_t syncGeneration = 1;
inline uint32_t connectMs = 800, stepMs = 120;
inline std::vector<std::string> calls;       // Every radio call, in order.
struct Due { uint32_t atMs; std::function<void()> run; };
inline std::deque<Due> due;
struct Link {
  ble_gap_event_fn *callback = nullptr;
  void *argument = nullptr;
  bool attempting = false, connected = false, terminating = false;
  bool authenticated = false;
  uint16_t handle = 0;
  unsigned checks = 0;
  std::string written[3];  // Last value of READ, WRITE and AUTH.
};
inline Link link;
inline uint16_t lastHandle = 0;
inline unsigned requests = 0, orders = 0, refusedOrders = 0;
inline std::function<void()> onOrder;  // Just before the machine obeys.
constexpr uint16_t kFirstHandle = 0x21;

inline void reset() {
  faults = {};
  subscriber = nullptr;
  ready = true;
  ++syncGeneration;
  calls.clear();
  due.clear();
  link = {};
  connectMs = 800;
  stepMs = 120;
  requests = orders = refusedOrders = 0;
  onOrder = {};
  bleLeaseReset();
}
inline unsigned called(const std::string &call) {
  unsigned count = 0;
  for (const auto &line : calls) count += line == call;
  return count;
}
inline void later(uint32_t ms, std::function<void()> run) { due.push_back({millis() + ms, std::move(run)}); }
inline void pump() {
  for (size_t index = 0; index < due.size();) {
    if (static_cast<int32_t>(millis() - due[index].atMs) < 0) { ++index; continue; }
    const auto run = std::move(due[index].run);
    due.erase(due.begin() + static_cast<std::ptrdiff_t>(index));
    run();
    index = 0;
  }
}
// Something the scale's search hears.
inline void advertise(const std::string &name, uint8_t lastByte = 6, uint8_t type = 0) {
  OpenBrewByWeightBleAdvertisement advertisement = {{1, 2, 3, 4, 5, lastByte}, type,
                                                    static_cast<uint8_t>(name.size()), name.data(), nullptr, 0, -70};
  if (subscriber != nullptr) subscriber(advertisement);
}
// A machine's main advertisement: its service and no name.
inline void advertiseService(uint8_t lastByte) {
  static constexpr uint8_t data[] = {17, 7, 0xab, 0xab, 0xa9, 0x22, 0x09, 0x8e, 0x4b, 0xb0,
                                     0xa8, 0x09, 0x2b, 0xe1, 0x47, 0x78, 0x0a, 0xd3};
  if (subscriber != nullptr) subscriber({{1, 2, 3, 4, 5, lastByte}, 0, 0, nullptr, data, sizeof(data), -70});
}
inline void connectEvent(int status) {
  ble_gap_event event = {};
  auto *callback = link.callback;
  void *argument = link.argument;
  link.attempting = false;
  link.connected = status == 0;
  if (link.connected) link.handle = ++lastHandle;
  for (const int type : {BLE_GAP_EVENT_CONNECT, BLE_GAP_EVENT_LINK_ESTAB}) {
    event.type = type;
    event.connect.status = status;
    event.connect.conn_handle = status == 0 ? link.handle : BLE_HS_CONN_HANDLE_NONE;
    callback(&event, argument);
  }
}
// The link ends: unanswered requests fail first, then the event arrives.
inline void drop(int reason) {
  if (!link.connected) return;
  ble_gap_event event = {};
  event.type = BLE_GAP_EVENT_DISCONNECT;
  event.disconnect.reason = reason;
  event.disconnect.conn.conn_handle = link.handle;
  auto *callback = link.callback;
  void *argument = link.argument;
  link = {};
  callback(&event, argument);
}
inline void hostReset() {
  due.clear();
  ready = false;
  if (link.attempting) connectEvent(BLE_HS_ENOTCONN);
  else drop(BLE_HS_ENOTCONN);
  bleLeaseReset();
}
inline void hostReady() { ready = true; ++syncGeneration; }

inline std::string setting(const std::string &name) {
  if (!faults.answer.empty()) {
    std::string answer;
    answer.swap(faults.answer);
    return answer;
  }
  if (name == std::string("machineMode\0", 12))
    return machine.on ? std::string("\"BrewingMode\"\0", 14) : std::string("\"StandBy\"\0", 10);
  if (name == std::string("boilers\0", 8))
    return R"([{"id":"SteamBoiler","isEnabled":true,"target":131,"current":32},{"id":"CoffeeBoiler1","isEnabled":true,"target":)" +
        std::to_string(machine.targetDeciC / 10) + "." + std::to_string(machine.targetDeciC % 10) + R"(,"current":30}])";
  return "null";
}
inline void obey(const std::string &order) {
  if (onOrder) onOrder();
  ++orders;
  if (!link.authenticated || faults.ignoresOrders) { ++refusedOrders; return; }
  if (order.find("\"MachineChangeMode\"") != std::string::npos) {
    const bool on = order.find("BrewingMode") != std::string::npos;
    if (faults.obeyMs == 0) machine.on = on;
    else later(faults.obeyMs, [on] { machine.on = on; });
  }
  const size_t value = order.find("\"value\":");
  if (order.find("\"SettingBoilerTarget\"") != std::string::npos && value != std::string::npos)
    machine.targetDeciC = static_cast<unsigned>(std::stod(order.substr(value + 8)) * 10 + 0.5);
}
// Whether this request is answered at all.
inline bool answers() { return ++requests < faults.unanswered || faults.unanswered == 0; }
}  // namespace blesim

void openBrewByWeightBleRuntimeListen(OpenBrewByWeightBleAdvertisementSubscriber subscriber) { blesim::subscriber = subscriber; }
bool openBrewByWeightBleRuntimeReady() { return blesim::ready; }
uint32_t openBrewByWeightBleRuntimeSyncGeneration() { return blesim::syncGeneration; }
uint8_t openBrewByWeightBleRuntimeOwnAddressType() { return 0; }

inline int ble_gap_connect(uint8_t, const ble_addr_t *, int32_t durationMs, const ble_gap_conn_params *,
                           ble_gap_event_fn *callback, void *argument) {
  using namespace blesim;
  calls.push_back("connect");
  if (faults.connectStatus != 0) return faults.connectStatus;
  assert(!link.attempting && !link.connected && "one attempt and one link at a time");
  link = {};
  link.callback = callback;
  link.argument = argument;
  link.attempting = true;
  if (faults.silentAttempt) return 0;
  if (faults.absent || faults.slotTaken) later(static_cast<uint32_t>(durationMs), [] { if (link.attempting) connectEvent(BLE_HS_ETIMEOUT); });
  else later(connectMs, [] { if (link.attempting) connectEvent(0); });
  return 0;
}
inline int ble_gap_conn_cancel() {
  using namespace blesim;
  calls.push_back("cancel");
  if (!link.attempting) return BLE_HS_EALREADY;
  if (!faults.silentAttempt) later(20, [] { if (link.attempting) connectEvent(BLE_HS_EAPP); });
  return 0;
}
inline int ble_gap_conn_rssi(uint16_t handle, int8_t *rssi) {
  if (!blesim::link.connected || handle != blesim::link.handle) return BLE_HS_ENOTCONN;
  *rssi = -61;
  return 0;
}
inline int ble_gap_terminate(uint16_t handle, uint8_t) {
  using namespace blesim;
  calls.push_back("terminate");
  if (!link.connected || handle != link.handle) return BLE_HS_ENOTCONN;
  if (!faults.silentClose) later(60, [handle] { if (link.handle == handle) drop(0x216); });
  return 0;
}
inline int ble_gap_conn_find_by_addr(const ble_addr_t *, ble_gap_conn_desc *out) {
  blesim::calls.push_back("find");
  if (!blesim::link.connected) return BLE_HS_ENOTCONN;
  out->conn_handle = blesim::link.handle;
  return 0;
}
inline int ble_gattc_disc_all_chrs(uint16_t handle, uint16_t, uint16_t, ble_gatt_chr_fn *callback, void *argument) {
  using namespace blesim;
  calls.push_back("discover");
  if (faults.requestStatus != 0) return faults.requestStatus;
  if (!answers()) return 0;
  later(stepMs * 4, [=] {
    if (!link.connected || link.handle != handle) return;
    const ble_gatt_error none = {}, done = {BLE_HS_EDONE, 0};
    for (const uint8_t last : {0xff, 0x0a, 0x0b, 0x0e, 0x0d}) {
      ble_gatt_chr found = {};
      found.val_handle = last == 0x0a ? kFirstHandle : last == 0x0b ? kFirstHandle + 2 : last == 0x0d ? kFirstHandle + 4 : 0x99;
      found.uuid.u.type = last == 0xff ? BLE_UUID_TYPE_16 : BLE_UUID_TYPE_128;
      static constexpr uint8_t base[15] = {0xab, 0xab, 0xa9, 0x22, 0x09, 0x8e, 0x4b, 0xb0, 0xa8, 0x09, 0x2b, 0xe1, 0x47, 0x78, 0x0b};
      if (last != 0xff) {
        std::memcpy(found.uuid.u128.value, base, sizeof(base));
        found.uuid.u128.value[15] = faults.withoutCharacteristics ? 0x77 : last;
      }
      if (callback(handle, &none, &found, argument) != 0) return;
    }
    (void)callback(handle, &done, nullptr, argument);
  });
  return 0;
}
inline os_mbuf *ble_hs_mbuf_from_flat(const void *bytes, uint16_t length) {
  return new os_mbuf{std::string(static_cast<const char *>(bytes), length)};
}
inline int ble_gattc_write_long(uint16_t handle, uint16_t attribute, uint16_t, os_mbuf *om, ble_gatt_attr_fn *callback, void *argument) {
  using namespace blesim;
  const std::string bytes = om->bytes;
  delete om;
  const unsigned index = (attribute - kFirstHandle) / 2U;
  static const char *const names[] = {"write setting", "write order", "write token"};
  calls.push_back(names[index]);
  if (faults.requestStatus != 0) return faults.requestStatus;
  if (!answers()) return 0;
  // One exchange per packet, and one more to commit a value that needs several.
  const auto packets = static_cast<uint32_t>(bytes.size() <= 20 ? 1 : (bytes.size() + 17) / 18 + 1);
  later(stepMs * packets, [=] {
    if (!link.connected || link.handle != handle) return;
    link.written[index] = bytes;
    if (index == 1) obey(bytes);
    const ble_gatt_error none = {};
    (void)callback(handle, &none, nullptr, argument);
  });
  return 0;
}
// One packet per exchange, as at the smallest MTU.
inline void readPart(uint16_t handle, uint16_t attribute, const std::string &value, size_t offset,
                     ble_gatt_attr_fn *callback, void *argument) {
  using namespace blesim;
  const ble_gatt_error none = {}, done = {BLE_HS_EDONE, 0}, end = {BLE_HS_ATT_ERR(BLE_ATT_ERR_INVALID_OFFSET), 0};
  if (offset < value.size()) {
    os_mbuf part{value.substr(offset, 22)};
    ble_gatt_attr attr = {attribute, static_cast<uint16_t>(offset), &part};
    if (callback(handle, &none, &attr, argument) != 0) return;
    if (value.size() - offset >= 22)
      return later(stepMs, [=] { if (link.connected && link.handle == handle) readPart(handle, attribute, value, offset + 22, callback, argument); });
  }
  (void)callback(handle, value.size() % 22 == 0 ? &end : &done, nullptr, argument);
}
inline int ble_gattc_read_long(uint16_t handle, uint16_t attribute, uint16_t, ble_gatt_attr_fn *callback, void *argument) {
  using namespace blesim;
  const unsigned index = (attribute - kFirstHandle) / 2U;
  static const char *const names[] = {"read setting", "read answer", "read token"};
  calls.push_back(names[index]);
  if (faults.requestStatus != 0) return faults.requestStatus;
  if (!answers()) return 0;
  later(stepMs, [=] {
    if (!link.connected || link.handle != handle) return;
    std::string value;
    if (index == 2) {
      link.authenticated = ++link.checks >= faults.tokenChecks && link.written[2] == machine.token;
      value = std::string(1, link.authenticated ? '\1' : '\0');
    } else {
      // The answer says "power on" to any order.
      value = index == 1 && !faults.orderAnswer.empty() ? faults.orderAnswer : index == 1 ? std::string(R"({"id":"ble","message":"power on","status":"success"})")
          : link.authenticated ? setting(link.written[0]) : "null";
    }
    readPart(handle, attribute, value, 0, callback, argument);
  });
  return 0;
}
