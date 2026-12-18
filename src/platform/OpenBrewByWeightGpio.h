#pragma once

// Digital pin access over the ESP-IDF GPIO driver. An output pad also keeps
// its input path, so reading it returns the level it drives. Host tests model
// these functions with their own stubs.

#include <driver/gpio.h>
#include <stdint.h>

constexpr uint8_t LOW = 0;
constexpr uint8_t HIGH = 1;
constexpr uint8_t OUTPUT = 0x03;
constexpr uint8_t INPUT_PULLUP = 0x05;

inline void pinMode(uint8_t pin, uint8_t mode) {
  gpio_config_t config = {};
  config.pin_bit_mask = 1ULL << pin;
  config.mode = mode == OUTPUT ? GPIO_MODE_INPUT_OUTPUT : GPIO_MODE_INPUT;
  config.pull_up_en = mode == INPUT_PULLUP ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;
  config.intr_type = GPIO_INTR_DISABLE;
  (void)gpio_config(&config);
}

inline void digitalWrite(uint8_t pin, uint8_t level) {
  (void)gpio_set_level(static_cast<gpio_num_t>(pin), level);
}

inline int digitalRead(uint8_t pin) { return gpio_get_level(static_cast<gpio_num_t>(pin)); }
