#pragma once

// What the controller keeps to reach the selected machine over Bluetooth
// while its cloud is down. The token and the address belong to one serial.

#include "OpenBrewByWeightLaMarzoccoSettings.h"

#include <cstdint>
#include <cstring>
#include <type_traits>

namespace openbrewbyweight {

constexpr size_t LA_MARZOCCO_BLE_TOKEN_CAPACITY = 129;

struct LaMarzoccoBleAddress {
  uint8_t value[6] = {};
  uint8_t type = 0;
  uint8_t known = 0;
};

struct LaMarzoccoBleRecord {
  char serial[LA_MARZOCCO_SERIAL_CAPACITY] = {};
  char token[LA_MARZOCCO_BLE_TOKEN_CAPACITY] = {};
  LaMarzoccoBleAddress address;
  // The brew range the machine last reported through the cloud; 0 for none.
  uint16_t targetMinDeciC = 0;
  uint16_t targetMaxDeciC = 0;
  uint8_t fallback = 1;  // Use Bluetooth when the cloud is down: on unless turned off.
  uint8_t reserved = 0;

  // The option is the owner's and outlives the machine.
  void forgetMachine() {
    const uint8_t keep = fallback;
    volatile uint8_t *bytes = reinterpret_cast<volatile uint8_t *>(this);
    for (size_t index = 0; index < sizeof(*this); ++index) bytes[index] = 0;
    fallback = keep;
  }
  // Keeps only what belongs to the selected machine; false when nothing changed.
  bool adopt(const LaMarzoccoPersistedSettings &settings) {
    const char *selected = settings.accountConfigured ? settings.selectedSerial : "";
    if (std::strcmp(serial, selected) == 0) return false;
    forgetMachine();
    std::memcpy(serial, selected, strnlen(selected, sizeof(serial) - 1));
    return true;
  }
  // Nothing worth storing: a missing record means exactly this.
  bool isDefault() const {
    return fallback == 1 && serial[0] == '\0';
  }
};
static_assert(sizeof(LaMarzoccoBleRecord) == 176 && std::is_trivially_copyable<LaMarzoccoBleRecord>::value,
              "La Marzocco Bluetooth record layout changed");

inline bool validLaMarzoccoBleRecord(const LaMarzoccoBleRecord &record) {
  return (record.serial[0] == '\0' || validLaMarzoccoSerial(record.serial)) &&
         laMarzoccoBoundedText(record.token, sizeof(record.token), true) &&
         (record.serial[0] != '\0' || (record.token[0] == '\0' && !record.address.known)) &&
         record.address.known <= 1 && record.fallback <= 1 &&
         (record.targetMinDeciC == 0 ? record.targetMaxDeciC == 0
              : record.targetMinDeciC >= LA_MARZOCCO_BREW_TARGET_MIN_DECI_C &&
                    record.targetMinDeciC < record.targetMaxDeciC &&
                    record.targetMaxDeciC <= LA_MARZOCCO_BREW_TARGET_MAX_DECI_C);
}

}  // namespace openbrewbyweight
