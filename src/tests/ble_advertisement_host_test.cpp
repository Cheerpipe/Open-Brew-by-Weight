// Advertisements of a running discovery, handed to one subscriber.
#include "../../idf/components/OpenBrewByWeightBleRuntime/OpenBrewByWeightBleRuntime.cpp"

#include <cstring>
#include <string>

static std::string heard;
static void hear(const OpenBrewByWeightBleAdvertisement &advertisement) {
  assert(advertisement.length == 0 || advertisement.data != nullptr);
  heard = std::string(advertisement.nameLength == 0 ? "" : advertisement.name, advertisement.nameLength) + "@" +
          std::to_string(advertisement.address[5]) + "/" + std::to_string(advertisement.addressType);
}
static void advertise(const std::string &name, int type = BLE_GAP_EVENT_DISC) {
  ble_gap_event event = {};
  event.type = type;
  event.disc.addr.type = 1;
  event.disc.addr.val[5] = 9;
  event.disc.data = reinterpret_cast<const uint8_t *>(name.data());
  event.disc.length_data = static_cast<uint8_t>(name.size());
  heard.clear();
  assert(runtimeListener->fn(&event, runtimeListener->arg) == 0);
}

int main() {
  assert(openBrewByWeightBleRuntimeStart(1000) && runtimeListener != nullptr);
  advertise("MICRA_MR001234");
  assert(heard.empty() && runtimeAdvertisementsParsed == 0);  // Nobody wants it: not even read.
  openBrewByWeightBleRuntimeListen(hear);
  advertise("MICRA_MR001234");
  assert(heard == "MICRA_MR001234@9/1" && runtimeAdvertisementsParsed == 1);
  advertise("MICRA_MR001234", BLE_GAP_EVENT_NOTIFY_RX);
  assert(heard.empty() && runtimeAdvertisementsParsed == 1);
  advertise("");  // Most carry no name: what they do carry may still tell who it is.
  assert(heard == "@9/1");
  advertise("\xff" "damaged");
  assert(heard.empty());
  openBrewByWeightBleRuntimeListen(nullptr);
  advertise("MICRA_MR001234");
  assert(heard.empty());
  assert(openBrewByWeightBleRuntimeStop(1000));
}
