// F1/F1b: the bounded JSON entry point every HTTP body, UI-stream message,
// Companion frame and cloud response goes through. Checks that an accepted
// document never exceeds the value and depth budget, and that the structure
// scanner and cJSON agree on the value count of what both accept.

#include "OpenBrewByWeightJsonArena.h"
#include "fuzz_check.h"

#include <cJSON.h>
#include <cstring>

namespace {

using namespace openbrewbyweight;

size_t countValues(const cJSON *node, size_t depth, size_t &deepest) {
  if (depth > deepest) deepest = depth;
  size_t values = 1;
  const bool container = cJSON_IsArray(node) || cJSON_IsObject(node);
  for (const cJSON *child = container ? node->child : nullptr; child; child = child->next)
    values += countValues(child, depth + 1, deepest);
  return values;
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *bytes, size_t length) {
  const FuzzInput input(bytes, length);
  // Bit 0 picks the cloud-response budget instead of the request budget.
  const bool cloud = (input.selector & 1U) != 0;
  const size_t maxBytes = cloud ? 16 * 1024 - 1 : JSON_DOCUMENT_MAX_BYTES;
  const size_t maxValues = cloud ? 1024 : JSON_DOCUMENT_MAX_VALUES;
  const std::string body = input.text();

  cJSON *document = parseJsonDocumentWithinLimits(body.c_str(), maxBytes, maxValues);
  if (document != nullptr) {
    size_t deepest = 0;
    const size_t values = countValues(document, 0, deepest);
    FUZZ_CHECK(values <= maxValues);
    FUZZ_CHECK(deepest <= JSON_DOCUMENT_MAX_DEPTH);
    FUZZ_CHECK(body.size() <= maxBytes);
    cJSON_Delete(document);
  }

  // The scanner runs only below the depth limit, as in production.
  if (body.size() > maxBytes || !detail::jsonNestingWithinLimit(body, JSON_DOCUMENT_MAX_DEPTH))
    return 0;
  detail::JsonStructureScanner scanner{body.c_str(), body.size(), maxValues};
  if (!scanner.scanDocument()) return 0;
  // cJSON may still refuse what the scanner passed (for example a lone UTF-16
  // surrogate escape); when it accepts, so must the bounded entry point.
  cJSON *plain = cJSON_ParseWithLengthOpts(body.c_str(), body.size() + 1, nullptr, 1);
  if (plain == nullptr) return 0;
  size_t deepest = 0;
  FUZZ_CHECK(countValues(plain, 0, deepest) == scanner.values);
  FUZZ_CHECK(document != nullptr);
  cJSON_Delete(plain);
  return 0;
}
