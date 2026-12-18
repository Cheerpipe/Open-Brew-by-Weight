// F5: La Marzocco cloud input: the STOMP stream over the WebSocket, split at
// arbitrary boundaries, and the JSON decoders its frames and the REST
// answers feed (dashboard, account listing, Bluetooth token, refusals).

#include "OpenBrewByWeightJsonArena.h"
#include "machine/OpenBrewByWeightLaMarzoccoBleRecord.h"
#include "machine/OpenBrewByWeightLaMarzoccoObservation.h"
#include "machine/OpenBrewByWeightLaMarzoccoStomp.h"
#include "machine/OpenBrewByWeightLaMarzoccoTypes.h"
#include "fuzz_check.h"

#include <cJSON.h>
#include <cstring>
#include <memory>
#include <vector>

namespace {

using namespace openbrewbyweight;

constexpr size_t kResponseCapacity = 16 * 1024;  // LaMarzoccoService.cpp
constexpr size_t kResponseMaxValues = 1024;

bool frameConsumer(void *, const LaMarzoccoStompFrame &frame) {
  FUZZ_CHECK(fuzzTerminated(frame.command, sizeof(frame.command)));
  FUZZ_CHECK(fuzzTerminated(frame.destination, sizeof(frame.destination)));
  FUZZ_CHECK(fuzzTerminated(frame.subscription, sizeof(frame.subscription)));
  FUZZ_CHECK(fuzzTerminated(frame.version, sizeof(frame.version)));
  FUZZ_CHECK(fuzzTerminated(frame.heartbeat, sizeof(frame.heartbeat)));
  FUZZ_CHECK(frame.body != nullptr);
  FUZZ_CHECK(frame.bodyLength <= LaMarzoccoStompDecoder::kBodyLimit);
  FUZZ_CHECK(frame.body[frame.bodyLength] == '\0');
  return true;
}

void stomp(const uint8_t *data, size_t size) {
  // Two leading bytes choose where the stream is cut into three reads.
  if (size < 2) return;
  const size_t payload = size - 2;
  const size_t first = payload == 0 ? 0 : data[0] % (payload + 1);
  const size_t second = first + (payload - first == 0 ? 0 : data[1] % (payload - first + 1));
  const std::vector<char> bytes(data + 2, data + size);
  auto decoder = std::make_unique<LaMarzoccoStompDecoder>();
  const size_t cuts[] = {0, first, second, payload};
  for (size_t part = 0; part < 3; ++part) {
    // Each read is its own exact-size buffer, as a WebSocket callback's span.
    const std::vector<char> span(bytes.begin() + cuts[part], bytes.begin() + cuts[part + 1]);
    if (!decoder->feed({span.data(), span.size()}, 1, frameConsumer, nullptr)) return;
  }
}

void cloudJson(uint8_t mode, const std::string &body) {
  cJSON *root = parseJsonDocumentWithinLimits(body.c_str(), kResponseCapacity - 1, kResponseMaxValues);
  if (root == nullptr) return;
  switch (mode % 4) {
    case 0: {
      LaMarzoccoObservation update;
      (void)decodeLaMarzoccoDashboard(root, update);
      break;
    }
    case 1: {
      LaMarzoccoDiscoverySnapshot found;
      if (decodeLaMarzoccoThings(root, "LINEA_MICRA", found, [](const char *) {}))
        FUZZ_CHECK(found.count <= std::size(found.machines));
      break;
    }
    case 2: {
      char token[LA_MARZOCCO_BLE_TOKEN_CAPACITY];
      std::memset(token, 'x', sizeof(token));
      decodeLaMarzoccoBleToken(root, "GS012345", token, sizeof(token));
      FUZZ_CHECK(fuzzTerminated(token, sizeof(token)));
      break;
    }
    default: {
      LaMarzoccoRefusals refusals;
      decodeLaMarzoccoRefusals(root, refusals);
      for (const auto &entry : refusals.entries)
        FUZZ_CHECK(fuzzTerminated(entry.reason, sizeof(entry.reason)));
      (void)decodeLaMarzoccoCommandKey(root);
      break;
    }
  }
  cJSON_Delete(root);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *bytes, size_t length) {
  const FuzzInput input(bytes, length);
  if (input.selector % 5 == 4) {
    stomp(input.data, input.size);
  } else {
    cloudJson(input.selector, input.text());
    (void)laMarzoccoCommandKey(input.text().c_str());
  }
  return 0;
}
