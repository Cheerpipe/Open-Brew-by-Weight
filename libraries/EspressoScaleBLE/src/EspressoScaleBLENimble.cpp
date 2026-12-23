/*
  Native ESP-IDF NimBLE implementation of the EspressoScaleBLE facade.
*/
#include "EspressoScaleBLE.h"

#include "nimble/NimbleAdvertisement.h"
#include "nimble/NimbleResilience.h"

#if defined(ESPRESSO_SCALE_BLE_HOST_TEST)
#include "nimble_client_platform.h"
#else
#include "OpenBrewByWeightBleAnnotations.h"
#include "OpenBrewByWeightBleLease.h"
#include "OpenBrewByWeightBleRuntime.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "host/ble_gatt.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "host/ble_hs_adv.h"
#include "host/ble_uuid.h"
#include "nimble/ble.h"
#include "os/os_mbuf.h"
#endif

#include <algorithm>
#include <atomic>
#include <new>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// Open Brew by Weight retains scale diagnostics in its bounded WebUI log. Keep
// the bridge weak so this library remains reusable by standalone IDF projects.
// transport marks Bluetooth stack/GAP/GATT lines (ble) apart from scale lines.
extern "C" void openBrewByWeightScaleLog(uint8_t severity, bool transport,
                                         const char *message)
    __attribute__((weak));

namespace {

constexpr char kTag[] = "scale.nimble";

// Set through the facade; read on the task that calls newWeightAvailable().
ScaleDroppedFrameObserver g_droppedFrameObserver = nullptr;
constexpr uint16_t kInvalidHandle = 0xffff;
constexpr size_t kCandidateCount = 8;
void (*g_acquisitionObserver)(bool, uint32_t) = nullptr;
void (*g_frameQueuedObserver)() = nullptr;
void (*g_linkParamsObserver)(uint16_t, uint16_t) = nullptr;
constexpr size_t kServiceCount = 24;
constexpr size_t kEventCount = 12;
constexpr size_t kCriticalEventCount = 6;
constexpr size_t kRxFrameCount = 16;
// Frames of the mode channel: replies and events can arrive back to back.
constexpr size_t kModeFrameCount = 4;
// Frames that are not mode replies logged per connection.
constexpr uint8_t kModeOtherFramesLogged = 40;
constexpr size_t kProtocolCapacity = 12;
constexpr uint32_t kScanCancelTimeoutMs = 1000;
constexpr uint32_t kUnsupportedCooldownMs = 60000;
constexpr uint8_t kFailedConnectCooldownAttempts = 3;
constexpr uint32_t kFailedConnectCooldownMs = 30000;
constexpr uint32_t kConnectCallbackMarginMs = 50;
// Acaia's spacing of the two LMZ requests, and when to repeat them unanswered.
constexpr uint32_t kLmzIdentifyGapMs = 150;
constexpr uint32_t kLmzIdentifyRetryMs = 1000;
constexpr uint16_t kNoScaleTimer = 0xffff;
constexpr uint8_t kScaleLogInfoSeverity = 4;
constexpr uint8_t kScaleLogWarningSeverity = 1;
constexpr bool kBleLog = true;
constexpr bool kScaleLog = false;
// Link parameters requested at connect and imposed on every peer update
// request: interval 15-50 ms (1.25 ms units, inside NimBLE's default range),
// no slave latency, and a 2000 ms supervision timeout (10 ms units). The
// controller treats a weight stream that is a second old as lost and a shot
// already runs on its backup by then; outside a shot a link that survives a
// one-to-two second coexistence stall keeps its cup and tare evidence, which a
// reconnect (new connection generation) would discard. 2000 ms stays below
// NimBLE's 2.56 s default and far above the two-interval spec floor.
constexpr uint16_t kConnIntervalMinUnits = 12;
constexpr uint16_t kConnIntervalMaxUnits = 40;
constexpr uint16_t kConnLatency = 0;
constexpr uint16_t kConnSupervisionTimeoutUnits = 200;

uint16_t clampConnInterval(uint16_t units) {
  return units < kConnIntervalMinUnits   ? kConnIntervalMinUnits
         : units > kConnIntervalMaxUnits ? kConnIntervalMaxUnits
                                         : units;
}

void clampLinkParams(ble_gap_upd_params &params) {
  params.itvl_min = clampConnInterval(params.itvl_min);
  params.itvl_max = clampConnInterval(
      params.itvl_max > params.itvl_min ? params.itvl_max : params.itvl_min);
  params.latency = kConnLatency;
  params.supervision_timeout = kConnSupervisionTimeoutUnits;
}

void scaleLogV(uint8_t severity, bool info, bool transport, const char *format,
               va_list args) {
  if (format == nullptr) {
    return;
  }
  char message[128] = {};
  vsnprintf(message, sizeof(message), format, args);
  if (openBrewByWeightScaleLog != nullptr) {
    openBrewByWeightScaleLog(severity, transport, message);
  } else if (severity == kScaleLogWarningSeverity) {
    ESP_LOGW(kTag, "%s", message);
  } else if (info) {
    ESP_LOGI(kTag, "%s", message);
  } else {
    ESP_LOGD(kTag, "%s", message);
  }
}

void scaleLogDebug(bool transport, const char *format, ...) {
  va_list args;
  va_start(args, format);
  scaleLogV(0, false, transport, format, args);
  va_end(args);
}

void scaleLogInfo(bool transport, const char *format, ...) {
  va_list args;
  va_start(args, format);
  scaleLogV(kScaleLogInfoSeverity, true, transport, format, args);
  va_end(args);
}

void scaleLogWarning(bool transport, const char *format, ...) {
  va_list args;
  va_start(args, format);
  scaleLogV(kScaleLogWarningSeverity, false, transport, format, args);
  va_end(args);
}

void scaleLogError(const char *operation, int32_t status, const char *reason,
                   ScaleBleDisconnectOrigin origin =
                       ScaleBleDisconnectOrigin::Local,
                   bool expected = false) {
  if (status == 0) return;
  (expected ? scaleLogInfo : scaleLogWarning)(kBleLog, "ble error op=%s domain=%s raw=%ld hex=0x%lX code=0x%02lX reason=%s",
                  operation, scaleBleStatusDomain(status, origin),
                  static_cast<long>(status), static_cast<unsigned long>(status),
                  static_cast<unsigned long>(status & 0xff), reason);
}

const char *scaleOpName(ScaleOp op) {
  switch (op) {
    case ScaleOp::Tare: return "tare";
    case ScaleOp::StartTimer: return "start_timer";
    case ScaleOp::StopTimer: return "stop_timer";
    case ScaleOp::ResetTimer: return "reset_timer";
    case ScaleOp::CombinedTareStart: return "tare_start";
    case ScaleOp::Heartbeat: return "heartbeat";
    case ScaleOp::SetVolume: return "set_volume";
    case ScaleOp::PowerOff: return "power_off";
    case ScaleOp::ResetAutoOff: return "reset_auto_off";
  }
  return "unknown";
}

uint32_t nowMs() {
  return static_cast<uint32_t>(esp_timer_get_time() / 1000ULL);
}

uint32_t elapsedMs(uint32_t since) {
  return static_cast<uint32_t>(nowMs() - since);
}

bool addressEqual(const uint8_t left[6], const uint8_t right[6]) {
  return memcmp(left, right, 6) == 0;
}

void formatAddress(const uint8_t address[6], char *output, size_t capacity) {
  if (output == nullptr || capacity < SCALE_MAC_CAPACITY) {
    return;
  }
  snprintf(output, capacity, "%02X:%02X:%02X:%02X:%02X:%02X", address[5],
           address[4], address[3], address[2], address[1], address[0]);
}

int hexNibble(char value) {
  if (value >= '0' && value <= '9') {
    return value - '0';
  }
  if (value >= 'a' && value <= 'f') {
    return value - 'a' + 10;
  }
  if (value >= 'A' && value <= 'F') {
    return value - 'A' + 10;
  }
  return -1;
}

bool parseAddress(const char *text, uint8_t output[6]) {
  if (text == nullptr || strlen(text) != 17) {
    return false;
  }
  uint8_t displayOrder[6] = {};
  for (size_t index = 0; index < 6; ++index) {
    const size_t offset = index * 3;
    const int high = hexNibble(text[offset]);
    const int low = hexNibble(text[offset + 1]);
    if (high < 0 || low < 0 || (index < 5 && text[offset + 2] != ':')) {
      return false;
    }
    displayOrder[index] = static_cast<uint8_t>((high << 4) | low);
  }
  for (size_t index = 0; index < 6; ++index) {
    output[5 - index] = displayOrder[index];
  }
  return true;
}

const char *disconnectReasonName(ScaleDisconnectReason reason) {
  switch (reason) {
    case ScaleDisconnectReason::NONE: return "none";
    case ScaleDisconnectReason::USER_REQUEST: return "user request";
    case ScaleDisconnectReason::SCAN_START_FAILED: return "scan start failed";
    case ScaleDisconnectReason::SCAN_TIMEOUT: return "scan timeout";
    case ScaleDisconnectReason::CONNECT_FAILED: return "connect failed";
    case ScaleDisconnectReason::DISCOVERY_FAILED: return "discovery failed";
    case ScaleDisconnectReason::UNSUPPORTED_SCALE: return "unsupported scale";
    case ScaleDisconnectReason::SUBSCRIBE_FAILED: return "subscribe failed";
    case ScaleDisconnectReason::INITIALIZATION_WRITE_FAILED:
      return "initialization write failed";
    case ScaleDisconnectReason::REMOTE_DISCONNECTED:
      return "remote disconnected";
    case ScaleDisconnectReason::FIRST_PACKET_TIMEOUT:
      return "first packet timeout";
    case ScaleDisconnectReason::PACKET_TIMEOUT: return "packet timeout";
    case ScaleDisconnectReason::INVALID_PACKET_STREAM:
      return "invalid packet stream";
    case ScaleDisconnectReason::COMMAND_WRITE_FAILED:
      return "command write failed";
    case ScaleDisconnectReason::SUPERVISION_TIMEOUT:
      return "supervision timeout";
    case ScaleDisconnectReason::CONNECTION_FAILED_TO_ESTABLISH:
      return "connection failed to be established";
    case ScaleDisconnectReason::RX_QUEUE_OVERFLOW:
      return "RX queue overflow";
    case ScaleDisconnectReason::EVENT_QUEUE_OVERFLOW:
      return "event queue overflow";
    case ScaleDisconnectReason::HOST_RESET: return "host reset";
    case ScaleDisconnectReason::OPERATION_TIMEOUT:
      return "operation timeout";
    case ScaleDisconnectReason::MBUF_ALLOCATION_FAILED:
      return "mbuf allocation failed";
  }
  return "unknown";
}

ScaleDisconnectReason mapRawDisconnectReason(int status) {
  if (status == 0x08 || status == BLE_HS_HCI_ERR(0x08)) {
    return ScaleDisconnectReason::SUPERVISION_TIMEOUT;
  }
  if (status == 0x3e || status == BLE_HS_HCI_ERR(0x3e)) {
    return ScaleDisconnectReason::CONNECTION_FAILED_TO_ESTABLISH;
  }
  return ScaleDisconnectReason::REMOTE_DISCONNECTED;
}

// NimBLE owns the timing of its callbacks, so clearing a bare singleton
// pointer is not enough to make destruction safe: a callback may already have
// copied the pointer. This registry lives for the lifetime of the firmware.
// A callback takes a lease before touching the client; destruction first
// prevents new leases and then waits for every existing lease to drain.
struct CallbackRegistry {
  portMUX_TYPE mux;
  void *owner;
  uint32_t activeCallbacks;
  uint32_t nextOperationId;
  bool accepting;
};

// Constant initialization is required because the facade itself is a global
// object in another translation unit.
CallbackRegistry callbackRegistry = {
    portMUX_INITIALIZER_UNLOCKED, nullptr, 0, 0, false};

bool registerCallbackOwner(void *owner) {
  portENTER_CRITICAL(&callbackRegistry.mux);
  const bool available = callbackRegistry.owner == nullptr &&
                         callbackRegistry.activeCallbacks == 0;
  if (available) {
    callbackRegistry.owner = owner;
    callbackRegistry.accepting = true;
  }
  portEXIT_CRITICAL(&callbackRegistry.mux);
  return available;
}

bool quiesceCallbackOwner(void *owner) {
  portENTER_CRITICAL(&callbackRegistry.mux);
  const bool registered = callbackRegistry.owner == owner;
  if (registered) {
    callbackRegistry.accepting = false;
  }
  portEXIT_CRITICAL(&callbackRegistry.mux);
  if (!registered) {
    return false;
  }

  // Callbacks execute on the NimBLE host task, not in an ISR. Yielding here
  // lets an in-flight callback finish without imposing a teardown timeout
  // that could reintroduce a use-after-free.
  while (true) {
    portENTER_CRITICAL(&callbackRegistry.mux);
    const bool quiescent = callbackRegistry.activeCallbacks == 0;
    portEXIT_CRITICAL(&callbackRegistry.mux);
    if (quiescent) {
      return true;
    }
    vTaskDelay(1);
  }
}

void releaseCallbackOwner(void *owner) {
  portENTER_CRITICAL(&callbackRegistry.mux);
  if (callbackRegistry.owner == owner &&
      callbackRegistry.activeCallbacks == 0) {
    callbackRegistry.owner = nullptr;
  }
  portEXIT_CRITICAL(&callbackRegistry.mux);
}

class CallbackLease {
 public:
  CallbackLease() {
    portENTER_CRITICAL(&callbackRegistry.mux);
    if (callbackRegistry.accepting && callbackRegistry.owner != nullptr) {
      owner_ = callbackRegistry.owner;
      ++callbackRegistry.activeCallbacks;
    }
    portEXIT_CRITICAL(&callbackRegistry.mux);
  }

  ~CallbackLease() {
    if (owner_ == nullptr) {
      return;
    }
    portENTER_CRITICAL(&callbackRegistry.mux);
    --callbackRegistry.activeCallbacks;
    portEXIT_CRITICAL(&callbackRegistry.mux);
  }

  void *owner() const { return owner_; }

  CallbackLease(const CallbackLease &) = delete;
  CallbackLease &operator=(const CallbackLease &) = delete;

 private:
  void *owner_ = nullptr;
};

uint32_t nextCallbackOperationId() {
  portENTER_CRITICAL(&callbackRegistry.mux);
  ++callbackRegistry.nextOperationId;
  if (callbackRegistry.nextOperationId == 0) {
    callbackRegistry.nextOperationId = 1;
  }
  const uint32_t operationId = callbackRegistry.nextOperationId;
  portEXIT_CRITICAL(&callbackRegistry.mux);
  return operationId;
}

enum class CallbackDomain : uint8_t { Scan, Link, Gatt };
enum class CallbackContextState : uint8_t { Free, Armed };

// NimBLE hands a procedure's cb_arg back to every callback of that procedure.
// The arg is one of these contexts, which carries the operation id the
// callbacks are checked against. A context stays Armed from its start call
// until NimBLE ends the procedure (terminal callback or successful
// ble_gap_disc_cancel), so a context NimBLE may still call back with never
// serves another operation. Like callbackRegistry, the pool outlives the
// client; every field is guarded by callbackRegistry.mux.
struct CallbackContext {
  uint32_t operationId;
  uint32_t releaseOrder;
  CallbackDomain domain;
  CallbackContextState state;
};

// Pool sizes: the most procedures NimBLE (ESP-IDF 6.1 host) can hold at once
// in each domain, plus headroom so LRU keeps a just-released context out of
// use for a while and a context stranded by the host does not stop the client.
// - Scan 1+2: one discovery at a time (ble_gap_disc refuses a second). A DISC
//   report dispatched before a successful cancel can still arrive afterwards;
//   with LRU it meets a released context, not the next scan's.
// - Link 2+2: one master connect attempt plus the one established link
//   (CONFIG_BT_NIMBLE_MAX_CONNECTIONS=1). With CONN_REATTEMPT the host
//   reconnects a 0x3E drop on the same context and strands it if that
//   internal ble_gap_connect fails.
// - Gatt 3+2: the worker runs one procedure at a time, but starts the next
//   while the previous terminal callback is still returning, and may leave
//   one of the scale's mode in flight. A request racing a disconnect ends
//   only at NimBLE's 30 s GATT timeout.
constexpr size_t kScanCallbackContexts = 3;
constexpr size_t kLinkCallbackContexts = 4;
constexpr size_t kGattCallbackContexts = 5;
constexpr size_t kCallbackContextCount =
    kScanCallbackContexts + kLinkCallbackContexts + kGattCallbackContexts;

struct CallbackContextPool {
  CallbackContext contexts[kCallbackContextCount];
  uint32_t releaseSequence;
  uint32_t exhausted;
  uint32_t violations;
};

CallbackContextPool callbackContexts = {};

// Each domain owns a fixed slice of the pool: scan, then link, then GATT.
size_t callbackContextFirst(CallbackDomain domain) {
  return domain == CallbackDomain::Scan ? 0
         : domain == CallbackDomain::Link ? kScanCallbackContexts
                                          : kScanCallbackContexts + kLinkCallbackContexts;
}

size_t callbackContextSlice(CallbackDomain domain) {
  return domain == CallbackDomain::Scan ? kScanCallbackContexts
         : domain == CallbackDomain::Link ? kLinkCallbackContexts
                                          : kGattCallbackContexts;
}

const char *callbackDomainName(CallbackDomain domain) {
  return domain == CallbackDomain::Scan ? "scan"
         : domain == CallbackDomain::Link ? "link" : "gatt";
}

uint8_t armedCallbackContextsLocked(CallbackDomain domain) {
  uint8_t armed = 0;
  const size_t first = callbackContextFirst(domain);
  for (size_t index = first; index < first + callbackContextSlice(domain); ++index) {
    if (callbackContexts.contexts[index].state == CallbackContextState::Armed) ++armed;
  }
  return armed;
}

// Hands out the Free context of the domain released longest ago, or nullptr
// (counted) when every context of the domain is still Armed.
CallbackContext *armCallbackContext(CallbackDomain domain, uint32_t operationId) {
  CallbackContext *chosen = nullptr;
  portENTER_CRITICAL(&callbackRegistry.mux);
  const size_t first = callbackContextFirst(domain);
  for (size_t index = first; index < first + callbackContextSlice(domain); ++index) {
    CallbackContext &context = callbackContexts.contexts[index];
    if (context.state == CallbackContextState::Free &&
        (chosen == nullptr ||
         callbackContexts.releaseSequence - context.releaseOrder >
             callbackContexts.releaseSequence - chosen->releaseOrder)) {
      chosen = &context;
    }
  }
  if (chosen != nullptr) {
    chosen->operationId = operationId;
    chosen->domain = domain;
    chosen->state = CallbackContextState::Armed;
  } else {
    ++callbackContexts.exhausted;
  }
  portEXIT_CRITICAL(&callbackRegistry.mux);
  return chosen;
}

// Frees a context once NimBLE has ended its procedure. Only the operation the
// context was armed for may free it; anything else is a contract violation.
void releaseCallbackContext(CallbackContext *context, uint32_t operationId) {
  portENTER_CRITICAL(&callbackRegistry.mux);
  if (context->state == CallbackContextState::Armed &&
      context->operationId == operationId) {
    context->state = CallbackContextState::Free;
    context->releaseOrder = ++callbackContexts.releaseSequence;
  } else {
    ++callbackContexts.violations;
  }
  portEXIT_CRITICAL(&callbackRegistry.mux);
}

// Resolves a callback's arg to its Armed context and operation id. An arg
// that is not one of the contexts, a Free context (including a DISC report
// dispatched before a successful cancel) or another domain's context is
// counted and must be ignored without touching the context.
CallbackContext *armedCallbackContext(void *arg, bool gap, uint32_t &operationId) {
  CallbackContext *armed = nullptr;
  portENTER_CRITICAL(&callbackRegistry.mux);
  for (CallbackContext &context : callbackContexts.contexts) {
    if (&context == arg && context.state == CallbackContextState::Armed &&
        (context.domain == CallbackDomain::Gatt) != gap) {
      armed = &context;
      operationId = context.operationId;
    }
  }
  if (armed == nullptr) ++callbackContexts.violations;
  portEXIT_CRITICAL(&callbackRegistry.mux);
  return armed;
}

class NimbleScaleClient {
  friend struct NimbleScaleClientTest;
  friend struct NimbleCallSequenceTest;
  friend struct NimbleRadioTurnTest;
 public:
  explicit NimbleScaleClient(bool debug) : debug_(debug) {
    writeSignal_ = xSemaphoreCreateBinaryStatic(&writeSignalStorage_);
    callbackOwner_ = registerCallbackOwner(this);
  }

  ~NimbleScaleClient() {
    // Unpublish before cancellation. Cancellation and termination may cause
    // more host events, which must be discarded rather than enter an object
    // whose teardown has started.
    if (callbackOwner_) {
      (void)quiesceCallbackOwner(this);
      finishLink(true, ScaleDisconnectReason::USER_REQUEST, 0);
      releaseCallbackOwner(this);
      callbackOwner_ = false;
    } else {
      finishLink(true, ScaleDisconnectReason::USER_REQUEST, 0);
    }
    releaseTurn();  // No callback of an attempt still ending reaches here now.
    vSemaphoreDelete(writeSignal_);
  }

