#pragma once

// The whole La Marzocco service, compiled as it ships, against a simulated
// machine, La Marzocco cloud, flash and clock. Only the platform is replaced.
#define OPEN_BREW_BY_WEIGHT_HOST_TEST
#define OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST
#define OPEN_BREW_BY_WEIGHT_MACHINE_CLOUD_MODEL "LINEAMICRA"
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <deque>
#include <functional>
#include <string>
#include <sys/time.h>
#include <vector>

namespace host {
inline uint64_t nowMs = 1000;
inline bool clockSynced = true;
inline std::vector<std::string> logs;
inline std::function<void()> onWait;  // Runs whenever the worker sleeps.
struct Idle {};
inline int synchronizedTime(timeval *now) {
  now->tv_sec = clockSynced ? static_cast<time_t>(1700000000 + nowMs / 1000) : 100;
  now->tv_usec = 0;
  return 0;
}
inline unsigned logged(const std::string &text) {
  unsigned count = 0;
  for (const std::string &line : logs) count += line.find(text) != std::string::npos;
  return count;
}
}  // namespace host
#define gettimeofday(now, zone) host::synchronizedTime(now)
#include "machine/OpenBrewByWeightLaMarzoccoService.cpp"
#undef gettimeofday
#include "machine/OpenBrewByWeightLaMarzoccoObservation.cpp"
#include "debug_event_line.h"
#include "la_marzocco_ble_sim.h"
#include "../../idf/components/OpenBrewByWeightBleRuntime/OpenBrewByWeightBleLease.cpp"
#include "machine/OpenBrewByWeightLaMarzoccoBle.cpp"

uint8_t firmwareModeRaw = static_cast<uint8_t>(openbrewbyweight::FirmwareMode::FULL);
uint32_t millis() { return static_cast<uint32_t>(host::nowMs); }
uint32_t micros() { return static_cast<uint32_t>(host::nowMs * 1000); }
int64_t esp_timer_get_time() { return static_cast<int64_t>(host::nowMs * 1000); }
const char *esp_err_to_name(esp_err_t) { return "ESP_ERR_HOST"; }
void xTaskNotifyGive(TaskHandle_t) {}
int xTaskCreatePinnedToCore(void (*)(void *), const char *, uint32_t, void *context, int, TaskHandle_t *task, int) {
  *task = context;
  return pdPASS;
}
void serialTraceCategoryf(openbrewbyweight::LogLevel, openbrewbyweight::DebugCategory, const char *format, ...) {
  char line[400];
  va_list args;
  va_start(args, format);
  vsnprintf(line, sizeof(line), format, args);
  va_end(args);
  host::logs.push_back(line);
}
void addDebugEvent(openbrewbyweight::DebugCategory, openbrewbyweight::DebugCode code, int32_t argument1,
                   int32_t argument2) {
  host::logs.push_back(debugEventLine(code, argument1, argument2));
}
void addDebugEventDetail(openbrewbyweight::DebugCategory, openbrewbyweight::DebugCode code, int32_t argument1,
                         int32_t argument2, const char *detail) {
  host::logs.push_back(debugEventLine(code, argument1, argument2, detail));
}
void shotTraceNoteLaMarzoccoRx(uint32_t) {}
void shotTraceNoteLaMarzoccoSubscribed(bool) {}

// What the cloud knows and says about the machine.
struct HostCloud {
  bool reachable = true;       // Every connection fails when it is not.
  bool online = true;          // The cloud's own link with the machine.
  bool delivers = true;        // Commands reach the machine.
  int commandStatus = 200;
  uint32_t requestMs = 100, failureMs = 3000;
  void (*meanwhile)() = nullptr;  // What other tasks do while a request blocks the worker.
  bool listsToken = true;
  std::vector<std::string> requests;  // "GET things", "POST CoffeeMachineChangeMode"...
  // What it would say now; a test can freeze an old one.
  std::function<std::string()> dashboard;
};
inline HostCloud cloud;
inline unsigned requested(const std::string &request) {
  unsigned count = 0;
  for (const std::string &line : cloud.requests) count += line == request;
  return count;
}

inline std::string machineDashboard(bool on, unsigned targetDeciC, bool online = true) {
  char json[640];
  std::snprintf(json, sizeof(json),
      R"({"connected":%s,"widgets":[{"code":"CMMachineStatus","output":{"mode":"%s"}},)"
      R"({"code":"CMCoffeeBoiler","output":{"status":"Ready","targetTemperature":%u.%u,)"
      R"("targetTemperatureMin":80,"targetTemperatureMax":100,"readyStartTime":0}},)"
      R"({"code":"CMSteamBoilerLevel","output":{"status":"Ready","enabled":true,"targetLevel":"Level2"}}]})",
      online ? "true" : "false", on ? "BrewingMode" : "StandBy", targetDeciC / 10, targetDeciC % 10);
  return json;
}
inline std::string cloudDashboard() {
  return cloud.dashboard ? cloud.dashboard() : machineDashboard(machine.on, machine.targetDeciC, cloud.online);
}

