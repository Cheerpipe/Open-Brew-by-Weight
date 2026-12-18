// The captive-portal DNS responder: any query a phone on the SoftAP, or any
// host on the station's LAN, sends to UDP port 53 while the portal is up.

#include "OpenBrewByWeightNetworkTypes.h"
#include "fuzz_check.h"

#include <cstring>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *bytes, size_t length) {
  if (length > 512) return 0;  // The firmware drops larger queries first.
  const uint8_t address[4] = {192, 168, 4, 1};
  // Exact-size buffers: ASan sees any read past the query or write past room.
  const std::vector<uint8_t> query(bytes, bytes + length);
  std::vector<uint8_t> reply(length + 16);
  const uint16_t size = openbrewbyweight::captiveDnsReply(
      query.data(), static_cast<uint16_t>(length), address, reply.data());
  if (size == 0) return 0;
  // A reply answers the query it echoes: same id, response bit set, and at
  // most one question with at most one answer.
  FUZZ_CHECK(size >= 12 && size <= length + 16);
  FUZZ_CHECK(std::memcmp(reply.data(), query.data(), 2) == 0 && (reply[2] & 0x80) != 0);
  FUZZ_CHECK(reply[4] == 0 && reply[5] <= 1 && reply[6] == 0 && reply[7] <= reply[5]);
  FUZZ_CHECK(reply[8] == 0 && reply[9] == 0 && reply[10] == 0 && reply[11] == 0);
  FUZZ_CHECK(size == 12 || reply[5] == 1);
  const size_t question = size - (reply[7] == 1 ? 16 : 0);
  FUZZ_CHECK(std::memcmp(reply.data() + 12, query.data() + 12, question - 12) == 0);
  return 0;
}
