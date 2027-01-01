#include "OpenBrewByWeightLaMarzoccoObservation.h"

#include <cJSON.h>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace openbrewbyweight {
namespace {
const cJSON *find(const cJSON *object, const char *key) {
  return cJSON_GetObjectItemCaseSensitive(object, key);
}

// cJSON keeps duplicate JSON keys as siblings after the first value; a repeat
// of a key this decoder consumes is a protocol error, not a silent override.
bool duplicated(const cJSON *value, const char *key) {
  for (const cJSON *field = value ? value->next : nullptr; field; field = field->next)
    if (field->string && strcmp(field->string, key) == 0) return true;
  return false;
}

const char *text(const cJSON *object, const char *key) {
  const cJSON *value = find(object, key);
  if (duplicated(value, key) || !cJSON_IsString(value)) return nullptr;
  return value->valuestring;
}

LaMarzoccoObservedMode mode(const char *value) {
  if (strcmp(value, "StandBy") == 0) return LaMarzoccoObservedMode::STANDBY;
  if (strcmp(value, "BrewingMode") == 0) return LaMarzoccoObservedMode::BREWING;
  if (strcmp(value, "EcoMode") == 0) return LaMarzoccoObservedMode::ECO;
  return LaMarzoccoObservedMode::UNSUPPORTED;
}

LaMarzoccoBoilerState boilerState(const char *value) {
  if (strcmp(value, "StandBy") == 0) return LaMarzoccoBoilerState::STANDBY;
  if (strcmp(value, "HeatingUp") == 0) return LaMarzoccoBoilerState::HEATING_UP;
  if (strcmp(value, "Ready") == 0) return LaMarzoccoBoilerState::READY;
  if (strcmp(value, "NoWater") == 0) return LaMarzoccoBoilerState::NO_WATER;
  if (strcmp(value, "EcoMode") == 0) return LaMarzoccoBoilerState::ECO;
  if (strcmp(value, "Off") == 0) return LaMarzoccoBoilerState::OFF;
  return LaMarzoccoBoilerState::UNSUPPORTED;
}

LaMarzoccoSteamLevel steamLevel(const char *value) {
  if (strcmp(value, "Level1") == 0) return LaMarzoccoSteamLevel::LEVEL_1;
  if (strcmp(value, "Level2") == 0) return LaMarzoccoSteamLevel::LEVEL_2;
  if (strcmp(value, "Level3") == 0) return LaMarzoccoSteamLevel::LEVEL_3;
  return LaMarzoccoSteamLevel::UNSUPPORTED;
}

// A temperature in tenths of a degree, 0 unless it is a number inside the
// absolute brew-target bounds.
uint16_t deciC(const cJSON *value) {
  if (!cJSON_IsNumber(value) || !std::isfinite(value->valuedouble)) return 0;
  const double tenths = std::round(value->valuedouble * 10.0);
  return tenths < LA_MARZOCCO_BREW_TARGET_MIN_DECI_C ||
          tenths > LA_MARZOCCO_BREW_TARGET_MAX_DECI_C
      ? 0 : static_cast<uint16_t>(tenths);
}

// True when a widgets or removedWidgets array names this widget code; a
// widget with no output (the Linea Mini's empty level widget) reports nothing.
bool names(const cJSON *list, const char *code) {
  const cJSON *entry = nullptr;
  cJSON_ArrayForEach(entry, list) {
    const char *name = cJSON_IsString(entry) ? entry->valuestring : text(entry, "code");
    if (name != nullptr && strcmp(name, code) == 0 &&
        (cJSON_IsString(entry) || cJSON_IsObject(find(entry, "output")))) return true;
  }
  return false;
}

// readyStartTime is cloud epoch time: milliseconds in the captured payloads,
// but live machines also report zero or seconds-scale values for the same
// field. An estimate that cannot be interpreted is absent; this display-only
// field must never reject the dashboard frame it rides on.
void readyAtSeconds(const cJSON *value, uint32_t &seconds) {
  seconds = 0;
  const double epoch = cJSON_IsNumber(value) && std::isfinite(value->valuedouble)
                           ? value->valuedouble
                           : 0.0;
  if (epoch >= 1.5e12 && epoch <= 4.2e12)
    seconds = static_cast<uint32_t>(epoch / 1000.0);
  else if (epoch >= 1.5e9 && epoch < 1.5e12)
    seconds = static_cast<uint32_t>(epoch);
}
// The machine's own rinse, which the Linea Mini R has: a switch and a time.
// What cannot be read is unknown; it never rejects the frame it rides on.
MachineRinse machineRinse(const cJSON *output) {
  const cJSON *enabled = find(output, "enabled"), *seconds = find(output, "timeSeconds");
  if (duplicated(enabled, "enabled") || duplicated(seconds, "timeSeconds")) return {};
  if (cJSON_IsFalse(enabled)) return {MachineRinseState::OFF, 0};
  if (!cJSON_IsTrue(enabled) || !cJSON_IsNumber(seconds)) return {};
  const double tenths = std::round(seconds->valuedouble * 10.0);
  return tenths >= 1 && tenths <= UINT8_MAX
      ? MachineRinse{MachineRinseState::ON, static_cast<uint8_t>(tenths)} : MachineRinse{};
}
}  // namespace

