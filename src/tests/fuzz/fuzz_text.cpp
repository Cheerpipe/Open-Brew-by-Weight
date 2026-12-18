// F8/F9: text people type into settings: RTTTL melodies, UTF-8 that leaves
// in WebSocket text frames, and IANA time zone ids.

#include "OpenBrewByWeightBullseye.h"
#include "OpenBrewByWeightRtttl.h"
#include "OpenBrewByWeightTimeZone.h"
#include "OpenBrewByWeightUtf8.h"
#include "fuzz_check.h"

#include <cstring>
#include <vector>

namespace {

using namespace openbrewbyweight;

void melody(const std::string &text) {
  uint8_t checked = 0;
  const bool valid = parseRtttlBounded(text.c_str(), nullptr, BULLSEYE_RTTTL_MAX_NOTES, checked);
  RtttlNote notes[BULLSEYE_RTTTL_MAX_NOTES] = {};
  uint8_t count = 0;
  // Validation without output and parsing into notes must agree.
  FUZZ_CHECK(parseRtttlBounded(text.c_str(), notes, BULLSEYE_RTTTL_MAX_NOTES, count) == valid);
  if (!valid) return;
  FUZZ_CHECK(count == checked && count <= BULLSEYE_RTTTL_MAX_NOTES);
}

void utf8(const std::string &text) {
  // An exact-size copy with its terminator: a sequence must never be read
  // past the NUL that cuts it short.
  const std::vector<char> bytes(text.c_str(), text.c_str() + text.size() + 1);
  for (size_t at = 0; at < text.size();) {
    const size_t width = utf8SequenceBytes(bytes.data() + at);
    if (width == 0) {
      ++at;
      continue;
    }
    FUZZ_CHECK(width <= 4 && at + width <= text.size());
    at += width;
  }
}

void timeZone(const uint8_t *data, size_t size) {
  if (size < 4) return;
  uint32_t utc = 0;
  std::memcpy(&utc, data, sizeof(utc));
  const std::string id(reinterpret_cast<const char *>(data + 4), size - 4);
  int16_t offset = 0;
  uint32_t next = 0;
  if (timeZoneOffsetAt(id.c_str(), utc, offset, &next)) {
    FUZZ_CHECK(offset >= -16 * 60 && offset <= 16 * 60);
    FUZZ_CHECK(next == 0 || next > utc);
  }
  (void)timeZoneResolution(id.c_str(), utc);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *bytes, size_t length) {
  const FuzzInput input(bytes, length);
  switch (input.selector % 3) {
    case 0:
      melody(input.text());
      break;
    case 1:
      utf8(input.text());
      break;
    default:
      timeZone(input.data, input.size);
      break;
  }
  return 0;
}
