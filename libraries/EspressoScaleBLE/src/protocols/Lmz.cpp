#include "ScaleProtocol.h"

// The "Connected Scale" that advertises as LMZ-: Acaia Lunar hardware with an
// espresso machine maker's firmware.
// Not tested on hardware. Independent from Acaia.cpp on purpose, so completing
// it can never change a regular Acaia. Frames follow the Acaia Open Protocol
// 1.0 (https://github.com/acaia/AcaiaSDK), which does not name this scale.

namespace {

static const uint8_t IDENTIFY[20] = {
    0xef, 0xdd, 0x0b, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36,
    0x37, 0x38, 0x39, 0x30, 0x31, 0x32, 0x33, 0x34, 0x9a, 0x6d
};
static const uint8_t NOTIFICATION_REQUEST[14] = {
    0xef, 0xdd, 0x0c, 0x09, 0x00, 0x01, 0x01,
    0x02, 0x02, 0x05, 0x03, 0x04, 0x15, 0x06
};
static const uint8_t HEARTBEAT[7] =
    {0xef, 0xdd, 0x00, 0x02, 0x00, 0x02, 0x00};
static const uint8_t TARE[6] = {0xef, 0xdd, 0x04, 0x00, 0x00, 0x00};

static const uint8_t STATUS_MESSAGE = 0x08;
static const uint8_t EVENT_MESSAGE = 0x0c;
static const uint8_t TIMER_MESSAGE = 0x0d;
static const uint8_t ITEM_WEIGHT = 0x05;
static const uint8_t ITEM_BATTERY = 0x06;
static const uint8_t ITEM_TIMER = 0x07;

// The name its maker's cloud reports for the scale, for example LMZ-1A2B3C.
static const char *const kLmzPrefixes[] = {"LMZ-"};

static const ScalePayload kLmzInitWrites[] = {
    {IDENTIFY, static_cast<int>(sizeof(IDENTIFY)), "identify"},
    {NOTIFICATION_REQUEST, static_cast<int>(sizeof(NOTIFICATION_REQUEST)),
     "notification_request"}
};

// Acaia reserves the heartbeat for the original Pearl, but the only client
// known to work with a scale on this firmware sends it, so this one does too.
static const ScaleFeatureSet kLmzFeatures = {
    SCALE_CORE_FEATURES | ScaleFeatureHeartbeat |
        ScaleFeatureCommandAudibleFeedback | ScaleFeatureBatteryLevel,
    0,
    0,
    2750,
    5000,
    // Between timer commands only: a closer second one can be missed.
    250,
    // The Lunar's prior, until a real scale is measured.
    690
};

int itemDataLength(uint8_t id) {
    switch (id) {
        case ITEM_WEIGHT: return 6;
        case ITEM_BATTERY: return 1;
        case ITEM_TIMER: return 3;
        case 0x08: return 1;  // Key
        case 0x0b: return 2;  // Acknowledgement
        default: return -1;
    }
}

bool wholeFrame(const uint8_t *data, int length) {
    return length >= 6 && data[0] == 0xef &&
           scaleLmzFrameSpan(data, length) == length;
}

// Data of the first item with this id, or nullptr. An unknown id ends the
// search: its length is not documented.
const uint8_t *findItem(const uint8_t *data, int length, uint8_t id) {
    if (!wholeFrame(data, length) || data[2] != EVENT_MESSAGE) return nullptr;
    const int end = length - 2;
    for (int position = 4; position < end;) {
        const int size = itemDataLength(data[position]);
        if (size < 0 || position + 1 + size > end) return nullptr;
        if (data[position] == id) return data + position + 1;
        position += 1 + size;
    }
    return nullptr;
}

bool supportedPacketLength(int length) {
    return length >= 6 && length <= SCALE_MAX_FRAME_LENGTH;
}

bool parseWeight(const uint8_t *data, int length, float *weight) {
    const uint8_t *item = findItem(data, length, ITEM_WEIGHT);
    if (item == nullptr || item[4] > 5) return false;
    float value = static_cast<float>(scaleReadUint32LittleEndian(item));
    for (uint8_t place = 0; place < item[4]; ++place) value /= 10.0f;
    // Three or more decimal places mean the scale is set to ounces.
    if (item[4] >= 3) value *= 28.349523f;
    *weight = (item[5] & 0x02) != 0 ? -value : value;
    return scaleValidWeight(*weight);
}

bool parseTimer(const uint8_t *data, int length, uint32_t *timerMs) {
    const uint8_t *item = findItem(data, length, ITEM_TIMER);
    if (item == nullptr || !scaleLooksLikeAcaiaTimer(item[0], item[1], item[2])) {
        return false;
    }
    *timerMs = scaleAcaiaTimerToMs(item[0], item[1], item[2]);
    return true;
}

bool parseBattery(const uint8_t *data, int length, bool weightFrame,
                  uint8_t *percent) {
    (void)weightFrame;
    const uint8_t *item = findItem(data, length, ITEM_BATTERY);
    uint8_t level = item != nullptr ? item[0] : 0xff;
    // The status message carries it too, below a reserved bit.
    if (wholeFrame(data, length) && data[2] == STATUS_MESSAGE && length > 6) {
        level = data[4] & 0x7f;
    }
    if (level > 100) return false;
    *percent = level;
    return true;
}

// arg is the timer command counter of the connection.
bool encodeCommand(ScaleOp op, uint8_t arg, uint8_t *out, int *length) {
    uint8_t action = 0;
    switch (op) {
        case ScaleOp::Tare:
            return scaleCopyPayload(TARE, sizeof(TARE), out, length);
        case ScaleOp::Heartbeat:
            return scaleCopyPayload(HEARTBEAT, sizeof(HEARTBEAT), out, length);
        case ScaleOp::StartTimer: action = 0; break;
        case ScaleOp::ResetTimer: action = 1; break;
        case ScaleOp::StopTimer: action = 2; break;
        default: return false;
    }
    const uint8_t timer[7] = {0xef, 0xdd, TIMER_MESSAGE, arg, action, arg, action};
    return scaleCopyPayload(timer, sizeof(timer), out, length);
}

}  // namespace

int scaleLmzFrameSpan(const uint8_t *data, int length) {
    if (length < 1) return 0;
    if (data[0] != 0xef) {
        int skip = 1;
        while (skip < length && data[skip] != 0xef) ++skip;
        return skip;
    }
    if (length < 2) return 0;
    if (data[1] != 0xdd) return 1;
    if (length < 4) return 0;
    const int span = data[2] == TIMER_MESSAGE ? 7 : data[3] + 5;
    if (span < 6 || span > SCALE_MAX_FRAME_LENGTH) return 2;
    if (length < span) return 0;
    return scaleValidAcaiaChecksum(data, span) ? span : 2;
}

const ScaleProtocol kScaleProtocolLmz = {
    "lmz",
    "LMZ Connected Scale detected",
    "49535343-1e4d-4bd9-ba61-23c647249616",
    "49535343-8841-43f4-a8d4-ecbe34729bb3",
    kLmzPrefixes,
    sizeof(kLmzPrefixes) / sizeof(kLmzPrefixes[0]),
    kLmzFeatures,
    &supportedPacketLength,
    &parseWeight,
    &parseTimer,
    nullptr,
    &parseBattery,
    &encodeCommand,
    kLmzInitWrites,
    sizeof(kLmzInitWrites) / sizeof(kLmzInitWrites[0]),
    true,
    {nullptr, nullptr},
    &wholeFrame,
    nullptr
};