  bool startScan(const char *mac, bool forceRestart, uint16_t interval,
                 uint16_t window, bool addressScan) {
    service();
    if (communicationSilenced() || linkCleanupPending()) {
      lastRawStatus_ = BLE_HS_EBUSY;
      return false;
    }
    if (!callbackOwner_) {
      lastReason_ = ScaleDisconnectReason::SCAN_START_FAILED;
      lastRawStatus_ = BLE_HS_EBUSY;
      scaleLogError("scan", lastRawStatus_, "callback owner unavailable");
      return false;
    }
    if (scaleProtocolCount() > kProtocolCapacity) {
      lastReason_ = ScaleDisconnectReason::UNSUPPORTED_SCALE;
      lastRawStatus_ = BLE_HS_EINVAL;
      scaleLogError("scan", lastRawStatus_, "protocol capacity exceeded");
      return false;
    }
    if (!openBrewByWeightBleRuntimeReady()) {
      lastReason_ = ScaleDisconnectReason::SCAN_START_FAILED;
      lastRawStatus_ = BLE_HS_ENOTSYNCED;
      scaleLogError("scan", lastRawStatus_, "NimBLE not ready");
      return false;
    }
    if (window == 0 || window > interval) {
      interval = BLE_SCAN_BALANCED_INTERVAL;
      window = BLE_SCAN_BALANCED_WINDOW;
    }

    uint8_t parsedFilter[6] = {};
    const bool filtered = mac != nullptr && mac[0] != '\0';
    if (filtered && !parseAddress(mac, parsedFilter)) {
      lastReason_ = ScaleDisconnectReason::SCAN_START_FAILED;
      lastRawStatus_ = BLE_HS_EINVAL;
      scaleLogError("scan", lastRawStatus_, "invalid address filter");
      return false;
    }
    const bool useAddressScan = filtered && addressScan;
    const bool sameTarget =
        scanAddressFilter_ == useAddressScan && filterPresent_ == filtered &&
        (!filtered || addressEqual(filterAddress_, parsedFilter));
    const bool sameScan = scanInterval_ == interval && scanWindow_ == window;
    if ((state_ == State::Scanning || state_ == State::Backoff) &&
        sameTarget && ((!forceRestart && sameScan) || state_ == State::Backoff)) {
      return true;
    }
    if (state_ == State::Backoff && !sameTarget) {
      backoff_.reset();
    }

    if (state_ != State::Idle) {
      finishLink(true, ScaleDisconnectReason::NONE, 0);
    }
    scanInterval_ = interval;
    scanWindow_ = window;
    portENTER_CRITICAL(&mux_);
    filterPresent_ = filtered;
    if (filtered) {
      memcpy(filterAddress_, parsedFilter, sizeof(filterAddress_));
    } else {
      memset(filterAddress_, 0, sizeof(filterAddress_));
    }
    portEXIT_CRITICAL(&mux_);
    scanAddressFilter_ = useAddressScan;
    if (backoff_.active(nowMs())) {
      enterState(State::Backoff, backoff_.remainingMs(nowMs()));
      return true;
    }
    return beginConfiguredScan(forceRestart);
  }

  bool poll() {
    service();
    return state_ == State::Ready && !communicationSilenced();
  }

  bool isScanning() const {
    return !communicationSilenced() &&
           (state_ == State::Scanning || state_ == State::Backoff);
  }

  bool isConnecting() const {
    return !communicationSilenced() &&
           (state_ == State::CancelPending || state_ == State::Settling ||
            state_ == State::Connecting ||
            state_ == State::DiscoveringServices ||
            state_ == State::DiscoveringCharacteristics ||
            state_ == State::DiscoveringDescriptors ||
            state_ == State::ExchangingMtu ||
            state_ == State::Subscribing || state_ == State::Initializing);
  }

  void disconnect() { finishLink(true, ScaleDisconnectReason::USER_REQUEST, 0); }

  bool isConnected() {
    service();
    return state_ == State::Ready;
  }

  bool isLinkUp() const { return state_ == State::Ready; }

  bool communicationSilenced() const {
    return communicationSilenceRemainingMs() != 0;
  }

  uint32_t communicationSilenceRemainingMs() const {
    portENTER_CRITICAL(&mux_);
    const uint32_t elapsed = radioSilenceArmed_
                                 ? static_cast<uint32_t>(nowMs() -
                                                         radioSilenceStartedAtMs_)
                                 : SCALE_DISCONNECT_SILENCE_MS;
    const uint32_t remaining =
        radioSilenceArmed_ && elapsed < SCALE_DISCONNECT_SILENCE_MS
            ? SCALE_DISCONNECT_SILENCE_MS - elapsed
            : 0;
    portEXIT_CRITICAL(&mux_);
    return remaining;
  }

  bool newWeightAvailable() {
    service();
    if (communicationSilenced() || state_ != State::Ready ||
        protocol_ == nullptr || closedCommandGeneration_ == generation_) {
      return false;
    }
    if (modeChannel_ != ModeChannel::Closed) drainModeFrames();
    Frame frame = {};
    for (size_t drained = 0; drained < kRxFrameCount && nextFrame(frame);
         ++drained) {
      if (modeChannel_ != ModeChannel::Closed &&
          takeModeReply(frame.data, frame.length, frame.receivedAtMs, "read")) {
        continue;
      }
      const uint32_t limit = hasValidPacket_ ? maxPacketPeriodMs() : FIRST_PACKET_TIMEOUT_MS;
      const uint32_t anchor = hasValidPacket_ ? lastPacket_ : connectedAt_;
      if (elapsedMs(frame.receivedAtMs) >= limit ||
          static_cast<int32_t>(frame.receivedAtMs - anchor) >= static_cast<int32_t>(limit)) {
        notifyDroppedFrame(frame, ScaleFrameDropReason::Stale);
        continue; // Queued stale/late data cannot revive an expired stream.
      }
      if (!supportedPacketLength(frame.length)) {
        notifyDroppedFrame(frame, ScaleFrameDropReason::UnsupportedLength);
        rejectPacket();
        continue;
      }
      float weight = 0.0f;
      uint32_t timerMs = 0;
      const bool hasWeight = protocol_->parseWeight != nullptr &&
                             protocol_->parseWeight(frame.data, frame.length,
                                                    &weight);
      // A timer carried inside the weight frame was validated by parseWeight;
      // standalone timer frames still validate themselves.
      const bool hasTimer = protocol_->parseTimer != nullptr &&
                            (hasWeight ||
                             !features().has(ScaleFeatureTimerInWeightFrame)) &&
                            protocol_->parseTimer(frame.data, frame.length,
                                                  &timerMs);
      // Like a timer, a battery-only frame keeps the link but not a silent
      // weight stream alive.
      uint8_t batteryPct = 0;
      const bool hasBattery = protocol_->parseBattery != nullptr &&
                              features().has(ScaleFeatureBatteryLevel) &&
                              protocol_->parseBattery(frame.data, frame.length,
                                                      hasWeight, &batteryPct);
      if (!hasWeight && !hasTimer && !hasBattery) {
        if (protocol_->ignorableFrame != nullptr &&
            protocol_->ignorableFrame(frame.data, frame.length)) {
          continue; // Documented, unconsumed frame: valid traffic.
        }
        notifyDroppedFrame(frame, ScaleFrameDropReason::Undecodable);
        rejectPacket();
        continue;
      }
      if (hasValidPacket_) {
        packetPeriod_ = frame.receivedAtMs - lastPacket_;
      }
      lastPacket_ = frame.receivedAtMs;
      hasValidPacket_ = true;
      consecutiveRejectedPackets_ = 0;
      if (hasTimer) {
        currentTimerMs_ = timerMs;
        lastTimerPacket_ = frame.receivedAtMs;
        hasTimer_ = true;
      }
      if (hasBattery) battery_ = {true, batteryPct, frame.receivedAtMs};
      if (hasWeight) {
        lastWeightPacket_ = frame.receivedAtMs;
        hasWeightPacket_ = true;
        backoff_.reset();
        failedConnects_ = 0;
        portENTER_CRITICAL(&mux_);
        if (!timing_.has(ScaleBleTimingFirstWeight)) {
          timing_.firstWeightMs = frame.receivedAtMs;
          timing_.recordedFlags |= ScaleBleTimingFirstWeight;
          if (timing_.has(ScaleBleTimingFirstCompatibleAdvertisement)) {
            lastAdvertisementToFirstWeightMs_ =
                timing_.firstWeightMs - timing_.firstCompatibleAdvertisementMs;
          }
          if (timing_.has(ScaleBleTimingReady)) {
            // The first packet can be stamped just before the link turns ready.
            lastReadyToFirstWeightMs_ = std::max<int32_t>(
                0, static_cast<int32_t>(timing_.firstWeightMs - timing_.readyMs));
          }
        }
        portEXIT_CRITICAL(&mux_);
        portENTER_CRITICAL(&advertMux_);
        negativeCache_.erase(peerKey(selectedAddress_));
        portEXIT_CRITICAL(&advertMux_);
        float flowRateGps = 0.0f;
        const bool hasFlowRate = protocol_->parseFlowRate != nullptr &&
                                 features().has(ScaleFeatureFlowRate) &&
                                 protocol_->parseFlowRate(frame.data, frame.length,
                                                          &flowRateGps);
        currentWeightSample_ = {weight, frame.receivedAtMs, frame.captureSequence,
                                hasFlowRate, flowRateGps};
        return true;
      }
    }
    // No shape noted yet: the scale has sent nothing at all.
    if (lmz() && frameShapes_[0] == 0 && elapsedMs(identifiedAt_) >= kLmzIdentifyRetryMs) {
      identifyAgain();
    }
    // Timer-only frames keep a link alive but not a weight stream that went
    // silent after its first weight: that silence also times out.
    if (state_ == State::Ready &&
        ((hasWeightPacket_ && elapsedMs(lastWeightPacket_) >= maxPacketPeriodMs()) ||
         elapsedMs(hasValidPacket_ ? lastPacket_ : connectedAt_) >=
             (hasValidPacket_ ? maxPacketPeriodMs() : FIRST_PACKET_TIMEOUT_MS))) {
      finishLink(true, hasValidPacket_ ? ScaleDisconnectReason::PACKET_TIMEOUT
                                      : ScaleDisconnectReason::FIRST_PACKET_TIMEOUT,
                 BLE_HS_ETIMEOUT);
    }
    return false;
  }

  ScaleCommandResult writeOp(ScaleOp op, uint8_t arg = 0,
                            const ScaleCommandAdmission *admission = nullptr) {
    if (!isConnected()) {
      return ScaleCommandResult::NotConnected;
    }
    if (protocol_ == nullptr || protocol_->encodeCommand == nullptr) {
      return ScaleCommandResult::Unsupported;
    }
    if (protocol_ == &kScaleProtocolGenericFf11 &&
        model() != ScaleModel::Unknown) {
      const ScaleFeatureSet available = features();
      if (op == ScaleOp::PowerOff && !available.has(ScaleFeaturePowerOff)) {
        return ScaleCommandResult::Unsupported;
      }
      if (op == ScaleOp::SetVolume &&
          (arg < available.volumeMin || arg > available.volumeMax)) {
        return ScaleCommandResult::InvalidArgument;
      }
    }
    const bool countedTimer = lmz() && timerOp(op);
    if (countedTimer) arg = timerCommands_;  // writeCommand() counts it once sent.
    uint8_t command[SCALE_MAX_COMMAND_LENGTH] = {};
    int length = 0;
    if (!protocol_->encodeCommand(op, arg, command, &length) || length <= 0 ||
        length > SCALE_MAX_COMMAND_LENGTH) {
      return ScaleCommandResult::Unsupported;
    }
    if (closedCommandGeneration_ == generation_) {
      return ScaleCommandResult::NotConnected;
    }
    if (op == ScaleOp::PowerOff) {
      portENTER_CRITICAL(&mux_);
      closedCommandGeneration_ = generation_;
      portEXIT_CRITICAL(&mux_);
    }
    if (countedTimer && op == ScaleOp::StopTimer) {
      // Shows from an exported log whether the scale obeyed the timer start.
      scaleLogInfo(kScaleLog, "lmz timer at stop ms=%lu age_ms=%lu",
                   static_cast<unsigned long>(timerMs()),
                   static_cast<unsigned long>(timerAgeMs()));
    } else if (acaia() && op == ScaleOp::StopTimer) {
      // The scale's own timer since the start (none if no frame carried it),
      // and the frames the parser ever rejected, to compare between shots.
      char ms[12] = "none";
      if (scaleTimerTenths_ != kNoScaleTimer) snprintf(ms, sizeof(ms), "%lu", scaleTimerTenths_ * 100UL);
      scaleLogInfo(kScaleLog, "%s timer at stop ms=%s rejected_total=%lu", protocol_->id, ms,
                   static_cast<unsigned long>(rejectedPackets()));
    } else if (acaia() && op == ScaleOp::StartTimer) {
      scaleTimerTenths_ = kNoScaleTimer;
    }
    commandStartedAt_ = nowMs();
    if (op == ScaleOp::Heartbeat) lastHeartbeat_ = commandStartedAt_;
    activeCommand_ = static_cast<uint8_t>(op);
    const ScaleCommandResult result =
        writeCommand(command, static_cast<uint16_t>(length), admission);
    activeCommand_ = 0xff;
    return result;
  }

  ScaleFeatureSet features() const {
    return state_ == State::Ready && protocol_ != nullptr
               ? scaleFeaturesForModel(protocol_, model())
               : scaleFeatureSetNone();
  }

  ScaleModel model() const {
    return state_ == State::Ready && identityPresent_ &&
                   protocol_ == &kScaleProtocolGenericFf11
               ? scaleModelForAdvertisement(name_) : ScaleModel::Unknown;
  }

  const ScaleCatalog *catalog() const {
    const ScaleModelSupport *const support = modelSupport();
    return support != nullptr ? &support->catalog : nullptr;
  }

  ScaleModeReport modeReport() const {
    return state_ == State::Ready ? modeReport_ : ScaleModeReport{};
  }

  ScaleCommandResult requestMode() {
    if (!isConnected()) return ScaleCommandResult::NotConnected;
    const ScaleModelSupport *const support = modelSupport();
    if (support == nullptr) return ScaleCommandResult::Unsupported;
    const bool firmware = modeReport_.firmwareVersion == 0 && !scaleFirmwareAsked_;
    const ScaleModeControl &control = support->modeControl;
    const ScaleCommandResult result =
        sendModeFrame(control, firmware ? control.firmwareRequest : control.modeRequest, nullptr);
    if (result != ScaleCommandResult::Ok) return result;
    scaleFirmwareAsked_ = firmware;
    return firmware ? ScaleCommandResult::Deferred : result;
  }

  ScaleCommandResult selectMode(uint8_t mode, const ScaleCommandAdmission *admission) {
    if (!isConnected()) return ScaleCommandResult::NotConnected;
    const ScaleModelSupport *const support = modelSupport();
    if (support == nullptr) return ScaleCommandResult::Unsupported;
    if (mode >= support->catalog.modeCount) return ScaleCommandResult::InvalidArgument;
    uint8_t command[SCALE_MAX_COMMAND_LENGTH] = {};
    int length = 0;
    if (!support->modeControl.encodeSelect(mode, modeReport_.firmwareVersion, command, &length)) {
      return ScaleCommandResult::Unsupported;
    }
    return sendModeFrame(support->modeControl, {command, length, "set_mode"}, admission);
  }

  bool heartbeatRequired() const {
    if (communicationSilenced() || closedCommandGeneration_ == generation_ ||
        !features().has(ScaleFeatureHeartbeat)) {
      return false;
    }
    const uint16_t period = protocol_->features.heartbeatPeriodMs != 0
                                ? protocol_->features.heartbeatPeriodMs
                                : HEARTBEAT_PERIOD_MS;
    return elapsedMs(lastHeartbeat_) >= period;
  }

  bool hasTimer() const { return state_ == State::Ready && hasTimer_; }
  ScaleBatteryReading battery() const {
    return state_ == State::Ready ? battery_ : ScaleBatteryReading{};
  }
  uint32_t timerMs() const { return hasTimer_ ? currentTimerMs_ : 0; }

  uint32_t timerAgeMs() const {
    return hasTimer_ ? elapsedMs(lastTimerPacket_) : 0xffffffffUL;
  }

  const char *protocolName() const {
    return state_ == State::Ready && protocol_ != nullptr ? protocol_->id
                                                          : "none";
  }

  ScaleStockTones stockTones() const {
    return state_ == State::Ready && protocol_ != nullptr ? protocol_->stockTones
                                                          : ScaleStockTones{};
  }

  const char *address() const { return identityPresent_ ? address_ : ""; }
  const char *name() const { return identityPresent_ ? name_ : ""; }
  bool directedScan() const {
    return (state_ == State::Scanning || state_ == State::Backoff) &&
           filterPresent_;
  }

  bool takeSeenAdvertisement(char *macOut, size_t macCapacity, char *nameOut,
                             size_t nameCapacity) {
    uint8_t address[6] = {};
    char name[sizeof(seenName_)] = {};
    portENTER_CRITICAL(&mux_);
    const bool pending = seenPending_;
    if (pending) {
      memcpy(address, seenAddress_, sizeof(address));
      memcpy(name, seenName_, sizeof(name));
      seenPending_ = false;
    }
    portEXIT_CRITICAL(&mux_);
    // The mailbox copy above is the consumption point. A later callback can
    // publish the next identity while this task formats its private copy.
    if (pending && macOut != nullptr && macCapacity != 0) {
      char formatted[SCALE_MAC_CAPACITY] = {};
      formatAddress(address, formatted, sizeof(formatted));
      strncpy(macOut, formatted, macCapacity - 1);
      macOut[macCapacity - 1] = '\0';
    }
    if (pending && nameOut != nullptr && nameCapacity != 0) {
      strncpy(nameOut, name, nameCapacity - 1);
      nameOut[nameCapacity - 1] = '\0';
    }
    return pending;
  }

  ScaleDisconnectReason lastReason() const { return lastReason_; }
  int32_t lastRawStatus() const { return lastRawStatus_; }
  ScaleBleDiagnostics diagnostics() const {
    portENTER_CRITICAL(&mux_);
    const ScaleBleDiagnostics snapshot = diagnostics_;
    portEXIT_CRITICAL(&mux_);
    return snapshot;
  }
  uint8_t connectAttempts() const { return connectAttempts_; }
  uint8_t stateId() const { return static_cast<uint8_t>(state_); }
  uint32_t rejectedPackets() const {
    portENTER_CRITICAL(&mux_);
    const uint32_t result = rejectedPackets_;
    portEXIT_CRITICAL(&mux_);
    return result;
  }
  uint32_t timerSpacingRemainingMs() const {
    return lmz() && state_ == State::Ready ? commandSpacingMs(true) : 0;
  }
  uint32_t reconnects() const { return reconnects_; }
  ScaleWeightSample weightSample() const { return currentWeightSample_; }
  uint32_t notificationSequence() const {
    portENTER_CRITICAL(&mux_);
    const uint32_t sequence = notificationSequence_;
    portEXIT_CRITICAL(&mux_);
    return sequence;
  }

  int rssi() {
    if (communicationSilenced() || state_ != State::Ready ||
        connectionHandle_ == kInvalidHandle) {
      return SCALE_LINK_RSSI_UNAVAILABLE;
    }
    int8_t value = 0;
    const int status = submitRadioProcedure(false, [&] {
      return ble_gap_conn_rssi(connectionHandle_, &value);
    });
    if (status != 0) scaleLogError("rssi", status, "read failed");
    return status == 0 ? static_cast<int>(value) : SCALE_LINK_RSSI_UNAVAILABLE;
  }

  // Worker-task report of the live link parameters after CONNECT and every
  // CONN_UPDATE; a link that is already gone has nothing to report.
  void logLinkParams() {
    ble_gap_conn_desc desc = {};
    if (connectionHandle_ == kInvalidHandle ||
        ble_gap_conn_find(connectionHandle_, &desc) != 0) {
      return;
    }
    portENTER_CRITICAL(&mux_);
    const uint16_t peerUnits = peerIntervalUnits_;
    peerIntervalUnits_ = 0;
    portEXIT_CRITICAL(&mux_);
    const unsigned intervalHundredths = desc.conn_itvl * 125U;
    // peer_itvl_ms names a request the clamp overrode: a scale that wants a
    // longer interval shows up here in the field log.
    scaleLogInfo(kBleLog, "link params itvl_ms=%u.%02u latency=%u timeout_ms=%u peer_itvl_ms=%u",
                 intervalHundredths / 100U, intervalHundredths % 100U,
                 static_cast<unsigned>(desc.conn_latency),
                 static_cast<unsigned>(desc.supervision_timeout) * 10U,
                 static_cast<unsigned>(peerUnits) * 125U / 100U);
    if (g_linkParamsObserver != nullptr) g_linkParamsObserver(desc.conn_itvl, peerUnits);
  }