bool decodeLaMarzoccoDashboard(const cJSON *root, LaMarzoccoObservation &update) {
  if (!cJSON_IsObject(root)) return false;
  unsigned seen = 0;
  for (const cJSON *field = root->child; field; field = field->next) {
    if (!field->string) return false;
    const unsigned bit = strcmp(field->string, "connected") == 0 ? 1U
        : strcmp(field->string, "widgets") == 0 ? 2U
        : strcmp(field->string, "removedWidgets") == 0 ? 4U : 0U;
    if (seen & bit) return false;
    seen |= bit;
  }
  LaMarzoccoObservation next = update;
  const cJSON *connected = find(root, "connected");
  if (connected != nullptr) {
    if (!cJSON_IsBool(connected)) return false;
    next.connectedPresent = true;
    next.connected = cJSON_IsTrue(connected);
  }
  const cJSON *widgets = find(root, "widgets");
  if (widgets != nullptr && !cJSON_IsArray(widgets)) return false;
  // A machine reports its steam boiler through one widget: a level (Linea
  // Micra, Mini R) or a temperature (Linea Mini). A frame that carries the
  // level widget is read exactly as before the temperature widget existed
  // here: the temperature code is ignored in it, removal included.
  const bool levelFrame = names(widgets, "CMSteamBoilerLevel");
  const char *steamCode = levelFrame ? "CMSteamBoilerLevel" : "CMSteamBoilerTemperature";
  const cJSON *widget = nullptr;
  cJSON_ArrayForEach(widget, widgets) {
    // A widget without a string code cannot be one this decoder relies on;
    // skip it so one new vendor widget shape cannot stall observation.
    if (!cJSON_IsObject(widget)) continue;
    // A repeated code is ambiguous (it may name a control widget): reject.
    if (duplicated(find(widget, "code"), "code")) return false;
    const char *code = text(widget, "code");
    if (code == nullptr) continue;
    if (strcmp(code, "CMRinseFlush") == 0) {
      next.rinsePresent = true;
      next.rinse = machineRinse(find(widget, "output"));
      continue;
    }
    const bool power = strcmp(code, "CMMachineStatus") == 0;
    const bool boiler = strcmp(code, "CMCoffeeBoiler") == 0;
    const bool steam = strcmp(code, steamCode) == 0;
    const bool cleaning = strcmp(code, "CMBackFlush") == 0;
    if (!power && !boiler && !steam && !cleaning) continue;
    const cJSON *output = find(widget, "output");
    if (duplicated(output, "output") || !cJSON_IsObject(output)) return false;
    if (power) {
      const cJSON *value = find(output, "mode");
      if (duplicated(value, "mode")) return false;
      if (value == nullptr) continue;
      if (!cJSON_IsString(value) || value->valuestring == nullptr) return false;
      if (next.powerPresent) return false;
      next.powerPresent = true;
      next.mode = mode(value->valuestring);
    } else if (boiler || steam) {
      // Occurrence guards are field-keyed (status/level/target): the cloud
      // ships complete widget outputs, and a fragment would simply update
      // only the fields it carries. These readiness fields are display-only:
      // a value with an unexpected type degrades to absent rather than
      // rejecting the observation frame, unlike the control-relevant target
      // temperature below, which keeps its historical strictness.
      const cJSON *status = find(output, "status");
      if (duplicated(status, "status")) return false;
      if (status != nullptr && cJSON_IsString(status) &&
          status->valuestring != nullptr) {
        if (boiler ? next.coffeeBoilerPresent : next.steamBoilerPresent) return false;
        if (boiler) {
          next.coffeeBoilerPresent = true;
          next.coffeeBoiler = boilerState(status->valuestring);
        } else {
          next.steamBoilerPresent = true;
          next.steamBoiler = boilerState(status->valuestring);
          const cJSON *enabled = find(output, "enabled");
          if (duplicated(enabled, "enabled")) return false;
          if (cJSON_IsBool(enabled))
            next.steamSwitch = cJSON_IsTrue(enabled) ? LaMarzoccoSteamSwitch::ON
                                                     : LaMarzoccoSteamSwitch::OFF;
        }
      }
      const cJSON *ready = find(output, "readyStartTime");
      if (duplicated(ready, "readyStartTime")) return false;
      uint32_t readyAt = 0;
      if (ready != nullptr) readyAtSeconds(ready, readyAt);
      const cJSON *target = find(output, boiler ? "targetTemperature" : "targetLevel");
      if (duplicated(target, boiler ? "targetTemperature" : "targetLevel")) return false;
      if (boiler) {
        if (ready != nullptr) next.coffeeReadyAtUtcSec = readyAt;
        // The widget carries the range this machine accepts; it is kept inside
        // the absolute bounds, and a malformed one counts as not reported.
        const uint16_t low = deciC(find(output, "targetTemperatureMin"));
        const uint16_t high = deciC(find(output, "targetTemperatureMax"));
        if (low != 0 && low < high) {
          next.targetMinDeciC = low;
          next.targetMaxDeciC = high;
        }
        if (target == nullptr) continue;
        if (!cJSON_IsNumber(target) || !std::isfinite(target->valuedouble) ||
            next.temperaturePresent) return false;
        // A target outside the machine's own range, or outside the absolute
        // bounds, is reported as no target: the frame still carries the
        // machine's power and boiler state.
        const uint16_t reported = deciC(target);
        next.temperaturePresent = true;
        next.temperatureValid = reported != 0 &&
            (next.targetMinDeciC == 0 ||
             (reported >= next.targetMinDeciC && reported <= next.targetMaxDeciC));
        next.targetDeciC = next.temperatureValid ? reported : 0;
      } else {
        next.steamByTemperature = !levelFrame;
        if (ready != nullptr) next.steamReadyAtUtcSec = readyAt;
        if (!levelFrame) next.steamLevel = LaMarzoccoSteamLevel::NONE;
        else if (target != nullptr && cJSON_IsString(target) && target->valuestring != nullptr)
          next.steamLevel = steamLevel(target->valuestring);
      }
    } else if (next.source == LaMarzoccoObservationSource::WEBSOCKET) {
      const cJSON *value = find(output, "status");
      if (duplicated(value, "status")) return false;
      if (value == nullptr) continue;
      if (!cJSON_IsString(value) || value->valuestring == nullptr ||
          next.cleaningPresent) return false;
      next.cleaningPresent = next.cleaningAvailable = true;
      const char *label = value->valuestring;
      next.cleaning = strcmp(label, "Off") == 0 ? LaMarzoccoCleaningState::OFF
          : strcmp(label, "Requested") == 0 ? LaMarzoccoCleaningState::REQUESTED
          : strcmp(label, "Cleaning") == 0 ? LaMarzoccoCleaningState::CLEANING
          : LaMarzoccoCleaningState::UNKNOWN;
      copyLaMarzoccoText(next.cleaningLabel, sizeof(next.cleaningLabel), label);
    }
  }
  const cJSON *removed = find(root, "removedWidgets");
  if (removed != nullptr && !cJSON_IsArray(removed)) return false;
  cJSON_ArrayForEach(widget, removed) {
    const char *code = cJSON_IsString(widget) ? widget->valuestring : text(widget, "code");
    if (code == nullptr) continue;
    if (strcmp(code, "CMRinseFlush") == 0) {
      next.rinsePresent = true;
      next.rinse = {};
    } else if (strcmp(code, "CMMachineStatus") == 0) {
      next.powerPresent = true;
      next.mode = LaMarzoccoObservedMode::NONE;
    } else if (strcmp(code, "CMCoffeeBoiler") == 0) {
      next.temperaturePresent = true;
      next.temperatureValid = false;
      next.targetDeciC = 0;
      next.coffeeBoilerPresent = true;
      next.coffeeBoiler = LaMarzoccoBoilerState::UNSUPPORTED;
      next.coffeeReadyAtUtcSec = 0;
    } else if (const bool byTemperature = strcmp(code, "CMSteamBoilerTemperature") == 0;
               byTemperature
                   ? !levelFrame
                   // A level removal never undoes the temperature widget this
                   // frame just read.
                   : strcmp(code, "CMSteamBoilerLevel") == 0 &&
                         !(next.steamBoilerPresent && next.steamByTemperature)) {
      next.steamByTemperature = byTemperature;
      next.steamBoilerPresent = true;
      next.steamBoiler = LaMarzoccoBoilerState::UNSUPPORTED;
      next.steamReadyAtUtcSec = 0;
      next.steamLevel = LaMarzoccoSteamLevel::UNKNOWN;
    } else if (strcmp(code, "CMBackFlush") == 0 &&
               next.source == LaMarzoccoObservationSource::WEBSOCKET) {
      if (next.cleaningPresent) return false;
      next.cleaningPresent = true;
      next.cleaningAvailable = false;
      next.cleaning = LaMarzoccoCleaningState::UNKNOWN;
      next.cleaningLabel[0] = '\0';
    }
  }
  update = next;
  // A push may carry only the progress of a command: well formed, no state.
  return widgets != nullptr || removed != nullptr || connected != nullptr ||
         (next.source == LaMarzoccoObservationSource::WEBSOCKET &&
          cJSON_IsArray(find(root, "commands")));
}