struct HostHttpClient {
  esp_http_client_config_t config;
  std::string url, body;
  esp_http_client_method_t method = HTTP_METHOD_GET;
  int status = 0;
};
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *config) {
  return new HostHttpClient{*config, {}, {}, HTTP_METHOD_GET, 0};
}
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t client) { delete client; return ESP_OK; }
esp_err_t esp_http_client_close(esp_http_client_handle_t) { return ESP_OK; }
esp_err_t esp_http_client_set_url(esp_http_client_handle_t client, const char *url) { client->url = url; return ESP_OK; }
esp_err_t esp_http_client_set_method(esp_http_client_handle_t client, esp_http_client_method_t method) {
  client->method = method;
  return ESP_OK;
}
esp_err_t esp_http_client_set_post_field(esp_http_client_handle_t client, const char *body, int length) {
  client->body.assign(body ? body : "", static_cast<size_t>(length));
  return ESP_OK;
}
int esp_http_client_get_status_code(esp_http_client_handle_t client) { return client->status; }
esp_err_t esp_http_client_perform(esp_http_client_handle_t client) {
  const std::string path = client->url.substr(client->url.rfind('/') + 1);
  static const char *const methods[] = {"GET ", "POST ", "PUT "};
  cloud.requests.push_back(methods[client->method] + path);
  if (!cloud.reachable) {
    host::nowMs += cloud.failureMs;
    if (cloud.meanwhile != nullptr) cloud.meanwhile();
    return ESP_FAIL;
  }
  host::nowMs += cloud.requestMs;
  if (cloud.meanwhile != nullptr) cloud.meanwhile();
  std::string answer = "{}";
  client->status = 200;
  if (path == "signin" || path == "refreshtoken") answer = R"({"accessToken":"access","refreshToken":"refresh"})";
  else if (path == "things" && !cloud.listsToken)
    answer = R"([{"type":"CoffeeMachine","modelCode":"LINEAMICRA","serialNumber":"MR001234","bleAuthToken":null}])";
  else if (path == "things")
    answer = R"([{"type":"CoffeeMachine","modelCode":"LINEAMICRA","serialNumber":"MR001234","name":"Micra",)"
             R"("bleAuthToken":")" + machine.token + R"("}])";
  else if (path == "dashboard") answer = cloudDashboard();
  else if (client->url.find("/command/") != std::string::npos) {
    client->status = cloud.commandStatus;
    answer = R"([{"id":"command","status":"Pending"}])";
    if (cloud.commandStatus == 200 && cloud.delivers && cloud.online) {
      if (path == "CoffeeMachineChangeMode") machine.on = client->body.find("BrewingMode") != std::string::npos;
      const size_t at = client->body.find("targetTemperature\":");
      if (at != std::string::npos)
        machine.targetDeciC = static_cast<unsigned>(std::stod(client->body.substr(at + 19)) * 10 + 0.5);
    }
  }
  esp_http_client_event_t event = {HTTP_EVENT_ON_HEADERS_COMPLETE, client, client->config.user_data, nullptr, 0};
  client->config.event_handler(&event);
  event = {HTTP_EVENT_ON_DATA, client, client->config.user_data, answer.data(), static_cast<int>(answer.size())};
  return client->config.event_handler(&event);
}

// The WebSocket: events queue up and arrive while the worker sleeps, as from
// the client's own task. At most one exists.
struct HostSocket {
  HostSocketHandler handler = nullptr;
  void *context = nullptr;
  bool open = false;
  std::string destination, subscription, lastPush;
};
inline HostSocket *hostSocket = nullptr;
inline std::deque<std::function<void()>> socketEvents;
inline void socketEvent(int event, std::string bytes = {}, uint8_t opcode = 1) {
  esp_websocket_event_data_t data = {};
  data.data_ptr = bytes.data();
  data.data_len = data.payload_len = static_cast<int>(bytes.size());
  data.fin = true;
  data.op_code = opcode;
  data.client = hostSocket;
  if (hostSocket != nullptr) hostSocket->handler(hostSocket->context, "", event, &data);
}
inline void pushDashboard(const std::string &json) {
  socketEvent(WEBSOCKET_EVENT_DATA, "MESSAGE\ndestination:" + hostSocket->destination + "\nsubscription:" +
              hostSocket->subscription + "\n\n" + json + std::string(1, '\0'));
}
esp_websocket_client_handle_t esp_websocket_client_init(const esp_websocket_client_config_t *) {
  assert(hostSocket == nullptr);
  return hostSocket = new HostSocket;
}
esp_err_t esp_websocket_register_events(esp_websocket_client_handle_t socket, int, HostSocketHandler handler, void *context) {
  socket->handler = handler;
  socket->context = context;
  return ESP_OK;
}
esp_err_t esp_websocket_client_start(esp_websocket_client_handle_t) {
  cloud.requests.push_back("WS");
  socketEvents.push_back([] {
    if (hostSocket == nullptr) return;
    hostSocket->open = cloud.reachable;
    socketEvent(cloud.reachable ? WEBSOCKET_EVENT_CONNECTED : WEBSOCKET_EVENT_ERROR);
  });
  return ESP_OK;
}
esp_err_t esp_websocket_client_stop(esp_websocket_client_handle_t) { return ESP_OK; }
esp_err_t esp_websocket_client_destroy(esp_websocket_client_handle_t socket) {
  delete socket;
  hostSocket = nullptr;
  socketEvents.clear();
  return ESP_OK;
}
int esp_websocket_client_send_text(esp_websocket_client_handle_t socket, const char *text, int length, TickType_t) {
  const std::string frame(text, static_cast<size_t>(length));
  const auto header = [&](const char *name) {
    const size_t at = frame.find(name) + std::strlen(name);
    return frame.substr(at, frame.find('\n', at) - at);
  };
  if (frame.rfind("CONNECT\n", 0) == 0)
    socketEvents.push_back([] { socketEvent(WEBSOCKET_EVENT_DATA, std::string("CONNECTED\nversion:1.2\n\n\0", 24)); });
  if (frame.rfind("SUBSCRIBE\n", 0) == 0) {
    socket->destination = header("destination:");
    socket->subscription = header("id:");
    socket->lastPush = cloudDashboard();
  }
  return length;
}
// Delivers what is due: a push when the cloud's view changed, a pong while
// the connection lives. A silent loss sends nothing at all.
inline void serviceSocket() {
  while (!socketEvents.empty()) {
    const auto event = socketEvents.front();
    socketEvents.pop_front();
    event();
  }
  if (hostSocket == nullptr || !hostSocket->open || !cloud.reachable) return;
  static uint64_t pongAt = 0;
  if (host::nowMs - pongAt >= 15000) {
    pongAt = host::nowMs;
    socketEvent(WEBSOCKET_EVENT_DATA, {}, 0xA);
  }
  if (!hostSocket->subscription.empty() && hostSocket->lastPush != cloudDashboard()) {
    hostSocket->lastPush = cloudDashboard();
    pushDashboard(hostSocket->lastPush);
  }
}

