#pragma once

// Wi-Fi station, SoftAP, scan and captive-portal DNS over esp_wifi, esp_netif
// and the default event loop. The network task makes every call; the event
// handler (default event loop task, core 0) and the DNS callback (lwIP task)
// touch only atomics and event-group bits. The driver is initialized once and
// never deinitialized: an empty mode stops the radio and keeps BLE
// coexistence intact. Failures reach the Web UI log with their esp_err_t.

#include "OpenBrewByWeightNetworkTypes.h"

#include <esp_wifi_types.h>
#include <stdint.h>

namespace openbrewbyweight::wifidrv {

using StaLink = openbrewbyweight::StaLink;

struct StaticIpv4 {
  uint8_t ip[4];
  uint8_t gateway[4];
  uint8_t netmask[4];
  uint8_t dns1[4];
  uint8_t dns2[4];
};

constexpr int16_t SCAN_RUNNING = -1;
constexpr int16_t SCAN_FAILED = -2;

// WIFI_MODE_NULL stops the radio; any other mode starts it.
bool setMode(wifi_mode_t mode);
wifi_mode_t mode();

// Station: staBegin enables it and waits for STA_START; staConnect sets the
// network and the address, DHCP when address is null, then associates with
// that access point only, or with the strongest of an all-channel scan when ap
// is null. No automatic reconnect. staDisconnect also ends staJoining().
struct StaAccessPoint {
  const uint8_t (&bssid)[6];
  uint8_t channel;
};
bool staBegin();
bool staConnect(const char *ssid, const char *password, const StaticIpv4 *address,
                const StaAccessPoint *ap);
void staDisconnect();
bool staJoining();  // since staBegin, until an IP address or staDisconnect
// The 802.11 reason of a failed staConnect with an access point, once; 0: none.
// The link stays DISCONNECTED until staJoinFailed publishes that reason.
uint8_t takeStaJoinFailure();
void staJoinFailed(uint8_t reason);
StaLink staLink();
inline bool staConnected() { return staLink() == StaLink::CONNECTED; }
// Last disconnect as packStaDisconnectDetail, cleared by the read and by staConnect.
int32_t takeStaDisconnectDetail();
// The associated access point as the driver last heard it; no radio traffic.
bool staAccessPoint(wifi_ap_record_t &record);
bool staBssid(uint8_t bssid[6]);
void staIp(char text[16]);
void setHostname(const char *host);
uint8_t channel();

// SoftAP at address/24 whose DHCP leases offer the device as DNS server.
bool softApStart(const char *ssid, const char *password, const uint8_t address[4]);
void softApStop();
uint8_t softApStationCount();

// Active scan, 100-120 ms per channel, of one network and channel when they're
// given. scanComplete returns SCAN_RUNNING, SCAN_FAILED or the number of
// records; scanNext pops them one by one.
int16_t scanStart(const char *ssid = nullptr, uint8_t channel = 0);
int16_t scanComplete();
bool scanNext(wifi_ap_record_t &record);
void scanDelete();

// Answers every A/ANY query with address (TTL 60 s), other types with an
// empty answer, on UDP/53 from the lwIP task.
bool captiveDnsStart(const uint8_t address[4]);
void captiveDnsStop();

}  // namespace openbrewbyweight::wifidrv
