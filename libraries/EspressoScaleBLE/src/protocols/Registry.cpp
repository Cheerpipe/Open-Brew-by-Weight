#include "ScaleProtocol.h"

static const ScaleProtocol *const kProtocols[] = {
    // Shares its characteristics with kScaleProtocolAcaia, which has no name
    // requirement: this name-only entry has to be tried first.
    &kScaleProtocolLmz,
    &kScaleProtocolAcaiaLegacy,
    &kScaleProtocolAcaia,
    &kScaleProtocolGenericFf11,
    &kScaleProtocolFelicita,
    &kScaleProtocolEclair,
    &kScaleProtocolDecent,
    &kScaleProtocolDifluid,
    &kScaleProtocolMyscale,
    &kScaleProtocolWeighMyBru,
    &kScaleProtocolVaria,
    &kScaleProtocolEureka,
};

const ScaleProtocol *scaleProtocolAt(size_t index) {
    if (index >= scaleProtocolCount()) {
        return nullptr;
    }
    return kProtocols[index];
}

size_t scaleProtocolCount() {
    return sizeof(kProtocols) / sizeof(kProtocols[0]);
}

bool scaleNameIsCompatible(const char *name) {
    if (name == nullptr || name[0] == '\0') {
        return false;
    }
    for (size_t i = 0; i < scaleProtocolCount(); ++i) {
        if (scaleNameMatchesProtocol(name, kProtocols[i])) {
            return true;
        }
    }
    return false;
}
