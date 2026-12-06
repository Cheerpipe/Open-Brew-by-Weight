#pragma once

#include "OpenBrewByWeightLaMarzoccoSettings.h"
#include "OpenBrewByWeightTimingTypes.h"

#include <cstdint>

namespace openbrewbyweight {

// ScaleDisconnectReason::REMOTE_DISCONNECTED is the only disconnect treated
// as an explicit, scale-initiated power-off. The numeric value mirrors the
// BLE library enum (see scaleDisconnectReasonName); supervision timeouts,
// packet timeouts, scan failures, and firmware-requested disconnects never
// match, so radio silence cannot turn the machine off.
constexpr uint8_t LA_MARZOCCO_SCALE_EXPLICIT_DISCONNECT = 9;

// Machine-side policy for turning the Micra off when the scale powers off.
// The stopper only forwards scale link edges and relay state each loop; this
// tracker owns the eligibility rules and the grace window, and the Micra
// cloud service owns the standby command.
class LaMarzoccoScaleShutdownTracker {
 public:
  struct Snapshot {
    uint32_t disconnectSequence = 0;
    uint8_t disconnectReason = 0;
    bool linkUp = false;
    bool relayClosed = false;
    bool disconnectCommanded = false;  // the controller powered the scale off
  };

  // Returns true exactly once per accepted trigger: an explicit scale
  // power-off observed while the relay was open stayed offline for the
  // configured grace window with the option and account still active.
  bool service(uint32_t now, const Snapshot &observed, uint8_t laMarzoccoOptions,
               bool accountConfigured) {
    const bool enabled =
        accountConfigured &&
        (laMarzoccoOptions & LA_MARZOCCO_SHUTDOWN_WITH_SCALE) != 0;
    if (observed.disconnectSequence != lastDisconnectSequence_) {
      lastDisconnectSequence_ = observed.disconnectSequence;
      // A closed relay (shot or rinse in progress, wake passthrough) means
      // the event is ignored completely, never deferred. So is a power-off
      // the controller sent itself (the machine turned off first).
      pending_ = enabled && !observed.linkUp && !observed.relayClosed &&
                 !observed.disconnectCommanded &&
                 observed.disconnectReason == LA_MARZOCCO_SCALE_EXPLICIT_DISCONNECT;
      fireAtMs_ = now + graceMs(laMarzoccoOptions);
    } else if (pending_) {
      if (observed.linkUp || !enabled) pending_ = false;
    }
    if (!pending_) return false;
    if (tickBefore(now, fireAtMs_)) return false;
    pending_ = false;
    // A relay that closed during the grace window cancels the shutdown;
    // the machine is never powered off while brewing.
    return !observed.relayClosed;
  }

#if defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
  bool pending() const { return pending_; }
#endif

 private:
  static uint32_t graceMs(uint8_t laMarzoccoOptions) {
    return 1000U * laMarzoccoShutdownGraceSeconds(laMarzoccoOptions);
  }

  uint32_t lastDisconnectSequence_ = 0;
  uint32_t fireAtMs_ = 0;
  bool pending_ = false;
};

}  // namespace openbrewbyweight
