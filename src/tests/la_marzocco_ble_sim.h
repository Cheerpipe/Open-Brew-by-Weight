#pragma once

// The Bluetooth side of the simulated controller: the radio runtime, the
// host and the machine at the other end.
#include <OpenBrewByWeightBleRuntime.h>
#include <cstring>
#include <string>

namespace blesim {
inline OpenBrewByWeightBleAdvertisementSubscriber subscriber = nullptr;
inline void reset() { subscriber = nullptr; }
// Something the scale's search hears.
inline void advertise(const std::string &name, uint8_t lastByte = 6, uint8_t type = 0) {
  OpenBrewByWeightBleAdvertisement advertisement = {{1, 2, 3, 4, 5, lastByte}, type,
                                                    static_cast<uint8_t>(name.size()), name.data()};
  if (subscriber != nullptr) subscriber(advertisement);
}
}  // namespace blesim

void openBrewByWeightBleRuntimeListen(OpenBrewByWeightBleAdvertisementSubscriber subscriber) {
  blesim::subscriber = subscriber;
}
