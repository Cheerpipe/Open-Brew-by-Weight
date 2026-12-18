#include "OpenBrewByWeightWifiDriver.h"

#include "OpenBrewByWeightDomain.h"

#include <atomic>
#include <dhcpserver/dhcpserver.h>
#include <esp_event.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <esp_netif.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <lwip/def.h>
#include <lwip/priv/tcpip_priv.h>
#include <lwip/udp.h>
#include <stdio.h>
#include <string.h>

namespace openbrewbyweight::wifidrv {
namespace {

constexpr const char *TAG = "obbw.wifi";
constexpr EventBits_t STA_STARTED = BIT0;
constexpr EventBits_t AP_STARTED = BIT1;
constexpr EventBits_t SCANNING = BIT2;
constexpr EventBits_t SCAN_DONE = BIT3;
constexpr TickType_t START_WAIT = pdMS_TO_TICKS(1000);

EventGroupHandle_t g_events = nullptr;
esp_netif_t *g_sta = nullptr;
esp_netif_t *g_ap = nullptr;
bool g_started = false;
char g_hostname[33] = {};
std::atomic<uint8_t> g_staLink{static_cast<uint8_t>(StaLink::STOPPED)};
std::atomic<int32_t> g_disconnectDetail{0};
// Event task only: the first association failure of the boot retries once.
bool g_firstDisconnect = true;

bool ok(esp_err_t error, const char *what) {
  if (error != ESP_OK) ESP_LOGE(TAG, "%s failed: 0x%x %s", what, error, esp_err_to_name(error));
  return error == ESP_OK;
}

void setLink(StaLink link) { g_staLink.store(static_cast<uint8_t>(link), std::memory_order_release); }

uint32_t addr(const uint8_t bytes[4]) {
  uint32_t value = 0;
  memcpy(&value, bytes, sizeof(value));
  return value;
}

void onStaDisconnected(const wifi_event_sta_disconnected_t &event) {
  const uint8_t reason = event.reason == 0 ? uint8_t(WIFI_REASON_UNSPECIFIED) : event.reason;
  g_disconnectDetail.store(packStaDisconnectDetail(reason, event.rssi), std::memory_order_release);
  if (reason == WIFI_REASON_NO_AP_FOUND) {
    setLink(StaLink::NO_SSID);
  } else if (reason == WIFI_REASON_AUTH_FAIL && !g_firstDisconnect) {
    setLink(StaLink::CONNECT_FAILED);
  } else if (reason == WIFI_REASON_BEACON_TIMEOUT || reason == WIFI_REASON_HANDSHAKE_TIMEOUT) {
    setLink(StaLink::CONNECTION_LOST);
  } else if (reason != WIFI_REASON_AUTH_EXPIRE) {
    setLink(StaLink::DISCONNECTED);
  }
  if (reason == WIFI_REASON_ASSOC_LEAVE) return;  // Our own disconnect.
  if (g_firstDisconnect) {
    g_firstDisconnect = false;
    (void)ok(esp_wifi_connect(), "esp_wifi_connect (first retry)");
  } else if (reason == WIFI_REASON_ASSOC_FAIL) {
    setLink(StaLink::CONNECT_FAILED);
  }
}

void onEvent(void *, esp_event_base_t base, int32_t id, void *data) {
  if (base == IP_EVENT) {
    if (id == IP_EVENT_STA_GOT_IP) setLink(StaLink::CONNECTED);
    if (id == IP_EVENT_STA_LOST_IP) setLink(StaLink::IDLE);
    return;
  }
  switch (id) {
    case WIFI_EVENT_STA_START:
      xEventGroupSetBits(g_events, STA_STARTED);
      setLink(StaLink::DISCONNECTED);
      break;
    case WIFI_EVENT_STA_STOP:
      xEventGroupClearBits(g_events, STA_STARTED);
      setLink(StaLink::STOPPED);
      break;
    case WIFI_EVENT_STA_CONNECTED:
      setLink(StaLink::IDLE);
      // A link-local IPv6 address lets mDNS answer AAAA queries.
      (void)ok(esp_netif_create_ip6_linklocal(g_sta), "esp_netif_create_ip6_linklocal");
      break;
    case WIFI_EVENT_STA_DISCONNECTED:
      onStaDisconnected(*static_cast<const wifi_event_sta_disconnected_t *>(data));
      break;
    case WIFI_EVENT_AP_START: xEventGroupSetBits(g_events, AP_STARTED); break;
    case WIFI_EVENT_AP_STOP: xEventGroupClearBits(g_events, AP_STARTED); break;
    case WIFI_EVENT_SCAN_DONE:
      if (xEventGroupGetBits(g_events) & SCANNING) {
        xEventGroupSetBits(g_events, SCAN_DONE);
        xEventGroupClearBits(g_events, SCANNING);
      }
      break;
    default: break;
  }
}

bool initialize() {
  if (g_events != nullptr) return true;
  esp_err_t error = esp_event_loop_create_default();
  if (error != ESP_OK && error != ESP_ERR_INVALID_STATE) return ok(error, "esp_event_loop_create_default");
  if (!ok(esp_netif_init(), "esp_netif_init")) return false;
  wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
  // The pools this firmware has always run with: dynamic TX, 4 static RX.
  config.static_tx_buf_num = 0;
  config.dynamic_tx_buf_num = 32;
  config.tx_buf_type = 1;
  config.cache_tx_buf_num = 4;
  config.static_rx_buf_num = 4;
  config.dynamic_rx_buf_num = 32;
  if (!ok(esp_wifi_init(&config), "esp_wifi_init") ||
      !ok(esp_wifi_set_storage(WIFI_STORAGE_RAM), "esp_wifi_set_storage")) {
    return false;
  }
  g_ap = esp_netif_create_default_wifi_ap();
  g_sta = esp_netif_create_default_wifi_sta();
  EventGroupHandle_t events = xEventGroupCreate();
  if (g_ap == nullptr || g_sta == nullptr || events == nullptr) {
    ESP_LOGE(TAG, "Wi-Fi interfaces could not be created");
    return false;
  }
  if (!ok(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onEvent, nullptr, nullptr),
          "WIFI_EVENT handler") ||
      !ok(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, onEvent, nullptr, nullptr),
          "IP_EVENT_STA_GOT_IP handler") ||
      !ok(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_LOST_IP, onEvent, nullptr, nullptr),
          "IP_EVENT_STA_LOST_IP handler")) {
    return false;
  }
  if (g_hostname[0] == '\0') {
    uint8_t mac[6] = {};
    (void)esp_base_mac_addr_get(mac);
    snprintf(g_hostname, sizeof(g_hostname), "%s-%02X%02X%02X", CONFIG_IDF_TARGET, mac[3], mac[4], mac[5]);
  }
  g_events = events;
  return true;
}

