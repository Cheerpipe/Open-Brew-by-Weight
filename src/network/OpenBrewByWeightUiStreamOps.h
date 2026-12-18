#pragma once

// Field validators of the Web UI stream's ops: pure functions of the parsed
// request, kept apart from the handler so host tests and fuzzing reach them.

#include "OpenBrewByWeightHistoryTypes.h"
#include "OpenBrewByWeightShotLogTypes.h"

#include <cJSON.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace openbrewbyweight {

// Shared op validation for the view-scoped record subscriptions: an exact
// field whitelist and bounded optional integers.
inline bool uiStreamKnownFields(const cJSON *message, const char *const *names, size_t count) {
  for (const cJSON *field = message->child; field; field = field->next) {
    bool ok = false;
    for (size_t index = 0; index < count && !ok; ++index)
      ok = field->string != nullptr &&
           strcmp(field->string, names[index]) == 0;
    if (!ok) return false;
  }
  return true;
}

inline bool uiStreamIntInRange(const cJSON *node, double low, double high) {
  return node == nullptr ||
         (cJSON_IsNumber(node) && node->valuedouble >= low &&
          node->valuedouble <= high && floor(node->valuedouble) == node->valuedouble);
}

// List filters: an absent one leaves `out` untouched, a malformed one
// rejects the op. History types are HistoryType names, one bit each.
__attribute__((optimize("Os")))
inline bool uiStreamParseHistoryTypes(const cJSON *types, uint8_t &out) {
  constexpr uint8_t kLast = static_cast<uint8_t>(HistoryType::CLEANING);
  if (!types) return true;
  if (!cJSON_IsArray(types) || cJSON_GetArraySize(types) > kLast + 1) return false;
  uint8_t mask = 0;
  for (const cJSON *item = types->child; item; item = item->next) {
    if (!cJSON_IsString(item)) return false;
    uint8_t type = 0;
    while (type <= kLast &&
           strcmp(item->valuestring, historyTypeName(static_cast<HistoryType>(type))) != 0)
      ++type;
    if (type > kLast) return false;
    mask |= static_cast<uint8_t>(1U << type);
  }
  out = mask;
  return true;
}

// A Shots-list filter: result names, preset ids, and scale keys from the
// Stats facets, at most SHOT_LIST_FILTER_MAX of each, and `bad`, which also
// lists the bad shots.
__attribute__((optimize("Os")))
inline bool uiStreamParseShotFilter(const cJSON *filter, ShotListFilter &out) {
  static const char *const kFields[] = {"result", "preset", "scale", "bad"};
  static const char *const kResults[] = {"on_recipe", "fast", "slow"};
  if (!filter) return true;
  if (!cJSON_IsObject(filter) || !uiStreamKnownFields(filter, kFields, 4)) return false;
  const cJSON *bad = cJSON_GetObjectItemCaseSensitive(filter, "bad");
  if (bad && !cJSON_IsBool(bad)) return false;
  const cJSON *lists[3];
  for (size_t index = 0; index < 3; ++index) {
    lists[index] = cJSON_GetObjectItemCaseSensitive(filter, kFields[index]);
    if (lists[index] && (!cJSON_IsArray(lists[index]) ||
                         cJSON_GetArraySize(lists[index]) > static_cast<int>(SHOT_LIST_FILTER_MAX)))
      return false;
  }
  ShotListFilter parsed;
  parsed.includeBad = cJSON_IsTrue(bad);
  for (const cJSON *item = lists[0] ? lists[0]->child : nullptr; item; item = item->next) {
    uint8_t result = 0;
    while (result < 3 && !(cJSON_IsString(item) && !strcmp(item->valuestring, kResults[result])))
      ++result;
    if (result == 3) return false;
    parsed.results |= static_cast<uint8_t>(1U << result);
  }
  for (const cJSON *item = lists[1] ? lists[1]->child : nullptr; item; item = item->next) {
    if (!cJSON_IsNumber(item) || !uiStreamIntInRange(item, 0, UINT8_MAX)) return false;
    parsed.presets[parsed.presetCount++] = static_cast<uint8_t>(item->valueint);
  }
  for (const cJSON *item = lists[2] ? lists[2]->child : nullptr; item; item = item->next) {
    if (!cJSON_IsNumber(item) || !uiStreamIntInRange(item, 0, UINT32_MAX)) return false;
    parsed.scales[parsed.scaleCount++] = static_cast<uint32_t>(item->valuedouble);
  }
  out = parsed;
  return true;
}

// Router DNS names and reverse-proxy hosts are longer than the device name.
constexpr size_t UI_STREAM_ORIGIN_CAPACITY = 128;

// The Origin and Host headers of one upgrade request.
struct UiStreamRequestSite {
  const char *origin, *host;
};

inline bool uiStreamOriginMatches(UiStreamRequestSite site) {
  const auto [origin, host] = site;
  if (!host || !host[0]) return false;
  char accepted[UI_STREAM_ORIGIN_CAPACITY + 12];
  snprintf(accepted, sizeof(accepted), "http://%s", host);
  if (strcmp(origin, accepted) == 0) return true;
  snprintf(accepted, sizeof(accepted), "http://%s:80", host);
  return strcmp(origin, accepted) == 0;
}

}  // namespace openbrewbyweight
