#ifndef ScaleFeatures_h
#define ScaleFeatures_h

#include <stdint.h>

enum ScaleFeature : uint16_t {
    ScaleFeatureWeight = 1u << 0,
    ScaleFeatureTare = 1u << 1,
    ScaleFeatureStartTimer = 1u << 2,
    ScaleFeatureStopTimer = 1u << 3,
    ScaleFeatureResetTimer = 1u << 4,
    ScaleFeatureCombinedTareStart = 1u << 5,
    ScaleFeatureIndependentBeep = 1u << 6,
    ScaleFeatureVolume = 1u << 7,
    ScaleFeatureCommandAudibleFeedback = 1u << 8,
    ScaleFeatureHeartbeat = 1u << 9,
    ScaleFeaturePowerOff = 1u << 10,
    // Weight frames also carry the scale's own flow rate (parseFlowRate).
    ScaleFeatureFlowRate = 1u << 11,
    // The timer rides inside the weight frame: parseTimer is called only on
    // frames parseWeight accepted and skips its own integrity check.
    ScaleFeatureTimerInWeightFrame = 1u << 12,
    // The scale reports its battery in frames it already sends (parseBattery).
    ScaleFeatureBatteryLevel = 1u << 13,
    // ScaleOp::ResetAutoOff restarts the scale's own auto-off countdown. Not a
    // link heartbeat: the library never schedules it; the owner decides when.
    ScaleFeatureAutoOffReset = 1u << 14,
    // The connected model can report and change its mode (catalog().modes).
    ScaleFeatureModeControl = 1u << 15
};

struct ScaleFeatureSet {
    uint32_t flags;
    uint8_t volumeMin;
    uint8_t volumeMax;
    uint16_t heartbeatPeriodMs;
    uint16_t maxPacketSilenceMs;
    uint16_t minimumCommandIntervalMs;
    // Prior estimate of this protocol's weight-transport lag (reporting +
    // internal filtering); the brew-by-weight cut leads its flow by it.
    // Priors follow de1app's per-scale table (measured lag + 50 ms BLE).
    // Refine from the post-cut knee: the time from the cut until the weight
    // stops rising at the cut flow, minus the 100 ms valve latency.
    uint16_t sensorLagMs;

    bool has(ScaleFeature feature) const {
        return (flags & static_cast<uint32_t>(feature)) != 0;
    }
};

inline ScaleFeatureSet scaleFeatureSetNone() {
    return {};
}

enum class ScaleCommandResult : uint8_t {
    Ok,
    Unsupported,
    NotConnected,
    InvalidArgument,
    WriteFailed,
    Deferred
};

// Owner-only preflight after command spacing, outside all BLE locks. Returning
// false defers without writing. Tares also validate the returned RX boundary
// under the final radio-admission lock, so newer buffered data cannot pass it.
struct ScaleCommandAdmission {
    bool (*approve)(void *context, uint32_t &captureBoundary) = nullptr;
    void *context = nullptr;
};

inline bool scaleCommandOk(ScaleCommandResult result) {
    return result == ScaleCommandResult::Ok;
}

enum class ScaleOp : uint8_t {
    Tare,
    StartTimer,
    StopTimer,
    ResetTimer,
    CombinedTareStart,
    Heartbeat,
    SetVolume,
    PowerOff,
    ResetAutoOff
};

// The scale's own power-on and power-off sounds as RTTTL, for a host that
// imitates them; nullptr means unknown. Opaque here: the host validates them.
struct ScaleStockTones {
    const char *powerOn;
    const char *powerOff;
};

enum class ScaleModel : uint8_t { Unknown, BookooMini, BookooUltra };

// What a mode shows on the scale, as ScaleModeInfo::shows flags.
enum ScaleModeShows : uint8_t {
    ScaleModeShowsWeight = 1u << 0,
    ScaleModeShowsTimer = 1u << 1,
    ScaleModeShowsFlow = 1u << 2,
    ScaleModeShowsRatio = 1u << 3
};

// Facts about one mode of a scale, in words every brand shares. The library
// only states them: which mode is right, and when to set it, is the host's call.
struct ScaleModeInfo {
    const char *name;
    uint8_t shows;
    bool automatic;     // Starts and stops the timer on its own.
    bool timerCommands; // Obeys the timer commands.
};

// The code is text to show, never a value to act on.
struct ScaleCommandInfo {
    const char *name;
    const char *code;
};

// What the connected model offers. The tables are constant: they outlive the
// connection. A mode is named by its index here everywhere else.
struct ScaleCatalog {
    const ScaleCommandInfo *commands;
    const ScaleModeInfo *modes;
    uint8_t commandCount;
    uint8_t modeCount;
};

constexpr uint8_t SCALE_MODE_UNKNOWN = 0xff;

struct ScaleModeReport {
    uint32_t sequence = 0;         // Mode replies on this connection; 0 = none.
    uint32_t receivedAtMs = 0;     // When the last of them arrived.
    uint16_t firmwareVersion = 0;  // Of the scale: 401 is 4.0.1; 0 = not reported.
    uint8_t mode = SCALE_MODE_UNKNOWN;
    uint8_t hiddenModes = 0;       // Bit per index: turned off in the scale's settings.
    bool automaticBusy = false;    // An automatic mode is timing, or about to: it may
                                   // refuse a change until that ends.
    uint32_t automaticEvents = 0;  // Times an automatic mode told what it was doing.
};

#endif
