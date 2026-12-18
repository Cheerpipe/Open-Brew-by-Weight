// The machine's Bluetooth text: what is sent and what counts as an answer.
#include "machine/OpenBrewByWeightLaMarzoccoBleProtocol.h"
#include <cassert>
#include <string>
#include <vector>

using namespace openbrewbyweight;
using namespace openbrewbyweight::la_marzocco_ble;

static LaMarzoccoPowerState mode(const std::string &answer) {
  // An exact allocation: reading past the answer fails under ASAN.
  const std::vector<uint8_t> bytes(answer.begin(), answer.end());
  return decodeMachineMode(bytes.data(), bytes.size());
}
static uint16_t brewTarget(const char *json) {
  cJSON *root = cJSON_Parse(json);
  const uint16_t target = decodeBrewTarget(root);
  cJSON_Delete(root);
  return target;
}

static void onlyTheTwoKnownModesAreAnswers() {  // F18
  using std::string;
  assert(mode("\"BrewingMode\"") == LaMarzoccoPowerState::ON);
  assert(mode("\"StandBy\"") == LaMarzoccoPowerState::OFF);
  assert(mode(string("\"StandBy\"\0", 10)) == LaMarzoccoPowerState::OFF);
  assert(mode(string("\"BrewingMode\"\0garbage", 21)) == LaMarzoccoPowerState::ON);
  for (const string &answer : {string(), string(1, '\0'), string("\""), string("\"StandB"), string("\"StandBy"),
                               string("StandBy"), string("\"standby\""), string("\"StandBy\" "),
                               string("\"EcoMode\""), string("null"), string("{\"mode\":\"StandBy\"}"),
                               string("\"BrewingMod"), string(512, 'x')})
    assert(mode(answer) == LaMarzoccoPowerState::UNKNOWN);
  // F17: the answer to a standby order is no reading.
  assert(mode(R"({"id":"ble","message":"power on","status":"success"})") == LaMarzoccoPowerState::UNKNOWN);
}

static void commandsAreExact() {
  char out[kCommandCapacity];
  size_t length = encodePower(out, true);
  assert(std::string(out, length) ==
         std::string(R"({"name":"MachineChangeMode","parameter":{"mode":"BrewingMode"}})") + '\0');
  length = encodePower(out, false);
  assert(std::string(out, length) ==
         std::string(R"({"name":"MachineChangeMode","parameter":{"mode":"StandBy"}})") + '\0');
  length = encodeBrewTarget(out, 935);
  assert(std::string(out, length) ==
         std::string(R"({"name":"SettingBoilerTarget","parameter":{"identifier":"CoffeeBoiler1","value":93.5}})") + '\0');
  assert(encodeBrewTarget(out, LA_MARZOCCO_BREW_TARGET_MAX_DECI_C) != 0);
  assert(encodeBrewTarget(out, LA_MARZOCCO_BREW_TARGET_MIN_DECI_C - 1) == 0);
  assert(encodeBrewTarget(out, LA_MARZOCCO_BREW_TARGET_MAX_DECI_C + 1) == 0);
}

static void theBrewTargetIsReadOrUnknown() {
  assert(brewTarget(R"([{"id":"SteamBoiler","isEnabled":true,"target":131,"current":32},)"
                    R"({"id":"CoffeeBoiler1","isEnabled":true,"target":93,"current":30}])") == 930);
  assert(brewTarget(R"([{"id":"CoffeeBoiler1","target":93.5}])") == 935);
  for (const char *answer : {"", "{}", "[]", "[7]", R"([{"id":7,"target":93}])", R"([{"target":93}])",
                             R"([{"id":"SteamBoiler","target":93}])", R"([{"id":"CoffeeBoiler1"}])",
                             R"([{"id":"CoffeeBoiler1","target":"93"}])", R"([{"id":"CoffeeBoiler1","target":20}])",
                             R"([{"id":"CoffeeBoiler1","target":1e300}])"})
    assert(brewTarget(answer) == 0);
}

static void onlyTheOwnMachineIsRecognized() {  // F30
  const auto own = [](const std::string &name, const char *serial) {
    return advertisesMachine(name.data(), name.size(), serial);
  };
  assert(own("MICRA_MR001234", "MR001234") && own("micra_mr001234", "MR001234") &&
         own("MINI_LM001234", "LM001234"));
  assert(!own("MICRA_MR001235", "MR001234") && !own("MICRA_MR0012345", "MR001234") &&
         !own("MICRA_MR00123", "MR001234") && !own("MICRAMR001234", "MR001234") &&
         !own("_MR001234", "MR001234") && !own("MR001234", "MR001234") && !own("", "MR001234"));
  assert(!own("MICRA_", "") && !advertisesMachine(nullptr, 0, "MR001234") &&
         !advertisesMachine("MICRA_", 6, nullptr));
}

static void theServiceIsRecognized() {
  // Flags, appearance, a 16-bit list and the service, as the Micra sends them.
  const std::vector<uint8_t> micra = {2, 1, 6, 3, 0x19, 0x80, 0x01, 3, 3, 0x0a, 0x18, 17, 7,
      0xab, 0xab, 0xa9, 0x22, 0x09, 0x8e, 0x4b, 0xb0, 0xa8, 0x09, 0x2b, 0xe1, 0x47, 0x78, 0x0a, 0xd3};
  const auto recognized = [](std::vector<uint8_t> bytes) { return advertisesService(bytes.data(), bytes.size()); };
  assert(recognized(micra) && !recognized({}) && !advertisesService(nullptr, 0));
  for (size_t length = 1; length < micra.size(); ++length)
    assert(!recognized({micra.begin(), micra.begin() + static_cast<std::ptrdiff_t>(length)}));
  for (const size_t index : {size_t{12}, size_t{13}, micra.size() - 2, micra.size() - 1}) {
    std::vector<uint8_t> other = micra;
    other[index] ^= 0x40;
    assert(!recognized(other));
  }
  std::vector<uint8_t> padded = micra;
  padded.resize(31);
  assert(recognized(padded));
}

static void identitiesAndTokens() {
  uint8_t uuid[kUuidBytes] = {0xab, 0xab, 0xa9, 0x22, 0x09, 0x8e, 0x4b, 0xb0,
                              0xa8, 0x09, 0x2b, 0xe1, 0x47, 0x78, 0x0b, 0x0a};
  assert(characteristicFor(uuid) == Characteristic::READ);
  uuid[15] = 0x0b;
  assert(characteristicFor(uuid) == Characteristic::WRITE);
  uuid[15] = 0x0d;
  assert(characteristicFor(uuid) == Characteristic::AUTH);
  uuid[15] = 0x0e;  // The shot counter: not used.
  assert(characteristicFor(uuid) == Characteristic::COUNT);
  uuid[15] = 0x0a;
  uuid[0] = 0;
  assert(characteristicFor(uuid) == Characteristic::COUNT);
  assert(validToken(std::string(64, 'a').c_str()) && validToken(std::string(128, 'a').c_str()));
  assert(!validToken(std::string(129, 'a').c_str()) && !validToken("") && !validToken("a\nb") &&
         !validToken(nullptr));
}

int main() {
  onlyTheTwoKnownModesAreAnswers();
  commandsAreExact();
  theBrewTargetIsReadOrUnknown();
  onlyTheOwnMachineIsRecognized();
  theServiceIsRecognized();
  identitiesAndTokens();
}