  ScaleBleBackendHealth health() const {
    ScaleBleBackendHealth result = {};
    portENTER_CRITICAL(&mux_);
    result.generation = generation_;
    result.operationId = operationId_;
    result.stateAgeMs = elapsedMs(stateEnteredAtMs_);
    result.advertisementsSeen = advertisementsSeen_;
    result.compatibleAdvertisements = compatibleAdvertisements_;
    result.discardedAdvertisements = discardedAdvertisements_;
    result.malformedAdvertisements = malformedAdvertisements_;
    result.scanResponses = scanResponses_;
    result.negativeCacheHits = negativeCacheHits_;
    result.negativeCacheInsertions = negativeCacheInsertions_;
    result.scanStarts = scanStarts_;
    result.scanCancels = scanCancels_;
    result.scanRestarts = scanRestarts_;
    result.connectAttempts = connectAttemptsTotal_;
    result.connectionFailures = connectionFailures_;
    result.discoveryFailures = discoveryFailures_;
    result.subscriptionFailures = subscriptionFailures_;
    result.writeFailures = writeFailures_;
    result.staleCallbacks = staleCallbacks_;
    result.criticalEventDrops = criticalEvents_.drops();
    result.controlEventDrops = controlEvents_.drops();
    result.rxDrops = rxDrops_;
    result.mbufFailures = mbufFailures_;
    result.cleanupCount = cleanupCount_;
    result.duplicateCleanups = duplicateCleanups_;
    result.teardownFailures = teardownFailures_;
    result.backoffCount = backoffCount_;
    result.lastAdvertisementToConnectMs = lastAdvertisementToConnectMs_;
    result.lastAdvertisementToReadyMs = lastAdvertisementToReadyMs_;
    result.lastAdvertisementToFirstWeightMs =
        lastAdvertisementToFirstWeightMs_;
    result.lastReadyToFirstWeightMs = lastReadyToFirstWeightMs_;
    result.criticalEventHighWater =
        static_cast<uint16_t>(criticalEvents_.highWater());
    result.controlEventHighWater =
        static_cast<uint16_t>(controlEvents_.highWater());
    result.rxHighWater = rxHighWater_;
    result.state = static_cast<uint8_t>(state_);
    result.backoffFailures = backoff_.failureCount();
    portEXIT_CRITICAL(&mux_);
    portENTER_CRITICAL(&callbackRegistry.mux);
    result.callbackContextExhausted = callbackContexts.exhausted;
    result.callbackContextViolations = callbackContexts.violations;
    result.scanContextsArmed = armedCallbackContextsLocked(CallbackDomain::Scan);
    result.linkContextsArmed = armedCallbackContextsLocked(CallbackDomain::Link);
    result.gattContextsArmed = armedCallbackContextsLocked(CallbackDomain::Gatt);
    portEXIT_CRITICAL(&callbackRegistry.mux);
    portENTER_CRITICAL(&advertMux_);
    result.negativeCacheEntries = static_cast<uint8_t>(
        negativeCache_.activeCount(nowMs()));
    portEXIT_CRITICAL(&advertMux_);
    return result;
  }

 private:
  enum class State : uint8_t {
    Idle,
    Scanning,
    CancelPending,
    Settling,
    Connecting,
    DiscoveringServices,
    DiscoveringCharacteristics,
    DiscoveringDescriptors,
    Subscribing,
    Initializing,
    Ready,
    Backoff,
    ExchangingMtu  // Last: the recorded call sequence names states by number.
  };

  enum class EventType : uint8_t {
    Candidate,
    ScanComplete,
    ConnectComplete,
    Disconnected,
    ServicesComplete,
    CharacteristicsComplete,
    DescriptorsComplete,
    MtuComplete,
    WriteComplete
  };

  enum class WritePurpose : uint8_t { None, Subscribe, Initialize, Command };

  // The write characteristic's notifications, enabled by the first mode call.
  enum class ModeChannel : uint8_t { Closed, FindingDescriptor, Subscribing, Open };

  struct ModeFrame {
    uint32_t receivedAtMs;
    uint8_t length;
    uint8_t data[MAX_BLE_PACKET_LENGTH];
  };

  enum class SilenceTrigger : uint8_t { PowerOff = 1, Gap, LocalDisconnect };

  static const char *writePurposeName(WritePurpose purpose) {
    switch (purpose) {
      case WritePurpose::Subscribe: return "subscribe";
      case WritePurpose::Initialize: return "initialize";
      case WritePurpose::Command: return "command";
      default: return "unknown";
    }
  }

  void logWriteTx(WritePurpose purpose, const char *label, const uint8_t *data,
                  uint16_t length, bool withResponse, bool routine = false) const {
    char bytes[SCALE_MAX_COMMAND_LENGTH * 3] = {};
    size_t used = 0;
    for (uint16_t index = 0; index < length; ++index) {
      used += static_cast<size_t>(snprintf(bytes + used, sizeof(bytes) - used,
                                           "%s%02X", index == 0 ? "" : " ",
                                           static_cast<unsigned>(data[index])));
    }
    (routine ? scaleLogDebug : scaleLogInfo)(
        kBleLog, "ble tx %s/%s response=%u bytes=%s", writePurposeName(purpose),
        label != nullptr ? label : "unknown", withResponse ? 1U : 0U, bytes);
  }

  // Completion of one NimBLE procedure, as reported by its GAP/GATT callback.
  struct ProcedureOutcome {
    uint32_t operationId;
    uint16_t connectionHandle;
    int32_t status;
  };

  struct Event {
    EventType type;
    uint32_t generation;
    uint32_t operationId;
    int32_t status;
    uint16_t connectionHandle;
    ble_addr_t address;
    char name[SCALE_NAME_CAPACITY];
  };

  struct Candidate {
    ble_addr_t address;
    NimbleAdvertisementData advertisement;
    uint32_t sequence;
    bool used;
    bool connectable;
  };

  struct ServiceRange {
    uint16_t start;
    uint16_t end;
  };

  struct ProtocolHandles {
    uint16_t read;
    uint16_t readEnd;
    uint16_t write;
    uint16_t writeEnd;
    uint8_t readProperties;
    uint8_t writeProperties;
    uint8_t readService;
  };

  struct FrameOrigin {
    uint32_t receivedAtMs;
    uint32_t captureSequence;
  };

  struct RxFrame : FrameOrigin {
    uint32_t generation;
    uint32_t operationId;
    uint8_t length;
    uint8_t data[MAX_BLE_PACKET_LENGTH];
  };

  // What the parsers read: one notification, or a frame joined from several.
  struct Frame : FrameOrigin {
    uint8_t length;
    uint8_t data[SCALE_MAX_FRAME_LENGTH];
  };

  // Diagnostics-only report for frames dropped before becoming weights.
  // Pure decode for stale frames so a decodable-but-rejected reading stays
  // observable; the frame never becomes eligible for control.
  void notifyDroppedFrame(const Frame &frame, ScaleFrameDropReason reason) {
    if (g_droppedFrameObserver == nullptr) {
      return;
    }
    ScaleDroppedFrame dropped;
    dropped.data = frame.data;
    dropped.generation = generation_;  // popRx() admits no other.
    dropped.captureSequence = frame.captureSequence;
    dropped.receivedAtMs = frame.receivedAtMs;
    dropped.length = frame.length;
    dropped.reason = reason;
    if (reason == ScaleFrameDropReason::Stale && protocol_ != nullptr &&
        protocol_->parseWeight != nullptr) {
      float weight = 0.0f;
      dropped.weightDecoded =
          protocol_->parseWeight(frame.data, frame.length, &weight);
      dropped.weightG = weight;
    }
    g_droppedFrameObserver(dropped);
  }

  // Starts one NimBLE procedure with an armed context as its cb_arg. A start
  // NimBLE refuses registers no callback, so its context is free at once.
  // Without a free context nothing starts and the start reports EBUSY.
  template <typename Start>
  int startProcedure(CallbackDomain domain, uint32_t operationId, Start start,
                     bool allowPowerOff = false,
                     const uint32_t *captureBoundary = nullptr) {
    CallbackContext *context = nullptr;
    bool exhausted = false;
    const int rc = submitRadioProcedure(allowPowerOff, [&] {
      context = armCallbackContext(domain, operationId);
      exhausted = context == nullptr;
      return exhausted ? BLE_HS_EBUSY : start(static_cast<void *>(context));
    }, captureBoundary);
    if (rc != 0 && context != nullptr) releaseCallbackContext(context, operationId);
    if (exhausted) {
      scaleLogWarning(kBleLog, "ble callback contexts exhausted domain=%s",
                      callbackDomainName(domain));
    }
    if (rc == 0 && domain == CallbackDomain::Scan) {
      scanContext_ = context;
      scanContextOperation_ = operationId;
    }
    return rc;
  }

  // A successful cancel ends the discovery without DISC_COMPLETE, so the
  // cancel itself frees the context of the discovery started last.
  int cancelDiscovery() {
    const int rc = submitRadioProcedure(false, [] { return ble_gap_disc_cancel(); });
    if (rc == 0 && scanContext_ != nullptr) {
      releaseCallbackContext(scanContext_, scanContextOperation_);
      scanContext_ = nullptr;
    }
    return rc;
  }

  void noteStaleCallback() {
    portENTER_CRITICAL(&mux_);
    ++staleCallbacks_;
    portEXIT_CRITICAL(&mux_);
  }

  bool callbackMatches(uint32_t actual, CallbackDomain domain) {
    portENTER_CRITICAL(&mux_);
    const uint32_t expected =
        domain == CallbackDomain::Scan
            ? scanOperationId_
            : (domain == CallbackDomain::Link ? linkOperationId_
                                               : gattOperationId_);
    const bool matches = actual != 0 && actual == expected;
    if (!matches) {
      ++staleCallbacks_;
    }
    portEXIT_CRITICAL(&mux_);
    return matches;
  }

  bool silenceActiveLocked(uint32_t atMs) const OBBW_REQUIRES(mux_) {
    return radioSilenceArmed_ &&
           static_cast<uint32_t>(atMs - radioSilenceStartedAtMs_) <
               SCALE_DISCONNECT_SILENCE_MS;
  }

  void armCommunicationSilenceLocked(SilenceTrigger trigger,
                                      uint32_t startedAtMs) OBBW_REQUIRES(mux_) {
    radioSilenceArmed_ = true;
    radioSilenceStartedAtMs_ = startedAtMs;
    powerOffSilenceGeneration_ = 0;
    ++diagnostics_.silenceSequence;
    if (diagnostics_.silenceSequence == 0) ++diagnostics_.silenceSequence;
    diagnostics_.silenceStartedAtMs = startedAtMs;
    diagnostics_.silenceTrigger = static_cast<uint8_t>(trigger);
  }

  void armCommunicationSilence(SilenceTrigger trigger,
                                uint32_t powerOffGeneration = 0) {
    const uint32_t startedAtMs = nowMs();
    portENTER_CRITICAL(&mux_);
    armCommunicationSilenceLocked(trigger, startedAtMs);
    powerOffSilenceGeneration_ = powerOffGeneration;
    portEXIT_CRITICAL(&mux_);
  }

  template <typename Submit>
  int submitRadioProcedure(bool allowPowerOff, Submit submit,
                           const uint32_t *captureBoundary = nullptr) {
    bool admitted = false;
    portENTER_CRITICAL(&mux_);
    const bool terminalPowerOff =
        allowPowerOff && activeCommand_ == static_cast<uint8_t>(ScaleOp::PowerOff) &&
        powerOffSilenceGeneration_ == generation_ && !pendingDisconnect_;
    if (captureBoundary != nullptr && notificationSequence_ != *captureBoundary) {
      portEXIT_CRITICAL(&mux_);
      return BLE_HS_EAGAIN;
    }
    admitted = !radioSubmitActive_ && !pendingDisconnect_ &&
               (!silenceActiveLocked(nowMs()) || terminalPowerOff);
    if (!admitted) {
      ++diagnostics_.silenceBlockedProcedures;
    } else {
      radioSubmitActive_ = true;
    }
    portEXIT_CRITICAL(&mux_);
    if (!admitted) return BLE_HS_EBUSY;

    const int status = submit();
    portENTER_CRITICAL(&mux_);
    radioSubmitActive_ = false;
    if (pendingDisconnect_ || cleanupDisconnectDuringSubmit_) {
      armCommunicationSilenceLocked(SilenceTrigger::Gap, nowMs());
      cleanupDisconnectDuringSubmit_ = false;
    }
    portEXIT_CRITICAL(&mux_);
    return status;
  }

  bool armGapSilenceIfCurrent(const ProcedureOutcome &disconnect) {
    TaskHandle_t waiter = nullptr;
    const uint32_t startedAtMs = nowMs();
    portENTER_CRITICAL(&mux_);
    // ESP-IDF defers a master CONNECT until the peer's features and version
    // are read, so a link lost before it has no handle yet.
    const bool current = disconnect.operationId != 0 &&
                         disconnect.operationId == linkOperationId_ &&
                         (connectionHandle_ == kInvalidHandle ||
                          disconnect.connectionHandle == connectionHandle_);
    if (current) {
      if (!radioSubmitActive_) {
        armCommunicationSilenceLocked(SilenceTrigger::Gap, startedAtMs);
      }
      pendingDisconnect_ = true;
      pendingDisconnectStatus_ = disconnect.status;
      rxHead_ = rxTail_ = rxCount_ = 0;
      waiter = writeWaiter_;
      writeResult_ = disconnect.status;
      writeInterrupted_ = true;
    } else {
      ++staleCallbacks_;
    }
    portEXIT_CRITICAL(&mux_);
    if (waiter != nullptr) xSemaphoreGive(writeSignal_);
    return current;
  }

  // Hands one NimBLE callback to the client with the operation id its context
  // was armed for. The procedure's terminal callback frees the context after
  // the client handled it, also when no client is left to handle it. GATT
  // handlers must return 0: any other value makes NimBLE drop the procedure
  // without a terminal callback, stranding its context.
  template <typename Handle>
  static int dispatchCallback(void *arg, bool gap, bool terminal, Handle handle) {
    CallbackLease lease;
    uint32_t operationId = 0;
    CallbackContext *context = armedCallbackContext(arg, gap, operationId);
    if (context == nullptr) return 0;
    auto *client = static_cast<NimbleScaleClient *>(lease.owner());
    const int result = client == nullptr ? 0 : handle(*client, operationId);
    if (terminal) releaseCallbackContext(context, operationId);
    return result;
  }

  // Last callbacks of a GAP procedure: discovery ends with DISC_COMPLETE, a
  // link with DISCONNECT. ESP-IDF NimBLE follows every CONNECT with a
  // LINK_ESTAB on the same arg, so a failed attempt ends with that one.
  static bool gapProcedureEnded(const ble_gap_event *event) {
    return event != nullptr &&
           (event->type == BLE_GAP_EVENT_DISC_COMPLETE ||
            event->type == BLE_GAP_EVENT_DISCONNECT ||
            (event->type == BLE_GAP_EVENT_LINK_ESTAB &&
             event->link_estab.status != 0));
  }

  // Discovery reports progress with status 0 and ends with any other status.
  static bool gattDiscoveryEnded(const ble_gatt_error *error) {
    return error != nullptr && error->status != 0;
  }

  static int gapCallback(ble_gap_event *event, void *arg) {
    return dispatchCallback(arg, true, gapProcedureEnded(event),
                            [event](NimbleScaleClient &client, uint32_t operationId) {
                              return client.onGapEvent(event, operationId);
                            });
  }

  static int serviceCallback(uint16_t connectionHandle,
                             const ble_gatt_error *error,
                             const ble_gatt_svc *service, void *arg) {
    return dispatchCallback(arg, false, gattDiscoveryEnded(error),
                            [&](NimbleScaleClient &client, uint32_t operationId) {
                              return client.onService(connectionHandle, error,
                                                      service, operationId);
                            });
  }

  static int characteristicCallback(uint16_t connectionHandle,
                                    const ble_gatt_error *error,
                                    const ble_gatt_chr *characteristic,
                                    void *arg) {
    return dispatchCallback(arg, false, gattDiscoveryEnded(error),
                            [&](NimbleScaleClient &client, uint32_t operationId) {
                              return client.onCharacteristic(
                                  connectionHandle, error, characteristic, operationId);
                            });
  }

  static int descriptorCallback(uint16_t connectionHandle,
                                const ble_gatt_error *error,
                                uint16_t characteristicValueHandle,
                                const ble_gatt_dsc *descriptor, void *arg) {
    return dispatchCallback(arg, false, gattDiscoveryEnded(error),
                            [&](NimbleScaleClient &client, uint32_t operationId) {
                              return client.onDescriptor(connectionHandle, error,
                                                         characteristicValueHandle,
                                                         descriptor, operationId);
                            });
  }

  // An MTU exchange calls back exactly once, whatever its status.
  static int mtuCallback(uint16_t connectionHandle, const ble_gatt_error *error,
                         uint16_t, void *arg) {
    return dispatchCallback(arg, false, true,
                            [&](NimbleScaleClient &client, uint32_t operationId) {
                              if (error != nullptr &&
                                  client.callbackMatches(operationId, CallbackDomain::Gatt)) {
                                client.pushControlEvent(
                                    EventType::MtuComplete,
                                    {operationId, connectionHandle, error->status});
                              }
                              return 0;
                            });
  }

  // A write calls back exactly once, whatever its status.
  static int writeCallback(uint16_t connectionHandle,
                           const ble_gatt_error *error, ble_gatt_attr *,
                           void *arg) {
    return dispatchCallback(arg, false, true,
                            [&](NimbleScaleClient &client, uint32_t operationId) {
                              return client.onWrite(connectionHandle, error, operationId);
                            });
  }

  static int modeDescriptorCallback(uint16_t, const ble_gatt_error *error, uint16_t,
                                    const ble_gatt_dsc *descriptor, void *arg) {
    return dispatchCallback(arg, false, gattDiscoveryEnded(error),
                            [&](NimbleScaleClient &client, uint32_t operationId) {
                              client.onModeProcedure(error, descriptor, operationId);
                              return 0;
                            });
  }

  static int modeWriteCallback(uint16_t, const ble_gatt_error *error, ble_gatt_attr *,
                               void *arg) {
    return dispatchCallback(arg, false, true,
                            [&](NimbleScaleClient &client, uint32_t operationId) {
                              client.onModeProcedure(error, nullptr, operationId);
                              return 0;
                            });
  }

  // Only records the outcome: the client task logs it and goes on, whatever
  // it was.
  void onModeProcedure(const ble_gatt_error *error, const ble_gatt_dsc *descriptor,
                       uint32_t operationId) {
    if (error == nullptr) return;
    portENTER_CRITICAL(&mux_);
    if (operationId != modeOperationId_) {
      ++staleCallbacks_;
    } else if (descriptor == nullptr || error->status != 0) {
      modeStatus_ = error->status;
      modeOperationId_ = 0;
    } else if (ble_uuid_u16(&descriptor->uuid.u) == BLE_GATT_DSC_CLT_CFG_UUID16) {
      modeCccdHandle_ = descriptor->handle;
    }
    portEXIT_CRITICAL(&mux_);
  }

  int onGapEvent(ble_gap_event *event, uint32_t operationId) {
    if (event == nullptr) {
      return 0;
    }
    const uint32_t runtimeGeneration = openBrewByWeightBleRuntimeSyncGeneration();
    switch (event->type) {
      case BLE_GAP_EVENT_DISC:
        if (callbackMatches(operationId, CallbackDomain::Scan)) {
          onAdvertisement(event->disc, operationId);
        }
        return 0;
      case BLE_GAP_EVENT_DISC_COMPLETE:
        if (callbackMatches(operationId, CallbackDomain::Scan)) {
          releaseTurn();
          pushCriticalEvent(EventType::ScanComplete,
                            {operationId, kInvalidHandle,
                             event->disc_complete.reason});
        }
        return 0;
      case BLE_GAP_EVENT_CONNECT:
        {
          portENTER_CRITICAL(&mux_);
          const bool current = operationId != 0 &&
              operationId == linkOperationId_ && state_ == State::Connecting &&
              !pendingDisconnect_;
          if (current && event->connect.status == 0) {
            connectionHandle_ = event->connect.conn_handle;
            linkParamsPending_ = true;
          }
          const bool attemptEnded = current ||
              (operationId != 0 && operationId == linkCleanupOperation_);
          if (current) {
            connectComplete_ = true;
          } else if (operationId != 0 && operationId == linkCleanupOperation_ &&
                     linkCleanupSyncGeneration_ == runtimeGeneration) {
            if (linkCleanupHandle_ == kInvalidHandle) {
              if (event->connect.status == 0) {
                linkCleanupHandle_ = event->connect.conn_handle;
                linkCleanupTerminate_ = true;
              } else {
                linkCleanupOperation_ = 0;
              }
            }
          } else if (operationId != 0 && event->connect.status == 0 &&
                     linkCleanupOperation_ == 0 &&
                     event->connect.conn_handle != connectionHandle_ &&
                     (operationId == linkOperationId_ ||
                      operationId == abandonedLinkOperation_)) {
            // CONN_REATTEMPT reconnected a link lost with 0x3E on its context,
            // posting no DISCONNECT: the client gave that link up, or still
            // uses the old handle. Nobody owns the new link; terminate it.
            linkCleanupOperation_ = operationId;
            linkCleanupSyncGeneration_ = runtimeGeneration;
            linkCleanupHandle_ = event->connect.conn_handle;
            linkCleanupTerminate_ = true;
            linkCleanupGapReceived_ = false;
          } else {
            ++staleCallbacks_;
          }
          portEXIT_CRITICAL(&mux_);
          // As a central, the host reports a connection once the scale has
          // answered: the attempt is over either way, and a busy worker must
          // not keep the radio from others.
          if (attemptEnded) releaseTurn();
          if (current) {
            pushCriticalEvent(EventType::ConnectComplete,
                              {operationId, event->connect.conn_handle,
                               event->connect.status});
          }
        }
        return 0;
      case BLE_GAP_EVENT_DISCONNECT:
        {
          portENTER_CRITICAL(&mux_);
          const bool cleanup = operationId != 0 &&
              operationId == linkCleanupOperation_ && !linkCleanupGapReceived_ &&
              (linkCleanupHandle_ == kInvalidHandle ||
               event->disconnect.conn.conn_handle == linkCleanupHandle_) &&
              linkCleanupSyncGeneration_ == runtimeGeneration;
          if (cleanup) {
            linkCleanupGapReceived_ = true;
            linkCleanupGapStatus_ = event->disconnect.reason;
            linkCleanupGapAtMs_ = nowMs();
            if (radioSubmitActive_) cleanupDisconnectDuringSubmit_ = true;
            else armCommunicationSilenceLocked(SilenceTrigger::Gap,
                                               linkCleanupGapAtMs_);
          }
          portEXIT_CRITICAL(&mux_);
          if (cleanup) {
            releaseTurn();
            return 0;
          }
          const ProcedureOutcome disconnect = {
              operationId, event->disconnect.conn.conn_handle,
              event->disconnect.reason};
          if (armGapSilenceIfCurrent(disconnect)) {
            releaseTurn();
            pushCriticalEvent(EventType::Disconnected, disconnect);
          }
        }
        return 0;
      case BLE_GAP_EVENT_NOTIFY_RX:
        if (callbackMatches(operationId, CallbackDomain::Link)) {
          onNotification(event->notify_rx.conn_handle,
                         event->notify_rx.attr_handle, event->notify_rx.om,
                         operationId);
        }
        return 0;
      case BLE_GAP_EVENT_CONN_UPDATE_REQ:
      case BLE_GAP_EVENT_L2CAP_UPDATE_REQ: {
        // Link-layer requests pre-fill self_params with the peer's values and
        // send them back as the reply. L2CAP requests carry no self_params:
        // ble_l2cap_sig applies the very struct peer_params points to once
        // this returns 0, so that is what to clamp. The worker logs the
        // outcome, with the peer's wish, from the CONN_UPDATE that follows.
        ble_gap_upd_params *params =
            event->conn_update_req.self_params != nullptr
                ? event->conn_update_req.self_params
                : const_cast<ble_gap_upd_params *>(event->conn_update_req.peer_params);
        if (params == nullptr) return 0;
        const uint16_t requested = params->itvl_max;
        clampLinkParams(*params);
        if (params->itvl_max != requested) {
          portENTER_CRITICAL(&mux_);
          peerIntervalUnits_ = requested;
          portEXIT_CRITICAL(&mux_);
        }
        return 0;
      }
      case BLE_GAP_EVENT_CONN_UPDATE:
        if (event->conn_update.status == 0 &&
            callbackMatches(operationId, CallbackDomain::Link)) {
          portENTER_CRITICAL(&mux_);
          linkParamsPending_ = true;
          portEXIT_CRITICAL(&mux_);
        }
        return 0;
      default:
        return 0;
    }
  }

