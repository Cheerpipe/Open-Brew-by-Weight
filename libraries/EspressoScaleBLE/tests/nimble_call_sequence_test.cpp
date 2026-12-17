// Records every radio call the scale client makes, with its arguments, result
// and time, over whole searches and connections, and compares them with the
// recording next to this test. The recording is the client's behavior with
// nobody else using the radio: it must not change when the radio is shared.
#include "nimble_client_platform.h"

#include <cstdarg>
#include <cstdio>
#include <string>

static std::string recording;
static uint64_t recordingStartedAtMs = 0;
static void record(const char *format, ...) {
  char line[200];
  const int at = snprintf(line, sizeof(line), "%8u ",
                          static_cast<unsigned>(testNowMs - recordingStartedAtMs));
  va_list args;
  va_start(args, format);
  vsnprintf(line + at, sizeof(line) - static_cast<size_t>(at), format, args);
  va_end(args);
  recording += line;
  recording += '\n';
}
static int recorded(const char *call, int result) {
  record("%s = %d", call, result);
  return result;
}
static int recordedScan(const ble_gap_disc_params &p, int32_t duration, int result) {
  record("scan interval=%u window=%u passive=%u filter=%u policy=%u limited=%u duration=%ld = %d",
         p.itvl, p.window, p.passive, p.filter_duplicates, p.filter_policy, p.limited,
         static_cast<long>(duration), result);
  return result;
}
static int recordedConnect(const ble_gap_conn_params &p, int32_t duration, int result) {
  record("connect scan=%u/%u interval=%u-%u latency=%u timeout=%u duration=%ld = %d", p.scan_itvl,
         p.scan_window, p.itvl_min, p.itvl_max, p.latency, p.supervision_timeout,
         static_cast<long>(duration), result);
  return result;
}
static int recordedWrite(const char *call, uint16_t handle, const void *data, uint16_t length, int result) {
  std::string bytes;
  char byte[3];
  for (uint16_t i = 0; i < length; ++i) {
    snprintf(byte, sizeof(byte), "%02x", static_cast<const uint8_t *>(data)[i]);
    bytes += byte;
  }
  record("%s handle=%u data=%s = %d", call, handle, bytes.c_str(), result);
  return result;
}
#define ble_gap_disc(type, duration, params, cb, arg) \
  recordedScan(*(params), duration, ble_gap_disc(type, duration, params, cb, arg))
#define ble_gap_disc_cancel() recorded("cancel scan", ble_gap_disc_cancel())
#define ble_gap_connect(type, peer, duration, params, cb, arg) \
  recordedConnect(*(params), duration, ble_gap_connect(type, peer, duration, params, cb, arg))
#define ble_gap_conn_cancel() recorded("cancel connect", ble_gap_conn_cancel())
#define ble_gap_terminate(handle, reason) recorded("terminate", ble_gap_terminate(handle, reason))
#define ble_gap_conn_rssi(handle, value) recorded("rssi", ble_gap_conn_rssi(handle, value))
#define ble_gattc_disc_all_svcs(handle, cb, arg) \
  recorded("discover services", ble_gattc_disc_all_svcs(handle, cb, arg))
#define ble_gattc_disc_all_chrs(handle, start, end, cb, arg) \
  recorded("discover characteristics", ble_gattc_disc_all_chrs(handle, start, end, cb, arg))
#define ble_gattc_disc_all_dscs(handle, start, end, cb, arg) \
  recorded("discover descriptors", ble_gattc_disc_all_dscs(handle, start, end, cb, arg))
#define ble_gattc_write_flat(handle, attr, data, length, cb, arg) \
  recordedWrite("write", attr, data, length, ble_gattc_write_flat(handle, attr, data, length, cb, arg))
#define ble_gattc_write_no_rsp_flat(handle, attr, data, length) \
  recordedWrite("write without response", attr, data, length, \
                ble_gattc_write_no_rsp_flat(handle, attr, data, length))

