#pragma once

#include "OpenBrewByWeightLaMarzoccoSettings.h"
#include "OpenBrewByWeightLaMarzoccoBle.h"
#include "OpenBrewByWeightLaMarzoccoRoute.h"
#include "OpenBrewByWeightLaMarzoccoBleTest.h"
#include "OpenBrewByWeightLaMarzoccoTypes.h"
#include "OpenBrewByWeightMachineIntegration.h"
#include "OpenBrewByWeightLaMarzoccoCompanion.h"
#include "OpenBrewByWeightLaMarzoccoPowerState.h"
#include "OpenBrewByWeightLaMarzoccoObservation.h"
#include "OpenBrewByWeightLaMarzoccoWebSocket.h"
#include "OpenBrewByWeightLaMarzoccoTiming.h"
#include "OpenBrewByWeightPsram.h"
#include "OpenBrewByWeightBootHeap.h"
#include "OpenBrewByWeightTaskMutex.h"
#include "OpenBrewByWeightOutboundAdmission.h"

#include <atomic>
#include <OpenBrewByWeightClock.h>
#include <esp_http_client.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace openbrewbyweight {

class OpenBrewByWeightLaMarzoccoService {
 public:
  bool begin();
  void inhibitCloud() {
    const bool shot = outboundShotActive.load(std::memory_order_acquire);
    const bool pause = !shot || outboundScaleConnected.load(std::memory_order_acquire);
    if (shot) {
      shotGeneration_.fetch_add(1, std::memory_order_acq_rel);
      if (pause) disconnectGeneration_.fetch_add(1, std::memory_order_acq_rel);
    }
    if (pause || powerActive_.load() || temperatureActive_.load())
      abortRequested_.store(true, std::memory_order_release);
    if (task_ != nullptr) xTaskNotifyGive(task_);
  }
  // Control task: paddle activity or a busy machine withdraws a standby a
  // rule or a double flick asked for and the cloud has not taken yet, also
  // one post() still holds.
  void withdrawAutomaticStandby() {
    if (postedPower_.origin != LaMarzoccoRequestOrigin::SCALE) postedPowerPresent_ = false;
    activityGeneration_.fetch_add(1, std::memory_order_acq_rel);
    if (task_ != nullptr) xTaskNotifyGive(task_);
  }
  void publishConfig(const LaMarzoccoPersistedSettings &settings,
                     uint32_t configGeneration);
  void publishNetworkState(bool staConnected, bool apActive, bool shotActive,
                           bool scaleConnecting);
  // Admin → Machine control: whether manual power commands are allowed; and
  // whether a double flick of the paddle may ask for standby.
  void publishManualPower(bool enabled, bool doubleFlick = false);
  // Whether a flick is the machine's own rinse: turning it on reads that
  // rinse once, and so does each time the machine turns on meanwhile.
  void publishMachineRinse(bool wanted);
  bool queueConnect(uint32_t requestId, const char *username,
                    const char *password);
  bool queueRelist(uint32_t requestId);
  bool queue(const LaMarzoccoRequest &request);
  // Control task only, for temperature and power commands: never waits on
  // mux_. Contention defers the command to the task's next successful lock,
  // latest wins per kind, but a standby rule never replaces a waiting power
  // command, as in queue().
  void post(const LaMarzoccoRequest &request);
  bool selectDiscoveredMachine(const char *serial,
                               LaMarzoccoPersistedSettings &settings) const;
  void clearDiscovery();
  LaMarzoccoStatus currentStatus() const;
  // Control task only: never waits on mux_ — tryLocks, refreshes the
  // task-owned cache, and serves the last snapshot on contention.
  LaMarzoccoStatus statusPoll() const;
  // What the last statusPoll() served, for the later readers of the same loop.
  const LaMarzoccoStatus &polledStatus() const { return statusCache_; }
  // True when that served cache is older than the poll staleness bound.
  bool statusPollStale() const;
  LaMarzoccoCloudCall cloudCall() const;
  HeapLifecycleAggregate heapTelemetry() const;
  LaMarzoccoWebSocketStatus websocketStatus(bool includeTraffic = true) const;
  LaMarzoccoDiscoverySnapshot discovery() const;
  // Control task only: physicalStart() and finishBackflush() never wait on
  // mux_ either (see their definitions for the contended resolution).
  MachinePhysicalStartDisposition physicalStart(MachineBackflushPermit *permit = nullptr);
  MachineBackflushSnapshot backflush(bool consume = false);
  void finishBackflush(uint32_t attempt);
  // Companion route (docs/COMPANION_LINK.md): the link calls these from the
  // HTTP or network task; each takes mux_ briefly and never logs under it.
  void companionLink(bool ready, bool lmSwitch);
  void companionPing(bool upstreamAlive);
  void companionSyncHold(bool on);
  void companionUpstream(const LaMarzoccoCompanionUpstream &upstream);
  void companionCredentials(uint32_t generation, bool ok);
  LaMarzoccoCompanionIngress companionIngress() const;
  bool companionState(LaMarzoccoCompanionStateKind kind, LaMarzoccoCompanionStateOrder order,
                      const cJSON *dashboard, LaMarzoccoCompanionIngress ingress);
  // `refusal`: why the machine refused a command already answered as accepted.
  void companionCommandResult(uint32_t id, bool accepted, uint16_t httpStatus,
                              const char *refusal = nullptr);
  LaMarzoccoCompanionOutbox companionOutbox() const;
  LaMarzoccoCompanionRouteStatus companionRouteStatus() const;
  LaMarzoccoBleStatus bleStatus() const;
  // Any task: lets Bluetooth stand in for the cloud, or not. False only while
  // the stored record is still being read.
  bool setBleFallback(bool allowed);
  // Any task: leaves the machine's only Bluetooth slot free for 5 minutes.
  void requestBleRelease() {
    bleReleaseRequested_.store(true, std::memory_order_release);
    if (task_ != nullptr) xTaskNotifyGive(task_);
  }
  LaMarzoccoBleTestRefusal startBleTest(LaMarzoccoBleTest test);
  LaMarzoccoBleTestStatus bleTestStatus() const;
  bool companionCopyCredentials(uint32_t generation, char *email, size_t emailCapacity,
                                char *password, size_t passwordCapacity, char *serial,
                                size_t serialCapacity) const;
  void setCompanionNotify(void (*notify)()) { companionNotify_.store(notify); }

