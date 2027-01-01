// The machine's own rinse, read from the cloud by the whole service: when the
// option is turned on, at boot and each time the machine turns on, never
// during a shot or a scale connection.
#include "la_marzocco_service_harness.h"

namespace openbrewbyweight {
static std::string rinseWidget = R"({"enabled":true,"enabledSupported":true,"timeSeconds":4.0,"timeSecondsMin":2,"timeSecondsMax":8,"timeSecondsStep":1})";
static std::string withRinse() {
  std::string json = machineDashboard(machine.on, machine.targetDeciC, cloud.online);
  return json.insert(json.find("\"widgets\":[") + 11, R"({"code":"CMRinseFlush","output":)" + rinseWidget + "},");
}

struct LaMarzoccoRinseTest : LaMarzoccoServiceHarness {
  explicit LaMarzoccoRinseTest(bool wanted, LaMarzoccoPersistedSettings settings = account()) {
    resetHost();
    cloud.meanwhile = blesim::pump;
    rinseWidget = R"({"enabled":true,"timeSeconds":4.0})";
    cloud.dashboard = withRinse;
    service.publishMachineRinse(wanted);
    boot(settings);
    stepMs = 50;
    run(30000);
    booted = requested("GET dashboard");
    cloud.requests.clear();
  }
  static LaMarzoccoPersistedSettings polling() {
    LaMarzoccoPersistedSettings settings = account();
    settings.connectionType = static_cast<uint8_t>(LaMarzoccoConnectionType::API);
    return settings;
  }
  bool rinses(MachineRinseState state, uint8_t deciS = 0) const {
    return status().rinse == MachineRinse{state, deciS};
  }
  // What the cloud answers from now on, without a push to say so.
  void quietly(const char *widget) {
    rinseWidget = widget;
    if (hostSocket != nullptr) hostSocket->lastPush = cloudDashboard();
  }
  unsigned booted = 0;

  static void bootReadsItOnce() {
    for (const auto &settings : {account(), polling()}) {
      LaMarzoccoRinseTest t(true, settings);
      assert(t.rinses(MachineRinseState::ON, 40) && t.booted == 1);
      assert(host::logged("La Marzocco machine rinse on time=4.0s") == 1);
      assert(!t.status().rinseChecking);
    }
  }

  static void turningItOnReadsIt() {
    for (const auto &settings : {account(), polling()}) {
      LaMarzoccoRinseTest t(false, settings);
      // Away from the polls an API connection makes anyway.
      for (int i = 0; i < 600 && settings.connectionType && requested("GET dashboard") == 0; ++i) t.run(100);
      cloud.requests.clear();
      t.quietly(R"({"enabled":false,"timeSeconds":4.0})");
      t.run(1000);
      assert(requested("GET dashboard") == 0);
      t.service.publishMachineRinse(true);
      assert(t.status().rinseChecking);
      t.run(3000);
      assert(requested("GET dashboard") == 1);
      assert(t.rinses(MachineRinseState::OFF) && !t.status().rinseChecking);
      t.service.publishMachineRinse(true);   // Any other setting saved: no news.
      t.service.publishMachineRinse(false);  // Turning it off asks nothing.
      t.run(3000);
      assert(requested("GET dashboard") == 1);
    }
  }

  static void itWaitsForShotsAndScales() {
    LaMarzoccoRinseTest t(false);
    for (auto *busy : {&outboundShotActive, &outboundRinseActive}) {
      busy->store(true);
      t.service.publishMachineRinse(true);
      t.run(25000);
      assert(requested("GET dashboard") == 0);
      assert(t.status().rinseChecking);  // Waiting its turn is not a failed read.
      busy->store(false);
      t.run(10000);
      assert(requested("GET dashboard") == 1);
      cloud.requests.clear();
      t.service.publishMachineRinse(false);
    }
    for (const bool wifi : {true, false}) {  // A scale connects, then there is no Wi-Fi.
      t.service.publishNetworkState(wifi, false, false, wifi);
      t.service.publishMachineRinse(true);
      t.run(25000);
      assert(requested("GET dashboard") == 0 && t.status().rinseChecking);
      t.network(true);
      t.run(10000);
      assert(requested("GET dashboard") == 1 && !t.status().rinseChecking);
      cloud.requests.clear();
      t.service.publishMachineRinse(false);
    }
  }

  static void aShotCutsTheReadShort() {
    LaMarzoccoRinseTest t(false);
    cloud.meanwhile = [] {
      blesim::pump();
      if (requested("GET dashboard") == 0) return;
      outboundScaleConnected.store(true);
      outboundShotActive.store(true);
    };
    t.service.publishMachineRinse(true);
    t.run(25000);
    assert(requested("GET dashboard") == 1 && t.status().rinseChecking);
    cloud.meanwhile = blesim::pump;
    outboundShotActive.store(false);
    t.run(10000);
    assert(requested("GET dashboard") == 2 && !t.status().rinseChecking);
  }

  static void eachTurnOnReadsIt() {
    for (const bool wanted : {true, false}) {
      LaMarzoccoRinseTest t(wanted);
      for (int time = 1; time <= 2; ++time) {
        machine.on = false;
        t.run(60000);
        cloud.requests.clear();
        machine.on = true;
        t.run(60000);
        assert(requested("GET dashboard") == (wanted ? 1U : 0U));
      }
    }
  }

