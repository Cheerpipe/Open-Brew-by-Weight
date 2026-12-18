// Replays recorded cloud dashboards through the machine service and compares
// every published status field with the recording in fixtures/. The recording
// is today's behavior: a difference is a change of what the cloud publishes.
// The WebSocket test's shims are reused as they are; its main() stays unused.
#define main() unusedMain = 0; void laMarzoccoWebSocketMain()
#include "la_marzocco_websocket_host_test.cpp"
#undef main

#include <fstream>
#include <sstream>

namespace openbrewbyweight {
struct LaMarzoccoStatusReplayTest {
  using Service = OpenBrewByWeightLaMarzoccoService;
  using Feed = LaMarzoccoWebSocketTest;
  static inline std::string recording;

  static constexpr const char *kFull = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMCoffeeBoiler","output":{"status":"HeatingUp","targetTemperature":94.5,"targetTemperatureMin":80,"targetTemperatureMax":100,"readyStartTime":1800000000000}},{"code":"CMSteamBoilerLevel","output":{"status":"Ready","enabled":true,"targetLevel":"Level2","readyStartTime":1800000100000}},{"code":"CMBackFlush","output":{"status":"Off"}}]})";
  static constexpr const char *kOn = R"({"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}}]})";
  static constexpr const char *kOff = R"({"widgets":[{"code":"CMMachineStatus","output":{"mode":"StandBy"}}]})";
  static constexpr const char *kEco = R"({"widgets":[{"code":"CMMachineStatus","output":{"mode":"EcoMode"}}]})";
  static constexpr const char *kNewMode = R"({"widgets":[{"code":"CMMachineStatus","output":{"mode":"Descaling"}}]})";
  static constexpr const char *kBoilers = R"({"widgets":[{"code":"CMCoffeeBoiler","output":{"status":"Ready","targetTemperature":93.0}},{"code":"CMSteamBoilerLevel","output":{"status":"Off","enabled":false,"targetLevel":"Level3"}}]})";
  static constexpr const char *kNoWater = R"({"widgets":[{"code":"CMCoffeeBoiler","output":{"status":"NoWater","targetTemperature":93.0}}]})";
  static constexpr const char *kOffline = R"({"connected":false,"widgets":[{"code":"CMMachineStatus","output":{"mode":"StandBy"}}]})";
  static constexpr const char *kOfflineOnly = R"({"connected":false,"widgets":[]})";
  static constexpr const char *kOnline = R"({"connected":true,"widgets":[{"code":"CMMachineStatus","output":{"mode":"StandBy"}}]})";
  static constexpr const char *kOnlineNoPower = R"({"connected":true,"widgets":[]})";
  static constexpr const char *kCleaning = R"({"widgets":[{"code":"CMMachineStatus","output":{"mode":"BrewingMode"}},{"code":"CMBackFlush","output":{"status":"Cleaning"}}]})";

  // One line per step: the published status, then the fence facts behind it.
  static void record(Service &service, const char *step) {
    const LaMarzoccoStatus s = service.currentStatus();
    const auto &f = service.observationFence_;
    const auto socket = service.websocketStatus(false);
    char line[640];
    const int length = std::snprintf(line, sizeof(line),
        "%s@%u: assumed=%u power=%u source=%u mode=%u quality=%u on=%d opt=%d%d fresh=%d"
        " sample=%u temperature=%u target=%d/%u range=%u-%u coffee=%u/%u steam=%u/%u level=%u switch=%u"
        " warming=%d phase=%u error=%u http=%u transport=%d/%d account=%d sta=%d ap=%d paused=%d%d"
        " identity=%u preset=%u/%u/%u/%u/%d%d"
        " | revisions=%u/%u/%u/%u epoch=%u offline=%d synchronized=%d trusted=%d%d%d retained=%d"
        " intent=%u socket=%u/%d known=%d%d cleaning=%u backflush=%d ready=%d\n",
        step, millis(), unsigned(s.assumedPower), unsigned(s.powerState), unsigned(s.powerSource),
        unsigned(s.observedMode), unsigned(s.quality), s.effectiveOn, s.optimisticOn, s.optimisticOff,
        s.connectionFreshness, s.sampleAtMs, s.temperatureAtMs, s.targetValid, s.targetDeciC,
        s.targetMinDeciC, s.targetMaxDeciC, unsigned(s.coffeeBoiler), s.coffeeReadyAtUtcSec,
        unsigned(s.steamBoiler), s.steamReadyAtUtcSec, unsigned(s.steamLevel), unsigned(s.steamSwitch),
        s.warmingSinceUtcSec != 0, unsigned(s.phase), unsigned(s.error), s.httpStatus,
        s.transportFailure, int(s.transportStatus), s.accountConfigured, s.staConnected, s.apActive,
        s.shotPaused, s.scalePaused, s.identityGeneration, s.requestedTargetDeciC, s.appliedTargetDeciC,
        unsigned(s.temperatureState), unsigned(s.temperatureError), s.temperatureCommandAccepted,
        s.temperatureRetryable, f.powerRevision, f.temperatureRevision, f.connectionRevision,
        f.onlineRevision, f.epoch, f.offline, f.synchronized, f.powerTrusted, f.temperatureTrusted,
        f.steamTrusted, retained(service.powerState_), service.powerState_.generation(),
        unsigned(socket.state), socket.subscribed, socket.machineConnectedKnown, socket.machineConnected,
        unsigned(socket.cleaning), service.backflush_.status().busy(), service.backflushReadyLocked());
    assert(length > 0 && length < static_cast<int>(sizeof(line)));
    recording += line;
  }
  static void push(Service &service, const char *step, const char *body) {
    now += 1000;
    Feed::deliver(service, Feed::observation(service, body));
    record(service, step);
  }
  static LaMarzoccoObservation request(Service &service, LaMarzoccoObservationSource source) {
    LaMarzoccoObservation update;
    update.source = source;
    update.stamp = service.observationFence_.stamp(service.identityGeneration_,
                                                   service.powerState_.generation());
    return update;
  }
  static void answer(Service &service, const char *step, LaMarzoccoObservation update, const char *body) {
    now += 1000;
    cJSON *root = cJSON_Parse(body);
    assert(decodeLaMarzoccoDashboard(root, update));
    cJSON_Delete(root);
    update.receivedAtMs = millis();
    {
      TaskLockGuard lock(service.mux_);
      (void)service.mergeReadLocked(update);
    }
    record(service, step);
  }
  static void read(Service &service, const char *step, const char *body,
                   LaMarzoccoObservationSource source = LaMarzoccoObservationSource::HTTP) {
    answer(service, step, request(service, source), body);
  }
  static void wait(Service &service, const char *step, uint32_t ms) {
    now += ms;
    record(service, step);
  }
  static void configure(Service &service, LaMarzoccoConnectionType type) {
    now = 1000;
    service.config_.accountConfigured = service.published_.accountConfigured = true;
    service.config_.connectionType = static_cast<uint8_t>(type);
    std::strcpy(service.config_.selectedSerial, "synthetic");
    service.published_.connectionFreshness = type == LaMarzoccoConnectionType::WEBSOCKET;
    service.staConnected_.store(true);
  }

  static void socketRoute() {
    Service service;
    configure(service, LaMarzoccoConnectionType::WEBSOCKET);
    record(service, "ws.start");
    service.serviceWebSocket();
    Feed::subscribe(service);
    record(service, "ws.subscribed");
    read(service, "ws.initial", kFull, LaMarzoccoObservationSource::HTTP_INITIAL);
    push(service, "ws.off", kOff);
    push(service, "ws.boilers", kBoilers);
    push(service, "ws.no_water", kNoWater);
    push(service, "ws.eco", kEco);
    push(service, "ws.new_mode", kNewMode);
    push(service, "ws.full", kFull);
    // A read that started before a push never replaces what the push said.
    const auto late = request(service, LaMarzoccoObservationSource::HTTP);
    push(service, "ws.off_before_read", kOff);
    answer(service, "ws.late_read", late, kFull);
    // A paddle wake shows ON until evidence of the same intent arrives.
    const auto stale = request(service, LaMarzoccoObservationSource::HTTP);
    assert(service.powerState_.notePhysicalStart(service.published_, true, true, ++now));
    record(service, "ws.wake");
    answer(service, "ws.wake_stale_read", stale, kOff);
    push(service, "ws.wake_confirmed", kOn);
    assert(service.powerState_.noteStandbyCommandAccepted(service.published_, true, ++now));
    record(service, "ws.standby_accepted");
    service.powerState_.noteCommandRefused(OptimisticDirection::OFF);
    record(service, "ws.standby_refused");
    push(service, "ws.cleaning", kCleaning);
    // The machine loses its own connection, with and without a power reading.
    push(service, "ws.offline", kOffline);
    push(service, "ws.offline_power_ignored", kOn);
    read(service, "ws.offline_read_ignored", kOn);
    wait(service, "ws.offline_14_min", 14 * 60000);
    push(service, "ws.online", kOnline);
    push(service, "ws.on", kOn);
    push(service, "ws.offline_again", kOfflineOnly);
    push(service, "ws.online_without_power", kOnlineNoPower);
    wait(service, "ws.unknown_after_15_min", 15 * 60000);
    push(service, "ws.known_again", kOn);
    // The controller loses the cloud, reconnects, and waits for evidence.
    const auto beforeLoss = request(service, LaMarzoccoObservationSource::HTTP);
    service.websocket_->failed.store(true);
    record(service, "ws.failed");
    service.serviceWebSocket();
    record(service, "ws.reconnecting");
    answer(service, "ws.read_from_before_the_loss", beforeLoss, kOff);
    if (!service.websocket_->client) {
      now = service.websocketStatus().retryAtMs;
      service.serviceWebSocket();
    }
    Feed::subscribe(service);
    record(service, "ws.resubscribed");
    read(service, "ws.recovered", kFull, LaMarzoccoObservationSource::HTTP_INITIAL);
    service.staConnected_.store(false);
    record(service, "ws.wifi_lost");
    service.stopWebSocket();
    record(service, "ws.stopped");
    wait(service, "ws.stopped_15_min", 15 * 60000);
    service.powerState_.notePhysicalEvidence(service.published_, true, millis());
    record(service, "ws.paddle_proves_on");
    service.stopWebSocket(true);
    delete service.work_;
  }

  static void apiRoute() {
    Service service;
    configure(service, LaMarzoccoConnectionType::API);
    record(service, "api.start");
    read(service, "api.first", kFull);
    read(service, "api.off", kOff);
    wait(service, "api.aged", la_marzocco_timing::kStateFreshnessMs);
    read(service, "api.on", kOn);
    LaMarzoccoStatus failed = service.published_;
    failed.transportStatus = -1;
    service.fail(failed, LaMarzoccoError::TRANSPORT);
    record(service, "api.failed");
    wait(service, "api.failed_15_min", 15 * 60000);
    read(service, "api.recovered", kBoilers);
    read(service, "api.recovered_on", kOn);
    read(service, "api.offline", kOffline);
    read(service, "api.online", kOnline);
    read(service, "api.unsupported", kNewMode);
  }

  static void companionRoute() {
    Service service;
    now = 1000;
    Feed::direct(service);
    Feed::link(service);
    Feed::route(service, kFull);
    record(service, "companion.full");
    const auto frame = [&](const char *step, LaMarzoccoCompanionStateKind kind, const char *body) {
      now += 1000;
      assert(Feed::frame(service, kind, body));
      record(service, step);
    };
    frame("companion.off", LaMarzoccoCompanionStateKind::PUSH, kOff);
    frame("companion.boilers", LaMarzoccoCompanionStateKind::PUSH, kBoilers);
    frame("companion.read_on", LaMarzoccoCompanionStateKind::READ, kOn);
    frame("companion.offline", LaMarzoccoCompanionStateKind::PUSH, kOffline);
    frame("companion.online", LaMarzoccoCompanionStateKind::PUSH, kOnline);
    service.companionUpstream({false, 7, 3000});
    record(service, "companion.upstream_lost");
    service.companionUpstream({true, 7, 3000});
    record(service, "companion.upstream_back");
    frame("companion.full_again", LaMarzoccoCompanionStateKind::FULL, kFull);
    service.companionLink(false, false);
    record(service, "companion.link_lost");
    (void)service.serviceCompanion();
    record(service, "companion.direct_again");
    wait(service, "companion.lost_15_min", 15 * 60000);
    Feed::finish(service);
  }
};
}  // namespace openbrewbyweight

int main() {
  openbrewbyweight::initJsonParser();
  using Replay = openbrewbyweight::LaMarzoccoStatusReplayTest;
  Replay::socketRoute();
  Replay::apiRoute();
  Replay::companionRoute();
  std::stringstream expected;
  expected << std::ifstream(LA_MARZOCCO_STATUS_REPLAY).rdbuf();
  if (expected.str() == Replay::recording) return 0;
  std::ofstream("la_marzocco_status_replay.actual.txt") << Replay::recording;
  std::istringstream wanted(expected.str()), actual(Replay::recording);
  std::string before, after;
  while (std::getline(actual, after)) {
    if (!std::getline(wanted, before)) before.clear();
    if (before != after) std::fprintf(stderr, "- %s\n+ %s\n", before.c_str(), after.c_str());
  }
  return 1;
}
