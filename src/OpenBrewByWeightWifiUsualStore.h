#pragma once

// The access point the station usually joins, in flash: one NVS blob
// (`wifi_ap`) of its own, written only when it changes. Never part of the
// settings, so no backup or export carries it; a factory reset erases it and an
// OTA update keeps it. Callers pass a stack copy: flash I/O must not read PSRAM.

#include "OpenBrewByWeightPersistence.h"
#include "OpenBrewByWeightWebAccess.h"
#include "OpenBrewByWeightWifiJoin.h"

namespace openbrewbyweight {

constexpr const char *WIFI_USUAL_AP_KEY = "wifi_ap";
constexpr uint32_t WIFI_USUAL_AP_MAGIC = 0x57415032U;  // "WAP2"

struct WifiUsualApStored {
  uint32_t magic = WIFI_USUAL_AP_MAGIC;
  WifiUsualAp ap;
  uint32_t checksum = 0;
};
static_assert(sizeof(WifiUsualApStored) == 52, "wifi_ap blob layout changed");

inline uint32_t wifiUsualApChecksum(const WifiUsualApStored &stored) {
  return webAccessFnv(&stored, offsetof(WifiUsualApStored, checksum));
}

inline bool validWifiUsualApStored(const WifiUsualApStored &stored) {
  return stored.magic == WIFI_USUAL_AP_MAGIC && stored.ap.channel >= 1 && stored.ap.channel <= 14 &&
         memchr(stored.ap.ssid, '\0', sizeof(stored.ap.ssid)) != nullptr &&
         stored.checksum == wifiUsualApChecksum(stored);
}

#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST) || defined(OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST)
// None when it's missing or damaged.
inline WifiUsualAp loadWifiUsualAp() {
  WifiUsualApStored stored;
  return loadSettingsBlob(NvsSubsystem::SETTINGS, WIFI_USUAL_AP_KEY, stored,
                          validWifiUsualApStored) == SettingsBlobLoad::LOADED
             ? stored.ap : WifiUsualAp{};
}

inline bool saveWifiUsualAp(const WifiUsualAp &ap) {
  if (ap.channel == 0) return eraseSettingsNvsKey(NvsSubsystem::SETTINGS, WIFI_USUAL_AP_KEY);
  WifiUsualApStored stored;
  stored.ap = ap;
  stored.checksum = wifiUsualApChecksum(stored);
  return saveSettingsBlob(NvsSubsystem::SETTINGS, WIFI_USUAL_AP_KEY, stored);
}
#endif

}  // namespace openbrewbyweight