uint32_t laMarzoccoCommandKey(const char *id) {
  if (id == nullptr || id[0] == '\0') return 0;
  uint32_t hash = 2166136261U;
  for (; *id != '\0'; ++id) hash = (hash ^ static_cast<uint8_t>(*id)) * 16777619U;
  return hash | 1U;
}

uint32_t decodeLaMarzoccoCommandKey(const cJSON *answer) {
  return cJSON_IsArray(answer) ? laMarzoccoCommandKey(text(answer->child, "id")) : 0;
}

void decodeLaMarzoccoRefusals(const cJSON *root, LaMarzoccoRefusals &refusals) {
  const cJSON *commands = find(root, "commands"), *command = nullptr;
  if (!cJSON_IsArray(commands)) return;
  cJSON_ArrayForEach(command, commands) {
    const char *status = text(command, "status");
    if (status == nullptr || (strcmp(status, "Failed") != 0 && strcmp(status, "Error") != 0 &&
                              strcmp(status, "Timeout") != 0)) continue;
    const char *code = text(command, "errorCode");
    char reason[sizeof(refusals.entries[0].reason)];
    snprintf(reason, sizeof(reason), "%s%s%.32s", status, code ? " " : "", code ? code : "");
    refusals.note(laMarzoccoCommandKey(text(command, "id")), reason);
  }
}

