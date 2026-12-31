// The network task's side of choosing the access point
// (network/OpenBrewByWeightWifiChoice.inc) against a scripted radio: whose
// records it reads, how long it waits, and rows that are true and fit the Web
// UI log. The rest of the network class is a stand-in; the rules have their own
// test (wifi_join_host_test).

#include "OpenBrewByWeightLinkAudit.h"
#include "OpenBrewByWeightWifiJoin.h"

#include <cstdarg>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#define CHECK(condition) do { if (!(condition)) { \
  std::cerr << __func__ << ':' << __LINE__ << ": " << #condition << '\n'; \
  for (const std::string &row : openbrewbyweight::rows) std::cerr << "  " << row << '\n'; \
  std::exit(EXIT_FAILURE); \
} } while (false)

enum wifi_auth_mode_t { WIFI_AUTH_OPEN = 0, WIFI_AUTH_WPA_PSK = 2, WIFI_AUTH_WPA2_PSK = 3 };
struct wifi_ap_record_t {
  uint8_t bssid[6];
  uint8_t ssid[33];
  uint8_t primary;
  int8_t rssi;
  wifi_auth_mode_t authmode;
};
int scanStops = 0;
int esp_wifi_scan_stop() { return ++scanStops; }

namespace openbrewbyweight {

std::vector<std::string> rows;
uint32_t clockMs = 0;
uint32_t millis() { return clockMs; }

void serialTraceCategory(LogLevel, DebugCategory, const char *message) { rows.emplace_back(message); }
void serialTraceCategoryf(LogLevel, DebugCategory, const char *format, ...) {
  char text[512];
  va_list arguments;
  va_start(arguments, format);
  vsnprintf(text, sizeof(text), format, arguments);
  va_end(arguments);
  rows.emplace_back(text);
}
void formatWifiMac(const uint8_t mac[6], char *output, size_t capacity) {
  snprintf(output, capacity, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3],
           mac[4], mac[5]);
}

WifiUsualAp flash;
WifiUsualAp loadWifiUsualAp() { return flash; }
bool saveWifiUsualAp(const WifiUsualAp &ap) {
  flash = ap;
  return true;
}

// One radio: a scan holds it until it's done or stopped.
namespace wifidrv {
struct StaticIpv4 { uint8_t ip[4], gateway[4], netmask[4], dns1[4], dns2[4]; };
struct StaAccessPoint { const uint8_t (&bssid)[6]; uint8_t channel; };
constexpr int16_t SCAN_RUNNING = -1, SCAN_FAILED = -2;
bool joining = false, connected = false, scanning = false, done = false;
uint8_t failure = 0, published = 0, connects = 0;
std::string scanned;
std::vector<wifi_ap_record_t> records;

int16_t scanStart(const char *ssid, uint8_t) {
  if (scanning) return SCAN_RUNNING;
  scanning = true;
  done = false;
  scanned = ssid;
  return SCAN_RUNNING;
}
int16_t scanComplete() {
  return done ? static_cast<int16_t>(records.size()) : scanning ? SCAN_RUNNING : SCAN_FAILED;
}
bool scanNext(wifi_ap_record_t &record) {
  if (records.empty()) return false;
  record = records.front();
  records.erase(records.begin());
  return true;
}
void scanDelete() {
  scanning = done = false;
  records.clear();
}
void finishScan(std::vector<wifi_ap_record_t> found) {
  scanning = false;
  done = true;
  records = std::move(found);
}
bool staJoining() { return joining; }
bool staConnected() { return connected; }
void staDisconnect() { joining = false; }
bool staConnect(const char *, const char *, const StaticIpv4 *, const StaAccessPoint *) {
  ++connects;
  return true;
}
uint8_t takeStaJoinFailure() { return std::exchange(failure, uint8_t(0)); }
void staJoinFailed(uint8_t reason) {
  published = reason;
  joining = false;
}
}  // namespace wifidrv

enum class StaState : uint8_t { CONNECTING, DISCONNECTED };
enum class HeapLifecycleResult : uint8_t { FAILURE };
struct NetworkSettingsSnapshot {
  bool staOpen = false;
  uint8_t staIpMode = 0;
  char staSsid[WIFI_SSID_CAPACITY] = "Home";
  char staPassword[65] = "password";
  uint8_t staIp[4] = {}, staNetmask[4] = {}, staGateway[4] = {}, staDns1[4] = {}, staDns2[4] = {};
};