  Candidate *candidateFor(const ble_addr_t &address) {
    Candidate *oldest = &candidates_[0];
    for (auto & candidate : candidates_) {
      if (candidate.used && candidate.address.type == address.type &&
          addressEqual(candidate.address.val, address.val)) {
        return &candidate;
      }
      if (!candidate.used) {
        oldest = &candidate;
        break;
      }
      if (candidate.sequence < oldest->sequence) {
        oldest = &candidate;
      }
    }
    *oldest = {};
    oldest->used = true;
    oldest->address = address;
    return oldest;
  }

  void onAdvertisement(const ble_gap_disc_desc &discovery,
                       uint32_t operationId) {
    portENTER_CRITICAL(&mux_);
    const bool scanning =
        (state_ == State::Scanning || state_ == State::Backoff) &&
        operationId == scanOperationId_;
    portEXIT_CRITICAL(&mux_);
    if (!scanning) {
      return;
    }
    portENTER_CRITICAL(&mux_);
    ++advertisementsSeen_;
    if (discovery.event_type == BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP) ++scanResponses_;
    portEXIT_CRITICAL(&mux_);
    ble_hs_adv_fields fields = {};
    if (ble_hs_adv_parse_fields(&fields, discovery.data,
                                discovery.length_data) != 0) {
      portENTER_CRITICAL(&mux_);
      ++malformedAdvertisements_;
      portEXIT_CRITICAL(&mux_);
      return;
    }
    portENTER_CRITICAL(&advertMux_);
    Candidate *candidate = candidateFor(discovery.addr);
    candidate->sequence = ++candidateSequence_;
    if (discovery.event_type != BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP) {
      candidate->connectable =
          discovery.event_type == BLE_HCI_ADV_RPT_EVTYPE_ADV_IND ||
          discovery.event_type == BLE_HCI_ADV_RPT_EVTYPE_DIR_IND;
    }
    nimbleAccumulateAdvertisementName(
        fields.name, fields.name_len, fields.name_is_complete != 0,
        candidate->advertisement);
    for (uint8_t index = 0; index < fields.num_uuids16; ++index) {
      nimbleAccumulateAdvertisementUuid16(
          ble_uuid_u16(&fields.uuids16[index].u), candidate->advertisement);
    }

    const bool compatible =
        nimbleAdvertisementIsCompatible(candidate->advertisement);
    bool filterPresent = false;
    uint8_t filterAddress[6] = {};
    portENTER_CRITICAL(&mux_);
    filterPresent = filterPresent_;
    memcpy(filterAddress, filterAddress_, sizeof(filterAddress));
    portEXIT_CRITICAL(&mux_);
    const bool addressMatches =
        filterPresent && addressEqual(filterAddress, discovery.addr.val);
    const uint32_t receivedAtMs = nowMs();
    const NimblePeerKey peer = peerKey(discovery.addr);
    const bool negativeCached =
        (compatible || addressMatches) && negativeCache_.contains(peer, receivedAtMs);
    if (compatible || addressMatches) {
      portENTER_CRITICAL(&mux_);
      ++compatibleAdvertisements_;
      if (!timing_.has(ScaleBleTimingFirstCompatibleAdvertisement)) {
        timing_.firstCompatibleAdvertisementMs = receivedAtMs;
        timing_.recordedFlags |=
            ScaleBleTimingFirstCompatibleAdvertisement;
      }
      if (compatible) {
        memcpy(seenAddress_, candidate->address.val, sizeof(seenAddress_));
        strncpy(seenName_, candidate->advertisement.name,
                sizeof(seenName_) - 1);
        seenName_[sizeof(seenName_) - 1] = '\0';
        seenPending_ = true;
      }
      portEXIT_CRITICAL(&mux_);
    }
    if (negativeCached) {
      portENTER_CRITICAL(&mux_);
      ++negativeCacheHits_;
      ++discardedAdvertisements_;
      portEXIT_CRITICAL(&mux_);
      portEXIT_CRITICAL(&advertMux_);
      return;
    }
    const bool selectable = candidate->connectable &&
        ((!filterPresent && compatible) || addressMatches);
    Event selected = {};
    selected.type = EventType::Candidate;
    selected.address = candidate->address;
    memcpy(selected.name, candidate->advertisement.name, sizeof(selected.name));
    portEXIT_CRITICAL(&advertMux_);
    if (!selectable) {
      portENTER_CRITICAL(&mux_);
      if (!compatible && !addressMatches) ++discardedAdvertisements_;
      portEXIT_CRITICAL(&mux_);
      return;
    }
    portENTER_CRITICAL(&mux_);
    const bool acquired =
        state_ == State::Scanning && operationId == scanOperationId_;
    if (acquired) {
      acquisitionAbsenceMs_ = 0;
      acquisitionPollAtMs_ = nowMs();
      acquisitionHeld_ = true;
    }
    portEXIT_CRITICAL(&mux_);
    // Hold acquisition before the worker can see this candidate.
    if (acquired) notifyAcquisition(true, nowMs());
    portENTER_CRITICAL(&mux_);
    if (state_ == State::Scanning &&
        operationId == scanOperationId_ && !candidateQueued_) {
      candidateQueued_ = true;
      selected.generation = generation_;
      selected.operationId = operationId;
      candidateMailbox_ = selected;
      candidatePending_ = true;
    }
    portEXIT_CRITICAL(&mux_);
  }

  void onNotification(uint16_t connectionHandle, uint16_t attributeHandle,
                      os_mbuf *buffer, uint32_t operationId) {
    if (buffer == nullptr) {
      return;
    }
    portENTER_CRITICAL(&mux_);
    const bool mode = modeHandle_ != 0 && attributeHandle == modeHandle_;
    const bool current = operationId == linkOperationId_ &&
                         connectionHandle == connectionHandle_ &&
                         (attributeHandle == readHandle_ || mode) &&
                         !silenceActiveLocked(nowMs()) &&
                         closedCommandGeneration_ != generation_;
    if (!current) {
      ++staleCallbacks_;
    }
    portEXIT_CRITICAL(&mux_);
    if (!current) {
      return;
    }
    const uint16_t length = os_mbuf_len(buffer);
    if (mode) {
      onModeNotification(buffer, length, operationId);
      return;
    }
    if (length == 0 || length > MAX_BLE_PACKET_LENGTH) {
      portENTER_CRITICAL(&mux_);
      ++rejectedPackets_;
      if (invalidNotificationStreak_ != 0xff) {
        ++invalidNotificationStreak_;
      }
      if (invalidNotificationStreak_ >= MAX_CONSECUTIVE_REJECTED_PACKETS) {
        invalidNotificationStream_ = true;
      }
      portEXIT_CRITICAL(&mux_);
      return;
    }
    RxFrame frame = {};
    frame.operationId = operationId;
    frame.receivedAtMs = nowMs();
    frame.length = static_cast<uint8_t>(length);
    if (os_mbuf_copydata(buffer, 0, length, frame.data) != 0) {
      portENTER_CRITICAL(&mux_);
      ++mbufFailures_;
      mbufFailed_ = true;
      portEXIT_CRITICAL(&mux_);
      return;
    }
    bool queued = false;
    portENTER_CRITICAL(&mux_);
    if (operationId != linkOperationId_ ||
        connectionHandle != connectionHandle_ ||
        attributeHandle != readHandle_ || silenceActiveLocked(nowMs()) ||
        closedCommandGeneration_ == generation_) {
      ++staleCallbacks_;
    } else if (rxCount_ == kRxFrameCount) {
      ++rxDrops_;
      rxOverflowed_ = true;
    } else {
      queued = true;
      invalidNotificationStreak_ = 0;
      frame.generation = generation_;
      ++notificationSequence_;
      if (notificationSequence_ == 0) ++notificationSequence_;
      frame.captureSequence = notificationSequence_;
      rxFrames_[rxTail_] = frame;
      rxTail_ = (rxTail_ + 1) % kRxFrameCount;
      ++rxCount_;
      if (rxCount_ > rxHighWater_) {
        rxHighWater_ = rxCount_;
      }
    }
    portEXIT_CRITICAL(&mux_);
    // The consumer drains the ring on this wake instead of its fallback tick.
    if (queued && g_frameQueuedObserver != nullptr) g_frameQueuedObserver();
  }

  // Nothing here touches the weight stream: a lost frame is a lost reply.
  void onModeNotification(os_mbuf *buffer, uint16_t length, uint32_t operationId) {
    ModeFrame frame = {nowMs(), static_cast<uint8_t>(length), {}};
    if (length == 0 || length > MAX_BLE_PACKET_LENGTH ||
        os_mbuf_copydata(buffer, 0, length, frame.data) != 0) return;
    portENTER_CRITICAL(&mux_);
    if (modeHandle_ != 0 && operationId == linkOperationId_) (void)modeFrames_.push(frame);
    portEXIT_CRITICAL(&mux_);
  }

  int onService(uint16_t connectionHandle, const ble_gatt_error *error,
                const ble_gatt_svc *service, uint32_t operationId) {
    if (!callbackMatches(operationId, CallbackDomain::Gatt)) {
      return 0;
    }
    if (error == nullptr) {
      return 0;
    }
    if (error->status == 0 && service != nullptr) {
      portENTER_CRITICAL(&mux_);
      const bool current = operationId == gattOperationId_ &&
                           connectionHandle == connectionHandle_;
      if (!current) {
        ++staleCallbacks_;
      } else if (serviceCount_ < kServiceCount) {
        services_[serviceCount_++] = {service->start_handle,
                                      service->end_handle};
      } else {
        serviceOverflowed_ = true;
      }
      portEXIT_CRITICAL(&mux_);
      return 0;
    }
    pushControlEvent(EventType::ServicesComplete,
                     {operationId, connectionHandle, error->status});
    return 0;
  }

  int onCharacteristic(uint16_t connectionHandle,
                       const ble_gatt_error *error,
                       const ble_gatt_chr *characteristic,
                       uint32_t operationId) {
    if (!callbackMatches(operationId, CallbackDomain::Gatt)) {
      return 0;
    }
    if (error == nullptr) {
      return 0;
    }
    if (error->status == 0 && characteristic != nullptr) {
      const char *listed = nullptr;  // Log prefix of a scale whose characteristics are evidence.
      for (size_t index = 0; index < scaleProtocolCount(); ++index) {
        const ScaleProtocol *protocol = scaleProtocolAt(index);
        ble_uuid_any_t uuid = {};
        const bool readMatch =
            protocol != nullptr &&
            ble_uuid_from_str(&uuid, protocol->readUuid) == 0 &&
            ble_uuid_cmp(&uuid.u, &characteristic->uuid.u) == 0;
        const bool writeMatch =
            protocol != nullptr &&
            ble_uuid_from_str(&uuid, protocol->writeUuid) == 0 &&
            ble_uuid_cmp(&uuid.u, &characteristic->uuid.u) == 0;
        portENTER_CRITICAL(&mux_);
        const bool current = operationId == gattOperationId_ &&
                             connectionHandle == connectionHandle_ &&
                             serviceIndex_ < serviceCount_;
        if (current) {
          if (protocol == &kScaleProtocolLmz && scaleNameMatchesProtocol(name_, protocol)) listed = "lmz";
          if (protocol == &kScaleProtocolAcaia && scaleNameMatchesProtocol(name_, protocol)) listed = "acaia";
          ProtocolHandles &handles = protocolHandles_[index];
          if (handles.read != 0 && handles.readService == serviceIndex_ &&
              characteristic->def_handle > handles.read &&
              characteristic->def_handle - 1 < handles.readEnd) {
            handles.readEnd = characteristic->def_handle - 1;
          }
          if (handles.write != 0 && characteristic->def_handle > handles.write &&
              characteristic->def_handle - 1 < handles.writeEnd) {
            handles.writeEnd = characteristic->def_handle - 1;
          }
          if (readMatch && handles.read == 0) {
            handles.read = characteristic->val_handle;
            handles.readEnd = services_[serviceIndex_].end;
            handles.readProperties = characteristic->properties;
            handles.readService = static_cast<uint8_t>(serviceIndex_);
          }
          if (writeMatch && handles.write == 0) {
            handles.write = characteristic->val_handle;
            handles.writeEnd = services_[serviceIndex_].end;
            handles.writeProperties = characteristic->properties;
          }
        } else {
          ++staleCallbacks_;
        }
        portEXIT_CRITICAL(&mux_);
        if (!current) {
          return 0;
        }
      }
      // An LMZ scale with other characteristics is rejected, and an Acaia
      // may run the LMZ firmware: the log has to say which ones they offer.
      constexpr uint8_t kStreamProperties = BLE_GATT_CHR_PROP_NOTIFY | BLE_GATT_CHR_PROP_INDICATE |
          BLE_GATT_CHR_PROP_WRITE | BLE_GATT_CHR_PROP_WRITE_NO_RSP;
      if (listed != nullptr && (characteristic->properties & kStreamProperties) != 0) {
        char uuid[BLE_UUID_STR_LEN] = {};
        scaleLogInfo(kBleLog, "%s chr %s props=%02X", listed,
                     ble_uuid_to_str(&characteristic->uuid.u, uuid),
                     static_cast<unsigned>(characteristic->properties));
      }
      return 0;
    }
    pushControlEvent(EventType::CharacteristicsComplete,
                     {operationId, connectionHandle, error->status});
    return 0;
  }

  int onDescriptor(uint16_t connectionHandle, const ble_gatt_error *error,
                   uint16_t, const ble_gatt_dsc *descriptor,
                   uint32_t operationId) {
    if (!callbackMatches(operationId, CallbackDomain::Gatt)) {
      return 0;
    }
    if (error == nullptr) {
      return 0;
    }
    if (error->status == 0 && descriptor != nullptr) {
      portENTER_CRITICAL(&mux_);
      const bool current = operationId == gattOperationId_ &&
                           connectionHandle == connectionHandle_;
      if (!current) {
        ++staleCallbacks_;
      } else if (ble_uuid_u16(&descriptor->uuid.u) ==
                 BLE_GATT_DSC_CLT_CFG_UUID16) {
        cccdHandle_ = descriptor->handle;
      }
      portEXIT_CRITICAL(&mux_);
      return 0;
    }
    pushControlEvent(EventType::DescriptorsComplete,
                     {operationId, connectionHandle, error->status});
    return 0;
  }

  int onWrite(uint16_t connectionHandle, const ble_gatt_error *error,
              uint32_t operationId) {
    if (!callbackMatches(operationId, CallbackDomain::Gatt)) {
      return 0;
    }
    if (error == nullptr) {
      return 0;
    }
    TaskHandle_t waiter = nullptr;
    WritePurpose purpose = WritePurpose::None;
    portENTER_CRITICAL(&mux_);
    const bool current = operationId == gattOperationId_ &&
                         connectionHandle == connectionHandle_ &&
                         writePurpose_ != WritePurpose::None && !writeCompleted_;
    if (current) {
      purpose = writePurpose_;
      writeResult_ = error->status;
      writeCompleted_ = true;
      if (error->status == BLE_HS_ENOMEM) {
        ++mbufFailures_;
      }
      waiter = writeWaiter_;
      if (purpose != WritePurpose::Command) {
        writePurpose_ = WritePurpose::None;
      }
    } else {
      ++staleCallbacks_;
    }
    portEXIT_CRITICAL(&mux_);
    if (!current) {
      return 0;
    }
    if (purpose == WritePurpose::Command && waiter != nullptr) {
      xSemaphoreGive(writeSignal_);
    } else if (purpose != WritePurpose::None) {
      pushControlEvent(EventType::WriteComplete,
                       {operationId, connectionHandle, error->status});
    }
    return 0;
  }

  bool pushControlEvent(EventType type, const ProcedureOutcome &outcome) {
    Event event = {};
    event.type = type;
    event.operationId = outcome.operationId;
    event.status = outcome.status;
    event.connectionHandle = outcome.connectionHandle;
    bool pushed = false;
    portENTER_CRITICAL(&mux_);
    event.generation = generation_;
    pushed = controlEvents_.push(event);
    if (!pushed) {
      eventOverflowed_ = true;
    }
    portEXIT_CRITICAL(&mux_);
    return pushed;
  }

  bool pushCriticalEvent(EventType type, const ProcedureOutcome &outcome) {
    Event event = {};
    event.type = type;
    event.operationId = outcome.operationId;
    event.status = outcome.status;
    event.connectionHandle = outcome.connectionHandle;
    portENTER_CRITICAL(&mux_);
    event.generation = generation_;
    const bool pushed = criticalEvents_.push(event);
    if (!pushed) {
      criticalOverflowed_ = true;
    }
    portEXIT_CRITICAL(&mux_);
    return pushed;
  }

  bool popCriticalEvent(Event &event) {
    portENTER_CRITICAL(&mux_);
    const bool present = criticalEvents_.pop(event);
    portEXIT_CRITICAL(&mux_);
    return present;
  }

  bool popControlEvent(Event &event) {
    portENTER_CRITICAL(&mux_);
    const bool present = controlEvents_.pop(event);
    portEXIT_CRITICAL(&mux_);
    return present;
  }

  bool popCandidate(Event &event) {
    portENTER_CRITICAL(&mux_);
    const bool present = candidatePending_;
    if (present) {
      event = candidateMailbox_;
      candidatePending_ = false;
    }
    portEXIT_CRITICAL(&mux_);
    return present;
  }

  // The LMZ scale is untested on hardware. What only its protocol needs
  // hangs from this check, so no other scale changes behavior.
  bool lmz() const { return protocol_ == &kScaleProtocolLmz; }

  // A regular Acaia logs what an exported log needs to judge its support,
  // including whether it runs the LMZ firmware. Only log lines differ.
  bool acaia() const {
    return protocol_ == &kScaleProtocolAcaia || protocol_ == &kScaleProtocolAcaiaLegacy;
  }

  static bool timerOp(ScaleOp op) {
    return op == ScaleOp::StartTimer || op == ScaleOp::StopTimer ||
           op == ScaleOp::ResetTimer;
  }

  // A scale that was not ready for the first identify never acts on it. Acaia
  // documents repeating both requests, unacknowledged, until something arrives.
  void identifyAgain() {
    for (size_t index = 0; index < protocol_->initWriteCount; ++index) {
      if (index != 0) vTaskDelay(pdMS_TO_TICKS(kLmzIdentifyGapMs));
      const ScalePayload &payload = protocol_->initWrites[index];
      (void)submitWrite(writeHandle_, payload.data, static_cast<uint16_t>(payload.length),
                        WritePurpose::Initialize, payload.label, false);
    }
    identifiedAt_ = nowMs();
  }

  // The next frame to parse. Notifications are frames, except for the byte
  // stream of the LMZ scale: there a frame can span several, and takes
  // the metadata of the notification that completed it.
  bool nextFrame(Frame &frame) {
    RxFrame received = {};
    if (!lmz()) {
      if (!popRx(received)) return false;
      takeFrame(frame, received, received.data, received.length);
      if (!acaia()) return true;
      uint32_t timerMs = 0;
      // Read as the LMZ protocol does: the regular parser is one byte early.
      if (kScaleProtocolLmz.parseTimer(frame.data, frame.length, &timerMs)) {
        scaleTimerTenths_ = static_cast<uint16_t>(std::min<uint32_t>(timerMs / 100, kNoScaleTimer - 1));
      }
      logFrameShape(frame);
      // Once per connection: a weight the regular parser misreads or drops.
      float regular = 0.0f, full = 0.0f;
      if (weightDifferenceLogged_ ||
          !kScaleProtocolLmz.parseWeight(frame.data, frame.length, &full)) {
        return true;
      }
      const bool accepted = protocol_->parseWeight(frame.data, frame.length, &regular);
      if (accepted && fabsf(regular - full) < 0.005f) return true;
      weightDifferenceLogged_ = true;
      char text[12] = "rejected", bytes[MAX_BLE_PACKET_LENGTH * 2 + 1] = {};
      if (accepted) snprintf(text, sizeof(text), "%ld", lroundf(regular * 100.0f));
      for (uint8_t index = 0; index < frame.length; ++index) {
        snprintf(bytes + index * 2, 3, "%02X", static_cast<unsigned>(frame.data[index]));
      }
      scaleLogInfo(kScaleLog, "%s weight differs regular_cg=%s full_cg=%ld bytes=%s", protocol_->id,
                   text, lroundf(full * 100.0f), bytes);
      return true;
    }
    int span = 0;
    // An incomplete frame is shorter than SCALE_MAX_FRAME_LENGTH, so one more
    // notification always fits.
    while ((span = scaleLmzFrameSpan(stream_, streamLength_)) == 0) {
      if (!popRx(received)) return false;
      memcpy(stream_ + streamLength_, received.data, received.length);
      streamLength_ = static_cast<uint8_t>(streamLength_ + received.length);
      streamOrigin_ = received;
    }
    const auto taken = static_cast<uint8_t>(std::min(span, SCALE_MAX_FRAME_LENGTH));
    takeFrame(frame, streamOrigin_, stream_, taken);
    streamLength_ = static_cast<uint8_t>(streamLength_ - taken);
    memmove(stream_, stream_ + taken, streamLength_);
    logFrameShape(frame);
    return true;
  }

