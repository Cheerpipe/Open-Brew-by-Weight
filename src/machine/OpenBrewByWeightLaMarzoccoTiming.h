#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "OpenBrewByWeightTimingTypes.h"

namespace openbrewbyweight {

// Lock-wait accounting for the Micra service's backflush poll (the control
// loop's input/backflush phase): the poll updates these stats, the
// task-profiler snapshot reads them. Inline with function-local storage so
// every host-test harness that compiles only fragments links the same
// instance; this header is Micra-specific, keeping the concrete feature out
// of the common machine lifecycle.
inline MutexWaitStat &laMarzoccoBackflushWaitStat() {
  static MutexWaitStat stat;
  return stat;
}
// Ownership time of the same mutex by the control task inside the poll.
inline MutexWaitStat &laMarzoccoBackflushHoldStat() {
  static MutexWaitStat stat;
  return stat;
}

}  // namespace openbrewbyweight

namespace openbrewbyweight::la_marzocco_timing {

inline constexpr std::array<uint32_t, 3> kRetryDelaysMs{{3000, 6000, 9000}};
inline constexpr size_t kMaxAttempts = 1U + kRetryDelaysMs.size();
// The socket's own reconnect ladder: the retry after a lost session is
// immediate (the peer closing a healthy connection reopens at once), then
// the shared delays apply, then ever slower retries for a long outage. The
// last delay repeats without limit: a lost cloud is always retried.
inline constexpr std::array<uint32_t, 8> kWsReconnectDelaysMs{
    {0, 1000, 3000, 6000, 9000, 60000, 120000, 300000}};
inline uint32_t wsReconnectDelayMs(uint8_t &attempts) {
  if (attempts < kWsReconnectDelaysMs.size()) ++attempts;
  return kWsReconnectDelaysMs[attempts - 1];
}
inline constexpr uint32_t kStatePollMs = 30000;
// How long a read of the machine's own rinse counts as still checking.
inline constexpr uint32_t kRinseCheckMs = 20000;
// Sample freshness tracks the poll cadence: a confirmed sample stays CURRENT
// until the next poll was due. The exhausted-cycle cooldown shares the
// optimistic overlay grace policy: two full poll intervals.
inline constexpr uint32_t kStateFreshnessMs = kStatePollMs;
// A state read over Bluetooth is proven by its age alone: no subscription
// would push a later change.
inline constexpr uint32_t kBluetoothFreshnessMs = 30000;
inline constexpr uint32_t kOptimisticOverlayMs = 2U * kStatePollMs;
inline constexpr uint32_t kPostWakeObservationDelayMs = 15000;
inline constexpr uint32_t kExhaustedCooldownMs = kOptimisticOverlayMs;
// How long an assumption stands in for a confirmation, by what produced it:
// a cloud-accepted command is confirmed by a push within seconds (the
// 60-second overlay above); a lost connection has no confirmation to wait
// for, so the held state is acted on for 15 minutes and then becomes
// unknown. The paddle restarts the held clock.
inline constexpr uint32_t kStaleRetentionMs = 15U * 60U * 1000U;
// How long an undelivered power command stays worth sending once it is due: an
// automatic standby (scale off or a standby rule) as long as a held state is
// acted on (kStaleRetentionMs); a power-on with the scale, any manual
// command and a double flick's standby only now, not after their owner has
// walked away.
inline constexpr uint32_t kScalePowerOnValidityMs = 2U * 60U * 1000U;
// A machine cleaning that still waits for the paddle after this long was
// forgotten, and no longer holds back the standby rules.
inline constexpr uint32_t kCleaningAbandonedMs = 30U * 60U * 1000U;
// A machine command that exhausts this many cycles while the machine is online
// is dropped instead of re-reading the dashboard every cooldown forever.
inline constexpr uint8_t kMaxCommandCycles = 3;
// An accepted command's new state normally arrives as a push within seconds;
// only after this wait does verification fall back to an HTTPS read.
inline constexpr uint32_t kPushConfirmMs = 10000;
// The companion route and backflush supervision lose the companion after this
// long without a ping (none is expected during a sync hold) or with `up` false.
inline constexpr uint32_t kCompanionAliveMs = 30000;
inline constexpr uint32_t kGateRetryMs = 1000;
// Bluetooth fallback. The cloud is steady after this long without a loss: only
// then is its one extra request made, and the Bluetooth link let go.
inline constexpr uint32_t kCloudSteadyMs = 60000;
// How long the cloud may take to come back before Bluetooth replaces it, not
// counting shots and scale connections, and after a start without Wi-Fi.
inline constexpr uint32_t kCloudLossMs = 20000;
inline constexpr uint32_t kOfflineStartMs = 15000;
inline constexpr uint32_t kBleTokenRetryMs = 24U * 60U * 60U * 1000U;
// The limits of each step of a Bluetooth link. The host gives up a connection
// by itself after kBleConnectMs, but may try again up to three times; the
// client cancels it at kBleConnectLimitMs, before its turn expires.
inline constexpr uint32_t kBleConnectMs = 5000;
inline constexpr uint32_t kBleConnectLimitMs = 6000;
inline constexpr uint32_t kBlePrepareMs = 5000;
inline constexpr uint32_t kBleAuthenticateMs = 3000;
inline constexpr uint32_t kBleTokenRereadMs = 50;
inline constexpr uint32_t kBleStepMs = 2000;
inline constexpr uint32_t kBleCloseMs = 5000;
// How long an order may take to show in the machine's own state.
inline constexpr uint32_t kBleConfirmMs = 3000;
// While Bluetooth keeps the state: one reading well inside the freshness of
// the last, and the radio left to the scale's search between two attempts.
inline constexpr uint32_t kBleReadMs = 10000;
inline constexpr uint32_t kBleRetryMs = 10000;
inline constexpr uint32_t kBleLogCountMs = 60UL * 60 * 1000;  // How often a long outage logs its failures.
inline constexpr uint32_t kBleCommandRetryMs = 2000;  // With a command waiting.
inline constexpr uint32_t kBleRetryMaxMs = 60000;
inline constexpr uint32_t kBleTurnWaitMs = 10000;
// A cloud just back that contradicts Bluetooth: when its state is read again,
// and when the disagreement ends whoever is right.
inline constexpr uint32_t kDisagreementReadMs[] = {60000, 300000};
inline constexpr uint32_t kDisagreementEndMs = 330000;
// The Bluetooth link gives way to a firmware update until it has been quiet
// this long.
inline constexpr uint32_t kFirmwareUpdateQuietMs = 30000;
// How long the owner's release leaves the machine's only Bluetooth slot to others.
inline constexpr uint32_t kBleReleaseMs = 5U * 60U * 1000U;
inline constexpr uint32_t kHttpTimeoutMs = 10000;
// The cloud silently drops keep-alive sockets idle for ~3-5 min (reuse
// observed fine at 189 s, dead from 309 s); reconnect before that window.
inline constexpr uint32_t kHttpReuseIdleMs = 180000;
inline constexpr uint32_t kAccessTokenLifetimeMs = 60U * 60U * 1000U;
inline constexpr uint32_t kAccessTokenRefreshAgeMs = 50U * 60U * 1000U;

inline constexpr bool accessTokenRefreshDue(uint32_t ageMs) {
  return ageMs >= kAccessTokenRefreshAgeMs;
}

class ObservationSchedule {
 public:
  bool automaticDue(uint32_t now) const {
    return (periodic_ || postWakePending_) &&
        tickReached(now, automaticAtMs_) && observationAllowed(now);
  }

