// F7: the Mahlkönig grinder's answers over the LAN, for every request kind.
// An answer the parser accepts must stay within the JSON depth budget: the
// stack-depth gate bounds cJSON's recursion by it on the network task.

#include "OpenBrewByWeightJsonArena.h"
#include "OpenBrewByWeightMahlkonig.h"
#include "fuzz_check.h"

#include <string_view>
#include <vector>

using namespace openbrewbyweight;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *bytes, size_t length) {
  const FuzzInput input(bytes, length);
  const auto request = static_cast<GbsRequest>(input.selector % 6);
  // The HTTP status rides in bit 7: a 2xx answer or a refusal.
  const int status = (input.selector & 0x80U) != 0 ? 403 : 200;
  // Exact-size body plus the terminator the network task writes after it.
  std::vector<char> body(input.data, input.data + input.size);
  body.push_back('\0');
  const GbsResponse response = gbsParseResponse(request, status, body.data(), input.size);
  if (response.status == GbsResponse::OK || response.status == GbsResponse::ALREADY_PAIRED ||
      response.status == GbsResponse::APP_NOT_FOUND ||
      response.status == GbsResponse::JOB_NOT_EXISTING)
    FUZZ_CHECK(detail::jsonNestingWithinLimit(std::string_view(body.data(), input.size),
                                              JSON_DOCUMENT_MAX_DEPTH));
  FUZZ_CHECK(response.jobCount <= GBS_JOBS_MAX);
  for (uint8_t index = 0; index < response.jobCount; ++index)
    FUZZ_CHECK(fuzzTerminated(response.jobs[index].uuid, sizeof(response.jobs[index].uuid)));
  return 0;
}