  static void aPushNeedsNoRead() {
    LaMarzoccoRinseTest t(true);
    rinseWidget = R"({"enabled":true,"timeSeconds":6.0})";
    t.run(2000);
    assert(t.rinses(MachineRinseState::ON, 60) && requested("GET dashboard") == 0);
    rinseWidget = "null";
    t.run(2000);
    assert(t.rinses(MachineRinseState::UNKNOWN));
  }

  static void aCloudThatFailsEndsTheWait() {
    LaMarzoccoRinseTest t(false, polling());
    cloud.reachable = false;
    t.service.publishMachineRinse(true);
    t.run(25000);
    assert(!t.status().rinseChecking);
  }

  static void theCompanionReadsIt() {
    LaMarzoccoRinseTest t(false);
    t.service.companionLink(true, true);
    t.service.companionCredentials(t.service.companionOutbox().credentialsGeneration, true);
    t.service.companionUpstream({true, 7, 3000});
    uint32_t order = 0, handled = 0;
    unsigned refreshes = 0;
    const auto state = [&](LaMarzoccoCompanionStateKind kind) {
      cJSON *root = cJSON_Parse(withRinse().c_str());
      assert(t.service.companionState(kind, {7, order++}, root, t.service.companionIngress()));
      cJSON_Delete(root);
    };
    host::onWait = [&] {
      t.service.companionPing(true);
      const auto box = t.service.companionOutbox();
      if (box.commandId == 0 || box.commandId == handled) return;
      assert(box.commandOp == LaMarzoccoCompanionCommandOp::REFRESH);
      handled = box.commandId;
      ++refreshes;
      state(LaMarzoccoCompanionStateKind::READ);
      t.service.companionCommandResult(handled, true, 0);
    };
    for (int i = 0; i < 30 && t.service.companionRouteStatus().route != LaMarzoccoCompanionRoute::PENDING; ++i)
      t.run(1000);
    state(LaMarzoccoCompanionStateKind::FULL);
    t.run(10000);
    assert(t.service.companionRouteStatus().route == LaMarzoccoCompanionRoute::COMPANION);
    cloud.requests.clear();
    rinseWidget = R"({"enabled":true,"timeSeconds":5.0})";
    t.service.publishMachineRinse(true);
    t.run(10000);
    assert(refreshes == 1 && cloud.requests.empty());  // No HTTPS of our own.
    assert(t.rinses(MachineRinseState::ON, 50) && !t.status().rinseChecking);
    host::onWait = {};
  }

  static void withMachinePowerOffNothingIsKnown() {
    for (const char *widget : {R"({"enabled":true,"timeSeconds":4.0})", R"({"enabled":false,"timeSeconds":4.0})"}) {
      LaMarzoccoRinseTest t(true);
      t.quietly(widget);
      LaMarzoccoPersistedSettings settings = account();
      settings.options &= ~LA_MARZOCCO_OBSERVE_STATE;
      t.service.publishConfig(settings, 2);
      t.run(1000);
      assert(t.rinses(MachineRinseState::UNKNOWN) && !t.status().rinseChecking);
      t.service.publishConfig(account(), 3);
      t.run(10000);
      assert(!t.rinses(MachineRinseState::UNKNOWN));
    }
  }

  static void aRenewedSessionStillReadsIt() {
    LaMarzoccoRinseTest t(false, polling());
    t.quietly(R"({"enabled":true,"timeSeconds":5.0})");
    t.expireSession();
    cloud.requests.clear();
    t.service.publishMachineRinse(true);
    t.run(3000);
    assert(requested("POST refreshtoken") == 1 && requested("GET dashboard") == 1);
    assert(t.rinses(MachineRinseState::ON, 50) && !t.status().rinseChecking);
  }

  static void anOfflineMachineAnswersOnce() {
    LaMarzoccoRinseTest t(false);
    cloud.online = false;
    t.run(5000);
    cloud.requests.clear();
    t.quietly(R"({"enabled":true,"timeSeconds":5.0})");
    t.service.publishMachineRinse(true);
    t.run(40000);
    assert(requested("GET dashboard") == 1 && t.rinses(MachineRinseState::ON, 50));
    assert(t.status().error == LaMarzoccoError::NONE);
  }

  static void anotherMachineStartsUnknown() {
    LaMarzoccoRinseTest t(true);
    cloud.reachable = false;
    t.service.publishConfig(account("MR005678"), 2);
    assert(t.rinses(MachineRinseState::UNKNOWN));
  }
};
}  // namespace openbrewbyweight

int main() {
  using Test = openbrewbyweight::LaMarzoccoRinseTest;
  Test::bootReadsItOnce();
  Test::turningItOnReadsIt();
  Test::itWaitsForShotsAndScales();
  Test::aShotCutsTheReadShort();
  Test::eachTurnOnReadsIt();
  Test::aPushNeedsNoRead();
  Test::aCloudThatFailsEndsTheWait();
  Test::theCompanionReadsIt();
  Test::anotherMachineStartsUnknown();
  Test::anOfflineMachineAnswersOnce();
  Test::withMachinePowerOffNothingIsKnown();
  Test::aRenewedSessionStillReadsIt();
}
