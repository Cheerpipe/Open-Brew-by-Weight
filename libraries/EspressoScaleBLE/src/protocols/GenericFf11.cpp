#include "ScaleProtocol.h"

namespace {

static const uint8_t GENERIC_PRODUCT = 0x03;
static const uint8_t GENERIC_TYPE = 0x0a;

static const char *const kGenericPrefixes[] = {"BOOKO"};

static const ScaleFeatureSet kGenericFeatures = {
    SCALE_CORE_FEATURES | ScaleFeatureCombinedTareStart |
        ScaleFeatureIndependentBeep | ScaleFeatureVolume |
        ScaleFeatureCommandAudibleFeedback | ScaleFeaturePowerOff |
        ScaleFeatureFlowRate | ScaleFeatureTimerInWeightFrame |
        ScaleFeatureBatteryLevel | ScaleFeatureAutoOffReset,
    0,
    5,
    0,
    8000,
    100,
    // Themis Mini on a Linea Micra: the post-cut knee sat at 0.55 +/- 0.01 s
    // over 19 shots (2026-11); minus the 100 ms valve latency. de1app's
    // 500 ms was never measured for Bookoo.
    450
};

void fillGenericCommand(uint8_t out[6], uint8_t data1, uint8_t data2, uint8_t data3) {
    out[0] = GENERIC_PRODUCT;
    out[1] = GENERIC_TYPE;
    out[2] = data1;
    out[3] = data2;
    out[4] = data3;
    out[5] = static_cast<uint8_t>(out[0] ^ out[1] ^ out[2] ^ out[3] ^ out[4]);
}

bool genericSupportedPacketLength(int length) {
    return length == 20;
}

// Weight and flow share the sign convention; the spec leaves its bytes open.
bool genericSign(uint8_t sign) {
    return sign == '-' || sign == '+' || sign == ' ' || sign == 0x00;
}

bool parseGenericWeight(const uint8_t *data, int length, float *weight) {
    if (length != 20 || data[0] != 0x03 || data[1] != 0x0b ||
        !genericSign(data[6]) || scaleXorBytes(data, 19) != data[19]) {
        return false;
    }
    // Bookoo weighs in tenths but sends them as float32 x100 truncated, so
    // 36.1 g arrives as 3609; rounding to tenths restores the shown value.
    const uint32_t tenths = (((static_cast<uint32_t>(data[7]) << 16) |
                              (static_cast<uint32_t>(data[8]) << 8) | data[9]) +
                             5) / 10;
    *weight = static_cast<float>(tenths) / 10.0f;
    if (data[6] == '-') {
        *weight = -*weight;
    }
    return scaleValidWeight(*weight);
}

// Timer and flow decode frames parseWeight already verified
// (ScaleFeatureTimerInWeightFrame); only the bounds are rechecked.
bool parseGenericTimer(const uint8_t *data, int length, uint32_t *timerMs) {
    if (length != 20) return false;
    *timerMs = (static_cast<uint32_t>(data[2]) << 16) |
               (static_cast<uint32_t>(data[3]) << 8) | data[4];
    return true;
}

// Byte 10 is the flow sign, bytes 11-12 the flow x100 (big endian).
bool parseGenericFlowRate(const uint8_t *data, int length, float *gramsPerSecond) {
    if (length != 20 || !genericSign(data[10])) return false;
    const float rate =
        static_cast<float>((static_cast<uint16_t>(data[11]) << 8) | data[12]) / 100.0f;
    *gramsPerSecond = data[10] == '-' ? -rate : rate;
    return true;
}

// Byte 13 is the battery percent of a frame parseWeight accepted.
bool parseGenericBattery(const uint8_t *data, int length, bool weightFrame,
                         uint8_t *percent) {
    if (!weightFrame || length != 20 || data[13] > 100) return false;
    *percent = data[13];
    return true;
}

bool encodeGenericCommand(ScaleOp op, uint8_t arg, uint8_t *out, int *length) {
    const uint8_t code = scaleBookooOpcode(op);
    if (code == 0) return false;
    uint8_t command[6];
    fillGenericCommand(command, code, 0x00,
                       op == ScaleOp::SetVolume ? arg : 0);
    return scaleCopyPayload(command, sizeof(command), out, length);
}

// Documented frame types that carry no weight: automatic-mode events (0x0d,
// Ultra beta V3.2.4+/V4.0.0+) and powder weight (0x0f, same releases). Both
// are 20-byte frames that may arrive on the weight characteristic: valid
// traffic, never corrupt packets.
bool genericIgnorableFrame(const uint8_t *data, int length) {
    return length == 20 && data[0] == 0x03 &&
           (data[1] == 0x0d || data[1] == 0x0f) &&
           scaleXorBytes(data, 19) == data[19];
}

// Modes. The Ultra's 0x0c and its firmware request (0x0a) come from BooKoo's
// document (2026-12-08). The mode request (0x0f), its reply (0x0e) and
// everything about the Mini come from community projects: not tried yet on a
// real scale.
static const uint8_t GENERIC_FIRMWARE_REPLY = 0x0c;
static const uint8_t GENERIC_MODE_REPLY = 0x0e;
static const uint8_t GENERIC_SELECT_MODE = 0x0c;
static const uint8_t kFirmwareRequest[] = {0x03, 0x0a, 0x0a, 0x00, 0x00, 0x03};
static const uint8_t kModeRequest[] = {0x03, 0x0a, 0x0f, 0x00, 0x00, 0x06};

static const ScaleCommandInfo kGenericCommands[] = {
    {"Tare", "0x01"}, {"Volume", "0x02"}, {"Start timer", "0x04"},
    {"Stop timer", "0x05"}, {"Reset timer", "0x06"},
    {"Tare and start timer", "0x07"}, {"Set mode", "0x0C"},
    {"Read mode", "0x0F"}, {"Power off", "0x15"}};

// The Ultra adds an auto variant to its flow and ratio modes: index 0 is
// weight, then each mode takes two entries, manual and automatic.
static const ScaleModeInfo kUltraModes[] = {
    {"weight", ScaleModeShowsWeight, false, false},
    {"flow, auto off", ScaleModeShowsWeight | ScaleModeShowsTimer | ScaleModeShowsFlow,
     false, true},
    {"flow, auto on", ScaleModeShowsWeight | ScaleModeShowsTimer | ScaleModeShowsFlow,
     true, false},
    {"ratio, auto off", ScaleModeShowsWeight | ScaleModeShowsTimer | ScaleModeShowsRatio,
     false, true},
    {"ratio, auto on", ScaleModeShowsWeight | ScaleModeShowsTimer | ScaleModeShowsRatio,
     true, false}};

static const ScaleModeInfo kMiniModes[] = {
    {"flow", ScaleModeShowsWeight | ScaleModeShowsFlow, false, false},
    {"timer", ScaleModeShowsWeight | ScaleModeShowsTimer, false, true},
    {"auto", ScaleModeShowsWeight | ScaleModeShowsTimer, true, false}};

bool encodeGenericMode(uint8_t mode, uint8_t submode, uint8_t *out, int *length) {
    uint8_t command[6];
    fillGenericCommand(command, GENERIC_SELECT_MODE, mode, submode);
    return scaleCopyPayload(command, sizeof(command), out, length);
}

// Ultra V3.2.0 to V4.x takes the auto variant as a submode, 1 manual or 2
// automatic. V3.0.4 to V3.1.2 has no submode, so only the manual ones exist.
bool encodeUltraMode(uint8_t mode, uint16_t firmwareVersion, uint8_t *out,
                     int *length) {
    const uint8_t rawMode = static_cast<uint8_t>((mode + 1) / 2);
    const bool automatic = mode != 0 && mode % 2 == 0;
    if (firmwareVersion >= 320 && firmwareVersion < 500) {
        return encodeGenericMode(rawMode, mode == 0 ? 0 : automatic ? 2 : 1, out, length);
    }
    return firmwareVersion >= 304 && firmwareVersion <= 312 && !automatic &&
           encodeGenericMode(rawMode, 0, out, length);
}

bool encodeMiniMode(uint8_t mode, uint16_t, uint8_t *out, int *length) {
    return encodeGenericMode(mode, 0, out, length);
}

// Accepts a firmware or a mode reply. The firmware is a decimal number, 401
// for 4.0.1. A mode reply holds the mode, the modes shown on the scale (a bit
// each) and, on the Ultra, the submodes of flow and ratio.
ScaleModeReply parseGenericReply(const uint8_t *data, int length,
                                 ScaleModeReport *report) {
    if (length < 6 || length > SCALE_MAX_PACKET_LENGTH || data[0] != GENERIC_PRODUCT ||
        scaleXorBytes(data, length - 1) != data[length - 1]) {
        return ScaleModeReply::None;
    }
    if (data[1] == GENERIC_FIRMWARE_REPLY) {
        const uint16_t version = static_cast<uint16_t>((data[2] << 8) | data[3]);
        report->firmwareVersion = version < 1000 ? version : 0;
        return ScaleModeReply::Firmware;
    }
    return data[1] == GENERIC_MODE_REPLY ? ScaleModeReply::Mode : ScaleModeReply::None;
}

// The Ultra also tells each step of an automatic measurement: 0 stopped,
// 1 started, 2 ready, 3 left ready, 4 finished. Only the last two leave it idle.
ScaleModeReply parseUltraReply(const uint8_t *data, int length,
                               ScaleModeReport *report) {
    if (genericIgnorableFrame(data, length) && data[1] == 0x0d) {
        report->automaticBusy = data[2] < 3;
        return ScaleModeReply::Automatic;
    }
    const ScaleModeReply reply = parseGenericReply(data, length, report);
    if (reply != ScaleModeReply::Mode) return reply;
    const uint8_t rawMode = data[2];
    const uint8_t hidden = static_cast<uint8_t>(~data[3]);
    report->hiddenModes = static_cast<uint8_t>((hidden & 1) | ((hidden & 2) ? 0x06 : 0) |
                                               ((hidden & 4) ? 0x18 : 0));
    report->mode = rawMode == 0 ? 0 : SCALE_MODE_UNKNOWN;
    if (rawMode == 1 || rawMode == 2) {
        // Without submode bytes the scale has no auto variant to report.
        const uint8_t submode = length < 7 ? 1 : data[3 + rawMode];
        if (submode == 1 || submode == 2) {
            report->mode = static_cast<uint8_t>(rawMode * 2 + submode - 2);
        }
    }
    return reply;
}

ScaleModeReply parseMiniReply(const uint8_t *data, int length,
                              ScaleModeReport *report) {
    const ScaleModeReply reply = parseGenericReply(data, length, report);
    if (reply != ScaleModeReply::Mode) return reply;
    report->hiddenModes = static_cast<uint8_t>(~data[3] & 0x07);
    report->mode = data[2] < 3 ? data[2] : SCALE_MODE_UNKNOWN;
    return reply;
}

constexpr uint8_t kGenericCommandCount =
    sizeof(kGenericCommands) / sizeof(kGenericCommands[0]);
constexpr ScalePayload kReadFirmware = {kFirmwareRequest, sizeof(kFirmwareRequest),
                                        "read_firmware"};
constexpr ScalePayload kReadMode = {kModeRequest, sizeof(kModeRequest), "read_mode"};

const ScaleModelSupport kUltraSupport = {
    {kGenericCommands, kUltraModes, kGenericCommandCount,
     sizeof(kUltraModes) / sizeof(kUltraModes[0])},
    {true, kReadFirmware, kReadMode, &encodeUltraMode, &parseUltraReply}};
const ScaleModelSupport kMiniSupport = {
    {kGenericCommands, kMiniModes, kGenericCommandCount,
     sizeof(kMiniModes) / sizeof(kMiniModes[0])},
    {true, kReadFirmware, kReadMode, &encodeMiniMode, &parseMiniReply}};

const ScaleModelSupport *genericModelSupport(ScaleModel model) {
    return model == ScaleModel::BookooUltra ? &kUltraSupport
           : model == ScaleModel::BookooMini ? &kMiniSupport : nullptr;
}

} // namespace

const ScaleProtocol kScaleProtocolGenericFf11 = {
    "bookoo_generic",
    "Generic scale detected",
    "ff11",
    "ff12",
    kGenericPrefixes,
    sizeof(kGenericPrefixes) / sizeof(kGenericPrefixes[0]),
    kGenericFeatures,
    &genericSupportedPacketLength,
    &parseGenericWeight,
    &parseGenericTimer,
    &parseGenericFlowRate,
    &parseGenericBattery,
    &encodeGenericCommand,
    nullptr,
    0,
    false,
    {"bookoo:d=16,o=6,b=100:16c6,16g6,16f6,16c7",
     "bookoo-off:d=16,o=6,b=100:16c7,16c6"},
    &genericIgnorableFrame,
    &genericModelSupport
};