// The client test's helpers are reused as they are; its main() stays unused.
#define main() unusedMain = 0; void nimbleClientMain()
#include "nimble_client_test.cpp"
#undef main

#include <fstream>
#include <sstream>

namespace {
struct NimbleCallSequenceTest {
  using Client = NimbleScaleClient;
  using Base = NimbleScaleClientTest;
  Client c{false};

  explicit NimbleCallSequenceTest(const char *name) {
    Base::resetHost();
    testConnectStatus = testGattDiscoveryStatus = 0;
    testDiscoveryActive = true;
    recordingStartedAtMs = testNowMs;
    recording += std::string("[") + name + "]\n";
  }
  // Runs the worker at its 10 ms pace and records each state it enters.
  void run(uint32_t ms) {
    for (uint32_t elapsed = 0; elapsed <= ms; elapsed += 10) {
      const auto before = c.state_;
      (void)c.poll();
      if (c.state_ != before) record("state %u -> %u", unsigned(before), unsigned(c.state_));
      if (elapsed < ms) testNowMs += 10;
    }
  }
  bool search(const char *mac = nullptr, bool addressScan = false) {
    const bool started = c.startScan(mac, false, BLE_SCAN_BALANCED_INTERVAL, BLE_SCAN_BALANCED_WINDOW, addressScan);
    record("search = %d state %u", started, unsigned(c.state_));
    return started;
  }
  void find() {
    Base::advertise(c, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND);
    run(1000);
  }
  void answerConnect(int status, uint16_t handle) {
    if (status != 0) {
      testConnectOutcome(testTake(TestProcedureKind::Connect), status, 0xffff);
    } else {
      TestProcedure &link = testFind(TestProcedureKind::Connect);
      link.connected = true;
      link.connHandle = handle;
      const TestProcedure established = link;
      testConnectOutcome(established, 0, handle);
    }
    run(100);
  }
  void answerDiscovery() {
    const ble_gatt_error more = {0, 0};
    const TestProcedure services = testTake(TestProcedureKind::Services);
    const ble_gatt_svc service = {1, 20};
    services.service(1, &more, &service, services.arg);
    testGattTerminal(services, BLE_HS_EDONE);
    run(50);
    const TestProcedure characteristics = testTake(TestProcedureKind::Characteristics);
    const ble_gatt_chr weight = {9, 10, BLE_GATT_CHR_PROP_NOTIFY, {{0xff11}}};
    const ble_gatt_chr command = {14, 15, BLE_GATT_CHR_PROP_WRITE, {{0xff12}}};
    characteristics.characteristic(1, &more, &weight, characteristics.arg);
    characteristics.characteristic(1, &more, &command, characteristics.arg);
    testGattTerminal(characteristics, BLE_HS_EDONE);
    run(50);
    const TestProcedure descriptors = testTake(TestProcedureKind::Descriptors);
    const ble_gatt_dsc cccd = {11, {{BLE_GATT_DSC_CLT_CFG_UUID16}}};
    descriptors.descriptor(1, &more, 10, &cccd, descriptors.arg);
    testGattTerminal(descriptors, BLE_HS_EDONE);
    run(50);
  }
  void answerWrites() {
    while (testPending(TestProcedureKind::Write)) {
      testGattTerminal(testTake(TestProcedureKind::Write), 0);
      run(200);
    }
  }
  void connect() {
    CHECK(search());
    run(500);
    find();
    answerConnect(0, 1);
    answerDiscovery();
    answerWrites();
    CHECK(c.state_ == Client::State::Ready);
  }

