#include "OpenBrewByWeightBleLease.h"
#include "OpenBrewByWeightBleAnnotations.h"

// Host tests include this file after their own platform stubs.
#if defined(ESP_PLATFORM)
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#endif

namespace {

portMUX_TYPE gLeaseMux = portMUX_INITIALIZER_UNLOCKED;
BleLease gHolder OBBW_GUARDED_BY(gLeaseMux) = 0;  // Protected by gLeaseMux, like everything below.
BleLease gLastLease OBBW_GUARDED_BY(gLeaseMux) = 0;
uint32_t gFirmAtMs OBBW_GUARDED_BY(gLeaseMux) = 0;
uint32_t gRequestAtMs OBBW_GUARDED_BY(gLeaseMux) = 0;
uint32_t gYieldableRefusals OBBW_GUARDED_BY(gLeaseMux) = 0;
bool gYieldable OBBW_GUARDED_BY(gLeaseMux) = false;
bool gRequested OBBW_GUARDED_BY(gLeaseMux) = false;

uint32_t leaseNowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

bool requestedLocked(uint32_t now) OBBW_REQUIRES(gLeaseMux) {
  return gRequested && now - gRequestAtMs < kBleLeaseRequestMs;
}

}  // namespace

BleLease bleLeaseTryAcquire(bool yieldable) {
  BleLease granted = 0;
  portENTER_CRITICAL(&gLeaseMux);
  const uint32_t now = leaseNowMs();
  if (gHolder != 0 && !gYieldable && now - gFirmAtMs >= kBleFirmLeaseMs) gHolder = 0;
  if (gHolder == 0 && !(yieldable && requestedLocked(now))) {
    gLastLease = gLastLease == UINT32_MAX ? 1 : gLastLease + 1;
    granted = gHolder = gLastLease;
    gYieldable = yieldable;
    gFirmAtMs = now;
    if (!yieldable) gRequested = false;
  } else if (yieldable) {
    ++gYieldableRefusals;
  } else {
    gRequested = true;
    gRequestAtMs = now;
  }
  portEXIT_CRITICAL(&gLeaseMux);
  return granted;
}

void bleLeaseWithdraw() {
  portENTER_CRITICAL(&gLeaseMux);
  gRequested = false;
  portEXIT_CRITICAL(&gLeaseMux);
}

bool bleLeaseYieldWanted(BleLease lease) {
  portENTER_CRITICAL(&gLeaseMux);
  const bool wanted = lease != 0 && lease == gHolder && gYieldable && requestedLocked(leaseNowMs());
  portEXIT_CRITICAL(&gLeaseMux);
  return wanted;
}

bool bleLeaseKeep(BleLease lease) {
  portENTER_CRITICAL(&gLeaseMux);
  const bool held = lease != 0 && lease == gHolder;
  if (held && gYieldable) {
    gYieldable = false;
    gFirmAtMs = leaseNowMs();
  }
  portEXIT_CRITICAL(&gLeaseMux);
  return held;
}

void bleLeaseRelease(BleLease lease) {
  portENTER_CRITICAL(&gLeaseMux);
  if (lease == gHolder) gHolder = 0;
  portEXIT_CRITICAL(&gLeaseMux);
}

void bleLeaseReset() {
  portENTER_CRITICAL(&gLeaseMux);
  gHolder = 0;
  gRequested = false;
  portEXIT_CRITICAL(&gLeaseMux);
}

uint32_t bleLeaseYieldableRefusals() {
  portENTER_CRITICAL(&gLeaseMux);
  const uint32_t refusals = gYieldableRefusals;
  portEXIT_CRITICAL(&gLeaseMux);
  return refusals;
}
