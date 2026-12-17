#pragma once

// The La Marzocco Bluetooth record in flash: one NVS blob (`micraBle`) of its
// own. Never part of the settings, so no backup or export carries the token
// and an older firmware ignores it. Disconnecting the account, choosing
// another machine and a factory reset erase it; an OTA update keeps it.
// Callers pass a stack copy: flash I/O must not read PSRAM.

#include "OpenBrewByWeightLaMarzoccoBleRecord.h"
#include "OpenBrewByWeightPersistence.h"
#include "OpenBrewByWeightWebAccess.h"

namespace openbrewbyweight {

constexpr const char *LA_MARZOCCO_BLE_KEY = "micraBle";
constexpr uint32_t LA_MARZOCCO_BLE_MAGIC = 0x4C4D4231U;  // "LMB1"

struct LaMarzoccoBleStored {
  uint32_t magic = LA_MARZOCCO_BLE_MAGIC;
  uint16_t version = 1;
  uint16_t structureSize = sizeof(LaMarzoccoBleStored);
  LaMarzoccoBleRecord record;
  uint32_t checksum = 0;
};
static_assert(sizeof(LaMarzoccoBleStored) == 188, "micraBle blob layout changed");

inline uint32_t laMarzoccoBleChecksum(const LaMarzoccoBleStored &stored) {
  return webAccessFnv(&stored, offsetof(LaMarzoccoBleStored, checksum));
}

inline bool validLaMarzoccoBleStored(const LaMarzoccoBleStored &stored) {
  return stored.magic == LA_MARZOCCO_BLE_MAGIC && stored.version == 1 &&
         stored.structureSize == sizeof(stored) && stored.checksum == laMarzoccoBleChecksum(stored) &&
         validLaMarzoccoBleRecord(stored.record);
}

#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST) || defined(OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST)
inline SettingsBlobLoad loadLaMarzoccoBle(LaMarzoccoBleRecord &record) {
  LaMarzoccoBleStored stored;
  const SettingsBlobLoad result =
      loadSettingsBlob(NvsSubsystem::SETTINGS, LA_MARZOCCO_BLE_KEY, stored, validLaMarzoccoBleStored);
  record = stored.record;
  return result;
}

inline bool eraseLaMarzoccoBle() {
  return eraseSettingsNvsKey(NvsSubsystem::SETTINGS, LA_MARZOCCO_BLE_KEY);
}

inline bool saveLaMarzoccoBle(const LaMarzoccoBleRecord &record) {
  if (record.isDefault()) return eraseLaMarzoccoBle();
  LaMarzoccoBleStored stored;
  stored.record = record;
  stored.checksum = laMarzoccoBleChecksum(stored);
  return saveSettingsBlob(NvsSubsystem::SETTINGS, LA_MARZOCCO_BLE_KEY, stored);
}
#endif

}  // namespace openbrewbyweight
