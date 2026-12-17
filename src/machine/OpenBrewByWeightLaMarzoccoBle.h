#pragma once

// The controller's Bluetooth client for one La Marzocco machine. It knows how
// a link works and nothing of the cloud, the routes, the scale or who may ask.

#include "OpenBrewByWeightLaMarzoccoBleRecord.h"

#include <cstdint>

namespace openbrewbyweight {

class OpenBrewByWeightLaMarzoccoBle {
 public:
  // The client never searches: it waits for the machine with this serial
  // among the advertisements that the scale's own search already receives.
  void learnAddress(const char *serial);
  void stopLearning();
  // The address once it was heard; hands it over a single time.
  bool takeAddress(LaMarzoccoBleAddress &address);
};

}  // namespace openbrewbyweight