namespace openbrewbyweight {
struct LaMarzoccoServiceHarness {
  using Service = OpenBrewByWeightLaMarzoccoService;
  Service service;
  uint64_t stopAtMs = 0;
  uint32_t stepMs = 10;  // Longer for runs of hours.

  static void resetHost() {
    host::nowMs += 1000000;
    host::clockSynced = true;
    host::logs.clear();
    host::onWait = {};
    machine = {};
    cloud = {};
    persistence_host::reset();
    blesim::reset();
    firmwareModeRaw = static_cast<uint8_t>(FirmwareMode::FULL);
    for (auto *flag : {&outboundAcquisitionHeld, &outboundShotActive, &outboundRinseActive, &outboundDripActive, &outboundScaleConnected,
                       &outboundMaintenance, &outboundScaleSetup, &outboundBleQuiet}) flag->store(false);
    outboundFirmwareUpdateAtMs.store(0);
  }
  static LaMarzoccoPersistedSettings account(const char *serial = "MR001234") {
    LaMarzoccoPersistedSettings settings;
    std::strcpy(settings.username, "owner@example.com");
    std::strcpy(settings.password, "secret");
    std::memset(settings.installationPrivateKey, 1, sizeof(settings.installationPrivateKey));
    std::strcpy(settings.selectedSerial, serial);
    std::strcpy(settings.selectedName, "Micra");
    settings.options |= LA_MARZOCCO_POWER_ON_WITH_SCALE;
    settings.accountConfigured = true;
    assert(validLaMarzoccoSettings(settings));
    return settings;
  }
  ~LaMarzoccoServiceHarness() {
    service.stopWebSocket(true);
    service.releaseWorkBuffer();
    current = nullptr;
  }
  // Settings arrive before the worker starts, as at boot.
  void boot(const LaMarzoccoPersistedSettings &settings = account()) {
    current = this;
    service.publishConfig(settings, 1);
    assert(service.begin());
    network(true);
  }
  void network(bool wifi, bool setupNetwork = false) {
    service.publishNetworkState(wifi, setupNetwork, outboundShotActive.load(), false);
  }
  // Runs the real worker loop for this long.
  void run(uint32_t ms) {
    stopAtMs = host::nowMs + ms;
    try {
      service.taskLoop();
    } catch (const host::Idle &) {
    }
  }
  static inline LaMarzoccoServiceHarness *current = nullptr;
  LaMarzoccoStatus status() const { return service.currentStatus(); }
  // The next request has to renew the session first.
  void expireSession() { service.work_->accessTokenIssuedAtMs = millis() - la_marzocco_timing::kAccessTokenRefreshAgeMs; }
  bool idle() const { return !service.active_ && host::nowMs >= stopAtMs; }
};
}  // namespace openbrewbyweight

uint32_t ulTaskNotifyTake(int, TickType_t ticks) {
  auto *harness = openbrewbyweight::LaMarzoccoServiceHarness::current;
  assert(harness != nullptr);
  serviceSocket();
  blesim::pump();
  if (host::onWait) host::onWait();
  if (harness->idle()) throw host::Idle{};
  host::nowMs += std::min<uint64_t>(ticks, harness->stepMs);
  return 0;
}
