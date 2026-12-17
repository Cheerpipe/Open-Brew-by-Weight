#pragma once

// Which route keeps the machine's state and carries its commands. Pure: the
// service supplies the facts and acts on the answer.

#include <cstdint>

#include "OpenBrewByWeightLaMarzoccoTiming.h"

namespace openbrewbyweight {

enum class LaMarzoccoRoute : uint8_t {
  CLOUD,
  WAITING,    // The cloud was just lost and may come back.
  BLUETOOTH,
  NONE        // Neither works, or Bluetooth has not read the state yet.
};

inline const char *laMarzoccoRouteName(LaMarzoccoRoute route) {
  static constexpr const char *names[] = {"cloud", "waiting", "bluetooth", "none"};
  return names[static_cast<uint8_t>(route)];
}

struct LaMarzoccoRouteFacts {
  bool usable = false;         // Bluetooth is allowed, and the token and address are known.
  bool observing = false;      // Show power state: without it only commands need a link.
  bool cloudDelivers = false;  // Directly or through the companion.
  bool cloudPaused = false;    // A shot, a scale connection or maintenance: not a loss.
  bool wifi = false;
  bool commandWaiting = false;
  bool commandBlocked = false;  // Its cloud attempt did not get through.
  bool ordering = false;        // Bluetooth is carrying a command: it ends there.
  bool bleCurrent = false;      // The link is ready and its reading is fresh.
  bool stateReturned = false;   // The published state is the cloud's again.
};

class LaMarzoccoRoutePolicy {
 public:
  LaMarzoccoRoute update(const LaMarzoccoRouteFacts &facts, uint32_t now) {
    const uint32_t elapsed = now - updatedAtMs_;
    updatedAtMs_ = now;
    wifiSeen_ = wifiSeen_ || facts.wifi;
    if (facts.cloudDelivers) {
      steadyMs_ = delivered_ ? saturated(steadyMs_, elapsed) : 0;
      lostMs_ = 0;
    } else {
      steadyMs_ = 0;
      if (!delivered_ && !facts.cloudPaused) lostMs_ = saturated(lostMs_, elapsed);
    }
    delivered_ = facts.cloudDelivers;
    const bool held = held_;
    held_ = facts.usable && holds(facts);
    read_ = held_ && ((held && read_) || facts.bleCurrent);
    if (facts.cloudDelivers && (!held_ || facts.stateReturned)) return route_ = LaMarzoccoRoute::CLOUD;
    if (held_) return route_ = facts.bleCurrent ? LaMarzoccoRoute::BLUETOOTH : LaMarzoccoRoute::NONE;
    return route_ = facts.usable && lostMs_ < lossLimitMs() ? LaMarzoccoRoute::WAITING : LaMarzoccoRoute::NONE;
  }

  LaMarzoccoRoute route() const { return route_; }
  bool wantsLink() const { return held_; }
  // Whether a waiting command goes over the link, after update() with the same facts.
  bool carriesCommands(const LaMarzoccoRouteFacts &facts) const {
    return held_ && (facts.ordering || (route_ != LaMarzoccoRoute::CLOUD &&
                                        (facts.bleCurrent || cloudCannotCarry(facts))));
  }

 private:
  static bool cloudCannotCarry(const LaMarzoccoRouteFacts &facts) { return !facts.wifi || facts.commandBlocked; }
  static uint32_t saturated(uint32_t total, uint32_t elapsed) {
    return elapsed > UINT32_MAX - total ? UINT32_MAX : total + elapsed;
  }
  // A start without Wi-Fi tries before the setup network opens.
  uint32_t lossLimitMs() const {
    return wifiSeen_ ? la_marzocco_timing::kCloudLossMs : la_marzocco_timing::kOfflineStartMs;
  }
  // The one place that decides how long the link is held: from the loss of the
  // cloud until it has the state back and has been steady, so a connection that
  // comes and goes does not alternate routes.
  bool holds(const LaMarzoccoRouteFacts &facts) const {
    if (held_ && facts.ordering) return true;
    if (!facts.observing && !facts.commandWaiting) return false;
    if (facts.cloudDelivers)
      return held_ && read_ && !(facts.stateReturned && steadyMs_ >= la_marzocco_timing::kCloudSteadyMs);
    return held_ || lostMs_ >= lossLimitMs() ||
        (facts.commandWaiting && cloudCannotCarry(facts));
  }

  uint32_t updatedAtMs_ = 0;
  uint32_t lostMs_ = 0;
  uint32_t steadyMs_ = 0;
  LaMarzoccoRoute route_ = LaMarzoccoRoute::NONE;
  bool delivered_ = false;
  bool wifiSeen_ = false;
  bool held_ = false;
  bool read_ = false;  // The held link has read the state at least once.
};

}  // namespace openbrewbyweight
