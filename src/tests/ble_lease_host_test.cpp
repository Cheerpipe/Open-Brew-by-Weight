// The turn to scan or connect: who gets it, who waits and how it comes back.
#include <atomic>
#include <cassert>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

using portMUX_TYPE = std::mutex;
#define portMUX_INITIALIZER_UNLOCKED {}
static void portENTER_CRITICAL(portMUX_TYPE *mux) { mux->lock(); }
static void portEXIT_CRITICAL(portMUX_TYPE *mux) { mux->unlock(); }
static std::atomic<uint32_t> nowMs{0xfffff000U};  // Across the clock's wraparound.
static int64_t esp_timer_get_time() { return static_cast<int64_t>(nowMs.load()) * 1000; }
#include "../../idf/components/OpenBrewByWeightBleRuntime/OpenBrewByWeightBleLease.cpp"

static void aloneEveryRequestIsGranted() {
  for (int i = 0; i < 20; ++i) {
    const BleLease scan = bleLeaseTryAcquire(true);
    assert(scan != 0);
    nowMs += 600000;  // A search has no time limit.
    assert(!bleLeaseYieldWanted(scan) && bleLeaseKeep(scan));
    nowMs += 2000;
    bleLeaseRelease(scan);
  }
  assert(bleLeaseYieldableRefusals() == 0);
}

static void aFirmRequestPausesTheSearch() {
  const BleLease scan = bleLeaseTryAcquire(true);
  assert(bleLeaseTryAcquire(false) == 0 && bleLeaseYieldWanted(scan));
  bleLeaseRelease(scan);
  // The search cannot slip back in before the one that waits.
  assert(bleLeaseTryAcquire(true) == 0 && bleLeaseYieldableRefusals() == 1);
  const BleLease connect = bleLeaseTryAcquire(false);
  assert(connect != 0 && connect != scan);
  assert(bleLeaseTryAcquire(true) == 0 && !bleLeaseYieldWanted(connect));
  bleLeaseRelease(scan);  // An old number frees nothing.
  assert(bleLeaseTryAcquire(true) == 0);
  bleLeaseRelease(connect);
  const BleLease again = bleLeaseTryAcquire(true);
  assert(again != 0);
  bleLeaseRelease(again);
}

static void aFoundScaleWins() {
  const BleLease scan = bleLeaseTryAcquire(true);
  assert(bleLeaseTryAcquire(false) == 0);
  assert(bleLeaseKeep(scan) && !bleLeaseYieldWanted(scan));
  assert(bleLeaseTryAcquire(false) == 0);
  bleLeaseRelease(scan);
  const BleLease connect = bleLeaseTryAcquire(false);
  assert(connect != 0 && !bleLeaseKeep(scan));
  bleLeaseRelease(connect);
}

static void aRequestEnds() {
  const BleLease scan = bleLeaseTryAcquire(true);
  assert(bleLeaseTryAcquire(false) == 0 && bleLeaseYieldWanted(scan));
  bleLeaseWithdraw();
  assert(!bleLeaseYieldWanted(scan));
  // One that stops asking is forgotten; one that keeps asking is not.
  for (int i = 0; i < 5; ++i) {
    assert(bleLeaseTryAcquire(false) == 0);
    nowMs += kBleLeaseRequestMs - 1;
    assert(bleLeaseYieldWanted(scan));
  }
  nowMs += 1;
  assert(!bleLeaseYieldWanted(scan));
  bleLeaseRelease(scan);
  const BleLease next = bleLeaseTryAcquire(true);
  assert(next != 0);
  bleLeaseRelease(next);
}

static void aLeakedTurnExpires() {  // F43
  const BleLease leaked = bleLeaseTryAcquire(false);
  nowMs += kBleFirmLeaseMs - 1;
  assert(bleLeaseTryAcquire(true) == 0 && bleLeaseKeep(leaked));  // Keeping does not extend it.
  nowMs += 1;
  const BleLease scan = bleLeaseTryAcquire(true);
  assert(scan != 0 && !bleLeaseKeep(leaked));
  bleLeaseRelease(leaked);
  assert(bleLeaseTryAcquire(true) == 0);
  bleLeaseRelease(scan);
}

static void aHostResetFreesEverything() {
  const BleLease scan = bleLeaseTryAcquire(true);
  assert(bleLeaseTryAcquire(false) == 0);
  bleLeaseReset();
  assert(!bleLeaseKeep(scan));
  const BleLease next = bleLeaseTryAcquire(true);
  assert(next != 0);
  bleLeaseRelease(next);
}

static void onlyOneHolderAtATime() {
  std::atomic<int> holders{0};
  std::atomic<unsigned> firmTurns{0}, searches{0};
  std::atomic<bool> stop{false};
  std::thread search([&] {
    while (!stop) {
      const BleLease lease = bleLeaseTryAcquire(true);
      if (lease == 0) { std::this_thread::yield(); continue; }
      assert(holders.fetch_add(1) == 0);
      ++searches;
      for (int i = 0; i < 100 && !bleLeaseYieldWanted(lease); ++i) std::this_thread::yield();
      holders.fetch_sub(1);
      bleLeaseRelease(lease);
    }
  });
  std::thread connect([&] {
    while (firmTurns < 2000) {
      const BleLease lease = bleLeaseTryAcquire(false);
      if (lease == 0) { std::this_thread::yield(); continue; }
      assert(holders.fetch_add(1) == 0);
      ++firmTurns;
      holders.fetch_sub(1);
      bleLeaseRelease(lease);
    }
    while (searches == 0) std::this_thread::yield();
    stop = true;
  });
  connect.join();
  search.join();
}

int main() {
  aloneEveryRequestIsGranted();
  aFirmRequestPausesTheSearch();
  aFoundScaleWins();
  aRequestEnds();
  aLeakedTurnExpires();
  aHostResetFreesEverything();
  onlyOneHolderAtATime();
}
