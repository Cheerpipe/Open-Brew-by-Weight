#pragma once

#include "OpenBrewByWeightScaleLink.h"

#include <cstddef>
#include <cstdint>

namespace openbrewbyweight {

// Which mode a scale should be in, decided from what its library says each mode
// does. No brand, model or command code belongs here.

// Why a mode is read. A later one names the check when several wait together.
enum class ScaleModeTrigger : uint8_t {
  DIAGNOSTIC, MACHINE_ON, CONNECTED, CUP_PLACED, SHOT_ENDED, SCALE_EVENT, TIMER_NOT_RUN
};
inline constexpr const char *SCALE_MODE_TRIGGER_NAMES[] = {
    "diagnostic", "machine on", "connected", "cup placed", "shot ended",
    "scale event", "timer not run"};
constexpr uint8_t scaleModeTriggerBit(ScaleModeTrigger trigger) {
  return static_cast<uint8_t>(1U << static_cast<uint8_t>(trigger));
}
// What the scale did on its own and a timer that stood still are news: a mode
// read shortly before them proves nothing.
constexpr uint8_t SCALE_MODE_NEWS = scaleModeTriggerBit(ScaleModeTrigger::SCALE_EVENT) |
                                    scaleModeTriggerBit(ScaleModeTrigger::TIMER_NOT_RUN);

// Whether the worker may check and change the mode by itself now.
enum class ScaleModePermission : uint8_t { OFF, WAIT, ALLOWED };

// The mode that obeys the timer commands, never runs on its own and shows the
// most of weight, timer and flow; between equals, the one that shows least else.
inline uint8_t idealScaleMode(const ScaleCatalog &catalog) {
  constexpr uint8_t useful = ScaleModeShowsWeight | ScaleModeShowsTimer | ScaleModeShowsFlow;
  uint8_t best = SCALE_MODE_UNKNOWN;
  int bestScore = -1;
  for (uint8_t index = 0; index < catalog.modeCount; ++index) {
    const ScaleModeInfo &mode = catalog.modes[index];
    if (mode.automatic || !mode.timerCommands) continue;
    const int score = 8 * __builtin_popcount(mode.shows & useful) + 8 -
                      __builtin_popcount(mode.shows & ~useful & 0xffU);
    if (score > bestScore) {
      bestScore = score;
      best = index;
    }
  }
  return best;
}

}  // namespace openbrewbyweight
