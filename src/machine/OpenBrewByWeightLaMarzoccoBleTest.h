#pragma once

// Temporary: the Bluetooth test buttons in Diagnostics. Everything they need
// is named bleTest and nothing else depends on it, so it can be deleted whole.

#include <cstdint>
#include <cstring>

namespace openbrewbyweight {

enum class LaMarzoccoBleTest : uint8_t { NONE, CONNECT, DISCONNECT, POWER_ON, POWER_OFF, READ, SETUP };
enum class LaMarzoccoBleTestRefusal : uint8_t { NONE, NOT_READY, POWER_DISABLED, CYCLE_ACTIVE, BUSY };

inline constexpr const char *kLaMarzoccoBleTestNames[] = {"none", "connect", "disconnect", "on", "off", "read", "setup"};
inline const char *laMarzoccoBleTestName(LaMarzoccoBleTest test) {
  return kLaMarzoccoBleTestNames[static_cast<uint8_t>(test)];
}
// NONE for an unknown name.
inline LaMarzoccoBleTest laMarzoccoBleTestFor(const char *name) {
  for (uint8_t test = 1; test < sizeof(kLaMarzoccoBleTestNames) / sizeof(kLaMarzoccoBleTestNames[0]); ++test)
    if (std::strcmp(name, kLaMarzoccoBleTestNames[test]) == 0) return static_cast<LaMarzoccoBleTest>(test);
  return LaMarzoccoBleTest::NONE;
}

struct LaMarzoccoBleTestStatus {
  LaMarzoccoBleTest test = LaMarzoccoBleTest::NONE;  // The running or last one.
  bool running = false;
  const char *result = "none";
  const char *power = "none";  // What the last reading said: "on" or "off".
  uint32_t durationMs = 0;
};

}  // namespace openbrewbyweight
