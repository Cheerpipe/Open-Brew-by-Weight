#include <cassert>

#include "machine/OpenBrewByWeightLaMarzoccoRoute.h"

using namespace openbrewbyweight;
using Route = LaMarzoccoRoute;

namespace {
struct Bench {
  LaMarzoccoRoutePolicy policy;
  LaMarzoccoRouteFacts facts;
  uint32_t now;

  explicit Bench(uint32_t start = 1000) : now(start) {
    facts.usable = facts.observing = facts.wifi = facts.cloudDelivers = facts.stateReturned = true;
    (void)policy.update({}, now);
    assert(step(0) == Route::CLOUD && !policy.wantsLink());
  }
  Route step(uint32_t ms) { return policy.update(facts, now += ms); }
  Route run(uint32_t ms) {
    for (uint32_t done = 0; done < ms; done += 250) (void)step(250);
    return policy.route();
  }
  void lose() {
    facts.cloudDelivers = facts.stateReturned = false;
    assert(step(0) == Route::WAITING);
  }
  void enterBluetooth() {
    lose();
    assert(run(20000) == Route::NONE && policy.wantsLink());
    facts.bleCurrent = true;
    assert(step(250) == Route::BLUETOOTH);
  }
};

void lossIsWaitedOut() {
  for (uint32_t start : {1000U, UINT32_MAX - 5000U}) {  // And across the clock's rollover.
    Bench b(start);
    b.lose();
    assert(b.run(19750) == Route::WAITING && !b.policy.wantsLink());
    assert(b.step(250) == Route::NONE && b.policy.wantsLink());
    b.facts.bleCurrent = true;
    assert(b.step(250) == Route::BLUETOOTH);
  }
}

void shortDropNeverStartsBluetooth() {  // F37
  Bench b;
  b.facts.commandWaiting = true;
  for (int drop = 0; drop < 10; ++drop) {
    b.lose();
    assert(b.run(19000) == Route::WAITING && !b.policy.wantsLink());
    b.facts.cloudDelivers = b.facts.stateReturned = true;
    assert(b.step(250) == Route::CLOUD && !b.policy.wantsLink());
  }
}

void pausesDoNotCount() {  // F38
  Bench b;
  b.lose();
  (void)b.run(15000);
  b.facts.cloudPaused = true;
  assert(b.run(60000) == Route::WAITING && !b.policy.wantsLink());
  b.facts.cloudPaused = false;
  assert(b.run(4750) == Route::WAITING);
  assert(b.step(250) == Route::NONE && b.policy.wantsLink());
  b.facts.bleCurrent = true;
  (void)b.step(250);
  b.facts.cloudPaused = true;  // A shot keeps the link and the route.
  assert(b.run(60000) == Route::BLUETOOTH && b.policy.wantsLink());
}

void commandsThatCannotWait() {
  for (bool wifi : {false, true}) {
    Bench b;
    b.lose();
    b.facts.commandWaiting = true;
    b.facts.wifi = wifi;
    b.facts.commandBlocked = wifi;
    assert(b.step(250) == Route::NONE && b.policy.wantsLink());
  }
  Bench b;  // With Wi-Fi and no failed attempt the cloud still comes first.
  b.lose();
  b.facts.commandWaiting = true;
  assert(b.step(250) == Route::WAITING && !b.policy.wantsLink());
  // A command the delivering cloud has not carried never opens a link.
  Bench up;
  up.facts.commandWaiting = up.facts.commandBlocked = true;
  assert(up.run(60000) == Route::CLOUD && !up.policy.wantsLink());
}

void cloudTakesTheStateBack() {
  Bench b;
  b.enterBluetooth();
  b.facts.cloudDelivers = true;  // Connected, but the state is still Bluetooth's.
  assert(b.run(120000) == Route::BLUETOOTH && b.policy.wantsLink());
  b.facts.stateReturned = true;
  assert(b.step(250) == Route::CLOUD && !b.policy.wantsLink());

  Bench early;
  early.enterBluetooth();
  early.facts.cloudDelivers = early.facts.stateReturned = true;
  assert(early.step(250) == Route::CLOUD && early.policy.wantsLink());
  assert(early.run(59750) == Route::CLOUD && early.policy.wantsLink());
  assert(early.step(250) == Route::CLOUD && !early.policy.wantsLink());
}

void unsteadyInternetKeepsOneLink() {  // F23
  Bench b;
  b.enterBluetooth();
  for (int i = 0; i < 20; ++i) {
    b.facts.cloudDelivers = b.facts.stateReturned = true;
    (void)b.run(30000);
    assert(b.policy.wantsLink());
    b.facts.cloudDelivers = b.facts.stateReturned = false;
    assert(b.run(5000) == Route::BLUETOOTH && b.policy.wantsLink());
  }
}

void cloudBackBeforeAnyReadingDropsTheAttempt() {
  Bench b;
  b.lose();
  (void)b.run(21000);
  assert(b.policy.wantsLink());
  b.facts.cloudDelivers = b.facts.stateReturned = true;
  assert(b.step(250) == Route::CLOUD && !b.policy.wantsLink());
}

void anOrderUnderWayKeepsItsLink() {  // F22
  for (bool observing : {true, false}) {
    Bench b;
    b.facts.observing = observing;
    b.lose();
    b.facts.commandWaiting = true;
    b.facts.wifi = false;
    (void)b.step(250);
    b.facts.ordering = true;
    b.facts.wifi = b.facts.cloudDelivers = b.facts.stateReturned = true;
    (void)b.run(3000);
    assert(b.policy.wantsLink());
    b.facts.ordering = b.facts.commandWaiting = false;
    (void)b.step(250);
    assert(!b.policy.wantsLink());
  }
}

void linkLostKeepsTrying() {
  Bench b;
  b.enterBluetooth();
  b.facts.bleCurrent = false;
  assert(b.run(60000) == Route::NONE && b.policy.wantsLink());
  b.facts.cloudDelivers = true;  // Also while the cloud disagrees.
  assert(b.step(250) == Route::NONE && b.policy.wantsLink());
}

void withoutStateReadingOnlyCommandsConnect() {
  Bench b;
  b.facts.observing = false;
  b.lose();
  assert(b.run(120000) == Route::NONE && !b.policy.wantsLink());
  b.facts.commandWaiting = true;
  assert(b.step(250) == Route::NONE && b.policy.wantsLink());
  b.facts.commandWaiting = false;
  (void)b.step(250);
  assert(!b.policy.wantsLink());
}

void notUsableIsToday() {
  Bench b;
  b.enterBluetooth();
  b.facts.usable = false;
  assert(b.step(250) == Route::NONE && !b.policy.wantsLink());
  b.facts.commandWaiting = b.facts.commandBlocked = true;
  assert(b.run(120000) == Route::NONE && !b.policy.wantsLink());
  b.facts.cloudDelivers = true;
  assert(b.step(250) == Route::CLOUD && !b.policy.wantsLink());
}

void whoCarriesACommand() {
  Bench b;
  const auto carries = [&b] { return b.policy.carriesCommands(b.facts); };
  b.facts.commandWaiting = true;
  assert(!carries());
  b.lose();
  assert(!carries());  // The cloud first, while it may come back.
  b.facts.commandBlocked = true;
  assert(b.step(250) == Route::NONE && carries());
  b.facts.commandBlocked = false;
  assert(b.step(250) == Route::NONE && !carries());  // Connecting, and the cloud may try again.
  b.facts.bleCurrent = true;
  assert(b.step(250) == Route::BLUETOOTH && carries());
  b.facts.cloudDelivers = b.facts.stateReturned = true;
  assert(b.step(250) == Route::CLOUD && b.policy.wantsLink() && !carries());
  b.facts.ordering = true;  // An order under way ends where it began.
  assert(b.step(250) == Route::CLOUD && carries());
}

void startWithoutWifi() {
  LaMarzoccoRoutePolicy policy;
  LaMarzoccoRouteFacts facts;
  facts.usable = facts.observing = true;
  uint32_t now = 0;
  for (; now < 15000; now += 250) {
    assert(policy.update(facts, now) == Route::WAITING && !policy.wantsLink());
  }
  (void)policy.update(facts, now);
  assert(policy.wantsLink());

  LaMarzoccoRoutePolicy joined;  // Wi-Fi in time restores the full wait.
  for (now = 0; now < 19000; now += 250) {
    facts.wifi = now >= 10000;
    (void)joined.update(facts, now);
  }
  assert(!joined.wantsLink());
}
}  // namespace

int main() {
  lossIsWaitedOut();
  shortDropNeverStartsBluetooth();
  pausesDoNotCount();
  commandsThatCannotWait();
  cloudTakesTheStateBack();
  unsteadyInternetKeepsOneLink();
  cloudBackBeforeAnyReadingDropsTheAttempt();
  anOrderUnderWayKeepsItsLink();
  linkLostKeepsTrying();
  withoutStateReadingOnlyCommandsConnect();
  notUsableIsToday();
  whoCarriesACommand();
  startWithoutWifi();
}
