#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstring>
#include <functional>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <thread>
#include <sys/time.h>
#include "machine/OpenBrewByWeightLaMarzoccoPublicIdentityCache.h"
#include "machine/OpenBrewByWeightLaMarzoccoService.h"
#include "machine/OpenBrewByWeightLaMarzoccoStomp.h"
#include "la_marzocco_power_test_helpers.h"
#include "OpenBrewByWeightOutboundAdmission.h"
#include "OpenBrewByWeightJsonArena.h"
#include "OpenBrewByWeightDomain.h"
#include "OpenBrewByWeightAuditLog.h"
#include "OpenBrewByWeightTaskProfiler.h"

// A status up to its last member: the byte after it is padding.
constexpr size_t kStatusBytes =
    offsetof(openbrewbyweight::LaMarzoccoStatus, rinseChecking) + sizeof(bool);

static std::atomic<uint64_t> now{1000};
static std::atomic<unsigned> timerReads{0};
uint32_t millis() { return static_cast<uint32_t>(now); }
int64_t esp_timer_get_time() { ++timerReads; return static_cast<int64_t>(now * 1000); }
static unsigned workerWakes = 0;
void xTaskNotifyGive(TaskHandle_t) { ++workerWakes; }
static bool callback = false, locked = false;
static unsigned stops = 0, destroys = 0;
static std::string transmitted;
static std::string disconnectLog;
static bool machineCategory(openbrewbyweight::DebugCategory category) {
  return category == openbrewbyweight::DebugCategory::MACHINE ||
         category == openbrewbyweight::DebugCategory::MACHINE_LINK;
}
void serialTraceCategoryf(openbrewbyweight::LogLevel level, openbrewbyweight::DebugCategory category,
                          const char *format, ...) {
  assert(!locked && level >= openbrewbyweight::LogLevel::WARNING &&
         machineCategory(category));
  char line[160];
  va_list args;
  va_start(args, format);
  vsnprintf(line, sizeof(line), format, args);
  va_end(args);
  disconnectLog = line;
}
static int muxWaitEvents = 0;
static int32_t lastMuxWaitArgs[2] = {0, 0};
static std::string lastMuxWaitDetail;
// Lock depth across every TaskMutex, kept by the observer tests install, and
// the burn countdown that forces a deterministic >=2 ms acquisition wait.
static int muxObserverDepth = 0;
static int muxBurnMicrosCalls = 0;
static int muxWaitDepthAtEvent = -1;
void addDebugEvent(openbrewbyweight::DebugCategory category,
                   openbrewbyweight::DebugCode code, int32_t argument1,
                   int32_t argument2) {
  assert(!locked && machineCategory(category));
  if (code == openbrewbyweight::DebugCode::MACHINE_MUX_WAIT) {
    ++muxWaitEvents;
    lastMuxWaitArgs[0] = argument1;
    lastMuxWaitArgs[1] = argument2;
  }
}
void addDebugEventDetail(openbrewbyweight::DebugCategory category,
                         openbrewbyweight::DebugCode code, int32_t argument1,
                         int32_t argument2, const char *detail) {
  assert(!locked && machineCategory(category));
  if (code == openbrewbyweight::DebugCode::MACHINE_MUX_WAIT) {
    ++muxWaitEvents;
    lastMuxWaitArgs[0] = argument1;
    lastMuxWaitArgs[1] = argument2;
    lastMuxWaitDetail = detail != nullptr ? detail : "";
    muxWaitDepthAtEvent = muxObserverDepth;
  }
}
// Shot trace hooks: received bytes counted outside the facade mutex.
static uint64_t traceRxBytes = 0;
static bool traceSubscribed = false;
void shotTraceNoteLaMarzoccoRx(uint32_t bytes) {
  assert(!locked);
  traceRxBytes += bytes;
}
void shotTraceNoteLaMarzoccoSubscribed(bool subscribed) { traceSubscribed = subscribed; }
static int sendLimit = -1;
static bool initFails = false, startFails = false;
static bool sessionFails = false, inhibitAfterSession = false, inhibitAfterInit = false;
static uint32_t stopDelayMs = 2, sessionDelayMs = 0, startDelayMs = 0;
static unsigned initCalls = 0, startCalls = 0;
static int pingInterval = 0;
constexpr int ESP_OK = 0;
constexpr int WEBSOCKET_EVENT_ANY = 0, WEBSOCKET_EVENT_CONNECTED = 1;
constexpr int WEBSOCKET_EVENT_DATA = 2, WEBSOCKET_EVENT_ERROR = 3, WEBSOCKET_EVENT_DISCONNECTED = 4;
constexpr int WEBSOCKET_EVENT_CLOSED = 5;
using esp_websocket_client_handle_t = void *;
struct esp_websocket_event_data_t {
  void *client = nullptr;
  struct {
    int esp_ws_handshake_status_code = 0, esp_tls_last_esp_err = 0;
    int esp_tls_stack_err = 0, esp_tls_cert_verify_flags = 0, esp_transport_sock_errno = 0;
  } error_handle;
  int data_len = 0, payload_len = 0, payload_offset = 0, op_code = 1, close_status_code = 0;
  bool fin = true;
  const char *data_ptr = nullptr;
};
using Handler = void (*)(void *, const char *, int32_t, void *);
struct esp_websocket_client_config_t {
  const char *uri = nullptr, *headers = nullptr;
  int (*crt_bundle_attach)(void *) = nullptr;
  bool disable_auto_reconnect = false, task_core_id_set = false;
  int buffer_size = 0, task_prio = 0, task_stack = 0, task_core_id = -1;
  int network_timeout_ms = 0, ping_interval_sec = 0, pingpong_timeout_sec = 0;
};
int esp_crt_bundle_attach(void *) { return 0; }
int pdMS_TO_TICKS(int value) { return value; }
void taskYIELD() {}
void *esp_websocket_client_init(const esp_websocket_client_config_t *config) {
  assert(!locked && !callback && config->disable_auto_reconnect);
  assert(config->task_core_id == 0 && config->task_prio == 1 && config->buffer_size == 4096);
  assert(config->network_timeout_ms == 10000);
  ++initCalls;
  pingInterval = config->ping_interval_sec;
  if (inhibitAfterInit) openbrewbyweight::outboundBleQuiet.store(true);
  return initFails ? nullptr : reinterpret_cast<void *>(1);
}
int esp_websocket_client_set_ping_interval_sec(void *, size_t seconds) {
  assert(!locked && !callback);
  pingInterval = static_cast<int>(seconds);
  return ESP_OK;
}
int esp_websocket_register_events(void *, int, Handler, void *) { assert(!locked); return ESP_OK; }
int esp_websocket_unregister_events(void *, int, Handler) { assert(!locked && !callback); return ESP_OK; }
int esp_websocket_client_start(void *) {
  assert(!locked && !callback);
  ++startCalls;
  now += startDelayMs;
  return startFails ? -1 : ESP_OK;
}
int esp_websocket_client_stop(void *) { assert(!locked && !callback); ++stops; now += stopDelayMs; return ESP_OK; }
int esp_websocket_client_destroy(void *) { assert(!locked && !callback); ++destroys; return ESP_OK; }
int esp_websocket_client_send_text(void *, const char *bytes, int count, int) {
  assert(!locked);
  transmitted.assign(bytes, count);
  return sendLimit < 0 ? count : std::min(sendLimit, count);
}
#include "la_marzocco_websocket_work.inc"
namespace openbrewbyweight {
void secureWipe(void *bytes, size_t count) { std::memset(bytes, 0, count); }
bool OpenBrewByWeightLaMarzoccoService::networkEligible(LaMarzoccoError &error, bool) const {
  error = LaMarzoccoError::NONE;
  return true;
}
LaMarzoccoError OpenBrewByWeightLaMarzoccoService::classifyFailure() const { return LaMarzoccoError::TRANSPORT; }
bool OpenBrewByWeightLaMarzoccoService::ensureWorkBuffer() {
  if (!work_) work_ = new WorkBuffer;
  return true;
}
static unsigned sessionCalls = 0;
bool OpenBrewByWeightLaMarzoccoService::ensureSession(const LaMarzoccoPersistedSettings &, bool, bool *) {
  ++sessionCalls;
  now += sessionDelayMs;
  if (inhibitAfterSession) outboundBleQuiet.store(true);
  std::strcpy(work_->accessToken, "synthetic-token");
  work_->accessTokenIssuedAtMs = now;
  return !sessionFails;
}
void OpenBrewByWeightLaMarzoccoService::clearSession() { work_->accessToken[0] = '\0'; }
void OpenBrewByWeightLaMarzoccoService::releaseWorkBuffer() {
  delete work_;
  work_ = nullptr;
}
bool OpenBrewByWeightLaMarzoccoService::applySignedHeaders(const LaMarzoccoPersistedSettings &, char *headers, size_t) {
  std::strcpy(headers, "synthetic-signed-upgrade\r\n");
  return true;
}
#include "machine/OpenBrewByWeightLaMarzoccoWebSocket.inc"
#include "la_marzocco_websocket_status.inc"
static unsigned temperatureWrites = 0, powerWrites = 0, dashboardReads = 0;
static std::function<void()> notifyHook;
constexpr int pdTRUE = 1;
unsigned ulTaskNotifyTake(int, int ticks) {
  now += ticks;
  if (notifyHook) notifyHook();
  return 0;
}
static uint16_t cloudTargetDeciC = 0;
static uint16_t cloudRangeMinDeciC = 0, cloudRangeMaxDeciC = 0;  // What a direct read reports.
static bool cloudIgnoresTemperature = false;
static bool cloudRefusesCommands = false;
static LaMarzoccoPowerState cloudPower = LaMarzoccoPowerState::UNKNOWN;
static LaMarzoccoSteamSwitch cloudSteam = LaMarzoccoSteamSwitch::UNKNOWN;
static uint8_t cloudSteamLevel = 0;
static unsigned steamWrites = 0;
// What the machine does with the next commands: a refusal reaches the push
// before the cloud answers the request (early) or after it.
static unsigned machineRefusals = 0;
static bool refuseEarly = false;
static std::string refusedId;
bool OpenBrewByWeightLaMarzoccoService::writePresetSetting(const LaMarzoccoPersistedSettings &,
                                                           uint8_t setting, uint16_t targetDeciC) {
  if (setting != LA_MARZOCCO_SET_BREW_TARGET) {
    ++steamWrites;
    if (setting == LA_MARZOCCO_SET_STEAM)
      cloudSteam = targetDeciC ? LaMarzoccoSteamSwitch::ON : LaMarzoccoSteamSwitch::OFF;
    else
      cloudSteamLevel = static_cast<uint8_t>(targetDeciC);
    return true;
  }
  ++temperatureWrites;
  if (cloudRefusesCommands) {
    work_->httpStatus = 403;
    return false;
  }
  if (!cloudIgnoresTemperature) cloudTargetDeciC = targetDeciC;
  return true;
}
bool OpenBrewByWeightLaMarzoccoService::writeStandby(const LaMarzoccoPersistedSettings &) {
  ++powerWrites;
  refusedId = "standby-" + std::to_string(powerWrites);
  acceptedCommand_ = laMarzoccoCommandKey(refusedId.c_str());
  if (machineRefusals == 0) {
    refusedId.clear();
    cloudPower = LaMarzoccoPowerState::OFF;
    return true;
  }
  --machineRefusals;
  if (refuseEarly && notifyHook) notifyHook();
  return true;
}
bool OpenBrewByWeightLaMarzoccoService::writePowerOn(const LaMarzoccoPersistedSettings &) {
  ++powerWrites;
  cloudPower = LaMarzoccoPowerState::ON;
  return true;
}
bool OpenBrewByWeightLaMarzoccoService::readDashboard(const LaMarzoccoPersistedSettings &,
    LaMarzoccoStatus &result, const LaMarzoccoObservationStamp *) {
  ++dashboardReads;
  result.targetValid = true;
  result.targetDeciC = cloudTargetDeciC;
  result.targetMinDeciC = cloudRangeMinDeciC;
  result.targetMaxDeciC = cloudRangeMaxDeciC;
  result.powerState = cloudPower;
  result.steamSwitch = cloudSteam;
  result.steamLevel = static_cast<LaMarzoccoSteamLevel>(cloudSteamLevel);
  return true;
}
void OpenBrewByWeightLaMarzoccoService::waitRetry(uint32_t) {}
#include "la_marzocco_websocket_commands.inc"
constexpr int ESP_FAIL = -1;
#include "machine/OpenBrewByWeightLaMarzoccoCompanionRoute.inc"
struct LaMarzoccoWebSocketTest {
  static void setupAdmissionAndBackoff() {
    for (unsigned gate = 0; gate < 4; ++gate) {
      now = 1000;
      OpenBrewByWeightLaMarzoccoService service;
      service.config_.accountConfigured = true;
      std::strcpy(service.config_.selectedSerial, "synthetic");
      service.staConnected_.store(true);
      auto &inhibited = gate == 0 ? outboundAcquisitionHeld : gate == 1 ? outboundScaleSetup
          : gate == 2 ? outboundBleQuiet : service.scaleConnecting_;
      inhibited.store(true);
      service.serviceWebSocket();
      assert(!service.websocket_ && !service.work_);
      assert(service.websocketStatus().state == LaMarzoccoSocketState::PAUSED);
      assert(service.websocketStatus(false).state == LaMarzoccoSocketState::PAUSED);
      inhibited.store(false);
      service.serviceWebSocket();
      subscribe(service);
      inhibited.store(true);
      service.serviceWebSocket();
      // Established WSS keeps its subscription through scale setup.
      assert(service.websocket_->client && service.websocketStatus().subscribed);
      service.websocket_->failed.store(true);
      service.serviceWebSocket();
      now = service.websocketStatus().retryAtMs;
      service.serviceWebSocket();
      assert(!service.websocket_->client && service.websocket_->attempts == 1);
      assert(service.websocketStatus(false).state == service.websocketStatus().state);
      inhibited.store(false);
      service.serviceWebSocket();
      assert(service.websocket_->client);
      service.stopWebSocket(true);
      delete service.work_;
    }
    for (unsigned phase = 0; phase < 2; ++phase) {
      OpenBrewByWeightLaMarzoccoService service;
      service.config_.accountConfigured = true;
      service.staConnected_.store(true);
      inhibitAfterSession = phase == 0;
      inhibitAfterInit = phase == 1;
      const auto inits = initCalls, starts = startCalls;
      service.serviceWebSocket();
      assert(initCalls == inits + phase && startCalls == starts);
      assert(service.websocket_ && !service.websocket_->client);
      inhibitAfterSession = inhibitAfterInit = false;
      outboundBleQuiet.store(false);
      service.stopWebSocket(true);
      delete service.work_;
    }
    for (unsigned phase = 0; phase < 3; ++phase) {
      now = UINT32_MAX - 2000ULL;  // Cleanup and the retry ladder cross millis rollover.
      OpenBrewByWeightLaMarzoccoService service;
      service.config_.accountConfigured = true;
      service.staConnected_.store(true);
      if (phase == 0) {
        service.serviceWebSocket();
        service.websocket_->failed.store(true);
        stopDelayMs = 10000;
        service.serviceWebSocket();
        // The first retry is immediate: the loss is processed and the socket
        // reconnects within the same worker pass.
        assert(service.websocket_->client);
        stopDelayMs = 2;
        service.websocket_->failed.store(true);
        service.serviceWebSocket();
      } else if (phase == 1) {
        sessionFails = true;
        sessionDelayMs = 10000;
        service.serviceWebSocket();
        assert(service.websocketStatus().retryAtMs == millis());
        sessionDelayMs = 0;
        service.serviceWebSocket();
      } else {
        startFails = true;
        startDelayMs = 10000;
        service.serviceWebSocket();
        assert(service.websocketStatus().retryAtMs == millis());
        startDelayMs = 0;
        startFails = false;
        sessionFails = true;  // The immediate retry fails its session.
        service.serviceWebSocket();
      }
      // Attempt two on every path: a 1 s wait, met at the exact boundary.
      assert(service.websocket_ && !service.websocket_->client);
      assert(service.websocketStatus().retryAtMs == millis() + 1000);
      sessionFails = false;
      now += 999;
      service.serviceWebSocket();
      assert(!service.websocket_->client);
      ++now;
      service.serviceWebSocket();
      assert(service.websocket_->client);
      service.stopWebSocket(true);
      delete service.work_;
    }
  }
  static void pongPublicationRace() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    service.serviceWebSocket();
    subscribe(service);
    static OpenBrewByWeightLaMarzoccoService *subject;
    static unsigned acquisitions;
    subject = &service;
    acquisitions = 0;
    const auto before = stops;
    TaskMutex::hostObserver = [](const TaskMutex *, bool acquired) {
      if (acquired && ++acquisitions == 3) {
        // Callback publishes after the worker sampled time, before its status copy.
        subject->websocketStatus_.pongAtMs = ++now;
        TaskMutex::hostObserver = nullptr;
      }
    };
    service.serviceWebSocket();
    TaskMutex::hostObserver = nullptr;
    assert(acquisitions == 3 && stops == before && service.websocketStatus().subscribed);
    service.stopWebSocket(true);
    delete service.work_;
  }
  static void renewalKeepsSubscription() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    service.serviceWebSocket();
    subscribe(service);
    const auto stopsBefore = stops;
    const auto initsBefore = initCalls;
    const auto errorsBefore = service.websocketStatus().errors;
    const auto sent = transmitted;
    // A due token renews over HTTP while the same socket stays subscribed.
    now += la_marzocco_timing::kAccessTokenRefreshAgeMs;
    deliver(service, "", true, 0xA);
    service.serviceWebSocket();
    assert(stops == stopsBefore && initCalls == initsBefore && transmitted == sent);
    assert(service.websocket_->client && service.websocketStatus().subscribed);
    assert(service.work_->accessTokenIssuedAtMs == now);
    assert(service.websocketStatus().plannedConnections == 1);
    // An obsolete observation epoch still reconnects as planned, with its own reason.
    ++service.observationFence_.epoch;
    service.serviceWebSocket();
    assert(stops == stopsBefore + 1);
    assert(std::strcmp(service.websocketStatus().reason, "obsolete") == 0);
    assert(service.websocketStatus().errors == errorsBefore);
    service.stopWebSocket(true);
    delete service.work_;
  }
  static void slowHandshakeIsNotAReconnect() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    service.serviceWebSocket();
    const auto stopsBefore = stops;
    now += 12000;  // Slow DNS/TLS: the transport is still connecting.
    service.serviceWebSocket();
    assert(stops == stopsBefore && service.websocket_ && service.websocket_->client);
    subscribe(service);
    assert(stops == stopsBefore && service.websocketStatus().unexpectedConnections == 0);
    service.stopWebSocket(true);
    delete service.work_;
  }
  static void connectionClassification() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    service.serviceWebSocket();
    assert(service.websocketStatus().plannedConnections == 0);
    subscribe(service);
    uint32_t planned = 1, unexpected = 0;
    // Every intentional pause and obsolete observation stays planned; shots,
    // scale gates and token renewal keep the open subscription.
    // A firmware update is not a cause: the subscription stays live through OTA.
    for (int cause = 0; cause < 10; ++cause) {
      switch (cause) {
        case 0: service.shotActive_.store(true); outboundScaleConnected.store(true); break;
        case 1: publishOutboundAcquisition(true, ++now); break;
        case 2: outboundBleQuiet.store(true); break;
        case 3: outboundMaintenance.store(true); break;
        case 4: now += la_marzocco_timing::kAccessTokenRefreshAgeMs; deliver(service, "", true, 0xA); break;
        case 5:
          deliver(service, "MESS", false);
          now += 10000;
          ++service.observationFence_.epoch;
          break;
        case 6: service.apActive_.store(true); break;
        case 7: service.config_.options &= ~LA_MARZOCCO_OBSERVE_STATE; break;
        case 8: service.config_.connectionType = static_cast<uint8_t>(LaMarzoccoConnectionType::API); break;
        case 9: service.clearSessionRequested_.store(true); break;
      }
      service.serviceWebSocket();
      const bool kept = cause <= 2 || cause == 4;
      assert(!kept || (service.websocketStatus().subscribed && service.websocket_->client));
      service.shotActive_.store(false);
      outboundScaleConnected.store(false);
      publishOutboundAcquisition(false, now);
      outboundBleQuiet.store(false);
      outboundMaintenance.store(false);
      service.apActive_.store(false);
      service.config_.options |= LA_MARZOCCO_OBSERVE_STATE;
      service.config_.connectionType = static_cast<uint8_t>(LaMarzoccoConnectionType::WEBSOCKET);
      service.clearSessionRequested_.store(false);
      service.serviceWebSocket();
      if (!kept) { subscribe(service); ++planned; }
      else assert(service.websocketStatus().subscribed);
      assert(service.websocketStatus().plannedConnections == planned);
      assert(service.websocketStatus().unexpectedConnections == unexpected);
    }
    // Cleaning supervision keeps its pushes through scale acquisition/setup/quiet.
    service.backflush_.observe(MachineBackflushPhase::INACTIVE, 0);
    service.backflush_.observe(MachineBackflushPhase::AWAITING, 0);
    outboundBleQuiet.store(true);
    service.serviceWebSocket();
    assert(service.backflush_.status().busy() && service.websocketStatus().subscribed);
    outboundBleQuiet.store(false);
    service.backflush_.observe(MachineBackflushPhase::INACTIVE, 0);
    // Failures remain unexpected through a maintenance release or radio pause.
    for (int cause = 0; cause < 8; ++cause) {
      switch (cause) {
        case 0: {
          esp_websocket_event_data_t event;
          service.websocketEvent(&service, nullptr, WEBSOCKET_EVENT_CLOSED, &event);
          break;
        }
        case 1: deliver(service, std::string("ERROR\n\n") + '\0'); break;
        case 2: service.websocketStatus_.subscribed = false; now += 10000; break;
        case 3: deliver(service, "MESS", false); now += 10000; break;
        case 4: service.staConnected_.store(false); break;
        case 5: case 6:
          service.stopWebSocket();
          initFails = cause == 5;
          startFails = cause == 6;
          break;
        case 7: {
          esp_websocket_event_data_t event;
          event.error_handle.esp_ws_handshake_status_code = 401;
          service.websocketEvent(&service, nullptr, WEBSOCKET_EVENT_ERROR, &event);
          break;
        }
      }
      service.serviceWebSocket();
      assert(service.websocketStatus().plannedConnections == planned);
      assert(service.websocketStatus().unexpectedConnections == unexpected);
      outboundMaintenance.store(true);
      service.serviceWebSocket();
      assert(!service.websocket_);
      outboundMaintenance.store(false);
      initFails = startFails = false;
      service.staConnected_.store(true);
      now = std::max(now.load(), uint64_t(service.websocketStatus().retryAtMs));
      service.serviceWebSocket();
      subscribe(service);
      assert(service.websocketStatus().plannedConnections == planned);
      assert(service.websocketStatus().unexpectedConnections == ++unexpected);
    }
    service.stopWebSocket(true);
    delete service.work_;
    service.work_ = nullptr;
  }
  static void lifecycleRegressions() {
    TaskMutex::hostObserver = [](const TaskMutex *, bool acquired) { locked = acquired; };
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    service.serviceWebSocket();
    subscribe(service);
    const char *off = R"({"widgets":[{"code":"CMMachineStatus","output":{"mode":"StandBy"}}]})";
    deliver(service, observation(service, off));
    esp_websocket_event_data_t event;
    event.client = service.websocket_->client;
    event.close_status_code = 1006;
    callback = true;
    service.websocketEvent(&service, nullptr, WEBSOCKET_EVENT_CLOSED, &event);
    callback = false;
    assert(disconnectLog == "La Marzocco WS closed close=1006 http=0 tls=0 stack=0 verify=0 errno=0");
    event.close_status_code = 0;
    service.serviceWebSocket();
    // The first retry is immediate: the loss is processed and the socket
    // reconnects within the same worker pass.
    assert(service.websocket_->client && service.websocketStatus().state == LaMarzoccoSocketState::CONNECTING);
    subscribe(service);
    deliver(service, observation(service, off));
    assert(service.powerState_.notePhysicalStart(service.published_, true, true, now));
    service.stopWebSocket();  // Also used by the HTTP progress cancellation path.
    assert(retained(service.powerState_));
    now += 100000;
    assert(service.powerState_.effectiveStatus(service.published_, true, millis()).effectiveOn);
    service.serviceWebSocket();
    subscribe(service);
    for (unsigned attempt = 0; attempt < 2; ++attempt) {
      event.client = service.websocket_->client;
      event.error_handle.esp_ws_handshake_status_code = 401;
      callback = true;
      service.websocketEvent(&service, nullptr, WEBSOCKET_EVENT_ERROR, &event);
      if (attempt == 0) {
        event.error_handle.esp_tls_last_esp_err = 32774;
        event.error_handle.esp_tls_stack_err = -29312;
        event.error_handle.esp_tls_cert_verify_flags = 8;
        event.error_handle.esp_transport_sock_errno = 110;
        event.data_ptr = "synthetic-token-and-signed-header";
        service.websocketEvent(&service, nullptr, WEBSOCKET_EVENT_DISCONNECTED, &event);
        assert(disconnectLog == "La Marzocco WS disconnected close=0 http=401 tls=32774 stack=-29312 verify=8 errno=110");
      }
      callback = false;
      service.serviceWebSocket();
      if (attempt == 0) {
        now = service.websocketStatus().retryAtMs;
        outboundMaintenance.store(true);
        service.serviceWebSocket();
        assert(!service.websocket_);
        outboundMaintenance.store(false);
        service.serviceWebSocket();
      }
    }
    assert(service.websocketStatus().state == LaMarzoccoSocketState::AUTH_ERROR);
    publishOutboundAcquisition(true, now);
    service.serviceWebSocket();
    publishOutboundAcquisition(false, now);
    now += 60000;
    service.serviceWebSocket();
    assert(service.websocketStatus().state == LaMarzoccoSocketState::AUTH_ERROR && !service.websocket_->client);
    outboundMaintenance.store(true);
    service.serviceWebSocket();
    assert(!service.websocket_);
    outboundMaintenance.store(false);
    service.serviceWebSocket();
    assert(service.websocketStatus().state == LaMarzoccoSocketState::AUTH_ERROR && !service.websocket_);
    service.websocketRetryRequested_.store(true);
    service.serviceWebSocket();
    assert(service.websocket_ && service.websocket_->client);
    service.stopWebSocket(true);
    delete service.work_;
    service.work_ = nullptr;
    TaskMutex::hostObserver = nullptr;
  }
  static void deliver(OpenBrewByWeightLaMarzoccoService &service, const std::string &bytes,
                      bool fin = true, int opcode = 1) {
    esp_websocket_event_data_t message;
    message.client = service.websocket_->client;
    message.data_ptr = bytes.data();
    message.data_len = message.payload_len = static_cast<int>(bytes.size());
    message.fin = fin;
    message.op_code = opcode;
    callback = true;
    const uint64_t traced = traceRxBytes;
    service.websocketEvent(&service, nullptr, WEBSOCKET_EVENT_DATA, &message);
    assert(traceRxBytes == traced + (opcode <= 2 ? bytes.size() : 0));
    callback = false;
  }
  static std::string observation(OpenBrewByWeightLaMarzoccoService &service, const char *body) {
    return std::string("MESSAGE\ndestination:") + service.websocket_->destination +
        "\nsubscription:" + service.websocket_->subscription + "\n\n" + body + std::string(1, '\0');
  }
  static void subscribe(OpenBrewByWeightLaMarzoccoService &service) {
    esp_websocket_event_data_t message;
    message.client = service.websocket_->client;
    callback = true;
    service.websocketEvent(&service, nullptr, WEBSOCKET_EVENT_CONNECTED, &message);
    callback = false;
    assert(transmitted.find("Authorization:Bearer synthetic-token") != std::string::npos);
    assert(service.websocket_->connect[0] == '\0');
    deliver(service, std::string("CONNECTED\nversion:1.2\n\n") + std::string(1, '\0'));
    assert(service.websocketStatus().subscribed && traceSubscribed);
    assert(service.snapshotPending_);
    assert(service.snapshotStamp_.epoch == service.observationFence_.epoch);
    assert(service.snapshotStamp_.connectionRevision == service.observationFence_.connectionRevision);
    assert(transmitted.find(service.websocket_->destination) != std::string::npos);
  }
  static void run() {
    TaskMutex::hostObserver = [](const TaskMutex *, bool acquired) { locked = acquired; };
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    service.serviceWebSocket();
    assert(service.websocket_ && service.websocket_->client);
    service.websocketStatus_.transmitBytes = UINT32_MAX;
    subscribe(service);
    assert(service.websocketStatus().transmitBytes > UINT32_MAX);
    const char *off = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"StandBy"}},{"code":"CMBackFlush","output":{"status":"Requested"}}]})";
    deliver(service, observation(service, off));
    assert(service.published_.powerState == LaMarzoccoPowerState::OFF);
    assert(service.websocketStatus().cleaning == LaMarzoccoCleaningState::REQUESTED);
    // A relay-only wake keeps the socket and accepts confirming push evidence.
    const auto connectionsBeforeWake = service.websocketStatus().reconnects;
    assert(service.powerState_.notePhysicalStart(service.published_, true, true, ++now));
    service.serviceWebSocket();
    assert(stops == 0 && destroys == 0);
    assert(service.websocketStatus().reconnects == connectionsBeforeWake);
    deliver(service, observation(service, R"({"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}}]})"));
    assert(!service.powerState_.effectiveStatus(service.published_, true, now).optimisticOn);
    // Callback publication does not depend on the HTTP owner's progress.
    service.active_ = true;
    const char *on = R"({"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}}]})";
    // The SDK's 64-bit monotonic clock keeps bins intact across millis rollover.
    const auto onFrame = observation(service, on), offFrame = observation(service, off);
    service.websocketStatus_.receiveBytes = UINT32_MAX;
    now = UINT32_MAX - 400ULL;
    deliver(service, onFrame);
    now += 800;
    deliver(service, offFrame);
    auto rates = service.websocketStatus();
    assert(rates.receiveBytes > UINT32_MAX);
    assert(rates.receivePerSecond == offFrame.size());
    assert(rates.receivePerMinute == onFrame.size() + offFrame.size());
    // Home needs a coherent cleaning snapshot, without reading the rate clock.
    const auto reads = timerReads.load();
    for (unsigned i = 0; i < 40; ++i) {
      const auto home = service.websocketStatus(false);
      assert(home.cleaning == rates.cleaning && home.cleaningAvailable == rates.cleaningAvailable);
      assert(home.receivePerMinute == 0 && home.receivePerSecond == 0);
    }
    assert(timerReads == reads);
    assert(service.websocketStatus().receivePerMinute == rates.receivePerMinute);
    assert(timerReads == reads + 1);
    now += 61000;
    rates = service.websocketStatus();
    assert(rates.receivePerSecond == 0 && rates.receivePerMinute == 0);
    std::thread receiver([&] { deliver(service, observation(service, on)); });
    receiver.join();
    assert(service.published_.powerState == LaMarzoccoPowerState::ON);
    service.active_ = false;
    const auto fresh = service.published_.sampleAtMs;
    deliver(service, observation(service, R"({"connected":false,"widgets":[{"code":"CMMachineStatus","output":{"mode":"StandBy"}}]})"));
    assert(service.published_.sampleAtMs == fresh && retained(service.powerState_));
    // Discovery retains WebSocket observation and accepts fresh frames.
    publishOutboundAcquisition(true, ++now);
    deliver(service, observation(service, off));
    assert(service.published_.sampleAtMs == millis());
    service.websocketStatus_.pongAtMs = millis();
    service.serviceWebSocket();
    assert(stops == 0 && destroys == 0 && service.websocket_->client);
    assert(service.websocketStatus().state == LaMarzoccoSocketState::STREAMING);
    publishOutboundAcquisition(false, now);
    service.serviceWebSocket();
    deliver(service, observation(service, off));
    assert(!retained(service.powerState_));
    // Unscaled paddle shots retain both the subscription and fresh push evidence.
    const auto stopsBeforeShot = stops;
    const auto epoch = service.observationFence_.epoch;
    outboundShotActive.store(true);
    service.shotActive_.store(true);
    service.inhibitCloud();
    service.serviceWebSocket();
    deliver(service, observation(service, on));
    assert(stops == stopsBeforeShot && service.websocketStatus().subscribed);
    assert(service.observationFence_.epoch == epoch);
    assert(service.currentStatus().quality == LaMarzoccoObservationQuality::CURRENT);
    assert(!service.currentStatus().shotPaused && !service.abortRequested_.load());
    // A live scale parks the subscription from the shot's start until its
    // relay opens: an UNSUBSCRIBE, pings stopped, socket and fence kept, no
    // frame timeout; a push still in flight is dropped without failing.
    assert(pingInterval == 15);
    outboundScaleConnected.store(true);
    service.serviceWebSocket();
    assert(transmitted.rfind("UNSUBSCRIBE\nid:", 0) == 0 && pingInterval == 3600);
    assert(stops == stopsBeforeShot && service.websocketStatus().subscribed);
    deliver(service, observation(service, off));
    assert(!service.websocket_->failed.load() && service.currentStatus().shotPaused);
    assert(service.published_.powerState == LaMarzoccoPowerState::ON);
    now += 40000;
    service.serviceWebSocket();
    assert(stops == stopsBeforeShot && service.websocket_->parked.load());
    // The relay opens with the scale still connected: SUBSCRIBE and pings
    // resume at once, nothing is re-read, and liveness counts from now.
    service.shotActive_.store(false);
    outboundShotActive.store(false);
    service.serviceWebSocket();
    assert(transmitted.rfind("SUBSCRIBE\ndestination:", 0) == 0 && pingInterval == 15);
    assert(!service.websocket_->parked.load() && !service.snapshotPending_);
    assert(stops == stopsBeforeShot && service.observationFence_.epoch == epoch);
    deliver(service, observation(service, off));
    assert(service.published_.powerState == LaMarzoccoPowerState::OFF);
    now += 20000;
    service.serviceWebSocket();
    assert(stops == stopsBeforeShot);
    const auto sentBeforeShot = transmitted;
    // A whole shot elapsing between owner turns needs no resync either.
    outboundScaleConnected.store(true);
    outboundShotActive.store(true);
    service.inhibitCloud();
    outboundShotActive.store(false);
    deliver(service, observation(service, on));
    assert(service.published_.powerState == LaMarzoccoPowerState::ON);
    service.serviceWebSocket();
    assert(stops == stopsBeforeShot && transmitted == sentBeforeShot);
    outboundScaleConnected.store(false);
    deliver(service, observation(service, off));
    assert(!retained(service.powerState_));
    // A fragmented message started before an intent cannot confirm that intent.
    const auto bytes = observation(service, off);
    deliver(service, bytes.substr(0, 15), false);
    assert(service.powerState_.notePhysicalStart(service.published_, true, true, ++now));
    deliver(service, bytes.substr(15), true, 0);
    assert(service.powerState_.effectiveStatus(service.published_, true, now).optimisticOn);
    // Routing and malformed complete documents fail without partial publication.
    const auto before = service.published_.sampleAtMs;
    auto wrong = observation(service, on);
    wrong.replace(wrong.find("/ws/sn/"), 7, "/other/");
    deliver(service, wrong);
    assert(service.websocket_->failed.load() && service.published_.sampleAtMs == before);
    service.stopWebSocket(true);
    assert(!service.websocket_ && service.websocketStatus().retainedBytes == 0);
    service.websocketStatus_.retryAtMs = 0;
    service.serviceWebSocket();
    const auto transmittedBefore = service.websocketStatus().transmitBytes;
    sendLimit = 5;
    esp_websocket_event_data_t partial;
    partial.client = service.websocket_->client;
    callback = true;
    service.websocketEvent(&service, nullptr, WEBSOCKET_EVENT_CONNECTED, &partial);
    callback = false;
    assert(service.websocketStatus().transmitBytes == transmittedBefore + 5);
    assert(service.websocket_->failed.load() && service.websocket_->connect[0] == '\0');
    sendLimit = -1;
    outboundMaintenance.store(true);
    service.serviceWebSocket();
    assert(!service.websocket_ && service.websocketStatus().state == LaMarzoccoSocketState::PAUSED);
    assert(std::strcmp(service.websocketStatus().reason, "maintenance") == 0);
    outboundMaintenance.store(false);
    detail::g_hostAllocationsUntilFailure.store(0);
    service.serviceWebSocket();
    assert(!service.websocket_ && service.websocketStatus().allocationFailures == 1);
    detail::g_hostAllocationsUntilFailure.store(-1);
    delete service.work_;
    service.work_ = nullptr;
    TaskMutex::hostObserver = nullptr;
  }
  static void initialSynchronization() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.published_.connectionFreshness = true;
    service.staConnected_.store(true);
    service.serviceWebSocket();
    subscribe(service);
    const auto firstStamp = service.snapshotStamp_;
    LaMarzoccoObservation initial;
    initial.stamp = firstStamp;
    initial.source = LaMarzoccoObservationSource::HTTP_INITIAL;
    initial.powerPresent = true;
    initial.mode = LaMarzoccoObservedMode::BREWING;
    initial.receivedAtMs = now;
    assert(service.observationFence_.merge(service.published_, service.powerState_, initial, true));
    now += 600000;
    assert(service.currentStatus().quality == LaMarzoccoObservationQuality::CURRENT);
    assert(service.currentStatus().powerSource == LaMarzoccoObservationSource::HTTP_INITIAL);
    outboundAcquisitionHeld.store(true);
    assert(service.currentStatus().quality == LaMarzoccoObservationQuality::CURRENT);
    outboundAcquisitionHeld.store(false);
    deliver(service, observation(service, R"({"widgets":[{"code":"CMMachineStatus","output":{"mode":"StandBy"}}]})"));
    assert(service.published_.powerSource == LaMarzoccoObservationSource::WEBSOCKET);
    assert(service.snapshotStamp_.powerRevision == firstStamp.powerRevision);
    service.snapshotPending_ = false;  // Owner has dispatched initialization.
    deliver(service, observation(service, R"({"connected":false})"));
    assert(service.observationFence_.offline && retained(service.powerState_));
    deliver(service, observation(service, R"({"connected":true})"));
    // Back online without power queues no HTTPS read; the next push resyncs.
    assert(!service.snapshotPending_ && !service.observationFence_.synchronized);
    deliver(service, observation(service, R"({"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}}]})"));
    assert(service.observationFence_.synchronized);
    ++outboundAcquisitionGeneration;
    assert(service.currentStatus().quality == LaMarzoccoObservationQuality::CURRENT);
    esp_websocket_event_data_t event;
    service.websocketEvent(&service, nullptr, WEBSOCKET_EVENT_CLOSED, &event);
    assert(!service.observationFence_.synchronized && !service.snapshotPending_);
    assert(retained(service.powerState_));  // Invalidated before owner teardown.
    assert(service.currentStatus().quality == LaMarzoccoObservationQuality::STALE);
    service.stopWebSocket();
    assert(!service.snapshotPending_);
    service.serviceWebSocket();
    subscribe(service);
    assert(service.snapshotStamp_.connectionRevision != firstStamp.connectionRevision);
    assert(service.currentStatus().quality == LaMarzoccoObservationQuality::STALE);
    service.stopWebSocket(true);
    delete service.work_;
  }
  static void commandsSkipUnchangedMachineState() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    service.config_.options = LA_MARZOCCO_APPLY_MACHINE_SETTINGS | LA_MARZOCCO_OBSERVE_STATE |
        LA_MARZOCCO_POWER_ON_WITH_SCALE | LA_MARZOCCO_SHUTDOWN_WITH_SCALE;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.published_.connectionFreshness = true;
    service.staConnected_.store(true);
    service.serviceWebSocket();
    subscribe(service);
    const char *brewing93 = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMCoffeeBoiler","output":{"status":"Ready","targetTemperature":93.0,"targetTemperatureMin":80,"targetTemperatureMax":100}}]})";
    deliver(service, observation(service, brewing93));
    assert(service.observationFence_.temperatureTrusted && service.observationFence_.powerTrusted);
    uint32_t requestId = 0;
    const auto temperature = [&](uint16_t targetDeciC) {
      LaMarzoccoRequest request;
      request.type = LaMarzoccoRequestType::APPLY_MACHINE_SETTINGS;
      request.presetId = 1;
      request.targetDeciC = targetDeciC;
      request.requestId = ++requestId;
      service.desiredTemperature_ = {};
      service.desiredTemperature_.request = request;
      service.desiredTemperature_.machineConfigGeneration = service.configGeneration_;
      service.desiredTemperature_.present = true;
      return request;
    };
    const auto power = [&](LaMarzoccoRequestType type) {
      LaMarzoccoRequest request;
      request.type = type;
      request.requestId = ++requestId;
      service.desiredPower_ = {};
      service.desiredPower_.request = request;
      service.desiredPower_.machineConfigGeneration = service.configGeneration_;
      service.desiredPower_.shotGeneration = service.shotGeneration_.load();
      service.desiredPower_.present = true;
      return service.executePowerApplication(request, service.configGeneration_);
    };
    // A trusted equal target needs no cloud command; a different one does.
    assert(service.executeTemperatureApplication(temperature(930), service.configGeneration_));
    assert(temperatureWrites == 0 && !service.desiredTemperature_.present);
    assert(service.published_.temperatureState == LaMarzoccoTemperatureState::CONFIRMED);
    // The push showing the new target confirms it without an HTTPS read.
    const auto readsBefore = dashboardReads;
    notifyHook = [&] {
      notifyHook = nullptr;
      deliver(service, observation(service, R"({"widgets":[{"code":"CMCoffeeBoiler","output":{"status":"Ready","targetTemperature":94.0}}]})"));
    };
    assert(service.executeTemperatureApplication(temperature(940), service.configGeneration_));
    assert(temperatureWrites == 1 && !service.desiredTemperature_.present);
    assert(dashboardReads == readsBefore);
    deliver(service, observation(service, brewing93));
    // A gap in observation removes the trust: the machine is read first, and
    // only a target it does not hold is written.
    service.observationFence_.invalidate();
    cloudTargetDeciC = 930;
    auto gapReads = dashboardReads;
    assert(service.executeTemperatureApplication(temperature(930), service.configGeneration_));
    assert(temperatureWrites == 1 && dashboardReads == gapReads + 1);
    deliver(service, observation(service, brewing93));
    service.observationFence_.invalidate();
    cloudTargetDeciC = 940;
    assert(service.executeTemperatureApplication(temperature(930), service.configGeneration_));
    assert(temperatureWrites == 2);
    // Measured power on a live subscription skips a command that changes nothing.
    deliver(service, observation(service, brewing93));
    assert(power(LaMarzoccoRequestType::SET_POWER_ON));
    assert(powerWrites == 0 && !service.desiredPower_.present);
    assert(power(LaMarzoccoRequestType::SET_STANDBY) && powerWrites == 1);
    // An offline machine defers a target locally and drops power commands.
    deliver(service, observation(service, R"({"connected":false})"));
    assert(!service.executeTemperatureApplication(temperature(950), service.configGeneration_));
    assert(temperatureWrites == 2 && service.desiredTemperature_.present);
    assert(!power(LaMarzoccoRequestType::SET_POWER_ON));
    assert(powerWrites == 1 && !service.desiredPower_.present);
    // An accepted command the machine never confirms stops after a few cycles.
    deliver(service, observation(service, R"({"connected":true})"));
    cloudIgnoresTemperature = true;
    const auto unconfirmed = temperature(960);
    for (uint8_t cycle = 1; cycle <= la_marzocco_timing::kMaxCommandCycles; ++cycle) {
      assert(!service.executeTemperatureApplication(unconfirmed, service.configGeneration_));
      assert(service.desiredTemperature_.present == (cycle < la_marzocco_timing::kMaxCommandCycles));
    }
    assert(temperatureWrites == 3);
    cloudIgnoresTemperature = false;
    // A 403 command answer discards the session token, as the observation
    // lane does; ensureSession had just refilled it for this attempt.
    cloudRefusesCommands = true;
    const auto sessionsBefore = sessionCalls;
    assert(!service.executeTemperatureApplication(temperature(970), service.configGeneration_));
    assert(sessionCalls == sessionsBefore + 1 && service.work_->accessToken[0] == '\0');
    cloudRefusesCommands = false;
    service.work_->httpStatus = 0;
    // No frame has brought the machine's range: the controller reads it
    // first and sends the preset inside it, never the preset's own value.
    service.published_.targetMinDeciC = service.published_.targetMaxDeciC = 0;
    service.observationFence_.invalidate();
    cloudRangeMinDeciC = 850;
    cloudRangeMaxDeciC = 1040;
    auto writes = temperatureWrites, reads = dashboardReads;
    assert(service.executeTemperatureApplication(temperature(800), service.configGeneration_));
    assert(temperatureWrites == writes + 1 && cloudTargetDeciC == 850 && dashboardReads > reads);
    assert(service.published_.requestedTargetDeciC == 800 &&
           service.published_.appliedTargetDeciC == 850);
    // A machine that reports no range is sent nothing at all.
    cloudRangeMinDeciC = cloudRangeMaxDeciC = 0;
    writes = temperatureWrites;
    assert(!service.executeTemperatureApplication(temperature(930), service.configGeneration_));
    assert(temperatureWrites == writes && cloudTargetDeciC == 850);
    assert(service.published_.temperatureState == LaMarzoccoTemperatureState::FAILED &&
           service.published_.temperatureError == LaMarzoccoError::REJECTED);
    service.stopWebSocket(true);
    delete service.work_;
  }
  static void refusedCommandsAreSentOnceMore() {
    for (const bool early : {false, true}) {
      now = 1000;
      OpenBrewByWeightLaMarzoccoService service;
      service.config_.accountConfigured = true;
      service.config_.options = LA_MARZOCCO_APPLY_MACHINE_SETTINGS | LA_MARZOCCO_OBSERVE_STATE |
          LA_MARZOCCO_SHUTDOWN_WITH_SCALE;
      std::strcpy(service.config_.selectedSerial, "synthetic");
      service.published_.connectionFreshness = true;
      service.staConnected_.store(true);
      service.serviceWebSocket();
      subscribe(service);
      const char *brewing = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMCoffeeBoiler","output":{"status":"Ready","targetTemperature":93.0,"targetTemperatureMin":80,"targetTemperatureMax":100}}]})";
      deliver(service, observation(service, brewing));
      uint32_t requestId = 0;
      const auto standby = [&] {
        LaMarzoccoRequest request;
        request.type = LaMarzoccoRequestType::SET_STANDBY;
        request.requestId = ++requestId;
        service.desiredPower_ = {};
        service.desiredPower_.request = request;
        service.desiredPower_.machineConfigGeneration = service.configGeneration_;
        service.desiredPower_.shotGeneration = service.shotGeneration_.load();
        service.desiredPower_.present = true;
        return service.executePowerApplication(request, service.configGeneration_);
      };
      refuseEarly = early;
      // The push lists other commands too: one still running and one of the
      // app's that failed. Only the refusal of this one counts.
      notifyHook = [&] {
        if (!refusedId.empty()) {
          if (!early) assert(service.currentStatus().optimisticOff);
          deliver(service, observation(service, (R"({"commands":[{"id":"app","status":"Failed","errorCode":"X"},{"id":")" +
              refusedId + R"(","status":"Failed","errorCode":"MachineBusy"},{"id":"other","status":"InProgress","errorCode":null}]})").c_str()));
          refusedId.clear();
        } else if (machineRefusals == 0 && cloudPower == LaMarzoccoPowerState::OFF) {
          deliver(service, observation(service, R"({"widgets":[{"code":"CMMachineStatus","output":{"mode":"StandBy"}}]})"));
        }
      };
      // Refused once: sent again at once, and the machine obeys.
      cloudPower = LaMarzoccoPowerState::ON;
      machineRefusals = 1;
      auto writes = powerWrites, reads = dashboardReads;
      const auto startedAt = now.load();
      assert(standby() && !service.desiredPower_.present);
      assert(powerWrites == writes + 2 && dashboardReads == reads);
      assert(now - startedAt < la_marzocco_timing::kPushConfirmMs);
      assert(service.published_.powerState == LaMarzoccoPowerState::OFF);
      // Refused twice: the request ends and the machine still reads as on.
      deliver(service, observation(service, brewing));
      cloudPower = LaMarzoccoPowerState::ON;
      machineRefusals = 2;
      writes = powerWrites;
      assert(!standby() && !service.desiredPower_.present);
      assert(powerWrites == writes + 2 && dashboardReads == reads);
      assert(disconnectLog.find("error=rejected") != std::string::npos);
      assert(!service.currentStatus().optimisticOff && service.currentStatus().effectiveOn);
      notifyHook = nullptr;
      refuseEarly = false;
      refusedId.clear();
      service.stopWebSocket(true);
      delete service.work_;
    }
  }
  static void presetSteamSettingsSendOnlyDifferences() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    service.config_.options = LA_MARZOCCO_APPLY_MACHINE_SETTINGS | LA_MARZOCCO_OBSERVE_STATE;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.published_.connectionFreshness = true;
    service.staConnected_.store(true);
    service.serviceWebSocket();
    subscribe(service);
    const auto frame = [](const char *steam) {
      return std::string(R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMCoffeeBoiler","output":{"status":"Ready","targetTemperature":93.0,"targetTemperatureMin":80,"targetTemperatureMax":100}},)") +
             steam + "]}";
    };
    const std::string micra = frame(R"({"code":"CMSteamBoilerLevel","output":{"status":"Ready","enabled":true,"targetLevel":"Level3"}})");
    deliver(service, observation(service, micra.c_str()));
    assert(service.observationFence_.steamTrusted &&
           service.published_.steamSwitch == LaMarzoccoSteamSwitch::ON);
    uint32_t requestId = 0;
    const auto apply = [&](bool steamEnabled, uint8_t steamLevel) {
      LaMarzoccoRequest request;
      request.type = LaMarzoccoRequestType::APPLY_MACHINE_SETTINGS;
      request.presetId = 1;
      request.targetDeciC = 930;
      request.steamEnabled = steamEnabled;
      request.steamLevel = steamLevel;
      request.requestId = ++requestId;
      service.desiredTemperature_ = {};
      service.desiredTemperature_.request = request;
      service.desiredTemperature_.machineConfigGeneration = service.configGeneration_;
      service.desiredTemperature_.present = true;
      return service.executeTemperatureApplication(request, service.configGeneration_);
    };
    const auto confirmWith = [&](const char *steam) {
      notifyHook = [&service, steam] {
        notifyHook = nullptr;
        deliver(service, observation(service, (std::string(R"({"widgets":[)") + steam + "]}").c_str()));
      };
    };
    const auto steamBefore = steamWrites, temperatureBefore = temperatureWrites,
               readsBefore = dashboardReads;
    // Every setting already held: nothing is sent.
    assert(apply(true, 3) && steamWrites == steamBefore && temperatureWrites == temperatureBefore);
    assert(service.published_.temperatureState == LaMarzoccoTemperatureState::CONFIRMED);
    // Only the level differs: only the level is sent.
    confirmWith(R"({"code":"CMSteamBoilerLevel","output":{"status":"Ready","enabled":true,"targetLevel":"Level2"}})");
    assert(apply(true, 2) && steamWrites == steamBefore + 1 && cloudSteamLevel == 2);
    assert(temperatureWrites == temperatureBefore && !service.desiredTemperature_.present);
    // Steam turned off: the switch is sent and the level is left alone.
    cloudSteamLevel = 0;
    confirmWith(R"({"code":"CMSteamBoilerLevel","output":{"status":"Off","enabled":false,"targetLevel":"Level2"}})");
    assert(apply(false, 3) && steamWrites == steamBefore + 2);
    assert(cloudSteam == LaMarzoccoSteamSwitch::OFF && cloudSteamLevel == 0);
    // A level widget that omits its switch still shows the level it holds.
    const std::string noSwitch = frame(R"({"code":"CMSteamBoilerLevel","output":{"status":"Ready","targetLevel":"Level1"}})");
    deliver(service, observation(service, noSwitch.c_str()));
    assert(apply(true, 1) && steamWrites == steamBefore + 2);
    assert(service.published_.temperatureState == LaMarzoccoTemperatureState::CONFIRMED);
    // A machine that sets steam by temperature (Linea Mini) gets the switch only.
    const std::string mini = frame(R"({"code":"CMSteamBoilerTemperature","output":{"status":"Off","enabled":false}})");
    service.published_.steamLevel = LaMarzoccoSteamLevel::UNKNOWN;  // As a fresh Mini.
    deliver(service, observation(service, mini.c_str()));
    assert(service.published_.steamLevel == LaMarzoccoSteamLevel::NONE &&
           service.published_.steamSwitch == LaMarzoccoSteamSwitch::OFF);
    confirmWith(R"({"code":"CMSteamBoilerTemperature","output":{"status":"HeatingUp","enabled":true}})");
    assert(apply(true, 3) && steamWrites == steamBefore + 3);
    assert(cloudSteam == LaMarzoccoSteamSwitch::ON && cloudSteamLevel == 0);
    assert(temperatureWrites == temperatureBefore && dashboardReads == readsBefore);
    service.stopWebSocket(true);
    delete service.work_;
  }
  static void backflushContract() {
    const char *inactive = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMBackFlush","output":{"status":"Off"}}]})";
    const char *awaiting = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMBackFlush","output":{"status":"Requested"}}]})";
    const char *active = R"({"widgets":[{"code":"CMBackFlush","output":{"status":"Cleaning"}}]})";
    for (bool scalePresent : {false, true}) for (int scenario = 0; scenario < 5; ++scenario) {
      outboundScaleConnected.store(scalePresent);
      now = 1000;
      OpenBrewByWeightLaMarzoccoService service;
      service.config_.accountConfigured = true;
      std::strcpy(service.config_.selectedSerial, "synthetic");
      service.staConnected_.store(true);
      service.tokenAvailable_.store(true);
      service.tokenIssuedAtMs_.store(millis());
      service.serviceWebSocket();
      subscribe(service);
      if (scenario != 1) deliver(service, observation(service, inactive));
      deliver(service, observation(service, awaiting));
      const auto fragmented = observation(service, active);
      if (scenario == 2) deliver(service, fragmented.substr(0, 15), false);
      const auto before = service.backflush(true);
      assert(before.valid && before.ready && before.phase == MachineBackflushPhase::AWAITING);
      service.powerActive_.store(true);
      assert(!service.backflush().ready);
      service.powerActive_.store(false);
      service.tokenIssuedAtMs_.store(now - la_marzocco_timing::kAccessTokenRefreshAgeMs + 210000);
      assert(!service.backflush().ready);
      service.tokenIssuedAtMs_.store(now);
      MachineBackflushPermit permit;
      service.active_ = true;  // A parallel API read must survive the gesture.
      const auto stopsBeforeGesture = stops;
      assert(service.physicalStart(&permit) == MachinePhysicalStartDisposition::BACKFLUSH_CANDIDATE);
      service.serviceWebSocket();
      assert(stops == stopsBeforeGesture && service.websocketStatus().subscribed);
      assert(!service.abortRequested_.load() && service.websocketAdmitted());
      service.active_ = false;
      assert(permit.attempt && permit.extendable == (scenario != 1));
      if (scenario == 2) deliver(service, fragmented.substr(15), true, 0);
      else deliver(service, fragmented);
      auto batch = service.backflush(true);
      assert(batch.valid && batch.count == 1);
      assert((batch.changes[0].permit.attempt == permit.attempt) == (scenario != 2));
      if (scenario == 3) {
        deliver(service, observation(service, R"({"connected":false,"widgets":[{"code":"CMBackFlush","output":{"status":"Cleaning"}}]})"));
        deliver(service, observation(service, R"({"connected":true,"widgets":[]})"));
        batch = service.backflush(true);
        assert(!batch.valid && batch.permit.continuity != permit.continuity);
      } else if (scenario == 4) {
        now += 30000;
        deliver(service, observation(service, R"({"widgets":[]})"));
        assert(!service.backflush().valid);  // Traffic is not a validated pong.
        esp_websocket_event_data_t pong;
        pong.op_code = 0xA;
        service.websocketEvent(&service, nullptr, WEBSOCKET_EVENT_DATA, &pong);
        assert(!service.backflush().valid);  // No retained-data reauthorization.
      } else {
        deliver(service, observation(service, inactive));
        assert(service.backflush(true).phase == MachineBackflushPhase::INACTIVE);
      }
      service.finishBackflush(permit.attempt);
      service.stopWebSocket(true);
      delete service.work_;
    }
    outboundScaleConnected.store(false);
  }
  // Without the cloud nothing resolves cleaning: starts are refused for as
  // long as any program could run, then follow the ordinary caps. Local
  // activity, a live attempt and a reconnect still reporting the request
  // keep the refusal.
  static void backflushReleasedAfterLostLink() {
    const char *awaiting = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMBackFlush","output":{"status":"Requested"}}]})";
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    service.tokenAvailable_.store(true);
    service.tokenIssuedAtMs_.store(millis());
    service.serviceWebSocket();
    subscribe(service);
    deliver(service, observation(service, awaiting));
    service.shotActive_.store(true);
    (void)service.backflush(true);
    now += BACKFLUSH_MAX_CIRCUIT_CLOSED_MS;
    service.websocketStatus_.pongAtMs = millis();
    assert(service.backflush(true).busy());
    service.shotActive_.store(false);
    MachineBackflushPermit permit;
    service.staConnected_.store(false);
    (void)service.backflush(true);
    now += BACKFLUSH_MAX_CIRCUIT_CLOSED_MS - 1;
    assert(service.backflush(true).busy());
    assert(service.physicalStart(&permit) == MachinePhysicalStartDisposition::BLOCKED_CLEANING);
    ++now;
    assert(!service.backflush(true).busy());
    assert(service.physicalStart(&permit) == MachinePhysicalStartDisposition::NORMAL &&
           !permit.attempt);
    service.staConnected_.store(true);
    deliver(service, observation(service, awaiting));
    service.websocketStatus_.pongAtMs = millis();
    assert(service.backflush(true).busy());
    assert(service.physicalStart(&permit) == MachinePhysicalStartDisposition::BACKFLUSH_CANDIDATE);
    service.staConnected_.store(false);
    (void)service.backflush(true);
    now += BACKFLUSH_MAX_CIRCUIT_CLOSED_MS;
    assert(service.backflush(true).busy());
    service.finishBackflush(permit.attempt);
    assert(!service.backflush(true).busy());
    service.stopWebSocket(true);
    delete service.work_;
  }
  // A cleaning that still waits for the paddle after 30 min no longer holds
  // back a standby rule; scale and manual commands, a running cleaning and
  // paddle admission keep their checks.
  static void abandonedCleaningFreesStandbyRules() {
    const char *awaiting = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMBackFlush","output":{"status":"Requested"}}]})";
    const char *active = R"({"widgets":[{"code":"CMBackFlush","output":{"status":"Cleaning"}}]})";
    constexpr uint32_t limit = la_marzocco_timing::kCleaningAbandonedMs;
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    service.tokenAvailable_.store(true);
    service.tokenIssuedAtMs_.store(millis());
    service.serviceWebSocket();
    subscribe(service);
    LaMarzoccoRequest rule, scale;
    rule.type = scale.type = LaMarzoccoRequestType::SET_STANDBY;
    rule.origin = LaMarzoccoRequestOrigin::AUTO_IDLE;
    const auto poll = [&](uint32_t deltaMs) {
      now += deltaMs;
      service.websocketStatus_.pongAtMs = millis();
      const auto seen = service.backflush(true);
      assert(service.cleaningBlocksLocked(scale) == seen.busy());
      assert(service.cleaningBlocksLocked(rule) == (seen.busy() && !seen.abandoned));
      return seen;
    };
    deliver(service, observation(service, awaiting));
    assert(poll(0).busy() && !poll(limit - 1).abandoned);
    assert(poll(1).busy() && poll(0).abandoned);
    // A push still reporting the request leaves a rule's command alone.
    service.desiredPower_.present = true;
    service.desiredPower_.request = rule;
    service.powerActive_.store(true);
    service.abortRequested_.store(false);
    deliver(service, observation(service, awaiting));
    assert(service.desiredPower_.present && !service.abortRequested_.load());
    service.desiredPower_.request = scale;
    deliver(service, observation(service, awaiting));
    assert(!service.desiredPower_.present && service.abortRequested_.load());
    service.powerActive_.store(false);
    service.abortRequested_.store(false);
    // Losing the link and hearing the same request again is the same wait.
    service.staConnected_.store(false);
    (void)poll(1);
    service.staConnected_.store(true);
    deliver(service, observation(service, awaiting));
    assert(poll(0).busy() && poll(0).abandoned);
    // Using the paddle starts the wait again, and still admits the cleaning.
    MachineBackflushPermit permit;
    service.tokenIssuedAtMs_.store(millis());
    assert(service.physicalStart(&permit) == MachinePhysicalStartDisposition::BACKFLUSH_CANDIDATE);
    assert(!poll(0).abandoned && !poll(limit).abandoned);  // A live attempt.
    service.finishBackflush(permit.attempt);
    assert(poll(0).abandoned);
    // A running cleaning always holds the rules back.
    deliver(service, observation(service, active));
    assert(poll(limit).busy() && !poll(0).abandoned);
    service.stopWebSocket(true);
    delete service.work_;
  }
  // An unrecognized cleaning label or a removed cleaning widget is no
  // supervision either, even while connected: the same bound applies, a
  // recognized status resets it and a live attempt is never released.
  static void backflushReleasedOnUnrecognizedStatus() {
    const char *awaiting = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMBackFlush","output":{"status":"Requested"}}]})";
    const char *unknown = R"({"widgets":[{"code":"CMBackFlush","output":{"status":"Rinsing"}}]})";
    const char *removed = R"({"removedWidgets":["CMBackFlush"]})";
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    service.tokenAvailable_.store(true);
    service.tokenIssuedAtMs_.store(millis());
    service.serviceWebSocket();
    subscribe(service);
    const auto poll = [&](uint32_t elapsedMs) {
      now += elapsedMs;
      service.websocketStatus_.pongAtMs = millis();  // The link stays live.
      return service.backflush(true);
    };
    MachineBackflushPermit permit;
    for (const char *unsupervised : {unknown, removed}) {
      deliver(service, observation(service, awaiting));
      deliver(service, observation(service, unsupervised));
      assert(poll(0).busy() && poll(BACKFLUSH_MAX_CIRCUIT_CLOSED_MS - 1).busy());
      assert(service.physicalStart(&permit) == MachinePhysicalStartDisposition::BLOCKED_CLEANING);
      assert(!poll(1).busy());
      assert(service.physicalStart(&permit) == MachinePhysicalStartDisposition::NORMAL &&
             !permit.attempt);
    }
    deliver(service, observation(service, awaiting));
    deliver(service, observation(service, unknown));
    (void)poll(0);
    (void)poll(BACKFLUSH_MAX_CIRCUIT_CLOSED_MS - 1);
    deliver(service, observation(service, awaiting));
    assert(poll(1).busy() && poll(BACKFLUSH_MAX_CIRCUIT_CLOSED_MS).busy());
    assert(service.physicalStart(&permit) == MachinePhysicalStartDisposition::BACKFLUSH_CANDIDATE);
    deliver(service, observation(service, unknown));
    assert(poll(0).busy() && poll(BACKFLUSH_MAX_CIRCUIT_CLOSED_MS).busy());
    service.finishBackflush(permit.attempt);
    assert(!poll(0).busy());
    service.stopWebSocket(true);
    delete service.work_;
  }
  static void backflushIdlePoll() {
    const char *standby = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"StandBy"}}]})";
    const char *requested = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMBackFlush","output":{"status":"Requested"}}]})";
    const char *inactive = R"({"widgets":[{"code":"CMBackFlush","output":{"status":"Off"}}]})";
    static unsigned locks;
    TaskMutex::hostObserver = [](const TaskMutex *, bool acquired) { locks += acquired; };
    const auto poll = [](OpenBrewByWeightLaMarzoccoService &service, bool locking) {
      const unsigned before = locks;
      const auto result = service.backflush(true);
      assert((locks != before) == locking);
      const auto reference = service.backflush();  // Locked read; never caches.
      assert(result.valid == reference.valid && result.phase == reference.phase &&
             result.sequence == reference.sequence && result.ready == reference.ready &&
             result.unresolved == reference.unresolved && result.consumed == reference.consumed &&
             result.permit.continuity == reference.permit.continuity &&
             result.permit.attempt == reference.permit.attempt);
      return result;
    };
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    service.tokenAvailable_.store(true);
    service.tokenIssuedAtMs_.store(millis());
    service.serviceWebSocket();
    subscribe(service);
    poll(service, true);  // First poll always reads under the lock.
    // The stub clock advances 1 ms per micros() call, so a locked poll owns
    // the mutex for a measurable hold; the shortcut records none.
    assert(laMarzoccoBackflushHoldStat().lastUs.load() > 0);
    assert(laMarzoccoBackflushHoldStat().maxUs.load() >= laMarzoccoBackflushHoldStat().lastUs.load());
    poll(service, false);
    (void)service.backflush(true);  // The shortcut alone records no hold.
    assert(laMarzoccoBackflushHoldStat().lastUs.load() == 0);
    deliver(service, observation(service, requested));
    assert(poll(service, true).count == 1);  // Consumed exactly once.
    assert(poll(service, true).count == 0);  // Valid state keeps qualifying.
    deliver(service, observation(service, standby));
    assert(poll(service, true).unresolved);  // Busy never takes the shortcut.
    poll(service, true);
    deliver(service, observation(service, inactive));
    poll(service, true);
    deliver(service, observation(service, standby));
    assert(!poll(service, true).valid);
    poll(service, false);
    poll(service, false);
    {
      TaskLockGuard lock(service.mux_);
      service.backflush_.finish(0);  // Any mutation re-arms the locked read.
    }
    poll(service, true);
    poll(service, false);
    // A StandBy dashboard that still carries the cleaning widget keeps the
    // handoff valid; the shortcut engages on power OFF regardless, and the
    // INACTIVE provenance survives for the next request after power ON.
    const char *standbyOff = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"StandBy"}},{"code":"CMBackFlush","output":{"status":"Off"}}]})";
    const char *brewing = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}}]})";
    deliver(service, observation(service, standbyOff));
    assert(poll(service, true).count == 1);
    assert(poll(service, true).valid);  // Idle read settles valid while OFF.
    poll(service, false);
    deliver(service, observation(service, brewing));
    poll(service, true);  // Power ON re-arms without a handoff mutation.
    poll(service, true);  // Valid while ON never shortcuts.
    deliver(service, observation(service, requested));
    const auto armed = poll(service, true);
    assert(armed.count == 1 && armed.permit.extendable);
    TaskMutex::hostObserver = nullptr;
    service.stopWebSocket(true);
    delete service.work_;
  }
  static void concurrentStatusLifecycle() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    service.published_.connectionFreshness = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    std::atomic<bool> done{false};
    std::atomic<unsigned> samples{0};
    std::thread reader([&] {
      while (!done.load()) {
        (void)service.backflush_.ingressAttempt();
        const auto state = service.currentStatus();
        assert(state.powerState != LaMarzoccoPowerState::OFF);
        // The control task's non-blocking poll races the same lifecycle
        // churn; its single-reader cache must never tear into a phantom OFF.
        const auto polled = service.statusPoll();
        assert(polled.powerState != LaMarzoccoPowerState::OFF);
        (void)service.websocketStatus();
        ++samples;
      }
    });
    while (!samples.load()) std::this_thread::yield();
    for (unsigned cycle = 0; cycle < 100; ++cycle) {
      {
        TaskLockGuard lock(service.mux_);
        const auto permit = service.backflush_.start();
        service.backflush_.finish(permit.attempt);
      }
      service.serviceWebSocket();
      subscribe(service);
      deliver(service, observation(service, R"({"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}}]})"));
      service.stopWebSocket(true);
    }
    done.store(true);
    reader.join();
    delete service.work_;
  }
  static void backflushWaitAttribution() {
    now = 20000;  // The rate-limit window measures from a zero-initialized latch.
    muxWaitEvents = 0;
    disconnectLog.clear();
    lastMuxWaitDetail.clear();
    OpenBrewByWeightLaMarzoccoService service;
    // With the stub clock each micros() call is 1 ms, so an uncontended
    // acquisition waits ~1 ms and stays below the 2 ms report bar.
    service.backflush(false);
    assert(muxWaitEvents == 0);
    assert(disconnectLog.empty());
    uint32_t latch = 0;
    // Just below the 2 ms threshold: not due.
    assert(!OpenBrewByWeightLaMarzoccoService::muxWaitAnomalyDue(1999, latch, now));
    assert(muxWaitEvents == 0);
    // At and past the threshold the report names the gathered holder and
    // carries the wait as the ring event's first argument; the audit excerpt
    // keeps the holder for the detail view.
    assert(OpenBrewByWeightLaMarzoccoService::muxWaitAnomalyDue(31000, latch, now));
    OpenBrewByWeightLaMarzoccoService::reportMuxWaitAnomaly(31000, "host", 0);
    assert(muxWaitEvents == 1);
    assert(lastMuxWaitArgs[0] == 31000 && lastMuxWaitArgs[1] == 0);
    assert(lastMuxWaitDetail == "holder=host");
    assert(disconnectLog.find("La Marzocco mux wait=31000 us") != std::string::npos);
    assert(disconnectLog.find("holder=host") != std::string::npos);
    // Rate limit: a second anomaly inside the 10 s window stays due-false...
    now += 100;
    assert(!OpenBrewByWeightLaMarzoccoService::muxWaitAnomalyDue(31000, latch, now));
    assert(muxWaitEvents == 1);
    // ...and clears once the window has passed. The re-fire waits exactly at
    // the threshold, probing the boundary after the 1999 probe below it.
    now += 10000;
    assert(OpenBrewByWeightLaMarzoccoService::muxWaitAnomalyDue(2000, latch, now));
    OpenBrewByWeightLaMarzoccoService::reportMuxWaitAnomaly(2000, "host", 0);
    assert(muxWaitEvents == 2);
    assert(lastMuxWaitArgs[0] == 2000);
  }
  // API mode has no socket owner to hold on a loss: an exhausted cycle holds
  // the last reading itself, for kStaleRetentionMs, and a paddle press from
  // the expired unknown is a normal shot that counts as evidence of ON.
  static void apiFailureHoldsLastReading() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    service.published_.powerState = LaMarzoccoPowerState::ON;
    service.published_.quality = LaMarzoccoObservationQuality::CURRENT;
    service.published_.sampleAtMs = now;
    LaMarzoccoStatus failed = service.published_;
    service.fail(failed, LaMarzoccoError::TRANSPORT);  // WebSocket mode: the socket owner holds.
    assert(!retained(service.powerState_) &&
           service.currentStatus().assumedPower == LaMarzoccoAssumedPower::ON);
    service.config_.connectionType = static_cast<uint8_t>(LaMarzoccoConnectionType::API);
    service.fail(failed, LaMarzoccoError::TRANSPORT);
    assert(retained(service.powerState_));
    auto status = service.currentStatus();
    assert(status.assumedPower == LaMarzoccoAssumedPower::ON_STALE &&
           status.powerState == LaMarzoccoPowerState::ON &&
           status.quality == LaMarzoccoObservationQuality::STALE &&
           status.error == LaMarzoccoError::TRANSPORT && status.phase == LaMarzoccoPhase::FAILED);
    now += la_marzocco_timing::kStaleRetentionMs;
    status = service.currentStatus();
    assert(status.assumedPower == LaMarzoccoAssumedPower::UNKNOWN && status.effectiveOn);
    assert(service.physicalStart(nullptr) == MachinePhysicalStartDisposition::NORMAL);
    assert(service.currentStatus().assumedPower == LaMarzoccoAssumedPower::ON_STALE);
  }
  // The companion's refusal of the account and each state it forwards can end a
  // command's wait, so they wake the worker like a socket event; nothing else
  // would before that wait's 10 s deadline.
  static void companionNewsWakesWorker() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    direct(service);
    link(service);
    route(service);
    service.task_ = &service;
    workerWakes = 0;
    assert(frame(service, LaMarzoccoCompanionStateKind::PUSH, kStandby));
    assert(workerWakes == 1);
    assert(!frame(service, LaMarzoccoCompanionStateKind::PUSH, "{}") && workerWakes == 1);
    // A command waiting for its answer ends with the route, not at its deadline.
    service.ensureWorkBuffer();
    notifyHook = [&] {
      if (!service.companionOutbox().commandId) return;
      notifyHook = nullptr;
      service.companionCredentials(service.companionOutbox().credentialsGeneration, false);
      assert(workerWakes == 2);
    };
    assert(!service.companionCommand(LaMarzoccoCompanionCommandOp::STEAM, 1) && !notifyHook);
    assert(service.companionRouteStatus().route == LaMarzoccoCompanionRoute::DIRECT);
    finish(service);
  }
  // A paddle press may cancel a command or ask for a reading: the worker hears
  // of it at once, also when the press could not take the lock.
  static void physicalStartWakesWorker() {
    OpenBrewByWeightLaMarzoccoService service;
    service.task_ = &service;
    workerWakes = 0;
    (void)service.physicalStart(nullptr);
    assert(workerWakes == 1);
    service.lastPollSnapshot_.valid = true;
    service.lastPollSnapshot_.phase = MachineBackflushPhase::ACTIVE;
    assert(service.lastPollSnapshot_.busy());
    service.powerActive_.store(true);
    std::atomic<bool> held{false}, release{false};
    std::thread holder([&] {
      TaskLockGuard lock(service.mux_);
      held.store(true);
      while (!release.load()) std::this_thread::yield();
    });
    while (!held.load()) std::this_thread::yield();
    assert(service.physicalStart(nullptr) == MachinePhysicalStartDisposition::BLOCKED_CLEANING);
    assert(workerWakes == 2 && service.abortRequested_.load());
    release.store(true);
    holder.join();
  }
  static void statusPollCache() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    service.published_.connectionFreshness = true;
    service.published_.sampleAtMs = now;
    service.published_.powerState = LaMarzoccoPowerState::OFF;
    service.published_.effectiveOn = false;
    service.staConnected_.store(true);
    // Before any successful poll the cache counts as unknown — effectiveOn,
    // Disabled quality — and this late on the stub clock it is already stale.
    assert(service.statusPollStale());
    const auto &boot = service.statusCache_;
    assert(boot.effectiveOn &&
           boot.quality == LaMarzoccoObservationQuality::Disabled);
    // Uncontended, the poll serves exactly the locked status() resolution;
    // the trivially copyable snapshot must match field for field, so a
    // never-refreshed cache cannot pass as a fresh poll.
    const auto fresh = service.statusPoll();
    const auto reference = service.currentStatus();
    assert(fresh.powerState == LaMarzoccoPowerState::OFF && !fresh.effectiveOn);
    assert(std::memcmp(&fresh, &reference, kStatusBytes) == 0);
    assert(!service.statusPollStale());
    // The loop's later readers reuse that poll without taking the lock again.
    static unsigned locks;
    locks = 0;
    TaskMutex::hostObserver = [](const TaskMutex *, bool acquired) { locks += acquired; };
    (void)service.statusPoll();
    assert(locks == 1);
    assert(std::memcmp(&service.polledStatus(), &fresh, kStatusBytes) == 0 && locks == 1);
    TaskMutex::hostObserver = nullptr;
    // A mutex held by another task serves the previous cache — never torn,
    // never the publication that task made under the lock — and misses age it.
    std::atomic<bool> held{false}, release{false};
    std::thread holder([&] {
      TaskLockGuard lock(service.mux_);
      service.published_.powerState = LaMarzoccoPowerState::ON;
      service.published_.effectiveOn = true;
      held.store(true);
      while (!release.load()) std::this_thread::yield();
    });
    while (!held.load()) std::this_thread::yield();
    const auto served = service.statusPoll();
    assert(served.powerState == LaMarzoccoPowerState::OFF && !served.effectiveOn);
    assert(std::memcmp(&served, &fresh, kStatusBytes) == 0);
    now += 249;
    assert(!service.statusPollStale());
    ++now;
    assert(service.statusPollStale());
    // Staleness is a gate, not a payload change: a poll deep inside the
    // stale window still serves the same snapshot unchanged.
    const auto stillServed = service.statusPoll();
    assert(std::memcmp(&stillServed, &fresh, kStatusBytes) == 0);
    release.store(true);
    holder.join();
    const auto refreshed = service.statusPoll();
    assert(refreshed.powerState == LaMarzoccoPowerState::ON &&
           refreshed.effectiveOn);
    assert(!service.statusPollStale());
    // The age subtraction is unsigned-wraparound-safe: a cache stamped just
    // before the ~49.7-day millis() rollover ages across the seam.
    now = UINT32_MAX - 100ULL;
    const auto wrapped = service.statusPoll();
    assert(wrapped.powerState == LaMarzoccoPowerState::ON && wrapped.effectiveOn);
    assert(!service.statusPollStale());
    now = 148;  // stamp + 249 across the wrap: one ms short of the bound.
    assert(!service.statusPollStale());
    ++now;
    assert(service.statusPollStale());
  }
  // Forces a deterministic >=2 ms acquisition wait (each micros() call is
  // 1 ms on the stub clock) on the next armed acquire, while keeping the
  // lock depth the mux-wait assertions read at event time.
  static void armMuxWaitBurn(int calls) {
    muxBurnMicrosCalls = calls;
    TaskMutex::hostObserver = [](const TaskMutex *, bool acquired) {
      muxObserverDepth += acquired ? 1 : -1;
      if (acquired && muxBurnMicrosCalls > 0) {
        while (muxBurnMicrosCalls-- > 0) (void)micros();
      }
    };
  }
  static void backflushForcedMissDuringEpisode() {
    const char *inactive = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMBackFlush","output":{"status":"Off"}}]})";
    const char *awaiting = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMBackFlush","output":{"status":"Requested"}}]})";
    const char *active = R"({"widgets":[{"code":"CMBackFlush","output":{"status":"Cleaning"}}]})";
    muxWaitEvents = 0;
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    service.tokenAvailable_.store(true);
    service.tokenIssuedAtMs_.store(millis());
    service.serviceWebSocket();
    subscribe(service);
    deliver(service, observation(service, inactive));
    deliver(service, observation(service, awaiting));
    (void)service.backflush(true);  // Consume the AWAITING edge under the lock.
    MachineBackflushPermit permit;
    service.active_ = true;
    assert(service.physicalStart(&permit) == MachinePhysicalStartDisposition::BACKFLUSH_CANDIDATE);
    service.active_ = false;
    deliver(service, observation(service, active));
    const auto batch = service.backflush(true);
    assert(batch.valid && batch.count == 1 && batch.busy());
    // A mutex held by another task serves the last locked snapshot with no
    // new edges; repeated misses are stable and never re-serve drained ones.
    std::atomic<bool> held{false}, release{false};
    std::thread holder([&] {
      TaskLockGuard lock(service.mux_);
      held.store(true);
      while (!release.load()) std::this_thread::yield();
    });
    while (!held.load()) std::this_thread::yield();
    const auto first = service.backflush(true);
    const auto second = service.backflush(true);
    release.store(true);
    holder.join();
    assert(first.valid && first.count == 0 && first.busy() == batch.busy());
    assert(first.busy() && first.phase == batch.phase &&
           first.permit.continuity == batch.permit.continuity &&
           first.permit.episode == batch.permit.episode &&
           first.permit.attempt == batch.permit.attempt &&
           first.permit.sequence == batch.permit.sequence);
    assert(second.valid && second.count == 0 && second.busy() == first.busy());
    assert(second.permit.continuity == first.permit.continuity &&
           second.permit.episode == first.permit.episode &&
           second.permit.attempt == first.permit.attempt &&
           second.permit.sequence == first.permit.sequence &&
           second.phase == first.phase);
    assert(muxWaitEvents == 0);  // The detector no longer lives in backflush().
    service.stopWebSocket(true);
    delete service.work_;
  }
  static void backflushForcedMissAfterConsume() {
    const char *awaiting = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMBackFlush","output":{"status":"Requested"}}]})";
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    service.tokenAvailable_.store(true);
    service.tokenIssuedAtMs_.store(millis());
    service.serviceWebSocket();
    subscribe(service);
    deliver(service, observation(service, awaiting));
    const auto batch = service.backflush(true);  // Drains the AWAITING edge.
    assert(batch.valid && batch.count == 1);
    // The holder publishes the next edge under the lock, as the cloud
    // callback would; the miss must not observe or re-serve it.
    std::atomic<bool> held{false}, release{false};
    std::thread holder([&] {
      TaskLockGuard lock(service.mux_);
      service.backflush_.observe(MachineBackflushPhase::ACTIVE, 0);
      held.store(true);
      while (!release.load()) std::this_thread::yield();
    });
    while (!held.load()) std::this_thread::yield();
    const auto missed = service.backflush(true);
    assert(missed.count == 0 && missed.sequence == batch.sequence);
    release.store(true);
    holder.join();
    // After release the accumulated edge arrives exactly once, sequenced.
    const auto next = service.backflush(true);
    assert(next.valid && next.count == 1);
    assert(next.changes[0].sequence == batch.sequence + 1);
    assert(service.backflush(true).count == 0);
    service.stopWebSocket(true);
    delete service.work_;
  }
  static void backflushMissNeverServesIdleSnapshot() {
    const char *standbyOff = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"StandBy"}},{"code":"CMBackFlush","output":{"status":"Off"}}]})";
    const char *brewing = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}}]})";
    const char *awaiting = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMBackFlush","output":{"status":"Requested"}}]})";
    const char *active = R"({"widgets":[{"code":"CMBackFlush","output":{"status":"Cleaning"}}]})";
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    service.tokenAvailable_.store(true);
    service.tokenIssuedAtMs_.store(millis());
    service.serviceWebSocket();
    subscribe(service);
    deliver(service, observation(service, standbyOff));
    const auto drained = service.backflush(true);  // Drains the INACTIVE edge.
    assert(drained.valid && drained.phase == MachineBackflushPhase::INACTIVE &&
           drained.count == 1);
    const auto idle = service.backflush(true);  // Settles the idle handoff.
    assert(idle.valid && idle.phase == MachineBackflushPhase::INACTIVE);
    deliver(service, observation(service, brewing));
    deliver(service, observation(service, awaiting));
    (void)service.backflush(true);
    MachineBackflushPermit permit;
    service.active_ = true;
    assert(service.physicalStart(&permit) == MachinePhysicalStartDisposition::BACKFLUSH_CANDIDATE);
    service.active_ = false;
    deliver(service, observation(service, active));
    const auto batch = service.backflush(true);
    assert(batch.valid && batch.busy());
    std::atomic<bool> held{false}, release{false};
    std::thread holder([&] {
      TaskLockGuard lock(service.mux_);
      held.store(true);
      while (!release.load()) std::this_thread::yield();
    });
    while (!held.load()) std::this_thread::yield();
    const auto missed = service.backflush(true);
    release.store(true);
    holder.join();
    // Mid-episode the miss is the live snapshot, never the stale idle one.
    assert(service.idleBackflush_.phase == MachineBackflushPhase::INACTIVE);
    assert(missed.valid && missed.phase != MachineBackflushPhase::INACTIVE);
    assert(missed.phase == batch.phase && missed.count == 0);
    service.stopWebSocket(true);
    delete service.work_;
  }
  static void backflushMissSurvivesLongHold() {
    const char *awaiting = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMBackFlush","output":{"status":"Requested"}}]})";
    const char *active = R"({"widgets":[{"code":"CMBackFlush","output":{"status":"Cleaning"}}]})";
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    service.tokenAvailable_.store(true);
    service.tokenIssuedAtMs_.store(millis());
    service.serviceWebSocket();
    subscribe(service);
    deliver(service, observation(service, awaiting));
    (void)service.backflush(true);
    MachineBackflushPermit permit;
    service.active_ = true;
    assert(service.physicalStart(&permit) == MachinePhysicalStartDisposition::BACKFLUSH_CANDIDATE);
    service.active_ = false;
    deliver(service, observation(service, active));
    const auto batch = service.backflush(true);
    assert(batch.valid && batch.busy());
    std::atomic<bool> held{false}, release{false};
    std::thread holder([&] {
      TaskLockGuard lock(service.mux_);
      held.store(true);
      while (!release.load()) std::this_thread::yield();
    });
    while (!held.load()) std::this_thread::yield();
    const auto beforeAging = service.backflush(true);
    now += 60000;  // Far past every freshness window a locked poll would
                   // qualify against; the miss path never qualifies.
    const auto afterAging = service.backflush(true);
    release.store(true);
    holder.join();
    assert(afterAging.valid && afterAging.count == 0);
    assert(std::memcmp(&beforeAging, &afterAging, sizeof(afterAging)) == 0);
    // The first uncontended poll after release does qualify and invalidates.
    assert(!service.backflush(true).valid);
    service.stopWebSocket(true);
    delete service.work_;
  }
  static void backflushDetectorSilentAfterConversion() {
    muxWaitEvents = 0;
    disconnectLog.clear();
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    service.tokenAvailable_.store(true);
    service.tokenIssuedAtMs_.store(millis());
    service.serviceWebSocket();
    subscribe(service);
    (void)service.backflush();
    (void)service.backflush(true);
    std::atomic<bool> held{false}, release{false};
    std::thread holder([&] {
      TaskLockGuard lock(service.mux_);
      held.store(true);
      while (!release.load()) std::this_thread::yield();
    });
    while (!held.load()) std::this_thread::yield();
    (void)service.backflush();
    (void)service.backflush(true);
    release.store(true);
    holder.join();
    assert(muxWaitEvents == 0);
    assert(disconnectLog.empty());
    service.stopWebSocket(true);
    delete service.work_;
  }
  static void queueMuxWaitDetectorFires() {
    now = 20000;  // Past the zero-initialized latch's rate-limit window.
    muxWaitEvents = 0;
    disconnectLog.clear();
    lastMuxWaitDetail.clear();
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.config_.options |= LA_MARZOCCO_SHUTDOWN_WITH_SCALE;
    service.task_ = reinterpret_cast<TaskHandle_t>(1);
    LaMarzoccoRequest request;
    request.type = LaMarzoccoRequestType::SET_STANDBY;
    // Uncontended (~1 ms on the stub clock): accepted, no report.
    armMuxWaitBurn(0);
    assert(service.queue(request));
    assert(muxWaitEvents == 0 && disconnectLog.empty());
    // One burned micros() call lands the wait exactly at the 2 ms bar.
    armMuxWaitBurn(1);
    assert(service.queue(request));
    assert(muxWaitEvents == 1);
    assert(lastMuxWaitArgs[0] == 2000 && lastMuxWaitArgs[1] == 0);
    assert(lastMuxWaitDetail == "holder=host");
    assert(disconnectLog.find("La Marzocco mux wait=2000 us") != std::string::npos);
    assert(disconnectLog.find("holder=host") != std::string::npos);
    // Rate limit: a second forced wait inside the 10 s window stays silent.
    armMuxWaitBurn(1);
    assert(service.queue(request));
    assert(muxWaitEvents == 1);
    // ...and fires again once the window has passed.
    now += 10000;
    armMuxWaitBurn(1);
    assert(service.queue(request));
    assert(muxWaitEvents == 2 && lastMuxWaitArgs[0] == 2000);
    TaskMutex::hostObserver = nullptr;
  }
  template <typename Body>
  static void withMuxHeld(OpenBrewByWeightLaMarzoccoService &service, Body body) {
    std::atomic<bool> held{false}, release{false};
    std::thread holder([&] {
      service.mux_.lock();
      held.store(true);
      while (!release.load()) std::this_thread::yield();
      service.mux_.unlock();
    });
    while (!held.load()) std::this_thread::yield();
    body();
    release.store(true);
    holder.join();
  }
  static void loopEntryPointsNeverWaitOnMux() {
    const char *awaiting = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMBackFlush","output":{"status":"Requested"}}]})";
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.config_.options |= LA_MARZOCCO_APPLY_MACHINE_SETTINGS;
    service.staConnected_.store(true);
    service.tokenAvailable_.store(true);
    service.tokenIssuedAtMs_.store(millis());
    service.serviceWebSocket();
    subscribe(service);
    deliver(service, observation(service, awaiting));
    assert(service.backflush(true).busy());
    service.task_ = reinterpret_cast<TaskHandle_t>(1);
    LaMarzoccoRequest request;
    request.type = LaMarzoccoRequestType::APPLY_MACHINE_SETTINGS;
    request.presetId = 1;
    request.targetDeciC = LA_MARZOCCO_BREW_TARGET_MIN_DECI_C;
    withMuxHeld(service, [&] {
      // A busy cleaning episode refuses the contended edge with no permit,
      // still fencing in-flight bytes like a locked evaluation.
      const uint32_t ingress = service.backflush_.ingressAttempt();
      MachineBackflushPermit permit;
      permit.attempt = 7;
      assert(service.physicalStart(&permit) ==
             MachinePhysicalStartDisposition::BLOCKED_CLEANING);
      assert(permit.attempt == 0 && service.backflush_.ingressAttempt() != ingress);
      service.post(request);
      service.finishBackflush(5);
      // A permit-less release (after a refused edge) only fences and must
      // not displace the pending release.
      const uint32_t fenced = service.backflush_.ingressAttempt();
      service.finishBackflush(0);
      assert(service.backflush_.ingressAttempt() != fenced);
      assert(service.postedTemperaturePresent_ && service.postedFinishAttempt_ == 5);
      assert(!service.desiredTemperature_.present);
      // Contended polls serve the last resolution and keep the deferral.
      assert(service.backflush(true).busy() && service.postedPending());
    });
    // The next uncontended poll applies the deferred mutations first.
    (void)service.backflush(true);
    assert(!service.postedPending() && service.desiredTemperature_.present);
    service.stopWebSocket(true);
    delete service.work_;

    // Without a busy episode a contended edge is a normal start.
    OpenBrewByWeightLaMarzoccoService idle;
    withMuxHeld(idle, [&] {
      MachineBackflushPermit permit;
      assert(idle.physicalStart(&permit) == MachinePhysicalStartDisposition::NORMAL);
      assert(permit.attempt == 0);
    });
  }
  static void muxWaitReportEmittedAfterUnlock() {
    now = 50000;  // Clears the queue latch's rate-limit window.
    muxWaitEvents = 0;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    service.config_.options |= LA_MARZOCCO_SHUTDOWN_WITH_SCALE;
    service.task_ = reinterpret_cast<TaskHandle_t>(1);
    LaMarzoccoRequest request;
    request.type = LaMarzoccoRequestType::SET_STANDBY;
    armMuxWaitBurn(1);
    assert(service.queue(request));
    assert(muxWaitEvents == 1 && muxWaitDepthAtEvent == 0);
    TaskMutex::hostObserver = nullptr;
  }
  static void backflushConsumeFastPathUnchanged() {
    const char *standbyOff = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"StandBy"}},{"code":"CMBackFlush","output":{"status":"Off"}}]})";
    static unsigned locks;
    TaskMutex::hostObserver = [](const TaskMutex *, bool acquired) { locks += acquired; };
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    service.tokenAvailable_.store(true);
    service.tokenIssuedAtMs_.store(millis());
    service.serviceWebSocket();
    subscribe(service);
    deliver(service, observation(service, standbyOff));
    assert(service.backflush(true).count == 1);  // Drain the INACTIVE edge.
    const auto settled = service.backflush(true);  // Latches the idle handoff.
    assert(settled.valid && settled.phase == MachineBackflushPhase::INACTIVE &&
           settled.count == 0);
    {
      // Even with mux_ held the shortcut neither locks nor waits.
      TaskLockGuard lock(service.mux_);
      const unsigned before = locks;
      const auto served = service.backflush(true);
      assert(locks == before);
      assert(std::memcmp(&served, &service.idleBackflush_, sizeof(served)) == 0);
      assert(served.valid && served.phase == MachineBackflushPhase::INACTIVE);
    }
    TaskMutex::hostObserver = nullptr;
    service.stopWebSocket(true);
    delete service.work_;
  }
  static void backflushMissAfterAdmission() {
    const char *inactive = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMBackFlush","output":{"status":"Off"}}]})";
    const char *awaiting = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMBackFlush","output":{"status":"Requested"}}]})";
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    service.config_.accountConfigured = true;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.staConnected_.store(true);
    service.tokenAvailable_.store(true);
    service.tokenIssuedAtMs_.store(millis());
    service.serviceWebSocket();
    subscribe(service);
    deliver(service, observation(service, inactive));
    deliver(service, observation(service, awaiting));
    (void)service.backflush(true);  // The cached poll still shows attempt 0.
    assert(service.lastPollSnapshot_.valid &&
           service.lastPollSnapshot_.permit.attempt == 0);
    MachineBackflushPermit permit;
    service.active_ = true;
    assert(service.physicalStart(&permit) == MachinePhysicalStartDisposition::BACKFLUSH_CANDIDATE);
    service.active_ = false;
    assert(permit.attempt != 0);
    // The admission-following poll (WakeGesture calls it consume=false) may
    // miss; without the admission-time cache write that miss would fail
    // backflushProvenanceCurrent and the next supervision tick would abort
    // with supervision_lost.
    std::atomic<bool> held{false}, release{false};
    std::thread holder([&] {
      TaskLockGuard lock(service.mux_);
      held.store(true);
      while (!release.load()) std::this_thread::yield();
    });
    while (!held.load()) std::this_thread::yield();
    const auto missed = service.backflush();
    release.store(true);
    holder.join();
    assert(missed.valid && missed.count == 0);
    assert(missed.phase == MachineBackflushPhase::AWAITING);
    assert(missed.permit.continuity == permit.continuity &&
           missed.permit.episode == permit.episode &&
           missed.permit.attempt == permit.attempt &&
           missed.permit.sequence == permit.sequence);
    service.stopWebSocket(true);
    delete service.work_;
  }
  // --- Companion route (docs/COMPANION_LINK.md) ---
  static constexpr const char *kBrewing93 = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMCoffeeBoiler","output":{"status":"Ready","targetTemperature":93.0,"targetTemperatureMin":80,"targetTemperatureMax":100}},{"code":"CMBackFlush","output":{"status":"Requested"}}]})";
  static constexpr const char *kStandby = R"({"widgets":[{"code":"CMMachineStatus","output":{"mode":"StandBy"}}]})";
  static constexpr const char *kBrewing = R"({"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}}]})";
  static constexpr const char *kAwaiting = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMBackFlush","output":{"status":"Requested"}}]})";
  static constexpr const char *kCleaningOff = R"({"widgets":[{"code":"CMBackFlush","output":{"status":"Off"}}]})";
  static bool frame(OpenBrewByWeightLaMarzoccoService &service, LaMarzoccoCompanionStateKind kind,
                    const char *body, uint32_t afterCommand = 0, uint32_t epoch = 7) {
    cJSON *root = cJSON_Parse(body);
    const bool ok =
        service.companionState(kind, {epoch, afterCommand}, root, service.companionIngress());
    cJSON_Delete(root);
    return ok;
  }
  static void direct(OpenBrewByWeightLaMarzoccoService &service) {
    service.config_.accountConfigured = true;
    service.config_.options |= LA_MARZOCCO_APPLY_MACHINE_SETTINGS | LA_MARZOCCO_POWER_ON_WITH_SCALE |
        LA_MARZOCCO_SHUTDOWN_WITH_SCALE;
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.published_.connectionFreshness = true;
    service.staConnected_.store(true);
    service.tokenAvailable_.store(true);
    service.tokenIssuedAtMs_.store(millis());
    service.serviceWebSocket();
    subscribe(service);
  }
  static void link(OpenBrewByWeightLaMarzoccoService &service) {
    service.companion_.outbox.credentialsGeneration = 1;  // publishConfig's first account.
    service.companionLink(true, true);
    service.companionCredentials(1, true);
    service.companionUpstream({true, 7, 3000});
    service.companionPing(true);
  }
  static void route(OpenBrewByWeightLaMarzoccoService &service, const char *full = kBrewing93) {
    const auto sequence = service.companionOutbox().routeSequence;
    assert(service.serviceCompanion());  // Pending: the owner skips the socket.
    assert(service.companionRouteStatus().route == LaMarzoccoCompanionRoute::PENDING);
    assert(service.companionOutbox().routeCompanion &&
           service.companionOutbox().routeSequence == sequence + 1);
    assert(frame(service, LaMarzoccoCompanionStateKind::FULL, full));
    assert(service.companionRouteStatus().route == LaMarzoccoCompanionRoute::COMPANION);
    // Make before break: the socket is obsolete before its owner stops it.
    assert(!service.websocket_ || service.websocket_->stamp.epoch != service.observationFence_.epoch);
    assert(service.serviceCompanion());
    assert(!service.websocket_ && !service.work_);
  }
  static void finish(OpenBrewByWeightLaMarzoccoService &service) {
    service.stopWebSocket(true);
    delete service.work_;
    service.work_ = nullptr;
  }
  static void companionFullFrameAndCleaning() {
    TaskMutex::hostObserver = [](const TaskMutex *, bool acquired) { locked = acquired; };
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    direct(service);
    link(service);
    const auto reads = dashboardReads, sessions = sessionCalls, inits = initCalls;
    const auto stopsBefore = stops;
    route(service);
    assert(stops == stopsBefore + 1 && service.companionRouteStatus().switches == 1);
    // The full frame is a new subscription plus its initial read.
    const auto status = service.currentStatus();
    assert(status.powerState == LaMarzoccoPowerState::ON && status.targetDeciC == 930);
    assert(status.quality == LaMarzoccoObservationQuality::CURRENT);
    assert(status.powerSource == LaMarzoccoObservationSource::HTTP_INITIAL);
    assert(service.websocketStatus().subscribed && service.websocketStatus().machineConnected);
    assert(!service.snapshotPending_ && traceSubscribed);
    // Cleaning comes only from pushes: never from full or read frames.
    assert(service.websocketStatus().cleaning == LaMarzoccoCleaningState::UNKNOWN);
    assert(!service.backflush().valid);
    assert(frame(service, LaMarzoccoCompanionStateKind::READ, kAwaiting));
    assert(service.websocketStatus().cleaning == LaMarzoccoCleaningState::UNKNOWN);
    assert(!service.backflush().valid);
    assert(frame(service, LaMarzoccoCompanionStateKind::PUSH, kAwaiting));
    assert(service.websocketStatus().cleaning == LaMarzoccoCleaningState::REQUESTED);
    const auto backflush = service.backflush();
    assert(backflush.valid && backflush.phase == MachineBackflushPhase::AWAITING && backflush.ready);
    // Readiness needs >210 s of the companion's token and an `up` ping < 30 s.
    service.companionUpstream({true, 7, 200});
    assert(!service.backflush().ready);
    service.companionUpstream({true, 7, 3000});
    assert(service.backflush().ready);
    now += 30000;
    assert(!service.backflush().valid);
    // Another epoch or a malformed frame never feeds the fence. A rejected
    // push fails the feed (the link closes); a rejected read or full frame is
    // ignored, as a failed direct read is.
    const auto sample = service.published_.sampleAtMs;
    assert(frame(service, LaMarzoccoCompanionStateKind::PUSH, kStandby, 0, 8));
    assert(!frame(service, LaMarzoccoCompanionStateKind::PUSH, R"({"widgets":7})"));
    assert(frame(service, LaMarzoccoCompanionStateKind::READ, R"({"connected":true})"));
    assert(frame(service, LaMarzoccoCompanionStateKind::FULL, R"({"widgets":7})"));
    assert(service.published_.sampleAtMs == sample);
    assert(service.companionRouteStatus().route == LaMarzoccoCompanionRoute::COMPANION);
    // No HTTPS session, dashboard read or socket was opened on the way.
    assert(dashboardReads == reads && sessionCalls == sessions && initCalls == inits);
    finish(service);
    TaskMutex::hostObserver = nullptr;
  }
  static void companionPushParity() {
    const char *dashboard = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMCoffeeBoiler","output":{"status":"HeatingUp","targetTemperature":94.5,"readyStartTime":1800000000000}},{"code":"CMSteamBoilerLevel","output":{"status":"Ready","targetLevel":"Level2","readyStartTime":1800000000}},{"code":"CMBackFlush","output":{"status":"Requested"}}]})";
    now = 5000;
    OpenBrewByWeightLaMarzoccoService socket, feed;
    direct(socket);
    direct(feed);
    link(feed);
    route(feed, R"({"connected":false})");
    deliver(socket, observation(socket, dashboard));
    assert(frame(feed, LaMarzoccoCompanionStateKind::PUSH, dashboard));
    const auto a = socket.currentStatus(), b = feed.currentStatus();
    // Every member, not the padding: those bytes are indeterminate.
    const auto *bytesA = reinterpret_cast<const unsigned char *>(&a);
    const auto *bytesB = reinterpret_cast<const unsigned char *>(&b);
    const size_t head = offsetof(LaMarzoccoStatus, assumedPower) + sizeof(a.assumedPower),
                 body = offsetof(LaMarzoccoStatus, transportStatus),
                 end = kStatusBytes;
    assert(std::memcmp(bytesA, bytesB, head) == 0 &&
           std::memcmp(bytesA + body, bytesB + body, end - body) == 0);
    assert(a.powerSource == LaMarzoccoObservationSource::WEBSOCKET && a.targetDeciC == 945);
    const auto x = socket.websocketStatus(false), y = feed.websocketStatus(false);
    assert(x.cleaning == y.cleaning && x.cleaningAvailable == y.cleaningAvailable &&
           x.cleaningAtMs == y.cleaningAtMs && std::strcmp(x.cleaningLabel, y.cleaningLabel) == 0 &&
           x.machineConnectedKnown == y.machineConnectedKnown &&
           x.machineConnected == y.machineConnected && x.state == y.state &&
           x.messageAtMs == y.messageAtMs && x.powerAtMs == y.powerAtMs && x.messages == y.messages);
    const auto p = socket.backflush(), q = feed.backflush();
    assert(p.valid && q.valid && p.phase == q.phase && p.ready && q.ready);
    finish(socket);
    finish(feed);
  }
  static void companionReadsWaitForShots() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    direct(service);
    link(service);
    route(service);
    // Reads landing in a scaled shot or a scale connection are dropped...
    outboundScaleConnected.store(true);
    service.shotActive_.store(true);
    assert(frame(service, LaMarzoccoCompanionStateKind::READ, kStandby));
    assert(service.published_.powerState == LaMarzoccoPowerState::ON);
    service.shotActive_.store(false);
    service.scaleConnecting_.store(true);
    assert(frame(service, LaMarzoccoCompanionStateKind::READ, kStandby));
    assert(service.published_.powerState == LaMarzoccoPowerState::ON);
    // ...while pushes keep arriving, as on the socket.
    assert(frame(service, LaMarzoccoCompanionStateKind::PUSH, kStandby));
    assert(service.published_.powerState == LaMarzoccoPowerState::OFF);
    service.scaleConnecting_.store(false);
    outboundScaleConnected.store(false);
    assert(frame(service, LaMarzoccoCompanionStateKind::READ, kBrewing));
    assert(service.published_.powerState == LaMarzoccoPowerState::ON);
    finish(service);
  }
  static void companionHoldFollowsShotAndScale() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    direct(service);
    // Without a link the route costs nothing: no lock, no state change.
    static unsigned locks;
    locks = 0;
    TaskMutex::hostObserver = [](const TaskMutex *, bool acquired) { locks += acquired; };
    assert(!service.serviceCompanion() && locks == 0);
    TaskMutex::hostObserver = nullptr;
    link(service);
    // While the route is direct the companion forwards nothing: the hold is
    // tracked but not sent, and the route request carries it.
    auto sequence = service.companionOutbox().holdSequence;
    outboundScaleConnected.store(true);
    service.shotActive_.store(true);
    assert(!service.serviceCompanion());
    auto box = service.companionOutbox();
    assert(box.hold && box.holdSequence == sequence);
    assert(service.companionRouteStatus().route == LaMarzoccoCompanionRoute::DIRECT);
    service.shotActive_.store(false);
    outboundScaleConnected.store(false);
    assert(service.serviceCompanion());
    box = service.companionOutbox();
    assert(!box.hold && box.holdSequence == sequence + 1 && box.routeCompanion);
    assert(frame(service, LaMarzoccoCompanionStateKind::FULL, kBrewing93));
    assert(service.serviceCompanion());
    // On the companion route each change goes out.
    sequence = service.companionOutbox().holdSequence;
    outboundScaleConnected.store(true);
    service.shotActive_.store(true);
    (void)service.serviceCompanion();
    box = service.companionOutbox();
    assert(box.hold && box.holdSequence == sequence + 1);
    service.shotActive_.store(false);
    service.scaleConnecting_.store(true);
    (void)service.serviceCompanion();
    box = service.companionOutbox();
    assert(box.hold && box.holdSequence == sequence + 1);
    service.scaleConnecting_.store(false);
    outboundScaleConnected.store(false);
    service.shotActive_.store(true);  // An unscaled shot holds nothing.
    (void)service.serviceCompanion();
    box = service.companionOutbox();
    assert(!box.hold && box.holdSequence == sequence + 2);
    service.shotActive_.store(false);
    finish(service);
  }
  // The read the companion held through a scaled shot is released only after
  // the BLE quiet interval that follows it, so it is applied, not dropped.
  static void companionHeldReadSurvivesQuietInterval() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    direct(service);
    link(service);
    route(service);
    const auto sequence = service.companionOutbox().holdSequence;
    outboundScaleConnected.store(true);
    service.shotActive_.store(true);
    (void)service.serviceCompanion();
    assert(service.companionOutbox().hold);
    // The shot ends into the quiet interval: the hold stands, and a read the
    // companion sent anyway is dropped under the same rule.
    service.shotActive_.store(false);
    outboundBleQuiet.store(true);
    (void)service.serviceCompanion();
    assert(service.companionOutbox().hold && service.companionOutbox().holdSequence == sequence + 1);
    assert(frame(service, LaMarzoccoCompanionStateKind::READ, kStandby));
    assert(service.published_.powerState == LaMarzoccoPowerState::ON);
    // The interval ends: hold off, and the released read is applied.
    outboundBleQuiet.store(false);
    (void)service.serviceCompanion();
    assert(!service.companionOutbox().hold && service.companionOutbox().holdSequence == sequence + 2);
    assert(frame(service, LaMarzoccoCompanionStateKind::READ, kStandby));
    assert(service.published_.powerState == LaMarzoccoPowerState::OFF);
    outboundScaleConnected.store(false);
    finish(service);
  }
  // With the API connection type there is no socket: the switch still frees
  // the HTTPS session, once, and a command's buffer is not freed again.
  static void companionReleasesApiSession() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    direct(service);
    link(service);
    service.stopWebSocket(true);
    service.config_.connectionType = static_cast<uint8_t>(LaMarzoccoConnectionType::API);
    assert(service.ensureWorkBuffer() && !service.websocket_);
    route(service);  // Asserts the work buffer was released.
    assert(service.ensureWorkBuffer());  // As a command does.
    assert(service.serviceCompanion() && service.work_);
    service.config_.connectionType = static_cast<uint8_t>(LaMarzoccoConnectionType::WEBSOCKET);
    finish(service);
  }
  // A push takes its power intent when it arrives: a command issued while it
  // is being decoded makes it older, not newer, as on the socket.
  static void companionPushIntentAtIngress() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    direct(service);
    link(service);
    route(service);
    const LaMarzoccoCompanionIngress ingress = service.companionIngress();
    assert(service.powerState_.noteStandbyCommandAccepted(service.published_, true, millis()));
    cJSON *root = cJSON_Parse(kStandby);
    assert(service.companionState(LaMarzoccoCompanionStateKind::PUSH, {7, 0}, root, ingress));
    cJSON_Delete(root);
    assert(service.published_.powerState == LaMarzoccoPowerState::ON);
    finish(service);
  }
  static void companionSwitchesOnlyAtQuietPoints() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    direct(service);
    link(service);
    for (int blocker = 0; blocker < 6; ++blocker) {
      switch (blocker) {
        case 0: service.shotActive_.store(true); break;
        case 1: service.scaleConnecting_.store(true); break;
        case 2: outboundBleQuiet.store(true); break;
        case 3: service.desiredTemperature_.present = true; break;
        case 4: service.powerActive_.store(true); break;
        case 5: deliver(service, observation(service, kAwaiting)); break;
      }
      assert(!service.serviceCompanion());
      const auto status = service.companionRouteStatus();
      assert(status.route == LaMarzoccoCompanionRoute::DIRECT && std::strcmp(status.reason, "busy") == 0);
      service.shotActive_.store(false);
      service.scaleConnecting_.store(false);
      outboundBleQuiet.store(false);
      service.desiredTemperature_.present = false;
      service.powerActive_.store(false);
      if (blocker == 5) deliver(service, observation(service, kCleaningOff));
    }
    // A shot or a cleaning request between `route` and the full frame keeps
    // the direct socket: the full frame turns the route back to direct.
    for (int late = 0; late < 2; ++late) {
      assert(service.serviceCompanion());
      assert(service.companionRouteStatus().route == LaMarzoccoCompanionRoute::PENDING);
      if (late == 0) service.shotActive_.store(true);
      else deliver(service, observation(service, kAwaiting));
      assert(frame(service, LaMarzoccoCompanionStateKind::FULL, kBrewing93));
      const auto status = service.companionRouteStatus();
      assert(status.route == LaMarzoccoCompanionRoute::DIRECT && std::strcmp(status.reason, "busy") == 0);
      assert(!service.companionOutbox().routeCompanion && service.websocket_->client);
      service.shotActive_.store(false);
      deliver(service, observation(service, kCleaningOff));
    }
    // The route never moves on its own while a cleaning episode is busy.
    route(service);
    assert(frame(service, LaMarzoccoCompanionStateKind::PUSH, kAwaiting));
    assert(service.backflush().busy());
    assert(service.serviceCompanion());
    assert(service.companionRouteStatus().route == LaMarzoccoCompanionRoute::COMPANION);
    // Each switch-blocking condition has its own reason.
    service.companionLink(true, false);
    assert(std::strcmp(service.companionRouteStatus().reason, "switch_off") == 0);
    assert(service.companionOutbox().credentialsErase);
    (void)service.serviceCompanion();
    assert(std::strcmp(service.companionRouteStatus().reason, "switch_off") == 0);
    service.companionLink(true, true);
    assert(!service.companionOutbox().credentialsErase);
    (void)service.serviceCompanion();
    assert(std::strcmp(service.companionRouteStatus().reason, "credentials") == 0);
    finish(service);
  }
  static void companionFailover() {
    for (const bool scaled : {false, true}) {
      now = 1000;
      OpenBrewByWeightLaMarzoccoService service;
      direct(service);
      link(service);
      route(service);
      assert(frame(service, LaMarzoccoCompanionStateKind::PUSH, kAwaiting));
      assert(service.backflush().valid && service.observationFence_.synchronized);
      const auto epoch = service.observationFence_.epoch;
      // The companion dies in the middle of a shot.
      outboundScaleConnected.store(scaled);
      service.shotActive_.store(true);
      outboundShotActive.store(true);
      service.companionLink(false, true);
      assert(service.companionRouteStatus().route == LaMarzoccoCompanionRoute::DIRECT);
      assert(std::strcmp(service.companionRouteStatus().reason, "no_link") == 0);
      assert(!service.backflush().valid && !service.observationFence_.synchronized);
      assert(retained(service.powerState_) && service.observationFence_.epoch == epoch + 1);
      assert(!service.websocketStatus().subscribed && !service.companionRoute_.load());
      assert(service.currentStatus().quality == LaMarzoccoObservationQuality::STALE);
      // Late frames from the lost feed are ignored.
      assert(frame(service, LaMarzoccoCompanionStateKind::PUSH, kStandby));
      assert(service.published_.powerState == LaMarzoccoPowerState::ON);
      const auto inits = initCalls, sessions = sessionCalls;
      if (!service.serviceCompanion()) service.serviceWebSocket();
      // With a scale the direct connection waits for the shot; without, it starts.
      assert(initCalls == inits + (scaled ? 0 : 1));
      assert(sessionCalls == sessions + (scaled ? 0 : 1));
      if (scaled) {
        assert(service.websocketStatus().state == LaMarzoccoSocketState::PAUSED);
        service.shotActive_.store(false);
        outboundShotActive.store(false);
        service.serviceWebSocket();
        assert(initCalls == inits + 1);
      }
      subscribe(service);
      service.shotActive_.store(false);
      outboundShotActive.store(false);
      outboundScaleConnected.store(false);
      finish(service);
    }
  }
  // A companion whose cloud reads are refused (lm err:auth) reports healthy
  // otherwise: the controller stays direct without counting a loss.
  static void companionUpstreamRefusal() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    direct(service);
    link(service);
    service.companionUpstream({true, 7, 3000, true});
    assert(service.companionRouteStatus().upstreamRefused);
    const auto sequence = service.companionOutbox().routeSequence;
    assert(!service.serviceCompanion());
    assert(service.companionRouteStatus().route == LaMarzoccoCompanionRoute::DIRECT);
    assert(std::strcmp(service.companionRouteStatus().reason, "upstream_auth") == 0);
    assert(!service.companionOutbox().routeCompanion &&
           service.companionOutbox().routeSequence == sequence);
    // The refusal clearing re-arms routing.
    service.companionUpstream({true, 7, 3000});
    assert(!service.companionRouteStatus().upstreamRefused);
    assert(service.serviceCompanion());
    assert(service.companionRouteStatus().route == LaMarzoccoCompanionRoute::PENDING);
    // A pending La Marzocco policy met by the companion is the account's
    // state; only the companion reporting its end clears it.
    service.companionUpstream({true, 7, 3000, true, true});
    assert(service.currentStatus().error == LaMarzoccoError::POLICY_REQUIRED);
    service.companionUpstream({true, 7, 3000, true});
    assert(service.currentStatus().error == LaMarzoccoError::NONE);
    service.companionUpstream({true, 7, 3000, true, true});
    service.companionLink(false, true);
    service.companionUpstream({true, 7, 3000});
    assert(service.currentStatus().error == LaMarzoccoError::POLICY_REQUIRED);
    finish(service);
  }
  // During a sync hold (a shot, or the closed relay of a backflush) the
  // companion does not ping and both the route and backflush supervision trust
  // it; the 30 s limit counts again from the hold's end.
  static void companionSyncHoldSilence() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    direct(service);
    link(service);
    route(service);
    assert(frame(service, LaMarzoccoCompanionStateKind::PUSH, kAwaiting));
    // A ping stamped while the worker waits for the lock is not a lost one.
    static OpenBrewByWeightLaMarzoccoService *subject;
    subject = &service;
    TaskMutex::hostObserver = [](const TaskMutex *mutex, bool acquired) {
      if (!acquired || mutex != &subject->mux_) return;
      subject->companion_.pingAtMs = static_cast<uint32_t>(++now);
      TaskMutex::hostObserver = nullptr;
    };
    assert(service.serviceCompanion());
    TaskMutex::hostObserver = nullptr;
    assert(service.companionRouteStatus().route == LaMarzoccoCompanionRoute::COMPANION);
    service.companionPing(true);
    service.companionSyncHold(true);
    now += 240000;  // a long shot without a single ping
    assert(service.serviceCompanion() && service.backflush().valid);
    assert(service.companionRouteStatus().route == LaMarzoccoCompanionRoute::COMPANION);
    service.companionSyncHold(false);
    now += 29999;
    assert(service.backflush().valid && service.serviceCompanion());
    now += 1;
    assert(!service.backflush().valid && !service.serviceCompanion());
    assert(std::strcmp(service.companionRouteStatus().reason, "ping_missing") == 0);
    assert(disconnectLog == "La Marzocco route companion -> direct reason=ping_missing silent=30000ms");
    // The ping that arrives after the fallback says how late it was.
    now += 1000;
    service.companionPing(true);
    assert(disconnectLog == "La Marzocco companion ping late: 31000 ms since the previous one");
    finish(service);
  }
  static void companionLossesAndFlapping() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    direct(service);
    for (int loss = 0; loss < 4; ++loss) {
      link(service);
      if (loss == 3) {
        // A route request the companion never answers is a loss as well.
        assert(service.serviceCompanion());
        now += 30000;
        service.companionPing(true);
        assert(!service.serviceCompanion());
        assert(std::strcmp(service.companionRouteStatus().reason, "full_missing") == 0);
        break;
      }
      route(service);
      now += 1000;
      if (loss == 0) {
        now += 30000;  // No ping for 30 s.
      } else if (loss == 1) {
        service.companionPing(false);
        now += 15000;
        service.companionPing(false);
        assert(service.serviceCompanion());
        now += 15000;
        service.companionPing(false);
      } else {
        service.companionLink(false, true);
        assert(std::strcmp(service.companionRouteStatus().reason, "no_link") == 0);
        continue;
      }
      assert(!service.serviceCompanion());
      assert(std::strcmp(service.companionRouteStatus().reason,
                         loss == 0 ? "ping_missing" : "upstream_down") == 0);
    }
    // Four losses in ten minutes: direct for five minutes, then retried.
    link(service);
    assert(!service.serviceCompanion());
    assert(std::strcmp(service.companionRouteStatus().reason, "flapping") == 0);
    now += 300000;
    service.companionPing(true);
    assert(service.serviceCompanion());
    assert(service.companionRouteStatus().route == LaMarzoccoCompanionRoute::PENDING);
    finish(service);
  }
  static void companionBasisLoss() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    direct(service);
    link(service);
    route(service);
    // A new upstream epoch ends the basis, as a socket stop would, until its
    // full frame arrives; the controller makes no request meanwhile.
    service.companionUpstream({true, 8, 3000});
    assert(!service.websocketStatus().subscribed && !service.observationFence_.synchronized);
    assert(retained(service.powerState_) && !service.backflush().valid);
    assert(frame(service, LaMarzoccoCompanionStateKind::PUSH, kStandby, 0, 8));
    assert(service.published_.powerState == LaMarzoccoPowerState::ON);
    assert(service.serviceCompanion());
    assert(disconnectLog == "La Marzocco companion feed reset subscribed=1 epoch=8");
    now += 2500;
    assert(frame(service, LaMarzoccoCompanionStateKind::FULL, kBrewing93, 0, 8));
    assert(service.currentStatus().quality == LaMarzoccoObservationQuality::CURRENT);
    // The log says how long the state was missing, once per gap.
    assert(disconnectLog == "La Marzocco companion feed restored after 2500 ms epoch=8");
    disconnectLog.clear();
    assert(frame(service, LaMarzoccoCompanionStateKind::FULL, kBrewing93, 0, 8));
    assert(disconnectLog.empty());
    // A full frame that never comes returns the route to direct.
    service.companionUpstream({true, 9, 3000});
    now += 30000;
    service.companionPing(true);
    assert(!service.serviceCompanion());
    assert(std::strcmp(service.companionRouteStatus().reason, "full_missing") == 0);
    // Wi-Fi loss ends the epoch the basis was stamped with.
    link(service);
    route(service, kBrewing93);
    ++service.observationFence_.epoch;  // As publishNetworkState() on STA loss.
    assert(!service.serviceCompanion());
    assert(std::strcmp(service.companionRouteStatus().reason, "network") == 0);
    finish(service);
  }
  static void companionCommands() {
    TaskMutex::hostObserver = [](const TaskMutex *, bool acquired) { locked = acquired; };
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    direct(service);
    link(service);
    route(service);
    service.work_ = new OpenBrewByWeightLaMarzoccoService::WorkBuffer;  // As ensureWorkBuffer() before each command.
    uint32_t requestId = 100;
    const auto temperature = [&](uint16_t targetDeciC) {
      LaMarzoccoRequest request;
      request.type = LaMarzoccoRequestType::APPLY_MACHINE_SETTINGS;
      request.presetId = 1;
      request.targetDeciC = targetDeciC;
      request.requestId = ++requestId;
      service.desiredTemperature_ = {};
      service.desiredTemperature_.request = request;
      service.desiredTemperature_.machineConfigGeneration = service.configGeneration_;
      service.desiredTemperature_.present = true;
      return service.executeTemperatureApplication(request, service.configGeneration_);
    };
    const auto temperatureBefore = temperatureWrites, powerBefore = powerWrites;
    const auto reads = dashboardReads, sessions = sessionCalls;
    // Accepted by the companion, then confirmed by a forwarded push.
    int stage = 0;
    notifyHook = [&] {
      const auto box = service.companionOutbox();
      if (stage == 0 && box.commandId) {
        assert(box.commandOp == LaMarzoccoCompanionCommandOp::TEMPERATURE && box.commandValue == 940);
        service.companionCommandResult(box.commandId, true, 0);
        stage = 1;
      } else if (stage == 1) {
        assert(box.commandId == 0);
        assert(frame(service, LaMarzoccoCompanionStateKind::PUSH, R"({"widgets":[{"code":"CMCoffeeBoiler","output":{"status":"Ready","targetTemperature":94.0}}]})"));
        stage = 2;
      }
    };
    assert(temperature(940) && stage == 2);
    assert(service.published_.temperatureState == LaMarzoccoTemperatureState::CONFIRMED);
    assert(service.published_.appliedTargetDeciC == 940);
    // Accepted, then refused by the machine: the target is sent once more, and
    // a second refusal ends the request.
    for (const unsigned refusals : {1U, 2U}) {
      const uint16_t wanted = refusals == 1 ? 945 : 955;
      uint32_t commanded = 0;
      unsigned sends = 0;
      notifyHook = [&] {
        const auto box = service.companionOutbox();
        if (box.commandId) {
          commanded = box.commandId;
          ++sends;
          service.companionCommandResult(commanded, true, 0);
        } else if (commanded && sends <= refusals) {
          service.companionCommandResult(commanded, false, 0, "Failed MachineBusy");
          commanded = 0;
        } else if (commanded) {
          assert(frame(service, LaMarzoccoCompanionStateKind::PUSH, R"({"widgets":[{"code":"CMCoffeeBoiler","output":{"status":"Ready","targetTemperature":94.5}}]})"));
        }
      };
      assert(temperature(wanted) == (refusals == 1) && sends == 2);
      assert(!service.desiredTemperature_.present);
      assert(service.published_.temperatureState == (refusals == 1 ? LaMarzoccoTemperatureState::CONFIRMED
                                                                   : LaMarzoccoTemperatureState::FAILED));
      assert(service.published_.temperatureError == (refusals == 1 ? LaMarzoccoError::NONE
                                                                   : LaMarzoccoError::REJECTED));
    }
    // A rejected command reports the companion's status like an HTTPS answer.
    notifyHook = [&] {
      const auto box = service.companionOutbox();
      if (box.commandId) service.companionCommandResult(box.commandId, false, 422);
    };
    assert(!temperature(950));
    assert(service.published_.temperatureError == LaMarzoccoError::REJECTED &&
           service.published_.temperatureHttpStatus == 422);
    // The range is the machine's own report. A preset outside it is sent as
    // the nearest value the machine accepts, and confirmed against that.
    assert(frame(service, LaMarzoccoCompanionStateKind::PUSH, R"({"widgets":[{"code":"CMCoffeeBoiler","output":{"status":"Ready","targetTemperature":94.0,"targetTemperatureMin":85,"targetTemperatureMax":104}}]})"));
    assert(service.published_.targetMinDeciC == 850 && service.published_.targetMaxDeciC == 1040);
    for (const auto &[preset, sentDeciC, reported] : {
        std::tuple<uint16_t, uint16_t, const char *>{800, 850, "85.0"}, {1100, 1040, "104.0"}}) {
      stage = 0;
      notifyHook = [&] {
        const auto box = service.companionOutbox();
        if (stage == 0 && box.commandId) {
          assert(box.commandOp == LaMarzoccoCompanionCommandOp::TEMPERATURE &&
                 box.commandValue == sentDeciC);
          service.companionCommandResult(box.commandId, true, 0);
          stage = 1;
        } else if (stage == 1) {
          assert(frame(service, LaMarzoccoCompanionStateKind::PUSH,
                       (std::string(R"({"widgets":[{"code":"CMCoffeeBoiler","output":{"targetTemperature":)") +
                        reported + "}}]}").c_str()));
          stage = 2;
        }
      };
      assert(temperature(preset) && stage == 2);
      assert(service.published_.temperatureState == LaMarzoccoTemperatureState::CONFIRMED);
      assert(service.published_.requestedTargetDeciC == preset);
      assert(service.published_.appliedTargetDeciC == sentDeciC);
    }
    // A machine that has reported no range is asked for one read and sent
    // nothing else: the request waits for the report instead of guessing
    // what the machine accepts.
    const uint32_t commandsSoFar = service.companionRouteStatus().commands;
    service.published_.targetMinDeciC = service.published_.targetMaxDeciC = 0;
    notifyHook = [&] {
      const auto box = service.companionOutbox();
      if (!box.commandId) return;
      assert(box.commandOp == LaMarzoccoCompanionCommandOp::REFRESH);
      service.companionCommandResult(box.commandId, true, 0);
    };
    assert(!temperature(930));
    notifyHook = nullptr;
    assert(service.companionRouteStatus().commands == commandsSoFar + 1);
    assert(service.companionOutbox().commandId == 0);
    assert(service.published_.temperatureState == LaMarzoccoTemperatureState::FAILED);
    assert(service.published_.temperatureError == LaMarzoccoError::REJECTED);
    assert(service.desiredTemperature_.present && service.published_.temperatureRetryable);
    service.desiredTemperature_ = {};
    // A canceled execution (a shot started between two settings) posts nothing.
    service.abortRequested_.store(true);
    assert(!service.companionCommand(LaMarzoccoCompanionCommandOp::STEAM, 1));
    assert(service.companionRouteStatus().commands == commandsSoFar + 1 &&
           service.companionOutbox().commandId == 0);
    service.abortRequested_.store(false);
    assert(frame(service, LaMarzoccoCompanionStateKind::PUSH, R"({"widgets":[{"code":"CMCoffeeBoiler","output":{"targetTemperature":93.0,"targetTemperatureMin":80,"targetTemperatureMax":100}}]})"));
    // An untrusted state is read through the companion first: a target the
    // machine already holds is not sent.
    service.observationFence_.temperatureTrusted = false;
    notifyHook = [&] {
      const auto box = service.companionOutbox();
      if (!box.commandId) return;
      assert(box.commandOp == LaMarzoccoCompanionCommandOp::REFRESH);
      assert(frame(service, LaMarzoccoCompanionStateKind::READ,
                   R"({"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMCoffeeBoiler","output":{"targetTemperature":93.0}}]})",
                   box.commandId));
      service.companionCommandResult(box.commandId, true, 0);
    };
    assert(temperature(930) && service.published_.temperatureState == LaMarzoccoTemperatureState::CONFIRMED);
    assert(service.companionRouteStatus().commands == commandsSoFar + 2);
    // Standby: an older read cannot undo the accepted command's intent; a read
    // ordered after the command confirms it.
    stage = 0;
    uint32_t sent = 0;
    notifyHook = [&] {
      const auto box = service.companionOutbox();
      if (stage == 0 && box.commandId) {
        assert(box.commandOp == LaMarzoccoCompanionCommandOp::STANDBY);
        sent = box.commandId;
        service.companionCommandResult(sent, true, 0);
        stage = 1;
      } else if (stage == 1) {
        assert(frame(service, LaMarzoccoCompanionStateKind::READ, kBrewing, 0));
        assert(service.published_.powerState == LaMarzoccoPowerState::ON);
        assert(service.currentStatus().optimisticOff);
        assert(frame(service, LaMarzoccoCompanionStateKind::READ, kStandby, sent));
        stage = 2;
      }
    };
    LaMarzoccoRequest standby;
    standby.type = LaMarzoccoRequestType::SET_STANDBY;
    standby.requestId = ++requestId;
    service.desiredPower_ = {};
    service.desiredPower_.request = standby;
    service.desiredPower_.machineConfigGeneration = service.configGeneration_;
    service.desiredPower_.shotGeneration = service.shotGeneration_.load();
    service.desiredPower_.present = true;
    assert(service.executePowerApplication(standby, service.configGeneration_) && stage == 2);
    assert(service.published_.powerState == LaMarzoccoPowerState::OFF);
    assert(!service.desiredPower_.present && service.companionRouteStatus().commands == 11);
    // Zero HTTPS on the companion route: no session, write or dashboard read.
    assert(temperatureWrites == temperatureBefore && powerWrites == powerBefore);
    assert(dashboardReads == reads && sessionCalls == sessions);
    // The link drops mid-command: a transport failure, and the retry goes direct.
    bool dropped = false;
    notifyHook = [&] {
      if (!dropped) service.companionLink(false, true);
      dropped = true;
    };
    assert(temperature(960) && dropped);
    assert(service.companionRouteStatus().route == LaMarzoccoCompanionRoute::DIRECT);
    assert(temperatureWrites == temperatureBefore + 1 && sessionCalls == sessions + 1);
    assert(dashboardReads == reads + 1 && service.companionOutbox().commandId == 0);
    assert(service.published_.temperatureState == LaMarzoccoTemperatureState::CONFIRMED);
    notifyHook = nullptr;
    finish(service);
    TaskMutex::hostObserver = nullptr;
  }
  static void commandReplacesOneBeingSent(LaMarzoccoRequestOrigin origin) {
    // Off arrives while On is on its way: On is canceled, but the cloud may
    // already have it, so Off is sent although the machine still reads as off.
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    direct(service);
    link(service);
    route(service, R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"StandBy"}}]})");
    service.work_ = new OpenBrewByWeightLaMarzoccoService::WorkBuffer;
    service.task_ = &service;
    service.manualPower_ = true;
    LaMarzoccoRequest request;
    request.origin = origin;
    const auto queue = [&](LaMarzoccoRequestType type) {
      request.type = type;
      return service.queue(request);
    };
    const auto work = [&] {  // As taskLoop() runs the pending command.
      service.abortRequested_.store(false);
      service.powerActive_.store(true);
      const LaMarzoccoRequest running = service.desiredPower_.request;
      const bool done = service.executePowerApplication(running, service.configGeneration_);
      service.powerActive_.store(false);
      return done;
    };
    std::string sent;
    notifyHook = [&] {
      const auto box = service.companionOutbox();
      if (!box.commandId) return;
      const bool on = box.commandOp == LaMarzoccoCompanionCommandOp::POWER_ON;
      sent += on ? "on " : "off ";
      if (on) assert(queue(LaMarzoccoRequestType::SET_STANDBY));
      else service.companionCommandResult(box.commandId, true, 0);
    };
    assert(queue(LaMarzoccoRequestType::SET_POWER_ON));
    assert(work() && sent == "on " && service.companionOutbox().commandId == 0);
    assert(service.desiredPower_.present &&
           service.desiredPower_.request.type == LaMarzoccoRequestType::SET_STANDBY);
    // Repeating Off before its turn keeps what the canceled On left unknown.
    assert(queue(LaMarzoccoRequestType::SET_STANDBY));
    assert(work() && sent == "on off " && !service.desiredPower_.present);
    // Nothing was on its way this time: a machine already off needs no command.
    assert(queue(LaMarzoccoRequestType::SET_STANDBY));
    assert(work() && sent == "on off " && !service.desiredPower_.present);
    notifyHook = nullptr;
    service.task_ = nullptr;
    finish(service);
  }
  static void companionConcurrentFeed() {
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    direct(service);
    link(service);
    route(service);
    std::atomic<bool> done{false};
    std::thread linkTask([&] {
      for (unsigned i = 0; i < 2000; ++i) {
        (void)frame(service, LaMarzoccoCompanionStateKind::PUSH, i % 2 ? kAwaiting : kStandby);
        service.companionPing(true);
        service.companionUpstream({true, 7, 3000});
        (void)service.companionOutbox();
      }
      done.store(true);
    });
    while (!done.load()) {
      (void)service.currentStatus();
      (void)service.backflush(true);
      (void)service.serviceCompanion();
      (void)service.companionRouteStatus();
    }
    linkTask.join();
    assert(service.companionRouteStatus().route == LaMarzoccoCompanionRoute::COMPANION);
    finish(service);
  }
  static void backflushMissBeforeFirstPoll() {
    // A miss before any successful poll serves the untouched cache: invalid,
    // not busy, in both consume modes — the same fail-closed snapshot an
    // uncontended poll of an empty ring produces. The miss never stamps it.
    now = 1000;
    OpenBrewByWeightLaMarzoccoService service;
    std::atomic<bool> held{false}, release{false};
    std::thread holder([&] {
      TaskLockGuard lock(service.mux_);
      held.store(true);
      while (!release.load()) std::this_thread::yield();
    });
    while (!held.load()) std::this_thread::yield();
    const auto missed = service.backflush(true);
    const auto missedIdle = service.backflush();
    release.store(true);
    holder.join();
    assert(!missed.valid && !missed.busy() && missed.count == 0);
    assert(missed.phase == MachineBackflushPhase::UNSUPPORTED);
    assert(std::memcmp(&missed, &missedIdle, sizeof(missed)) == 0);
    assert(!service.lastPollSnapshot_.valid);
  }
};
}
int main() {
  openbrewbyweight::initJsonParser();
  openbrewbyweight::LaMarzoccoWebSocketTest::run();
  openbrewbyweight::LaMarzoccoWebSocketTest::lifecycleRegressions();
  openbrewbyweight::LaMarzoccoWebSocketTest::connectionClassification();
  openbrewbyweight::LaMarzoccoWebSocketTest::slowHandshakeIsNotAReconnect();
  openbrewbyweight::LaMarzoccoWebSocketTest::renewalKeepsSubscription();
  openbrewbyweight::LaMarzoccoWebSocketTest::initialSynchronization();
  openbrewbyweight::LaMarzoccoWebSocketTest::commandsSkipUnchangedMachineState();
  openbrewbyweight::LaMarzoccoWebSocketTest::refusedCommandsAreSentOnceMore();
  openbrewbyweight::LaMarzoccoWebSocketTest::presetSteamSettingsSendOnlyDifferences();
  openbrewbyweight::LaMarzoccoWebSocketTest::backflushContract();
  openbrewbyweight::LaMarzoccoWebSocketTest::backflushReleasedAfterLostLink();
  openbrewbyweight::LaMarzoccoWebSocketTest::abandonedCleaningFreesStandbyRules();
  openbrewbyweight::LaMarzoccoWebSocketTest::backflushReleasedOnUnrecognizedStatus();
  openbrewbyweight::LaMarzoccoWebSocketTest::backflushIdlePoll();
  openbrewbyweight::LaMarzoccoWebSocketTest::pongPublicationRace();
  openbrewbyweight::LaMarzoccoWebSocketTest::concurrentStatusLifecycle();
  openbrewbyweight::LaMarzoccoWebSocketTest::setupAdmissionAndBackoff();
  openbrewbyweight::LaMarzoccoWebSocketTest::backflushWaitAttribution();
  openbrewbyweight::LaMarzoccoWebSocketTest::statusPollCache();
  openbrewbyweight::LaMarzoccoWebSocketTest::physicalStartWakesWorker();
  openbrewbyweight::LaMarzoccoWebSocketTest::companionNewsWakesWorker();
  openbrewbyweight::LaMarzoccoWebSocketTest::apiFailureHoldsLastReading();
  openbrewbyweight::LaMarzoccoWebSocketTest::backflushForcedMissDuringEpisode();
  openbrewbyweight::LaMarzoccoWebSocketTest::backflushForcedMissAfterConsume();
  openbrewbyweight::LaMarzoccoWebSocketTest::backflushMissNeverServesIdleSnapshot();
  openbrewbyweight::LaMarzoccoWebSocketTest::backflushMissSurvivesLongHold();
  openbrewbyweight::LaMarzoccoWebSocketTest::backflushDetectorSilentAfterConversion();
  openbrewbyweight::LaMarzoccoWebSocketTest::queueMuxWaitDetectorFires();
  openbrewbyweight::LaMarzoccoWebSocketTest::loopEntryPointsNeverWaitOnMux();
  openbrewbyweight::LaMarzoccoWebSocketTest::muxWaitReportEmittedAfterUnlock();
  openbrewbyweight::LaMarzoccoWebSocketTest::backflushConsumeFastPathUnchanged();
  openbrewbyweight::LaMarzoccoWebSocketTest::backflushMissAfterAdmission();
  openbrewbyweight::LaMarzoccoWebSocketTest::backflushMissBeforeFirstPoll();
  openbrewbyweight::LaMarzoccoWebSocketTest::companionFullFrameAndCleaning();
  openbrewbyweight::LaMarzoccoWebSocketTest::companionPushParity();
  openbrewbyweight::LaMarzoccoWebSocketTest::companionReadsWaitForShots();
  openbrewbyweight::LaMarzoccoWebSocketTest::companionHoldFollowsShotAndScale();
  openbrewbyweight::LaMarzoccoWebSocketTest::companionHeldReadSurvivesQuietInterval();
  openbrewbyweight::LaMarzoccoWebSocketTest::companionReleasesApiSession();
  openbrewbyweight::LaMarzoccoWebSocketTest::companionPushIntentAtIngress();
  openbrewbyweight::LaMarzoccoWebSocketTest::companionSwitchesOnlyAtQuietPoints();
  openbrewbyweight::LaMarzoccoWebSocketTest::companionFailover();
  openbrewbyweight::LaMarzoccoWebSocketTest::companionUpstreamRefusal();
  openbrewbyweight::LaMarzoccoWebSocketTest::companionLossesAndFlapping();
  openbrewbyweight::LaMarzoccoWebSocketTest::companionSyncHoldSilence();
  openbrewbyweight::LaMarzoccoWebSocketTest::companionBasisLoss();
  openbrewbyweight::LaMarzoccoWebSocketTest::companionCommands();
  for (const auto origin : {openbrewbyweight::LaMarzoccoRequestOrigin::MANUAL,
                            openbrewbyweight::LaMarzoccoRequestOrigin::SCALE})
    openbrewbyweight::LaMarzoccoWebSocketTest::commandReplacesOneBeingSent(origin);
  openbrewbyweight::LaMarzoccoWebSocketTest::companionConcurrentFeed();
}
