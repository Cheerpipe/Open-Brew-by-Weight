// The Wi-Fi driver's pure rules: the station link after a disconnect and the
// captive-portal DNS reply.

#include "../OpenBrewByWeightNetworkTypes.h"

#include <cassert>
#include <cstring>
#include <vector>

using namespace openbrewbyweight;

namespace {

void disconnectReasonsSetTheLink() {
  const auto link = [](uint8_t reason, bool first) {
    return staDisconnectStep(reason, first, StaLink::CONNECTED).link;
  };
  assert(link(201, true) == StaLink::NO_SSID && link(201, false) == StaLink::NO_SSID);
  // A wrong password reads as a plain disconnect until its retry fails too.
  assert(link(202, true) == StaLink::DISCONNECTED);
  assert(link(202, false) == StaLink::CONNECT_FAILED);
  assert(link(200, false) == StaLink::CONNECTION_LOST);
  assert(link(204, true) == StaLink::CONNECTION_LOST);
  assert(link(203, true) == StaLink::DISCONNECTED);
  assert(link(203, false) == StaLink::CONNECT_FAILED);
  assert(link(8, false) == StaLink::DISCONNECTED);
  assert(link(15, false) == StaLink::DISCONNECTED);
  assert(link(1, true) == StaLink::DISCONNECTED);
  // An expired authentication leaves the link as it was.
  assert(link(2, false) == StaLink::CONNECTED);
  assert(staDisconnectStep(2, true, StaLink::IDLE).link == StaLink::IDLE);
}

void onlyTheBootsFirstFailureIsRetried() {
  for (unsigned reason = 1; reason <= 255; ++reason) {
    for (const bool first : {true, false}) {
      const StaDisconnectStep step =
          staDisconnectStep(static_cast<uint8_t>(reason), first, StaLink::DISCONNECTED);
      assert(step.retry == (first && reason != 8));
      assert(step.link != StaLink::CONNECTED && step.link != StaLink::IDLE &&
             step.link != StaLink::STOPPED);
    }
  }
}

const uint8_t ADDRESS[4] = {192, 168, 4, 1};

std::vector<uint8_t> query(uint16_t type, uint16_t questions = 1, uint8_t flags = 0x01) {
  std::vector<uint8_t> bytes = {0x12, 0x34, flags, 0x00, 0, uint8_t(questions), 0, 0, 0, 0, 0, 0};
  const uint8_t name[] = {7, 'e', 'x', 'a', 'm', 'p', 'l', 'e', 3, 'c', 'o', 'm', 0};
  bytes.insert(bytes.end(), name, name + sizeof(name));
  bytes.insert(bytes.end(), {uint8_t(type >> 8), uint8_t(type), 0, 1});
  return bytes;
}

// The reply in a buffer of exactly length + 16 bytes, trimmed to its size.
std::vector<uint8_t> reply(const std::vector<uint8_t> &request) {
  std::vector<uint8_t> out(request.size() + 16);
  out.resize(captiveDnsReply(request.data(), static_cast<uint16_t>(request.size()), ADDRESS,
                             out.data()));
  return out;
}

void addressQueriesGetTheDevice() {
  for (const uint16_t type : {uint16_t(1), uint16_t(255)}) {
    const std::vector<uint8_t> request = query(type);
    const std::vector<uint8_t> answer = reply(request);
    assert(answer.size() == request.size() + 16);
    const uint8_t header[12] = {0x12, 0x34, 0x81, 0x00, 0, 1, 0, 1, 0, 0, 0, 0};
    assert(std::memcmp(answer.data(), header, sizeof(header)) == 0);
    assert(std::memcmp(answer.data() + 12, request.data() + 12, request.size() - 12) == 0);
    const uint8_t record[16] = {0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 192, 168, 4, 1};
    assert(std::memcmp(answer.data() + request.size(), record, sizeof(record)) == 0);
  }
}

void otherTypesGetNoAnswer() {
  const std::vector<uint8_t> request = query(28);
  const std::vector<uint8_t> answer = reply(request);
  assert(answer.size() == request.size());
  assert(answer[2] == 0x81 && answer[3] == 0x00 && answer[5] == 1 && answer[7] == 0);
}

void anEdnsRecordIsLeftOut() {
  std::vector<uint8_t> request = query(1);
  const size_t question = request.size();
  request[11] = 1;
  request.insert(request.end(), {0, 0, 41, 0x10, 0, 0, 0, 0, 0, 0, 0});
  const std::vector<uint8_t> answer = reply(request);
  assert(answer.size() == question + 16);
  assert(answer[11] == 0 && answer[7] == 1);
}

void otherQueriesGetNxdomain() {
  const std::vector<uint8_t> twoQuestions = query(1, 2);
  const std::vector<uint8_t> status = query(1, 1, 0x10 | 0x01);  // opcode 2
  for (const std::vector<uint8_t> &request : {twoQuestions, status}) {
    const std::vector<uint8_t> answer = reply(request);
    assert(answer.size() == 12);
    assert((answer[2] & 0x80) != 0 && (answer[3] & 0x0F) == 3);
    assert(answer[5] == 0 && answer[7] == 0 && answer[11] == 0);
  }
}

void malformedQueriesAreDropped() {
  std::vector<uint8_t> response = query(1);
  response[2] |= 0x80;
  assert(reply(response).empty());
  const std::vector<uint8_t> full = query(1);
  assert(reply(std::vector<uint8_t>(full.begin(), full.begin() + 16)).empty());
  std::vector<uint8_t> unterminated = query(1);
  unterminated[24] = 'x';  // the name's final zero
  assert(reply(unterminated).empty());
}

}  // namespace

int main() {
  disconnectReasonsSetTheLink();
  onlyTheBootsFirstFailureIsRetried();
  addressQueriesGetTheDevice();
  otherTypesGetNoAnswer();
  anEdnsRecordIsLeftOut();
  otherQueriesGetNxdomain();
  malformedQueriesAreDropped();
  return 0;
}