void decodeLaMarzoccoBleToken(const cJSON *things, const char *serial, char *token, size_t capacity) {
  token[0] = '\0';
  const cJSON *thing = nullptr;
  if (!cJSON_IsArray(things)) return;
  cJSON_ArrayForEach(thing, things) {
    const char *own = text(thing, "serialNumber");
    if (own == nullptr || strcmp(own, serial) != 0) continue;
    const char *value = text(thing, "bleAuthToken");
    if (laMarzoccoBoundedText(value, capacity, false)) memcpy(token, value, strlen(value) + 1);
    return;
  }
}

bool decodeLaMarzoccoThings(const cJSON *root, const char *profileModel,
                       LaMarzoccoDiscoverySnapshot &result,
                       LaMarzoccoThingSkipped skipped) {
  if (!cJSON_IsArray(root)) return false;
  const cJSON *thing = nullptr;
  cJSON_ArrayForEach(thing, root) {
    if (result.count >= LA_MARZOCCO_MAX_ACCOUNT_MACHINES) break;
    const char *type = text(thing, "type");
    if (type == nullptr || strcmp(type, "CoffeeMachine") != 0) continue;
    const char *model = text(thing, "modelCode");
    const char *serial = text(thing, "serialNumber");
    const bool wanted = model != nullptr && strcmp(model, profileModel) == 0;
    if (!wanted || serial == nullptr || !validLaMarzoccoSerial(serial)) {
      skipped(wanted ? nullptr : model == nullptr ? "unknown" : model);
      continue;
    }
    LaMarzoccoMachineSummary &machine = result.machines[result.count++];
    std::memset(machine.serial, 0, sizeof(machine.serial));
    std::memcpy(machine.serial, serial, std::strlen(serial));  // Validated to fit.
    const char *name = text(thing, "name");
    copyLaMarzoccoText(machine.name, sizeof(machine.name),
                  name == nullptr || name[0] == '\0' ? serial : name);
  }
  return true;
}
}  // namespace openbrewbyweight
