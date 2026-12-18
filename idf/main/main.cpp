#include <stdint.h>
#include "esp_attr.h"

// Small BSS probe. With ALLOW_BSS enabled this must land in PSRAM
// (typically 0x3c0xxxxx), not internal DRAM (0x3fcxxxxx). Sized just large
// enough for ./scripts/dev build to verify placement — not 8 KiB.
extern "C" {
EXT_RAM_BSS_ATTR uint8_t g_probe[256];
}

// Keep g_probe in the ELF so ./scripts/dev build can still prove ALLOW_BSS.
extern "C" void openBrewByWeightKeepBssProbe(void) {
  g_probe[0] = static_cast<uint8_t>(g_probe[0] + 1U);
}

// app_main, setup() and loop() live in the openBrewByWeight component
// (src/platform/OpenBrewByWeightEntrypoints.inc).
