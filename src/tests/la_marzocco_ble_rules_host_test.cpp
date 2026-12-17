// How the rules of the machine's Bluetooth act together. They are written here
// once, apart from the firmware's own code, and checked over the whole service:
// in every combination of conditions, and while these change at any moment.
#include "la_marzocco_service_harness.h"

#include <bit>
#include <random>

// An assertion that tells the conditions it failed under.
#define RULE(condition) \
  do { \
    if (!(condition)) { \
      std::fprintf(stderr, "%s", LaMarzoccoBleRulesTest::story.c_str()); \
      for (const std::string &line : host::logs) std::fprintf(stderr, "  %s\n", line.c_str()); \
      assert(condition); \
    } \
  } while (false)

namespace openbrewbyweight {
enum class Scale : uint8_t { ABSENT, CONNECTING, CONNECTED };
enum class Cycle : uint8_t { NONE, SHOT, DRIP, RINSE };  // The drip: waiting for the final weight.

struct Conditions {
  bool wifi = true, internet = true, setupNetwork = false;
  bool fallback = true, token = true, address = true;
  bool maintenance = false, updating = false, released = false;
  Scale scale = Scale::ABSENT;
  Cycle cycle = Cycle::NONE;
  bool hadScale = false;  // The shot or rinse under way, at any time.

  std::string text() const {
    char line[240];
    std::snprintf(line, sizeof(line), "wifi=%d internet=%d setup=%d fallback=%d token=%d address=%d maintenance=%d updating=%d released=%d "
                "scale=%u cycle=%u hadScale=%d\n", wifi, internet, setupNetwork, fallback, token, address, maintenance,
                updating, released, static_cast<unsigned>(scale), static_cast<unsigned>(cycle), hadScale);
    return line;
  }

  // The rules.
  bool cloud() const { return wifi && internet && !setupNetwork; }
  // A shot or rinse with a scale leaves the radio to the scale until it ends.
  bool silent() const { return cycle != Cycle::NONE && hadScale; }
  // What closes an open link, whatever the cloud does.
  bool mayHoldLink() const { return fallback && token && address && !released && !updating && !silent(); }
  // Nothing new starts while a scale connects or in maintenance.
  bool mayAct() const { return mayHoldLink() && scale != Scale::CONNECTING && !maintenance; }
  bool mayOpen() const { return mayAct() && !setupNetwork; }
  // No shot or rinse, with or without a scale, ever sees the machine change.
  bool mayOrder() const { return mayAct() && (cycle == Cycle::NONE || cycle == Cycle::DRIP); }
  bool listens() const { return fallback && !address && !silent(); }
};

struct LaMarzoccoBleRulesTest : LaMarzoccoServiceHarness {
  static inline std::string story;  // What was done, told when a rule is broken.
  Conditions now;
  LaMarzoccoPersistedSettings settings;
  uint32_t generation = 1;
  size_t seen = 0;                // Radio calls already checked.
  uint64_t noticedAtMs = 0;       // The worker's first pass under the present conditions: the cloud may hold it 3 s.
  uint64_t checkedAtMs = 0, releasedAtMs = 0;
  uint64_t cloudMs = 0;  // Since the cloud is up, the time it was let connect.
  bool reopening = false;         // Opened for a shot that interrupted a link: also with the setup network.
  bool offAtStart = false;        // When the present conditions began, like the next.
  unsigned cloudOrdersAtStart = 0;

  LaMarzoccoBleRulesTest() {
    resetHost();
    story.clear();
    cloud.meanwhile = blesim::pump;
    settings = account();
    settings.options |= LA_MARZOCCO_APPLY_MACHINE_SETTINGS;
    boot(settings);
    stepMs = 250;
    restoreRecord();
    service.publishManualPower(true);
    run(10000);
    cloudMs = 100000;
    checkedAtMs = host::nowMs;
    seen = blesim::calls.size();
    host::onWait = [this] { check(); };
  }
  ~LaMarzoccoBleRulesTest() { host::onWait = {}; }