 private:
#if defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
  friend struct LaMarzoccoAdmissionTest;
  friend struct LaMarzoccoCancellationTest;
  friend struct LaMarzoccoStatusReplayTest;
  friend struct LaMarzoccoServiceHarness;
  friend struct LaMarzoccoBleRecordTest;
  friend struct LaMarzoccoBleTokenTest;
  friend struct LaMarzoccoBleTestTest;
  friend struct LaMarzoccoBleRulesTest;
  friend struct LaMarzoccoBleRouteTest;
  friend struct LaMarzoccoWebSocketTest;
#endif
  struct IoBuffer;
  struct WorkBuffer;
  struct WebSocketBuffer;
  struct RequestStateGuard;
  struct PendingRequest {
    LaMarzoccoRequest request = {};
    LaMarzoccoPersistedSettings credentials = {};
    uint32_t identityGeneration = 0;
    LaMarzoccoObservationStamp snapshotStamp;
    bool initialSnapshot = false;
    bool present = false;
  };
  // A preset's machine settings (brew target and steam) to apply.
  struct DesiredTemperature {
    LaMarzoccoRequest request = {};
    uint32_t machineConfigGeneration = 0;
    uint32_t retryAtMs = 0;
    uint8_t cycles = 0;  // Exhausted cycles while the machine was online.
    bool present = false;
    uint8_t accepted = 0;  // Settings whose command the cloud accepted.
    uint8_t refused = 0;   // Settings whose command the machine refused once.
    bool cloudBlocked = false;  // Its last cloud attempt did not get through.
  };
  struct DesiredPower {
    LaMarzoccoRequest request = {};
    uint32_t machineConfigGeneration = 0;
    uint32_t shotGeneration = 0;
    uint32_t activityGeneration = 0;
    uint32_t queuedAtMs = 0;
    uint32_t retryAtMs = 0;
    uint8_t cycles = 0;  // Exhausted cycles while the machine was online.
    bool present = false;
    bool commandAccepted = false;
    bool commandRefused = false;  // The machine refused it once; it is sent once more.
    // It canceled a command that may have left anyway, by either route.
    bool canceledInFlight = false;
    bool cloudBlocked = false;  // Its last cloud attempt did not get through.
    bool sentOverBle = false;   // It left over Bluetooth and was not confirmed.
  };
  // What the worker logs after its lock: a power command dropped before it
  // finished, each confirmed power change with what asked for it, and the
  // machine leaving or rejoining the cloud.
  struct PowerLog {
    LaMarzoccoRequest dropped = {};
    const char *droppedReason = nullptr;
    MachinePowerCause wantedBy = MachinePowerCause::NONE;
    uint32_t wantedAtMs = 0, unreachableAtMs = 0;
    bool unreachable = false;
    LaMarzoccoPowerState wanted = LaMarzoccoPowerState::UNKNOWN;
    LaMarzoccoPowerState confirmed = LaMarzoccoPowerState::UNKNOWN;
  };

