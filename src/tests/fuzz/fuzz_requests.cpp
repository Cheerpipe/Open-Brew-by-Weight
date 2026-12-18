// F2/F3: decoders of LAN requests reachable before or right after
// authentication: the integration API bodies, the Web UI session token, the
// OTA image tag, and the Companion's signed-relay header and frame sequence.

#include "OpenBrewByWeightIntegrationRequest.h"
#include "OpenBrewByWeightJsonArena.h"
#include "OpenBrewByWeightOtaImage.h"
#include "OpenBrewByWeightWebAccess.h"
#include "network/OpenBrewByWeightCompanionLink.h"
#include "fuzz_check.h"

#include <cJSON.h>
#include <cstring>
#include <vector>

namespace {

using namespace openbrewbyweight;

bool insideText(const char *pointer, const char *text, size_t capacity) {
  return pointer >= text && pointer < text + capacity && fuzzTerminated(pointer, text + capacity - pointer);
}

void integrationBodies(const std::string &body, uint8_t mode) {
  cJSON *root = parseJsonDocument(body.c_str());
  if (root == nullptr) return;
  switch (mode % 4) {
    case 0: {
      IntegrationQuickSettingRequest request;
      if (parseIntegrationQuickSettingRequest(root, request)) {
        FUZZ_CHECK(request.mask != 0 || request.revertAction != 0);
        FUZZ_CHECK(request.revertPolicy <= QUICK_REVERT_POLICY_COUNT);
        for (uint8_t value : request.value) FUZZ_CHECK(value <= 2);
      }
      break;
    }
    case 1: {
      bool on = false;
      (void)parseIntegrationMachinePowerRequest(root, on);
      (void)parseIntegrationRestartRequest(root);
      break;
    }
    case 2: {
      LaMarzoccoPersistedSettings rules;
      if (parseIntegrationMachineStandbyRequest(root, rules)) {
        FUZZ_CHECK(laMarzoccoStandbyMinutesAllowed(LA_MARZOCCO_STANDBY_AFTER_SHOT_MINUTES,
                                                   rules.standbyAfterShotMinutes) ||
                   rules.standbyAfterShotMinutes == LaMarzoccoPersistedSettings{}.standbyAfterShotMinutes);
      }
      break;
    }
    default:
      (void)companionFrameSequence(root, static_cast<uint32_t>(body.size()));
      break;
  }
  cJSON_Delete(root);
}

void relayHeader(const std::string &value) {
  // The header arrives through a fixed buffer; longer values are cut.
  char text[COMPANION_RELAY_HEADER_TEXT] = {};
  std::strncpy(text, value.c_str(), sizeof(text) - 1);
  CompanionRelayHeader header;
  if (!companionRelayParse(text, header)) return;
  FUZZ_CHECK(header.version == 2 || header.version == 3);
  FUZZ_CHECK(header.sequence != 0);
  FUZZ_CHECK(insideText(header.q, text, sizeof(text)));
  FUZZ_CHECK(insideText(header.addr, text, sizeof(text)));
  FUZZ_CHECK(insideText(header.screen, text, sizeof(text)));
  FUZZ_CHECK(strlen(header.addr) < COMPANION_RELAY_ADDR_TEXT);
  FUZZ_CHECK(strlen(header.screen) < COMPANION_RELAY_SCREEN_TEXT);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *bytes, size_t length) {
  const FuzzInput input(bytes, length);
  switch (input.selector % 4) {
    case 0:
      integrationBodies(input.text(), static_cast<uint8_t>(input.selector >> 2));
      break;
    case 1: {
      uint8_t token[WEB_ACCESS_TOKEN_BYTES] = {};
      const std::string text = input.text();
      if (parseWebAccessToken(text.c_str(), token)) {
        char formatted[WEB_ACCESS_TOKEN_TEXT] = {};
        formatWebAccessToken(token, formatted);
        FUZZ_CHECK(text == formatted);
      }
      break;
    }
    case 2: {
      // An exact-size copy: the tag parser must stay inside `length`.
      std::vector<char> body(input.data, input.data + input.size);
      OtaImageTag tag;
      if (parseOtaImageTagBody(body.data(), body.size(), tag)) {
        FUZZ_CHECK(fuzzTerminated(tag.arch, sizeof(tag.arch)));
        FUZZ_CHECK(fuzzTerminated(tag.hardware, sizeof(tag.hardware)));
        FUZZ_CHECK(fuzzTerminated(tag.machine, sizeof(tag.machine)));
        FUZZ_CHECK(fuzzTerminated(tag.version, sizeof(tag.version)));
      }
      break;
    }
    default:
      relayHeader(input.text());
      break;
  }
  return 0;
}