  static void scenarios() {
    {
      NimbleCallSequenceTest t("search without finding a scale");
      CHECK(t.search());
      t.run(120000);
      // Asking again for the same search keeps the one that runs.
      CHECK(t.search());
      ble_gap_event done = Base::gapEvent(BLE_GAP_EVENT_DISC_COMPLETE);
      done.disc_complete.reason = BLE_HS_ETIMEOUT;
      testGap(testTake(TestProcedureKind::Discovery), done);
      t.run(60000);
    }
    {
      NimbleCallSequenceTest t("connect, command, lose the link and search again");
      t.connect();
      Base::notify(t.c, 20);
      t.run(1000);
      record("rssi %d", t.c.rssi());
      testOnSubmit = [] { testGattTerminal(testTake(TestProcedureKind::Write), 0); };
      record("tare %d", int(t.c.writeOp(ScaleOp::Tare)));
      testOnSubmit = {};
      t.run(100);
      testDisconnect(1, BLE_HS_HCI_ERR(0x08));
      t.run(20000);
      (void)t.search();
      t.run(20000);
    }
    {
      NimbleCallSequenceTest t("disconnect on request");
      t.connect();
      t.c.disconnect();
      t.run(100);
      testDisconnect(1, BLE_HS_HCI_ERR(0x16));
      t.run(5000);
      (void)t.search();
      t.run(1000);
    }
    {
      NimbleCallSequenceTest t("connection attempts that fail");
      CHECK(t.search());
      for (int status : {BLE_HS_ETIMEOUT, BLE_HS_EBUSY, BLE_HS_ETIMEOUT, BLE_HS_ETIMEOUT}) {
        t.run(500);
        t.find();
        if (testPending(TestProcedureKind::Connect)) t.answerConnect(status, 0);
        t.run(15000);
        if (!testPending(TestProcedureKind::Discovery)) (void)t.search();
      }
    }
    {
      NimbleCallSequenceTest t("link lost while it is being established");
      CHECK(t.search());
      t.run(500);
      t.find();
      for (uint16_t handle = 1; handle <= 4; ++handle) {
        TestProcedure &link = testFind(TestProcedureKind::Connect);
        link.connected = true;
        link.connHandle = handle;
        testDisconnect(handle, BLE_HS_HCI_ERR(BLE_ERR_CONN_ESTABLISHMENT));
        t.run(500);
      }
      t.run(20000);
    }
    {
      NimbleCallSequenceTest t("attempt with no answer");
      CHECK(t.search());
      t.run(500);
      t.find();
      t.run(60000);
    }
    {
      NimbleCallSequenceTest t("host refuses to scan");
      testDiscStatus = BLE_HS_EBUSY;
      (void)t.search();
      t.run(10000);
      testDiscStatus = 0;
      t.run(60000);
    }
    {
      NimbleCallSequenceTest t("host reset while searching and while connected");
      CHECK(t.search());
      t.run(500);
      testHostReset();
      ++testSyncGeneration;
      t.run(20000);
      if (t.c.state_ == Client::State::Idle) (void)t.search();
      t.run(500);
      t.find();
      if (testPending(TestProcedureKind::Connect)) t.answerConnect(0, 1);
      testHostReset();
      ++testSyncGeneration;
      t.run(20000);
    }
    {
      NimbleCallSequenceTest t("known scale, then any scale");
      CHECK(t.search("06:05:04:03:02:01", true));
      t.run(30000);
      CHECK(t.search());
      t.run(5000);
      t.c.disconnect();
      t.run(5000);
    }
  }
};
}  // namespace

int main() {
  NimbleCallSequenceTest::scenarios();
  std::stringstream expected;
  expected << std::ifstream(NIMBLE_CALL_SEQUENCE).rdbuf();
  if (expected.str() == recording) return 0;
  std::ofstream("nimble_call_sequence.actual.txt") << recording;
  std::istringstream wanted(expected.str()), actual(recording);
  std::string before, after;
  unsigned shown = 0;
  while (std::getline(actual, after) && shown < 20) {
    if (!std::getline(wanted, before)) before.clear();
    if (before != after && ++shown) std::fprintf(stderr, "- %s\n+ %s\n", before.c_str(), after.c_str());
  }
  return 1;
}
