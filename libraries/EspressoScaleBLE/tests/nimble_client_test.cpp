#include "nimble_client_platform.h"
#include "EspressoScaleBLE.h"
#include "nimble/NimbleAdvertisement.h"
#include "nimble/NimbleResilience.h"
#include <cstdio>
#include <cassert>
#include <cstdarg>
#include <string>
#include <utility>
#include <vector>
#include <atomic>
#include <thread>

static int unlockedSnprintf(char *out, size_t capacity, const char *format, ...) {
  assert(testCriticalDepth == 0);
  va_list args;
  va_start(args, format);
  const int result = vsnprintf(out, capacity, format, args);
  va_end(args);
  return result;
}

#define snprintf unlockedSnprintf
#include "../src/EspressoScaleBLENimble.cpp"
#undef snprintf
static std::vector<std::pair<uint8_t,std::string>> capturedScaleLogs;
static std::vector<bool> capturedScaleLogTransport;
extern "C" void openBrewByWeightScaleLog(uint8_t severity, bool transport, const char *message) {
  capturedScaleLogs.emplace_back(severity,message==nullptr ? "" : message);
  capturedScaleLogTransport.push_back(transport);
}

static unsigned checks=0;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); exit(1); } } while(0)

namespace {
struct NimbleScaleClientTest {
// Each scenario starts after a host reset ended every earlier procedure, so
// no scenario inherits the callback contexts another one left armed.
static void resetHost() {
  testHostReset();
  testDiscStatus=0; testConnectStatus=BLE_HS_EINVAL; testGattDiscoveryStatus=BLE_HS_EINVAL;
  testOnWait={}; testOnDelay={}; testOnSubmit={}; testSubmitStatus=0;
  testOnConnectCancel={}; testOnTerminate={}; testConnectCancelStatus=0;
  testTerminateStatus=0; testRssiStatus=0; testRadioProcedures=0; testTerminations=0;
  testWrites=0; testWakeCount=0; testReattemptCount=0;
  capturedScaleLogs.clear(); capturedScaleLogTransport.clear();
  testRuntimeReady=true; testSyncGeneration=1;
}
static void ready(NimbleScaleClient &c) {
  resetHost();
  c.beginGeneration(); c.lifecycleActive_=true; c.syncGeneration_=1;
  c.beginOperation(CallbackDomain::Link);
  c.connectionHandle_=1; c.readHandle_=10; c.writeHandle_=12;
  c.writeProperties_=BLE_GATT_CHR_PROP_WRITE;
  c.protocol_=&kScaleProtocolGenericFf11;
  c.finishReady();
}
static void complete(int status=0) {
  testGattTerminal(testTake(TestProcedureKind::Write),status);
}
static void notify(NimbleScaleClient &c,uint16_t length) {
  os_mbuf b={}; b.length=length; b.data[0]=3;
  b.data[1]=0x0b;
  b.data[19]=0x08;
  c.onNotification(1,10,&b,c.linkOperationId_);
}
static void advertise(NimbleScaleClient &c, uint8_t eventType,
                      const char *name = "BOOKOO Mini", int parseStatus = 0) {
  testAdvertisementParseStatus = parseStatus;
  testAdvertisementFields = {
      reinterpret_cast<uint8_t *>(const_cast<char *>(name)),
      static_cast<uint8_t>(strlen(name)), 1, 0, nullptr};
  ble_gap_disc_desc advertisement = {
      {0, {1, 2, 3, 4, 5, 6}}, eventType, nullptr, 0};
  c.onAdvertisement(advertisement, c.scanOperationId_);
}
static void run() {
  {
    NimbleScaleClient c(false);
    static NimbleScaleClient *observed = nullptr;
    static bool inhibited = false;
    observed = &c;
    EspressoScaleBLE facade(false);
    facade.setAcquisitionObserver([](bool held, uint32_t) {
      CHECK(testCriticalDepth == 0);
      if (held && !inhibited) CHECK(!observed->candidatePending_);
      inhibited = held;
    });
    testRuntimeReady = true;
    CHECK(c.beginConfiguredScan(false));
    advertise(c, BLE_HCI_ADV_RPT_EVTYPE_ADV_NONCONN_IND);
    CHECK(!inhibited);
    advertise(c, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND);
    CHECK(inhibited && c.candidatePending_);
    c.candidatePending_ = c.candidateQueued_ = false;
    testDiscoveryActive = false;
    c.service();
    testNowMs += 10000;
    c.service();
    CHECK(inhibited); // No scanning opportunity: absence cannot release it.
    testDiscoveryActive = true;
    c.service();
    testNowMs += 4999;
    c.service();
    CHECK(inhibited);
    ++testNowMs;
    c.service();
    CHECK(!inhibited);
    advertise(c, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND);
    CHECK(inhibited);
    c.enterState(NimbleScaleClient::State::Ready);
    CHECK(!inhibited);
    facade.setAcquisitionObserver(nullptr);
    observed = nullptr;
  }
  {
    EspressoScaleBLE facade(false);
    auto &c = clientFromStorage(g_clientStorage);
    for (unsigned operation = 0; operation < 3; ++operation) {
      ready(c);
      c.writeProperties_ = BLE_GATT_CHR_PROP_WRITE_NO_RSP;
      CHECK(facade.stopTimer(nullptr) == ScaleCommandResult::Ok);
      bool shutdown = false;
      testOnDelay = [&] { shutdown = true; };
      const ScaleCommandAdmission admission{
          [](void *context, uint32_t &) { return !*static_cast<bool *>(context); }, &shutdown};
      const auto result = operation == 0 ? facade.stopTimer(&admission) :
          operation == 1 ? facade.beepWithoutStateChange(&admission) :
                           facade.setBeepLevel(1, &admission);
      CHECK(shutdown && result == ScaleCommandResult::Deferred && testWrites == 1);
      testOnDelay = {};
    }
  }
  {
    NimbleScaleClient c(false); ready(c);
    std::atomic<bool> start{false};
    std::thread host([&] {
      while (!start.load(std::memory_order_acquire)) std::this_thread::yield();
      ble_gap_event gone{};
      gone.type = BLE_GAP_EVENT_DISCONNECT;
      gone.disconnect.conn.conn_handle = 1;
      c.onGapEvent(&gone, c.linkOperationId_);
    });
    start.store(true, std::memory_order_release);
    for (unsigned i = 0; i < 10000; ++i) {
      const auto snapshot = c.diagnostics();
      CHECK(snapshot.silenceSequence == 0 ||
            (snapshot.silenceStartedAtMs == testNowMs && snapshot.silenceTrigger != 0));
    }
    host.join();
    CHECK(c.diagnostics().silenceSequence == 1);
  }
  for (bool synchronous : {false,true}) {
    NimbleScaleClient c(false); ready(c);
    c.connectionHandle_=kInvalidHandle;
    c.enterState(NimbleScaleClient::State::Connecting);
    const uint32_t operation=c.beginOperation(CallbackDomain::Link);
    ble_gap_event success={}; success.type=BLE_GAP_EVENT_CONNECT;
    success.connect.conn_handle=42;
    testConnectCancelStatus=BLE_HS_EALREADY;
    if (synchronous) testOnConnectCancel=[&] { c.onGapEvent(&success,operation); };
    c.disconnect();
    CHECK(c.cleanupCount_==1);
    CHECK(!c.startScan(nullptr,false,BLE_SCAN_BALANCED_INTERVAL,BLE_SCAN_BALANCED_WINDOW,false));
    if (!synchronous) c.onGapEvent(&success,operation);
    testOnConnectCancel={};
    c.service();
    CHECK(testTerminations==1);
    c.onGapEvent(&success,operation); // Duplicate cannot submit twice.
    testNowMs+=SCALE_DISCONNECT_SILENCE_MS+1;
    c.service();
    CHECK(testTerminations==1);
    CHECK(!c.startScan(nullptr,false,BLE_SCAN_BALANCED_INTERVAL,BLE_SCAN_BALANCED_WINDOW,false));
    ble_gap_event gone={}; gone.type=BLE_GAP_EVENT_DISCONNECT;
    gone.disconnect.conn.conn_handle=42;
    c.onGapEvent(&gone,operation);
    testNowMs+=SCALE_DISCONNECT_SILENCE_MS;
    CHECK(c.startScan(nullptr,false,BLE_SCAN_BALANCED_INTERVAL,BLE_SCAN_BALANCED_WINDOW,false));
    c.onGapEvent(&success,operation);
    c.service(); CHECK(testTerminations==1);
    CHECK(c.cleanupCount_==1);
  }
  for (int cancelStatus : {0,BLE_HS_EALREADY,BLE_HS_EBUSY}) {
    for (bool reset : {false,true}) {
      NimbleScaleClient c(false); ready(c);
      c.connectionHandle_=kInvalidHandle;
      c.enterState(NimbleScaleClient::State::Connecting);
      const uint32_t operation=c.beginOperation(CallbackDomain::Link);
      testConnectCancelStatus=cancelStatus;
      c.disconnect();
      const unsigned procedures=testRadioProcedures;
      testNowMs+=SCALE_DISCONNECT_SILENCE_MS*2;
      for (unsigned retry=0;retry<8;++retry) {
        c.service();
        CHECK(!c.startScan(nullptr,false,BLE_SCAN_BALANCED_INTERVAL,BLE_SCAN_BALANCED_WINDOW,false));
      }
      CHECK(testRadioProcedures==procedures); // Missing callback cannot retry storm.
      ble_gap_event event={}; event.type=BLE_GAP_EVENT_CONNECT;
      event.connect.conn_handle=42;
      c.onGapEvent(&event,operation+1); // An unrelated stale success owns nothing.
      c.service(); CHECK(testTerminations==0);
      if (reset) {
        ++testSyncGeneration;
        c.service();
        c.beginGeneration(); c.lifecycleActive_=true; c.syncGeneration_=testSyncGeneration;
        c.enterState(NimbleScaleClient::State::Connecting);
        const uint32_t replacement=c.beginOperation(CallbackDomain::Link);
        c.onGapEvent(&event,replacement);
        c.onGapEvent(&event,operation); // Same handle, previous runtime epoch.
        CHECK(c.connectionHandle_==42);
        CHECK(!c.linkCleanupPending());
        CHECK(testTerminations==0);
        // Leave no in-flight discovery for this direct callback countercase.
        c.finishLink(false,ScaleDisconnectReason::HOST_RESET,0);
      } else {
        c.onGapEvent(&event,operation);
        testTerminateStatus=BLE_HS_EBUSY;
        c.service(); CHECK(testTerminations==1);
        for (unsigned retry=0;retry<8;++retry) c.service();
        CHECK(testTerminations==1);
        testNowMs+=SCALE_DISCONNECT_SILENCE_MS;
        testTerminateStatus=0;
        c.service(); CHECK(testTerminations==2);
        event.type=BLE_GAP_EVENT_DISCONNECT;
        event.disconnect.conn.conn_handle=42;
        c.onGapEvent(&event,operation);
        c.service();
        CHECK(!c.linkCleanupPending());
      }
    }
  }
  {
    NimbleScaleClient c(false); ready(c);
    for (unsigned cycle=0;cycle<3;++cycle) {
      c.connectionHandle_=kInvalidHandle;
      c.lifecycleActive_=true;
      c.enterState(NimbleScaleClient::State::Connecting);
      const uint32_t operation=c.beginOperation(CallbackDomain::Link);
      c.disconnect();
      ble_gap_event failed={}; failed.type=BLE_GAP_EVENT_CONNECT;
      failed.connect.status=BLE_HS_ETIMEOUT;
      c.onGapEvent(&failed,operation);
      CHECK(!c.linkCleanupPending());
      CHECK(testTerminations==0);
    }
    CHECK(c.cleanupCount_==3);
  }
  {
    testNowMs=100;
    NimbleScaleClient c(false); ready(c);
    const uint32_t operation=c.linkOperationId_;
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::WriteFailed);
    CHECK(testNowMs==1100 && testTerminations==1);
    CHECK(c.linkCleanupPending() && c.connectionHandle_==kInvalidHandle);
    testNowMs=4000;
    ble_gap_event gone={}; gone.type=BLE_GAP_EVENT_DISCONNECT;
    gone.disconnect.conn.conn_handle=1; gone.disconnect.reason=BLE_HS_HCI_ERR(0x15);
    c.onGapEvent(&gone,operation);
    CHECK(c.linkCleanupPending()); // The callback only publishes completion.
    CHECK(c.communicationSilenceRemainingMs()==SCALE_DISCONNECT_SILENCE_MS);
    CHECK(c.diagnostics().disconnectReason==static_cast<uint8_t>(
        ScaleDisconnectReason::COMMAND_WRITE_FAILED));
    CHECK(c.diagnostics().disconnectStatus==BLE_HS_ETIMEOUT);
    const auto logsBefore=capturedScaleLogs.size();
    c.service();
    CHECK(!c.linkCleanupPending() && c.cleanupCount_==1);
    CHECK(capturedScaleLogs.size()==logsBefore+1);
    CHECK(capturedScaleLogs.back().second=="ble teardown complete raw=533 at_ms=4000");
    CHECK(capturedScaleLogTransport.back()); // BLE stack lines carry the ble hint.
    c.onGapEvent(&gone,operation); // Duplicate completion cannot extend silence.
    testNowMs=4100;
    c.service(); CHECK(c.scanStarts_==0 && testTerminations==1);
    testNowMs=6999;
    CHECK(!c.startScan(nullptr,false,BLE_SCAN_BALANCED_INTERVAL,BLE_SCAN_BALANCED_WINDOW,false));
    testNowMs=7000;
    c.service(); CHECK(c.scanStarts_==1);
    CHECK(c.diagnostics().disconnectSequence==1);
    CHECK(c.diagnostics().commandStatus==BLE_HS_ETIMEOUT);
  }
  for (int terminationStatus : {0,BLE_HS_EALREADY}) {
    NimbleScaleClient c(false); ready(c);
    const uint32_t operation=c.linkOperationId_;
    testTerminateStatus=terminationStatus;
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::WriteFailed);
    testNowMs+=SCALE_DISCONNECT_SILENCE_MS*3;
    for (unsigned retry=0;retry<8;++retry) {
      c.service();
      CHECK(!c.startScan(nullptr,false,BLE_SCAN_BALANCED_INTERVAL,BLE_SCAN_BALANCED_WINDOW,false));
    }
    CHECK(testTerminations==1 && c.scanStarts_==0 && c.linkCleanupPending());
    c.disconnect(); c.disconnect(); // Repeated user cleanup keeps the obligation.
    CHECK(c.linkCleanupPending() && c.cleanupCount_==1);
    CHECK(!c.startScan(nullptr,false,BLE_SCAN_BALANCED_INTERVAL,BLE_SCAN_BALANCED_WINDOW,false));
    ++testSyncGeneration;
    c.service(); CHECK(!c.linkCleanupPending());
    c.beginGeneration(); c.lifecycleActive_=true; c.syncGeneration_=testSyncGeneration;
    c.enterState(NimbleScaleClient::State::Connecting);
    const uint32_t replacement=c.beginOperation(CallbackDomain::Link);
    ble_gap_event event={}; event.type=BLE_GAP_EVENT_CONNECT; event.connect.conn_handle=1;
    c.onGapEvent(&event,replacement);
    event.type=BLE_GAP_EVENT_DISCONNECT; event.disconnect.conn.conn_handle=1;
    c.onGapEvent(&event,operation);
    CHECK(c.connectionHandle_==1 && !c.pendingDisconnect_ && !c.linkCleanupPending());
    CHECK(testTerminations==1);
    c.finishLink(false,ScaleDisconnectReason::HOST_RESET,0);
  }
  for (int terminationStatus : {BLE_HS_EBUSY,BLE_HS_EAGAIN,BLE_HS_ENOMEM}) {
    NimbleScaleClient c(false); ready(c);
    testTerminateStatus=terminationStatus;
    c.disconnect();
    CHECK(c.linkCleanupPending() && testTerminations==1);
    for (unsigned retry=0;retry<8;++retry) c.service();
    CHECK(testTerminations==1);
    testNowMs+=SCALE_DISCONNECT_SILENCE_MS-1;
    c.service(); CHECK(testTerminations==1);
    ++testNowMs;
    testTerminateStatus=0;
    c.service(); CHECK(testTerminations==2 && c.linkCleanupPending());
    testNowMs+=SCALE_DISCONNECT_SILENCE_MS*2;
    c.service(); CHECK(testTerminations==2);
    CHECK(!c.startScan(nullptr,false,BLE_SCAN_BALANCED_INTERVAL,BLE_SCAN_BALANCED_WINDOW,false));
  }
  {
    NimbleScaleClient c(false); ready(c);
    testTerminateStatus=BLE_HS_ENOTCONN;
    c.disconnect();
    CHECK(!c.linkCleanupPending() && testTerminations==1);
    CHECK(c.diagnostics().teardownStatus==BLE_HS_ENOTCONN);
    testNowMs+=SCALE_DISCONNECT_SILENCE_MS;
    CHECK(c.startScan(nullptr,false,BLE_SCAN_BALANCED_INTERVAL,BLE_SCAN_BALANCED_WINDOW,false));
  }
  {
    // A reconnected link owns the sole cleanup slot until GAP acknowledges
    // it, also when the client then ends its own dead link.
    NimbleScaleClient c(false); ready(c);
    ble_gap_event event={}; event.type=BLE_GAP_EVENT_CONNECT; event.connect.conn_handle=8;
    c.onGapEvent(&event,c.linkOperationId_);
    const uint32_t operation=c.linkCleanupOperation_;
    c.disconnect();
    CHECK(c.linkCleanupHandle_==8 && testTerminations==1);
    event.type=BLE_GAP_EVENT_DISCONNECT; event.disconnect.conn.conn_handle=8;
    c.onGapEvent(&event,operation);
    c.service();
    CHECK(!c.linkCleanupPending());
  }
  for (bool earlyGap : {false,true}) {
    testNowMs=100;
    NimbleScaleClient c(false); ready(c);
    const uint32_t operation=c.linkOperationId_;
    CHECK(c.writeOp(ScaleOp::PowerOff)==ScaleCommandResult::WriteFailed);
    CHECK(testNowMs==1100 && testTerminations==0 && c.linkCleanupPending());
    testNowMs=earlyGap ? 1600 : 3099;
    c.service(); CHECK(testTerminations==0);
    if (!earlyGap) {
      ++testNowMs;
      c.service(); CHECK(testTerminations==1 && c.scanStarts_==0);
      testNowMs+=SCALE_DISCONNECT_SILENCE_MS*2;
      c.service(); CHECK(testTerminations==1 && c.scanStarts_==0);
    }
    ble_gap_event gone={}; gone.type=BLE_GAP_EVENT_DISCONNECT;
    gone.disconnect.conn.conn_handle=1; gone.disconnect.reason=BLE_HS_HCI_ERR(0x15);
    c.onGapEvent(&gone,operation);
    CHECK(c.communicationSilenceRemainingMs()==SCALE_DISCONNECT_SILENCE_MS);
    c.service(); CHECK(!c.linkCleanupPending());
    CHECK(c.diagnostics().disconnectStatus==BLE_HS_ETIMEOUT);
    testNowMs+=SCALE_DISCONNECT_SILENCE_MS-1;
    c.service(); CHECK(c.scanStarts_==0);
    ++testNowMs;
    c.service(); CHECK(c.scanStarts_==1);
  }
  {
    NimbleScaleClient c(false); ready(c);
    const uint32_t operation=c.linkOperationId_;
    testOnTerminate=[&] {
      ble_gap_event gone={}; gone.type=BLE_GAP_EVENT_DISCONNECT;
      gone.disconnect.conn.conn_handle=1; gone.disconnect.reason=BLE_HS_HCI_ERR(0x15);
      c.onGapEvent(&gone,operation);
      testNowMs+=100; // The full quiet interval starts when submission returns.
    };
    c.disconnect();
    CHECK(testTerminations==1 && c.communicationSilenceRemainingMs()==SCALE_DISCONNECT_SILENCE_MS);
    CHECK(c.diagnostics().silenceTrigger==static_cast<uint8_t>(NimbleScaleClient::SilenceTrigger::Gap));
    c.service(); CHECK(!c.linkCleanupPending() && testTerminations==1);
    testOnTerminate={};
  }
  {
    NimbleScaleClient c(false); ready(c);
    ble_gap_event gone={}; gone.type=BLE_GAP_EVENT_DISCONNECT;
    gone.disconnect.conn.conn_handle=1; gone.disconnect.reason=BLE_HS_HCI_ERR(0x15);
    c.onGapEvent(&gone,c.linkOperationId_);
    c.disconnect();
    CHECK(!c.linkCleanupPending() && testTerminations==0);
    CHECK(c.lastReason()==ScaleDisconnectReason::USER_REQUEST);
  }
  {
    NimbleScaleClient c(false); ready(c);
    const uint32_t operation=c.linkOperationId_;
    c.disconnect();
    ble_gap_event gone={}; gone.type=BLE_GAP_EVENT_DISCONNECT;
    gone.disconnect.conn.conn_handle=1; gone.disconnect.reason=BLE_HS_HCI_ERR(0x15);
    c.onGapEvent(&gone,operation);
    CHECK(c.linkCleanupGapReceived_);
    ++testSyncGeneration;
    c.service();
    CHECK(!c.linkCleanupPending() && !c.linkCleanupGapReceived_);
    for (const auto &log : capturedScaleLogs) {
      CHECK(log.second.find("ble teardown complete")==std::string::npos);
    }
  }
  {
    NimbleScaleClient c(true); ready(c); // The protocol-ready line is a scale line.
    CHECK(!capturedScaleLogs.empty() && capturedScaleLogs.back().second.find("ready: ")==0);
    CHECK(!capturedScaleLogTransport.back());
  }
  {
    testNowMs=100;
    NimbleScaleClient c(false); ready(c);
    ScaleProtocol heartbeat=*c.protocol_;
    heartbeat.features=kScaleProtocolAcaia.features;
    heartbeat.encodeCommand=kScaleProtocolAcaia.encodeCommand;
    c.protocol_=&heartbeat;
    c.lastHeartbeat_=nowMs()-heartbeat.features.heartbeatPeriodMs;
    testSubmitStatus=BLE_HS_EBUSY;
    for (unsigned attempt=0;attempt<4;++attempt) {
      CHECK(c.heartbeatRequired());
      CHECK(c.writeOp(ScaleOp::Heartbeat)==ScaleCommandResult::WriteFailed);
      CHECK(!c.heartbeatRequired());
      notify(c,20); CHECK(c.newWeightAvailable());
      CHECK(c.isLinkUp());
      testNowMs+=heartbeat.features.heartbeatPeriodMs;
    }
    const uint32_t limit=c.maxPacketPeriodMs();
    while (nowMs()-c.lastPacket_<limit) {
      if (c.heartbeatRequired()) {
        CHECK(c.writeOp(ScaleOp::Heartbeat)==ScaleCommandResult::WriteFailed);
      }
      CHECK(!c.newWeightAvailable());
      testNowMs+=heartbeat.features.heartbeatPeriodMs;
    }
    CHECK(!c.newWeightAvailable());
    CHECK(c.lastReason()==ScaleDisconnectReason::PACKET_TIMEOUT);
    CHECK(!c.isLinkUp());
  }
  for (unsigned iteration=0;iteration<32;++iteration) {
    NimbleScaleClient c(false); ready(c);
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    const uint32_t operation=c.linkOperationId_;
    std::atomic<bool> started{false}, stop{false};
    std::thread callback([&] {
      os_mbuf b={}; b.length=20; b.data[0]=3; b.data[1]=0x0b; b.data[19]=8;
      started.store(true,std::memory_order_release);
      for (unsigned packet=0;packet<8 && !stop.load(std::memory_order_acquire);++packet) {
        c.onNotification(1,10,&b,operation);
      }
    });
    while (!started.load(std::memory_order_acquire)) std::this_thread::yield();
    CHECK(c.writeOp(ScaleOp::PowerOff)==ScaleCommandResult::Ok);
    stop.store(true,std::memory_order_release);
    callback.join();
    const uint32_t sequence=c.notificationSequence();
    notify(c,20);
    CHECK(c.notificationSequence()==sequence);
    CHECK(c.closedCommandGeneration_==c.generation_);
  }
  {
    // A timer-only stream after the first weight still times out.
    testNowMs=100;
    NimbleScaleClient c(false); ready(c);
    ScaleProtocol timerOnly=*c.protocol_;
    timerOnly.features.flags&=~static_cast<uint32_t>(ScaleFeatureTimerInWeightFrame);
    timerOnly.supportedPacketLength=[](int length) { return length==19 || length==20; };
    timerOnly.parseTimer=[](const uint8_t *, int length, uint32_t *timerMs) {
      *timerMs=0;
      return length==19;
    };
    c.protocol_=&timerOnly;
    notify(c,20); CHECK(c.newWeightAvailable());
    const uint32_t limit=c.maxPacketPeriodMs();
    for (uint32_t waited=0; waited<limit; waited+=500) {
      testNowMs+=500;
      notify(c,19);
      CHECK(!c.newWeightAvailable());
    }
    CHECK(!c.isConnected());
    CHECK(c.lastReason()==ScaleDisconnectReason::PACKET_TIMEOUT);
  }
  {
    // Acaia's battery event is a valid packet but not weight: it is never a
    // rejected packet and never keeps a silent weight stream alive.
    testNowMs=100;
    NimbleScaleClient c(false); ready(c);
    c.protocol_=&kScaleProtocolAcaia;
    const uint8_t weightFrame[]={0xef,0xdd,0x0c,8,5,0x68,1,0,0,1,0,0x71,6};
    const uint8_t batteryFrame[]={0xef,0xdd,0x0c,3,6,47,50,6};
    os_mbuf weight={}; weight.length=sizeof(weightFrame);
    memcpy(weight.data,weightFrame,sizeof(weightFrame));
    os_mbuf battery={}; battery.length=sizeof(batteryFrame);
    memcpy(battery.data,batteryFrame,sizeof(batteryFrame));
    CHECK(!c.battery().valid);
    c.onNotification(1,10,&battery,c.linkOperationId_);
    CHECK(!c.newWeightAvailable());
    CHECK(c.battery().valid && c.battery().percent==47 && c.rejectedPackets()==0);
    CHECK(c.battery().receivedAtMs==testNowMs && c.hasValidPacket_);
    ready(c);  // A new connection forgets the previous scale's battery.
    CHECK(!c.battery().valid);
    c.protocol_=&kScaleProtocolAcaia;
    c.onNotification(1,10,&weight,c.linkOperationId_);
    CHECK(c.newWeightAvailable());
    for (uint32_t waited=0; waited<c.maxPacketPeriodMs(); waited+=500) {
      testNowMs+=500;
      c.onNotification(1,10,&battery,c.linkOperationId_);
      CHECK(!c.newWeightAvailable());
    }
    CHECK(!c.isConnected() && !c.battery().valid);
    CHECK(c.lastReason()==ScaleDisconnectReason::PACKET_TIMEOUT);
    CHECK(c.rejectedPackets()==0);
  }
  {
    // The firmware's scaleConnectStepDebugName() names these numbers in its log.
    using State=NimbleScaleClient::State;
    CHECK(int(State::Scanning)==1 && int(State::Connecting)==4 && int(State::DiscoveringServices)==5 &&
          int(State::Subscribing)==8 && int(State::Initializing)==9 && int(State::ExchangingMtu)==12);
    // The LMZ scale: same characteristics as a 2021 Acaia, told apart
    // by its name alone.
    const auto select=[](NimbleScaleClient &c, const char *name) {
      ready(c);
      testGattDiscoveryStatus=0;
      strcpy(c.name_,name);
      for (size_t index=0; index<scaleProtocolCount(); ++index) {
        const char *uuid=scaleProtocolAt(index)->readUuid;
        c.protocolHandles_[index]={};
        if (strcmp(uuid,kScaleProtocolAcaia.readUuid)!=0) continue;
        c.protocolHandles_[index]={10,14,12,14,BLE_GATT_CHR_PROP_NOTIFY,BLE_GATT_CHR_PROP_WRITE,0};
      }
      c.selectProtocolAndDiscoverCccd();
    };
    for (const char *name : {"LUNAR-1A2B3C","PYXIS-1",""}) {
      NimbleScaleClient c(false); select(c,name);
      CHECK(c.protocol_==&kScaleProtocolAcaia);
      c.cccdHandle_=11;
      testGattTerminal(testTake(TestProcedureKind::Descriptors),BLE_HS_EDONE);
      c.service();  // A regular Acaia subscribes at once, as before.
      CHECK(c.state_==NimbleScaleClient::State::Subscribing && !testPending(TestProcedureKind::Mtu));
    }
    for (const int status : {0,BLE_HS_ATT_ERR(6),BLE_HS_EINVAL}) {
      NimbleScaleClient c(false); select(c,"LMZ-1A2B3C");
      CHECK(c.protocol_==&kScaleProtocolLmz);
      c.cccdHandle_=11;
      testGattTerminal(testTake(TestProcedureKind::Descriptors),BLE_HS_EDONE);
      if (status==BLE_HS_EINVAL) testGattDiscoveryStatus=status;  // Not started.
      c.service();
      if (status!=BLE_HS_EINVAL) {
        CHECK(c.state_==NimbleScaleClient::State::ExchangingMtu && c.isConnecting());
        testGattTerminal(testTake(TestProcedureKind::Mtu),status);
        c.service();
      }
      CHECK(c.state_==NimbleScaleClient::State::Subscribing);
      complete(); c.service();
      CHECK(c.state_==NimbleScaleClient::State::Initializing);
      const uint32_t identifiedAt=testNowMs;
      complete(); c.service();
      CHECK(testWrites==3 && testNowMs-identifiedAt==150);  // Between both requests.
      complete(); c.service();
      CHECK(c.isConnected());
      CHECK(capturedScaleLogs.back().second.find("lmz ready name=LMZ-1A2B3C mtu=23")==0);
      // A silent scale is asked again every second, until it sends anything.
      testWrites=0; testNowMs+=999;
      CHECK(!c.newWeightAvailable() && testWrites==0);
      ++testNowMs;
      CHECK(!c.newWeightAvailable() && testWrites==2 && !testPending(TestProcedureKind::Write));
      CHECK(!c.newWeightAvailable() && testWrites==2);
      testNowMs+=1000;
      CHECK(!c.newWeightAvailable() && testWrites==4);
      os_mbuf status_message={}; status_message.length=8;
      const uint8_t bytes[]={0xef,0xdd,8,3,80,2,5,80};
      std::copy(bytes,bytes+8,status_message.data);
      c.onNotification(1,10,&status_message,c.linkOperationId_);
      testNowMs+=1000;
      CHECK(!c.newWeightAvailable() && testWrites==4 && c.battery().percent==80);
      CHECK(c.rejectedPackets()==0);
    }
    {
      NimbleScaleClient c(false); select(c,"LMZ-1A2B3C");
      c.cccdHandle_=11;
      testGattTerminal(testTake(TestProcedureKind::Descriptors),BLE_HS_EDONE);
      c.service();
      testNowMs+=BLE_DISCOVER_TIMEOUT_MS; c.service();  // The scale never answers.
      CHECK(!c.isConnecting() && c.lastReason()==ScaleDisconnectReason::OPERATION_TIMEOUT);
      bool named=false;
      for (const auto &line : capturedScaleLogs) named|=line.second.find("ble error op=mtu ")==0;
      CHECK(named);
      testGattTerminal(testTake(TestProcedureKind::Mtu),0); c.service();  // Too late.
      CHECK(!c.isConnected() && !testPending(TestProcedureKind::Write));
    }
    // What an LMZ or an Acaia scale offers is logged; other scales' logs do not change.
    for (const char *name : {"LMZ-1A2B3C","LUNAR-1A2B3C","PEARLS-1A2B","BOOKOO_SC 123",""}) {
      NimbleScaleClient c(false); ready(c);
      testGattDiscoveryStatus=0;
      strcpy(c.name_,name);
      c.serviceCount_=1; c.services_[0]={1,20};
      c.beginCharacteristicDiscovery();
      capturedScaleLogs.clear();
      const ble_gatt_error more={0,0};
      const TestProcedure discovery=testTake(TestProcedureKind::Characteristics);
      const ble_gatt_chr stream={2,3,BLE_GATT_CHR_PROP_NOTIFY,{{0xfe42}}};
      const ble_gatt_chr readable={4,5,2,{{0x2a26}}};
      discovery.characteristic(1,&more,&stream,discovery.arg);
      discovery.characteristic(1,&more,&readable,discovery.arg);
      if (strncmp(name,"LMZ-",4)==0) {
        CHECK(capturedScaleLogs.size()==1 && capturedScaleLogs[0].second=="lmz chr fe42 props=10");
      } else if (strncmp(name,"LUNAR",5)==0 || strncmp(name,"PEARL",5)==0) {
        CHECK(capturedScaleLogs.size()==1 && capturedScaleLogs[0].second=="acaia chr fe42 props=10");
      } else {
        CHECK(capturedScaleLogs.empty());
      }
      testGattTerminal(discovery,BLE_HS_EDONE); c.service();
      CHECK(c.lastReason()==ScaleDisconnectReason::UNSUPPORTED_SCALE);
    }
  }
  {
    // Its frames arrive as a byte stream: split, joined, or after junk.
    testNowMs=100;
    NimbleScaleClient c(false); ready(c);
    c.protocol_=&kScaleProtocolLmz;
    const auto send=[&c](std::initializer_list<uint8_t> bytes) {
      os_mbuf b={}; b.length=static_cast<uint16_t>(bytes.size());
      std::copy(bytes.begin(),bytes.end(),b.data);
      c.onNotification(1,10,&b,c.linkOperationId_);
    };
    send({0xef});
    CHECK(!c.newWeightAvailable());
    testNowMs+=30;
    send({0xdd,0x0c,0x0c,5,0x1a,0,0,0,1,0,7,0,1,2,0x2f,7,0xef,0xdd,0x0c});
    CHECK(c.newWeightAvailable() && c.rejectedPackets()==0);
    CHECK(fabsf(c.currentWeightSample_.weightG-2.6f)<0.001f);
    CHECK(c.currentWeightSample_.receivedAtMs==testNowMs && c.timerMs()==1200);
    CHECK(!c.newWeightAvailable());
    send({8,5,0x68,1,0,0,1,0,0x71,6});
    CHECK(c.newWeightAvailable() && c.rejectedPackets()==0);
    CHECK(fabsf(c.currentWeightSample_.weightG-36.0f)<0.001f);
    // Junk costs one rejection and never the frame behind it.
    send({1,2,3,0xef,0xdd,0x0c,8,5,0x68,1,0,0,1,0,0x71,6});
    CHECK(c.newWeightAvailable() && c.rejectedPackets()==1);
    CHECK(c.consecutiveRejectedPackets_==0);
    // Each kind of frame is logged twice, however often it arrives.
    capturedScaleLogs.clear();
    for (unsigned repeat=0; repeat<5; ++repeat) {
      send({0xef,0xdd,0x0c,4,0x0b,0,0x80,4,0x8b});
      CHECK(!c.newWeightAvailable() && c.rejectedPackets()==1);
    }
    CHECK(capturedScaleLogs.size()==2);
    CHECK(capturedScaleLogs[0].second=="lmz rx len=9 bytes=EFDD0C040B0080048B");
    // A status with the timer running is a kind of its own (aioacaia
    // captures); the battery level is not.
    capturedScaleLogs.clear();
    for (const uint8_t battery : {0x4a,0x49,0x48,0xca}) {
      send({0xef,0xdd,8,9,battery,2,1,1,0,1,1,1,0x0e,static_cast<uint8_t>(battery+2)});
    }
    CHECK(!c.newWeightAvailable() && capturedScaleLogs.size()==3);
    CHECK(capturedScaleLogs[2].second=="lmz rx len=14 bytes=EFDD0809CA020101000101010ECC");
    // An endless unknown stream still ends the link, with nothing left of it.
    for (unsigned repeat=0; repeat<8; ++repeat) send({9,9,9,9,9,0xef});
    CHECK(!c.newWeightAvailable());
    CHECK(!c.isConnected() && c.lastReason()==ScaleDisconnectReason::INVALID_PACKET_STREAM);
    CHECK(c.streamLength_==0 && c.frameShapes_[0]==0);
  }
  {
    // Every regular Acaia, named or reached without a name, logs its frames
    // and its own timer, and nothing else changes: the writes, decisions and
    // other lines are those this sequence gave before it logged anything.
    struct Run { std::vector<std::string> other; uint32_t rejected, writes, timerMs; float weight; };
    std::vector<std::string> evidence[3];
    Run runs[3];
    const char *const names[]={"LUNAR-1A2B3C","","PEARLS-1A2B"};
    for (int index=0; index<3; ++index) {
      testNowMs=100;
      NimbleScaleClient c(false); ready(c);
      strcpy(c.name_,names[index]);
      c.protocol_=&kScaleProtocolAcaia;
      c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
      c.finishReady();
      const auto send=[&c](std::initializer_list<uint8_t> bytes) {
        os_mbuf b={}; b.length=static_cast<uint16_t>(bytes.size());
        std::copy(bytes.begin(),bytes.end(),b.data);
        c.onNotification(1,10,&b,c.linkOperationId_);
        testNowMs+=10;
        while (c.newWeightAvailable()) {}
      };
      // Info messages of two Lunar 2021 scales: no length the parser accepts.
      send({0xef,0xdd,7,7,2,0x19,1,0,5,1,0x21,8});
      send({0xef,0xdd,7,7,2,0x19,1,0,0x0b,1,0x21,0x0e});
      for (unsigned repeat=0; repeat<2; ++repeat) {  // Status of a real one (aioacaia).
        send({0xef,0xdd,8,9,0x4a,2,1,1,0,1,1,1,0x0e,0x4c});
      }
      // Each shot reports the scale's timer since its own start.
      c.writeOp(ScaleOp::StartTimer);
      for (unsigned repeat=0; repeat<2; ++repeat) {  // Status: timer running.
        send({0xef,0xdd,8,9,0xca,2,1,1,0,1,1,1,0x0e,0xcc});
      }
      send({0xef,0xdd,0x0c,0x0c,5,0,0,0,0,1,0,7,0,0,2,0x14,7});  // Running: 0.2 s.
      c.writeOp(ScaleOp::StopTimer);
      c.writeOp(ScaleOp::StartTimer);
      send({0xef,0xdd,0x0c,8,5,0,0,0,0,1,0,9,5});  // Weight, no timer.
      c.writeOp(ScaleOp::StopTimer);
      c.writeOp(ScaleOp::StartTimer);
      send({0xef,0xdd,0x0c,0x0c,5,0,0,0,0,1,0,7,0,0,0,0x14,5});  // Still at 0.0 s.
      c.writeOp(ScaleOp::StopTimer);
      // However much junk and however many kinds arrive, the lines stay bounded.
      for (uint8_t length=20; length>=1; --length) {
        for (unsigned repeat=0; repeat<4; ++repeat) {
          os_mbuf b={}; b.length=length; b.data[0]=1;
          c.onNotification(1,10,&b,c.linkOperationId_);
          send({0xef,0xdd,0x0c,8,5,0,0,0,0,1,0,9,5});  // Keeps the link up.
        }
      }
      testNowMs+=1000; c.newWeightAvailable();  // No identify retry: that is LMZ only.
      Run &run=runs[index];
      for (const auto &line : capturedScaleLogs) {
        (line.second.compare(0,6,"acaia ")==0 ? evidence[index] : run.other).push_back(line.second);
      }
      run.rejected=c.rejectedPackets(); run.writes=testWrites;
      run.timerMs=c.timerMs(); run.weight=c.currentWeightSample_.weightG;
      CHECK(c.isConnected());
    }
    for (int index=0; index<3; ++index) {
      const std::vector<std::string> &lines=evidence[index];
      const std::string name=names[index];
      CHECK(lines.size()==1+3+24);  // Ready, three stops, two frames of twelve kinds.
      CHECK(lines[0]=="acaia ready name="+name+" mtu=23 props=00/04");
      const auto has=[&lines](const std::string &line) {
        return std::find(lines.begin(),lines.end(),line)!=lines.end();
      };
      CHECK(has("acaia rx len=12 bytes=EFDD07070219010005012108"));
      CHECK(has("acaia rx len=12 bytes=EFDD0707021901000B01210E"));
      CHECK(has("acaia rx len=14 bytes=EFDD08094A020101000101010E4C"));
      CHECK(has("acaia rx len=14 bytes=EFDD0809CA020101000101010ECC"));
      CHECK(has("acaia rx len=17 bytes=0100000000000000000000000000000000"));  // Junk is apart from whole frames.
      CHECK(has("acaia rx len=17 bytes=EFDD0C0C05000000000100070000021407"));
      std::vector<std::string> stops;
      for (const auto &line : lines) if (line.find("timer at stop")!=std::string::npos) stops.push_back(line);
      CHECK(stops==(std::vector<std::string>{"acaia timer at stop ms=200 rejected_total=6",
                                             "acaia timer at stop ms=none rejected_total=6",
                                             "acaia timer at stop ms=0 rejected_total=6"}));
    }
    for (const Run &run : runs) {
      CHECK(run.other.size()==12 && run.other==runs[0].other);
      CHECK(run.rejected==86 && run.writes==6 && run.timerMs==420000 && run.weight==0.0f);
    }
  }
  {
    // Once per connection, a weight the regular parser misreads or rejects.
    const auto connect=[](NimbleScaleClient &c, const ScaleProtocol *protocol) {
      ready(c); strcpy(c.name_,"PEARLS-1A2B"); c.protocol_=protocol; c.finishReady();
      capturedScaleLogs.clear();
    };
    const auto send=[](NimbleScaleClient &c, std::initializer_list<uint8_t> bytes) {
      os_mbuf b={}; b.length=static_cast<uint16_t>(bytes.size());
      std::copy(bytes.begin(),bytes.end(),b.data);
      c.onNotification(1,10,&b,c.linkOperationId_);
      c.newWeightAvailable();
    };
    const auto differs=[] {
      std::vector<std::string> lines;
      for (const auto &line : capturedScaleLogs) {
        if (line.second.find("weight differs")!=std::string::npos) lines.push_back(line.second);
      }
      return lines;
    };
    NimbleScaleClient c(false); connect(c,&kScaleProtocolAcaia);
    for (unsigned repeat=0; repeat<2; ++repeat) send(c,{0xef,0xdd,0x0c,8,5,0x70,0x11,1,0,2,0,0x7b,0x16});
    CHECK(differs()==std::vector<std::string>{
        "acaia weight differs regular_cg=4464 full_cg=70000 bytes=EFDD0C08057011010002007B16"});
    CHECK(fabsf(c.currentWeightSample_.weightG-44.64f)<0.001f);  // Unchanged: a known defect.
    connect(c,&kScaleProtocolAcaia);
    send(c,{0xef,0xdd,0x0c,8,5,0xa0,0x86,1,0,5,0,0xae,0x8b});  // Five decimals: ounces.
    CHECK(differs()==std::vector<std::string>{
        "acaia weight differs regular_cg=rejected full_cg=2835 bytes=EFDD0C0805A08601000500AE8B"});
    // A silent Acaia is not identified again: that retry is the LMZ one.
    {
      NimbleScaleClient silent(false); connect(silent,&kScaleProtocolAcaia);
      testWrites=0; testNowMs+=1500;
      CHECK(!silent.newWeightAvailable() && testWrites==0);
    }
    // The legacy protocol logs too; its frames carry no timer the client reads.
    connect(c,&kScaleProtocolAcaiaLegacy);
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    c.writeOp(ScaleOp::StartTimer); c.writeOp(ScaleOp::StopTimer);
    bool stopped=false;
    for (const auto &line : capturedScaleLogs) {
      stopped|=line.second.find("acaia_legacy timer at stop ms=none rejected_total=")==0;
    }
    CHECK(stopped && differs().empty());
  }
  {
    // Timer commands count up and keep 250 ms apart, whatever is sent between
    // them; a tare never waits.
    NimbleScaleClient c(false); ready(c);
    c.protocol_=&kScaleProtocolLmz;
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    const auto run=[&c](ScaleOp op, uint32_t waitedMs, const char *bytes) {
      capturedScaleLogs.clear();
      const uint32_t before=testNowMs;
      CHECK(c.writeOp(op)==ScaleCommandResult::Ok);
      CHECK(testNowMs-before==waitedMs);
      bool found=false;
      for (const auto &line : capturedScaleLogs) found|=line.second.find(bytes)!=std::string::npos;
      CHECK(found);
    };
    testOnDelay=[] {};
    run(ScaleOp::ResetTimer,0,"bytes=EF DD 0D 00 01 00 01");
    run(ScaleOp::StartTimer,250,"bytes=EF DD 0D 01 00 01 00");
    CHECK(c.timerSpacingRemainingMs()==250);
    testNowMs+=50;
    run(ScaleOp::Tare,0,"bytes=EF DD 04 00 00 00");
    run(ScaleOp::Heartbeat,0,"bytes=EF DD 00 02 00 02 00");
    run(ScaleOp::StopTimer,200,"lmz timer at stop ms=0");
    CHECK(c.timerCommands_==3);
    // Only a command that went out counts.
    testNowMs+=250;
    CHECK(c.timerSpacingRemainingMs()==0);
    testSubmitStatus=BLE_HS_EBUSY;
    CHECK(c.writeOp(ScaleOp::ResetTimer)==ScaleCommandResult::WriteFailed);
    testSubmitStatus=0;
    run(ScaleOp::ResetTimer,0,"bytes=EF DD 0D 03 01 03 01");
    c.protocol_=&kScaleProtocolAcaia;  // Unchanged: no counter and no wait.
    CHECK(c.timerSpacingRemainingMs()==0);
    run(ScaleOp::ResetTimer,0,"bytes=EF DD 0D 00 01 00 01");
    run(ScaleOp::StartTimer,0,"bytes=EF DD 0D 00 00 00 00");
  }
  {
    // Bookoo carries the battery in its weight frame; without the capability
    // (WeighMyBru shares the envelope) the same frame reports none.
    NimbleScaleClient c(false); ready(c);
    os_mbuf b={}; b.length=20; b.data[0]=3; b.data[1]=0x0b; b.data[13]=62;
    for (unsigned i=0;i<19;++i) b.data[19]^=b.data[i];
    c.onNotification(1,10,&b,c.linkOperationId_);
    CHECK(c.newWeightAvailable());
    CHECK(c.battery().valid && c.battery().percent==62);
    ready(c);
    c.protocol_=&kScaleProtocolWeighMyBru;
    c.onNotification(1,10,&b,c.linkOperationId_);
    CHECK(c.newWeightAvailable() && !c.battery().valid);
  }
  for (bool first : {false, true}) {
    for (bool stale : {false, true}) {
      for (bool wrap : {false, true}) {
        testNowMs=wrap ? UINT32_MAX-2000ULL : 100;
        NimbleScaleClient c(false); ready(c);
        if (!first) { notify(c,20); CHECK(c.newWeightAvailable()); }
        const uint32_t limit=first ? FIRST_PACKET_TIMEOUT_MS : 8000;
        testNowMs+=stale ? 0 : limit-1;
        notify(c,20);
        testNowMs+=stale ? limit : 1;
        CHECK(c.newWeightAvailable()==!stale);
        CHECK(c.isConnected()==!stale);
        if (stale) CHECK(c.lastReason()==(first
            ? ScaleDisconnectReason::FIRST_PACKET_TIMEOUT
            : ScaleDisconnectReason::PACKET_TIMEOUT));
        else CHECK(c.hasValidPacket_ && elapsedMs(c.lastPacket_)==1);
      }
    }
  }
  for (bool first : {false, true}) {
    for (unsigned invalid=0; invalid<3; ++invalid) {
      testNowMs=100;
      NimbleScaleClient c(false); ready(c);
      if (!first) { notify(c,20); CHECK(c.newWeightAvailable()); }
      const uint32_t limit=first ? FIRST_PACKET_TIMEOUT_MS : 8000;
      testNowMs+=limit-1;
      if (invalid==0) notify(c,19); // Fresh but truncated.
      if (invalid==1) {
        os_mbuf b={}; b.length=20; b.data[0]=3; b.data[1]=0x0b; b.data[19]=8;
        c.onNotification(1,10,&b,c.linkOperationId_+1);
      }
      ++testNowMs;
      if (invalid==2) notify(c,20); // First valid frame arrived too late.
      CHECK(!c.newWeightAvailable()); CHECK(!c.isConnected());
      CHECK(c.lastReason()==(first ? ScaleDisconnectReason::FIRST_PACKET_TIMEOUT
                                  : ScaleDisconnectReason::PACKET_TIMEOUT));
    }
  }
  {
    NimbleScaleClient c(false); ready(c);
    os_mbuf b={}; b.length=20; b.data[0]=3; b.data[1]=0x0b;
    b.data[3]=0x12; b.data[4]=0x34;
    b.data[6]='-'; b.data[8]=0x1f; b.data[9]=0x40;
    for (unsigned i=0;i<19;++i) b.data[19]^=b.data[i];
    for (unsigned invalid=0;invalid<2;++invalid) {
      b.data[invalid ? 19 : 1]^=1;
      if (!invalid) b.data[19]^=1; // Wrong type with an otherwise valid checksum.
      c.onNotification(1,10,&b,c.linkOperationId_);
      CHECK(!c.newWeightAvailable());
      CHECK(!c.hasValidPacket_);
      b.data[invalid ? 19 : 1]^=1;
      if (!invalid) b.data[19]^=1;
    }
    c.onNotification(1,10,&b,c.linkOperationId_);
    CHECK(c.newWeightAvailable()); CHECK(c.weightSample().weightG==-80.0f);
    CHECK(c.currentTimerMs_==0x1234);
    CHECK(c.rejectedPackets()==2);
    CHECK(kScaleProtocolGenericFf11.features.has(ScaleFeaturePowerOff));
    CHECK(!kScaleProtocolAcaia.features.has(ScaleFeaturePowerOff));
    CHECK(kScaleProtocolDifluid.features.has(ScaleFeaturePowerOff));
    // Heartbeats land inside each scale's keep-alive timeout with margin.
    CHECK(kScaleProtocolDecent.features.heartbeatPeriodMs <= 5000 * 4 / 5);
    CHECK(kScaleProtocolDifluid.features.heartbeatPeriodMs <= 5000 * 4 / 5);
    CHECK(!kScaleProtocolFelicita.features.has(ScaleFeaturePowerOff));
  }
  {
    NimbleScaleClient c(false);
    c.beginGeneration();
    c.state_ = NimbleScaleClient::State::Scanning;
    const uint32_t operation = c.beginOperation(CallbackDomain::Scan);
    uint8_t firstName[] = "BOOKOO first";
    uint8_t secondName[] = "BOOKOO second";
    testAdvertisementParseStatus = 0;
    testAdvertisementFields = {firstName, sizeof(firstName) - 1, 1, 0, nullptr};
    ble_gap_disc_desc first = {{0, {1, 2, 3, 4, 5, 6}},
                              BLE_HCI_ADV_RPT_EVTYPE_ADV_IND, nullptr, 0};
    c.onAdvertisement(first, operation);
    char mac[32] = {};
    char name[32] = {};
    // Publication after the consumption lock releases must remain pending,
    // while the first call returns its coherent address/name pair.
    testAfterCriticalExit = [&] {
      testAdvertisementFields.name = secondName;
      testAdvertisementFields.name_len = sizeof(secondName) - 1;
      first.addr.val[0] = 7;
      c.onAdvertisement(first, operation);
    };
    CHECK(c.takeSeenAdvertisement(mac, sizeof(mac), name, sizeof(name)));
    CHECK(strcmp(mac, "06:05:04:03:02:01") == 0);
    CHECK(strcmp(name, "BOOKOO first") == 0);
    CHECK(c.takeSeenAdvertisement(mac, sizeof(mac), name, sizeof(name)));
    CHECK(strcmp(mac, "06:05:04:03:02:07") == 0);
    CHECK(strcmp(name, "BOOKOO second") == 0);
    CHECK(!c.takeSeenAdvertisement(mac, sizeof(mac), name, sizeof(name)));
    c.onAdvertisement(first, operation + 1);
    CHECK(!c.takeSeenAdvertisement(mac, sizeof(mac), name, sizeof(name)));
    // Latest identity survives candidate-slot eviction and small destinations
    // keep the public truncation/termination behavior.
    for (unsigned i = 0; i < kCandidateCount + 2; ++i) {
      first.addr.val[0] = static_cast<uint8_t>(i);
      c.onAdvertisement(first, operation);
    }
    CHECK(c.takeSeenAdvertisement(mac, 3, name, 1));
    CHECK(strcmp(mac, "06") == 0 && name[0] == '\0');
    c.onAdvertisement(first, operation);
    CHECK(c.takeSeenAdvertisement(nullptr, 0, nullptr, 0));
    CHECK(!c.seenPending_ && testCriticalDepth == 0);
    testAdvertisementParseStatus = BLE_HS_EINVAL;
    testAdvertisementFields = {};
  }
  {
    NimbleScaleClient c(false);
    CHECK(c.beginConfiguredScan(false));
    c.enterState(NimbleScaleClient::State::Backoff, 1);
    advertise(c, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND);
    CHECK(!c.candidatePending_);
    c.enterState(NimbleScaleClient::State::Scanning);
    // A payload NimBLE cannot parse is counted and never becomes a candidate.
    const uint32_t malformed = c.malformedAdvertisements_;
    advertise(c, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND, "BOOKOO Mini", BLE_HS_EINVAL);
    CHECK(!c.candidatePending_ && c.malformedAdvertisements_ == malformed + 1);
    advertise(c, BLE_HCI_ADV_RPT_EVTYPE_ADV_NONCONN_IND);
    CHECK(!c.candidatePending_);

    c.clearScanData();
    advertise(c, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND, "");
    CHECK(!c.candidatePending_);
    advertise(c, BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP);
    CHECK(c.candidatePending_ && c.scanResponses_ == 1);
  }
  {
    NimbleScaleClient c(false); ready(c);
    c.finishLink(false, ScaleDisconnectReason::REMOTE_DISCONNECTED,
                 BLE_HS_HCI_ERR(0x13));
    CHECK(capturedScaleLogs.back().first == kScaleLogInfoSeverity);
    CHECK(capturedScaleLogs.back().second.find("ble error op=link") == 0);
    CHECK(capturedScaleLogs.back().second.find("reason=remote disconnected") !=
          std::string::npos);
    testNowMs += c.backoff_.remainingMs(testNowMs);
    c.service();
    CHECK(c.state_ == NimbleScaleClient::State::Scanning);
    CHECK(c.connectAttemptsTotal_ == 0);
  }
  for (const int status : {BLE_HS_HCI_ERR(0x08), BLE_HS_HCI_ERR(0x15)}) {
    NimbleScaleClient c(false); ready(c);
    c.activeCommand_ = status == BLE_HS_HCI_ERR(0x15) ? 0 : 0xff;
    c.finishLink(false, mapRawDisconnectReason(status), status);
    CHECK(capturedScaleLogs.back().first == kScaleLogWarningSeverity);
    CHECK(c.lastReason() != ScaleDisconnectReason::REMOTE_DISCONNECTED ||
          capturedScaleLogs.back().second.find("reason=scale powered off") !=
              std::string::npos);
  }
  {
    // An advertising scale that never completes a connection: every failed
    // attempt releases the acquisition hold, and after three its
    // advertisements rest for the cooldown instead of re-arming it. The
    // working link it lost first (the scale switched off) is not one of them.
    NimbleScaleClient c(false); ready(c);
    c.finishLink(false, ScaleDisconnectReason::REMOTE_DISCONNECTED,
                 BLE_HS_HCI_ERR(0x15));
    static bool held = false;
    EspressoScaleBLE facade(false);
    facade.setAcquisitionObserver([](bool value, uint32_t) { held = value; });
    auto attempt = [&] {
      if (c.state_ == NimbleScaleClient::State::Backoff) {
        testNowMs += c.backoff_.remainingMs(testNowMs);
        c.service();
      }
      advertise(c, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND);
      c.service();
      testNowMs += SCALE_CONNECT_SETTLE_MS;
      c.service();
    };
    for (unsigned count = 0; count < kFailedConnectCooldownAttempts; ++count) {
      attempt();
      CHECK(c.state_ == NimbleScaleClient::State::Backoff && !held);
    }
    CHECK(c.connectAttemptsTotal_ == kFailedConnectCooldownAttempts);
    attempt();
    CHECK(!held && c.connectAttemptsTotal_ == kFailedConnectCooldownAttempts);
    testNowMs += kFailedConnectCooldownMs;
    attempt();
    CHECK(c.connectAttemptsTotal_ == kFailedConnectCooldownAttempts + 1U);
    CHECK(c.backoff_.failureCount() == kFailedConnectCooldownAttempts + 2U);
    CHECK(c.state_ == NimbleScaleClient::State::Backoff && !held);
    facade.setAcquisitionObserver(nullptr);
  }
  {
    // An advertisement that races the release at the end of an attempt
    // cannot re-arm the hold after the attempt is over.
    NimbleScaleClient c(false);
    static NimbleScaleClient *racing = nullptr;
    static bool held = false;
    racing = &c;
    EspressoScaleBLE facade(false);
    facade.setAcquisitionObserver([](bool value, uint32_t) {
      held = value;
      if (!value) advertise(*racing, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND);
    });
    CHECK(c.beginConfiguredScan(false));
    advertise(c, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND);
    CHECK(held);
    c.disconnect();
    CHECK(!held && !c.acquisitionHeld_);
    facade.setAcquisitionObserver(nullptr);
  }
  {
    NimbleScaleClient c(false); ready(c);
    testOnSubmit=[] { xTaskNotifyGive(xTaskGetCurrentTaskHandle()); };
    testOnWait=[] { complete(); };
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::Ok);
    CHECK(testTerminations==0);
    CHECK(testWakeCount==1); // ATT must not consume the worker's wakeup.
  }
  {
    NimbleScaleClient c(false); ready(c);
    testOnSubmit=[] { complete(); };
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::Ok);
  }
  {
    testNowMs=100;
    NimbleScaleClient c(false); ready(c);
    notify(c,20);
    const uint32_t linkOperation=c.linkOperationId_;
    ble_gap_event e={}; e.type=BLE_GAP_EVENT_DISCONNECT;
    e.disconnect.reason=BLE_HS_HCI_ERR(8); e.disconnect.conn.conn_handle=1;
    c.onGapEvent(&e,linkOperation);
    CHECK(c.communicationSilenceRemainingMs()==SCALE_DISCONNECT_SILENCE_MS);
    CHECK(c.rxCount_==0);
    CHECK(c.diagnostics().silenceTrigger==static_cast<uint8_t>(
        NimbleScaleClient::SilenceTrigger::Gap));
    const unsigned callsAtDisconnect=testRadioProcedures;
    bool invoked=false;
    CHECK(c.submitRadioProcedure(false,[&] { invoked=true; return 0; })==
          BLE_HS_EBUSY);
    CHECK(!invoked);
    CHECK(c.rssi()==SCALE_LINK_RSSI_UNAVAILABLE);
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::NotConnected);
    CHECK(testRadioProcedures==callsAtDisconnect);
    testNowMs+=SCALE_DISCONNECT_SILENCE_MS-1;
    CHECK(!c.startScan(nullptr,false,BLE_SCAN_BALANCED_INTERVAL,
                       BLE_SCAN_BALANCED_WINDOW,false));
    CHECK(testRadioProcedures==callsAtDisconnect);
    ++testNowMs;
    CHECK(!c.communicationSilenced());
    CHECK(c.beginConfiguredScan(false));
    CHECK(testRadioProcedures==callsAtDisconnect+1);
  }
  {
    testNowMs=100;
    NimbleScaleClient c(false);
    testRuntimeReady=true; testSyncGeneration=1;
    c.beginGeneration(); c.lifecycleActive_=true; c.syncGeneration_=1;
    c.enterState(NimbleScaleClient::State::Connecting);
    const uint32_t operation=c.beginOperation(CallbackDomain::Link);
    ble_gap_event e={}; e.type=BLE_GAP_EVENT_CONNECT;
    e.connect.conn_handle=42;
    c.onGapEvent(&e,operation);
    e.type=BLE_GAP_EVENT_DISCONNECT;
    e.disconnect.conn.conn_handle=42;
    e.disconnect.reason=BLE_HS_HCI_ERR(8);
    c.onGapEvent(&e,operation);
    CHECK(c.pendingDisconnect_);
    CHECK(c.communicationSilenceRemainingMs()==SCALE_DISCONNECT_SILENCE_MS);
    const unsigned procedures=testRadioProcedures;
    c.service();
    CHECK(c.lastReason()==ScaleDisconnectReason::SUPERVISION_TIMEOUT);
    CHECK(testRadioProcedures==procedures);
  }
  {
    NimbleScaleClient c(false);
    testRuntimeReady=true; testSyncGeneration=1;
    c.beginGeneration(); c.lifecycleActive_=true; c.syncGeneration_=1;
    c.enterState(NimbleScaleClient::State::Connecting);
    const uint32_t oldOperation=c.beginOperation(CallbackDomain::Link);
    ble_gap_event e={}; e.type=BLE_GAP_EVENT_CONNECT;
    e.connect.conn_handle=42;
    c.onGapEvent(&e,oldOperation);
    CHECK(c.connectionHandle_==42);
    e.type=BLE_GAP_EVENT_DISCONNECT;
    e.disconnect.conn.conn_handle=43;
    c.onGapEvent(&e,oldOperation);
    CHECK(!c.pendingDisconnect_);
    testSyncGeneration=2;
    c.service();
    CHECK(c.lastReason()==ScaleDisconnectReason::HOST_RESET);
    CHECK(c.connectionHandle_==kInvalidHandle);
    c.beginGeneration(); c.lifecycleActive_=true; c.syncGeneration_=2;
    c.enterState(NimbleScaleClient::State::Connecting);
    const uint32_t newOperation=c.beginOperation(CallbackDomain::Link);
    e.disconnect.conn.conn_handle=42;
    c.onGapEvent(&e,oldOperation);
    CHECK(!c.pendingDisconnect_);
    e.type=BLE_GAP_EVENT_CONNECT;
    e.connect.conn_handle=42;
    c.onGapEvent(&e,newOperation);
    e.type=BLE_GAP_EVENT_DISCONNECT;
    e.disconnect.conn.conn_handle=42;
    c.onGapEvent(&e,newOperation);
    CHECK(c.pendingDisconnect_);
  }
  {
    NimbleScaleClient c(false);
    c.beginGeneration(); c.lifecycleActive_=true;
    c.enterState(NimbleScaleClient::State::Connecting);
    const uint32_t operation=c.beginOperation(CallbackDomain::Link);
    ble_gap_event e={}; e.type=BLE_GAP_EVENT_CONNECT;
    e.connect.status=BLE_HS_HCI_ERR(8); e.connect.conn_handle=42;
    c.onGapEvent(&e,operation);
    CHECK(c.connectionHandle_==kInvalidHandle);
  }
  {
    testNowMs=UINT32_MAX-500ULL;
    NimbleScaleClient c(false); ready(c);
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    CHECK(c.writeOp(ScaleOp::PowerOff)==ScaleCommandResult::Ok);
    testNowMs+=SCALE_DISCONNECT_SILENCE_MS-1;
    CHECK(c.communicationSilenceRemainingMs()==1);
    ++testNowMs;
    CHECK(!c.communicationSilenced());
  }
  {
    testNowMs=100;
    NimbleScaleClient c(false); ready(c);
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    CHECK(c.writeOp(ScaleOp::PowerOff)==ScaleCommandResult::Ok);
    testNowMs+=500;
    ble_gap_event e={}; e.type=BLE_GAP_EVENT_DISCONNECT;
    e.disconnect.reason=BLE_HS_HCI_ERR(8); e.disconnect.conn.conn_handle=1;
    c.onGapEvent(&e,c.linkOperationId_);
    CHECK(c.communicationSilenceRemainingMs()==SCALE_DISCONNECT_SILENCE_MS);
    testNowMs+=SCALE_DISCONNECT_SILENCE_MS-1;
    CHECK(c.communicationSilenced());
    ++testNowMs;
    CHECK(!c.communicationSilenced());
  }
  {
    testNowMs=100;
    NimbleScaleClient c(false); ready(c);
    bool nestedSubmitted=false;
    CHECK(c.submitRadioProcedure(false,[&] {
      CHECK(c.submitRadioProcedure(false,[&] {
        nestedSubmitted=true;
        return 0;
      })==BLE_HS_EBUSY);
      return 0;
    })==0);
    CHECK(!nestedSubmitted);
  }
  {
    testNowMs=100;
    NimbleScaleClient c(false); ready(c);
    const uint32_t operation=c.linkOperationId_;
    testAfterCriticalExit=[&] {
      ble_gap_event e={}; e.type=BLE_GAP_EVENT_DISCONNECT;
      e.disconnect.reason=BLE_HS_HCI_ERR(8);
      e.disconnect.conn.conn_handle=1;
      c.onGapEvent(&e,operation);
    };
    bool silencedDuringSubmit=false;
    CHECK(c.submitRadioProcedure(false,[&] {
      silencedDuringSubmit=c.communicationSilenced();
      bool nestedSubmitted=false;
      CHECK(c.submitRadioProcedure(false,[&] {
        nestedSubmitted=true;
        return 0;
      })==BLE_HS_EBUSY);
      CHECK(!nestedSubmitted);
      return 0;
    })==0);
    CHECK(!silencedDuringSubmit);
    CHECK(c.pendingDisconnect_);
    CHECK(c.communicationSilenceRemainingMs()==SCALE_DISCONNECT_SILENCE_MS);
    testAfterCriticalExit={};
  }
  {
    NimbleScaleClient c(false); ready(c);
    const int raw=BLE_HS_HCI_ERR(8);
    CHECK(c.armGapSilenceIfCurrent({c.linkOperationId_,1,raw}));
    c.finishLink(true,ScaleDisconnectReason::DISCOVERY_FAILED,BLE_HS_EBUSY);
    CHECK(c.lastReason()==ScaleDisconnectReason::SUPERVISION_TIMEOUT);
    CHECK(c.diagnostics().disconnectStatus==raw);
    CHECK(testTerminations==0);
  }
  {
    testNowMs=100;
    NimbleScaleClient c(false); ready(c);
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    ScaleProtocol paced=*c.protocol_;
    paced.features.minimumCommandIntervalMs=100;
    c.protocol_=&paced;
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::Ok);
    const uint32_t linkOperation=c.linkOperationId_;
    testAfterCriticalExit=[&] {
      ble_gap_event e={}; e.type=BLE_GAP_EVENT_DISCONNECT;
      e.disconnect.reason=BLE_HS_HCI_ERR(8); e.disconnect.conn.conn_handle=1;
      c.onGapEvent(&e,linkOperation);
    };
    CHECK(c.writeOp(ScaleOp::StopTimer)!=ScaleCommandResult::Ok);
    CHECK(testWrites==1);
    CHECK(c.communicationSilenced());
    testAfterCriticalExit={};
  }
  {
    NimbleScaleClient c(false); ready(c);
    ScaleProtocol timerOnly=*c.protocol_;
    timerOnly.features.flags&=~static_cast<uint32_t>(ScaleFeatureTimerInWeightFrame);
    timerOnly.parseWeight=[](const uint8_t *,int,float *) { return false; };
    timerOnly.parseTimer=[](const uint8_t *,int,uint32_t *timer) {
      *timer=0;
      return true;
    };
    c.protocol_=&timerOnly;
    for (size_t i=0;i<kRxFrameCount;++i) notify(c,20);
    size_t replenished=0;
    std::function<void()> replenish;
    replenish=[&] {
      if (c.rxCount_<kRxFrameCount) {
        testAfterCriticalExit={};
        notify(c,20);
        ++replenished;
      }
      testAfterCriticalExit=replenish;
    };
    testAfterCriticalExit=replenish;
    CHECK(!c.newWeightAvailable());
    testAfterCriticalExit={};
    CHECK(replenished==kRxFrameCount);
    CHECK(c.rxCount_==kRxFrameCount);
  }
  for (const int status : {BLE_HS_EBUSY, BLE_HS_EAGAIN, BLE_HS_ENOMEM}) {
    NimbleScaleClient c(false); ready(c);
    testSubmitStatus=status;
    CHECK(c.writeOp(ScaleOp::SetVolume)==ScaleCommandResult::WriteFailed);
    CHECK(c.isConnected()); CHECK(testTerminations==0);
    CHECK(c.diagnostics().commandStatus==status);
    CHECK(c.diagnostics().disconnectSequence==0);
    testSubmitStatus=0; testOnSubmit=[] { complete(); };
    CHECK(c.writeOp(ScaleOp::StopTimer)==ScaleCommandResult::Ok);
    CHECK(c.diagnostics().commandStatus==status);
  }
  {
    NimbleScaleClient c(false); ready(c);
    testOnWait=[] { complete(BLE_HS_ATT_ERR(3)); };
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::WriteFailed);
    CHECK(c.isConnected()); CHECK(testTerminations==0);
    CHECK(c.diagnostics().commandStatus==BLE_HS_ATT_ERR(3));
    CHECK(capturedScaleLogs.size()==3);
    CHECK(capturedScaleLogs[1].first==kScaleLogWarningSeverity);
    CHECK(capturedScaleLogs[1].second.find(
        "op=tare domain=att raw=259 hex=0x103 code=0x03")!=std::string::npos);
  }
  for (const bool response : {false,true}) {
    NimbleScaleClient c(false); ready(c);
    if (!response) c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    testSubmitStatus=BLE_HS_EUNKNOWN;
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::WriteFailed);
    CHECK(!c.isConnected()); CHECK(testTerminations==1);
  }
  {
    NimbleScaleClient c(false); ready(c);
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::Ok);
    testSubmitStatus=BLE_HS_ENOMEM;
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::WriteFailed);
    CHECK(c.isConnected()); CHECK(testTerminations==0);
  }
  for (const bool response : {false,true}) {
    NimbleScaleClient c(false); ready(c);
    ScaleProtocol paced=*c.protocol_;
    paced.features.minimumCommandIntervalMs=100;
    c.protocol_=&paced;
    if (!response) c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    else testOnSubmit=[] { complete(); };
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::Ok);
    const uint64_t firstAt=testNowMs;
    CHECK(c.writeOp(ScaleOp::StopTimer)==ScaleCommandResult::Ok);
    CHECK(testNowMs-firstAt==100); CHECK(testWrites==2);
    CHECK(capturedScaleLogs.size()==4);
    CHECK(capturedScaleLogs[2].second.find(response
        ? "ble tx command/stop_timer response=1 bytes=03 0A 05 00 00 0C"
        : "ble tx command/stop_timer response=0 bytes=03 0A 05 00 00 0C")!=std::string::npos);
    CHECK(capturedScaleLogs[3].second.find("gap_ms=100")!=std::string::npos);
  }
  for (bool response : {false, true}) {
    for (unsigned mode = 0; mode < 3; ++mode) {
      NimbleScaleClient c(false); ready(c);
      if (response) testOnSubmit=[] { complete(); };
      else c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
      CHECK(c.writeOp(ScaleOp::StopTimer)==ScaleCommandResult::Ok);
      const uint64_t previousWriteAt = testNowMs;
      const uint32_t beforeSpacing = c.notificationSequence();
      bool notified = false;
      testOnDelay = [&] {
        if (!notified) { notify(c,20); notified=true; }
      };
      struct Context { NimbleScaleClient *client; unsigned mode; uint64_t dueAt; uint32_t oldBoundary; };
      Context context{&c, mode, previousWriteAt + 100, beforeSpacing};
      const ScaleCommandAdmission admission{
        [](void *opaque, uint32_t &boundary) {
          auto &ctx = *static_cast<Context *>(opaque);
          CHECK(testCriticalDepth==0);
          CHECK(testNowMs >= ctx.dueAt);
          CHECK(ctx.client->newWeightAvailable());
          boundary = ctx.client->notificationSequence();
          CHECK(boundary > ctx.oldBoundary); // Spacing-window zero is preflight data.
          if (ctx.mode==1) notify(*ctx.client,20); // Final admission must recheck it.
          return ctx.mode!=0;
        }, &context};
      const ScaleCommandResult result = c.writeOp(ScaleOp::Tare,0,&admission);
      CHECK(result==(mode==2 ? ScaleCommandResult::Ok : ScaleCommandResult::Deferred));
      CHECK(testWrites==(mode==2 ? 2U : 1U));
      CHECK(c.isConnected());
      CHECK(c.gattOperationId_==0);
      CHECK(c.diagnostics_.commandFailureSequence==0);
      testOnDelay={};
    }
  }
  {
    testNowMs=UINT32_MAX-50ULL;
    NimbleScaleClient c(false); ready(c);
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::Ok);
    const uint64_t firstAt=testNowMs;
    CHECK(c.writeOp(ScaleOp::StopTimer)==ScaleCommandResult::Ok);
    CHECK(testNowMs-firstAt==100); CHECK(testWrites==2);
  }
  {
    NimbleScaleClient c(false); ready(c);
    c.pendingDisconnect_=true;
    c.pendingDisconnectStatus_=BLE_HS_HCI_ERR(8);
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::NotConnected);
    CHECK(testWrites==0); CHECK(!c.isConnected());
    CHECK(c.lastReason()==ScaleDisconnectReason::SUPERVISION_TIMEOUT);
  }
  {
    NimbleScaleClient c(false); ready(c);
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    CHECK(c.writeOp(ScaleOp::PowerOff)==ScaleCommandResult::Ok);
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::NotConnected);
    CHECK(testWrites==1);
    CHECK(c.communicationSilenceRemainingMs()==SCALE_DISCONNECT_SILENCE_MS);
    testNowMs+=SCALE_DISCONNECT_SILENCE_MS-1;
    CHECK(c.communicationSilenced());
    ++testNowMs;
    CHECK(!c.communicationSilenced());
    ready(c);
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::Ok);
  }
  {
    NimbleScaleClient c(false); ready(c);
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::Ok);
    CHECK(capturedScaleLogs.size()==2);
    CHECK(capturedScaleLogs[0].first==kScaleLogInfoSeverity);
    CHECK(capturedScaleLogs[0].second.find("ble tx command/tare response=0 bytes=03 0A 01 00 00 08")!=std::string::npos);
    CHECK(capturedScaleLogs[1].second.find("submitted=1 result=ok raw=0")!=std::string::npos);
    CHECK(capturedScaleLogs[1].second.find("gap_ms=0")!=std::string::npos);
  }
  {
    NimbleScaleClient c(false); ready(c);
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    testSubmitStatus=BLE_HS_EBUSY;
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::WriteFailed);
    CHECK(capturedScaleLogs.size()==2);
    CHECK(capturedScaleLogs[0].first==kScaleLogWarningSeverity);
    CHECK(capturedScaleLogs[0].second.find("op=tare domain=host raw=15")!=std::string::npos);
    CHECK(capturedScaleLogs[1].first==kScaleLogInfoSeverity);
    CHECK(capturedScaleLogs[1].second.find(
        "submitted=0 result=failed raw=15")!=std::string::npos);
  }
  for (const int code : {0x0b, 0x1f}) {
    NimbleScaleClient c(false); ready(c);
    ble_gap_event e={};
    if (code==0x0b) {
      c.enterState(NimbleScaleClient::State::Connecting);
      e.type=BLE_GAP_EVENT_CONNECT;
      e.connect.status=BLE_HS_HCI_ERR(code);
      e.connect.conn_handle=1;
    } else {
      e.type=BLE_GAP_EVENT_DISCONNECT;
      e.disconnect.reason=BLE_HS_HCI_ERR(code);
      e.disconnect.conn.conn_handle=1;
    }
    c.onGapEvent(&e,c.linkOperationId_);
    c.service(); c.service();
    CHECK(capturedScaleLogs.size()==1);
    CHECK(capturedScaleLogs[0].first==kScaleLogWarningSeverity);
    CHECK(capturedScaleLogs[0].second.find(
        code==0x0b ? "op=connect domain=hci" : "op=link domain=hci")!=std::string::npos);
    CHECK(capturedScaleLogs[0].second.find(
        code==0x0b ? "raw=523 hex=0x20B code=0x0B" :
                     "raw=543 hex=0x21F code=0x1F")!=std::string::npos);
  }
  {
    NimbleScaleClient c(false); ready(c);
    testRssiStatus=BLE_HS_HCI_ERR(0x1f);
    CHECK(c.rssi()==SCALE_LINK_RSSI_UNAVAILABLE);
    CHECK(c.isConnected());
    CHECK(capturedScaleLogs.size()==1);
    CHECK(capturedScaleLogs[0].first==kScaleLogWarningSeverity);
    CHECK(capturedScaleLogs[0].second.find(
        "op=rssi domain=hci raw=543 hex=0x21F code=0x1F")!=std::string::npos);
  }
  {
    NimbleScaleClient c(false); ready(c);
    const uint8_t cccd[] = {1, 0};
    CHECK(c.submitWrite(13, cccd, sizeof(cccd),
                        NimbleScaleClient::WritePurpose::Subscribe,
                        "enable_notify", true));
    CHECK(capturedScaleLogs.size()==1);
    CHECK(capturedScaleLogs[0].second.find(
        "ble tx subscribe/enable_notify response=1 bytes=01 00")!=std::string::npos);
  }
  {
    NimbleScaleClient c(false); ready(c);
    c.protocol_=&kScaleProtocolAcaia;
    c.initWriteIndex_=0;
    c.beginNextInitWrite();
    CHECK(capturedScaleLogs.size()==1);
    CHECK(capturedScaleLogs[0].second.find(
        "ble tx initialize/identify response=1 bytes=EF DD 0B 30 31 32 33 34 35 36 37 38 39 30 31 32 33 34 9A 6D")!=std::string::npos);
  }
  {
    NimbleScaleClient c(false); ready(c);
    const uint64_t before=testNowMs;
    testOnWait=[&] { testNowMs+=3; xSemaphoreGive(c.writeSignal_); };
    testTerminateStatus=BLE_HS_ENOTCONN;
    CHECK(c.writeOp(ScaleOp::CombinedTareStart)==ScaleCommandResult::WriteFailed);
    CHECK(testNowMs-before>=BLE_OPERATION_TIMEOUT_MS);
    CHECK(testNowMs-before<=BLE_OPERATION_TIMEOUT_MS+3);
    CHECK(testTerminations==1); CHECK(testWrites==1);
    CHECK(c.diagnostics().disconnectStatus==BLE_HS_ETIMEOUT);
    CHECK(c.diagnostics().teardownStatus==BLE_HS_ENOTCONN);
    CHECK(c.diagnostics().disconnectCommand==static_cast<uint8_t>(ScaleOp::CombinedTareStart));
    // The host ends the old write when its link drops; a late callback with
    // its released context is a counted violation and cannot complete the
    // next write.
    const TestProcedure oldWrite=testFind(TestProcedureKind::Write);
    testNowMs+=SCALE_DISCONNECT_SILENCE_MS;
    ready(c);
    testOnWait=[&] {
      const uint32_t violations=callbackContexts.violations;
      testGattTerminal(oldWrite,0);
      CHECK(!c.writeCompleted_ && callbackContexts.violations==violations+1);
      complete();
    };
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::Ok);
    CHECK(c.diagnostics().disconnectStatus==BLE_HS_ETIMEOUT);
  }
  for (const bool completionFirst : {false,true}) {
    NimbleScaleClient c(false); ready(c);
    testOnWait=[&] {
      if (completionFirst) complete();
      ble_gap_event e={}; e.type=BLE_GAP_EVENT_DISCONNECT;
      e.disconnect.reason=BLE_HS_HCI_ERR(8); e.disconnect.conn.conn_handle=1;
      c.onGapEvent(&e,c.linkOperationId_);
    };
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::WriteFailed);
    CHECK(c.lastReason()==ScaleDisconnectReason::SUPERVISION_TIMEOUT);
    CHECK(c.diagnostics().disconnectStatus==BLE_HS_HCI_ERR(8));
    CHECK(c.diagnostics().disconnectOrigin==ScaleBleDisconnectOrigin::Gap);
    CHECK(c.diagnostics().disconnectSequence==1); CHECK(testTerminations==0);
    c.service(); CHECK(c.diagnostics().disconnectSequence==1);
  }
  {
    NimbleScaleClient c(false); ready(c);
    c.activeCommand_=static_cast<uint8_t>(ScaleOp::Tare);
    c.commandStartedAt_=nowMs();
    ble_gap_event e={}; e.type=BLE_GAP_EVENT_DISCONNECT;
    e.disconnect.reason=BLE_HS_HCI_ERR(8); e.disconnect.conn.conn_handle=1;
    c.onGapEvent(&e,c.linkOperationId_);
    c.finishLink(true,ScaleDisconnectReason::COMMAND_WRITE_FAILED,BLE_HS_ETIMEOUT);
    CHECK(c.lastReason()==ScaleDisconnectReason::SUPERVISION_TIMEOUT);
    CHECK(c.diagnostics().disconnectStatus==BLE_HS_HCI_ERR(8));
    CHECK(testTerminations==0);
  }
  {
    NimbleScaleClient c(false); ready(c);
    testOnWait=[] { testRuntimeReady=false; ++testSyncGeneration; };
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::WriteFailed);
    CHECK(c.lastReason()==ScaleDisconnectReason::HOST_RESET);
    CHECK(c.diagnostics().disconnectSequence==1);
    CHECK(testTerminations==0);
  }
  {
    NimbleScaleClient c(false); ready(c);
    testNowMs=UINT32_MAX-25ULL;
    const uint64_t before=testNowMs;
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::WriteFailed);
    CHECK(testNowMs-before==BLE_OPERATION_TIMEOUT_MS);
  }
  {
    NimbleScaleClient c(false); ready(c);
    for (unsigned i=0;i<8;++i) {
      notify(c,21); notify(c,20); CHECK(c.newWeightAvailable());
    }
    CHECK(c.isConnected()); CHECK(testTerminations==0);
    for (unsigned i=0;i<7;++i) notify(c,21);
    CHECK(c.isConnected());
    notify(c,21); CHECK(!c.isConnected()); CHECK(testTerminations==1);
  }
  {
    NimbleScaleClient c(false); ready(c);
    const uint32_t capturedAt = testNowMs;
    notify(c,20);
    const uint32_t beforeWrite = c.notificationSequence();
    testNowMs += 1200;
    CHECK(c.newWeightAvailable());
    CHECK(c.weightSample().receivedAtMs == capturedAt);
    CHECK(c.weightSample().captureSequence == beforeWrite);
    CHECK(c.weightSample().weightG == 0.0f);
    testOnWait=[&] { notify(c,20); complete(); };
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::Ok);
    CHECK(c.newWeightAvailable());
    CHECK(c.weightSample().captureSequence == beforeWrite + 1);
    CHECK(c.weightSample().receivedAtMs >= capturedAt + 1200);
    c.notificationSequence_=UINT32_MAX;
    notify(c,20);
    CHECK(c.newWeightAvailable());
    CHECK(c.weightSample().captureSequence == 1);
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    testOnWait={};
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::Ok);
    CHECK(!c.newWeightAvailable()); // Transport success creates no weight evidence.
  }
  {
    // The sample carries the scale's flow only when the link declares it.
    NimbleScaleClient c(false); ready(c);
    os_mbuf b={}; b.length=20;
    const uint8_t frame[19]={3,0x0b,0,0,0,1,'+',0,0x0e,0x10,'-',0,0x9d};
    memcpy(b.data,frame,sizeof(frame));
    for (unsigned i=0;i<19;++i) b.data[19]^=b.data[i];
    c.onNotification(1,10,&b,c.linkOperationId_);
    CHECK(c.newWeightAvailable());
    CHECK(c.weightSample().weightG==36.0f);
    CHECK(c.weightSample().flowRateValid && c.weightSample().flowRateGps==-1.57f);
    ScaleProtocol withoutFlag=*c.protocol_;  // Hook present, capability off.
    withoutFlag.features.flags&=~static_cast<uint32_t>(ScaleFeatureFlowRate);
    c.protocol_=&withoutFlag;
    c.onNotification(1,10,&b,c.linkOperationId_);
    CHECK(c.newWeightAvailable());
    CHECK(c.weightSample().weightG==36.0f && !c.weightSample().flowRateValid);
    c.protocol_=&kScaleProtocolWeighMyBru;  // Same envelope, no flow capability.
    c.onNotification(1,10,&b,c.linkOperationId_);
    CHECK(c.newWeightAvailable());
    CHECK(c.weightSample().weightG==36.0f && !c.weightSample().flowRateValid);
  }
  {
    NimbleScaleClient c(false); ready(c);
    strcpy(c.name_, "BOOKOO_SC 715097"); c.identityPresent_=true;
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    CHECK(c.model()==ScaleModel::BookooMini);
    CHECK(c.features().has(ScaleFeaturePowerOff));
    CHECK(c.features().volumeMax==5);
    CHECK(c.features().has(ScaleFeatureAutoOffReset));
    CHECK(!c.features().has(ScaleFeatureHeartbeat) && !c.heartbeatRequired());
    CHECK(c.writeOp(ScaleOp::ResetAutoOff)==ScaleCommandResult::Ok);
    CHECK(c.writeOp(ScaleOp::PowerOff)==ScaleCommandResult::Ok);
    CHECK(testWrites==2 && c.closedCommandGeneration_==c.generation_);
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::NotConnected);
    CHECK(testWrites==2);
    c.enterState(NimbleScaleClient::State::Scanning);
    CHECK(c.model()==ScaleModel::Unknown);
    ready(c);
    strcpy(c.name_, "BOOKOO_SC U 90210"); c.identityPresent_=true;
    CHECK(c.model()==ScaleModel::BookooUltra);
    CHECK(c.features().volumeMax==3);
    strcpy(c.name_, "BOOKOO_SC_U 369041");
    CHECK(c.model()==ScaleModel::BookooUltra);
    CHECK(strcmp(scaleDefaultFriendlyName(c.name_),"BOOKOO Themis Ultra")==0);
    c.protocol_=&kScaleProtocolAcaia;
    CHECK(c.model()==ScaleModel::Unknown);
  }
  {
    NimbleScaleClient c(false); ready(c);
    strcpy(c.name_, "BOOKOO_SC_U 369041"); c.identityPresent_=true;
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    CHECK(c.model()==ScaleModel::BookooUltra);
    CHECK(c.features().volumeMax==3);
    CHECK(c.writeOp(ScaleOp::SetVolume,4)==ScaleCommandResult::InvalidArgument);
    CHECK(c.writeOp(ScaleOp::SetVolume,5)==ScaleCommandResult::InvalidArgument);
    CHECK(testWrites==0 && c.closedCommandGeneration_!=c.generation_);
    CHECK(c.writeOp(ScaleOp::SetVolume,3)==ScaleCommandResult::Ok);
    CHECK(c.writeOp(ScaleOp::PowerOff)==ScaleCommandResult::Ok);
    CHECK(testWrites==2);
  }
  {
    NimbleScaleClient c(false); ready(c);
    strcpy(c.name_, "BOOKOO_SC U"); c.identityPresent_=true;
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    CHECK(c.model()==ScaleModel::Unknown);
    CHECK(c.features().volumeMax==5);
    CHECK(c.writeOp(ScaleOp::SetVolume,5)==ScaleCommandResult::Ok);
    c.identityPresent_=false;
    CHECK(c.model()==ScaleModel::Unknown);
  }
  {
    // Diagnostic lists the same commands for both models, none for a Bookoo
    // the advertisement does not identify.
    const char *const codes[]={"0x01","0x02","0x04","0x05","0x06","0x07","0x0C","0x0F","0x15"};
    for (ScaleModel model : {ScaleModel::BookooMini,ScaleModel::BookooUltra}) {
      const ScaleModelSupport *support=scaleModelSupport(&kScaleProtocolGenericFf11,model);
      CHECK(support!=nullptr && support->catalog.commandCount==9);
      for (size_t i=0;i<9;++i) CHECK(strcmp(support->catalog.commands[i].code,codes[i])==0);
    }
    CHECK(scaleModelSupport(&kScaleProtocolGenericFf11,ScaleModel::Unknown)==nullptr);
    CHECK(scaleModelSupport(&kScaleProtocolAcaia,ScaleModel::BookooUltra)==nullptr);
    CHECK(scaleBookooOpcode(ScaleOp::SetVolume)==0x02);
    CHECK(scaleModelForAdvertisement("BOOKOO_SC U nope")==ScaleModel::Unknown);
    CHECK(scaleModelForAdvertisement("BOOKOO_SC 123X")==ScaleModel::Unknown);
    for (const char *name : {"BOOKOO_SC_U", "BOOKOO_SC_U ",
                            "BOOKOO_SC_U nope", "BOOKOO_SC_U U 123",
                            "BOOKOO_SC_U 123X", "BOOKOO_SC_U 123 -"}) {
      CHECK(scaleModelForAdvertisement(name)==ScaleModel::Unknown);
    }
    CHECK(scaleModelForAdvertisement("BOOKOO_SC_U 369041")==ScaleModel::BookooUltra);
    CHECK(strcmp(scaleDefaultFriendlyName("LUNAR"),"LUNAR")==0);
  }
  {
    // The auto-off reset (Mini V1.4.3+, Ultra V4.0.1+) uses the same 6-byte
    // command shape as every other Bookoo op; Bookoo has no link heartbeat.
    uint8_t out[SCALE_MAX_COMMAND_LENGTH]={}; int length=0;
    CHECK(scaleBookooOpcode(ScaleOp::ResetAutoOff)==0x25);
    CHECK(scaleBookooOpcode(ScaleOp::Heartbeat)==0);
    CHECK(kScaleProtocolGenericFf11.features.heartbeatPeriodMs==0);
    CHECK(kScaleProtocolGenericFf11.encodeCommand(ScaleOp::ResetAutoOff,0,out,&length));
    const uint8_t keepAlive[]={0x03,0x0a,0x25,0x00,0x00,0x2c};
    CHECK(length==6);
    for(size_t i=0;i<sizeof(keepAlive);++i) CHECK(out[i]==keepAlive[i]);
    CHECK(!kScaleProtocolAcaia.encodeCommand(ScaleOp::ResetAutoOff,0,out,&length));
    // Ultra automatic-mode event (0x0d) and powder weight (0x0f) frames are
    // documented, unconsumed traffic: recognized, but never corrupt packets.
    uint8_t event[20]={0x03,0x0d,0x01}; event[19]=0x03^0x0d^0x01;
    uint8_t powder[20]={0x03,0x0f}; powder[19]=0x03^0x0f;
    CHECK(kScaleProtocolGenericFf11.ignorableFrame(event,20));
    CHECK(kScaleProtocolGenericFf11.ignorableFrame(powder,20));
    --event[19];
    CHECK(!kScaleProtocolGenericFf11.ignorableFrame(event,20));
    CHECK(!kScaleProtocolGenericFf11.ignorableFrame(powder,19));
    // Through the notification loop: neither frame is a rejected packet, and
    // a corrupt one still is.
    NimbleScaleClient c(false); ready(c);
    os_mbuf b={}; b.length=20;
    ++event[19]; memcpy(b.data,event,20);
    c.onNotification(1,10,&b,c.linkOperationId_);
    memcpy(b.data,powder,20);
    c.onNotification(1,10,&b,c.linkOperationId_);
    CHECK(!c.newWeightAvailable());
    CHECK(c.rejectedPackets_==0 && c.consecutiveRejectedPackets_==0);
    b.data[19]^=0xff;
    c.onNotification(1,10,&b,c.linkOperationId_);
    CHECK(!c.newWeightAvailable());
    CHECK(c.rejectedPackets_==1);
  }
  {
    // Every Bookoo command, byte for byte as it leaves for the scale.
    const struct { ScaleOp op; std::vector<uint8_t> bytes; } commands[]={
        {ScaleOp::Tare,{3,0x0a,1,0,0,0x08}}, {ScaleOp::SetVolume,{3,0x0a,2,0,3,0x08}},
        {ScaleOp::StartTimer,{3,0x0a,4,0,0,0x0d}}, {ScaleOp::StopTimer,{3,0x0a,5,0,0,0x0c}},
        {ScaleOp::ResetTimer,{3,0x0a,6,0,0,0x0f}}, {ScaleOp::CombinedTareStart,{3,0x0a,7,0,0,0x0e}},
        {ScaleOp::ResetAutoOff,{3,0x0a,0x25,0,0,0x2c}}, {ScaleOp::PowerOff,{3,0x0a,0x15,0,0,0x1c}}};
    NimbleScaleClient c(false); ready(c);
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    for (const auto &command : commands) {
      CHECK(c.writeOp(command.op,command.op==ScaleOp::SetVolume ? 3 : 0)==ScaleCommandResult::Ok);
      CHECK(testWriteHandle==12 && testWriteBytes==command.bytes);
    }
  }
  {
    // Mode replies. A report only changes for a whole, valid reply.
    const auto frame=[](std::vector<uint8_t> bytes) {
      uint8_t sum=0;
      for (uint8_t byte : bytes) sum^=byte;
      bytes.push_back(sum);
      return bytes;
    };
    const ScaleModeControl &ultra=scaleModelSupport(&kScaleProtocolGenericFf11,ScaleModel::BookooUltra)->modeControl;
    const ScaleModeControl &mini=scaleModelSupport(&kScaleProtocolGenericFf11,ScaleModel::BookooMini)->modeControl;
    const auto parse=[](const ScaleModeControl &control,const std::vector<uint8_t> &bytes,ScaleModeReport &report) {
      return control.parseReply(bytes.data(),static_cast<int>(bytes.size()),&report);
    };
    const struct { std::vector<uint8_t> payload; uint8_t ultraMode, ultraHidden, miniMode; } replies[]={
        {{3,0x0e,0,7,2,2},0,0,0},          {{3,0x0e,1,7,1,2},1,0,1},
        {{3,0x0e,1,7,2,1},2,0,1},          {{3,0x0e,2,7,2,1},3,0,2},
        {{3,0x0e,2,7,1,2},4,0,2},          {{3,0x0e,1,5,1,1},1,0x06,1},
        {{3,0x0e,0,3,1,1},0,0x18,0},       {{3,0x0e,1,7,0,1},SCALE_MODE_UNKNOWN,0,1},
        {{3,0x0e,3,7,1,1},SCALE_MODE_UNKNOWN,0,SCALE_MODE_UNKNOWN},
        {{3,0x0e,1,7,0},1,0,1}};           // Short reply: no submodes in it.
    for (const auto &reply : replies) {
      ScaleModeReport report;
      CHECK(parse(ultra,frame(reply.payload),report)==ScaleModeReply::Mode);
      CHECK(report.mode==reply.ultraMode && report.hiddenModes==reply.ultraHidden);
      CHECK(parse(mini,frame(reply.payload),report)==ScaleModeReply::Mode);
      CHECK(report.mode==reply.miniMode);
      CHECK(report.hiddenModes==(~reply.payload[3]&7));
    }
    std::vector<uint8_t> twenty={3,0x0e,1,7,2,2}; twenty.resize(19);
    ScaleModeReport report;
    CHECK(parse(ultra,frame(twenty),report)==ScaleModeReply::Mode && report.mode==2);
    CHECK(parse(ultra,frame({3,0x0c,0x01,0x91,0}),report)==ScaleModeReply::Firmware);
    CHECK(report.firmwareVersion==401 && report.mode==2);
    CHECK(parse(ultra,frame({3,0x0c,0xff,0xff,0}),report)==ScaleModeReply::Firmware);
    CHECK(report.firmwareVersion==0);
    // Each step of an automatic measurement. The Mini has no such event.
    for (uint8_t step=0;step<5;++step) {
      std::vector<uint8_t> event={3,0x0d,step}; event.resize(19);
      CHECK(parse(ultra,frame(event),report)==ScaleModeReply::Automatic);
      CHECK(report.automaticBusy==(step<3) && report.mode==2);
      CHECK(parse(mini,frame(event),report)==ScaleModeReply::None);
    }
    std::vector<uint8_t> corrupt=frame({3,0x0e,1,7,1,1}); ++corrupt.back();
    for (const auto &bad : {corrupt,frame({3,0x0e,1,7}),frame({3,0x0b,1,7,1,1}),frame({4,0x0e,1,7,1,1})})
      CHECK(parse(ultra,bad,report)==ScaleModeReply::None && report.mode==2);

    const auto select=[](const ScaleModeControl &control,uint8_t mode,uint16_t firmware) {
      uint8_t out[SCALE_MAX_COMMAND_LENGTH]={}; int length=0;
      return control.encodeSelect(mode,firmware,out,&length)
                 ? std::vector<uint8_t>(out,out+length) : std::vector<uint8_t>{};
    };
    const uint8_t raw[][2]={{0,0},{1,1},{1,2},{2,1},{2,2}};
    for (uint8_t mode=0;mode<5;++mode) {
      const uint8_t rawMode=raw[mode][0];
      for (uint16_t firmware : {320,400,401,410})
        CHECK(select(ultra,mode,firmware)==frame({3,0x0a,0x0c,rawMode,raw[mode][1]}));
      for (uint16_t firmware : {304,312})
        CHECK(select(ultra,mode,firmware)==(raw[mode][1]==2 ? std::vector<uint8_t>{}
                                                       : frame({3,0x0a,0x0c,rawMode,0})));
      for (uint16_t firmware : {0,303,313,319,500}) CHECK(select(ultra,mode,firmware).empty());
      if (mode<3) CHECK(select(mini,mode,0)==frame({3,0x0a,0x0c,mode,0}));
    }
  }
  {
    // The whole exchange. No call waits or reaches the weight stream.
    NimbleScaleClient c(false); ready(c);
    strcpy(c.name_,"BOOKOO_SC_U 369041"); c.identityPresent_=true;
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE|BLE_GATT_CHR_PROP_NOTIFY;
    c.writeEndHandle_=14; testGattDiscoveryStatus=0;
    CHECK(c.features().has(ScaleFeatureModeControl) && c.catalog()->modeCount==5);
    const uint64_t startedAt=testNowMs;
    const auto receive=[&](uint16_t handle,std::vector<uint8_t> bytes) {
      os_mbuf b={}; b.length=static_cast<uint16_t>(bytes.size());
      memcpy(b.data,bytes.data(),bytes.size());
      c.onNotification(1,handle,&b,c.linkOperationId_);
    };
    const std::vector<uint8_t> flowAuto={3,0x0e,1,7,2,2,0x0b};
    receive(12,flowAuto);  // Not enabled yet: a stray frame, as before.
    CHECK(c.modeFrames_.size()==0);
    CHECK(c.selectMode(1,nullptr)==ScaleCommandResult::Unsupported);  // Firmware unknown.
    CHECK(c.selectMode(5,nullptr)==ScaleCommandResult::InvalidArgument);
    CHECK(c.requestMode()==ScaleCommandResult::Deferred);
    CHECK(c.requestMode()==ScaleCommandResult::Deferred && testProcedures.size()==1);
    const TestProcedure descriptors=testTake(TestProcedureKind::Descriptors);
    const ble_gatt_error progress={0,0}; ble_gatt_dsc cccd={}; cccd.handle=13;
    cccd.uuid.u.value=BLE_GATT_DSC_CLT_CFG_UUID16;
    descriptors.descriptor(1,&progress,12,&cccd,descriptors.arg);
    testGattTerminal(descriptors,BLE_HS_EDONE);
    CHECK(c.requestMode()==ScaleCommandResult::Deferred);
    CHECK(testWriteHandle==13 && testWriteBytes==(std::vector<uint8_t>{1,0}));
    complete();
    CHECK(c.requestMode()==ScaleCommandResult::Deferred);
    CHECK(testWriteHandle==12 && testWriteBytes==(std::vector<uint8_t>{3,0x0a,0x0a,0,0,3}));
    CHECK(c.requestMode()==ScaleCommandResult::Deferred);  // Still in flight.
    complete();
    CHECK(c.requestMode()==ScaleCommandResult::Deferred && testWrites==2);  // Spacing.
    receive(12,{3,0x0c,0x01,0x91,0,0x9f});
    CHECK(testNowMs==startedAt);
    testNowMs+=100;
    CHECK(c.requestMode()==ScaleCommandResult::Ok);
    CHECK(testWriteBytes==(std::vector<uint8_t>{3,0x0a,0x0f,0,0,6}));
    // The scale sends events and its reply back to back; weights keep coming.
    receive(12,{3,0x0d,1,0x0f}); receive(12,flowAuto); notify(c,20);
    CHECK(c.newWeightAvailable());
    CHECK(c.modeReport().sequence==1 && c.modeReport().mode==2);
    CHECK(c.modeReport().firmwareVersion==401 && c.modeReport().receivedAtMs==nowMs());
    CHECK(c.modeReport().automaticEvents==0);  // That event was cut short.
    std::vector<uint8_t> started={3,0x0d,1}; started.resize(19); started.push_back(0x0f);
    for (uint16_t handle : {12,10}) receive(handle,started);  // On either channel.
    CHECK(!c.newWeightAvailable());
    CHECK(c.modeReport().automaticEvents==2 && c.modeReport().automaticBusy);
    CHECK(c.modeReport().sequence==1);
    // A refused request is logged and nothing else.
    complete(BLE_HS_ATT_ERR(0x0e)); capturedScaleLogs.clear();
    CHECK(!c.newWeightAvailable() && c.state_==NimbleScaleClient::State::Ready);
    CHECK(capturedScaleLogs.size()==1 && capturedScaleLogs[0].first==kScaleLogWarningSeverity);
    testNowMs+=100;
    bool allowed=false;
    const ScaleCommandAdmission admission{
        [](void *context,uint32_t &) { return *static_cast<bool *>(context); },&allowed};
    const unsigned writes=testWrites;
    CHECK(c.selectMode(1,&admission)==ScaleCommandResult::Deferred && testWrites==writes);
    allowed=true;
    CHECK(c.selectMode(1,&admission)==ScaleCommandResult::Ok);
    CHECK(testWriteBytes==(std::vector<uint8_t>{3,0x0a,0x0c,1,1,5}));
    // A tare may be sent while the mode command is still unanswered.
    testNowMs+=100;
    const TestProcedure pending=testTake(TestProcedureKind::Write);
    testOnSubmit=[&] { complete(); };
    CHECK(c.writeOp(ScaleOp::Tare)==ScaleCommandResult::Ok);
    testOnSubmit={};
    testGattTerminal(pending,0);
    // The reply may use the weight characteristic, at any length.
    receive(10,{3,0x0e,1,7,1,2,0x08});
    CHECK(!c.newWeightAvailable());
    CHECK(c.modeReport().sequence==2 && c.modeReport().mode==1);
    CHECK(!c.modeReport().automaticBusy);  // Not in an automatic mode any more.
    // A burst drops frames, never the link.
    for (unsigned i=0;i<20;++i) receive(12,flowAuto);
    receive(12,{}); receive(12,std::vector<uint8_t>(21));
    CHECK(!c.newWeightAvailable() && c.modeReport().sequence==2+kModeFrameCount);
    CHECK(c.rejectedPackets_==0 && c.consecutiveRejectedPackets_==0 && c.rxDrops_==0);
    CHECK(c.state_==NimbleScaleClient::State::Ready && testTerminations==0);
    // A new connection starts over.
    c.finishReady();
    CHECK(c.modeReport().sequence==0 && c.modeReport().mode==SCALE_MODE_UNKNOWN);
    CHECK(c.modeChannel_==NimbleScaleClient::ModeChannel::Closed);
    CHECK(c.writeOp(ScaleOp::PowerOff)==ScaleCommandResult::WriteFailed);
    CHECK(c.requestMode()==ScaleCommandResult::NotConnected);
  }
  for (unsigned failure=0;failure<5;++failure) {
    // Whatever stops the channel from opening, the request still goes out.
    NimbleScaleClient c(false); ready(c);
    strcpy(c.name_,"BOOKOO_SC 715097"); c.identityPresent_=true;
    c.writeProperties_=BLE_GATT_CHR_PROP_WRITE_NO_RSP|(failure==0 ? 0 : BLE_GATT_CHR_PROP_NOTIFY);
    c.writeEndHandle_=failure==1 ? 12 : 14;
    testGattDiscoveryStatus=failure==2 ? BLE_HS_ENOMEM : 0;
    if (failure>=2) {
      CHECK(c.requestMode()==ScaleCommandResult::Deferred && testWrites==0);
      if (failure==3) testGattTerminal(testTake(TestProcedureKind::Descriptors),BLE_HS_EDONE);
      if (failure==4) {
        c.modeCccdHandle_=13;
        testGattTerminal(testTake(TestProcedureKind::Descriptors),BLE_HS_EDONE);
        CHECK(c.requestMode()==ScaleCommandResult::Deferred);
        complete(BLE_HS_ATT_ERR(0x03)); testWrites=0;
      }
    }
    CHECK(c.requestMode()==ScaleCommandResult::Deferred && testWrites==1);  // Firmware.
    testNowMs+=100;
    CHECK(c.requestMode()==ScaleCommandResult::Ok && testWrites==2);
    CHECK(c.state_==NimbleScaleClient::State::Ready && testTerminations==0);
  }
  {
    // A scale without the capability gets nothing.
    NimbleScaleClient c(false); ready(c);
    const unsigned procedures=testRadioProcedures;
    CHECK(!c.features().has(ScaleFeatureModeControl) && c.catalog()==nullptr);
    CHECK(c.requestMode()==ScaleCommandResult::Unsupported);
    CHECK(c.selectMode(0,nullptr)==ScaleCommandResult::Unsupported);
    CHECK(testRadioProcedures==procedures);
  }
  for (const auto preset : {std::make_pair(BLE_SCAN_RELAXED_INTERVAL,BLE_SCAN_RELAXED_WINDOW),
                            std::make_pair(BLE_SCAN_AGGRESSIVE_INTERVAL,BLE_SCAN_AGGRESSIVE_WINDOW)}) {
    // The discovery scan keeps its active, unfiltered preset duty; the connect
    // request carries the same duty plus the fixed link parameters.
    NimbleScaleClient c(false);
    testDiscParams={}; testConnectParams={};
    CHECK(c.startScan(nullptr,false,preset.first,preset.second,false));
    CHECK(testDiscParams.passive==0 && testDiscParams.filter_duplicates==0);
    CHECK(testDiscParams.filter_policy==0 && testDiscParams.limited==0);
    CHECK(testDiscParams.itvl==preset.first && testDiscParams.window==preset.second);
    advertise(c, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND);
    c.service();
    CHECK(c.connectAttemptsTotal_==1);
    CHECK(testConnectParams.scan_itvl==preset.first && testConnectParams.scan_window==preset.first); // Full duty.
    CHECK(testConnectParams.itvl_min*125U==15U*100U && testConnectParams.itvl_max*125U==50U*100U);
    CHECK(testConnectParams.latency==0 && testConnectParams.supervision_timeout*10U==2000U);
    CHECK(testConnectParams.min_ce_len==0 && testConnectParams.max_ce_len==0);
  }
  {
    NimbleScaleClient c(false); ready(c);
    ble_gap_upd_params peer={6,3200,4,600,8,8}; ble_gap_upd_params self=peer;
    ble_gap_event e={}; e.type=BLE_GAP_EVENT_CONN_UPDATE_REQ;
    e.conn_update_req.peer_params=&peer; e.conn_update_req.self_params=&self;
    e.conn_update_req.conn_handle=1;
    CHECK(c.onGapEvent(&e,c.linkOperationId_)==0); // Accepted with our parameters.
    CHECK(self.itvl_min==kConnIntervalMinUnits && self.itvl_max==kConnIntervalMaxUnits);
    CHECK(self.latency==0 && self.supervision_timeout==kConnSupervisionTimeoutUnits);
    CHECK(self.min_ce_len==8 && self.max_ce_len==8); // ce_len stays the host's.
    // L2CAP requests carry no self_params: NimBLE applies the peer struct.
    peer={16,24,0,100,0,0}; e.conn_update_req.self_params=nullptr;
    e.type=BLE_GAP_EVENT_L2CAP_UPDATE_REQ;
    CHECK(c.onGapEvent(&e,c.linkOperationId_)==0);
    CHECK(peer.itvl_min==16 && peer.itvl_max==24 && peer.latency==0);
    CHECK(peer.supervision_timeout==kConnSupervisionTimeoutUnits);
    peer={48,8,0,100,0,0}; // Inverted range collapses onto the cap.
    c.onGapEvent(&e,c.linkOperationId_);
    CHECK(peer.itvl_min==kConnIntervalMaxUnits && peer.itvl_max==kConnIntervalMaxUnits);
    CHECK(capturedScaleLogs.empty()); // Update requests log nothing on the host task.
    testConnDesc={1,24,0,kConnSupervisionTimeoutUnits}; testConnFindStatus=0;
    e.type=BLE_GAP_EVENT_CONN_UPDATE; e.conn_update.conn_handle=1;
    c.onGapEvent(&e,c.linkOperationId_+1); // Another link's update is not ours.
    c.service();
    CHECK(capturedScaleLogs.empty());
    c.onGapEvent(&e,c.linkOperationId_);
    CHECK(capturedScaleLogs.empty()); // Deferred to the worker.
    EspressoScaleBLE facade(false);
    static uint16_t observedItvl=0, observedPeer=0;
    facade.setLinkParamsObserver([](uint16_t itvl, uint16_t peer) { observedItvl=itvl; observedPeer=peer; });
    c.service();
    CHECK(capturedScaleLogs.size()==1 && capturedScaleLogTransport.back());
    CHECK(capturedScaleLogs.back().first==kScaleLogInfoSeverity);
    // The last clamped request (inverted 48/8) is reported as the peer's 10 ms wish.
    CHECK(capturedScaleLogs.back().second=="link params itvl_ms=30.00 latency=0 timeout_ms=2000 peer_itvl_ms=10");
    CHECK(observedItvl==24 && observedPeer==8);
    facade.setLinkParamsObserver(nullptr);
    e.conn_update.status=BLE_HS_EUNKNOWN;
    c.onGapEvent(&e,c.linkOperationId_);
    c.service();
    CHECK(capturedScaleLogs.size()==1); // A failed update keeps the old parameters.
    testConnDesc={}; testConnFindStatus=BLE_HS_ENOTCONN;
  }
  {
    // A fresh connection reports its parameters once the worker services it.
    NimbleScaleClient c(false); ready(c);
    c.connectionHandle_=kInvalidHandle;
    c.enterState(NimbleScaleClient::State::Connecting);
    const uint32_t operation=c.beginOperation(CallbackDomain::Link);
    testConnDesc={7,12,0,kConnSupervisionTimeoutUnits}; testConnFindStatus=0;
    ble_gap_event e={}; e.type=BLE_GAP_EVENT_CONNECT; e.connect.conn_handle=7;
    c.onGapEvent(&e,operation);
    CHECK(capturedScaleLogs.empty());
    c.service();
    CHECK(!capturedScaleLogs.empty());
    CHECK(capturedScaleLogs.front().second=="link params itvl_ms=15.00 latency=0 timeout_ms=2000 peer_itvl_ms=0");
    testConnDesc={}; testConnFindStatus=BLE_HS_ENOTCONN;
    c.finishLink(false,ScaleDisconnectReason::HOST_RESET,0);
  }
  {
    // A queued weight frame wakes the consumer from the host task; a stale or
    // dropped frame does not.
    NimbleScaleClient c(false); ready(c);
    EspressoScaleBLE facade(false);
    static unsigned framesQueued=0; framesQueued=0;
    facade.setFrameQueuedObserver([] { CHECK(testCriticalDepth==0); ++framesQueued; });
    notify(c,20);
    CHECK(framesQueued==1);
    os_mbuf b={}; b.length=20;
    c.onNotification(1,10,&b,c.linkOperationId_+1); // Another link's frame.
    CHECK(framesQueued==1);
    facade.setFrameQueuedObserver(nullptr);
    c.finishLink(false,ScaleDisconnectReason::HOST_RESET,0);
  }
  callbackContextTests();
  printf("NimBLE production client: %u checks passed\n",checks);
}
static uint8_t armed(CallbackDomain domain) {
  portENTER_CRITICAL(&callbackRegistry.mux);
  const uint8_t count=armedCallbackContextsLocked(domain);
  portEXIT_CRITICAL(&callbackRegistry.mux);
  return count;
}
static bool allContextsFree() {
  return armed(CallbackDomain::Scan)==0 && armed(CallbackDomain::Link)==0 &&
         armed(CallbackDomain::Gatt)==0 && testProcedures.empty();
}
static ble_gap_event gapEvent(int type) {
  ble_gap_event event={}; event.type=type; return event;
}
static CallbackContext &contextOf(const TestProcedure &procedure) {
  return *static_cast<CallbackContext *>(procedure.arg);
}
// Drives a fresh client from a real discovery to a real connect attempt.
static TestProcedure connecting(NimbleScaleClient &c) {
  testConnectStatus=0;
  CHECK(c.beginConfiguredScan(false));
  advertise(c, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND);
  c.service();
  c.service();
  CHECK(c.state_==NimbleScaleClient::State::Connecting);
  CHECK(armed(CallbackDomain::Scan)==0 && armed(CallbackDomain::Link)==1);
  return testFind(TestProcedureKind::Connect);
}
// Marks the pending connect established, as NimBLE reports it.
static TestProcedure connected(NimbleScaleClient &c, uint16_t handle) {
  TestProcedure &pending=testFind(TestProcedureKind::Connect);
  pending.connected=true; pending.connHandle=handle;
  const TestProcedure link=pending;
  testConnectOutcome(link,0,handle);
  c.service();
  return link;
}
static int startServices(NimbleScaleClient &c) {
  return c.startProcedure(CallbackDomain::Gatt, c.beginOperation(CallbackDomain::Gatt),
      [](void *arg) { return ble_gattc_disc_all_svcs(1, NimbleScaleClient::serviceCallback, arg); });
}
static void callbackContextTests() {
  const ble_gatt_error progress={0,0};
  {
    // Scan: DISC_COMPLETE ends the discovery and frees its context.
    resetHost(); NimbleScaleClient c(false);
    CHECK(c.beginConfiguredScan(false) && armed(CallbackDomain::Scan)==1);
    const TestProcedure scan=testTake(TestProcedureKind::Discovery);
    ble_gap_event done=gapEvent(BLE_GAP_EVENT_DISC_COMPLETE); done.disc_complete.reason=BLE_HS_ETIMEOUT;
    // The context stays armed until the client has queued the completion.
    bool queuedWhileArmed=false;
    std::function<void()> observe=[&] {
      if (c.criticalEvents_.size()==1 && !queuedWhileArmed) {
        queuedWhileArmed=contextOf(scan).state==CallbackContextState::Armed;
      }
      testAfterCriticalExit=observe;
    };
    testAfterCriticalExit=observe;
    testGap(scan,done);
    testAfterCriticalExit={};
    CHECK(queuedWhileArmed);
    CHECK(armed(CallbackDomain::Scan)==0 && contextOf(scan).state==CallbackContextState::Free);
    c.service(); // The completion still reaches the client, which backs off.
    CHECK(c.state_==NimbleScaleClient::State::Backoff && c.lastRawStatus()==BLE_HS_ETIMEOUT);
  }
  CHECK(allContextsFree());
  {
    // Scan: a successful cancel frees the context; a report NimBLE had
    // already dispatched then meets a released context and is ignored.
    resetHost(); NimbleScaleClient c(false);
    CHECK(c.beginConfiguredScan(false));
    const TestProcedure first=testFind(TestProcedureKind::Discovery);
    c.disconnect();
    CHECK(!testPending(TestProcedureKind::Discovery) && armed(CallbackDomain::Scan)==0);
    CHECK(c.beginConfiguredScan(false));
    const TestProcedure second=testFind(TestProcedureKind::Discovery);
    CHECK(second.arg!=first.arg); // LRU keeps the released context out of use.
    const uint32_t violations=callbackContexts.violations;
    const uint32_t seen=c.advertisementsSeen_, stale=c.staleCallbacks_;
    testAdvertisementParseStatus=0;
    testGap(first,gapEvent(BLE_GAP_EVENT_DISC));
    CHECK(callbackContexts.violations==violations+1);
    CHECK(c.advertisementsSeen_==seen && c.staleCallbacks_==stale && !c.candidatePending_);
    CHECK(contextOf(first).state==CallbackContextState::Free);
    testGap(second,gapEvent(BLE_GAP_EVENT_DISC)); // The live scan still sees reports.
    CHECK(c.advertisementsSeen_==seen+1 && callbackContexts.violations==violations+1);
    testAdvertisementParseStatus=BLE_HS_EINVAL;
  }
  CHECK(allContextsFree());
  {
    // Scan: a refused start registers no callback and keeps no context.
    resetHost(); NimbleScaleClient c(false);
    testDiscStatus=BLE_HS_EINVAL;
    (void)c.beginConfiguredScan(false);
    CHECK(c.lastRawStatus()==BLE_HS_EINVAL && armed(CallbackDomain::Scan)==0);
    CHECK(testProcedures.empty() && c.scanContext_==nullptr);
  }
  {
    // Link: a connect cancelled by client teardown ends after the client is
    // gone, and its outcome still frees the context.
    resetHost();
    {
      NimbleScaleClient c(false);
      (void)connecting(c);
    }
    CHECK(callbackRegistry.owner==nullptr && armed(CallbackDomain::Link)==1);
    testConnectOutcome(testTake(TestProcedureKind::Connect),BLE_HS_EAPP,0xffff);
  }
  CHECK(allContextsFree());
  {
    // Link: a refused connect frees its context at once.
    resetHost(); NimbleScaleClient c(false);
    testConnectStatus=0;
    CHECK(c.beginConfiguredScan(false));
    advertise(c, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND);
    testConnectStatus=BLE_HS_EINVAL;
    c.service();
    CHECK(c.lastRawStatus()==BLE_HS_EINVAL && c.connectAttemptsTotal_==1);
    CHECK(armed(CallbackDomain::Link)==0 && !testPending(TestProcedureKind::Connect));
  }
  for (const bool cancelled : {true,false}) {
    // Link: the failed attempt (cancel: EAPP, expiry: ETIMEOUT) ends with the
    // LINK_ESTAB that follows its CONNECT, not with the CONNECT itself.
    resetHost(); NimbleScaleClient c(false);
    const TestProcedure link=connecting(c);
    if (cancelled) c.disconnect();
    const int status=cancelled ? BLE_HS_EAPP : BLE_HS_ETIMEOUT;
    (void)testTake(TestProcedureKind::Connect);
    ble_gap_event failed=gapEvent(BLE_GAP_EVENT_CONNECT);
    failed.connect.status=status; failed.connect.conn_handle=0xffff;
    testGap(link,failed);
    CHECK(armed(CallbackDomain::Link)==1);
    failed=gapEvent(BLE_GAP_EVENT_LINK_ESTAB);
    failed.link_estab.status=status; failed.link_estab.conn_handle=0xffff;
    testGap(link,failed);
    CHECK(armed(CallbackDomain::Link)==0);
    c.service();
    CHECK(!c.linkCleanupPending());
    CHECK(cancelled ? c.lastReason()==ScaleDisconnectReason::USER_REQUEST
                    : c.lastRawStatus()==BLE_HS_ETIMEOUT);
  }
  CHECK(allContextsFree());
  {
    // Link: an established link keeps its context through connection
    // events; DISCONNECT ends the link and its pending GATT procedures.
    resetHost(); NimbleScaleClient c(false);
    (void)connecting(c);
    testGattDiscoveryStatus=0;
    const TestProcedure link=connected(c,7);
    CHECK(c.state_==NimbleScaleClient::State::DiscoveringServices);
    CHECK(armed(CallbackDomain::Link)==1 && armed(CallbackDomain::Gatt)==1);
    ble_gap_event update=gapEvent(BLE_GAP_EVENT_CONN_UPDATE); update.conn_update.conn_handle=7;
    testGap(link,update);
    ble_gap_upd_params peer={6,3200,4,600,0,0}, self=peer;
    ble_gap_event request=gapEvent(BLE_GAP_EVENT_CONN_UPDATE_REQ);
    request.conn_update_req.peer_params=&peer; request.conn_update_req.self_params=&self;
    testGap(link,request);
    CHECK(self.itvl_max==kConnIntervalMaxUnits); // Still handled by the client.
    os_mbuf frame={}; frame.length=20;
    ble_gap_event notification=gapEvent(BLE_GAP_EVENT_NOTIFY_RX);
    notification.notify_rx.conn_handle=7; notification.notify_rx.om=&frame;
    testGap(link,notification);
    CHECK(armed(CallbackDomain::Link)==1);
    const uint32_t violations=callbackContexts.violations;
    testDisconnect(7,BLE_HS_HCI_ERR(0x08));
    CHECK(allContextsFree() && callbackContexts.violations==violations);
    c.service();
    CHECK(c.lastReason()==ScaleDisconnectReason::SUPERVISION_TIMEOUT);
  }
  for (const bool noticed : {true,false}) {
    // CONN_REATTEMPT: a 0x3E loss reconnects on the link's context with no
    // DISCONNECT. A re-attempt that succeeds after the client gave the link
    // up (noticed) or on a new handle while it still uses the old one is a
    // link nobody wants: it is terminated and its context freed.
    resetHost(); NimbleScaleClient c(false);
    (void)connecting(c);
    testGattDiscoveryStatus=0;
    const TestProcedure link=connected(c,7);
    testDisconnect(7,BLE_HS_HCI_ERR(BLE_ERR_CONN_ESTABLISHMENT));
    TestProcedure &retry=testFind(TestProcedureKind::Connect);
    CHECK(retry.arg==link.arg && !retry.connected);
    CHECK(armed(CallbackDomain::Link)==1 && armed(CallbackDomain::Gatt)==0);
    testTerminateStatus=BLE_HS_ENOTCONN; // NimBLE already deleted handle 7.
    if (noticed) {
      c.service(); // The failed service discovery ends the link.
      CHECK(testTerminations==1 && !c.linkCleanupPending());
    }
    retry.connected=true; retry.connHandle=8;
    testConnectOutcome(retry,0,8);
    testTerminateStatus=0;
    testNowMs+=SCALE_DISCONNECT_SILENCE_MS;
    c.service();
    CHECK(testTerminations==(noticed ? 2u : 1u) && c.linkCleanupPending());
    testDisconnect(8,BLE_HS_HCI_ERR(0x16));
    CHECK(allContextsFree());
    c.service();
    CHECK(!c.linkCleanupPending());
    if (!noticed) {
      testTerminateStatus=BLE_HS_ENOTCONN;
      testNowMs+=SCALE_DISCONNECT_SILENCE_MS;
      c.service(); // Then the failed service discovery ends the old link.
      CHECK(testTerminations==2 && !c.linkCleanupPending());
    }
    CHECK(c.lastReason()==ScaleDisconnectReason::DISCOVERY_FAILED);
  }
  for (const bool gaveUp : {false,true}) {
    // ESP-IDF posts a master CONNECT only after reading the peer's features
    // and version; a loss in between ends with DISCONNECT alone. It ends the
    // attempt, and any link cleanup owed for it, at once.
    resetHost(); NimbleScaleClient c(false);
    (void)connecting(c);
    TestProcedure &pending=testFind(TestProcedureKind::Connect);
    pending.connected=true; pending.connHandle=7;
    if (gaveUp) {
      testConnectCancelStatus=BLE_HS_EALREADY; // No master procedure is left.
      c.disconnect();
      CHECK(c.linkCleanupPending());
    }
    testDisconnect(7,BLE_HS_HCI_ERR(0x08));
    CHECK(allContextsFree());
    c.service();
    CHECK(!c.linkCleanupPending() && !c.isConnecting());
    CHECK(c.lastReason()==(gaveUp ? ScaleDisconnectReason::USER_REQUEST
                                  : ScaleDisconnectReason::SUPERVISION_TIMEOUT));
    testNowMs+=SCALE_DISCONNECT_SILENCE_MS;
    CHECK(c.startScan(nullptr,false,BLE_SCAN_BALANCED_INTERVAL,BLE_SCAN_BALANCED_WINDOW,false));
  }
  CHECK(allContextsFree());
  {
    // GATT: progress keeps a discovery armed; every non-zero status ends it.
    // A write ends with its single callback, success or not.
    for (const int status : {BLE_HS_EDONE,BLE_HS_ATT_ERR(0x0a),BLE_HS_ETIMEOUT,BLE_HS_ENOTCONN}) {
      for (const TestProcedureKind kind : {TestProcedureKind::Services,TestProcedureKind::Characteristics,
                                           TestProcedureKind::Descriptors,TestProcedureKind::Write}) {
        NimbleScaleClient c(false); ready(c);
        testGattDiscoveryStatus=0;
        c.serviceCount_=1; c.services_[0]={1,20}; c.serviceIndex_=0;
        const uint8_t cccd[]={1,0};
        if (kind==TestProcedureKind::Services) c.beginServiceDiscovery();
        if (kind==TestProcedureKind::Characteristics) c.beginCharacteristicDiscovery();
        if (kind==TestProcedureKind::Descriptors) {
          CHECK(c.startProcedure(CallbackDomain::Gatt,c.beginOperation(CallbackDomain::Gatt),[](void *arg) {
            return ble_gattc_disc_all_dscs(1,10,12,NimbleScaleClient::descriptorCallback,arg); })==0);
        }
        if (kind==TestProcedureKind::Write) {
          CHECK(c.submitWrite(13,cccd,sizeof(cccd),NimbleScaleClient::WritePurpose::Subscribe,"enable_notify",true));
        }
        const TestProcedure procedure=testTake(kind);
        const ble_gatt_svc service={1,20};
        const ble_gatt_chr characteristic={2,3,BLE_GATT_CHR_PROP_NOTIFY,{{0}}};
        const ble_gatt_dsc descriptor={11,{{BLE_GATT_DSC_CLT_CFG_UUID16}}};
        for (unsigned item=0; item<2 && kind!=TestProcedureKind::Write; ++item) {
          if (kind==TestProcedureKind::Services) procedure.service(1,&progress,&service,procedure.arg);
          if (kind==TestProcedureKind::Characteristics) procedure.characteristic(1,&progress,&characteristic,procedure.arg);
          if (kind==TestProcedureKind::Descriptors) procedure.descriptor(1,&progress,10,&descriptor,procedure.arg);
          CHECK(armed(CallbackDomain::Gatt)==1);
        }
        if (kind==TestProcedureKind::Services) CHECK(c.serviceCount_==2);
        if (kind==TestProcedureKind::Descriptors) CHECK(c.cccdHandle_==11);
        testGattTerminal(procedure,status);
        CHECK(armed(CallbackDomain::Gatt)==0);
        if (kind==TestProcedureKind::Write) CHECK(c.writeResult_==status);
        if (kind==TestProcedureKind::Write) {
          // Success is a write's terminal too.
          CHECK(c.submitWrite(13,cccd,sizeof(cccd),NimbleScaleClient::WritePurpose::Subscribe,"enable_notify",true));
          testGattTerminal(testTake(kind),0);
          CHECK(armed(CallbackDomain::Gatt)==0);
        }
      }
    }
  }
  CHECK(allContextsFree());
  {
    // GATT: a disconnect fails every pending procedure of the link.
    NimbleScaleClient c(false); ready(c);
    testGattDiscoveryStatus=0;
    c.beginServiceDiscovery();
    const uint8_t cccd[]={1,0};
    CHECK(c.submitWrite(13,cccd,sizeof(cccd),NimbleScaleClient::WritePurpose::Subscribe,"enable_notify",true));
    CHECK(armed(CallbackDomain::Gatt)==2);
    testDisconnect(1,BLE_HS_HCI_ERR(0x08));
    CHECK(allContextsFree());
  }
  {
    // Stale: operation A stays armed after B started in the same domain. A's
    // callbacks count as stale and leave B alone; A's terminal frees A only.
    NimbleScaleClient c(false); ready(c);
    testGattDiscoveryStatus=0;
    c.beginServiceDiscovery();
    const TestProcedure a=testFind(TestProcedureKind::Services);
    c.beginServiceDiscovery();
    const TestProcedure b=testFind(TestProcedureKind::Services);
    CHECK(a.arg!=b.arg && armed(CallbackDomain::Gatt)==2);
    const uint32_t stale=c.staleCallbacks_, violations=callbackContexts.violations;
    const ble_gatt_svc service={1,20};
    a.service(1,&progress,&service,a.arg);
    CHECK(c.serviceCount_==0 && c.staleCallbacks_==stale+1);
    testGattTerminal(testTake(TestProcedureKind::Services,a.arg),BLE_HS_EDONE);
    CHECK(c.staleCallbacks_==stale+2 && callbackContexts.violations==violations);
    CHECK(contextOf(a).state==CallbackContextState::Free);
    CHECK(contextOf(b).state==CallbackContextState::Armed && contextOf(b).operationId==c.gattOperationId_);
    c.service();
    CHECK(c.state_==NimbleScaleClient::State::DiscoveringServices);
    b.service(1,&progress,&service,b.arg);
    testGattTerminal(testTake(TestProcedureKind::Services,b.arg),BLE_HS_EDONE);
    CHECK(c.serviceCount_==1 && armed(CallbackDomain::Gatt)==0);
    c.service(); // B's completion is current and advances discovery.
    CHECK(c.state_==NimbleScaleClient::State::DiscoveringCharacteristics);
  }
  {
    // Exhaustion: with every GATT context armed the next start is refused
    // without reuse, counted and logged; one terminal makes room again.
    NimbleScaleClient c(false); ready(c);
    testGattDiscoveryStatus=0;
    std::vector<TestProcedure> held;
    for (size_t index=0; index<kGattCallbackContexts; ++index) {
      CHECK(startServices(c)==0);
      held.push_back(testFind(TestProcedureKind::Services));
    }
    std::vector<uint32_t> operations;
    for (const auto &procedure : held) operations.push_back(contextOf(procedure).operationId);
    const uint32_t exhausted=callbackContexts.exhausted;
    const unsigned procedures=testRadioProcedures;
    capturedScaleLogs.clear();
    CHECK(startServices(c)==BLE_HS_EBUSY);
    CHECK(testRadioProcedures==procedures && testProcedures.size()==kGattCallbackContexts);
    CHECK(callbackContexts.exhausted==exhausted+1 && c.health().callbackContextExhausted==exhausted+1);
    for (size_t index=0; index<held.size(); ++index) {
      CHECK(contextOf(held[index]).state==CallbackContextState::Armed);
      CHECK(contextOf(held[index]).operationId==operations[index]);
    }
    CHECK(capturedScaleLogs.size()==1 && capturedScaleLogs[0].first==kScaleLogWarningSeverity);
    CHECK(capturedScaleLogs[0].second=="ble callback contexts exhausted domain=gatt");
    CHECK(capturedScaleLogTransport.back());
    testGattTerminal(testTake(TestProcedureKind::Services,held[1].arg),BLE_HS_EDONE);
    CHECK(startServices(c)==0 && testFind(TestProcedureKind::Services).arg==held[1].arg);
    CHECK(callbackContexts.exhausted==exhausted+1);
  }
  {
    // LRU: a released context returns only after every older free one.
    NimbleScaleClient c(false); ready(c);
    testGattDiscoveryStatus=0;
    std::vector<void *> handedOut;
    for (size_t index=0; index<=kGattCallbackContexts; ++index) {
      CHECK(startServices(c)==0);
      const TestProcedure procedure=testTake(TestProcedureKind::Services);
      handedOut.push_back(procedure.arg);
      testGattTerminal(procedure,BLE_HS_EDONE);
    }
    for (size_t first=0; first<kGattCallbackContexts; ++first) {
      for (size_t second=first+1; second<kGattCallbackContexts; ++second) {
        CHECK(handedOut[first]!=handedOut[second]);
      }
    }
    CHECK(handedOut[kGattCallbackContexts]==handedOut[0]);
  }
  {
    // Host reset: every armed context gets its terminal and the pools end up
    // free, for a pending discovery, a pending connect and a live link.
    resetHost(); NimbleScaleClient c(false);
    CHECK(c.beginConfiguredScan(false) && armed(CallbackDomain::Scan)==1);
    testHostReset();
    CHECK(allContextsFree());
    ++testSyncGeneration; c.service();
    CHECK(c.lastReason()==ScaleDisconnectReason::HOST_RESET);
  }
  {
    resetHost(); NimbleScaleClient c(false);
    (void)connecting(c);
    testHostReset();
    CHECK(allContextsFree());
  }
  {
    resetHost(); NimbleScaleClient c(false);
    (void)connecting(c);
    testGattDiscoveryStatus=0;
    (void)connected(c,7);
    CHECK(startServices(c)==0 && armed(CallbackDomain::Gatt)==2);
    const ScaleBleBackendHealth health=c.health();
    CHECK(health.scanContextsArmed==0 && health.linkContextsArmed==1 && health.gattContextsArmed==2);
    const uint32_t violations=callbackContexts.violations;
    testHostReset();
    CHECK(allContextsFree() && callbackContexts.violations==violations);
    CHECK(c.health().linkContextsArmed==0 && c.health().gattContextsArmed==0);
  }
  {
    // A callback after client teardown still frees its context.
    resetHost();
    TestProcedure discovery={}, write={};
    {
      NimbleScaleClient c(false); ready(c);
      testGattDiscoveryStatus=0;
      c.beginServiceDiscovery();
      const uint8_t cccd[]={1,0};
      CHECK(c.submitWrite(13,cccd,sizeof(cccd),NimbleScaleClient::WritePurpose::Subscribe,"enable_notify",true));
      discovery=testFind(TestProcedureKind::Services);
      write=testFind(TestProcedureKind::Write);
    }
    CHECK(callbackRegistry.owner==nullptr && armed(CallbackDomain::Gatt)==2);
    const uint32_t violations=callbackContexts.violations;
    discovery.service(1,&progress,nullptr,discovery.arg); // Progress keeps it armed.
    testGattTerminal(testTake(TestProcedureKind::Services),BLE_HS_ENOTCONN);
    testGattTerminal(testTake(TestProcedureKind::Write),BLE_HS_ENOTCONN);
    CHECK(allContextsFree() && callbackContexts.violations==violations);
  }
  {
    // Contract violations are counted and ignored, and touch no context: a
    // foreign arg, another domain's context, a second terminal.
    resetHost(); NimbleScaleClient c(false);
    CHECK(c.beginConfiguredScan(false));
    const TestProcedure scan=testFind(TestProcedureKind::Discovery);
    const uint32_t violations=callbackContexts.violations, stale=c.staleCallbacks_;
    int foreign=0;
    ble_gap_event done=gapEvent(BLE_GAP_EVENT_DISC_COMPLETE);
    CHECK(NimbleScaleClient::gapCallback(&done,&foreign)==0);
    const ble_gatt_error error={BLE_HS_EDONE,0};
    CHECK(NimbleScaleClient::writeCallback(1,&error,nullptr,scan.arg)==0);
    CHECK(callbackContexts.violations==violations+2 && c.staleCallbacks_==stale);
    CHECK(contextOf(scan).state==CallbackContextState::Armed && c.state_==NimbleScaleClient::State::Scanning);
    testGap(testTake(TestProcedureKind::Discovery),done);
    CHECK(armed(CallbackDomain::Scan)==0);
    testGap(scan,done);
    CHECK(callbackContexts.violations==violations+3 && armed(CallbackDomain::Scan)==0);
    CHECK(c.health().callbackContextViolations==violations+3);
  }
  resetHost();
  CHECK(allContextsFree());
}
};
}
int main() { NimbleScaleClientTest::run(); }
