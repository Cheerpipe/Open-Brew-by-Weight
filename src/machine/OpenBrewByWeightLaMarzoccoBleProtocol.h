#pragma once

// What the machine says and understands over Bluetooth, as measured on a
// Linea Micra. Pure text and bytes: no link, no state, no permissions.

#include "OpenBrewByWeightLaMarzoccoBleRecord.h"
#include "OpenBrewByWeightLaMarzoccoTypes.h"

#include <cJSON.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace openbrewbyweight::la_marzocco_ble {

// The characteristics differ in the last byte of one UUID, in radio order:
// ??0b7847-e12b-09a8-b04b-8e0922a9abab.
inline constexpr size_t kUuidBytes = 16;
inline constexpr uint8_t kUuidBase[kUuidBytes - 1] = {0xab, 0xab, 0xa9, 0x22, 0x09, 0x8e, 0x4b, 0xb0,
                                                      0xa8, 0x09, 0x2b, 0xe1, 0x47, 0x78, 0x0b};
enum class Characteristic : uint8_t { READ, WRITE, AUTH, COUNT };
inline constexpr uint8_t kUuidLastByte[] = {0x0a, 0x0b, 0x0d};

// Which characteristic a 128-bit UUID names; COUNT for any other.
inline Characteristic characteristicFor(const uint8_t (&uuid)[kUuidBytes]) {
  uint8_t index = 0;
  while (index < static_cast<uint8_t>(Characteristic::COUNT) &&
         (std::memcmp(uuid, kUuidBase, sizeof(kUuidBase)) != 0 ||
          uuid[kUuidBytes - 1] != kUuidLastByte[index]))
    ++index;
  return static_cast<Characteristic>(index);
}

// The longest attribute value Bluetooth allows; a longer answer is refused.
inline constexpr size_t kAnswerCapacity = 512;
inline constexpr size_t kCommandCapacity = 112;

// Written to READ with its final NUL; the answer is then read from it.
inline constexpr char kMachineMode[] = "machineMode";
inline constexpr char kBoilers[] = "boilers";

inline bool validToken(const char *token) {
  return laMarzoccoBoundedText(token, LA_MARZOCCO_BLE_TOKEN_CAPACITY, false);
}

// The advertised name is <model>_<serial>, such as MICRA_MR001234. The model
// differs between machines; the serial is the only proof of which one it is.
inline bool advertisesMachine(const char *name, size_t length, const char *serial) {
  const size_t digits = serial == nullptr ? 0 : std::strlen(serial);
  if (name == nullptr || digits == 0 || length < digits + 2 || name[length - digits - 1] != '_') return false;
  const auto upper = [](char value) {
    return value >= 'a' && value <= 'z' ? static_cast<char>(value - 'a' + 'A') : value;
  };
  for (size_t i = 0; i < digits; ++i)
    if (upper(name[length - digits + i]) != upper(serial[i])) return false;
  return true;
}

// Whether an advertisement names the service of these machines,
// d30a7847-e12b-09a8-b04b-8e0922a9abab. It travels in the main advertisement,
// heard without asking; the name comes only in the answer to a scan request.
inline bool advertisesService(const uint8_t *data, size_t length) {
  static constexpr uint8_t kEnd[] = {0x0a, 0xd3};
  constexpr size_t kCommon = kUuidBytes - sizeof(kEnd);
  for (size_t at = 0; at + 1 < length && data[at] != 0; at += data[at] + 1U) {
    const size_t end = at + 1 + data[at];
    if (end > length) return false;
    if (data[at + 1] != 0x06 && data[at + 1] != 0x07) continue;  // Lists of 128-bit services.
    for (size_t uuid = at + 2; uuid + kUuidBytes <= end; uuid += kUuidBytes)
      if (std::memcmp(data + uuid, kUuidBase, kCommon) == 0 &&
          std::memcmp(data + uuid + kCommon, kEnd, sizeof(kEnd)) == 0) return true;
  }
  return false;
}

// Commands, written to WRITE. Each returns the bytes to send, the final NUL
// included, or 0. The machine's answer to them proves nothing: it says
// "power on" to a standby order too.
inline size_t encodePower(char (&out)[kCommandCapacity], bool on) {
  const int length = std::snprintf(out, sizeof(out),
      "{\"name\":\"MachineChangeMode\",\"parameter\":{\"mode\":\"%s\"}}",
      on ? "BrewingMode" : "StandBy");
  return static_cast<size_t>(length) + 1;
}
inline size_t encodeBrewTarget(char (&out)[kCommandCapacity], uint16_t deciC) {
  if (deciC < LA_MARZOCCO_BREW_TARGET_MIN_DECI_C || deciC > LA_MARZOCCO_BREW_TARGET_MAX_DECI_C) return 0;
  const int length = std::snprintf(out, sizeof(out),
      "{\"name\":\"SettingBoilerTarget\",\"parameter\":{\"identifier\":\"CoffeeBoiler1\",\"value\":%u.%u}}",
      deciC / 10U, deciC % 10U);
  return static_cast<size_t>(length) + 1;
}

// The text of an answer: it ends at its first NUL, or fills the value.
inline size_t answerLength(const uint8_t *answer, size_t length) {
  const void *end = length == 0 ? nullptr : std::memchr(answer, 0, length);
  return end == nullptr ? length : static_cast<size_t>(static_cast<const uint8_t *>(end) - answer);
}

// Exactly one of the two known modes. Anything else is no reading: it is
// never taken for a machine that is off.
inline LaMarzoccoPowerState decodeMachineMode(const uint8_t *answer, size_t length) {
  const size_t text = answerLength(answer, length);
  const auto is = [&](const char *mode) {
    return text == std::strlen(mode) && std::memcmp(answer, mode, text) == 0;
  };
  return is("\"BrewingMode\"") ? LaMarzoccoPowerState::ON
      : is("\"StandBy\"") ? LaMarzoccoPowerState::OFF : LaMarzoccoPowerState::UNKNOWN;
}

// The brew target the machine holds, 0 when the answer does not say it.
inline uint16_t decodeBrewTarget(const cJSON *boilers) {
  if (!cJSON_IsArray(boilers)) return 0;
  const cJSON *boiler = nullptr;
  cJSON_ArrayForEach(boiler, boilers) {
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(boiler, "id");
    if (!cJSON_IsString(id) || std::strcmp(id->valuestring, "CoffeeBoiler1") != 0) continue;
    const cJSON *target = cJSON_GetObjectItemCaseSensitive(boiler, "target");
    if (!cJSON_IsNumber(target) || !std::isfinite(target->valuedouble)) return 0;
    const double deciC = std::round(target->valuedouble * 10.0);
    return deciC < LA_MARZOCCO_BREW_TARGET_MIN_DECI_C || deciC > LA_MARZOCCO_BREW_TARGET_MAX_DECI_C
               ? 0 : static_cast<uint16_t>(deciC);
  }
  return 0;
}

}  // namespace openbrewbyweight::la_marzocco_ble
