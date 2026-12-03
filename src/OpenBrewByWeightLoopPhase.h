#pragma once

#include <stdint.h>

namespace openbrewbyweight {

// Control-loop phases, in execution order: the task profiler times them and
// loop-gap audit records name the longest ones by these ids (persisted:
// append only).
enum class LoopPhase : uint8_t {
  SAFETY_HEALTH,
  INPUT_BACKFLUSH,
  INPUT_DRIVE_PERMISSION,
  INPUT_SCALE_EVENTS,
  INPUT_MACHINE_SENSE,
  INPUT_MACHINE_SERVICE,
  GUARDS_BREW_START,
  MACHINE_INTEGRATION,
  CONTROL_STATE_MACHINE,
  CONTROL_EFFECTS,
  ALERTS_AUDIO,
  ALERTS_TIMERS,
  SHOT_FINALIZE,
  COMMANDS_GATE_MAINTENANCE,
  COMMANDS_WEB,
  COMMANDS_POWER_RESTART,
  HOUSEKEEPING_SERIAL_LOG,
  HOUSEKEEPING_SERIAL_CLI,
  HOUSEKEEPING_RUNTIME_PERSISTENCE,
  HOUSEKEEPING_SHOT_PERSISTENCE,
  HOUSEKEEPING_SCALE_PERSISTENCE,
  HOUSEKEEPING_WEIGHT_TELEMETRY,
  HOUSEKEEPING_STATUS_GATHER,
  HOUSEKEEPING_STATUS_STORE_COPY,
  HOUSEKEEPING_STATUS_COMMIT,
  HOUSEKEEPING_LED,
  DIAGNOSTICS,
  FINAL_SCALE_DRAIN,
  COUNT
};

constexpr uint8_t LOOP_PHASE_COUNT = static_cast<uint8_t>(LoopPhase::COUNT);

inline const char *loopPhaseName(LoopPhase phase) {
  switch (phase) {
    case LoopPhase::SAFETY_HEALTH: return "safety/health";
    case LoopPhase::INPUT_BACKFLUSH: return "input/backflush poll";
    case LoopPhase::INPUT_DRIVE_PERMISSION: return "input/drive permission";
    case LoopPhase::INPUT_SCALE_EVENTS: return "input/scale events";
    case LoopPhase::INPUT_MACHINE_SENSE: return "input/machine sense";
    case LoopPhase::INPUT_MACHINE_SERVICE: return "input/machine service";
    case LoopPhase::GUARDS_BREW_START: return "guards/brew start";
    case LoopPhase::MACHINE_INTEGRATION: return "machine integration";
    case LoopPhase::CONTROL_STATE_MACHINE: return "control/state machine";
    case LoopPhase::CONTROL_EFFECTS: return "control/effects";
    case LoopPhase::ALERTS_AUDIO: return "alerts/audio";
    case LoopPhase::ALERTS_TIMERS: return "alerts/timers";
    case LoopPhase::SHOT_FINALIZE: return "shot finalize";
    case LoopPhase::COMMANDS_GATE_MAINTENANCE:
      return "commands/gate+maintenance";
    case LoopPhase::COMMANDS_WEB: return "commands/web";
    case LoopPhase::COMMANDS_POWER_RESTART: return "commands/power+restart";
    case LoopPhase::HOUSEKEEPING_SERIAL_LOG: return "housekeeping/serial log";
    case LoopPhase::HOUSEKEEPING_SERIAL_CLI: return "housekeeping/serial CLI";
    case LoopPhase::HOUSEKEEPING_RUNTIME_PERSISTENCE: return "housekeeping/settings";
    case LoopPhase::HOUSEKEEPING_SHOT_PERSISTENCE: return "housekeeping/history";
    case LoopPhase::HOUSEKEEPING_SCALE_PERSISTENCE: return "housekeeping/scale save";
    case LoopPhase::HOUSEKEEPING_WEIGHT_TELEMETRY: return "housekeeping/weight";
    case LoopPhase::HOUSEKEEPING_STATUS_GATHER: return "status/gather";
    case LoopPhase::HOUSEKEEPING_STATUS_STORE_COPY: return "status/store copy";
    case LoopPhase::HOUSEKEEPING_STATUS_COMMIT: return "status/lock+commit";
    case LoopPhase::HOUSEKEEPING_LED: return "housekeeping/LED";
    case LoopPhase::DIAGNOSTICS: return "diagnostics";
    case LoopPhase::FINAL_SCALE_DRAIN: return "final scale drain";
    case LoopPhase::COUNT: break;
  }
  return "unknown";
}

inline const char *loopPhaseNameFor(uint8_t index) {
  return index < LOOP_PHASE_COUNT
             ? loopPhaseName(static_cast<LoopPhase>(index))
             : "unknown";
}

}  // namespace openbrewbyweight
