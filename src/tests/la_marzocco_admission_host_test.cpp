// Records which work the machine service admits and what it cancels over every
// combination of its inputs, and compares it with the recording in fixtures/.
// The recording is today's behavior on the cloud route.
#include <cstddef>
#include <sys/time.h>
namespace openbrewbyweight {
static bool clockSet = true;
// A better match than the shim's own clock, which is always set.
static int testGettimeofday(timeval *now, std::nullptr_t) {
  now->tv_sec = clockSet ? 1700000010L : 1000L;
  return 0;
}
}  // namespace openbrewbyweight
// The cancellation test's shims are reused as they are; its main() stays unused.
#define main() unusedMain = 0; void laMarzoccoCancellationMain()
#include "la_marzocco_cancellation_host_test.cpp"
#undef main

#include <fstream>
#include <sstream>

namespace openbrewbyweight {
struct LaMarzoccoAdmissionTest {
  using Service = OpenBrewByWeightLaMarzoccoService;
  static inline std::string recording;

  static bool bit(unsigned value, unsigned index) { return (value >> index & 1U) != 0; }
  static void clearGates() {
    clockSet = true;
    outboundMaintenance.store(false);
    outboundAcquisitionHeld.store(false);
    outboundScaleSetup.store(false);
    outboundBleQuiet.store(false);
    outboundShotActive.store(false);
    outboundScaleConnected.store(false);
  }
  // One character per combination, 64 to a line.
  static void table(const char *name, unsigned combinations, const std::function<char(unsigned)> &cell) {
    recording += std::string("[") + name + "]";
    for (unsigned i = 0; i < combinations; ++i) {
      if (i % 64 == 0) recording += '\n';
      recording += cell(i);
      clearGates();
    }
    recording += '\n';
  }
  static void account(Service &service) {
    service.task_ = &service;
    service.config_.accountConfigured = true;
    service.config_.connectionType = static_cast<uint8_t>(LaMarzoccoConnectionType::API);
    service.config_.options |= LA_MARZOCCO_OBSERVE_STATE | LA_MARZOCCO_APPLY_MACHINE_SETTINGS |
        LA_MARZOCCO_POWER_ON_WITH_SCALE | LA_MARZOCCO_SHUTDOWN_WITH_SCALE;
  }

  // Bits: maintenance, acquisition, scale setup, BLE quiet, shot, outbound
  // shot, scale connected, setup network, Wi-Fi, clock. '.' is eligible.
  static char eligible(unsigned i, bool observation) {
    Service service;
    outboundMaintenance.store(bit(i, 0));
    outboundAcquisitionHeld.store(bit(i, 1));
    outboundScaleSetup.store(bit(i, 2));
    outboundBleQuiet.store(bit(i, 3));
    service.shotActive_.store(bit(i, 4));
    outboundShotActive.store(bit(i, 5));
    outboundScaleConnected.store(bit(i, 6));
    service.apActive_.store(bit(i, 7));
    service.staConnected_.store(bit(i, 8));
    clockSet = bit(i, 9);
    LaMarzoccoError error = LaMarzoccoError::HTTP_ERROR;
    const bool ready = service.networkEligible(error, observation);
    assert(ready == (error == LaMarzoccoError::NONE));
    return ready ? '.' : static_cast<char>('a' + static_cast<unsigned>(error));
  }

  // Bits: the new Wi-Fi, setup network, shot and scale-connecting facts, the
  // four previous ones, scale connected, and work in flight (power, then
  // temperature). Five effects packed in one printable character.
  static char cancels(unsigned i) {
    testNowMs = 5000;
    Service service;
    account(service);
    service.staConnected_.store(bit(i, 4));
    service.apActive_.store(bit(i, 5));
    service.shotActive_.store(bit(i, 6));
    service.scaleConnecting_.store(bit(i, 7));
    outboundScaleConnected.store(bit(i, 8));
    service.powerActive_.store(bit(i, 9));
    service.temperatureActive_.store(bit(i, 10));
    service.desiredPower_.present = service.desiredTemperature_.present = true;
    service.desiredPower_.retryAtMs = service.desiredTemperature_.retryAtMs = 9000;
    const auto epoch = service.observationFence_.epoch;
    service.publishNetworkState(bit(i, 0), bit(i, 1), bit(i, 2), bit(i, 3));
    const bool lost = service.observationFence_.epoch != epoch;
    assert(service.clearSessionRequested_.load() == lost && retained(service.powerState_) == lost);
    const bool local = (bit(i, 2) && !bit(i, 6) && (bit(i, 9) || bit(i, 10))) ||
        (bit(i, 3) && !bit(i, 7)) || (bit(i, 2) && !bit(i, 6) && bit(i, 8));
    assert(service.abortRequested_.load() == (local || lost));
    const bool retried = service.desiredTemperature_.retryAtMs == 5000;
    assert(!service.desiredPower_.present || (service.desiredPower_.retryAtMs == 5000) == retried);
    return static_cast<char>('0' + (service.abortRequested_.load() ? 1 : 0) + (lost ? 2 : 0) +
                             (service.desiredPower_.present ? 4 : 0) + (retried ? 8 : 0));
  }