  static void takeFrame(Frame &frame, const FrameOrigin &origin,
                        const uint8_t *data, uint8_t length) {
    static_cast<FrameOrigin &>(frame) = origin;
    frame.length = length;
    memcpy(frame.data, data, length);
  }

  // Logs the first two frames of every kind this connection received, so the
  // log of a user with the real scale can complete its protocol. Frames are
  // classified as LMZ ones for both protocols; a regular Acaia's split frame
  // shows as its pieces.
  void logFrameShape(const Frame &frame) {
    constexpr uint32_t kRepeated = 0x40;
    constexpr uint32_t kWhole = 0x80;
    uint32_t shape = frame.length;  // At most 32; alone it means junk.
    if (kScaleProtocolLmz.ignorableFrame(frame.data, frame.length)) {
      // Message type, first event item or a status's timer-running bit (the
      // top of its battery byte), and the command an item acknowledges.
      const bool event = frame.data[2] == 0x0c;
      const bool acknowledgement = event && frame.data[4] == 0x0b && frame.length > 8;
      const uint8_t detail = event ? frame.data[4] : frame.data[2] == 0x08 ? frame.data[4] & 0x80 : 0;
      shape |= kWhole | static_cast<uint32_t>(frame.data[2]) << 24 |
               static_cast<uint32_t>(detail) << 16 |
               (acknowledgement ? static_cast<uint32_t>(frame.data[6]) << 8 : 0U);
    }
    for (uint32_t &seen : frameShapes_) {
      if (seen != 0 && (seen & ~kRepeated) != shape) continue;
      if ((seen & kRepeated) != 0) return;
      seen = seen == 0 ? shape : shape | kRepeated;
      char bytes[SCALE_MAX_FRAME_LENGTH * 2 + 1] = {};
      for (uint8_t index = 0; index < frame.length; ++index) {
        snprintf(bytes + index * 2, 3, "%02X", static_cast<unsigned>(frame.data[index]));
      }
      scaleLogInfo(kBleLog, "%s rx len=%u bytes=%s", protocol_->id,
                   static_cast<unsigned>(frame.length), bytes);
      return;
    }
  }

  bool popRx(RxFrame &frame) {
    portENTER_CRITICAL(&mux_);
    const bool present = rxCount_ != 0;
    if (present) {
      frame = rxFrames_[rxHead_];
      rxHead_ = (rxHead_ + 1) % kRxFrameCount;
      --rxCount_;
    }
    portEXIT_CRITICAL(&mux_);
    return present && frame.generation == generation_ &&
           frame.operationId == linkOperationId_;
  }

  static NimblePeerKey peerKey(const ble_addr_t &address) {
    NimblePeerKey key = {};
    memcpy(key.address, address.val, sizeof(key.address));
    key.type = address.type;
    return key;
  }

  uint32_t nextOperationIdLocked() OBBW_REQUIRES(mux_) {
    // The ID is process-wide, not object-local. If a canceled NimBLE
    // operation reports late after a new facade has registered, it cannot
    // accidentally match the new object's first operation.
    operationId_ = nextCallbackOperationId();
    return operationId_;
  }

  uint32_t beginOperation(CallbackDomain domain) {
    portENTER_CRITICAL(&mux_);
    const uint32_t id = nextOperationIdLocked();
    if (domain == CallbackDomain::Scan) {
      scanOperationId_ = id;
    } else if (domain == CallbackDomain::Link) {
      linkOperationId_ = id;
      connectComplete_ = false;
    } else {
      gattOperationId_ = id;
    }
    portEXIT_CRITICAL(&mux_);
    return id;
  }

  uint32_t beginGeneration() {
    portENTER_CRITICAL(&mux_);
    ++generation_;
    if (generation_ == 0) {
      generation_ = 1;
    }
    const uint32_t generation = generation_;
    portEXIT_CRITICAL(&mux_);
    return generation;
  }

  void invalidateGeneration(ScaleDisconnectReason &reason, int32_t &rawStatus,
                            bool terminatePeer) {
    portENTER_CRITICAL(&mux_);
    // A GAP callback can arrive after the owner's last service() call. Claim
    // its evidence atomically with invalidation before clearing the queues.
    if (pendingDisconnect_ && reason != ScaleDisconnectReason::HOST_RESET) {
      if (reason != ScaleDisconnectReason::USER_REQUEST) {
        rawStatus = pendingDisconnectStatus_;
        reason = mapRawDisconnectReason(rawStatus);
      }
      terminatePeer = false;
    }
    if (terminatePeer && reason != ScaleDisconnectReason::HOST_RESET &&
        linkCleanupOperation_ == 0 &&
        (connectionHandle_ != kInvalidHandle ||
         (state_ == State::Connecting && !connectComplete_))) {
      linkCleanupOperation_ = linkOperationId_;
      linkCleanupSyncGeneration_ = syncGeneration_;
      linkCleanupHandle_ = connectionHandle_;
      linkCleanupTerminate_ = connectionHandle_ != kInvalidHandle;
      linkCleanupGapReceived_ = false;
    }
    connectionHandle_ = kInvalidHandle;
    readHandle_ = 0;
    modeHandle_ = 0;
    modeOperationId_ = 0;
    modeFrames_.clear();
    pendingDisconnect_ = false;
    ++generation_;
    if (generation_ == 0) {
      generation_ = 1;
    }
    scanOperationId_ = 0;
    linkOperationId_ = 0;
    gattOperationId_ = 0;
    portEXIT_CRITICAL(&mux_);
  }

  void enterState(State state, uint32_t timeoutMs = 0) {
    portENTER_CRITICAL(&mux_);
    state_ = state;
    stateEnteredAtMs_ = nowMs();
    stateTimeoutMs_ = timeoutMs;
    stateDeadlineArmed_ = timeoutMs != 0;
    // Ready and the end of every attempt (Idle) release the acquisition hold
    // in the same lock as the state change: an advertisement racing a failed
    // attempt cannot re-arm it, and a scale that keeps advertising cannot
    // keep it past the attempt.
    const bool released = (state == State::Ready || state == State::Idle) &&
                          acquisitionHeld_;
    if (released) acquisitionHeld_ = false;
    portEXIT_CRITICAL(&mux_);
    if (released) notifyAcquisition(false, nowMs());
  }

  // Runs outside every critical section: the observer may notify tasks.
  // Callers on different tasks can race once unlocked, so redeliver until
  // the last reported value is still the current one.
  void notifyAcquisition(bool held, uint32_t atMs) {
    while (g_acquisitionObserver != nullptr) {
      g_acquisitionObserver(held, atMs);
      portENTER_CRITICAL(&mux_);
      const bool current = acquisitionHeld_;
      portEXIT_CRITICAL(&mux_);
      if (current == held) return;
      held = current;
    }
  }

  void releaseTurn() { bleLeaseRelease(radioTurn_.exchange(0)); }

  bool searching() const {
    return state_ == State::Scanning || (state_ == State::Backoff && backoffScanActive_);
  }

  // Starts the discovery of the current search. Without the radio's turn the
  // search waits for it as it is: service() asks again at every pass.
  int startDiscovery() {
    releaseTurn();
    radioTurn_ = bleLeaseTryAcquire(true);
    scanWaiting_ = radioTurn_ == 0;
    if (scanWaiting_) return 0;
    const uint32_t scanOperationId = beginOperation(CallbackDomain::Scan);
    ble_gap_disc_params params = {};
    params.passive = 0;
    params.filter_duplicates = 0;
    params.itvl = scanInterval_;
    params.window = scanWindow_;
    params.filter_policy = 0;
    params.limited = 0;
    const int rc = startProcedure(CallbackDomain::Scan, scanOperationId, [&](void *arg) {
      return ble_gap_disc(openBrewByWeightBleRuntimeOwnAddressType(), BLE_HS_FOREVER,
                          &params, gapCallback, arg);
    });
    if (rc != 0) releaseTurn();
    return rc;
  }

  // Lends the radio to a client that has to connect. The search goes on as
  // before, waiting for its next turn; a scale already in sight keeps it.
  int pauseDiscovery() {
    portENTER_CRITICAL(&mux_);
    const bool acquiring = acquisitionHeld_ || candidatePending_ || candidateQueued_;
    if (!acquiring) scanOperationId_ = 0;  // No advertisement counts from here.
    portEXIT_CRITICAL(&mux_);
    if (acquiring) return 0;
    const int rc = cancelDiscovery();
    if (rc != 0 && rc != BLE_HS_EALREADY) return rc;
    scanWaiting_ = true;
    releaseTurn();
    return 0;
  }

  bool beginConfiguredScan(bool restart, State initialState = State::Scanning,
                           uint32_t stateTimeoutMs = 0) {
    if (communicationSilenced() || linkCleanupPending()) {
      lastRawStatus_ = BLE_HS_EBUSY;
      return false;
    }
    beginGeneration();
    lifecycleActive_ = true;
    syncGeneration_ = openBrewByWeightBleRuntimeSyncGeneration();
    clearScanData();
    portENTER_CRITICAL(&mux_);
    timing_ = {};
    portEXIT_CRITICAL(&mux_);
    const int rc = startDiscovery();
    if (rc != 0) {
      if (rc == BLE_HS_EBUSY && communicationSilenced()) {
        finishLink(false, ScaleDisconnectReason::NONE, rc);
        return false;
      }
      finishLink(false, ScaleDisconnectReason::SCAN_START_FAILED, rc);
      return state_ == State::Backoff;
    }
    backoffScanActive_ = true;
    enterState(initialState, stateTimeoutMs);
    scanStartedAt_ = stateEnteredAtMs_;
    portENTER_CRITICAL(&mux_);
    timing_.recordedFlags = ScaleBleTimingScanStarted;
    portEXIT_CRITICAL(&mux_);
    ++scanStarts_;
    if (restart) {
      ++scanRestarts_;
    }
    if (debug_) {
      scaleLogDebug(kBleLog, "active scan started (%u/%u)", scanInterval_, scanWindow_);
    }
    return true;
  }

  void service() {
    const uint32_t runtimeGeneration =
        openBrewByWeightBleRuntimeSyncGeneration();
    if (syncGeneration_ != 0 && syncGeneration_ != runtimeGeneration) {
      const OpenBrewByWeightBleHealth health = openBrewByWeightBleRuntimeHealth();
      finishLink(false, ScaleDisconnectReason::HOST_RESET,
                 health.lastResetReason);
      syncGeneration_ = runtimeGeneration;
    }
    if (!openBrewByWeightBleRuntimeReady() &&
        (state_ != State::Idle || linkCleanupPending())) {
      finishLink(false, ScaleDisconnectReason::HOST_RESET, BLE_HS_ENOTSYNCED);
      return;
    }
    if (reconcileLinkCleanup()) return;
    bool pendingDisconnect = false;
    int32_t pendingDisconnectStatus = 0;
    portENTER_CRITICAL(&mux_);
    pendingDisconnect = pendingDisconnect_;
    pendingDisconnectStatus = pendingDisconnectStatus_;
    portEXIT_CRITICAL(&mux_);
    if (pendingDisconnect) {
      finishLink(false, mapRawDisconnectReason(pendingDisconnectStatus),
                 pendingDisconnectStatus);
      return;
    }
    const uint32_t acquisitionNow = nowMs();
    const bool scanningNow = state_ == State::Scanning && ble_gap_disc_active();
    bool released = false;
    portENTER_CRITICAL(&mux_);
    if (scanningNow && acquisitionScanning_ && acquisitionHeld_) {
      acquisitionAbsenceMs_ += acquisitionNow - acquisitionPollAtMs_;
      released = acquisitionAbsenceMs_ >= 5000 && !candidatePending_ &&
                 !candidateQueued_;
      if (released) acquisitionHeld_ = false;
    }
    acquisitionScanning_ = scanningNow;
    acquisitionPollAtMs_ = acquisitionNow;
    portEXIT_CRITICAL(&mux_);
    if (released) notifyAcquisition(false, acquisitionNow);
    if (communicationSilenced()) return;
    bool criticalOverflowed = false;
    bool controlOverflowed = false;
    bool rxOverflowed = false;
    bool mbufFailed = false;
    bool invalidNotificationStream = false;
    bool linkParamsPending = false;
    portENTER_CRITICAL(&mux_);
    criticalOverflowed = criticalOverflowed_;
    controlOverflowed = eventOverflowed_;
    rxOverflowed = rxOverflowed_;
    mbufFailed = mbufFailed_;
    invalidNotificationStream = invalidNotificationStream_;
    linkParamsPending = linkParamsPending_;
    criticalOverflowed_ = false;
    eventOverflowed_ = false;
    rxOverflowed_ = false;
    mbufFailed_ = false;
    invalidNotificationStream_ = false;
    linkParamsPending_ = false;
    portEXIT_CRITICAL(&mux_);
    if (linkParamsPending) logLinkParams();
    if (criticalOverflowed || controlOverflowed) {
      finishLink(true, ScaleDisconnectReason::EVENT_QUEUE_OVERFLOW,
                 BLE_HS_ENOMEM);
      return;
    }
    if (rxOverflowed) {
      finishLink(true, ScaleDisconnectReason::RX_QUEUE_OVERFLOW,
                 BLE_HS_ENOMEM);
      return;
    }
    if (mbufFailed) {
      finishLink(true, ScaleDisconnectReason::MBUF_ALLOCATION_FAILED,
                 BLE_HS_ENOMEM);
      return;
    }
    if (invalidNotificationStream) {
      finishLink(true, ScaleDisconnectReason::INVALID_PACKET_STREAM,
                 BLE_HS_EBADDATA);
      return;
    }

    Event event = {};
    for (size_t drained = 0;
         drained < kCriticalEventCount && popCriticalEvent(event); ++drained) {
      if (!eventMatches(event)) {
        noteStaleCallback();
        continue;
      }
      handleEvent(event);
    }
    if (popCandidate(event)) {
      if (eventMatches(event)) {
        handleEvent(event);
      } else {
        noteStaleCallback();
      }
    }
    for (size_t drained = 0;
         drained < kEventCount && popControlEvent(event); ++drained) {
      if (!eventMatches(event)) {
        noteStaleCallback();
        continue;
      }
      handleEvent(event);
    }

    if (isConnecting() && connectStartedAt_ != 0 &&
        elapsedMs(connectStartedAt_) >= SCALE_CONNECT_BUDGET_MS) {
      finishLink(true, ScaleDisconnectReason::OPERATION_TIMEOUT,
                 BLE_HS_ETIMEOUT);
      return;
    }
    if (searching()) {
      const int rc = scanWaiting_ ? startDiscovery()
          : bleLeaseYieldWanted(radioTurn_) ? pauseDiscovery() : 0;
      if (rc != 0) {
        finishLink(false, ScaleDisconnectReason::SCAN_START_FAILED, rc);
        return;
      }
    }
    if (state_ == State::Backoff && !backoff_.active(nowMs())) {
      backoff_.clearDeadline();
      if (backoffScanActive_) {
        enterState(State::Scanning);
      } else {
        enterState(State::Idle);
        (void)beginConfiguredScan(true);
      }
      return;
    }
    if (stateDeadlineArmed_ &&
        elapsedMs(stateEnteredAtMs_) >= stateTimeoutMs_) {
      if (state_ == State::Settling) {
        beginConnect();
        return;
      }
      finishLink(true, ScaleDisconnectReason::OPERATION_TIMEOUT,
                 BLE_HS_ETIMEOUT);
      return;
    }
  }

  bool eventMatches(const Event &event) const {
    if (event.generation != generation_ || event.operationId == 0) {
      return false;
    }
    switch (event.type) {
      case EventType::Candidate:
      case EventType::ScanComplete:
        return event.operationId == scanOperationId_;
      case EventType::ConnectComplete:
      case EventType::Disconnected:
        return event.operationId == linkOperationId_;
      case EventType::ServicesComplete:
      case EventType::CharacteristicsComplete:
      case EventType::DescriptorsComplete:
      case EventType::MtuComplete:
      case EventType::WriteComplete:
        return event.operationId == gattOperationId_;
    }
    return false;
  }

  void handleEvent(const Event &event) {
    switch (event.type) {
      case EventType::Candidate: {
        if (state_ != State::Scanning) {
          noteStaleCallback();
          return;
        }
        selectedAddress_ = event.address;
        strncpy(name_, event.name, sizeof(name_) - 1);
        name_[sizeof(name_) - 1] = '\0';
        formatAddress(event.address.val, address_, sizeof(address_));
        identityPresent_ = true;
        // This facade counter describes failed attempts in the current
        // connection sequence (the worker uses increases to emit warnings),
        // not attempts merely started.  Keep the lifetime attempt total in
        // connectAttemptsTotal_ for backend health telemetry.
        connectAttempts_ = 0;
        enterState(State::CancelPending, kScanCancelTimeoutMs);
        connectStartedAt_ = nowMs();
        ++scanCancels_;
        // Only a host reset can have taken the turn, and it ends this attempt.
        (void)bleLeaseKeep(radioTurn_);
        const int cancelResult = cancelDiscovery();
        // ble_gap_disc_cancel() is synchronous: a zero return means scanning
        // has been fully aborted and a connect procedure can start
        // immediately.  A manual cancellation does not produce a later
        // BLE_GAP_EVENT_DISC_COMPLETE callback.
        if (cancelResult == 0 || cancelResult == BLE_HS_EALREADY) {
          beginSettle();
        } else {
          finishLink(false, ScaleDisconnectReason::SCAN_START_FAILED,
                     cancelResult);
        }
        return;
      }

      case EventType::ScanComplete:
        if (state_ == State::CancelPending) {
          beginSettle();
        } else if (state_ == State::Scanning || state_ == State::Backoff) {
          finishLink(false, ScaleDisconnectReason::SCAN_START_FAILED,
                     event.status);
        } else {
          noteStaleCallback();
        }
        return;

      case EventType::ConnectComplete:
        if (state_ != State::Connecting) {
          noteStaleCallback();
          return;
        }
        if (event.status != 0) {
          if (connectAttempts_ != 0xff) {
            ++connectAttempts_;
          }
          ++connectionFailures_;
          finishLink(false, mapRawDisconnectReason(event.status),
                     event.status);
          return;
        }
        portENTER_CRITICAL(&mux_);
        connectionHandle_ = event.connectionHandle;
        portEXIT_CRITICAL(&mux_);
        beginServiceDiscovery();
        return;

      case EventType::Disconnected:
        if (event.connectionHandle != connectionHandle_) {
          noteStaleCallback();
          return;
        }
        finishLink(false, mapRawDisconnectReason(event.status), event.status);
        return;

      case EventType::ServicesComplete:
        if (state_ != State::DiscoveringServices) {
          noteStaleCallback();
          return;
        }
        if (event.status != BLE_HS_EDONE || serviceOverflowed_ ||
            serviceCount_ == 0) {
          ++discoveryFailures_;
          finishLink(true, ScaleDisconnectReason::DISCOVERY_FAILED,
                     serviceOverflowed_ ? BLE_HS_ENOMEM : event.status);
          return;
        }
        serviceIndex_ = 0;
        beginCharacteristicDiscovery();
        return;

      case EventType::CharacteristicsComplete:
        if (state_ != State::DiscoveringCharacteristics) {
          noteStaleCallback();
          return;
        }
        if (event.status != BLE_HS_EDONE) {
          ++discoveryFailures_;
          finishLink(true, ScaleDisconnectReason::DISCOVERY_FAILED,
                     event.status);
          return;
        }
        ++serviceIndex_;
        if (serviceIndex_ < serviceCount_) {
          beginCharacteristicDiscovery();
        } else {
          selectProtocolAndDiscoverCccd();
        }
        return;

      case EventType::DescriptorsComplete:
        if (state_ != State::DiscoveringDescriptors) {
          noteStaleCallback();
          return;
        }
        if (event.status != BLE_HS_EDONE || cccdHandle_ == 0) {
          ++subscriptionFailures_;
          finishLink(true, ScaleDisconnectReason::SUBSCRIBE_FAILED,
                     cccdHandle_ == 0 ? BLE_HS_ENOENT : event.status);
          return;
        }
        if (lmz()) beginMtuExchange();
        else beginSubscription();
        return;

      case EventType::MtuComplete:
        if (state_ != State::ExchangingMtu) {
          noteStaleCallback();
          return;
        }
        // The exchange matters, not its result: a refusal is only logged.
        scaleLogError("mtu", event.status, "exchange failed");
        beginSubscription();
        return;

      case EventType::WriteComplete:
        if (state_ == State::Subscribing) {
          if (event.status != 0) {
            ++subscriptionFailures_;
            finishLink(true,
                       event.status == BLE_HS_ENOMEM
                           ? ScaleDisconnectReason::MBUF_ALLOCATION_FAILED
                           : ScaleDisconnectReason::SUBSCRIBE_FAILED,
                       event.status);
            return;
          }
          initWriteIndex_ = 0;
          enterState(State::Initializing, BLE_OPERATION_TIMEOUT_MS);
          beginNextInitWrite();
        } else if (state_ == State::Initializing) {
          if (event.status != 0) {
            ++writeFailures_;
            finishLink(true,
                       event.status == BLE_HS_ENOMEM
                           ? ScaleDisconnectReason::MBUF_ALLOCATION_FAILED
                           : ScaleDisconnectReason::INITIALIZATION_WRITE_FAILED,
                       event.status);
            return;
          }
          ++initWriteIndex_;
          beginNextInitWrite();
        }
        return;
    }
  }