class OpenBrewByWeightNetwork {
 public:
  static constexpr uint32_t STA_SEARCH_TIMEOUT_MS = 5000;
  static constexpr uint32_t STA_LOOK_TIMEOUT_MS = 1000;
  void startStaJoin(const char *ssid);
  void stopStaSearch();
  void serviceStaJoin();
  void finishStaSearch(uint32_t now);
  void startStaJoinStep(uint32_t now);
  bool associateStation(const wifidrv::StaAccessPoint *ap);
  void logStaChoice(const wifi_ap_record_t &ap, uint32_t now);
  void saveUsualAp();
  NetworkSettingsSnapshot networkSettingsSnapshot() const { return settings; }
  void setStaState(StaState) {}
  void finishOwnedHeapLifecycle(int, HeapLifecycleResult) {}

  // As beginStationConnect does.
  void begin(const char *ssid) {
    strcpy(settings.staSsid, ssid);
    staConnectStartedAtMs_ = clockMs;
    wifidrv::joining = true;
    startStaJoin(ssid);
  }

  NetworkSettingsSnapshot settings;
  WifiJoin staJoin_;
  WifiUsualAp staUsualAp_;
  bool staUsualApLoaded_ = false, staUsualApUnsaved_ = false, staSearchRunning_ = false;
  uint32_t staJoinStepAtMs_ = 0, staConnectStartedAtMs_ = 0;
  int wifiHeap_ = 0;
  std::atomic<bool> scaleHuntRfActive_{true};
};

#include "network/OpenBrewByWeightWifiChoice.inc"

}  // namespace openbrewbyweight

using namespace openbrewbyweight;

