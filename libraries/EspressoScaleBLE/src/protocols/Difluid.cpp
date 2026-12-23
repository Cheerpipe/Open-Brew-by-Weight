#include "ScaleProtocol.h"

namespace {

static const uint8_t TARE_DIFLUID[7] =
    {0xdf, 0xdf, 0x03, 0x02, 0x01, 0x01, 0xc5};
static const uint8_t UNIT_GRAM[7] =
    {0xdf, 0xdf, 0x01, 0x04, 0x01, 0x00, 0xc4};
static const uint8_t AUTO_NOTIFY[7] =
    {0xdf, 0xdf, 0x01, 0x00, 0x01, 0x01, 0xc1};
// Get Device Status: its reply also carries the battery level.
static const uint8_t HEARTBEAT_DIFLUID[6] =
    {0xdf, 0xdf, 0x03, 0x05, 0x00, 0xc6};
// Power button long press, which DiFluid documents as shutdown.
static const uint8_t POWER_OFF_DIFLUID[7] =
    {0xdf, 0xdf, 0x03, 0x04, 0x01, 0x01, 0xc7};

// The Ti may also advertise a short "MB Ti" name (Beanconqueror, GaggiMate);
// its exact case is unconfirmed on hardware.
static const char *const kDifluidPrefixes[] = {"Microbalance", "MB Ti",
                                               "Mb Ti"};

static const ScalePayload kDifluidInitWrites[] = {
    {UNIT_GRAM, static_cast<int>(sizeof(UNIT_GRAM)), "unit_gram"},
    {AUTO_NOTIFY, static_cast<int>(sizeof(AUTO_NOTIFY)), "auto_notify"}
};

static const ScaleFeatureSet kDifluidFeatures = {
    ScaleFeatureWeight | ScaleFeatureTare | ScaleFeatureHeartbeat |
        ScaleFeaturePowerOff | ScaleFeatureFlowRate | ScaleFeatureBatteryLevel,
    0,
    0,
    // No published keep-alive timeout: assume one no shorter than the 5 s
    // Decent-class timeout, so 2 s keeps more than 50% margin.
    2000,
    5000,
    0,
    300
};

uint8_t difluidChecksum(const uint8_t *data, int length) {
    uint16_t sum = 0;
    for (int i = 0; i < length - 1; ++i) {
        sum = static_cast<uint16_t>(sum + data[i]);
    }
    return static_cast<uint8_t>(sum & 0xff);
}

// Every frame shares one layout: DF DF func cmd dataLen data... checksum.
// Command echoes are 7 bytes, the status reply 14 and weight frames 19-20.
bool difluidSupportedPacketLength(int length) {
    return length >= 6 && length <= SCALE_MAX_PACKET_LENGTH;
}

bool difluidFrame(const uint8_t *data, int length) {
    return length >= 6 && data[0] == 0xdf && data[1] == 0xdf &&
           length >= 6 + static_cast<int>(data[4]) &&
           difluidChecksum(data, length) == data[length - 1];
}

// Sensor data: Data0-3 signed weight, Data4-5 flow x10, Data12 the unit the
// scale shows, which a double press of its power button can still change.
bool parseDifluidWeight(const uint8_t *data, int length, float *weight) {
    if (!difluidFrame(data, length) || data[2] != 0x03 || data[3] != 0x00 ||
        data[4] < 13) {
        return false;
    }
    const int32_t raw = static_cast<int32_t>(
        (static_cast<uint32_t>(data[5]) << 24) |
        (static_cast<uint32_t>(data[6]) << 16) |
        (static_cast<uint32_t>(data[7]) << 8) | data[8]);
    switch (data[17]) {
        case 0: *weight = static_cast<float>(raw) / 10.0f; break;
        case 1: *weight = static_cast<float>(raw) / 1000.0f * 28.349523125f; break;
        default: return false;
    }
    return scaleValidWeight(*weight);
}

bool parseDifluidFlowRate(const uint8_t *data, int length,
                          float *gramsPerSecond) {
    if (length < 19 || data[17] != 0) return false;
    *gramsPerSecond =
        static_cast<int16_t>((data[9] << 8) | data[10]) / 10.0f;
    return true;
}

bool parseDifluidBattery(const uint8_t *data, int length, bool weightFrame,
                         uint8_t *percent) {
    if (weightFrame || !difluidFrame(data, length) || data[2] != 0x03 ||
        data[3] != 0x05 || data[4] < 2 || data[6] > 100) {
        return false;
    }
    *percent = data[6];
    return true;
}

bool encodeDifluidCommand(ScaleOp op, uint8_t arg, uint8_t *out, int *length) {
    (void)arg;
    switch (op) {
        case ScaleOp::Tare:
            return scaleCopyPayload(TARE_DIFLUID, sizeof(TARE_DIFLUID), out,
                               length);
        case ScaleOp::Heartbeat:
            return scaleCopyPayload(HEARTBEAT_DIFLUID, sizeof(HEARTBEAT_DIFLUID),
                               out, length);
        case ScaleOp::PowerOff:
            return scaleCopyPayload(POWER_OFF_DIFLUID, sizeof(POWER_OFF_DIFLUID),
                               out, length);
        default:
            break;
    }
    return false;
}

} // namespace

const ScaleProtocol kScaleProtocolDifluid = {
    "difluid",
    "DiFluid Microbalance detected",
    "aa01",
    "aa01",
    kDifluidPrefixes,
    sizeof(kDifluidPrefixes) / sizeof(kDifluidPrefixes[0]),
    kDifluidFeatures,
    &difluidSupportedPacketLength,
    &parseDifluidWeight,
    nullptr,
    &parseDifluidFlowRate,
    &parseDifluidBattery,
    &encodeDifluidCommand,
    kDifluidInitWrites,
    sizeof(kDifluidInitWrites) / sizeof(kDifluidInitWrites[0]),
    false,
    {nullptr, nullptr},
    // Setting echoes, button events and other replies on the shared channel.
    &difluidFrame,
    nullptr
};