bool waitStarted(EventBits_t bit, const char *what) {
  if (xEventGroupWaitBits(g_events, bit, pdFALSE, pdTRUE, START_WAIT) & bit) return true;
  ESP_LOGE(TAG, "%s did not start", what);
  return false;
}

}  // namespace

bool setMode(wifi_mode_t next) {
  const wifi_mode_t current = mode();
  if (next == current) return true;
  if (next == WIFI_MODE_NULL) {
    g_started = !ok(esp_wifi_stop(), "esp_wifi_stop");
    return !g_started;
  }
  if (!initialize()) return false;
  if ((next & WIFI_MODE_STA) && !(current & WIFI_MODE_STA)) {
    (void)ok(esp_netif_set_hostname(g_sta, g_hostname), "esp_netif_set_hostname");
  }
  if (!ok(esp_wifi_set_mode(next), "esp_wifi_set_mode")) return false;
  if (!g_started) g_started = ok(esp_wifi_start(), "esp_wifi_start");
  return g_started;
}

wifi_mode_t mode() {
  wifi_mode_t current = WIFI_MODE_NULL;
  if (!g_started || esp_wifi_get_mode(&current) != ESP_OK) return WIFI_MODE_NULL;
  return current;
}

bool staBegin() {
  return setMode(static_cast<wifi_mode_t>(mode() | WIFI_MODE_STA)) &&
         waitStarted(STA_STARTED, "Wi-Fi station");
}

