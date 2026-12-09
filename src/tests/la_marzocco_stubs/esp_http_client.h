#pragma once
using esp_err_t = int;
inline const char *esp_err_to_name(esp_err_t) { return "ESP_ERR_HOST"; }
using esp_http_client_handle_t = void *;
using esp_http_client_method_t = int;
struct esp_http_client_event_t;
