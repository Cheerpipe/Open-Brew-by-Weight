#pragma once

// Wi-Fi station, SoftAP, scan and captive-portal DNS over esp_wifi, esp_netif
// and the default event loop. The network task makes every call; the event
// handler (default event loop task, core 0) and the DNS callback (lwIP task)
// touch only atomics and event-group bits. The driver is initialized once and
// never deinitialized: an empty mode stops the radio and keeps BLE
// coexistence intact. Failures reach the Web UI log with their esp_err_t.

#include <esp_wifi_types.h>
#include <stdint.h>

namespace openbrewbyweight::wifidrv {

// Station link, numbered as the status codes the Web UI log has always shown
// (wifiStatusName).
enum class StaLink : uint8_t {
  IDLE = 0,
  NO_SSID = 1,
  CONNECTED = 3,
  CONNECT_FAILED = 4,
  CONNECTION_LOST = 5,
  DISCONNECTED = 6,
  STOPPED = 254,
};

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
// network (all-channel scan, strongest BSS first) and the address, DHCP when
// address is null, then associates. No automatic reconnect.
bool staBegin();
bool staConnect(const char *ssid, const char *password, const StaticIpv4 *address);
void staDisconnect();
StaLink staLink();
inline bool staConnected() { return staLink() == StaLink::CONNECTED; }
// Last disconnect as packStaDisconnectDetail, cleared by the read and by staConnect.
int32_t takeStaDisconnectDetail();
int8_t staRssi();
bool staBssid(uint8_t bssid[6]);
void staIp(char text[16]);
void setHostname(const char *host);
uint8_t channel();

// SoftAP at address/24 whose DHCP leases offer the device as DNS server.
bool softApStart(const char *ssid, const char *password, const uint8_t address[4]);
void softApStop();
uint8_t softApStationCount();

// Active scan, 100-120 ms per channel. scanComplete returns SCAN_RUNNING,
// SCAN_FAILED or the number of records; scanNext pops them one by one.
int16_t scanStart();
int16_t scanComplete();
bool scanNext(wifi_ap_record_t &record);
void scanDelete();

// Answers every A/ANY query with address (TTL 60 s), other types with an
// empty answer, on UDP/53 from the lwIP task.
bool captiveDnsStart(const uint8_t address[4]);
void captiveDnsStop();

}  // namespace openbrewbyweight::wifidrv