  void restoreRecord() {
    TaskLockGuard lock(service.mux_);
    std::memset(service.bleRecord_.token, 0, sizeof(service.bleRecord_.token));
    if (now.token) std::strcpy(service.bleRecord_.token, machine.token.c_str());
    service.bleRecord_.address = {};
    if (now.address) service.bleRecord_.address = {{1, 2, 3, 4, 5, 6}, 0, 1};
  }
  // Everything the firmware is told, as each owner tells it.
  void become(Conditions next) {
    next.hadScale = next.cycle != Cycle::NONE &&
        (next.scale == Scale::CONNECTED || (now.cycle != Cycle::NONE && now.hadScale));
    const Conditions before = now;
    story += std::to_string(host::nowMs) + " " + next.text();
    if (next.silent() && blesim::link.connected) reopening = true;
    now = next;
    if (now.updating) reopening = false;
    cloud.reachable = now.wifi && now.internet;
    outboundScaleConnected.store(now.scale == Scale::CONNECTED);
    outboundAcquisitionHeld.store(now.scale == Scale::CONNECTING);
    outboundMaintenance.store(now.maintenance);
    outboundFirmwareUpdateAtMs.store(now.updating ? millis() : 0);
    outboundRinseActive.store(now.cycle == Cycle::RINSE);
    outboundDripActive.store(now.cycle == Cycle::DRIP);
    outboundShotActive.store(now.cycle == Cycle::SHOT);
    if (before.fallback != now.fallback) assert(service.setBleFallback(now.fallback));
    if (before.token != now.token || before.address != now.address) {  // Only another machine takes them away.
      if (!now.token || !now.address) {
        settings.username[0] = settings.username[0] == 'o' ? 'O' : 'o';
        service.publishConfig(settings, ++generation);
      }
      restoreRecord();
    }
    if (now.released && !before.released) {
      service.requestBleRelease();
      releasedAtMs = host::nowMs;
    }
    if (!now.released && before.released) service.bleReleased_ = false;  // Its five minutes are over.
    service.publishNetworkState(now.wifi && !now.setupNetwork, now.setupNetwork, now.cycle == Cycle::SHOT,
                                now.scale == Scale::CONNECTING);
    noticedAtMs = 0;
    offAtStart = service.powerOff_.load();
    cloudOrdersAtStart = requested("POST CoffeeMachineChangeMode");
  }
  // After every pass of the worker. Conditions change only between passes, so
  // each call was made under the present ones.
  void check() {
    const bool cloudPaused = now.cycle == Cycle::SHOT || now.scale == Scale::CONNECTING || now.maintenance;
    cloudMs = !now.cloud() ? 0 : cloudPaused ? cloudMs : cloudMs + host::nowMs - checkedAtMs;
    checkedAtMs = host::nowMs;
    if (now.updating) outboundFirmwareUpdateAtMs.store(millis());
    for (; seen < blesim::calls.size(); ++seen) {
      const std::string &call = blesim::calls[seen];
      if (call == "terminate" || call == "cancel" || call == "find") continue;
      if (call == "connect") {
        RULE(now.mayAct() && (!now.setupNetwork || reopening));
        // Only for a cloud that is down, or that came back a moment ago.
        RULE(cloudMs < 100000);
      }
      if (call == "write order") RULE(now.mayOrder());
      // The pass that notices may still end the step under way, but not in a
      // shot with a scale or an update.
      RULE(now.mayHoldLink() || (noticedAtMs == 0 && !now.silent() && !now.updating));
    }
    if (noticedAtMs == 0) noticedAtMs = host::nowMs;
    const bool settled = host::nowMs - noticedAtMs >= 500;
    if (settled && blesim::link.connected) reopening = false;
    if (settled && !now.mayHoldLink()) RULE(!blesim::link.connected && !blesim::link.attempting);
    if (settled) RULE((blesim::subscriber != nullptr) == now.listens());
    if (now.cycle == Cycle::SHOT) {
      // Nothing switches the machine, over the cloud either, and it is on for
      // as long as a shot with a scale lasts. A rinse only frees Bluetooth.
      RULE(requested("POST CoffeeMachineChangeMode") == cloudOrdersAtStart);
      RULE(now.scale != Scale::CONNECTED || offAtStart || !service.powerOff_.load());
    }
  }
  bool bluetooth() const {
    return blesim::link.connected && service.routePolicy_.route() == LaMarzoccoRoute::BLUETOOTH &&
        status().powerSource == LaMarzoccoObservationSource::BLUETOOTH &&
        status().quality == LaMarzoccoObservationQuality::CURRENT;
  }
  bool order(bool on) {
    LaMarzoccoRequest request;
    request.type = on ? LaMarzoccoRequestType::SET_POWER_ON : LaMarzoccoRequestType::SET_STANDBY;
    request.origin = LaMarzoccoRequestOrigin::MANUAL;
    return service.queue(request);
  }
  bool preset(uint16_t deciC) {
    LaMarzoccoRequest request;
    request.type = LaMarzoccoRequestType::APPLY_MACHINE_SETTINGS;
    request.presetId = 1;
    request.targetDeciC = deciC;
    request.configGeneration = generation;
    return service.queue(request);
  }
  // Whatever happened before, an outage with nothing in the way ends on
  // Bluetooth, and the return of the cloud ends it.
  void recovers() {
    Conditions outage;
    outage.wifi = false;
    become(outage);
    run(100000);
    RULE(bluetooth());
    become({});
    run(150000);
    RULE(!blesim::link.connected && service.routePolicy_.route() == LaMarzoccoRoute::CLOUD);
  }