bool staConnect(const char *ssid, const char *password, const StaticIpv4 *address) {
  if (g_sta == nullptr || ssid == nullptr || ssid[0] == '\0' || strlen(ssid) > 32 ||
      (password != nullptr && strlen(password) > 64)) {
    ESP_LOGE(TAG, "station connect refused: not started or invalid SSID/password");
    return false;
  }
  wifi_config_t config = {};
  config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
  config.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
  config.sta.threshold.rssi = -127;
  config.sta.pmf_cfg.capable = true;
  memcpy(config.sta.ssid, ssid, strlen(ssid));
  if (password != nullptr && password[0] != '\0') {
    config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    memcpy(config.sta.password, password, strlen(password));
  }
  if (!ok(esp_wifi_set_config(WIFI_IF_STA, &config), "esp_wifi_set_config(STA)")) return false;

  // DHCP restarts from an empty lease on every attempt; a static address
  // keeps the client stopped.
  esp_err_t error = esp_netif_dhcpc_stop(g_sta);
  if (error != ESP_OK && error != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) {
    return ok(error, "esp_netif_dhcpc_stop");
  }
  esp_netif_ip_info_t info = {};
  esp_netif_dns_info_t dns1 = {};
  esp_netif_dns_info_t dns2 = {};
  dns1.ip.type = dns2.ip.type = ESP_IPADDR_TYPE_V4;
  if (address != nullptr) {
    info.ip.addr = addr(address->ip);
    info.gw.addr = addr(address->gateway);
    info.netmask.addr = addr(address->netmask);
    dns1.ip.u_addr.ip4.addr = addr(address->dns1);
    dns2.ip.u_addr.ip4.addr = addr(address->dns2);
  }
  if (!ok(esp_netif_set_ip_info(g_sta, &info), "esp_netif_set_ip_info(STA)")) return false;
  (void)esp_netif_set_dns_info(g_sta, ESP_NETIF_DNS_MAIN, &dns1);
  (void)esp_netif_set_dns_info(g_sta, ESP_NETIF_DNS_BACKUP, &dns2);
  if (address == nullptr) {
    error = esp_netif_dhcpc_start(g_sta);
    if (error != ESP_OK && error != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STARTED) {
      return ok(error, "esp_netif_dhcpc_start");
    }
  }
  g_disconnectDetail.store(0, std::memory_order_release);
  return ok(esp_wifi_connect(), "esp_wifi_connect");
}

void staDisconnect() {
  if (mode() & WIFI_MODE_STA) (void)ok(esp_wifi_disconnect(), "esp_wifi_disconnect");
}

StaLink staLink() { return static_cast<StaLink>(g_staLink.load(std::memory_order_acquire)); }

int32_t takeStaDisconnectDetail() { return g_disconnectDetail.exchange(0, std::memory_order_acq_rel); }

int8_t staRssi() {
  wifi_ap_record_t record = {};
  return staConnected() && esp_wifi_sta_get_ap_info(&record) == ESP_OK ? record.rssi : 0;
}

bool staBssid(uint8_t bssid[6]) {
  wifi_ap_record_t record = {};
  if (!staConnected() || esp_wifi_sta_get_ap_info(&record) != ESP_OK) return false;
  memcpy(bssid, record.bssid, 6);
  return true;
}

void staIp(char text[16]) {
  esp_netif_ip_info_t info = {};
  if (g_sta == nullptr || esp_netif_get_ip_info(g_sta, &info) != ESP_OK) info.ip.addr = 0;
  const uint8_t *bytes = reinterpret_cast<const uint8_t *>(&info.ip.addr);
  formatIpv4(bytes, text);
}

void setHostname(const char *host) {
  snprintf(g_hostname, sizeof(g_hostname), "%s", host);
  if (g_sta != nullptr) (void)ok(esp_netif_set_hostname(g_sta, g_hostname), "esp_netif_set_hostname");
}

uint8_t channel() {
  uint8_t primary = 0;
  wifi_second_chan_t secondary = WIFI_SECOND_CHAN_NONE;
  return esp_wifi_get_channel(&primary, &secondary) == ESP_OK ? primary : 0;
}

