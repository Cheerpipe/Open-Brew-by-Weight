#pragma once
#include "esp_http_client.h"
constexpr int WEBSOCKET_EVENT_ANY = -1, WEBSOCKET_EVENT_ERROR = 0, WEBSOCKET_EVENT_CONNECTED = 1,
              WEBSOCKET_EVENT_DISCONNECTED = 2, WEBSOCKET_EVENT_DATA = 3, WEBSOCKET_EVENT_CLOSED = 4;
struct HostSocket;
using esp_websocket_client_handle_t = HostSocket *;
struct esp_websocket_event_data_t {
  const char *data_ptr;
  int data_len;
  bool fin;
  uint8_t op_code;
  esp_websocket_client_handle_t client;
  int payload_len, payload_offset, close_status_code;
  struct {
    int esp_tls_last_esp_err, esp_tls_stack_err, esp_tls_cert_verify_flags;
    int esp_ws_handshake_status_code, esp_transport_sock_errno;
  } error_handle;
};
struct esp_websocket_client_config_t {
  const char *uri, *headers;
  int (*crt_bundle_attach)(void *);
  bool disable_auto_reconnect;
  int buffer_size, task_prio, task_stack;
  bool task_core_id_set;
  int task_core_id, network_timeout_ms, ping_interval_sec, pingpong_timeout_sec;
};
using HostSocketHandler = void (*)(void *, const char *, int32_t, void *);
esp_websocket_client_handle_t esp_websocket_client_init(const esp_websocket_client_config_t *);
esp_err_t esp_websocket_client_start(esp_websocket_client_handle_t);
esp_err_t esp_websocket_client_stop(esp_websocket_client_handle_t);
esp_err_t esp_websocket_client_destroy(esp_websocket_client_handle_t);
int esp_websocket_client_send_text(esp_websocket_client_handle_t, const char *, int, TickType_t);
esp_err_t esp_websocket_register_events(esp_websocket_client_handle_t, int, HostSocketHandler, void *);
inline esp_err_t esp_websocket_unregister_events(esp_websocket_client_handle_t, int, HostSocketHandler) { return ESP_OK; }
inline esp_err_t esp_websocket_client_set_ping_interval_sec(esp_websocket_client_handle_t, size_t) { return ESP_OK; }
