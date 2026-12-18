#pragma once

#include <stdint.h>

#include "OpenBrewByWeightBuzzerPatterns.h"
#include "OpenBrewByWeightHardware.h"
#include "OpenBrewByWeightRtttl.h"

#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
#include <driver/ledc.h>
#endif

namespace openbrewbyweight {

// The buzzer owns LEDC timer 0 and channel 0 at 10-bit duty: 50 % sounds the
// tone, 0 % is silence.
inline bool buzzerPassiveBegin(uint8_t pin) {
  ledc_timer_config_t timer = {};
  timer.speed_mode = LEDC_LOW_SPEED_MODE;
  timer.duty_resolution = LEDC_TIMER_10_BIT;
  timer.timer_num = LEDC_TIMER_0;
  timer.freq_hz = BUZZER_TONE_HZ;
  timer.clk_cfg = LEDC_AUTO_CLK;
  if (ledc_timer_config(&timer) != ESP_OK) {
    return false;
  }
  ledc_channel_config_t channel = {};
  channel.gpio_num = pin;
  channel.speed_mode = LEDC_LOW_SPEED_MODE;
  channel.channel = LEDC_CHANNEL_0;
  channel.timer_sel = LEDC_TIMER_0;
  // Silence must hold the inactive level so the transducer is not left
  // across the noisy 3.3 V rail.
  channel.flags.output_invert = BUZZER_ACTIVE_LEVEL == LOW;
  return ledc_channel_config(&channel) == ESP_OK;
}

inline void buzzerPassiveSetTone(uint32_t freqHz) {
  if (freqHz != 0 && ledc_set_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_0, freqHz) != ESP_OK) {
    return;
  }
  if (ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, freqHz == 0 ? 0 : 512) == ESP_OK) {
    (void)ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
  }
}

}  // namespace openbrewbyweight