namespace {

wifi_ap_record_t record(uint8_t id, uint8_t channel, int8_t rssi,
                        wifi_auth_mode_t security = WIFI_AUTH_WPA2_PSK) {
  wifi_ap_record_t ap = {};
  std::fill(std::begin(ap.bssid), std::end(ap.bssid), id);
  strcpy(reinterpret_cast<char *>(ap.ssid), "Home");
  ap.primary = channel;
  ap.rssi = rssi;
  ap.authmode = security;
  return ap;
}

size_t rowsWith(const char *text) {
  return static_cast<size_t>(std::count_if(rows.begin(), rows.end(), [&](const std::string &row) {
    return row.find(text) != std::string::npos;
  }));
}

// A clean radio and log, with an access point on channel 14 as the usual one.
OpenBrewByWeightNetwork fresh(bool withUsual) {
  rows.clear();
  wifidrv::scanDelete();
  wifidrv::connected = false;
  wifidrv::failure = wifidrv::published = wifidrv::connects = 0;
  scanStops = 0;
  flash = WifiUsualAp{};
  if (withUsual) {
    strcpy(flash.ssid, "Home");
    std::fill(std::begin(flash.bssid), std::end(flash.bssid), uint8_t(0xEE));
    flash.channel = 14;
  }
  return OpenBrewByWeightNetwork{};
}

void pass(OpenBrewByWeightNetwork &network, uint32_t afterMs = 50) {
  clockMs += afterMs;
  network.serviceStaJoin();
}

// Someone picks another network while the old one is being searched: the new
// attempt must not take the old network's access points for its own.
void aNewAttemptStopsTheOldSearch() {
  OpenBrewByWeightNetwork network = fresh(false);
  network.begin("Old");
  CHECK(wifidrv::scanned == "Old");
  network.begin("Home");
  CHECK(scanStops == 1 && wifidrv::scanned == "Home");
  // The same when the attempt ends: nothing is left on the radio.
  wifidrv::staDisconnect();
  pass(network);
  CHECK(scanStops == 2 && !wifidrv::scanning && !network.staJoin_.active());
  CHECK(rowsWith("stopped while searching") == 1);
}

// Searches that never end still leave most of the 20 s of an onboarding attempt.
void aStuckRadioDoesNotEatTheAttempt() {
  OpenBrewByWeightNetwork network = fresh(true);
  const uint32_t startedAtMs = clockMs;
  network.begin("Home");
  while (network.staJoin_.searching()) pass(network);
  CHECK(network.staJoin_.step() == WifiJoinStep::DRIVER && wifidrv::connects == 1);
  CHECK(clockMs - startedAtMs < 16000 && rowsWith("failed in") == 7);
  // The router is off: the driver's own rows end this attempt.
  wifidrv::staDisconnect();
  pass(network);
  CHECK(rowsWith("stopped while") == 0 && !network.staJoin_.active());
}

void looksAreSpacedAndEveryRowFits() {
  OpenBrewByWeightNetwork network = fresh(true);
  clockMs = 1000;
  network.begin("Home");
  std::vector<wifi_ap_record_t> many;
  for (uint8_t i = 0; i < 12; ++i) many.push_back(record(i + 1, 13, static_cast<int8_t>(-100 - i)));
  many.push_back(record(0xEE, 14, -128, WIFI_AUTH_WPA_PSK));
  wifidrv::finishScan(many);
  pass(network, 1500);
  // Eight rows and the usual one's, however many share the name.
  CHECK(rowsWith("heard ch") == WIFI_JOIN_CANDIDATES + 1);
  CHECK(rowsWith("the usual one, its security doesn't match") == 1);
  CHECK(network.staJoin_.step() == WifiJoinStep::LOOK && wifidrv::scanning);
  wifidrv::finishScan({});
  pass(network, 120);
  CHECK(!wifidrv::scanning);
  pass(network, 200);
  CHECK(!wifidrv::scanning);
  pass(network, 100);
  CHECK(wifidrv::scanning);
  while (network.staJoin_.searching()) {
    if (wifidrv::scanning) wifidrv::finishScan({});
    pass(network);
  }
  CHECK(network.staJoin_.step() == WifiJoinStep::JOIN && wifidrv::connects == 1);
  // Two failures of the strongest, then the next one joins.
  for (int i = 0; i < 2; ++i) {
    wifidrv::failure = 204;
    pass(network, 20000);
  }
  CHECK(wifidrv::connects == 3 && network.staJoin_.choice() == 2 && wifidrv::published == 0);
  clockMs = 60999;
  network.logStaChoice(record(2, 13, -101), clockMs);
  CHECK(rows.end()[-2] == "Wi-Fi choice: ch 13 at -101 dBm, ch 13 at -100 dBm was stronger and failed "
                       "2 times, reason=204 handshake timeout, 59999 ms");
  CHECK(network.staUsualAp_.channel == 14 && network.staUsualAp_.missed == 1);
  while (network.staJoin_.active()) {
    wifidrv::failure = 204;
    pass(network, 1000);
  }
  CHECK(wifidrv::published == 204 && rowsWith("tried 8 access points, none joined") == 1);
  for (const std::string &row : rows) CHECK(row.size() < DEBUG_EVENT_TEXT_CAPACITY);
}

void aGoodOneIsRememberedOnce() {
  OpenBrewByWeightNetwork network = fresh(false);
  network.begin("Home");
  wifidrv::finishScan({record(7, 3, -59), record(8, 8, -86)});
  pass(network);
  CHECK(network.staJoin_.step() == WifiJoinStep::SEARCH);  // None yet: twice.
  wifidrv::finishScan({});
  pass(network);
  CHECK(network.staJoin_.step() == WifiJoinStep::JOIN && network.staJoin_.target().channel == 3);
  network.logStaChoice(record(7, 3, -58), clockMs);
  CHECK(network.staUsualApUnsaved_ && rowsWith("the strongest of 2") == 1);
  network.saveUsualAp();
  CHECK(flash.channel == 3 && flash.bssid[0] == 7 && strcmp(flash.ssid, "Home") == 0);
  network.logStaChoice(record(7, 3, -60), clockMs);
  CHECK(!network.staUsualApUnsaved_);  // No second write.
  // An address renewed without an attempt says nothing about the others.
  network.staJoin_.joined();
  network.logStaChoice(record(8, 8, -60), clockMs);
  CHECK(!network.staUsualApUnsaved_ && network.staUsualAp_.channel == 3);
}

// The count survives restarts, and each link says where it stands.
void aMissingOneIsForgottenAtTheThirdLink() {
  (void)fresh(true);
  for (int link = 1; link <= WIFI_USUAL_MISSES; ++link) {
    OpenBrewByWeightNetwork network;
    network.begin("Home");
    while (network.staJoin_.searching()) {
      if (wifidrv::scanning) wifidrv::finishScan({record(8, 8, -86)});
      pass(network);
    }
    network.logStaChoice(record(8, 8, -86), clockMs);
    CHECK(network.staUsualApUnsaved_);
    network.saveUsualAp();
    CHECK(flash.missed == link % WIFI_USUAL_MISSES);
  }
  CHECK(flash.channel == 0 && rowsWith("is missing, 1 of 3") == 1 &&
        rowsWith("is missing, 2 of 3") == 1 && rowsWith("ch 14, was missing 3 times in a row") == 1);
  CHECK(rowsWith("as the usual access point") == 0);
  for (const std::string &row : rows) CHECK(row.size() < DEBUG_EVENT_TEXT_CAPACITY);
}

}  // namespace

int main() {
  aNewAttemptStopsTheOldSearch();
  aStuckRadioDoesNotEatTheAttempt();
  looksAreSpacedAndEveryRowFits();
  aGoodOneIsRememberedOnce();
  aMissingOneIsForgottenAtTheThirdLink();
  return 0;
}
