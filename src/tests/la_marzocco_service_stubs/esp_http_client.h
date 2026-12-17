#pragma once
// One simulated HTTPS connection: the harness answers each request whole.
#include <cstddef>
#include <cstdint>
using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0, ESP_FAIL = -1, ESP_ERR_HTTP_EAGAIN = 0x7001,
                    ESP_ERR_HTTP_READ_TIMEOUT = 0x7002;
const char *esp_err_to_name(esp_err_t);
struct HostHttpClient;
using esp_http_client_handle_t = HostHttpClient *;
enum esp_http_client_method_t { HTTP_METHOD_GET, HTTP_METHOD_POST, HTTP_METHOD_PUT };
enum esp_http_client_event_id_t { HTTP_EVENT_ON_HEADERS_COMPLETE, HTTP_EVENT_ON_DATA };
struct esp_http_client_event_t {
  esp_http_client_event_id_t event_id;
  esp_http_client_handle_t client;
  void *user_data;
  const void *data;
  int data_len;
};
struct esp_http_client_config_t {
  const char *url;
  int timeout_ms;
  bool disable_auto_redirect;
  int (*crt_bundle_attach)(void *);
  esp_err_t (*event_handler)(esp_http_client_event_t *);
  void *user_data;
  int buffer_size, buffer_size_tx;
  bool is_async;
};
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *);
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t);
esp_err_t esp_http_client_close(esp_http_client_handle_t);
esp_err_t esp_http_client_perform(esp_http_client_handle_t);
esp_err_t esp_http_client_set_url(esp_http_client_handle_t, const char *);
esp_err_t esp_http_client_set_method(esp_http_client_handle_t, esp_http_client_method_t);
esp_err_t esp_http_client_set_post_field(esp_http_client_handle_t, const char *, int);
int esp_http_client_get_status_code(esp_http_client_handle_t);
inline esp_err_t esp_http_client_set_header(esp_http_client_handle_t, const char *, const char *) { return ESP_OK; }
inline esp_err_t esp_http_client_delete_header(esp_http_client_handle_t, const char *) { return ESP_OK; }
inline int esp_http_client_get_errno(esp_http_client_handle_t) { return 0; }
inline esp_err_t esp_http_client_get_and_clear_last_tls_error(esp_http_client_handle_t, int *, int *) { return ESP_OK; }