  void beginSettle() {
    if (state_ == State::CancelPending) {
      if (SCALE_CONNECT_SETTLE_MS == 0) beginConnect();
      else enterState(State::Settling, SCALE_CONNECT_SETTLE_MS);
    }
  }

  void beginConnect() {
    enterState(State::Connecting,
               BLE_CONNECT_TIMEOUT_MS + kConnectCallbackMarginMs);
    portENTER_CRITICAL(&mux_);
    if (!timing_.has(ScaleBleTimingConnectIssued)) {
      timing_.connectIssuedMs = nowMs();
      timing_.recordedFlags |= ScaleBleTimingConnectIssued;
    }
    portEXIT_CRITICAL(&mux_);
    const uint32_t linkOperationId = beginOperation(CallbackDomain::Link);
    ++connectAttemptsTotal_;
    // The initiating scan runs at full duty like NimBLE's default: it has to
    // catch one advertisement within BLE_CONNECT_TIMEOUT_MS, and the duty
    // presets govern discovery only. ce_len stays at the controller's
    // discretion.
    ble_gap_conn_params params = {};
    params.scan_itvl = scanInterval_;
    params.scan_window = scanInterval_;
    params.itvl_min = kConnIntervalMinUnits;
    params.itvl_max = kConnIntervalMaxUnits;
    params.latency = kConnLatency;
    params.supervision_timeout = kConnSupervisionTimeoutUnits;
    const int rc = startProcedure(CallbackDomain::Link, linkOperationId, [&](void *arg) {
      return ble_gap_connect(openBrewByWeightBleRuntimeOwnAddressType(),
                             &selectedAddress_, BLE_CONNECT_TIMEOUT_MS, &params,
                             gapCallback, arg);
    });
    if (rc != 0) {
      releaseTurn();
      portENTER_CRITICAL(&mux_);
      connectComplete_ = true;
      portEXIT_CRITICAL(&mux_);
      if (connectAttempts_ != 0xff) {
        ++connectAttempts_;
      }
      ++connectionFailures_;
      finishLink(false, ScaleDisconnectReason::CONNECT_FAILED, rc);
    }
  }

  void beginServiceDiscovery() {
    serviceCount_ = 0;
    serviceOverflowed_ = false;
    memset(services_, 0, sizeof(services_));
    memset(protocolHandles_, 0, sizeof(protocolHandles_));
    enterState(State::DiscoveringServices, BLE_DISCOVER_TIMEOUT_MS);
    const uint32_t gattOperationId = beginOperation(CallbackDomain::Gatt);
    const int rc = startProcedure(CallbackDomain::Gatt, gattOperationId, [&](void *arg) {
      return ble_gattc_disc_all_svcs(connectionHandle_, serviceCallback, arg);
    });
    if (rc != 0) {
      ++discoveryFailures_;
      finishLink(true, ScaleDisconnectReason::DISCOVERY_FAILED, rc);
    }
  }

  void beginCharacteristicDiscovery() {
    enterState(State::DiscoveringCharacteristics, BLE_DISCOVER_TIMEOUT_MS);
    const ServiceRange &service = services_[serviceIndex_];
    const uint32_t gattOperationId = beginOperation(CallbackDomain::Gatt);
    const int rc = startProcedure(CallbackDomain::Gatt, gattOperationId, [&](void *arg) {
      return ble_gattc_disc_all_chrs(connectionHandle_, service.start, service.end,
                                     characteristicCallback, arg);
    });
    if (rc != 0) {
      ++discoveryFailures_;
      finishLink(true, ScaleDisconnectReason::DISCOVERY_FAILED, rc);
    }
  }

  void selectProtocolAndDiscoverCccd() {
    protocol_ = nullptr;
    for (size_t index = 0; index < scaleProtocolCount(); ++index) {
      const ScaleProtocol *candidate = scaleProtocolAt(index);
      const ProtocolHandles &handles = protocolHandles_[index];
      const bool canSubscribe =
          (handles.readProperties &
           (BLE_GATT_CHR_PROP_NOTIFY | BLE_GATT_CHR_PROP_INDICATE)) != 0;
      const bool canWrite =
          (handles.writeProperties &
           (BLE_GATT_CHR_PROP_WRITE | BLE_GATT_CHR_PROP_WRITE_NO_RSP)) != 0;
      const bool nameAllowed =
          candidate != nullptr &&
          (!candidate->requireAdvertisedName ||
           scaleNameMatchesProtocol(name_, candidate));
      if (candidate != nullptr && handles.read != 0 && handles.write != 0 &&
          canSubscribe && canWrite && nameAllowed) {
        protocol_ = candidate;
        portENTER_CRITICAL(&mux_);
        readHandle_ = handles.read;
        portEXIT_CRITICAL(&mux_);
        readEndHandle_ = handles.readEnd;
        readProperties_ = handles.readProperties;
        writeHandle_ = handles.write;
        writeEndHandle_ = handles.writeEnd;
        writeProperties_ = handles.writeProperties;
        break;
      }
    }
    if (protocol_ == nullptr) {
      cooldownSelected(kUnsupportedCooldownMs);
      finishLink(true, ScaleDisconnectReason::UNSUPPORTED_SCALE,
                 BLE_HS_ENOENT);
      return;
    }
    cccdHandle_ = 0;
    if (readEndHandle_ <= readHandle_) {
      ++subscriptionFailures_;
      finishLink(true, ScaleDisconnectReason::SUBSCRIBE_FAILED,
                 BLE_HS_EINVAL);
      return;
    }
    enterState(State::DiscoveringDescriptors, BLE_DISCOVER_TIMEOUT_MS);
    const uint32_t gattOperationId = beginOperation(CallbackDomain::Gatt);
    const int rc = startProcedure(CallbackDomain::Gatt, gattOperationId, [&](void *arg) {
      return ble_gattc_disc_all_dscs(connectionHandle_, readHandle_, readEndHandle_,
                                     descriptorCallback, arg);
    });
    if (rc != 0) {
      ++subscriptionFailures_;
      finishLink(true, ScaleDisconnectReason::SUBSCRIBE_FAILED, rc);
    }
  }

  // Acaia documents that a scale can stay silent until the MTU is exchanged.
  void beginMtuExchange() {
    enterState(State::ExchangingMtu, BLE_DISCOVER_TIMEOUT_MS);
    const uint32_t gattOperationId = beginOperation(CallbackDomain::Gatt);
    const int rc = startProcedure(CallbackDomain::Gatt, gattOperationId, [&](void *arg) {
      return ble_gattc_exchange_mtu(connectionHandle_, mtuCallback, arg);
    });
    if (rc != 0) {
      scaleLogError("mtu", rc, "exchange not started");
      beginSubscription();
    }
  }

  void beginSubscription() {
    const uint16_t value =
        (readProperties_ & BLE_GATT_CHR_PROP_NOTIFY) != 0 ? 1 : 2;
    const uint8_t cccd[2] = {static_cast<uint8_t>(value & 0xff),
                             static_cast<uint8_t>(value >> 8)};
    enterState(State::Subscribing, BLE_OPERATION_TIMEOUT_MS);
    if (!submitWrite(cccdHandle_, cccd, sizeof(cccd),
                     WritePurpose::Subscribe,
                     value == 1 ? "enable_notify" : "enable_indicate", true)) {
      ++subscriptionFailures_;
      finishLink(true, lastRawStatus_ == BLE_HS_ENOMEM
                           ? ScaleDisconnectReason::MBUF_ALLOCATION_FAILED
                           : ScaleDisconnectReason::SUBSCRIBE_FAILED,
                 lastRawStatus_);
    }
  }

  void beginNextInitWrite() {
    if (protocol_ == nullptr || initWriteIndex_ >= protocol_->initWriteCount) {
      finishReady();
      return;
    }
    const ScalePayload &payload = protocol_->initWrites[initWriteIndex_];
    if (payload.data == nullptr || payload.length <= 0 ||
        payload.length > SCALE_MAX_COMMAND_LENGTH) {
      ++writeFailures_;
      finishLink(true, ScaleDisconnectReason::INITIALIZATION_WRITE_FAILED,
                 BLE_HS_EINVAL);
      return;
    }
    if (lmz() && initWriteIndex_ != 0) vTaskDelay(pdMS_TO_TICKS(kLmzIdentifyGapMs));
    const bool withResponse =
        (writeProperties_ & BLE_GATT_CHR_PROP_WRITE) != 0;
    // Each initialization transaction owns a fresh bounded deadline. This is
    // important for protocols with several writes: one slow/lost callback must
    // not inherit an already-expired deadline from the previous transaction.
    enterState(State::Initializing, BLE_OPERATION_TIMEOUT_MS);
    if (!submitWrite(writeHandle_, payload.data,
                     static_cast<uint16_t>(payload.length),
                     WritePurpose::Initialize, payload.label, withResponse)) {
      ++writeFailures_;
      finishLink(true, lastRawStatus_ == BLE_HS_ENOMEM
                           ? ScaleDisconnectReason::MBUF_ALLOCATION_FAILED
                           : ScaleDisconnectReason::INITIALIZATION_WRITE_FAILED,
                 lastRawStatus_);
      return;
    }
    if (!withResponse) {
      ++initWriteIndex_;
      beginNextInitWrite();
    }
  }

  bool submitWrite(uint16_t handle, const uint8_t *data, uint16_t length,
                   WritePurpose purpose, const char *label, bool withResponse,
                   const uint32_t *captureBoundary = nullptr) {
    if (connectionHandle_ == kInvalidHandle || handle == 0 || data == nullptr ||
        length == 0 || length > SCALE_MAX_COMMAND_LENGTH) {
      return false;
    }
    const bool terminalPowerOff =
        purpose == WritePurpose::Command &&
        activeCommand_ == static_cast<uint8_t>(ScaleOp::PowerOff);
    if (purpose != WritePurpose::Command) {
      logWriteTx(purpose, label, data, length, withResponse);
    }
    if (!withResponse) {
      const int rc = submitRadioProcedure(terminalPowerOff, [&] {
        return ble_gattc_write_no_rsp_flat(connectionHandle_, handle, data,
                                           length);
      }, captureBoundary);
      lastRawStatus_ = rc;
      if (rc == BLE_HS_ENOMEM) {
        portENTER_CRITICAL(&mux_);
        ++mbufFailures_;
        portEXIT_CRITICAL(&mux_);
      }
      return rc == 0;
    }
    const uint32_t gattOperationId = beginOperation(CallbackDomain::Gatt);
    portENTER_CRITICAL(&mux_);
    writePurpose_ = purpose;
    writeCompleted_ = false;
    writeInterrupted_ = false;
    writeResult_ = BLE_HS_EUNKNOWN;
    writeWaiter_ = purpose == WritePurpose::Command
                       ? xTaskGetCurrentTaskHandle()
                       : nullptr;
    portEXIT_CRITICAL(&mux_);
    const int rc = startProcedure(CallbackDomain::Gatt, gattOperationId, [&](void *arg) {
      return ble_gattc_write_flat(connectionHandle_, handle, data, length,
                                  writeCallback, arg);
    }, terminalPowerOff, captureBoundary);
    if (rc != 0) {
      portENTER_CRITICAL(&mux_);
      writePurpose_ = WritePurpose::None;
      writeWaiter_ = nullptr;
      gattOperationId_ = 0;
      portEXIT_CRITICAL(&mux_);
      lastRawStatus_ = rc;
      if (rc == BLE_HS_ENOMEM) {
        portENTER_CRITICAL(&mux_);
        ++mbufFailures_;
        portEXIT_CRITICAL(&mux_);
      }
      return false;
    }
    return true;
  }

  bool commandSubmissionAllowed(uint32_t commandGeneration) {
    bool allowed = false;
    portENTER_CRITICAL(&mux_);
    allowed = state_ == State::Ready && !pendingDisconnect_ &&
              generation_ == commandGeneration &&
              connectionHandle_ != kInvalidHandle && writeHandle_ != 0 &&
              !silenceActiveLocked(nowMs());
    portEXIT_CRITICAL(&mux_);
    return allowed;
  }

  // What is left of the protocol's minimum spacing before the next command.
  // The LMZ scale only spaces its timer commands, whatever was sent between.
  uint32_t commandSpacingMs(bool timer) const {
    if (protocol_ == nullptr || !lastCommandSubmitted_ || (lmz() && !timer)) return 0;
    const uint32_t interval = protocol_->features.minimumCommandIntervalMs;
    const uint32_t elapsed =
        elapsedMs(lmz() ? lastTimerCommandAtMs_ : lastCommandSubmittedAtMs_);
    return elapsed < interval ? interval - elapsed : 0;
  }

  bool waitForCommandInterval(uint32_t commandGeneration) {
    const bool timer = timerOp(static_cast<ScaleOp>(activeCommand_));
    while (const uint32_t remaining = commandSpacingMs(timer)) {
      service();
      if (!commandSubmissionAllowed(commandGeneration)) return false;
      vTaskDelay(pdMS_TO_TICKS(remaining < 10 ? remaining : 10));
    }
    service();
    return commandSubmissionAllowed(commandGeneration);
  }

  ScaleCommandResult writeCommand(const uint8_t *data, uint16_t length,
                                 const ScaleCommandAdmission *admission) {
    const uint32_t commandGeneration = generation_;
    const char *operation =
        scaleOpName(static_cast<ScaleOp>(activeCommand_));
    const bool withResponse =
        (writeProperties_ & BLE_GATT_CHR_PROP_WRITE) != 0;
    (void)xSemaphoreTake(writeSignal_, 0);
    const bool admitted = waitForCommandInterval(commandGeneration);
    uint32_t captureBoundary = 0;
    if (admitted && admission != nullptr && admission->approve != nullptr &&
        !admission->approve(admission->context, captureBoundary))
      return ScaleCommandResult::Deferred;
    const bool referenceWrite = activeCommand_ == static_cast<uint8_t>(ScaleOp::Tare) ||
        activeCommand_ == static_cast<uint8_t>(ScaleOp::CombinedTareStart);
    const bool terminalPowerOff =
        activeCommand_ == static_cast<uint8_t>(ScaleOp::PowerOff);
    if (admitted && terminalPowerOff) {
      armCommunicationSilence(SilenceTrigger::PowerOff, commandGeneration);
    }
    const uint32_t previousSubmittedAtMs = lastCommandSubmittedAtMs_;
    const bool submitted = admitted &&
        submitWrite(writeHandle_, data, length, WritePurpose::Command,
                    operation, withResponse,
                    admission != nullptr && referenceWrite ? &captureBoundary : nullptr);
    if (admitted && !submitted && admission != nullptr && lastRawStatus_ == BLE_HS_EAGAIN)
      return ScaleCommandResult::Deferred;
    uint32_t gapMs = 0;
    if (submitted) {
      lastCommandSubmittedAtMs_ = nowMs();
      gapMs = lastCommandSubmitted_
                  ? lastCommandSubmittedAtMs_ - previousSubmittedAtMs : 0;
      logWriteTx(WritePurpose::Command, operation, data, length, withResponse);
      lastCommandSubmitted_ = true;
      if (lmz() && timerOp(static_cast<ScaleOp>(activeCommand_))) {
        ++timerCommands_;
        lastTimerCommandAtMs_ = lastCommandSubmittedAtMs_;
      }
    }
    bool completed = false;
    bool interrupted = false;
    int result = submitted ? 0 : lastRawStatus_;
    if (submitted && withResponse) {
      const uint32_t startedAt = nowMs();
      for (;;) {
        portENTER_CRITICAL(&mux_);
        completed = writeCompleted_;
        interrupted = writeInterrupted_;
        result = writeResult_;
        portEXIT_CRITICAL(&mux_);
        const uint32_t elapsed = elapsedMs(startedAt);
        if (completed || interrupted || elapsed >= BLE_OPERATION_TIMEOUT_MS ||
            !openBrewByWeightBleRuntimeReady() ||
            syncGeneration_ != openBrewByWeightBleRuntimeSyncGeneration()) break;
        // Only the operation predicate completes a write. A delayed signal
        // from an older callback cannot shorten or extend its deadline.
        const uint32_t remaining = BLE_OPERATION_TIMEOUT_MS - elapsed;
        (void)xSemaphoreTake(writeSignal_, pdMS_TO_TICKS(remaining < 10 ? remaining : 10));
      }
      if (!completed && !interrupted) result = BLE_HS_ETIMEOUT;
    }
    portENTER_CRITICAL(&mux_);
    writePurpose_ = WritePurpose::None;
    writeWaiter_ = nullptr;
    gattOperationId_ = 0;
    portEXIT_CRITICAL(&mux_);

    // Drain authoritative GAP/reset evidence before classifying a command
    // failure. service() retains its original reason and performs one cleanup.
    service();
    const bool linkSurvived = generation_ == commandGeneration && isLinkUp();
    if (submitted && result == 0 && !interrupted && linkSurvived) {
      scaleLogInfo(kBleLog, "command done op=%s gen=%lu submitted=1 result=ok raw=0 elapsed_ms=%lu gap_ms=%lu",
                   operation, static_cast<unsigned long>(commandGeneration),
                   static_cast<unsigned long>(elapsedMs(commandStartedAt_)),
                   static_cast<unsigned long>(gapMs));
      return ScaleCommandResult::Ok;
    }
    if (!linkSurvived) result = diagnostics_.disconnectStatus;
    ++writeFailures_;
    ++diagnostics_.commandFailureSequence;
    diagnostics_.commandFailureAtMs = nowMs();
    diagnostics_.commandElapsedMs = elapsedMs(commandStartedAt_);
    diagnostics_.commandStatus = result;
    diagnostics_.command = activeCommand_;
    lastRawStatus_ = result;

    // These submission errors mean this command was not accepted. ATT Error
    // Responses complete the procedure; invalid handles still require fresh
    // discovery. Unknown errors and unresolved timeouts remain fail-closed.
    const bool rejectedLocally = !submitted &&
        (result == BLE_HS_EBUSY || result == BLE_HS_EAGAIN || result == BLE_HS_ENOMEM);
    const bool rejectedByPeer = completed &&
        result > BLE_HS_ERR_ATT_BASE && result < BLE_HS_ERR_HCI_BASE &&
        result != BLE_HS_ATT_ERR(0x01) && result != BLE_HS_ATT_ERR(0x0a) &&
        result != BLE_HS_ATT_ERR(0x12);
    if (linkSurvived && !rejectedLocally && !rejectedByPeer) {
      finishLink(true, result == BLE_HS_ENOMEM
                           ? ScaleDisconnectReason::MBUF_ALLOCATION_FAILED
                           : ScaleDisconnectReason::COMMAND_WRITE_FAILED, result);
      diagnostics_.commandStatus = diagnostics_.disconnectStatus;
    } else if (linkSurvived) {
      scaleLogError(operation, result, "command rejected");
    }
    scaleLogInfo(kBleLog, "command done op=%s gen=%lu submitted=%u result=failed raw=%ld elapsed_ms=%lu gap_ms=%lu",
                 operation, static_cast<unsigned long>(commandGeneration),
                 submitted ? 1U : 0U,
                 static_cast<long>(diagnostics_.commandStatus),
                 static_cast<unsigned long>(elapsedMs(commandStartedAt_)),
                 static_cast<unsigned long>(gapMs));
    return ScaleCommandResult::WriteFailed;
  }

  const ScaleModelSupport *modelSupport() const {
    return state_ == State::Ready ? scaleModelSupport(protocol_, model()) : nullptr;
  }

  // Starts one GATT procedure of the mode channel and returns at once. Only
  // one is ever in flight: NimBLE always ends it, and drops a link whose
  // scale left it unanswered for 30 s.
  template <typename Start>
  int startModeProcedure(Start start) {
    portENTER_CRITICAL(&mux_);
    const uint32_t id = nextOperationIdLocked();
    modeOperationId_ = id;
    modeStatus_ = 0;
    portEXIT_CRITICAL(&mux_);
    const int rc = startProcedure(CallbackDomain::Gatt, id, start);
    if (rc != 0) {
      portENTER_CRITICAL(&mux_);
      modeOperationId_ = 0;
      portEXIT_CRITICAL(&mux_);
      scaleLogError("mode", rc, "scale mode request not sent");
    }
    return rc;
  }

