// F3/F2: field validators of the Web UI stream's ops and the ranged OTA
// upload's header parsers, both fed by any client on the LAN.

#include "OpenBrewByWeightJsonArena.h"
#include "OpenBrewByWeightOtaImage.h"
#include "fuzz_check.h"
#include "network/OpenBrewByWeightUiStreamOps.h"

#include <cinttypes>
#include <cstring>
#include <string>

using namespace openbrewbyweight;

namespace {

// The stream handler's request limits (kUiStreamRequestBytes and
// kUiStreamRequestDepth in OpenBrewByWeightUiStream.inc).
constexpr size_t kRequestBytes = 640, kRequestDepth = 6;

void streamOp(const std::string &body) {
  cJSON *document =
      parseJsonDocumentWithinLimits(body.c_str(), kRequestBytes, JSON_DOCUMENT_MAX_VALUES, kRequestDepth);
  if (document == nullptr) return;
  // Each validator runs on its own field and on the whole op, as a fuzzed
  // field may land at either level.
  const cJSON *filters[] = {cJSON_GetObjectItemCaseSensitive(document, "filter"), document};
  for (const cJSON *filter : filters) {
    ShotListFilter parsed;
    parsed.presetCount = 0xEE;  // a reject must leave the output untouched
    if (uiStreamParseShotFilter(filter, parsed)) {
      FUZZ_CHECK(filter == nullptr ? parsed.presetCount == 0xEE
                                   : parsed.presetCount <= SHOT_LIST_FILTER_MAX &&
                                         parsed.scaleCount <= SHOT_LIST_FILTER_MAX && parsed.results < 8);
    } else {
      FUZZ_CHECK(parsed.presetCount == 0xEE);
    }
  }
  const cJSON *types[] = {cJSON_GetObjectItemCaseSensitive(document, "types"), document};
  for (const cJSON *list : types) {
    uint8_t mask = 0xFF;
    const bool accepted = uiStreamParseHistoryTypes(list, mask);
    FUZZ_CHECK(!accepted || list == nullptr || mask < (1U << (static_cast<unsigned>(HistoryType::CLEANING) + 1)));
    FUZZ_CHECK(accepted || mask == 0xFF);
  }
  static const char *const kFields[] = {"op", "on", "offset", "limit", "tag"};
  const bool known = uiStreamKnownFields(document, kFields, 5);
  for (const cJSON *field = document->child; field != nullptr; field = field->next) {
    if (known) FUZZ_CHECK(field->string != nullptr);
    if (uiStreamIntInRange(field, 1, UINT32_MAX))
      FUZZ_CHECK(cJSON_IsNumber(field) && field->valuedouble >= 1 && field->valuedouble <= UINT32_MAX &&
                 static_cast<double>(static_cast<uint32_t>(field->valuedouble)) == field->valuedouble);
  }
  cJSON_Delete(document);
}

void contentRange(const std::string &header) {
  uint32_t offset = 0, end = 0, total = 0;
  if (!parseContentRange(header.c_str(), offset, end, total)) return;
  FUZZ_CHECK(end >= offset);
  // An accepted range reads back as its own canonical form.
  char canonical[48];
  snprintf(canonical, sizeof(canonical), "bytes %" PRIu32 "-%" PRIu32 "/%" PRIu32, offset, end, total);
  uint32_t again[3] = {};
  FUZZ_CHECK(parseContentRange(canonical, again[0], again[1], again[2]));
  FUZZ_CHECK(again[0] == offset && again[1] == end && again[2] == total);
}

void decimal(const std::string &text) {
  uint32_t value = 0;
  if (!parseOtaUint32(text.c_str(), value)) return;
  FUZZ_CHECK(!text.empty() && text.find_first_not_of("0123456789") == std::string::npos);
  FUZZ_CHECK(std::strtoull(text.c_str(), nullptr, 10) == value);
}

void origin(const std::string &input) {
  // The page's Origin header and the Host it must name, split at the first
  // space, within the handler's header buffers.
  const size_t split = input.find(' ');
  const std::string page = input.substr(0, split).substr(0, UI_STREAM_ORIGIN_CAPACITY - 1);
  const std::string host = split == std::string::npos ? "" : input.substr(split + 1, UI_STREAM_ORIGIN_CAPACITY - 1);
  if (uiStreamOriginMatches({page.c_str(), host.c_str()}))
    FUZZ_CHECK(!host.empty() && (page == "http://" + host || page == "http://" + host + ":80"));
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *bytes, size_t length) {
  const FuzzInput input(bytes, length);
  const std::string text = input.text();
  switch (input.selector % 4) {
    case 0: streamOp(text); break;
    case 1: contentRange(text); break;
    case 2: decimal(text); break;
    default: origin(text); break;
  }
  return 0;
}
