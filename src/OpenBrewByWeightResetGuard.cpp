#include "OpenBrewByWeightResetGuard.h"

#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
namespace openbrewbyweight::detail {

// Declared before the safety record because GCC lays these out last to first:
// the record keeps its address, so the boot after an update still finds the
// one the previous firmware left.
RTC_NOINIT_ATTR volatile uint32_t restartCauseNote;
RTC_NOINIT_ATTR volatile SafetyResetRecord safetyResetRecord;
uint32_t resetUptimeLastCheckpointMs = 0;

}  // namespace openbrewbyweight::detail
#endif
