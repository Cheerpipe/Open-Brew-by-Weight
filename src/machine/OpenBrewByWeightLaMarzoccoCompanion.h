#pragma once

// Boundary between the companion link (network side, docs/COMPANION_LINK.md)
// and the La Marzocco service (Linea Micra builds only). The link owns the
// socket, the pairing secret and the frame codec; the service owns the route,
// the observation fence and every command. Neither side blocks on the other:
// inbound calls take the service mutex briefly, and outbound frames are
// pulled by the link from a snapshot the service keeps current.

#include <cstddef>
#include <cstdint>

struct cJSON;

namespace openbrewbyweight {

enum class LaMarzoccoCompanionStateKind : uint8_t { FULL, PUSH, READ };
enum class LaMarzoccoCompanionCommandOp : uint8_t {
  NONE, TEMPERATURE, STANDBY, POWER_ON, REFRESH, STEAM, STEAM_LEVEL
};
enum class LaMarzoccoCompanionRoute : uint8_t { DIRECT, PENDING, COMPANION };

// What the service wants the link to send. The link resends the whole
// snapshot after every new authenticated session and sends a field again
// whenever its sequence changes.
struct LaMarzoccoCompanionOutbox {
  uint32_t configSequence = 0;  // cfg frame
  bool lmSwitch = false;
  bool observe = false;
  bool websocketConnection = true;  // false: API polling
  uint32_t credentialsGeneration = 0;  // creds frame (0: nothing to send)
  bool credentialsErase = false;
  uint32_t routeSequence = 0;  // route frame
  bool routeCompanion = false;
  uint32_t holdSequence = 0;  // hold frame
  bool hold = false;
  uint32_t commandId = 0;  // cmd frame; 0 or an id already sent: none
  LaMarzoccoCompanionCommandOp commandOp = LaMarzoccoCompanionCommandOp::NONE;
  uint16_t commandValue = 0;  // tenths of a degree for TEMPERATURE
};

// Sampled when a link frame arrives, before it is verified or parsed, the
// way the direct socket stamps a push at its first byte: a power command
// issued while the frame is decoded must not make it look newer.
struct LaMarzoccoCompanionIngress {
  uint32_t intent = 0;   // power generation
  uint32_t attempt = 0;  // backflush ingress attempt
};

// The companion's report on its La Marzocco subscription.
struct LaMarzoccoCompanionUpstream {
  bool subscribed = false;
  uint32_t epoch = 0;
  uint32_t tokenRenewInS = 0;
  bool refused = false;  // The account was rejected.
  bool policy = false;   // The account must accept a policy first.
};

// What a state frame is ordered by: its upstream epoch and, for a read, the
// last command it was taken after.
struct LaMarzoccoCompanionStateOrder {
  uint32_t epoch = 0;
  uint32_t afterCommand = 0;
};

// Published by the service for Admin and Diagnostic.
struct LaMarzoccoCompanionRouteStatus {
  LaMarzoccoCompanionRoute route = LaMarzoccoCompanionRoute::DIRECT;
  bool upstreamSubscribed = false;
  bool upstreamRefused = false;
  bool credentialsConfirmed = false;
  uint32_t upstreamEpoch = 0;
  uint32_t routeSinceMs = 0;
  uint32_t switches = 0;  // route changes since boot
  uint32_t commands = 0;  // commands sent through the companion since boot
  const char *reason = "none";  // why the route is direct
};

#if OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION == OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION_LA_MARZOCCO_CLOUD
// Link side → service. All may run on the HTTP or network task.
void machineIntegrationCompanionLink(bool ready, bool lmSwitch);
void machineIntegrationCompanionPing(bool upstreamAlive);
// A sync hold started or ended: the companion pings neither during it.
void machineIntegrationCompanionSyncHold(bool on);
void machineIntegrationCompanionUpstream(const LaMarzoccoCompanionUpstream &upstream);
void machineIntegrationCompanionCredentials(uint32_t generation, bool ok);
LaMarzoccoCompanionIngress machineIntegrationCompanionIngress();
// `dashboard` is the `d` object of an `st` frame. False rejects a push (the
// link closes, as the direct socket does on a rejected push); a rejected
// `full` or `read` is logged and ignored, as a failed direct read is.
bool machineIntegrationCompanionState(LaMarzoccoCompanionStateKind kind,
                                      LaMarzoccoCompanionStateOrder order,
                                      const cJSON *dashboard, LaMarzoccoCompanionIngress ingress);
void machineIntegrationCompanionCommandResult(uint32_t id, bool accepted,
                                              uint16_t httpStatus,
                                              const char *refusal = nullptr);
// Service → link.
LaMarzoccoCompanionOutbox machineIntegrationCompanionOutbox();
LaMarzoccoCompanionRouteStatus machineIntegrationCompanionRouteStatus();
// Copies the account for the creds frame; the caller encrypts and wipes it.
bool machineIntegrationCompanionCopyCredentials(uint32_t generation, char *email,
                                                size_t emailCapacity, char *password,
                                                size_t passwordCapacity, char *serial,
                                                size_t serialCapacity);
// Wakes the link owner when the outbox changed (set by the network side).
void setMachineIntegrationCompanionNotify(void (*notify)());
#endif

}  // namespace openbrewbyweight
