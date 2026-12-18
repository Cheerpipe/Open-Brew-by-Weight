#pragma once

// Monotonic milliseconds and microseconds since boot, 32-bit and wrapping,
// for the firmware's tick arithmetic. Host tests put their own header of this
// name first on the include path.

#include <esp_attr.h>
#include <esp_timer.h>
#include <stdint.h>

__attribute__((always_inline)) inline uint32_t millis() {
  return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

__attribute__((always_inline)) inline uint32_t micros() {
  return static_cast<uint32_t>(esp_timer_get_time());
}
