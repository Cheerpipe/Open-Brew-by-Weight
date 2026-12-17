#pragma once

#include <stdint.h>

// One turn to scan or to connect. The NimBLE host runs a single scan or
// connection attempt at a time, so its clients take turns here. A refusal
// means "ask again later"; nobody ever cancels another client's procedure.
// Safe from any task and from NimBLE callbacks; nothing here waits.
using BleLease = uint32_t;  // 0: not granted

// A firm turn that its holder never returned ends by itself after this long.
constexpr uint32_t kBleFirmLeaseMs = 7000;
// A firm request is forgotten when it is not repeated for this long.
constexpr uint32_t kBleLeaseRequestMs = 1000;

// A yieldable turn may be held for as long as nobody else needs the radio. A
// firm request that finds it busy stays pending, and no new yieldable turn is
// granted until it is served, withdrawn or forgotten.
BleLease bleLeaseTryAcquire(bool yieldable);
void bleLeaseWithdraw();
// A firm request waits for this yieldable turn: its holder should pause.
bool bleLeaseYieldWanted(BleLease lease);
// Makes the turn firm in one step. False when it is no longer the caller's.
bool bleLeaseKeep(BleLease lease);
// Returning a turn that has already passed to someone else has no effect.
void bleLeaseRelease(BleLease lease);
// The host reset and ended every procedure: called by the BLE runtime only.
void bleLeaseReset();
// How many yieldable requests had to wait since the start.
uint32_t bleLeaseYieldableRefusals();