  bool observationAllowed(uint32_t now) const {
    return !postWakePending_ || tickReached(now, postWakeAtMs_);
  }

  void dueNow(uint32_t now) { automaticAtMs_ = now; periodic_ = true; }
  void suspendPeriodic() { periodic_ = false; }

  void armPostEvent(uint32_t now) {
    automaticAtMs_ = now;
    postWakeAtMs_ = now + kPostWakeObservationDelayMs;
    postWakePending_ = true;
  }

  bool observationStarted(uint32_t now) {
    if (postWakePending_ && tickReached(now, postWakeAtMs_)) {
      postWakePending_ = false;
      return true;
    }
    return false;
  }

  // A completed observation (including a manual refresh after rejected
  // credentials) resumes periodic polling.
  void scheduleNext(uint32_t now) {
    periodic_ = true;
    if (!postWakePending_) automaticAtMs_ = now + kStatePollMs;
  }

 private:
  uint32_t automaticAtMs_ = 0;
  uint32_t postWakeAtMs_ = 0;
  bool postWakePending_ = false;
  bool periodic_ = true;
};

static_assert(kRetryDelaysMs[0] < kRetryDelaysMs[1] &&
                  kRetryDelaysMs[1] < kRetryDelaysMs[2]);
static_assert(kWsReconnectDelaysMs.front() == 0 &&
                  kWsReconnectDelaysMs[4] == kRetryDelaysMs.back());
static_assert(kStatePollMs > 0);
static_assert(kOptimisticOverlayMs == 2U * kStatePollMs);
static_assert(kPostWakeObservationDelayMs < kOptimisticOverlayMs);
static_assert(kStaleRetentionMs > kOptimisticOverlayMs);
static_assert(kAccessTokenRefreshAgeMs < kAccessTokenLifetimeMs);

}  // namespace openbrewbyweight::la_marzocco_timing