  static void taskEntry(void *context);
  static esp_err_t httpEvent(esp_http_client_event_t *event);
  void taskLoop();
  static void websocketEvent(void *context, const char *, int32_t event, void *data);
  static bool stompFrame(void *context, const struct LaMarzoccoStompFrame &frame);
  bool websocketAdmitted(bool starting = false) const;
  bool shotTransportPaused() const {
    return outboundScaleConnected.load(std::memory_order_acquire) &&
        (outboundShotActive.load(std::memory_order_acquire) ||
         shotActive_.load(std::memory_order_acquire));
  }
  // The companion holds its reads, and the controller drops them, while the
  // scale needs the radio: one rule, so a read held through a shot is not
  // released into the BLE quiet interval that follows it.
  bool companionHold() const {
    return shotTransportPaused() || scaleConnecting_.load(std::memory_order_acquire) ||
        outboundScaleInhibited();
  }
  bool sendSubscription(bool on = true);
  void askRinseLocked() OBBW_REQUIRES(mux_);
  void applyPushLocked(const LaMarzoccoObservation &update, uint32_t ingressAttempt) OBBW_REQUIRES(mux_);
  bool mergeReadLocked(const LaMarzoccoObservation &update) OBBW_REQUIRES(mux_);
  void serviceWebSocket();
  void stopWebSocket(bool release = false);
  bool serviceCompanion();
  bool companionCommand(LaMarzoccoCompanionCommandOp op, uint16_t value);
  void leaveCompanionLocked(const char *reason, bool loss) OBBW_REQUIRES(mux_);
  void dropCompanionFeedLocked() OBBW_REQUIRES(mux_);
  bool companionFeedLiveLocked() const OBBW_REQUIRES(mux_);
  uint32_t companionIntentLocked(uint32_t afterCommand) const OBBW_REQUIRES(mux_);
  void recordCompanionIntentLocked(uint32_t command) OBBW_REQUIRES(mux_);
  void refreshCompanionConfigLocked() OBBW_REQUIRES(mux_);
  void notifyCompanion() const {
    if (auto notify = companionNotify_.load()) notify();
  }
  static void logCompanionRoute(LaMarzoccoCompanionRoute from, LaMarzoccoCompanionRoute to,
                                const char *reason, uint32_t silentMs = 0);
  // Bluetooth route (OpenBrewByWeightLaMarzoccoBleRoute.inc): cloud task only.
  void serviceBluetooth();
  void loadBleRecord();
  void saveBleRecord();
  bool cloudDeliversLocked() const OBBW_REQUIRES(mux_);
  bool bleTokenDue();
  void requestBleToken();
  void storeBleToken(const cJSON *things, const char *serial);
  void learnBleAddress();
  void logBleSearch(bool searching);
  // One power order over Bluetooth: read, stop when the machine already is
  // there, check again, write once, and read until it shows or time is up.
  struct BleOrder {
    enum class Phase : uint8_t { START, READING, ORDERING, CONFIRMING } phase = Phase::START;
    LaMarzoccoPowerState wanted = LaMarzoccoPowerState::UNKNOWN;
    uint32_t orderedAtMs = 0;
    uint16_t target = 0;  // The coffee target wanted; 0 for a power order.
    bool force = false;   // Also to a machine already so: a canceled order may still change it.
  };
  enum class BleStep : uint8_t { PENDING, DONE, ALREADY, UNCONFIRMED, CANCELED, FAILED };
  bool openBle(uint32_t turnLimitMs);
  void releaseBle();
  bool bleCycleActive() const;
  bool bleScaleCycleActive() const;
  bool bleAllowed() const;
  bool bleMayOrder() const;
  BleStep stepBle(BleOrder &order, bool power, bool allowed);
  void noteBleReading();
  void noteBleCommand(const char *command, BleStep step);
  void serviceBleRoute();
  void publishBleReading();
  LaMarzoccoRouteFacts routeFacts(uint32_t now);
  void noteBleLinkLost(const LaMarzoccoRouteFacts &facts, uint32_t now);
  uint32_t bleWaitMs(bool commandWaiting) const;
  bool orderPowerOverBle(uint32_t now);
  bool orderTargetOverBle(uint32_t now);
  bool handOverToBle(const LaMarzoccoRequest &request);
  void logBleStay(uint32_t now);
  // Nothing of the cloud's may hold the worker while Bluetooth has a command due.
  bool bleBusyWithCommandLocked() const OBBW_REQUIRES(mux_) {
    const uint32_t now = millis();
    return bleCommands_ && ble_.state() != LaMarzoccoBleState::IDLE &&
        ((desiredPower_.present && tickReached(now, desiredPower_.retryAtMs)) ||
         (desiredTemperature_.present && tickReached(now, desiredTemperature_.retryAtMs)));
  }
  void serviceDisagreement(const LaMarzoccoRouteFacts &facts, uint32_t now);
  void readBleState(const LaMarzoccoRouteFacts &facts, uint32_t now);
  // The worker's pause between passes: short while a link needs its attention.
  uint32_t idleWaitMs() const {
    return ble_.state() == LaMarzoccoBleState::IDLE || ble_.state() == LaMarzoccoBleState::READY ? 250 : 10;
  }
  void serviceBleTest();
  void finishBleTest(const char *result);
  LaMarzoccoBleTestStatus bleTestStatus_ OBBW_GUARDED_BY(mux_);
  bool bleTestRequested_ = false, bleTestLink_ = false;
  uint32_t bleTestStartedAtMs_ = 0, bleTestHoldAtMs_ = 0;
  BleOrder bleTestOrder_;
  void adoptBleMachineLocked(const LaMarzoccoPersistedSettings &settings) OBBW_REQUIRES(mux_);
  void waitRetry(uint32_t delayMs);
  void execute(PendingRequest &pending);
  bool executeConnect(PendingRequest &pending);
  void executeRelist(PendingRequest &pending);
  bool executeObservation(const PendingRequest &pending);
  bool executeTemperatureApplication(const LaMarzoccoRequest &request,
                                     uint32_t machineConfigGeneration);
  bool executePowerApplication(const LaMarzoccoRequest &request,
                               uint32_t machineConfigGeneration);
  bool ensureSession(const LaMarzoccoPersistedSettings &settings, bool registerKey,
                     bool *renewed = nullptr);
  void discardAccessToken();
  static bool generateInstallationKey(LaMarzoccoPersistedSettings &settings);
  bool registerInstallation(const LaMarzoccoPersistedSettings &settings);
  bool signIn(const LaMarzoccoPersistedSettings &settings);
  void rememberSignIn(uint32_t account, bool rejected);
  bool refreshToken(const LaMarzoccoPersistedSettings &settings);
  bool listMachines(const LaMarzoccoPersistedSettings &settings,
                    LaMarzoccoDiscoverySnapshot &result);
  bool readDashboard(const LaMarzoccoPersistedSettings &settings,
                     LaMarzoccoStatus &result,
                     const LaMarzoccoObservationStamp *snapshot = nullptr);
  bool writePresetSetting(const LaMarzoccoPersistedSettings &settings, uint8_t setting,
                          uint16_t value);
  bool writeStandby(const LaMarzoccoPersistedSettings &settings);
  bool writePowerOn(const LaMarzoccoPersistedSettings &settings);
  bool acceptPolicy(const LaMarzoccoPersistedSettings &settings);
  // A cloud call as the diagnostics name it: its purpose and endpoint path.
  struct CloudCall {
    const char *purpose;
    const char *endpoint;
  };
  bool cloudRequest(const LaMarzoccoPersistedSettings &settings, const char *url,
                    esp_http_client_method_t method, const char *body,
                    bool authenticated, CloudCall call, bool installationInit = false);
  LaMarzoccoError classifyFailure() const;
  bool applySignedHeaders(const LaMarzoccoPersistedSettings &settings,
                          char *headers = nullptr, size_t capacity = 0);
  void clearRequestState();
  bool mayActNow(LaMarzoccoError &error, bool observation = false) const;
  bool cloudReachable(LaMarzoccoError &error) const;
  bool networkEligible(LaMarzoccoError &error, bool observation = false) const;  // Both.
  LaMarzoccoStatus statusLocked() const OBBW_REQUIRES(mux_);
  bool liveSubscriptionLocked() const OBBW_REQUIRES(mux_);
  // Settings (`pending` non-zero) or power, as a live subscription pushes them.
  bool pushConfirms(uint8_t pending, const LaMarzoccoRequest &request, uint16_t targetDeciC,
                    LaMarzoccoPowerState power);
  // Which of these commands (preset setting bits, or kPowerCommand) the machine
  // refused after the cloud accepted them.
  uint8_t refusedLocked(uint8_t commands) const OBBW_REQUIRES(mux_);
  // Logs and forgets them.
  struct RefusalQuery {
    uint8_t commands;
    uint8_t refusedBefore;  // The ones already refused once.
  };
  uint8_t takeRefusals(RefusalQuery query);
  bool queueLocked(const LaMarzoccoRequest &request) OBBW_REQUIRES(mux_);
  void qualifyBackflushLocked() OBBW_REQUIRES(mux_);
  bool backflushReadyLocked() const OBBW_REQUIRES(mux_);
  bool backflushAbandonedLocked() const OBBW_REQUIRES(mux_);
  bool cleaningBlocksLocked(const LaMarzoccoRequest &request) const OBBW_REQUIRES(mux_);
  MachinePhysicalStartDisposition physicalStartLocked(
      MachineBackflushPermit *permit) OBBW_REQUIRES(mux_);
  // Anomaly gating runs while the caller holds mux_ (which serializes the
  // latch); reportMuxWaitAnomaly must run after unlock so logging never
  // nests inside mux_, with the holder attribution gathered under the lock.
  static bool muxWaitAnomalyDue(uint32_t waitedUs, uint32_t &lastReportAtMs,
                                uint32_t nowMs);
  static void reportMuxWaitAnomaly(uint32_t waitedUs, const char *holder,
                                   uint32_t holdUs);
  bool ensureIoBuffer();
  bool ensureWorkBuffer();
  void clearSession();
  void releaseIoBuffer(bool responseValid = true);
  void releaseWorkBuffer();
  void publish(const LaMarzoccoStatus &status);
  void deferObservation(const PendingRequest &pending,
                        LaMarzoccoStatus status, LaMarzoccoError reason);
  void fail(LaMarzoccoStatus &status, LaMarzoccoError error);
  void scheduleAutomatic(uint32_t now, bool failed);
  bool temperatureRequestCurrent(const LaMarzoccoRequest &request,
                                 uint32_t machineConfigGeneration) const;
  bool powerRequestCurrent(const LaMarzoccoRequest &request,
                           uint32_t machineConfigGeneration) const;
  bool identityCurrent(uint32_t identityGeneration) const;
  bool observationCurrent(uint32_t identityGeneration) const;
  bool temperatureEligible(LaMarzoccoError &error) const;
  void deferTemperature(const LaMarzoccoRequest &request,
                        LaMarzoccoError error, uint32_t delayMs,
                        bool retryable = true, bool exhausted = false);
  void deferPower(const LaMarzoccoRequest &request,
                  LaMarzoccoError error, uint32_t delayMs,
                  bool retryable = true, bool exhausted = false);
  void dropPowerLocked(const char *reason) OBBW_REQUIRES(mux_);
  mutable TaskMutex mux_;
  LaMarzoccoPersistedSettings config_ OBBW_GUARDED_BY(mux_) = {};
  bool manualPower_ OBBW_GUARDED_BY(mux_) = false;  // see publishManualPower()
  bool doubleFlickPower_ OBBW_GUARDED_BY(mux_) = false;
  LaMarzoccoPersistedSettings candidate_ OBBW_GUARDED_BY(mux_) = {};
  PendingRequest pending_ OBBW_GUARDED_BY(mux_) = {};
  DesiredTemperature desiredTemperature_ OBBW_GUARDED_BY(mux_) = {};
  DesiredPower desiredPower_ OBBW_GUARDED_BY(mux_) = {};
  PowerLog powerLog_ OBBW_GUARDED_BY(mux_) = {};
  LaMarzoccoStatus published_ OBBW_GUARDED_BY(mux_) = {};
  LaMarzoccoCloudCall pendingCloudCall_ = {};  // Cloud worker only.
  static constexpr uint8_t kPowerCommand = 1U << 3;  // Beside the LA_MARZOCCO_SET_* bits.
  // Cloud worker only: the key of the command last accepted, and of each kind.
  uint32_t acceptedCommand_ = 0, commandKeys_[4] = {};
  LaMarzoccoRefusals refusals_ OBBW_GUARDED_BY(mux_) = {};
  LaMarzoccoCloudCall publishedCloudCall_ OBBW_GUARDED_BY(mux_) = {};
  HeapLifecycleTracker tlsHeap_ = {};
  LaMarzoccoDiscoverySnapshot discovery_ = {};
  uint32_t configGeneration_ = 0;
  uint32_t identityGeneration_ = 0;
  uint32_t nextAutomaticRequestId_ = 0x80000000UL;
  la_marzocco_timing::ObservationSchedule observationSchedule_;
  LaMarzoccoPowerStateTracker powerState_;
  LaMarzoccoObservationFence observationFence_;
  MachineBackflushObservations backflush_;
  MachineBackflushSnapshot idleBackflush_;  // Control task only; see backflush().
  uint32_t backflushUnsupervisedAtMs_ OBBW_GUARDED_BY(mux_) = 0;  // see qualifyBackflushLocked()
  // When the cloud first reported a cleaning waiting for the
  // paddle, or the last paddle use since; 0 once it runs or ends. Outlives a
  // lost connection.
  uint32_t cleaningAwaitingAtMs_ OBBW_GUARDED_BY(mux_) = 0;
  // Control task only, like idleBackflush_: backflush()'s slow path stores
  // its last locked snapshot here and the same task reads it on tryLock
  // misses, with count zeroed so no stale edges are re-served.
  MachineBackflushSnapshot lastPollSnapshot_;
  // Control task only, like lastPollSnapshot_: mutations a busy mux_ deferred
  // from post() and finishBackflush(), applied first at the task's next lock.
  LaMarzoccoRequest postedTemperature_ = {}, postedPower_ = {};
  uint32_t postedFinishAttempt_ = 0;  // 0: no release pending
  bool postedTemperaturePresent_ = false, postedPowerPresent_ = false;
  // Micra task only: the boiler readiness the log last reported.
  LaMarzoccoBoilerState loggedCoffee_ = LaMarzoccoBoilerState::UNKNOWN,
                        loggedSteam_ = LaMarzoccoBoilerState::UNKNOWN;
  uint32_t loggedCoffeeReadyAt_ = 0, loggedSteamReadyAt_ = 0;
  char loggedCleaning_[sizeof(LaMarzoccoWebSocketStatus::cleaningLabel)] = {};
  MachineRinse loggedRinse_;
  char loggedBoilers_[96] = {};  // Cloud task only: the last boiler line.
  bool postedPending() const {
    return postedTemperaturePresent_ || postedPowerPresent_ ||
           postedFinishAttempt_ != 0;
  }
  void applyPostedLocked() OBBW_REQUIRES(mux_);
  // Control task only, like idleBackflush_: statusPoll() writes both under
  // mux_ and the same task reads them, so nothing else guards them.
  mutable LaMarzoccoStatus statusCache_ = {};
  mutable uint32_t statusCacheWrittenAtMs_ = 0;
  // statusLocked() advances it on every read (see
  // laMarzoccoWarmingSince()).
  mutable uint32_t warmingSinceUtcSec_ OBBW_GUARDED_BY(mux_) = 0;
  // Mirrors published_.powerState == OFF for the lock-free poll; written
  // under mux_ wherever published_.powerState changes.
  std::atomic<bool> powerOff_{false};
  void mirrorPowerLocked() OBBW_REQUIRES(mux_) {
    powerOff_.store(published_.powerState == LaMarzoccoPowerState::OFF,
                    std::memory_order_release);
  }
  std::atomic<uint32_t> tokenIssuedAtMs_{0};
  std::atomic<bool> tokenAvailable_{false};
  LaMarzoccoObservationStamp snapshotStamp_ OBBW_GUARDED_BY(mux_);  // captured at subscription
  bool snapshotPending_ = false;
  bool rinseWanted_ = false;   // see publishMachineRinse()
  bool rinseReadDue_ = false;  // Cleared by the next read, whatever asked for it.
  mutable uint32_t rinseAskedAtMs_ = 0;  // 0: no check under way.
  bool active_ = false;
  TaskHandle_t task_ = nullptr;
  IoBuffer *io_ = nullptr;
  WorkBuffer *work_ = nullptr;
  WebSocketBuffer *websocket_ = nullptr;
  LaMarzoccoWebSocketStatus websocketStatus_;
  bool websocketUnexpectedReconnect_ OBBW_GUARDED_BY(mux_) = false;  // survives pauses
  uint8_t websocketAuthRecoveries_ = 0;  // Cloud owner; survives workspace parking.
  // laMarzoccoAccountKey of the account the cloud refused (NVS; 0 = none).
  // Read by begin(), then cloud owner. While it names the saved account a
  // sign-in waits for an edit, a refresh, a relist or a new connection.
  uint32_t rejectedAccount_ = 0;
  std::atomic<bool> signInRetryAllowed_{false};
  std::atomic<bool> websocketRetryRequested_{false};
  std::atomic<bool> staConnected_{false};
  std::atomic<bool> apActive_{false};
  std::atomic<bool> shotActive_{false};
  std::atomic<bool> scaleConnecting_{false};
  bool publishedScaleConnected_ = false;  // Network task only: what it last published.
  std::atomic<bool> observationActive_{false};
  std::atomic<bool> temperatureActive_{false};
  std::atomic<bool> powerActive_{false};
  std::atomic<bool> abortRequested_{false};  // Stops the cloud call in progress.
  std::atomic<uint32_t> disconnectGeneration_{0};
  std::atomic<uint32_t> shotGeneration_{0};
  std::atomic<uint32_t> activityGeneration_{0};
  std::atomic<bool> clearSessionRequested_{false};
  bool wasNetworkReady_ = false;
  // Companion route. The cloud task alone moves DIRECT to
  // PENDING, the full frame moves PENDING to COMPANION, and any side returns
  // to DIRECT. Without a link the route stays DIRECT and nothing here runs.
  struct CompanionFeed {
    LaMarzoccoCompanionOutbox outbox;
    LaMarzoccoCompanionRouteStatus status;
    LaMarzoccoObservationStamp stamp;  // Basis set by the last full frame.
    struct Intent { uint32_t command = 0, generation = 0; } intents[8];
    uint32_t losses[4] = {};
    uint32_t routeIntent = 0, epoch = 0, requestedAtMs = 0, pingAtMs = 0;
    uint32_t downSinceMs = 0, tokenRenewAtMs = 0, flapUntilMs = 0;
    uint32_t lastCommand = 0, resultId = 0;
    uint16_t resultHttp = 0;
    uint8_t nextIntent = 0, nextLoss = 0, lossCount = 0;
    bool lmSwitch = false, up = false, resultAccepted = false, flapping = false;
    bool syncHold = false;  // the companion is silent: no ping to miss
    bool release = false;  // the cloud worker frees the direct session once per switch
  } companion_ OBBW_GUARDED_BY(mux_);
  LaMarzoccoBleStatus bleStatus_ OBBW_GUARDED_BY(mux_);  // the cloud task writes it
  LaMarzoccoBleRecord bleRecord_ OBBW_GUARDED_BY(mux_);
  uint32_t bleRecordRetryAtMs_ OBBW_GUARDED_BY(mux_) = 0;
  // Cloud task only: since when the cloud has been steady, and the next time
  // the token may be requested again (0: not requested since the start).
  uint32_t cloudSteadySinceMs_ = 0, bleTokenRetryAtMs_ = 0;
  bool cloudSteady_ = false;
  OpenBrewByWeightLaMarzoccoBle ble_;  // Cloud task only, like the next three.
  uint32_t bleIdentity_ = 0;           // The machine its link was opened for.
  uint32_t bleReleasedAtMs_ = 0;
  // The route and its link, owned by the cloud task.
  LaMarzoccoRoutePolicy routePolicy_;
  BleOrder bleRead_;
  LaMarzoccoObservationStamp bleReadStamp_;
  bool bleReading_ = false, bleOpening_ = false, bleRouteLink_ = false;
  std::atomic<bool> bleScaleCycle_{false};  // The shot or rinse under way has had a scale.
  bool bleSuspended_ = false;  // Closed for a shot, until it is read again or cannot be reached.
  uint8_t bleFailures_ = 0;  // Attempts in a row that did not reach the machine.
  uint32_t bleNextAtMs_ = 0, bleLostAtMs_ = 0, blePausedAtMs_ = 0;
  bool bleUsable_ = false, bleCommands_ = false;
  // One stay on Bluetooth, for the log: a cause is told once an hour.
  struct BleStay {
    uint32_t startedAtMs = 0, countedAtMs = 0, reads = 0, commands = 0;
    uint16_t failures[static_cast<size_t>(LaMarzoccoBleError::COUNT)] = {};
    uint16_t told = 0;       // Causes already logged in this hour, one bit each.
    uint16_t thisHour = 0;
    bool active = false;
  } bleStay_;
  uint32_t bleLinks_ = 0, bleFailed_ = 0, bleCloudUpAttempts_ = 0;  // Since the start.
  // The order under way, with the request it serves.
  bool bleOrdering_ = false;
  BleOrder bleOrder_;
  LaMarzoccoRequest bleRequest_;
  uint32_t bleRequestGeneration_ = 0;
  uint32_t disagreementAtMs_ = 0;
  uint8_t disagreementReads_ = 0;
  bool disagreeing_ = false;  // A cloud just back contradicts Bluetooth.
  bool bleTokenRefused_ = false;  // Until the cloud gives a token again.
  bool bleAddressProven_ = true;  // By the machine's name or by its accepting the token.
  uint32_t bleSearchLogMs_ = 0, bleSearchLoggedAtMs_ = 0;  // Until the next line; 0 when not searching.
  bool bleReleased_ = false;  // The owner left the slot free, for kBleReleaseMs.
  bool bleRecordLoaded_ = false, bleRecordDirty_ = false;
  // Lock-free mirrors: no link means the cloud task skips the route entirely,
  // and command paths read the route without taking mux_.
  std::atomic<bool> companionLink_{false};
  std::atomic<bool> bleReleaseRequested_{false};
  std::atomic<bool> companionRoute_{false};
  // The companion's reads meet the account's pending La Marzocco policy.
  std::atomic<bool> companionPolicy_{false};
  std::atomic<void (*)()> companionNotify_{nullptr};
};

}  // namespace openbrewbyweight