bool softApStart(const char *ssid, const char *password, const uint8_t address[4]) {
  const size_t passwordLength = password == nullptr ? 0 : strlen(password);
  if (ssid == nullptr || ssid[0] == '\0' || strlen(ssid) > 32 ||
      (passwordLength > 0 && passwordLength < 8) || passwordLength > 64) {
    ESP_LOGE(TAG, "SoftAP refused: invalid SSID or password length");
    return false;
  }
  if (!setMode(static_cast<wifi_mode_t>(mode() | WIFI_MODE_AP)) ||
      !waitStarted(AP_STARTED, "SoftAP")) {
    return false;
  }
  esp_netif_ip_info_t info = {};
  info.ip.addr = info.gw.addr = addr(address);
  info.netmask.addr = ESP_IP4TOADDR(255, 255, 255, 0);
  esp_netif_dns_info_t dns = {};
  dns.ip.type = ESP_IPADDR_TYPE_V4;
  dns.ip.u_addr.ip4.addr = info.ip.addr;
  // Leases .2-.12 after the device's own address.
  dhcps_lease_t lease = {};
  lease.enable = true;
  lease.start_ip.addr = lwip_htonl(lwip_ntohl(info.ip.addr) + 1);
  lease.end_ip.addr = lwip_htonl(lwip_ntohl(info.ip.addr) + 11);
  dhcps_offer_t offerDns = OFFER_DNS;
  const esp_err_t stopped = esp_netif_dhcps_stop(g_ap);
  if ((stopped != ESP_OK && stopped != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED && !ok(stopped, "esp_netif_dhcps_stop")) ||
      !ok(esp_netif_set_dns_info(g_ap, ESP_NETIF_DNS_MAIN, &dns), "esp_netif_set_dns_info(AP)") ||
      !ok(esp_netif_set_ip_info(g_ap, &info), "esp_netif_set_ip_info(AP)") ||
      !ok(esp_netif_dhcps_option(g_ap, ESP_NETIF_OP_SET, ESP_NETIF_REQUESTED_IP_ADDRESS, &lease, sizeof(lease)),
          "DHCP lease range") ||
      !ok(esp_netif_dhcps_option(g_ap, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &offerDns, sizeof(offerDns)),
          "DHCP DNS offer") ||
      !ok(esp_netif_dhcps_start(g_ap), "esp_netif_dhcps_start")) {
    return false;
  }
  wifi_config_t config = {};
  config.ap.channel = 1;
  config.ap.max_connection = 4;
  config.ap.beacon_interval = 100;
  config.ap.ssid_len = static_cast<uint8_t>(strlen(ssid));
  memcpy(config.ap.ssid, ssid, config.ap.ssid_len);
  if (passwordLength > 0) {
    config.ap.authmode = WIFI_AUTH_WPA2_PSK;
    config.ap.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
    memcpy(config.ap.password, password, passwordLength);
  }
  // An unchanged configuration is not rewritten: that would drop the phones on it.
  wifi_config_t current = {};
  if (esp_wifi_get_config(WIFI_IF_AP, &current) == ESP_OK &&
      memcmp(current.ap.ssid, config.ap.ssid, sizeof(config.ap.ssid)) == 0 &&
      memcmp(current.ap.password, config.ap.password, sizeof(config.ap.password)) == 0 &&
      current.ap.ssid_len == config.ap.ssid_len && current.ap.channel == config.ap.channel &&
      current.ap.authmode == config.ap.authmode && current.ap.max_connection == config.ap.max_connection &&
      current.ap.pairwise_cipher == config.ap.pairwise_cipher) {
    return true;
  }
  return ok(esp_wifi_set_config(WIFI_IF_AP, &config), "esp_wifi_set_config(AP)");
}

void softApStop() {
  const wifi_mode_t current = mode();
  if (current & WIFI_MODE_AP) (void)setMode(static_cast<wifi_mode_t>(current & ~WIFI_MODE_AP));
}

uint8_t softApStationCount() {
  wifi_sta_list_t clients = {};
  return (mode() & WIFI_MODE_AP) && esp_wifi_ap_get_sta_list(&clients) == ESP_OK ? clients.num : 0;
}

int16_t scanStart() {
  if (g_events != nullptr && (xEventGroupGetBits(g_events) & SCANNING)) return SCAN_RUNNING;
  if (!setMode(static_cast<wifi_mode_t>(mode() | WIFI_MODE_STA))) return SCAN_FAILED;
  scanDelete();
  wifi_scan_config_t config = {};
  config.scan_type = WIFI_SCAN_TYPE_ACTIVE;
  config.scan_time.active.min = 100;
  config.scan_time.active.max = 120;
  if (!ok(esp_wifi_scan_start(&config, false), "esp_wifi_scan_start")) return SCAN_FAILED;
  xEventGroupSetBits(g_events, SCANNING);
  return SCAN_RUNNING;
}

int16_t scanComplete() {
  const EventBits_t bits = g_events == nullptr ? 0 : xEventGroupGetBits(g_events);
  uint16_t count = 0;
  if (bits & SCAN_DONE) return esp_wifi_scan_get_ap_num(&count) == ESP_OK ? static_cast<int16_t>(count) : 0;
  return bits & SCANNING ? SCAN_RUNNING : SCAN_FAILED;
}

bool scanNext(wifi_ap_record_t &record) { return esp_wifi_scan_get_ap_record(&record) == ESP_OK; }

void scanDelete() {
  if (g_events == nullptr) return;
  xEventGroupClearBits(g_events, SCANNING | SCAN_DONE);
  (void)esp_wifi_clear_ap_list();
}