  // Published every 50 ms, the facts wake the worker when one of them changed
  // and never again for the same ones. Bits 0-4: the new Wi-Fi, setup network,
  // shot, scale connecting and scale connected; 5-9: the previous ones.
  static void wakesOnChangesOnly() {
    for (unsigned i = 0; i < 1U << 10; ++i) {
      Service service;
      account(service);
      const auto publish = [&service](unsigned facts) {
        outboundScaleConnected.store(bit(facts, 4));
        workerWakes = 0;
        service.publishNetworkState(bit(facts, 0), bit(facts, 1), bit(facts, 2), bit(facts, 3));
        return workerWakes;
      };
      (void)publish(i >> 5);
      assert(publish(i >> 5) == 0);
      assert(publish(i & 31U) == ((i & 31U) != i >> 5 ? 1U : 0U));
      assert(publish(i & 31U) == 0);
      clearGates();
    }
  }

  // What the worker starts with everything queued that bits 9-11 name: an
  // owner read, a preset setting, a power command. Bits 0-8 are the facts.
  static char starts(unsigned i, bool cleaning) {
    testNowMs = 5000;
    Service service;
    account(service);
    outboundMaintenance.store(bit(i, 0));
    outboundAcquisitionHeld.store(bit(i, 1));
    service.scaleConnecting_.store(bit(i, 2));
    service.shotActive_.store(bit(i, 3));
    outboundShotActive.store(bit(i, 4));
    outboundScaleConnected.store(bit(i, 5));
    service.apActive_.store(bit(i, 6));
    service.staConnected_.store(bit(i, 7));
    clockSet = bit(i, 8);
    service.wasNetworkReady_ = true;
    if (cleaning) {
      service.backflush_.observe(MachineBackflushPhase::ACTIVE, 1);
      assert(service.backflush_.status().busy());
    }
    service.pending_.present = bit(i, 9);
    service.pending_.request.type = LaMarzoccoRequestType::ACCEPT_POLICY;
    LaMarzoccoRequest request;
    if (bit(i, 10)) {
      request.type = LaMarzoccoRequestType::APPLY_MACHINE_SETTINGS;
      request.presetId = 1;
      request.targetDeciC = 930;
      TaskLockGuard lock(service.mux_);
      assert(service.queueLocked(request));
    }
    if (bit(i, 11)) {
      service.desiredPower_.present = true;
      service.desiredPower_.request.type = LaMarzoccoRequestType::SET_STANDBY;
      service.desiredPower_.queuedAtMs = service.desiredPower_.retryAtMs = testNowMs;
    }
    char started = '.';
    executeHook = [&] {
      started = service.temperatureActive_.load() ? 't' : service.powerActive_.load() ? 'p'
          : service.observationActive_.load() ? 'o' : 'r';
      throw WorkerStopped{};
    };
    try { service.taskLoop(); } catch (const WorkerStopped &) {}
    executeHook = {};
    return started;
  }

  static constexpr unsigned kOrigins = static_cast<unsigned>(LaMarzoccoRequestOrigin::DOUBLE_FLICK) + 1;
  // Bits: turn on, shot, outbound shot, a command waits, it was accepted, one
  // in flight, manual power allowed, double flick allowed. Then the waiting
  // command's origin, and the new one's. '.' is refused; otherwise whether it
  // cancels what is being sent.
  static char queues(unsigned i) {
    testNowMs = 5000;
    Service service;
    account(service);
    service.config_.standbyAfterShot = service.config_.standbyWhenIdle = true;
    service.manualPower_ = bit(i, 6);
    service.doubleFlickPower_ = bit(i, 7);
    service.shotActive_.store(bit(i, 1));
    outboundShotActive.store(bit(i, 2));
    service.desiredPower_.present = bit(i, 3);
    service.desiredPower_.request.type = LaMarzoccoRequestType::SET_STANDBY;
    service.desiredPower_.request.origin = static_cast<LaMarzoccoRequestOrigin>((i >> 8) % kOrigins);
    service.desiredPower_.commandAccepted = bit(i, 4);
    service.powerActive_.store(bit(i, 5));
    LaMarzoccoRequest request;
    request.type = bit(i, 0) ? LaMarzoccoRequestType::SET_POWER_ON : LaMarzoccoRequestType::SET_STANDBY;
    request.origin = static_cast<LaMarzoccoRequestOrigin>((i >> 8) / kOrigins);
    TaskLockGuard lock(service.mux_);
    if (!service.queueLocked(request)) {
      assert(!service.abortRequested_.load());
      return '.';
    }
    return service.abortRequested_.load() ? 'x' : 'q';
  }

  static void run() {
    wakesOnChangesOnly();
    table("command eligibility", 1U << 10, [](unsigned i) { return eligible(i, false); });
    table("observation eligibility", 1U << 10, [](unsigned i) { return eligible(i, true); });
    table("network change effects", 1U << 11, cancels);
    table("work started", 1U << 12, [](unsigned i) { return starts(i, false); });
    table("work started during a backflush", 1U << 12, [](unsigned i) { return starts(i, true); });
    table("power commands queued", (1U << 8) * kOrigins * kOrigins, queues);
  }
};
}  // namespace openbrewbyweight

int main() {
  using Admission = openbrewbyweight::LaMarzoccoAdmissionTest;
  Admission::run();
  std::stringstream expected;
  expected << std::ifstream(LA_MARZOCCO_ADMISSION).rdbuf();
  if (expected.str() == Admission::recording) return 0;
  std::ofstream("la_marzocco_admission.actual.txt") << Admission::recording;
  std::fputs("The admission recording differs; see la_marzocco_admission.actual.txt\n", stderr);
  return 1;
}