  // One step per call towards hearing the replies. A step that fails is
  // logged and ends the attempt: replies may still come with the weights.
  bool modeChannelReady(const ScaleModeControl &control) {
    portENTER_CRITICAL(&mux_);
    const bool busy = modeOperationId_ != 0;
    const int status = modeStatus_;
    modeStatus_ = 0;
    portEXIT_CRITICAL(&mux_);
    if (busy) return false;
    const bool finding = modeChannel_ == ModeChannel::FindingDescriptor;
    if (!finding || status != BLE_HS_EDONE) scaleLogError("mode", status, "scale mode request failed");
    if (modeChannel_ == ModeChannel::Open) return true;
    const uint8_t notify = writeProperties_ & (BLE_GATT_CHR_PROP_NOTIFY | BLE_GATT_CHR_PROP_INDICATE);
    if (modeChannel_ == ModeChannel::Closed && notify != 0 && writeEndHandle_ > writeHandle_ &&
        control.repliesOnWriteCharacteristic) {
      modeChannel_ = ModeChannel::FindingDescriptor;
      modeCccdHandle_ = 0;
      (void)startModeProcedure([&](void *arg) {
        return ble_gattc_disc_all_dscs(connectionHandle_, writeHandle_, writeEndHandle_,
                                       modeDescriptorCallback, arg);
      });
      return false;
    }
    if (finding && modeCccdHandle_ != 0) {
      modeChannel_ = ModeChannel::Subscribing;
      const uint8_t cccd[2] = {
          static_cast<uint8_t>((notify & BLE_GATT_CHR_PROP_NOTIFY) != 0 ? 1 : 2), 0};
      portENTER_CRITICAL(&mux_);
      modeHandle_ = writeHandle_;
      portEXIT_CRITICAL(&mux_);
      logWriteTx(WritePurpose::Subscribe, "mode_replies", cccd, sizeof(cccd), true);
      (void)startModeProcedure([&](void *arg) {
        return ble_gattc_write_flat(connectionHandle_, modeCccdHandle_, cccd, sizeof(cccd),
                                    modeWriteCallback, arg);
      });
      return false;
    }
    if (modeChannel_ != ModeChannel::Subscribing) {
      scaleLogInfo(kBleLog, "scale mode channel has no notifications props=%02X",
                   static_cast<unsigned>(writeProperties_));
    }
    modeChannel_ = ModeChannel::Open;
    return true;
  }

  // Unlike writeCommand(), neither waits for the spacing or the ACK nor
  // treats a failure as a broken link.
  ScaleCommandResult sendModeFrame(const ScaleModeControl &control, const ScalePayload &frame,
                                   const ScaleCommandAdmission *admission) {
    if (closedCommandGeneration_ == generation_) return ScaleCommandResult::NotConnected;
    if (!modeChannelReady(control) || commandSpacingMs(false) != 0) return ScaleCommandResult::Deferred;
    uint32_t captureBoundary = 0;
    if (admission != nullptr && !admission->approve(admission->context, captureBoundary)) {
      return ScaleCommandResult::Deferred;
    }
    const auto length = static_cast<uint16_t>(frame.length);
    const bool withResponse = (writeProperties_ & BLE_GATT_CHR_PROP_WRITE) != 0;
    const int rc = withResponse
        ? startModeProcedure([&](void *arg) {
            return ble_gattc_write_flat(connectionHandle_, writeHandle_, frame.data, length,
                                        modeWriteCallback, arg);
          })
        : submitRadioProcedure(false, [&] {
            return ble_gattc_write_no_rsp_flat(connectionHandle_, writeHandle_, frame.data, length);
          });
    if (rc != 0) {
      if (!withResponse) scaleLogError("mode", rc, "scale mode request not sent");
      return ScaleCommandResult::WriteFailed;
    }
    lastCommandSubmitted_ = true;
    lastCommandSubmittedAtMs_ = nowMs();
    logWriteTx(WritePurpose::Command, frame.label, frame.data, length, withResponse,
               admission == nullptr);  // Only a change is worth a line by itself.
    return ScaleCommandResult::Ok;
  }

  void drainModeFrames() {
    ModeFrame frame = {};
    for (;;) {
      portENTER_CRITICAL(&mux_);
      const bool present = modeFrames_.pop(frame);
      const int status = modeChannel_ == ModeChannel::Open && modeOperationId_ == 0 ? modeStatus_ : 0;
      if (status != 0) modeStatus_ = 0;
      portEXIT_CRITICAL(&mux_);
      scaleLogError("mode", status, "scale mode request failed");
      if (!present) return;
      if (!takeModeReply(frame.data, frame.length, frame.receivedAtMs, "write") &&
          modeOtherFrames_ < kModeOtherFramesLogged) {
        ++modeOtherFrames_;
        logModeFrame("other", "write", frame.data, frame.length);
      }
    }
  }

  // True when the frame was a reply about the mode, on whichever channel.
  bool takeModeReply(const uint8_t *data, uint8_t length, uint32_t receivedAtMs,
                     const char *channel) {
    const ScaleModelSupport *const support = modelSupport();
    const ScaleModeReply reply = support == nullptr
        ? ScaleModeReply::None
        : support->modeControl.parseReply(data, length, &modeReport_);
    if (reply == ScaleModeReply::None) return false;
    if (reply == ScaleModeReply::Mode) {
      ++modeReport_.sequence;
      modeReport_.receivedAtMs = receivedAtMs;
      if (modeReport_.mode < support->catalog.modeCount &&
          !support->catalog.modes[modeReport_.mode].automatic) {
        modeReport_.automaticBusy = false;
      }
    } else if (reply == ScaleModeReply::Automatic) {
      ++modeReport_.automaticEvents;
    }
    logModeFrame(reply == ScaleModeReply::Mode        ? "mode"
                 : reply == ScaleModeReply::Automatic ? "automatic" : "firmware",
                 channel, data, length);
    return true;
  }

  static void logModeFrame(const char *kind, const char *channel, const uint8_t *data,
                           uint8_t length) {
    char bytes[SCALE_MAX_FRAME_LENGTH * 2 + 1] = {};
    for (uint8_t index = 0; index < length; ++index) {
      snprintf(bytes + index * 2, 3, "%02X", static_cast<unsigned>(data[index]));
    }
    scaleLogDebug(kBleLog, "ble rx %s channel=%s bytes=%s", kind, channel, bytes);
  }

  void finishReady() {
    enterState(State::Ready);
    connectedAt_ = nowMs();
    identifiedAt_ = connectedAt_;
    lastCommandSubmitted_ = false;
    timerCommands_ = 0;
    scaleTimerTenths_ = kNoScaleTimer;
    weightDifferenceLogged_ = false;
    if (lmz() || acaia()) {
      scaleLogInfo(kBleLog, "%s ready name=%s mtu=%u props=%02X/%02X%s", protocol_->id,
                   name_, static_cast<unsigned>(ble_att_mtu(connectionHandle_)),
                   static_cast<unsigned>(readProperties_),
                   static_cast<unsigned>(writeProperties_),
                   lmz() ? " (untested scale)" : "");
    }
    portENTER_CRITICAL(&mux_);
    timing_.readyMs = connectedAt_;
    timing_.recordedFlags |= ScaleBleTimingReady;
    portEXIT_CRITICAL(&mux_);
    const uint16_t heartbeatPeriod =
        protocol_ != nullptr && protocol_->features.heartbeatPeriodMs != 0
            ? protocol_->features.heartbeatPeriodMs
            : HEARTBEAT_PERIOD_MS;
    lastHeartbeat_ = connectedAt_ - heartbeatPeriod;
    hasValidPacket_ = hasWeightPacket_ = false;
    portENTER_CRITICAL(&mux_);
    invalidNotificationStreak_ = 0;
    portEXIT_CRITICAL(&mux_);
    hasTimer_ = false;
    currentTimerMs_ = 0;
    lastTimerPacket_ = 0;
    battery_ = {};
    modeChannel_ = ModeChannel::Closed;
    modeReport_ = {};
    scaleFirmwareAsked_ = false;
    modeOtherFrames_ = 0;
    if (successfulConnections_ != 0) {
      ++reconnects_;
    }
    ++successfulConnections_;
    portENTER_CRITICAL(&mux_);
    if (timing_.has(ScaleBleTimingFirstCompatibleAdvertisement)) {
      lastAdvertisementToConnectMs_ =
          timing_.connectIssuedMs - timing_.firstCompatibleAdvertisementMs;
      lastAdvertisementToReadyMs_ =
          timing_.readyMs - timing_.firstCompatibleAdvertisementMs;
    }
    portEXIT_CRITICAL(&mux_);
    if (debug_) {
      scaleLogDebug(kScaleLog, "ready: %s @ %s", protocolName(), address_);
    }
  }

  void cooldownSelected(uint32_t cooldownMs) {
    if (!identityPresent_) {
      return;
    }
    portENTER_CRITICAL(&advertMux_);
    negativeCache_.insert(peerKey(selectedAddress_), nowMs(), cooldownMs);
    portEXIT_CRITICAL(&advertMux_);
    ++negativeCacheInsertions_;
  }

  bool finishLink(bool terminatePeer, ScaleDisconnectReason reason,
                  int32_t rawStatus) {
    if (reason == ScaleDisconnectReason::HOST_RESET) {
      portENTER_CRITICAL(&mux_);
      linkCleanupOperation_ = 0;
      linkCleanupGapReceived_ = false;
      cleanupDisconnectDuringSubmit_ = false;
      portEXIT_CRITICAL(&mux_);
    }
    if (!lifecycleActive_) {
      if (state_ == State::Backoff &&
          (reason == ScaleDisconnectReason::USER_REQUEST ||
           reason == ScaleDisconnectReason::HOST_RESET)) {
        backoff_.reset();
        enterState(State::Idle);
      } else if (state_ != State::Idle && state_ != State::Backoff) {
        enterState(State::Idle);
      }
      if (reason != ScaleDisconnectReason::NONE) {
        lastReason_ = reason;
        lastRawStatus_ = rawStatus;
      }
      ++duplicateCleanups_;
      return false;
    }
    const State previous = state_;
    const uint32_t finishedGeneration = generation_;
    const bool silenceWasActive = communicationSilenced();
    lifecycleActive_ = false;
    backoffScanActive_ = false;
    invalidateGeneration(reason, rawStatus, terminatePeer);
    enterState(State::Idle);
    ++cleanupCount_;
    if (reason != ScaleDisconnectReason::NONE) {
      lastReason_ = reason;
      lastRawStatus_ = rawStatus;
      ++diagnostics_.disconnectSequence;
      diagnostics_.disconnectAtMs = nowMs();
      diagnostics_.disconnectGeneration = finishedGeneration;
      diagnostics_.disconnectStatus = rawStatus;
      diagnostics_.teardownStatus = 0;
      diagnostics_.disconnectReason = static_cast<uint8_t>(reason);
      diagnostics_.disconnectCommand = activeCommand_;
      diagnostics_.disconnectCommandElapsedMs =
          activeCommand_ == 0xff ? 0 : elapsedMs(commandStartedAt_);
      const bool gapLoss = reason == ScaleDisconnectReason::REMOTE_DISCONNECTED ||
          reason == ScaleDisconnectReason::SUPERVISION_TIMEOUT ||
          reason == ScaleDisconnectReason::CONNECTION_FAILED_TO_ESTABLISH;
      diagnostics_.disconnectOrigin = reason == ScaleDisconnectReason::HOST_RESET
          ? ScaleBleDisconnectOrigin::HostReset
          : (gapLoss ? ScaleBleDisconnectOrigin::Gap : ScaleBleDisconnectOrigin::Local);
      const char *operation = "discover";
      if (previous == State::Ready) {
        operation = activeCommand_ == 0xff ? "link"
                                        : scaleOpName(static_cast<ScaleOp>(activeCommand_));
      } else if (previous == State::Scanning || previous == State::Backoff) {
        operation = "scan";
      } else if (previous == State::Connecting ||
                 previous == State::CancelPending || previous == State::Settling) {
        operation = "connect";
      } else if (previous == State::Subscribing) {
        operation = "subscribe";
      } else if (previous == State::ExchangingMtu) {
        operation = "mtu";
      } else if (previous == State::Initializing) {
        operation = "initialize";
      }
      // An idle link closed by the scale itself (user or power off) is routine.
      const bool scaleClosedIdleLink = previous == State::Ready &&
          activeCommand_ == 0xff && (rawStatus == BLE_HS_HCI_ERR(0x13) ||
                                     rawStatus == BLE_HS_HCI_ERR(0x15));
      // The API reason stays REMOTE_DISCONNECTED (power-off automations rely
      // on it); only the log names the HCI power-off code precisely.
      const bool scalePoweredOff =
          reason == ScaleDisconnectReason::REMOTE_DISCONNECTED &&
          rawStatus == BLE_HS_HCI_ERR(0x15);
      scaleLogError(operation, rawStatus,
                    scalePoweredOff ? "scale powered off"
                                    : disconnectReasonName(reason),
                    diagnostics_.disconnectOrigin, scaleClosedIdleLink);
    }
    // Generation is invalidated before touching NimBLE. A cancellation can
    // synchronously or asynchronously surface a callback, but neither may
    // reacquire ownership after this point.
    int teardownStatus = 0;
    if (!silenceWasActive &&
        (previous == State::Scanning || previous == State::CancelPending ||
         previous == State::Settling || previous == State::Backoff)) {
      // A search that waits for its turn has no discovery to cancel.
      if (!scanWaiting_) teardownStatus = cancelDiscovery();
      scanWaiting_ = false;
      releaseTurn();
    } else if (!silenceWasActive && previous == State::Connecting &&
               !connectComplete_) {
      teardownStatus = submitRadioProcedure(
          false, [] { return ble_gap_conn_cancel(); });
    }
    noteTeardownResult(teardownStatus);
    (void)reconcileLinkCleanup();
    protocol_ = nullptr;
    writeHandle_ = 0;
    cccdHandle_ = 0;
    readEndHandle_ = 0;
    readProperties_ = 0;
    writeProperties_ = 0;
    scanStartedAt_ = 0;
    connectStartedAt_ = 0;
    connectedAt_ = 0;
    lastPacket_ = 0;
    packetPeriod_ = 0;
    lastHeartbeat_ = 0;
    hasValidPacket_ = hasWeightPacket_ = false;
    consecutiveRejectedPackets_ = 0;
    hasTimer_ = false;
    currentTimerMs_ = 0;
    lastTimerPacket_ = 0;
    battery_ = {};
    streamLength_ = 0;
    memset(frameShapes_, 0, sizeof(frameShapes_));
    TaskHandle_t waiterToWake = nullptr;
    portENTER_CRITICAL(&mux_);
    invalidNotificationStreak_ = 0;
    criticalEvents_.clear();
    controlEvents_.clear();
    candidatePending_ = false;
    rxHead_ = rxTail_ = rxCount_ = 0;
    writePurpose_ = WritePurpose::None;
    waiterToWake = writeWaiter_;
    if (waiterToWake != nullptr) {
      writeResult_ = rawStatus;
      writeInterrupted_ = true;
    }
    writeWaiter_ = nullptr;
    eventOverflowed_ = false;
    criticalOverflowed_ = false;
    rxOverflowed_ = false;
    mbufFailed_ = false;
    invalidNotificationStream_ = false;
    portEXIT_CRITICAL(&mux_);
    if (waiterToWake != nullptr && waiterToWake != xTaskGetCurrentTaskHandle()) {
      xSemaphoreGive(writeSignal_);
    }
    const bool retryable = reason != ScaleDisconnectReason::NONE &&
                           reason != ScaleDisconnectReason::USER_REQUEST &&
                           reason != ScaleDisconnectReason::UNSUPPORTED_SCALE &&
                           reason != ScaleDisconnectReason::HOST_RESET;
    if (retryable) {
      backoff_.addEntropy(static_cast<uint32_t>(selectedAddress_.val[0]) |
                          generation_ << 8);
      const uint32_t delayMs = backoff_.schedule(nowMs());
      ++backoffCount_;
      // A peer whose connection fails three times in a row rests, so its
      // advertisements stop starting attempts that hold the radio. Unlike the
      // backoff, the count leaves out lost working links; both restart at
      // the first weight.
      if (previous != State::Ready && previous != State::Scanning &&
          previous != State::Backoff) {
        if (failedConnects_ < kFailedConnectCooldownAttempts) ++failedConnects_;
        if (failedConnects_ == kFailedConnectCooldownAttempts) {
          cooldownSelected(kFailedConnectCooldownMs);
        }
      }
      if (reason == ScaleDisconnectReason::SCAN_START_FAILED || communicationSilenced() ||
          linkCleanupPending()) {
        backoffScanActive_ = false;
        enterState(State::Backoff, delayMs);
      } else {
        (void)beginConfiguredScan(false, State::Backoff, delayMs);
      }
    } else {
      backoff_.reset();
    }
    if (debug_ && reason != ScaleDisconnectReason::NONE) {
      scaleLogDebug(kBleLog, "link finished: %s raw=%ld gen=%lu",
                    disconnectReasonName(reason), static_cast<long>(rawStatus),
                    static_cast<unsigned long>(finishedGeneration));
    }
    return true;
  }

  bool linkCleanupPending() const {
    portENTER_CRITICAL(&mux_);
    const bool pending = linkCleanupOperation_ != 0;
    portEXIT_CRITICAL(&mux_);
    return pending;
  }

  bool reconcileLinkCleanup() {
    portENTER_CRITICAL(&mux_);
    const uint32_t operation = linkCleanupOperation_;
    const uint32_t runtimeGeneration = linkCleanupSyncGeneration_;
    const uint16_t handle = linkCleanupHandle_;
    const bool terminate = linkCleanupTerminate_;
    const bool gapReceived = linkCleanupGapReceived_;
    const int32_t gapStatus = linkCleanupGapStatus_;
    const uint32_t gapAtMs = linkCleanupGapAtMs_;
    if (gapReceived) {
      linkCleanupOperation_ = 0;
      linkCleanupGapReceived_ = false;
    }
    portEXIT_CRITICAL(&mux_);
    if (gapReceived) {
      scaleLogInfo(kBleLog, "ble teardown complete raw=%ld at_ms=%lu",
                   static_cast<long>(gapStatus), static_cast<unsigned long>(gapAtMs));
      return true;
    }
    if (operation == 0) return false;
    // Keep the sole cleanup slot until GAP acknowledges it. No new scan/link
    // may overwrite it, even if a host callback outlives the quiet interval.
    if (terminate && !communicationSilenced() && openBrewByWeightBleRuntimeReady() &&
        runtimeGeneration == openBrewByWeightBleRuntimeSyncGeneration()) {
      const int rc = submitRadioProcedure(false, [&] {
        if (runtimeGeneration != openBrewByWeightBleRuntimeSyncGeneration() ||
            !openBrewByWeightBleRuntimeReady()) return BLE_HS_ENOTSYNCED;
        return ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
      });
      portENTER_CRITICAL(&mux_);
      if (linkCleanupOperation_ == operation && !linkCleanupGapReceived_) {
        if (rc == 0 || rc == BLE_HS_EALREADY) linkCleanupTerminate_ = false;
        if (rc == BLE_HS_ENOTCONN) {
          abandonedLinkOperation_ = operation;
          linkCleanupOperation_ = 0;
        }
        armCommunicationSilenceLocked(SilenceTrigger::LocalDisconnect, nowMs());
      }
      portEXIT_CRITICAL(&mux_);
      noteTeardownResult(rc);
    }
    return true;
  }

  void noteTeardownResult(int status) {
    // A completed/no-longer-active GAP procedure is the expected race with a
    // remote disconnect. Any other error is retained for diagnostics while
    // the already-invalidated generation keeps the client fail-closed.
    if (status == 0 || status == BLE_HS_EALREADY) return;
    ++teardownFailures_;
    diagnostics_.teardownStatus = status;
    scaleLogError("teardown", status, "cleanup failed");
  }

  void clearScanData() {
    portENTER_CRITICAL(&advertMux_);
    memset(candidates_, 0, sizeof(candidates_));
    candidateSequence_ = 0;
    portEXIT_CRITICAL(&advertMux_);
    identityPresent_ = false;
    portENTER_CRITICAL(&mux_);
    seenPending_ = false;
    memset(seenAddress_, 0, sizeof(seenAddress_));
    seenName_[0] = '\0';
    candidateQueued_ = false;
    candidatePending_ = false;
    portEXIT_CRITICAL(&mux_);
  }

  uint32_t maxPacketPeriodMs() const {
    return protocol_ != nullptr && protocol_->features.maxPacketSilenceMs != 0
               ? protocol_->features.maxPacketSilenceMs
               : MAX_PACKET_PERIOD_MS;
  }

  bool supportedPacketLength(int length) const {
    return protocol_ != nullptr && protocol_->supportedPacketLength != nullptr &&
           protocol_->supportedPacketLength(length);
  }

  void rejectPacket() {
    bool rejectStream = false;
    portENTER_CRITICAL(&mux_);
    ++rejectedPackets_;
    ++consecutiveRejectedPackets_;
    rejectStream =
        consecutiveRejectedPackets_ >= MAX_CONSECUTIVE_REJECTED_PACKETS;
    portEXIT_CRITICAL(&mux_);
    if (rejectStream) {
      finishLink(true, ScaleDisconnectReason::INVALID_PACKET_STREAM,
                 BLE_HS_EBADDATA);
    }
  }