// ---------------------------------------------------------------------------
// Captive-portal DNS
// ---------------------------------------------------------------------------

namespace {

constexpr uint16_t DNS_HEADER_BYTES = 12;
constexpr uint16_t DNS_ANSWER_BYTES = 16;
udp_pcb *g_dnsPcb = nullptr;
uint32_t g_dnsAddress = 0;

uint16_t read16(const pbuf *packet, uint16_t offset) {
  return static_cast<uint16_t>(pbuf_get_at(packet, offset) << 8 | pbuf_get_at(packet, offset + 1));
}

void put16(uint8_t *at, uint16_t value) {
  at[0] = static_cast<uint8_t>(value >> 8);
  at[1] = static_cast<uint8_t>(value);
}

// lwIP task. One standard query gets its question back with an A answer for
// A/ANY or none for other types; anything else gets a bare NXDOMAIN header.
void dnsReceive(void *, udp_pcb *pcb, pbuf *query, const ip_addr_t *from, u16_t port) {
  const uint16_t length = query->tot_len;
  uint8_t header[DNS_HEADER_BYTES];
  if (length < DNS_HEADER_BYTES + 5 || pbuf_copy_partial(query, header, DNS_HEADER_BYTES, 0) != DNS_HEADER_BYTES ||
      (header[2] & 0x80) != 0) {
    pbuf_free(query);
    return;
  }
  const bool single = read16(query, 4) == 1 && read16(query, 6) == 0 && read16(query, 8) == 0;
  uint16_t nameEnd = DNS_HEADER_BYTES;
  while (nameEnd < length - 4 && pbuf_get_at(query, nameEnd) != 0) ++nameEnd;
  if (single && nameEnd >= length - 4) {
    pbuf_free(query);
    return;
  }
  const bool answer = single && ((header[2] >> 3) & 0x0F) == 0;
  const uint16_t questionEnd = answer ? nameEnd + 5 : DNS_HEADER_BYTES;
  const uint16_t qtype = answer ? read16(query, nameEnd + 1) : 0;
  const bool address = qtype == 1 || qtype == 255;
  pbuf *reply = pbuf_alloc(PBUF_TRANSPORT, questionEnd + (address ? DNS_ANSWER_BYTES : 0), PBUF_RAM);
  if (reply != nullptr) {
    uint8_t *out = static_cast<uint8_t *>(reply->payload);
    pbuf_copy_partial(query, out, questionEnd, 0);
    out[2] |= 0x80;
    if (!answer) out[3] = static_cast<uint8_t>((out[3] & 0xF0) | 3);
    put16(out + 4, answer ? 1 : 0);
    put16(out + 6, address ? 1 : 0);
    put16(out + 8, 0);
    put16(out + 10, 0);
    if (address) {
      static const uint8_t record[12] = {0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4};
      memcpy(out + questionEnd, record, sizeof(record));
      memcpy(out + questionEnd + sizeof(record), &g_dnsAddress, 4);
    }
    (void)udp_sendto(pcb, reply, from, port);
    pbuf_free(reply);
  }
  pbuf_free(query);
}

struct DnsCall {
  tcpip_api_call_data base;
  bool start;
};

err_t dnsApply(tcpip_api_call_data *data) {
  if (g_dnsPcb != nullptr) {
    udp_remove(g_dnsPcb);
    g_dnsPcb = nullptr;
  }
  if (!reinterpret_cast<DnsCall *>(data)->start) return ERR_OK;
  udp_pcb *pcb = udp_new_ip_type(IPADDR_TYPE_V4);
  if (pcb == nullptr) return ERR_MEM;
  const err_t bound = udp_bind(pcb, IP4_ADDR_ANY, 53);
  if (bound != ERR_OK) {
    udp_remove(pcb);
    return bound;
  }
  udp_recv(pcb, dnsReceive, nullptr);
  g_dnsPcb = pcb;
  return ERR_OK;
}

}  // namespace

bool captiveDnsStart(const uint8_t address[4]) {
  g_dnsAddress = addr(address);
  DnsCall call = {};
  call.start = true;
  const err_t error = tcpip_api_call(dnsApply, &call.base);
  if (error != ERR_OK) ESP_LOGE(TAG, "captive DNS bind failed: lwIP %d", error);
  return error == ERR_OK;
}

void captiveDnsStop() {
  DnsCall call = {};
  (void)tcpip_api_call(dnsApply, &call.base);
}

}  // namespace openbrewbyweight::wifidrv
