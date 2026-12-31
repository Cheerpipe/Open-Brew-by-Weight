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
constexpr size_t WIFI_JOIN_CANDIDATES = 8;
constexpr uint8_t WIFI_USUAL_MISSES = 3;  // links in a row without it, then it's forgotten

// The strongest access point that joined with a good signal.
struct WifiUsualAp {
  char ssid[33] = {};
  uint8_t bssid[6] = {};
  uint8_t channel = 0;  // 0: none yet
  uint8_t missed = 0;   // links in a row that didn't hear it
  uint8_t reserved[3] = {};  // no padding: compared and stored as bytes
};

struct WifiCandidate {
  uint8_t bssid[6] = {};
  uint8_t channel = 0;
  int8_t rssi = 0;    // the best of this attempt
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

  // What to look for next time, now that this attempt joined that one: missing
  // once, or refusing the join, isn't a reason to forget the usual one.
  void remember(WifiUsualAp &usual, const WifiUsualAp &joined, int8_t rssi) const {
    const bool good = rssi >= WIFI_JOIN_GOOD_DBM;
    if (usual_.channel == 0) {
      if (good) usual = joined;
    } else if (memcmp(joined.bssid, usual_.bssid, sizeof(joined.bssid)) == 0) {
      usual = joined;
    } else if (!usualHeard_) {
      if (++usual.missed >= WIFI_USUAL_MISSES) usual = good ? joined : WifiUsualAp{};
    } else if (good && choice_ == 1) {
      usual = joined;
    } else {
      usual = usual_;
      usual.missed = 0;
    }
  }

  // The station has its address: the next link starts with the whole sequence.
  void joined() { *this = WifiJoin{}; }

  void heard(const uint8_t (&bssid)[6], uint8_t channel, int8_t rssi) {
    // Even when the list is full of stronger ones: it isn't missing.
    if (memcmp(usual_.bssid, bssid, sizeof(bssid)) == 0) {
      usualHeard_ = true;
      usual_.channel = channel;
    }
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
      // Without a usual one, nothing tells that a stronger one is missing.
      if ((best == nullptr || best->rssi < WIFI_JOIN_GOOD_DBM || usual_.channel == 0) &&
          searches_ < WIFI_JOIN_SEARCHES) {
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
  uint8_t searches() const { return searches_; }
  uint8_t looks() const { return looks_; }
  size_t count() const { return count_; }
  const WifiCandidate &candidate(size_t index) const { return candidates_[index]; }
  const WifiUsualAp &usual() const { return usual_; }
  bool usualMissing() const { return usual_.channel != 0 && !usualHeard_; }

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
    const WifiCandidate *const best = next();
    step_ = best == nullptr ? WifiJoinStep::FAILED : WifiJoinStep::JOIN;
    if (best == nullptr) return;
    target_ = static_cast<uint8_t>(best - candidates_);
    ++choice_;
  }

  WifiCandidate candidates_[WIFI_JOIN_CANDIDATES] = {};
  WifiUsualAp usual_;
  WifiJoinStep step_ = WifiJoinStep::IDLE;
  uint8_t count_ = 0, searches_ = 0, looks_ = 0, target_ = 0, choice_ = 0;
  bool brief_ = false, nothingSeen_ = false, usualHeard_ = false;
};

}  // namespace openbrewbyweight