  // The client lives in PSRAM placement storage, but its spinlocks stay in
  // internal RAM: IDF serialises every PSRAM spinlock through one emulated
  // compare-and-set lock. One client exists, so class-wide locks are
  // equivalent to per-object ones. mux_ guards what is annotated below. The
  // client task owns the rest: NimBLE callbacks only read it under mux_, or
  // fill the discovery results of the operation in flight, which that task
  // reads once the operation's completion event arrives.
  static inline portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  static inline portMUX_TYPE advertMux_ = portMUX_INITIALIZER_UNLOCKED;
  State state_ = State::Idle;
  bool acquisitionHeld_ OBBW_GUARDED_BY(mux_) = false, acquisitionScanning_ OBBW_GUARDED_BY(mux_) = false;
  uint32_t acquisitionAbsenceMs_ OBBW_GUARDED_BY(mux_) = 0, acquisitionPollAtMs_ OBBW_GUARDED_BY(mux_) = 0;
  bool debug_ = false;
  bool callbackOwner_ = false;
  bool lifecycleActive_ = false;
  uint32_t generation_ = 0;
  uint32_t operationId_ OBBW_GUARDED_BY(mux_) = 0;
  uint32_t scanOperationId_ = 0;
  uint32_t linkOperationId_ = 0;
  uint32_t linkCleanupOperation_ OBBW_GUARDED_BY(mux_) = 0;
  // The link operation NimBLE no longer knew a link for at termination; with
  // CONN_REATTEMPT it can still report a reconnected one.
  uint32_t abandonedLinkOperation_ OBBW_GUARDED_BY(mux_) = 0;
  uint32_t linkCleanupSyncGeneration_ OBBW_GUARDED_BY(mux_) = 0;
  uint16_t linkCleanupHandle_ OBBW_GUARDED_BY(mux_) = kInvalidHandle;
  bool linkCleanupTerminate_ OBBW_GUARDED_BY(mux_) = false;
  bool cleanupDisconnectDuringSubmit_ OBBW_GUARDED_BY(mux_) = false;
  bool linkCleanupGapReceived_ OBBW_GUARDED_BY(mux_) = false;
  int32_t linkCleanupGapStatus_ OBBW_GUARDED_BY(mux_) = 0;
  uint32_t linkCleanupGapAtMs_ OBBW_GUARDED_BY(mux_) = 0;
  bool connectComplete_ = false;
  uint32_t gattOperationId_ = 0;
  CallbackContext *scanContext_ = nullptr;
  uint32_t scanContextOperation_ = 0;
  uint32_t syncGeneration_ = 0;
  uint32_t stateEnteredAtMs_ = 0;
  uint32_t stateTimeoutMs_ = 0;
  bool stateDeadlineArmed_ = false;
  int32_t lastRawStatus_ = 0;
  ScaleDisconnectReason lastReason_ = ScaleDisconnectReason::NONE;
  ScaleBleDiagnostics diagnostics_ = {};
  uint32_t commandStartedAt_ = 0;
  uint8_t activeCommand_ = 0xff;
  uint32_t radioSilenceStartedAtMs_ OBBW_GUARDED_BY(mux_) = 0;
  uint32_t powerOffSilenceGeneration_ OBBW_GUARDED_BY(mux_) = 0;
  bool radioSilenceArmed_ OBBW_GUARDED_BY(mux_) = false;
  bool radioSubmitActive_ OBBW_GUARDED_BY(mux_) = false;

  NimbleFixedRing<Event, kCriticalEventCount> criticalEvents_ OBBW_GUARDED_BY(mux_);
  NimbleFixedRing<Event, kEventCount> controlEvents_ OBBW_GUARDED_BY(mux_);
  Event candidateMailbox_ OBBW_GUARDED_BY(mux_) = {};
  bool candidatePending_ OBBW_GUARDED_BY(mux_) = false;
  bool criticalOverflowed_ OBBW_GUARDED_BY(mux_) = false;
  bool eventOverflowed_ OBBW_GUARDED_BY(mux_) = false;
  uint32_t staleCallbacks_ OBBW_GUARDED_BY(mux_) = 0;
  uint32_t teardownFailures_ = 0;

  Candidate candidates_[kCandidateCount] OBBW_GUARDED_BY(advertMux_) = {};
  NimbleNegativeCache negativeCache_;
  NimbleBackoffPolicy backoff_;
  bool backoffScanActive_ = false;
  bool scanWaiting_ = false;  // The search has no radio turn yet.
  std::atomic<BleLease> radioTurn_{0};  // Returned from host callbacks too.
  uint32_t candidateSequence_ OBBW_GUARDED_BY(advertMux_) = 0;
  uint32_t advertisementsSeen_ OBBW_GUARDED_BY(mux_) = 0;
  uint32_t compatibleAdvertisements_ OBBW_GUARDED_BY(mux_) = 0;
  uint32_t discardedAdvertisements_ OBBW_GUARDED_BY(mux_) = 0;
  uint32_t malformedAdvertisements_ OBBW_GUARDED_BY(mux_) = 0;
  uint32_t scanResponses_ OBBW_GUARDED_BY(mux_) = 0;
  uint32_t negativeCacheHits_ OBBW_GUARDED_BY(mux_) = 0;
  uint32_t negativeCacheInsertions_ = 0;
  uint32_t scanStarts_ = 0;
  uint32_t scanCancels_ = 0;
  uint32_t scanRestarts_ = 0;
  bool candidateQueued_ OBBW_GUARDED_BY(mux_) = false;
  ble_addr_t selectedAddress_ = {};
  uint8_t filterAddress_[6] OBBW_GUARDED_BY(mux_) = {};
  bool filterPresent_ = false;
  bool scanAddressFilter_ = false;
  uint16_t scanInterval_ = 0;
  uint16_t scanWindow_ = 0;
  uint32_t scanStartedAt_ = 0;
  bool seenPending_ OBBW_GUARDED_BY(mux_) = false;
  uint8_t seenAddress_[6] OBBW_GUARDED_BY(mux_) = {};
  char seenName_[SCALE_NAME_CAPACITY] OBBW_GUARDED_BY(mux_) = {};

  ServiceRange services_[kServiceCount] = {};
  size_t serviceCount_ = 0;
  size_t serviceIndex_ = 0;
  bool serviceOverflowed_ = false;
  ProtocolHandles protocolHandles_[kProtocolCapacity] = {};
  const ScaleProtocol *protocol_ = nullptr;
  uint16_t connectionHandle_ = kInvalidHandle;
  uint16_t readHandle_ = 0;
  uint16_t readEndHandle_ = 0;
  uint16_t writeHandle_ = 0;
  uint16_t cccdHandle_ = 0;
  uint8_t readProperties_ = 0;
  uint8_t writeProperties_ = 0;
  uint16_t writeEndHandle_ = 0;
  // The mode channel: written by the client task, except what mux_ guards.
  uint16_t modeHandle_ OBBW_GUARDED_BY(mux_) = 0;
  uint16_t modeCccdHandle_ = 0;  // Discovery result, read once it has ended.
  ModeChannel modeChannel_ = ModeChannel::Closed;
  bool scaleFirmwareAsked_ = false;
  uint8_t modeOtherFrames_ = 0;
  uint32_t modeOperationId_ OBBW_GUARDED_BY(mux_) = 0;
  int modeStatus_ OBBW_GUARDED_BY(mux_) = 0;
  NimbleFixedRing<ModeFrame, kModeFrameCount> modeFrames_ OBBW_GUARDED_BY(mux_);
  ScaleModeReport modeReport_ = {};
  size_t initWriteIndex_ = 0;
  uint8_t connectAttempts_ = 0;
  uint32_t connectAttemptsTotal_ = 0;
  uint32_t connectionFailures_ = 0;
  uint32_t discoveryFailures_ = 0;
  uint32_t subscriptionFailures_ = 0;
  uint32_t writeFailures_ = 0;
  uint32_t connectStartedAt_ = 0;

  WritePurpose writePurpose_ OBBW_GUARDED_BY(mux_) = WritePurpose::None;
  StaticSemaphore_t writeSignalStorage_ = {};
  SemaphoreHandle_t writeSignal_ = nullptr;
  TaskHandle_t writeWaiter_ OBBW_GUARDED_BY(mux_) = nullptr;
  bool writeCompleted_ OBBW_GUARDED_BY(mux_) = false;
  bool writeInterrupted_ OBBW_GUARDED_BY(mux_) = false;
  bool pendingDisconnect_ OBBW_GUARDED_BY(mux_) = false;
  int32_t pendingDisconnectStatus_ OBBW_GUARDED_BY(mux_) = 0;
  int writeResult_ OBBW_GUARDED_BY(mux_) = 0;
  bool lastCommandSubmitted_ = false;
  uint32_t lastCommandSubmittedAtMs_ = 0;
  uint32_t lastTimerCommandAtMs_ = 0;
  uint8_t timerCommands_ = 0;  // Counter the LMZ timer commands carry.
  // An Acaia's own timer in tenths, and whether a weight difference was
  // logged. They fill the padding after timerCommands_: the client does not grow.
  bool weightDifferenceLogged_ = false;
  uint16_t scaleTimerTenths_ = 0;
  uint32_t closedCommandGeneration_ = 0;

  RxFrame rxFrames_[kRxFrameCount] OBBW_GUARDED_BY(mux_) = {};
  size_t rxHead_ OBBW_GUARDED_BY(mux_) = 0;
  size_t rxTail_ OBBW_GUARDED_BY(mux_) = 0;
  uint16_t rxCount_ OBBW_GUARDED_BY(mux_) = 0;
  uint16_t rxHighWater_ OBBW_GUARDED_BY(mux_) = 0;
  uint32_t rxDrops_ OBBW_GUARDED_BY(mux_) = 0;
  bool rxOverflowed_ OBBW_GUARDED_BY(mux_) = false;
  bool mbufFailed_ OBBW_GUARDED_BY(mux_) = false;
  bool invalidNotificationStream_ OBBW_GUARDED_BY(mux_) = false;
  bool linkParamsPending_ OBBW_GUARDED_BY(mux_) = false;
  uint16_t peerIntervalUnits_ OBBW_GUARDED_BY(mux_) = 0;
  uint8_t invalidNotificationStreak_ OBBW_GUARDED_BY(mux_) = 0;
  uint32_t mbufFailures_ OBBW_GUARDED_BY(mux_) = 0;

  // Owned by the client task: the LMZ byte stream and its log samples.
  uint8_t stream_[SCALE_MAX_FRAME_LENGTH + MAX_BLE_PACKET_LENGTH] = {};
  uint8_t streamLength_ = 0;
  FrameOrigin streamOrigin_ = {};
  uint32_t frameShapes_[12] = {};

  bool identityPresent_ = false;
  char address_[SCALE_MAC_CAPACITY] OBBW_GUARDED_BY(mux_) = {};
  char name_[SCALE_NAME_CAPACITY] = {};
  ScaleBleTimingSnapshot timing_ OBBW_GUARDED_BY(mux_) = {};
  uint32_t connectedAt_ = 0;
  uint32_t identifiedAt_ = 0;  // Last LMZ identify, to repeat it unanswered.
  uint32_t lastHeartbeat_ = 0;
  uint32_t lastPacket_ = 0;
  uint32_t packetPeriod_ = 0;
  uint32_t lastTimerPacket_ = 0;
  uint32_t lastWeightPacket_ = 0;
  uint32_t currentTimerMs_ = 0;
  ScaleWeightSample currentWeightSample_ = {};
  ScaleBatteryReading battery_ = {};
  uint32_t notificationSequence_ OBBW_GUARDED_BY(mux_) = 0;
  uint32_t rejectedPackets_ OBBW_GUARDED_BY(mux_) = 0;
  uint8_t consecutiveRejectedPackets_ = 0;
  uint32_t reconnects_ = 0;
  uint32_t successfulConnections_ = 0;
  uint32_t cleanupCount_ = 0;
  uint32_t duplicateCleanups_ = 0;
  uint32_t backoffCount_ = 0;
  uint8_t failedConnects_ = 0;
  uint32_t lastAdvertisementToConnectMs_ OBBW_GUARDED_BY(mux_) = 0;
  uint32_t lastAdvertisementToReadyMs_ OBBW_GUARDED_BY(mux_) = 0;
  uint32_t lastAdvertisementToFirstWeightMs_ OBBW_GUARDED_BY(mux_) = 0;
  uint32_t lastReadyToFirstWeightMs_ OBBW_GUARDED_BY(mux_) = 0;
  bool hasValidPacket_ = false;
  bool hasWeightPacket_ = false;
  bool hasTimer_ = false;
};

NimbleScaleClient &clientFromStorage(void *storage) {
  return *reinterpret_cast<NimbleScaleClient *>(storage);
}

// Placement storage keeps the facade free of NimBLE types, fixed-size, and
// allocation-free. EXT_RAM_BSS_ATTR parks it in PSRAM on IDF builds that
// allow external BSS, reclaiming the DRAM block; host-test builds compile the
// attribute away and keep the storage in DRAM, larger for 64-bit pointers.
#if !defined(ESPRESSO_SCALE_BLE_HOST_TEST)
alignas(8) EXT_RAM_BSS_ATTR uint8_t g_clientStorage[3664];
#else
alignas(8) uint8_t g_clientStorage[3840];
#endif

}  // namespace

EspressoScaleBLE::EspressoScaleBLE(bool debug) {
  static_assert(sizeof(NimbleScaleClient) <= sizeof(g_clientStorage),
                "increase fixed NimBLE client storage");
  static_assert(alignof(NimbleScaleClient) <= 8,
                "NimBLE client storage alignment is insufficient");
  new (g_clientStorage) NimbleScaleClient(debug);
}

EspressoScaleBLE::~EspressoScaleBLE() {
  clientFromStorage(g_clientStorage).~NimbleScaleClient();
}

bool EspressoScaleBLE::startScan(const char *mac, bool forceRestart,
                                 uint16_t interval, uint16_t window,
                                 bool addressScan) {
  return clientFromStorage(g_clientStorage)
      .startScan(mac, forceRestart, interval, window, addressScan);
}

bool EspressoScaleBLE::pollScan() {
  return clientFromStorage(g_clientStorage).poll();
}

bool EspressoScaleBLE::isScanning() const {
  return clientFromStorage(g_clientStorage).isScanning();
}

bool EspressoScaleBLE::isConnecting() const {
  return clientFromStorage(g_clientStorage).isConnecting();
}

void EspressoScaleBLE::disconnect() {
  clientFromStorage(g_clientStorage).disconnect();
}

ScaleCommandResult EspressoScaleBLE::tare(const ScaleCommandAdmission *admission) {
  return clientFromStorage(g_clientStorage).writeOp(ScaleOp::Tare, 0, admission);
}

ScaleCommandResult EspressoScaleBLE::startTimer(const ScaleCommandAdmission *admission) {
  return clientFromStorage(g_clientStorage).writeOp(ScaleOp::StartTimer, 0, admission);
}

ScaleCommandResult EspressoScaleBLE::stopTimer(const ScaleCommandAdmission *admission) {
  return clientFromStorage(g_clientStorage).writeOp(ScaleOp::StopTimer, 0, admission);
}

ScaleCommandResult EspressoScaleBLE::resetTimer(const ScaleCommandAdmission *admission) {
  return clientFromStorage(g_clientStorage).writeOp(ScaleOp::ResetTimer, 0, admission);
}

ScaleCommandResult EspressoScaleBLE::tareStartTimer(const ScaleCommandAdmission *admission) {
  if (!supportsTareStartTimer()) {
    return ScaleCommandResult::Unsupported;
  }
  return clientFromStorage(g_clientStorage)
      .writeOp(ScaleOp::CombinedTareStart, 0, admission);
}

uint32_t EspressoScaleBLE::timerSpacingRemainingMs() const {
  return clientFromStorage(g_clientStorage).timerSpacingRemainingMs();
}

bool EspressoScaleBLE::supportsTareStartTimer() const {
  return features().has(ScaleFeatureCombinedTareStart);
}

ScaleCommandResult EspressoScaleBLE::beepWithoutStateChange(const ScaleCommandAdmission *admission) {
  return setBeepLevel(1, admission);
}

ScaleCommandResult EspressoScaleBLE::setBeepLevel(uint8_t level, const ScaleCommandAdmission *admission) {
  const ScaleFeatureSet available = features();
  if (!available.has(ScaleFeatureVolume) &&
      !available.has(ScaleFeatureIndependentBeep)) {
    return ScaleCommandResult::Unsupported;
  }
  if (level > available.volumeMax) {
    return ScaleCommandResult::InvalidArgument;
  }
  return clientFromStorage(g_clientStorage)
      .writeOp(ScaleOp::SetVolume, level, admission);
}

ScaleCommandResult EspressoScaleBLE::heartbeat() {
  NimbleScaleClient &client = clientFromStorage(g_clientStorage);
  if (!client.features().has(ScaleFeatureHeartbeat)) {
    return ScaleCommandResult::Unsupported;
  }
  return client.writeOp(ScaleOp::Heartbeat);
}

ScaleCommandResult EspressoScaleBLE::resetAutoOff() {
  NimbleScaleClient &client = clientFromStorage(g_clientStorage);
  if (!client.features().has(ScaleFeatureAutoOffReset)) {
    return ScaleCommandResult::Unsupported;
  }
  return client.writeOp(ScaleOp::ResetAutoOff);
}

ScaleCommandResult EspressoScaleBLE::powerOff() {
  if (!supportsPowerOff()) {
    return ScaleCommandResult::Unsupported;
  }
  return clientFromStorage(g_clientStorage).writeOp(ScaleOp::PowerOff);
}

bool EspressoScaleBLE::supportsPowerOff() {
  return isConnected() && features().has(ScaleFeaturePowerOff);
}

ScaleCommandResult EspressoScaleBLE::requestMode() {
  return clientFromStorage(g_clientStorage).requestMode();
}

ScaleCommandResult EspressoScaleBLE::selectMode(uint8_t mode,
                                                const ScaleCommandAdmission *admission) {
  return clientFromStorage(g_clientStorage).selectMode(mode, admission);
}

ScaleModeReport EspressoScaleBLE::modeReport() const {
  return clientFromStorage(g_clientStorage).modeReport();
}

ScaleWeightSample EspressoScaleBLE::getWeightSample() const {
  return clientFromStorage(g_clientStorage).weightSample();
}

uint32_t EspressoScaleBLE::notificationSequence() const {
  return clientFromStorage(g_clientStorage).notificationSequence();
}

ScaleBatteryReading EspressoScaleBLE::battery() const {
  return clientFromStorage(g_clientStorage).battery();
}

bool EspressoScaleBLE::hasTimer() const {
  return clientFromStorage(g_clientStorage).hasTimer();
}

uint32_t EspressoScaleBLE::getTimerMs() const {
  return clientFromStorage(g_clientStorage).timerMs();
}

uint32_t EspressoScaleBLE::lastTimerAgeMs() const {
  return clientFromStorage(g_clientStorage).timerAgeMs();
}

bool EspressoScaleBLE::heartbeatRequired() const {
  return clientFromStorage(g_clientStorage).heartbeatRequired();
}

bool EspressoScaleBLE::isConnected() {
  return clientFromStorage(g_clientStorage).isConnected();
}

bool EspressoScaleBLE::isLinkUp() const {
  return clientFromStorage(g_clientStorage).isLinkUp();
}

bool EspressoScaleBLE::communicationSilenced() const {
  return clientFromStorage(g_clientStorage).communicationSilenced();
}


bool EspressoScaleBLE::newWeightAvailable() {
  return clientFromStorage(g_clientStorage).newWeightAvailable();
}

void EspressoScaleBLE::setDroppedFrameObserver(ScaleDroppedFrameObserver observer) {
  g_droppedFrameObserver = observer;
}

void EspressoScaleBLE::setAcquisitionObserver(void (*observer)(bool, uint32_t)) {
  g_acquisitionObserver = observer;
}

void EspressoScaleBLE::setFrameQueuedObserver(void (*observer)()) {
  g_frameQueuedObserver = observer;
}

void EspressoScaleBLE::setLinkParamsObserver(void (*observer)(uint16_t, uint16_t)) {
  g_linkParamsObserver = observer;
}

ScaleFeatureSet EspressoScaleBLE::features() const {
  return clientFromStorage(g_clientStorage).features();
}

ScaleModel EspressoScaleBLE::model() const {
  return clientFromStorage(g_clientStorage).model();
}

const ScaleCatalog *EspressoScaleBLE::catalog() const {
  return clientFromStorage(g_clientStorage).catalog();
}

const char *EspressoScaleBLE::connectedProtocolName() const {
  return clientFromStorage(g_clientStorage).protocolName();
}

ScaleStockTones EspressoScaleBLE::stockTones() const {
  return clientFromStorage(g_clientStorage).stockTones();
}

const char *EspressoScaleBLE::address() const {
  return clientFromStorage(g_clientStorage).address();
}

const char *EspressoScaleBLE::localName() const {
  return clientFromStorage(g_clientStorage).name();
}

bool EspressoScaleBLE::isDirectedScan() const {
  return clientFromStorage(g_clientStorage).directedScan();
}

bool EspressoScaleBLE::takeSeenAdvertisement(char *macOut, size_t macCapacity,
                                             char *nameOut,
                                             size_t nameCapacity) {
  return clientFromStorage(g_clientStorage)
      .takeSeenAdvertisement(macOut, macCapacity, nameOut, nameCapacity);
}

ScaleDisconnectReason EspressoScaleBLE::lastDisconnectReason() const {
  return clientFromStorage(g_clientStorage).lastReason();
}

const char *EspressoScaleBLE::lastDisconnectReasonName() const {
  return disconnectReasonName(lastDisconnectReason());
}

uint8_t EspressoScaleBLE::connectAttemptCount() const {
  return clientFromStorage(g_clientStorage).connectAttempts();
}

uint8_t EspressoScaleBLE::connectStepId() const {
  return clientFromStorage(g_clientStorage).stateId();
}

uint32_t EspressoScaleBLE::rejectedPacketCount() const {
  return clientFromStorage(g_clientStorage).rejectedPackets();
}

uint32_t EspressoScaleBLE::reconnectCount() const {
  return clientFromStorage(g_clientStorage).reconnects();
}

int32_t EspressoScaleBLE::lastBackendStatus() const {
  return clientFromStorage(g_clientStorage).lastRawStatus();
}

ScaleBleDiagnostics EspressoScaleBLE::diagnostics() const {
  return clientFromStorage(g_clientStorage).diagnostics();
}

ScaleBleBackendHealth EspressoScaleBLE::backendHealth() const {
  return clientFromStorage(g_clientStorage).health();
}

int EspressoScaleBLE::linkRssi() {
  return clientFromStorage(g_clientStorage).rssi();
}
