#pragma once

#include "OpenBrewByWeightDomain.h"

namespace openbrewbyweight {

struct RuntimeSettingsChange {
  const RuntimeConfig &before;
  const RuntimeConfig &after;
};

struct RuntimeSettingsSubscription {
  bool (*changed)(const RuntimeSettingsChange &);
  void (*notify)(const RuntimeConfig &after);
};

template <size_t N>
inline void dispatchRuntimeSettingsChanges(
    const RuntimeConfig &before, const RuntimeConfig &after,
    const RuntimeSettingsSubscription (&subscribers)[N]) {
  for (const auto &subscriber : subscribers)
    if (subscriber.changed({before, after})) subscriber.notify(after);
}

}  // namespace openbrewbyweight