  // Of the eight conditions up to `most` at once, in every phase of the scale
  // and the paddle.
  static std::vector<Conditions> combinations(int most) {
    std::vector<Conditions> all;
    for (unsigned bits = 0; bits < 256; ++bits)
      for (const Scale scale : {Scale::ABSENT, Scale::CONNECTING, Scale::CONNECTED})
        for (const Cycle cycle : {Cycle::NONE, Cycle::SHOT, Cycle::DRIP, Cycle::RINSE}) {
          if (std::popcount(bits) > most) continue;
          Conditions one;
          const auto bit = [bits](unsigned index) { return (bits >> index & 1U) != 0; };
          one.wifi = one.internet = bit(0);
          one.setupNetwork = bit(1);
          one.fallback = !bit(2);
          one.token = !bit(3);
          one.address = !bit(4);
          one.maintenance = bit(5);
          one.updating = bit(6);
          one.released = bit(7);
          one.scale = scale;
          one.cycle = cycle;
          all.push_back(one);
        }
    return all;
  }
  // The cloud is lost under every combination: whether a link opens, and
  // whether a command that waits is carried.
  static void whetherItOpens() {
    unsigned opened = 0;
    for (const Conditions &conditions : combinations(8)) {
      LaMarzoccoBleRulesTest t;
      const size_t before = blesim::calls.size();
      t.become(conditions);
      t.run(60000);
      const bool opens = t.now.mayOpen() && !t.now.cloud();
      RULE(blesim::link.connected == opens && (opens || blesim::calls.size() == before));
      RULE(!opens || t.bluetooth());
      opened += opens;
      if (!conditions.cloud()) {
        const bool accepted = t.order(false);
        t.run(20000);
        RULE(machine.on == !(accepted && opens && t.now.mayOrder()));
      }
    }
    RULE(opened != 0);
  }
  // The link is open when the combination begins: whether it stays, whether
  // the machine is still read and ordered, and that it always recovers.
  static void whetherItStays() {
    for (const Conditions &conditions : combinations(3)) {
      LaMarzoccoBleRulesTest t;
      Conditions outage;
      outage.wifi = false;
      t.become(outage);
      t.run(60000);
      RULE(t.bluetooth());
      t.become(conditions);
      t.run(1000);
      RULE(t.now.mayHoldLink() || !blesim::link.connected);
      const unsigned reads = blesim::called("write setting");
      t.run(40000);
      if (!conditions.cloud()) {
        RULE(blesim::link.connected == t.now.mayHoldLink());
        RULE((blesim::called("write setting") > reads) == t.now.mayAct());
        const bool accepted = t.order(false);
        t.run(20000);
        RULE(machine.on == !(accepted && t.now.mayOrder()));
      }
      machine.on = true;
      t.recovers();
    }
  }
  // A shot begins at every moment of a link's life, from the loss of the cloud
  // to the first readings and an order under way, with and without a scale.
  static void aCycleAtAnyMoment() {
    for (const Scale scale : {Scale::ABSENT, Scale::CONNECTED})
      for (const Cycle cycle : {Cycle::SHOT, Cycle::RINSE})
        for (const bool ordering : {false, true})
          for (uint32_t after = ordering ? 0 : 19000; after < (ordering ? 2500 : 27000); after += 170) {
            LaMarzoccoBleRulesTest t;
            t.stepMs = 10;
            Conditions next;
            next.wifi = false;
            t.become(next);
            if (ordering) {
              t.run(40000);
              RULE(t.bluetooth() && t.order(false));
            }
            t.run(after);
            const unsigned orders = blesim::called("write order");
            next.cycle = cycle;
            next.scale = scale;
            t.become(next);
            t.run(30000);
            RULE(blesim::called("write order") == orders && blesim::link.connected == (scale == Scale::ABSENT));
            if (cycle == Cycle::SHOT) {  // The scale is lost, and comes back, in the middle.
              next.scale = scale == Scale::ABSENT ? Scale::CONNECTED : Scale::ABSENT;
              t.become(next);
              t.run(5000);
              RULE(!blesim::link.connected);
              next.cycle = Cycle::DRIP;  // Not before the final weight either.
              t.become(next);
              t.run(5000);
              RULE(!blesim::link.connected);
            }
            next.cycle = Cycle::NONE;
            t.become(next);
            t.run(40000);
            RULE(t.bluetooth());
          }
  }
  static void anUpdateAtAnyMoment() {
    for (uint32_t after = 19000; after < 24000; after += 40) {
      LaMarzoccoBleRulesTest t;
      t.stepMs = 10;
      Conditions next;
      next.wifi = false;
      t.become(next);
      t.run(after);
      next.updating = true;
      t.become(next);
      t.run(2000);
    }
  }
  // Conditions change one after another, at any moment, with commands between.
  static void anythingAtAnyMoment() {
    unsigned links = 0, orders = 0, silences = 0;
    for (unsigned seed = 1; seed <= 100; ++seed) {
      std::mt19937 random(seed);
      const auto upTo = [&random](unsigned limit) { return static_cast<unsigned>(random() % limit); };
      LaMarzoccoBleRulesTest t;
      t.stepMs = 50;
      for (unsigned change = 0; change < 60; ++change) {
        Conditions next = t.now;
        if (upTo(4) == 0) {  // Often back to a plain outage, where most of it happens.
          next = {};
          next.wifi = false;
          next.cycle = t.now.cycle;
          next.scale = t.now.scale;
          if (next.cycle != Cycle::NONE && upTo(2) == 0) next.cycle = Cycle::NONE;
          if (next.scale == Scale::CONNECTING) next.scale = Scale::CONNECTED;
        } else switch (upTo(16)) {
          case 0: case 1: next.wifi = !next.wifi; break;
          case 2: next.internet = !next.internet; break;
          case 3: next.setupNetwork = !next.setupNetwork && !next.wifi; break;
          case 4: next.fallback = !next.fallback; break;
          case 5: next.token = next.address = !next.address; break;
          case 6: next.maintenance = !next.maintenance; break;
          case 7: next.updating = !next.updating; break;
          case 8: next.released = !t.now.released; break;
          case 9: case 10: next.scale = static_cast<Scale>(upTo(3)); break;
          case 11: case 12:
            next.cycle = next.cycle == Cycle::NONE ? (upTo(2) != 0 ? Cycle::SHOT : Cycle::RINSE)
                : next.cycle == Cycle::SHOT ? Cycle::DRIP : Cycle::NONE;
            break;
          case 13: (void)t.preset(static_cast<uint16_t>(900 + upTo(100))); break;
          default: (void)t.order(upTo(2) != 0);
        }
        if (next.wifi) next.setupNetwork = false;
        if (t.now.released && host::nowMs - t.releasedAtMs > la_marzocco_timing::kBleReleaseMs - 120000) next.released = false;
        t.become(next);
        silences += t.now.silent();
        t.run(upTo(3) == 0 ? upTo(60000) : upTo(3000));
      }
      links += blesim::called("connect");
      orders += blesim::called("write order");
      machine.on = true;
      t.recovers();
    }
    RULE(links > 500 && orders > 100 && silences > 800);  // It did exercise them.
  }
};
}  // namespace openbrewbyweight

int main() {
  using Test = openbrewbyweight::LaMarzoccoBleRulesTest;
  Test::whetherItOpens();
  Test::whetherItStays();
  Test::aCycleAtAnyMoment();
  Test::anUpdateAtAnyMoment();
  Test::anythingAtAnyMoment();
}
