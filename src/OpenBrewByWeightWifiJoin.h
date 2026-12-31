#pragma once

// Which access point the station joins when several share the network's name
// (docs/STATE_MACHINES.md#choosing-the-access-point). One search can miss the
// near one on a busy channel or while Bluetooth has the radio, and the station
// then stays with the far one until its link drops. Pure rules: the network
// task searches, joins and logs.

#include <algorithm>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace openbrewbyweight {

constexpr int8_t WIFI_JOIN_GOOD_DBM = -75;  // LINK_SIGNAL_RECOVERED_DBM
constexpr uint8_t WIFI_JOIN_SEARCHES = 2;
constexpr uint8_t WIFI_JOIN_LOOKS = 5;  // at the usual access point's channel
constexpr uint32_t WIFI_JOIN_LOOK_EVERY_MS = 400;
constexpr uint8_t WIFI_JOIN_FIRST_TRIES = 2;  // the strongest; the others get one
constexpr uint8_t WIFI_JOIN_CHOICES = 3;      // access points tried in one attempt
constexpr size_t WIFI_JOIN_CANDIDATES = 8;

// The last access point that joined with a good signal.
struct WifiUsualAp {
  char ssid[33] = {};
  uint8_t bssid[6] = {};
  uint8_t channel = 0;  // 0: none yet
};

struct WifiCandidate {
  uint8_t bssid[6] = {};
  uint8_t channel = 0;
  int8_t rssi = 0;    // the best of this attempt
  uint8_t seen = 0;   // the last search or look that heard it, from 1
  uint8_t tries = 0;  // failed
  uint8_t reason = 0;  // 802.11 reason of the last failure
};

enum class WifiJoinStep : uint8_t {
  IDLE,
  SEARCH,  // every channel
  LOOK,    // the usual access point's channel
  JOIN,    // target()
  DRIVER,  // nothing seen: the driver searches and joins by itself, as for a hidden name
  FAILED,
};

class WifiJoin {
 public:
  void begin(const WifiUsualAp &usual, const char *ssid) {
    const bool nothingBefore = nothingSeen_;
    *this = WifiJoin{};
    // While the router is off, a retry costs one search instead of seven.
    brief_ = nothingBefore;
    if (strncmp(usual.ssid, ssid, sizeof(usual.ssid)) == 0) usual_ = usual;
    step_ = WifiJoinStep::SEARCH;
  }
  void cancel() { step_ = WifiJoinStep::IDLE; }

  void heard(const uint8_t (&bssid)[6], uint8_t channel, int8_t rssi) {
    WifiCandidate *found = find(bssid);
    if (found == nullptr) {
      if (count_ < WIFI_JOIN_CANDIDATES) {
        found = &candidates_[count_++];
      } else {
        found = std::min_element(candidates_, candidates_ + count_, weaker);
        if (found->rssi >= rssi) return;
      }
      *found = WifiCandidate{};
      std::copy(std::begin(bssid), std::end(bssid), found->bssid);
      found->rssi = rssi;
    }
    found->channel = channel;
    found->rssi = std::max(found->rssi, rssi);
    found->seen = static_cast<uint8_t>(round() + 1);
  }

  // The search or look in progress ended.
  void searched() {
    ++(step_ == WifiJoinStep::LOOK ? looks_ : searches_);
    const WifiCandidate *const best = next();
    if (!brief_ || best != nullptr) {
      if (usualMissing() && looks_ < WIFI_JOIN_LOOKS) {
        step_ = WifiJoinStep::LOOK;
        return;
      }
      if ((best == nullptr || best->rssi < WIFI_JOIN_GOOD_DBM) && searches_ < WIFI_JOIN_SEARCHES) {
        step_ = WifiJoinStep::SEARCH;
        return;
      }
    }
    nothingSeen_ = best == nullptr;
    choose();
    if (nothingSeen_) step_ = WifiJoinStep::DRIVER;
  }

  // The join in progress failed.
  void failed(uint8_t reason) {
    if (step_ != WifiJoinStep::JOIN) {
      step_ = WifiJoinStep::FAILED;
      return;
    }
    WifiCandidate &tried = candidates_[target_];
    ++tried.tries;
    tried.reason = reason;
    if (choice_ > 1 || tried.tries >= WIFI_JOIN_FIRST_TRIES) choose();
  }

  WifiJoinStep step() const { return step_; }
  bool active() const { return step_ != WifiJoinStep::IDLE && step_ != WifiJoinStep::FAILED; }
  bool searching() const { return step_ == WifiJoinStep::SEARCH || step_ == WifiJoinStep::LOOK; }
  const WifiCandidate &target() const { return candidates_[target_]; }
  uint8_t choice() const { return choice_; }  // 1: the strongest
  uint8_t round() const { return static_cast<uint8_t>(searches_ + looks_); }
  uint8_t searches() const { return searches_; }
  uint8_t looks() const { return looks_; }
  size_t count() const { return count_; }
  const WifiCandidate &candidate(size_t index) const { return candidates_[index]; }
  const WifiUsualAp &usual() const { return usual_; }
  const WifiCandidate *usualSeen() const {
    return const_cast<WifiJoin *>(this)->find(usual_.bssid);
  }
  bool usualMissing() const { return usual_.channel != 0 && usualSeen() == nullptr; }

 private:
  static bool weaker(const WifiCandidate &a, const WifiCandidate &b) { return a.rssi < b.rssi; }
  WifiCandidate *find(const uint8_t (&bssid)[6]) {
    WifiCandidate *const end = candidates_ + count_;
    WifiCandidate *const found = std::find_if(candidates_, end, [&](const WifiCandidate &each) {
      return memcmp(each.bssid, bssid, sizeof(bssid)) == 0;
    });
    return found == end ? nullptr : found;
  }
  // The strongest that hasn't failed.
  const WifiCandidate *next() const {
    const WifiCandidate *best = nullptr;
    for (size_t i = 0; i < count_; ++i)
      if (candidates_[i].tries == 0 && (best == nullptr || weaker(*best, candidates_[i])))
        best = &candidates_[i];
    return best;
  }
  void choose() {
    const WifiCandidate *const best = choice_ < WIFI_JOIN_CHOICES ? next() : nullptr;
    step_ = best == nullptr ? WifiJoinStep::FAILED : WifiJoinStep::JOIN;
    if (best == nullptr) return;
    target_ = static_cast<uint8_t>(best - candidates_);
    ++choice_;
  }

  WifiCandidate candidates_[WIFI_JOIN_CANDIDATES] = {};
  WifiUsualAp usual_;
  WifiJoinStep step_ = WifiJoinStep::IDLE;
  uint8_t count_ = 0, searches_ = 0, looks_ = 0, target_ = 0, choice_ = 0;
  bool brief_ = false, nothingSeen_ = false;
};

}  // namespace openbrewbyweight
