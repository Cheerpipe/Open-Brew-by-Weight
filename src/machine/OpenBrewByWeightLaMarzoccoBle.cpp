#include "OpenBrewByWeightLaMarzoccoBle.h"
#include "OpenBrewByWeightLaMarzoccoBleProtocol.h"

#include <OpenBrewByWeightBleRuntime.h>
#include <freertos/FreeRTOS.h>

#include <cstring>

namespace openbrewbyweight {
namespace {

portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;
// Shared with the host task, under gMux.
char gWantedSerial[LA_MARZOCCO_SERIAL_CAPACITY] = {};
LaMarzoccoBleAddress gHeard;

// Host task. Runs for every named advertisement while an address is wanted.
void onAdvertisement(const OpenBrewByWeightBleAdvertisement &advertisement) {
  portENTER_CRITICAL(&gMux);
  if (!gHeard.known && la_marzocco_ble::advertisesMachine(advertisement.name, advertisement.nameLength,
                                                          gWantedSerial)) {
    std::memcpy(gHeard.value, advertisement.address, sizeof(gHeard.value));
    gHeard.type = advertisement.addressType;
    gHeard.known = 1;
  }
  portEXIT_CRITICAL(&gMux);
}

}  // namespace

void OpenBrewByWeightLaMarzoccoBle::learnAddress(const char *serial) {
  portENTER_CRITICAL(&gMux);
  if (std::strncmp(gWantedSerial, serial, sizeof(gWantedSerial)) != 0) {
    std::strncpy(gWantedSerial, serial, sizeof(gWantedSerial) - 1);
    gHeard = {};
  }
  portEXIT_CRITICAL(&gMux);
  openBrewByWeightBleRuntimeListen(onAdvertisement);
}

void OpenBrewByWeightLaMarzoccoBle::stopLearning() {
  openBrewByWeightBleRuntimeListen(nullptr);
  portENTER_CRITICAL(&gMux);
  gWantedSerial[0] = '\0';
  gHeard = {};
  portEXIT_CRITICAL(&gMux);
}

bool OpenBrewByWeightLaMarzoccoBle::takeAddress(LaMarzoccoBleAddress &address) {
  portENTER_CRITICAL(&gMux);
  const bool heard = gHeard.known != 0;
  if (heard) address = gHeard;
  portEXIT_CRITICAL(&gMux);
  if (heard) stopLearning();
  return heard;
}

}  // namespace openbrewbyweight
