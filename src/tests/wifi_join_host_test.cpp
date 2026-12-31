// Which access point the station joins when several share the network's name.

#include "../OpenBrewByWeightLinkAudit.h"
#include "../OpenBrewByWeightWifiJoin.h"

#include <cstdlib>
#include <iostream>

#define CHECK(condition) do { if (!(condition)) { \
  std::cerr << __func__ << ':' << __LINE__ << ": " << #condition << '\n'; \
  std::exit(EXIT_FAILURE); \
} } while (false)

using namespace openbrewbyweight;

namespace {

using Step = WifiJoinStep;
const uint8_t kNear[6] = {0x92, 0x83, 0xC4, 0xA7, 0x7C, 0x43};
const uint8_t kFar[6] = {0x92, 0x83, 0xC4, 0xAA, 0x32, 0xCA};
const uint8_t kThird[6] = {1, 2, 3, 4, 5, 6};
const uint8_t kFourth[6] = {1, 2, 3, 4, 5, 7};
static_assert(WIFI_JOIN_GOOD_DBM == LINK_SIGNAL_RECOVERED_DBM);

WifiUsualAp near() {
  WifiUsualAp usual;
  strcpy(usual.ssid, "Home");
  memcpy(usual.bssid, kNear, sizeof(kNear));
  usual.channel = 3;
  return usual;
}
bool on(const WifiJoin &join, const uint8_t (&bssid)[6]) {
  return join.step() == Step::JOIN && memcmp(join.target().bssid, bssid, 6) == 0;
}

void theStrongestAfterOneSearch() {
  WifiJoin join;
  join.begin(near(), "Home");
  CHECK(join.step() == Step::SEARCH && join.searching());
  join.heard(kFar, 8, -86);
  join.heard(kNear, 3, -59);
  join.searched();
  CHECK(on(join, kNear) && join.choice() == 1 && join.searches() == 1 && join.looks() == 0);
  // The usual one isn't preferred over a stronger one.
  join.begin(near(), "Home");
  join.heard(kNear, 3, -70);
  join.heard(kFar, 8, -50);
  join.searched();
  CHECK(on(join, kFar));
}

// What happened after installing 2.9.13: the near one didn't answer in time.
void theUsualOneIsLookedForOnItsChannel() {
  WifiJoin join;
  join.begin(near(), "Home");
  join.heard(kFar, 8, -86);
  join.searched();
  CHECK(join.step() == Step::LOOK && join.usualMissing());
  join.searched();
  CHECK(join.step() == Step::LOOK);
  join.heard(kNear, 3, -59);
  join.searched();
  CHECK(on(join, kNear) && join.looks() == 2 && join.searches() == 1);
  // Even with another good one around: it may be much closer.
  join.begin(near(), "Home");
  join.heard(kFar, 8, -74);
  join.searched();
  CHECK(join.step() == Step::LOOK);
  for (int look = 0; look < WIFI_JOIN_LOOKS; ++look) join.searched();
  CHECK(on(join, kFar) && join.searches() == 1);
}

void aWeakOneNeedsASecondSearch() {
  WifiJoin join;
  join.begin(WifiUsualAp{}, "Home");
  join.heard(kFar, 8, -76);
  join.searched();
  CHECK(join.step() == Step::SEARCH);  // No usual one to look for.
  join.heard(kThird, 1, -80);
  join.searched();
  CHECK(on(join, kFar) && join.searches() == 2);
  // The usual one never came back: both searches, then the best there is.
  join.begin(near(), "Home");
  join.heard(kFar, 8, -86);
  for (int round = 0; round < 1 + WIFI_JOIN_LOOKS; ++round) {
    CHECK(join.searching());
    join.searched();
  }
  CHECK(join.step() == Step::SEARCH);
  join.searched();
  CHECK(on(join, kFar) && join.usualMissing() && join.looks() == WIFI_JOIN_LOOKS);
}

void theStrongestIsTriedTwiceBeforeAnother() {
  WifiJoin join;
  join.begin(near(), "Home");
  join.heard(kNear, 3, -59);
  join.heard(kFar, 8, -86);
  join.heard(kThird, 1, -80);
  join.heard(kFourth, 1, -90);
  join.searched();
  join.failed(2);
  CHECK(on(join, kNear) && join.target().tries == 1);
  join.failed(204);
  CHECK(on(join, kThird) && join.choice() == 2);
  CHECK(join.candidate(0).tries == 2 && join.candidate(0).reason == 204);
  join.failed(2);
  CHECK(on(join, kFar) && join.choice() == 3);
  join.failed(2);
  CHECK(on(join, kFourth) && join.choice() == 4);  // As the driver did: every one it heard.
  join.failed(2);
  CHECK(join.step() == Step::FAILED && !join.active());
  // The next attempt starts clean.
  join.begin(near(), "Home");
  CHECK(join.count() == 0 && join.choice() == 0 && join.searches() == 0);
}

void nothingHeardLeavesItToTheDriver() {
  WifiJoin join;
  join.begin(near(), "Home");
  for (int round = 0; round < WIFI_JOIN_SEARCHES + WIFI_JOIN_LOOKS; ++round) {
    CHECK(join.searching());
    join.searched();
  }
  CHECK(join.step() == Step::DRIVER);
  join.failed(201);
  CHECK(join.step() == Step::FAILED);
  // While the router is off, each retry is short.
  join.begin(near(), "Home");
  join.searched();
  CHECK(join.step() == Step::DRIVER);
  // Once something answers, the search is thorough again.
  join.begin(near(), "Home");
  join.heard(kFar, 8, -86);
  join.searched();
  CHECK(join.step() == Step::LOOK);
  // And after a link: the next loss isn't part of that outage.
  for (const bool linked : {false, true}) {
    join.begin(near(), "Home");
    while (join.searching()) join.searched();
    CHECK(join.step() == Step::DRIVER);
    if (linked) join.joined();
    join.begin(near(), "Home");
    join.searched();
    CHECK(join.step() == (linked ? Step::LOOK : Step::DRIVER));
  }
}

WifiUsualAp ap(const uint8_t (&bssid)[6], uint8_t channel) {
  WifiUsualAp joined = near();
  memcpy(joined.bssid, bssid, sizeof(bssid));
  joined.channel = channel;
  return joined;
}
bool same(const WifiUsualAp &a, const WifiUsualAp &b) { return memcmp(&a, &b, sizeof(a)) == 0; }

// Joins the far one without hearing the usual one.
void missTheUsualOne(WifiUsualAp &usual, int8_t rssi) {
  WifiJoin join;
  join.begin(usual, "Home");
  join.heard(kFar, 8, rssi);
  while (join.searching()) join.searched();
  join.remember(usual, ap(kFar, 8), rssi);
}

void threeMissesInARowForgetTheUsualOne() {
  WifiUsualAp usual = near();
  for (uint8_t missed = 1; missed < WIFI_USUAL_MISSES; ++missed) {
    missTheUsualOne(usual, -60);
    CHECK(usual.channel == 3 && usual.missed == missed);
  }
  missTheUsualOne(usual, -60);
  CHECK(same(usual, ap(kFar, 8)));
  // A weak one doesn't take its place, and nothing is looked for any more.
  usual = near();
  for (int miss = 0; miss < WIFI_USUAL_MISSES; ++miss) missTheUsualOne(usual, -86);
  CHECK(same(usual, WifiUsualAp{}));
  // Hearing it starts the count again, even if it's weak or found by the driver.
  usual = near();
  missTheUsualOne(usual, -60);
  WifiJoin join;
  join.begin(usual, "Home");
  join.remember(usual, near(), -80);
  CHECK(same(usual, near()));
}

void whatElseKeepsOrReplacesTheUsualOne() {
  // It was heard, on another channel now, and refused the join: still the one to look for.
  WifiUsualAp usual = near();
  usual.missed = 2;
  WifiJoin join;
  join.begin(usual, "Home");
  join.heard(kNear, 6, -59);
  join.heard(kFar, 8, -70);
  join.searched();
  join.failed(204);
  join.failed(204);
  CHECK(on(join, kFar));
  join.remember(usual, ap(kFar, 8), -70);
  CHECK(same(usual, ap(kNear, 6)));
  // A stronger one was heard next to it.
  join.begin(usual, "Home");
  join.heard(kNear, 6, -70);
  join.heard(kFar, 8, -50);
  join.searched();
  join.remember(usual, ap(kFar, 8), -50);
  CHECK(same(usual, ap(kFar, 8)));
  // A weak one on another network leaves this network's alone; a good one doesn't.
  WifiUsualAp other = ap(kThird, 1);
  strcpy(other.ssid, "Other");
  join.begin(usual, "Other");
  join.remember(usual, other, -80);
  CHECK(same(usual, ap(kFar, 8)));
  join.remember(usual, other, -60);
  CHECK(same(usual, other));
}

void anotherNetworkHasNoUsualOne() {
  WifiJoin join;
  join.begin(near(), "Other");
  CHECK(join.usual().channel == 0);
  join.heard(kFar, 8, -60);
  join.searched();
  CHECK(join.step() == Step::SEARCH);  // A stronger one may be missing.
  join.searched();
  CHECK(on(join, kFar) && join.searches() == 2);
  join.cancel();
  CHECK(!join.active() && !join.searching());
}

void theStrongestFitInTheList() {
  WifiJoin join;
  join.begin(WifiUsualAp{}, "Home");
  for (uint8_t i = 0; i < 20; ++i) {
    const uint8_t bssid[6] = {i, 0, 0, 0, 0, 1};
    join.heard(bssid, 1, static_cast<int8_t>(-90 + i));
  }
  join.heard(kFar, 1, -95);
  CHECK(join.count() == WIFI_JOIN_CANDIDATES);
  join.searched();
  join.searched();
  CHECK(join.target().bssid[0] == 19 && join.target().rssi == -71);
  // The usual one, too weak for the list, was heard all the same.
  join.begin(near(), "Home");
  for (uint8_t i = 0; i < WIFI_JOIN_CANDIDATES; ++i) {
    const uint8_t bssid[6] = {i, 0, 0, 0, 0, 1};
    join.heard(bssid, 1, -60);
  }
  join.heard(kNear, 3, -90);
  join.searched();
  CHECK(!join.usualMissing() && join.step() == Step::JOIN && join.target().rssi == -60);
}

}  // namespace

int main() {
  theStrongestAfterOneSearch();
  theUsualOneIsLookedForOnItsChannel();
  aWeakOneNeedsASecondSearch();
  theStrongestIsTriedTwiceBeforeAnother();
  nothingHeardLeavesItToTheDriver();
  threeMissesInARowForgetTheUsualOne();
  whatElseKeepsOrReplacesTheUsualOne();
  anotherNetworkHasNoUsualOne();
  theStrongestFitInTheList();
  return 0;
}
