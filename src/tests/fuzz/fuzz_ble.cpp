// F4: Bluetooth input from anything in radio range, without pairing: every
// scale protocol's notification decoders in the order the client calls them,
// advertisement names, and the La Marzocco machine's advertisement and answers.

#include "ScaleProtocol.h"
#include "nimble/NimbleAdvertisement.h"
#include "OpenBrewByWeightJsonArena.h"
#include "machine/OpenBrewByWeightLaMarzoccoBleProtocol.h"
#include "fuzz_check.h"

#include <cmath>
#include <cstring>
#include <vector>

namespace {

using namespace openbrewbyweight;

constexpr int kMaxNotification = 20;  // MAX_BLE_PACKET_LENGTH of the client

// Mirrors EspressoScaleBLE's newWeightAvailable() for one queued frame.
void notification(const ScaleProtocol &protocol, const uint8_t *data, size_t size) {
  const int length = static_cast<int>(size < kMaxNotification ? size : kMaxNotification);
  // Exact-size heap copy: a read past `length` is a finding.
  const std::vector<uint8_t> frame(data, data + length);
  const uint8_t *bytes = frame.data();
  if (protocol.supportedPacketLength == nullptr || !protocol.supportedPacketLength(length))
    return;
  float weight = 0.0f;
  uint32_t timerMs = 0;
  const bool hasWeight =
      protocol.parseWeight != nullptr && protocol.parseWeight(bytes, length, &weight);
  if (hasWeight) FUZZ_CHECK(scaleValidWeight(weight));
  if (protocol.parseTimer != nullptr &&
      (hasWeight || !protocol.features.has(ScaleFeatureTimerInWeightFrame)))
    (void)protocol.parseTimer(bytes, length, &timerMs);
  uint8_t percent = 0;
  if (protocol.parseBattery != nullptr && protocol.features.has(ScaleFeatureBatteryLevel) &&
      protocol.parseBattery(bytes, length, hasWeight, &percent))
    FUZZ_CHECK(percent <= 100);
  if (protocol.ignorableFrame != nullptr) (void)protocol.ignorableFrame(bytes, length);
  float flow = 0.0f;
  if (hasWeight && protocol.parseFlowRate != nullptr &&
      protocol.features.has(ScaleFeatureFlowRate) &&
      protocol.parseFlowRate(bytes, length, &flow))
    FUZZ_CHECK(std::isfinite(flow));
}

void advertisement(const uint8_t *data, size_t size) {
  // Name fragments as ADV and scan-response fields: [length][complete][bytes].
  NimbleAdvertisementData merged = {};
  size_t at = 0;
  while (at + 2 <= size) {
    const size_t length = data[at] < size - at - 2 ? data[at] : size - at - 2;
    const std::vector<uint8_t> field(data + at + 2, data + at + 2 + length);
    nimbleAccumulateAdvertisementName(field.data(), field.size(), (data[at + 1] & 1U) != 0, merged);
    nimbleAccumulateAdvertisementUuid16(static_cast<uint16_t>(data[at] << 8 | data[at + 1]), merged);
    at += 2 + length;
  }
  FUZZ_CHECK(fuzzTerminated(merged.name, sizeof(merged.name)));
  (void)nimbleAdvertisementIsCompatible(merged);
  (void)scaleNameIsCompatible(merged.name);
  (void)scaleModelForAdvertisement(merged.name);
}

void machine(uint8_t mode, const uint8_t *data, size_t size) {
  const std::vector<uint8_t> bytes(data, data + size);
  switch (mode % 3) {
    case 0:
      (void)la_marzocco_ble::advertisesService(bytes.data(), bytes.size());
      break;
    case 1: {
      FUZZ_CHECK(la_marzocco_ble::answerLength(bytes.data(), bytes.size()) <= bytes.size());
      (void)la_marzocco_ble::decodeMachineMode(bytes.data(), bytes.size());
      const std::string name(bytes.begin(), bytes.end());
      (void)la_marzocco_ble::advertisesMachine(name.data(), name.size(), "GS012345");
      break;
    }
    default: {
      const std::string text(reinterpret_cast<const char *>(bytes.data()),
                             la_marzocco_ble::answerLength(bytes.data(), bytes.size()));
      cJSON *boilers = parseJsonDocument(text.c_str());
      if (boilers != nullptr) {
        (void)la_marzocco_ble::decodeBrewTarget(boilers);
        cJSON_Delete(boilers);
      }
      break;
    }
  }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *bytes, size_t length) {
  const FuzzInput input(bytes, length);
  const size_t protocols = scaleProtocolCount();
  if (input.selector < protocols) {
    notification(*scaleProtocolAt(input.selector), input.data, input.size);
  } else if (input.selector < protocols + 8) {
    advertisement(input.data, input.size);
  } else {
    machine(input.selector, input.data, input.size);
  }
  return 0;
}
