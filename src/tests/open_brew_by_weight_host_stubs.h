#ifndef OPEN_BREW_BY_WEIGHT_HOST_STUBS_H
#define OPEN_BREW_BY_WEIGHT_HOST_STUBS_H

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <mutex>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>
#include "../../libraries/EspressoScaleBLE/src/ScaleBleTypes.h"
#include "../../libraries/EspressoScaleBLE/src/ScaleProtocol.h"

constexpr uint8_t LOW = 0;
constexpr uint8_t HIGH = 1;
enum PinMode : uint8_t { INPUT_PULLUP = 2, OUTPUT = 3 };
constexpr int pdTRUE = 1;
constexpr int pdFALSE = 0;
constexpr int pdPASS = 1;
constexpr int tskIDLE_PRIORITY = 0;
constexpr uint32_t portMAX_DELAY = UINT32_MAX;
constexpr int ESP_OK = 0;
constexpr int ESP_ERR_INVALID_STATE = -2;
constexpr int ESP_ERR_TIMEOUT = 0x107;
constexpr int ESP_TIMER_TASK = 0;

using String = std::string;
using TickType_t = uint32_t;
using TaskHandle_t = void *;
using BaseType_t = int;
using UBaseType_t = unsigned;
// ESP-IDF critical sections exclude other threads and permit owner reentry.
using portMUX_TYPE = std::recursive_mutex;

#define portMUX_INITIALIZER_UNLOCKED {}
#define pdMS_TO_TICKS(ms) (ms)

// Match libraries/EspressoScaleBLE/src/EspressoScaleBLE.h so openBrewByWeight.cpp can
// static_assert GAP connect vs the 5 s task watchdog in host builds, and so
// scan-intensity HCI presets see the same interval/window.
#ifndef BLE_CONNECT_TIMEOUT_MS
#define BLE_CONNECT_TIMEOUT_MS 2000UL
#endif
#ifndef BLE_DISCOVER_TIMEOUT_MS
#define BLE_DISCOVER_TIMEOUT_MS 3000UL
#endif
#ifndef BLE_SCAN_RELAXED_INTERVAL
#define BLE_SCAN_RELAXED_INTERVAL 0x00B8
#endif
#ifndef BLE_SCAN_RELAXED_WINDOW
#define BLE_SCAN_RELAXED_WINDOW 0x002E
#endif
#ifndef BLE_SCAN_BALANCED_INTERVAL
#define BLE_SCAN_BALANCED_INTERVAL 0x0064
#endif
#ifndef BLE_SCAN_BALANCED_WINDOW
#define BLE_SCAN_BALANCED_WINDOW 0x0032
#endif
#ifndef BLE_SCAN_AGGRESSIVE_INTERVAL
#define BLE_SCAN_AGGRESSIVE_INTERVAL 0x0020
#endif
#ifndef BLE_SCAN_AGGRESSIVE_WINDOW
#define BLE_SCAN_AGGRESSIVE_WINDOW 0x0020
#endif
#ifndef SCALE_DISCONNECT_SILENCE_MS
#define SCALE_DISCONNECT_SILENCE_MS 3000UL
#endif

#include "../../libraries/EspressoScaleBLE/src/ScaleFeatures.h"

inline uint32_t hostMillis = 0;
inline std::array<int, 64> hostPinLevel = {};
inline std::array<int, 64> hostPinMode = {};
inline size_t hostRelayOpenWrites = 0;
inline size_t hostRelayClosedWrites = 0;
inline int hostTrackedRelayPin = -1;
inline int hostTrackedRelayOpenLevel = LOW;
inline int hostTrackedRelayClosedLevel = HIGH;
inline bool hostTaskWatchdogOperationsSucceed = true;
inline bool hostTaskWatchdogConfigured = false;
inline size_t hostTaskWatchdogSubscriptions = 0;
inline size_t hostTaskWatchdogFeeds = 0;
inline bool hostGptimerCreateSucceeds = true;
inline bool hostGptimerArmSucceeds = true;
inline void (*hostCircuitArmBeforeCommitHook)() = nullptr;
inline uint32_t hostSafetyResetReasonCode = 1;
inline bool hostSafetyResetReasonUnsafe = false;
inline bool hostSafetyResetReasonPowerOn = true;
inline const char *hostSystemAbortDetails = nullptr;
inline void esp_system_abort(const char *details) { hostSystemAbortDetails = details; }

inline uint32_t millis() {
  return hostMillis;
}

inline int64_t esp_timer_get_time() { return static_cast<int64_t>(hostMillis) * 1000; }

inline uint32_t micros() {
  return hostMillis * 1000U;
}

inline void pinMode(uint8_t pin, PinMode mode) {
  hostPinMode.at(pin) = mode;
}

inline int digitalRead(uint8_t pin) {
  return hostPinLevel.at(pin);
}

inline void digitalWrite(uint8_t pin, uint8_t level) {
  hostPinLevel.at(pin) = level;
  if (pin == hostTrackedRelayPin) {
    if (level == hostTrackedRelayOpenLevel) {
      ++hostRelayOpenWrites;
    } else if (level == hostTrackedRelayClosedLevel) {
      ++hostRelayClosedWrites;
    }
  }
}

inline size_t hostLedcAttachCalls = 0;
inline uint32_t hostLedcLastFreq = 0;
inline bool hostLedcInverted = false;
inline int hostLedcPin = -1;

enum ledc_mode_t { LEDC_LOW_SPEED_MODE };
enum ledc_timer_t { LEDC_TIMER_0 };
enum ledc_channel_t { LEDC_CHANNEL_0 };
enum ledc_timer_bit_t { LEDC_TIMER_10_BIT = 10 };
enum ledc_clk_cfg_t { LEDC_AUTO_CLK };
struct ledc_timer_config_t {
  ledc_mode_t speed_mode;
  ledc_timer_bit_t duty_resolution;
  ledc_timer_t timer_num;
  uint32_t freq_hz;
  ledc_clk_cfg_t clk_cfg;
};
struct ledc_channel_config_t {
  int gpio_num;
  ledc_mode_t speed_mode;
  ledc_channel_t channel;
  ledc_timer_t timer_sel;
  struct {
    bool output_invert;
  } flags;
};

inline int ledc_timer_config(const ledc_timer_config_t *) { return ESP_OK; }

// Pin levels model the sounding state; inversion is tracked separately.
inline int ledc_channel_config(const ledc_channel_config_t *channel) {
  ++hostLedcAttachCalls;
  hostLedcPin = channel->gpio_num;
  hostLedcInverted = channel->flags.output_invert;
  pinMode(static_cast<uint8_t>(hostLedcPin), OUTPUT);
  digitalWrite(static_cast<uint8_t>(hostLedcPin), LOW);
  return ESP_OK;
}

inline int ledc_set_freq(ledc_mode_t, ledc_timer_t, uint32_t freq) {
  hostLedcLastFreq = freq;
  return ESP_OK;
}

inline int ledc_set_duty(ledc_mode_t, ledc_channel_t, uint32_t duty) {
  if (duty == 0) hostLedcLastFreq = 0;
  digitalWrite(static_cast<uint8_t>(hostLedcPin), duty > 0 ? HIGH : LOW);
  return ESP_OK;
}

inline int ledc_update_duty(ledc_mode_t, ledc_channel_t) { return ESP_OK; }

inline uint32_t cpuFrequencyMhz() { return 80; }

inline int hostBtEnableError = ESP_OK, hostBtDisableError = ESP_OK;
inline bool hostBtSleeping = false;
inline unsigned hostBtWakeRequests = 0, hostBtDisableCalls = 0;
inline int esp_bt_sleep_enable() { return hostBtEnableError; }
inline int esp_bt_sleep_disable() {
  ++hostBtDisableCalls;
  return hostBtDisableError;
}
inline bool esp_bt_controller_is_sleeping() { return hostBtSleeping; }
inline void esp_bt_controller_wakeup_request() { ++hostBtWakeRequests; }

inline uint32_t hostTaskYieldCalls = 0;
inline uint32_t hostTaskNotifyGiveCalls = 0;

inline void vTaskDelay(TickType_t ticks) { (void)ticks; }
inline void taskYIELD() { ++hostTaskYieldCalls; }
inline BaseType_t xTaskNotifyGive(TaskHandle_t task) {
  if (task != nullptr) ++hostTaskNotifyGiveCalls;
  return task != nullptr ? pdTRUE : pdFALSE;
}
inline uint32_t ulTaskNotifyTake(BaseType_t clearOnExit, TickType_t waitTicks) {
  (void)clearOnExit;
  (void)waitTicks;
  return 0;
}
inline void portENTER_CRITICAL(portMUX_TYPE *mux) { mux->lock(); }
inline void portEXIT_CRITICAL(portMUX_TYPE *mux) { mux->unlock(); }
inline void portENTER_CRITICAL_ISR(portMUX_TYPE *mux) { mux->lock(); }
inline void portEXIT_CRITICAL_ISR(portMUX_TYPE *mux) { mux->unlock(); }

#define IRAM_ATTR

class HostSerial {
 public:
  std::string rx;
  std::string tx;
  size_t rxIndex = 0;
  size_t beginCalls = 0;

  void begin() {
    ++beginCalls;
  }

  void reset() {
    rx.clear();
    tx.clear();
    rxIndex = 0;
    beginCalls = 0;
  }

  void inject(const char *text) {
    if (text != nullptr) {
      rx.append(text);
    }
  }

  int available() const {
    return rxIndex < rx.size() ? static_cast<int>(rx.size() - rxIndex) : 0;
  }

  int read() {
    if (rxIndex >= rx.size()) {
      return -1;
    }
    return static_cast<unsigned char>(rx[rxIndex++]);
  }

  template <typename T>
  void print(const T &value) {
    std::ostringstream stream;
    stream << value;
    tx += stream.str();
  }

  template <typename T>
  void println(const T &value) {
    print(value);
    tx += '\n';
  }

  void print(double value, int digits) {
    std::ostringstream stream;
    stream.setf(std::ios::fixed, std::ios::floatfield);
    stream.precision(digits < 0 ? 2 : digits);
    stream << value;
    tx += stream.str();
  }

  void print(float value, int digits) {
    print(static_cast<double>(value), digits);
  }

  void println(double value, int digits) {
    print(value, digits);
    tx += '\n';
  }

  void println(float value, int digits) {
    println(static_cast<double>(value), digits);
  }

  void println() { tx += '\n'; }
};

inline HostSerial Serial;

class HostBLE {
 public:
  bool begin() { return beginSucceeds; }
  void poll() {}
  void poll(unsigned long timeout) { (void)timeout; }
  void setTimeout(unsigned long timeout) { configuredTimeoutMs = timeout; }
  void setScanParameters(uint16_t interval, uint16_t window) {
    (void)interval;
    (void)window;
  }
  void setAdvertisingInterval(uint16_t interval) { (void)interval; }

  bool beginSucceeds = true;
  unsigned long configuredTimeoutMs = 0;
};

inline HostBLE BLE;

constexpr size_t SCALE_MAC_CAPACITY = 18;
constexpr size_t SCALE_NAME_CAPACITY = 32;
constexpr size_t ACAIA_MAC_CAPACITY = SCALE_MAC_CAPACITY;
constexpr size_t ACAIA_NAME_CAPACITY = SCALE_NAME_CAPACITY;
#ifndef SCALE_LINK_RSSI_UNAVAILABLE
#define SCALE_LINK_RSSI_UNAVAILABLE 127
#endif

enum class ScaleDisconnectReason : uint8_t {
  NONE,
  USER_REQUEST,
  SCAN_START_FAILED,
  SCAN_TIMEOUT,
  CONNECT_FAILED,
  DISCOVERY_FAILED,
  UNSUPPORTED_SCALE,
  SUBSCRIBE_FAILED,
  INITIALIZATION_WRITE_FAILED,
  REMOTE_DISCONNECTED,
  FIRST_PACKET_TIMEOUT,
  PACKET_TIMEOUT,
  INVALID_PACKET_STREAM,
  COMMAND_WRITE_FAILED,
  SUPERVISION_TIMEOUT,
  CONNECTION_FAILED_TO_ESTABLISH,
  RX_QUEUE_OVERFLOW,
  EVENT_QUEUE_OVERFLOW,
  HOST_RESET,
  OPERATION_TIMEOUT,
  MBUF_ALLOCATION_FAILED
};

inline ScaleFeatureSet hostGenericScaleFeatures() {
  ScaleFeatureSet features = scaleFeatureSetNone();
  features.flags = ScaleFeatureWeight | ScaleFeatureTare |
                   ScaleFeatureStartTimer | ScaleFeatureStopTimer |
                   ScaleFeatureResetTimer | ScaleFeatureCombinedTareStart |
                   ScaleFeatureIndependentBeep | ScaleFeatureVolume |
                   ScaleFeatureCommandAudibleFeedback;
  features.volumeMax = 5;
  features.maxPacketSilenceMs = 8000;
  return features;
}

struct ScaleWeightSample {
  float weightG = 0.0f;
  uint32_t receivedAtMs = 0;
  uint32_t captureSequence = 0;
  bool flowRateValid = false;
  float flowRateGps = 0.0f;
};

enum class ScaleFrameDropReason : uint8_t { Stale, UnsupportedLength, Undecodable };

struct ScaleDroppedFrame {
  const uint8_t *data = nullptr;
  uint32_t generation = 0;
  uint32_t captureSequence = 0;
  uint32_t receivedAtMs = 0;
  uint16_t length = 0;
  ScaleFrameDropReason reason = ScaleFrameDropReason::Undecodable;
  bool weightDecoded = false;
  float weightG = 0.0f;
};

using ScaleDroppedFrameObserver = void (*)(const ScaleDroppedFrame &);

// A Bookoo that obeys or ignores each command by its mode, as BooKoo documents
// it, and speaks through the library's own encoder and parser. Until one is
// set up, the fake scale always obeys.
struct HostBookoo {
  const ScaleModelSupport *support = nullptr;
  bool ultra = false;
  uint16_t firmware = 401;
  uint8_t mode = 0;            // As the scale numbers them.
  uint8_t submodes[2] = {1, 1};  // Ultra flow and ratio: 1 manual, 2 automatic.
  uint8_t visible = 7;
  bool silent = false;     // Never answers.
  bool stubborn = false;   // Ignores every change.
  bool measuring = false;  // An automatic measurement left idle.
  bool timerRunning = false;
  uint32_t timerMs = 0;

  bool automatic() const {
    return ultra ? mode != 0 && submodes[mode - 1] == 2 : mode == 2;
  }
  void timer(ScaleOp op) {
    if (op == ScaleOp::StopTimer) timerRunning = false;
    if (automatic() || mode != 1 || op == ScaleOp::StopTimer) return;
    timerRunning = true;
    timerMs = 0;
  }
  void select(const uint8_t *command) {
    if (stubborn || measuring || (visible >> command[3] & 1U) == 0) return;
    mode = command[3];
    if (ultra && mode != 0) submodes[mode - 1] = command[4] == 2 ? 2 : 1;
  }
  static std::vector<uint8_t> frame(std::vector<uint8_t> bytes) {
    uint8_t sum = 0;
    for (const uint8_t byte : bytes) sum ^= byte;
    bytes.push_back(sum);
    return bytes;
  }
  std::vector<uint8_t> firmwareReply() const {
    return frame({3, 0x0c, static_cast<uint8_t>(firmware >> 8), static_cast<uint8_t>(firmware), 0});
  }
  std::vector<uint8_t> modeReply() const {
    return frame({3, 0x0e, mode, visible, submodes[0], submodes[1]});
  }
  std::vector<uint8_t> automaticEvent(uint8_t step) {
    measuring = step < 3;
    std::vector<uint8_t> bytes = {3, 0x0d, step};
    bytes.resize(19);
    return frame(bytes);
  }
};

class EspressoScaleBLE {
 public:
  void setAcquisitionObserver(void (*)(bool, uint32_t)) {}
  void setFrameQueuedObserver(void (*)()) {}
  void setLinkParamsObserver(void (*)(uint16_t, uint16_t)) {}
 public:
  explicit EspressoScaleBLE(bool debug) { (void)debug; }

  bool init(const char *mac = nullptr) {
    (void)mac;
    scanning = false;
    return connected;
  }
  bool startScan(const char *mac = nullptr, bool forceRestart = false,
                 uint16_t interval = BLE_SCAN_BALANCED_INTERVAL,
                 uint16_t window = BLE_SCAN_BALANCED_WINDOW,
                 bool addressScan = false) {
    lastForceRestart = forceRestart;
    lastScanInterval = interval;
    lastScanWindow = window;
    const bool directed = mac != nullptr && mac[0] != '\0';
    const bool wantAddressScan = directed && addressScan;
    if (scanning && !connected) {
      const bool sameFilter =
          directed ? (directedScan &&
                      strncmp(lastStartScanMac, mac,
                              sizeof(lastStartScanMac)) == 0)
                   : !directedScan;
      const bool sameHci = lastAppliedScanInterval == interval &&
                           lastAppliedScanWindow == window;
      const bool sameScanKind = lastAppliedAddressScan == wantAddressScan;
      if (sameFilter && sameHci && sameScanKind && !forceRestart) {
        return true;
      }
    }
    ++startScanCalls;
    lastAppliedScanInterval = interval;
    lastAppliedScanWindow = window;
    lastAppliedAddressScan = wantAddressScan;
    lastAddressScan = wantAddressScan;
    if (directed) {
      strncpy(lastStartScanMac, mac, sizeof(lastStartScanMac) - 1);
      lastStartScanMac[sizeof(lastStartScanMac) - 1] = '\0';
      directedScan = true;
    } else {
      lastStartScanMac[0] = '\0';
      directedScan = false;
    }
    if (!startScanSucceeds) {
      scanning = false;
      directedScan = false;
      lastAddressScan = false;
      disconnectReason = ScaleDisconnectReason::SCAN_START_FAILED;
      return false;
    }
    if (connected) {
      scanning = false;
      directedScan = false;
      lastAddressScan = false;
      return false;
    }
    scanning = true;
    return true;
  }
  bool pollScan() {
    if (connected) {
      scanning = false;
      directedScan = false;
      connecting = false;
      return true;
    }
    if (connecting) {
      if (pollScanConnects) {
        connected = true;
        connecting = false;
        scanning = false;
        directedScan = false;
        return true;
      }
      if (pollScanFailsConnect) {
        connecting = false;
        scanning = false;
        directedScan = false;
        return false;
      }
      return false;
    }
    if (!scanning) {
      return false;
    }
    if (pollScanConnects) {
      connecting = true;
      scanning = false;
      if (pollScanStepsToConnect <= 1) {
        connected = true;
        connecting = false;
        directedScan = false;
        return true;
      }
      --pollScanStepsToConnect;
      return false;
    }
    return false;
  }
  bool isScanning() const { return scanning; }
  bool isConnecting() const { return connecting; }
  bool isDirectedScan() const { return scanning && directedScan; }
  bool takeSeenAdvertisement(char *macOut, size_t macCapacity, char *nameOut,
                             size_t nameCapacity) {
    if (!seenPending) {
      return false;
    }
    if (macOut != nullptr && macCapacity > 0) {
      strncpy(macOut, seenMac, macCapacity - 1);
      macOut[macCapacity - 1] = '\0';
    }
    if (nameOut != nullptr && nameCapacity > 0) {
      strncpy(nameOut, seenName, nameCapacity - 1);
      nameOut[nameCapacity - 1] = '\0';
    }
    seenPending = false;
    return true;
  }
  const char *address() const {
    return connected ? connectedAddress : "";
  }
  const char *localName() const {
    return connected ? connectedLocalName : "";
  }
  ScaleCommandResult tare(const ScaleCommandAdmission *admission = nullptr) {
    if (!approveCommand(admission)) return ScaleCommandResult::Deferred;
    if (duringTareWrite) duringTareWrite();
    commandLog.push_back("tare");
    ++tareCalls;
    return runCommand(tareSucceeds);
  }
  ScaleCommandResult startTimer(const ScaleCommandAdmission *admission = nullptr) {
    if (!approveCommand(admission)) return ScaleCommandResult::Deferred;
    commandLog.push_back("startTimer");
    ++startTimerCalls;
    bookoo.timer(ScaleOp::StartTimer);
    return runCommand(startTimerSucceeds);
  }
  ScaleCommandResult stopTimer(const ScaleCommandAdmission *admission = nullptr) {
    if (!approveCommand(admission)) return ScaleCommandResult::Deferred;
    commandLog.push_back("stopTimer");
    ++stopTimerCalls;
    bookoo.timer(ScaleOp::StopTimer);
    return runCommand(stopTimerSucceeds);
  }
  ScaleCommandResult resetTimer(const ScaleCommandAdmission *admission = nullptr) {
    if (!approveCommand(admission)) return ScaleCommandResult::Deferred;
    commandLog.push_back("resetTimer");
    ++resetTimerCalls;
    return runCommand(resetTimerSucceeds);
  }
  uint32_t timerSpacingRemainingMs() { return timerSpacingPolls == 0 ? 0 : timerSpacingPolls--; }
  ScaleCommandResult tareStartTimer(const ScaleCommandAdmission *admission = nullptr) {
    if (features().has(ScaleFeatureCombinedTareStart) && !approveCommand(admission))
      return ScaleCommandResult::Deferred;
    commandLog.push_back("tareStartTimer");
    ++tareStartTimerCalls;
    if (!connected) {
      return ScaleCommandResult::NotConnected;
    }
    if (!features().has(ScaleFeatureCombinedTareStart)) {
      return ScaleCommandResult::Unsupported;
    }
    if (!tareStartTimerSucceeds) {
      return ScaleCommandResult::WriteFailed;
    }
    bookoo.timer(ScaleOp::CombinedTareStart);
    return runCommand(true);
  }
  bool supportsTareStartTimer() const {
    return features().has(ScaleFeatureCombinedTareStart);
  }
  ScaleCommandResult beepWithoutStateChange(const ScaleCommandAdmission *admission = nullptr) {
    if (!approveCommand(admission)) return ScaleCommandResult::Deferred;
    commandLog.push_back("beepWithoutStateChange");
    ++beepCalls;
    if (!features().has(ScaleFeatureIndependentBeep)) {
      return ScaleCommandResult::Unsupported;
    }
    return runCommand(beepSucceeds);
  }
  ScaleCommandResult setBeepLevel(uint8_t level, const ScaleCommandAdmission *admission = nullptr) {
    if (!features().has(ScaleFeatureVolume) &&
        !features().has(ScaleFeatureIndependentBeep)) {
      return ScaleCommandResult::Unsupported;
    }
    if (level > features().volumeMax) {
      return ScaleCommandResult::InvalidArgument;
    }
    if (!approveCommand(admission)) return ScaleCommandResult::Deferred;
    commandLog.push_back(std::string("setBeepLevel:") + std::to_string(level));
    lastBeepLevel = level;
    ++setBeepLevelCalls;
    return runCommand(beepSucceeds);
  }
  ScaleCommandResult heartbeat() {
    commandLog.push_back("heartbeat");
    ++heartbeatCalls;
    if (heartbeatFailureKeepsLink && connected && !heartbeatSucceeds) {
      return ScaleCommandResult::WriteFailed;
    }
    return runCommand(heartbeatSucceeds);
  }
  ScaleCommandResult resetAutoOff() {
    commandLog.push_back("resetAutoOff");
    if (!features().has(ScaleFeatureAutoOffReset)) {
      return ScaleCommandResult::Unsupported;
    }
    if (connected && !resetAutoOffSucceeds) return ScaleCommandResult::WriteFailed;
    return runCommand(true);
  }
  ScaleCommandResult requestMode() {
    commandLog.push_back("requestMode");
    if (bookoo.support != nullptr && !bookoo.silent) {
      hostModeFrame(bookoo.firmwareReply());
      hostModeFrame(bookoo.modeReply());
    }
    return modeRequestResult;
  }
  ScaleCommandResult selectMode(uint8_t mode, const ScaleCommandAdmission *admission) {
    uint8_t command[SCALE_MAX_COMMAND_LENGTH] = {};
    int length = 0;
    if (bookoo.support != nullptr &&
        !bookoo.support->modeControl.encodeSelect(mode, modeReportValue.firmwareVersion, command,
                                                  &length)) return ScaleCommandResult::Unsupported;
    if (!approveCommand(admission)) return ScaleCommandResult::Deferred;
    commandLog.push_back("selectMode:" + std::to_string(mode));
    if (bookoo.support != nullptr) bookoo.select(command);
    return modeSelectResult;
  }
  // What the client does with a frame about the mode.
  void hostModeFrame(const std::vector<uint8_t> &frame) {
    const ScaleModeReply reply = bookoo.support->modeControl.parseReply(
        frame.data(), static_cast<int>(frame.size()), &modeReportValue);
    if (reply == ScaleModeReply::Automatic) ++modeReportValue.automaticEvents;
    if (reply == ScaleModeReply::Mode) hostModeReply(modeReportValue.mode);
  }
  ScaleModeReport modeReport() const { return connected ? modeReportValue : ScaleModeReport{}; }
  void hostModeReply(uint8_t mode) {
    modeReportValue.mode = mode;
    modeReportValue.receivedAtMs = hostMillis;
    ++modeReportValue.sequence;
  }
  const ScaleCatalog *catalog() const { return connected ? connectedCatalog : nullptr; }
  bool supportsPowerOff() const {
    return connected && features().has(ScaleFeaturePowerOff);
  }
  ScaleCommandResult powerOff() {
    commandLog.push_back("powerOff");
    ++powerOffCalls;
    if (!supportsPowerOff()) {
      return ScaleCommandResult::Unsupported;
    }
    silenceArmed = true;
    silenceStartedAtMs = hostMillis;
    return runCommand(powerOffSucceeds);
  }
  ScaleWeightSample getWeightSample() const {
    return {weight, weightCapturedAtMs == UINT32_MAX ? hostMillis : weightCapturedAtMs,
            weightCaptureSequence, flowRateValid, flowRateGps};
  }
  uint32_t notificationSequence() const { return weightCaptureSequence; }
  bool hasTimer() const { return connected && timerValid; }
  ScaleBatteryReading battery() const {
    return connected ? batteryReading : ScaleBatteryReading{};
  }
  uint32_t getTimerMs() const { return timerValid ? timerMs : 0; }
  uint32_t lastTimerAgeMs() const { return timerValid ? timerAgeMs : 0xffffffffUL; }
  bool heartbeatRequired() const { return heartbeatRequiredValue; }
  bool isConnected() const { ++isConnectedCalls; return connected; }
  bool isLinkUp() const { return connected; }
  bool communicationSilenced() const {
    return communicationSilenceRemainingMs() != 0;
  }
  uint32_t communicationSilenceRemainingMs() const {
    if (!silenceArmed) return 0;
    const uint32_t elapsed = hostMillis - silenceStartedAtMs;
    return elapsed < SCALE_DISCONNECT_SILENCE_MS
               ? SCALE_DISCONNECT_SILENCE_MS - elapsed
               : 0;
  }
  void disconnect() {
    ++disconnectCalls;
    if (connected) {
      silenceArmed = true;
      silenceStartedAtMs = hostMillis;
    }
    connected = false;
    connecting = false;
    scanning = false;
    directedScan = false;
    lastAddressScan = false;
  }
  bool newWeightAvailable() {
    ++newWeightAvailableCalls;
    if (beforeWeightCheck != nullptr) beforeWeightCheck();
    const bool available = newWeightAvailableValue;
    newWeightAvailableValue = false;
    if (disconnectWhenCheckingWeight) {
      connected = false;
    }
    return available;
  }
  void setDroppedFrameObserver(ScaleDroppedFrameObserver observer) {
    droppedFrameObserver = observer;
  }
  void hostNotifyDroppedFrame(const ScaleDroppedFrame &frame) {
    if (droppedFrameObserver != nullptr) droppedFrameObserver(frame);
  }
  ScaleFeatureSet features() const {
    if (!connected) {
      return scaleFeatureSetNone();
    }
    ScaleFeatureSet next = scaleModelFeatures(connectedFeatures, model());
    if (!tareStartTimerSupported) {
      next.flags &= ~static_cast<uint32_t>(ScaleFeatureCombinedTareStart);
    }
    if (!independentBeepSupported) {
      next.flags &= ~static_cast<uint32_t>(ScaleFeatureIndependentBeep);
      next.flags &= ~static_cast<uint32_t>(ScaleFeatureVolume);
    }
    if (!commandFeedbackSupported) {
      next.flags &= ~static_cast<uint32_t>(ScaleFeatureCommandAudibleFeedback);
    }
    return next;
  }
  const char* connectedProtocolName() const {
    return connected ? connectedProtocol : "none";
  }
  ScaleStockTones stockTones() const {
    return connected ? connectedStockTones : ScaleStockTones{};
  }
  ScaleModel model() const {
    return connected && strcmp(connectedProtocol, "bookoo_generic") == 0
               ? scaleModelForAdvertisement(connectedLocalName)
               : ScaleModel::Unknown;
  }
  ScaleDisconnectReason lastDisconnectReason() const {
    return disconnectReason;
  }
  ScaleBleDiagnostics diagnostics() const { return bleDiagnostics; }
  ScaleBleDiagnostics bleDiagnostics = {};
  ScaleBleBackendHealth backendHealth() const { return health; }
  ScaleBleBackendHealth health = {};
  const char* lastDisconnectReasonName() const {
    switch (disconnectReason) {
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
      default: return "unknown";
    }
  }
  uint8_t connectAttemptCount() const { return connectAttempts; }
  uint8_t connectStepId() const { return connectStep; }
  uint32_t rejectedPacketCount() const { return rejectedPackets; }
  uint32_t reconnectCount() const { return reconnects; }
  int linkRssi() const {
    return connected ? linkRssiValue : SCALE_LINK_RSSI_UNAVAILABLE;
  }

  bool connected = false;
  bool scanning = false;
  bool connecting = false;
  bool directedScan = false;
  bool seenPending = false;
  bool startScanSucceeds = true;
  bool pollScanConnects = false;
  bool pollScanFailsConnect = false;
  int pollScanStepsToConnect = 1;
  uint8_t connectAttempts = 0;
  uint8_t connectStep = 0;
  bool lastForceRestart = false;
  uint16_t lastScanInterval = BLE_SCAN_BALANCED_INTERVAL;
  uint16_t lastScanWindow = BLE_SCAN_BALANCED_WINDOW;
  uint16_t lastAppliedScanInterval = 0;
  uint16_t lastAppliedScanWindow = 0;
  bool lastAddressScan = false;
  bool lastAppliedAddressScan = false;
  size_t startScanCalls = 0;
  char lastStartScanMac[ACAIA_MAC_CAPACITY] = {};
  char seenMac[ACAIA_MAC_CAPACITY] = {};
  char seenName[ACAIA_NAME_CAPACITY] = {};
  char connectedAddress[ACAIA_MAC_CAPACITY] = "01:02:03:04:05:06";
  char connectedLocalName[ACAIA_NAME_CAPACITY] = "BOOKOO";
  char connectedProtocol[20] = "bookoo_generic";
  ScaleFeatureSet connectedFeatures = hostGenericScaleFeatures();
  ScaleStockTones connectedStockTones = {};
  const ScaleCatalog *connectedCatalog = nullptr;
  HostBookoo bookoo;  // Only when it has its support table.
  ScaleModeReport modeReportValue = {};
  ScaleCommandResult modeRequestResult = ScaleCommandResult::Ok;
  ScaleCommandResult modeSelectResult = ScaleCommandResult::Ok;
  bool tareSucceeds = true;
  bool startTimerSucceeds = true;
  bool stopTimerSucceeds = true;
  bool resetTimerSucceeds = true;
  bool tareStartTimerSucceeds = true;
  bool tareStartTimerSupported = true;
  bool independentBeepSupported = true;
  bool commandFeedbackSupported = true;
  bool beepSucceeds = true;
  bool heartbeatSucceeds = true;
  bool heartbeatFailureKeepsLink = false;
  bool powerOffSucceeds = true;
  bool resetAutoOffSucceeds = true;
  bool heartbeatRequiredValue = false;
  uint32_t silenceStartedAtMs = 0;
  bool silenceArmed = false;
  bool newWeightAvailableValue = false;
  ScaleDroppedFrameObserver droppedFrameObserver = nullptr;
  void (*beforeWeightCheck)() = nullptr;
  bool disconnectWhenCheckingWeight = false;
  float weight = 0.0f;
  uint32_t weightCapturedAtMs = UINT32_MAX;
  uint32_t weightCaptureSequence = 0;
  bool flowRateValid = false;
  float flowRateGps = 0.0f;
  std::function<void()> beforeCommandAdmission;
  std::function<void()> duringTareWrite;
  bool timerValid = false;
  uint32_t timerMs = 0;
  uint32_t timerAgeMs = 0;
  ScaleDisconnectReason disconnectReason = ScaleDisconnectReason::NONE;
  uint32_t rejectedPackets = 0;
  uint32_t reconnects = 0;
  int linkRssiValue = SCALE_LINK_RSSI_UNAVAILABLE;
  ScaleBatteryReading batteryReading = {};
  mutable size_t isConnectedCalls = 0;
  size_t disconnectCalls = 0;
  size_t tareCalls = 0;
  size_t startTimerCalls = 0;
  size_t stopTimerCalls = 0;
  size_t resetTimerCalls = 0;
  uint32_t timerSpacingPolls = 0;  // Checks the pause after a timer command lasts.
  size_t tareStartTimerCalls = 0;
  size_t beepCalls = 0;
  size_t setBeepLevelCalls = 0;
  uint8_t lastBeepLevel = 0;
  size_t heartbeatCalls = 0;
  size_t powerOffCalls = 0;
  size_t newWeightAvailableCalls = 0;
  std::vector<std::string> commandLog;

 private:
  bool approveCommand(const ScaleCommandAdmission *admission) {
    if (beforeCommandAdmission) beforeCommandAdmission();
    uint32_t boundary = 0;
    return admission == nullptr || admission->approve == nullptr ||
           admission->approve(admission->context, boundary);
  }
  ScaleCommandResult runCommand(bool succeeds) {
    if (!connected || !succeeds) {
      connected = false;
      return succeeds ? ScaleCommandResult::NotConnected
                      : ScaleCommandResult::WriteFailed;
    }
    return ScaleCommandResult::Ok;
  }
};

struct HostQueue {
  HostQueue(size_t capacityValue, size_t itemSizeValue)
      : capacity(capacityValue), itemSize(itemSizeValue) {}

  size_t capacity;
  size_t itemSize;
  std::deque<std::vector<uint8_t>> items;
};

using QueueHandle_t = HostQueue *;
inline thread_local void (*hostAfterEmptyQueueReceive)(QueueHandle_t) = nullptr;

inline QueueHandle_t xQueueCreate(size_t capacity, size_t itemSize) {
  return new HostQueue(capacity, itemSize);
}

inline int xQueueSend(QueueHandle_t queue, const void *item, TickType_t wait) {
  (void)wait;
  if (queue == nullptr || queue->items.size() >= queue->capacity) {
    return pdFALSE;
  }
  std::vector<uint8_t> bytes(queue->itemSize);
  std::memcpy(bytes.data(), item, queue->itemSize);
  queue->items.push_back(std::move(bytes));
  return pdTRUE;
}

inline int xQueueSendToFront(QueueHandle_t queue, const void *item,
                             TickType_t wait) {
  (void)wait;
  if (queue == nullptr || queue->items.size() >= queue->capacity) {
    return pdFALSE;
  }
  std::vector<uint8_t> bytes(queue->itemSize);
  std::memcpy(bytes.data(), item, queue->itemSize);
  queue->items.push_front(std::move(bytes));
  return pdTRUE;
}

inline int xQueueReceive(QueueHandle_t queue, void *item, TickType_t wait) {
  (void)wait;
  if (queue == nullptr || queue->items.empty()) {
    if (hostAfterEmptyQueueReceive != nullptr) hostAfterEmptyQueueReceive(queue);
    return pdFALSE;
  }
  std::memcpy(item, queue->items.front().data(), queue->itemSize);
  queue->items.pop_front();
  return pdTRUE;
}

inline int xQueueOverwrite(QueueHandle_t queue, const void *item) {
  if (queue == nullptr || queue->capacity != 1) {
    return pdFALSE;
  }
  queue->items.clear();
  return xQueueSend(queue, item, 0);
}

inline UBaseType_t uxQueueMessagesWaiting(QueueHandle_t queue) {
  if (queue == nullptr) {
    return 0;
  }
  return static_cast<UBaseType_t>(queue->items.size());
}

inline void vQueueDelete(QueueHandle_t queue) { delete queue; }

inline uint32_t uxTaskGetStackHighWaterMark(TaskHandle_t task) {
  (void)task;
  return 4096;
}

inline TaskHandle_t xTaskGetCurrentTaskHandle() { return reinterpret_cast<TaskHandle_t>(2); }

inline int xTaskCreate(void (*task)(void *), const char *name,
                       uint32_t stackDepth, void *parameter, int priority,
                       TaskHandle_t *handle) {
  (void)task;
  (void)name;
  (void)stackDepth;
  (void)parameter;
  (void)priority;
  if (handle != nullptr) {
    *handle = reinterpret_cast<TaskHandle_t>(1);
  }
  return pdPASS;
}

inline int xTaskCreatePinnedToCore(void (*task)(void *), const char *name,
                                   uint32_t stackDepth, void *parameter,
                                   int priority, TaskHandle_t *handle,
                                   BaseType_t core) {
  (void)core;
  return xTaskCreate(task, name, stackDepth, parameter, priority, handle);
}

struct esp_timer_create_args_t {
  void (*callback)(void *) = nullptr;
  void *arg = nullptr;
  int dispatch_method = ESP_TIMER_TASK;
  const char *name = nullptr;
};

struct HostEspTimer {
  void (*callback)(void *) = nullptr;
  void *arg = nullptr;
  bool active = false;
  uint64_t dueAtUs = 0;
};

using esp_timer_handle_t = HostEspTimer *;

inline bool hostEspTimerCreateSucceeds = true;
inline bool hostEspTimerStartSucceeds = true;
inline bool hostEspTimerStopSucceeds = true;
inline uint32_t hostEspTimerCreateCalls = 0;
inline uint32_t hostEspTimerCreateFailAtCall = 0;

inline int esp_timer_create(const esp_timer_create_args_t *args,
                            esp_timer_handle_t *timer) {
  ++hostEspTimerCreateCalls;
  if (!hostEspTimerCreateSucceeds || args == nullptr || timer == nullptr ||
      args->callback == nullptr ||
      (hostEspTimerCreateFailAtCall != 0 &&
       hostEspTimerCreateCalls == hostEspTimerCreateFailAtCall)) {
    return -1;
  }
  *timer = new HostEspTimer{args->callback, args->arg, false, 0};
  return ESP_OK;
}

inline int esp_timer_start_once(esp_timer_handle_t timer, uint64_t timeoutUs) {
  if (!hostEspTimerStartSucceeds || timer == nullptr) {
    return -1;
  }
  timer->active = true;
  timer->dueAtUs = static_cast<uint64_t>(hostMillis) * 1000ULL + timeoutUs;
  return ESP_OK;
}

inline int esp_timer_stop(esp_timer_handle_t timer) {
  if (!hostEspTimerStopSucceeds || timer == nullptr) {
    return -1;
  }
  timer->active = false;
  return ESP_OK;
}

inline int esp_timer_delete(esp_timer_handle_t timer) {
  if (timer == nullptr) return -1;
  delete timer;
  return ESP_OK;
}

inline void hostServiceEspTimer(esp_timer_handle_t timer) {
  if (timer == nullptr || !timer->active ||
      static_cast<uint64_t>(hostMillis) * 1000ULL < timer->dueAtUs) {
    return;
  }
  timer->active = false;
  timer->callback(timer->arg);
}

#include "OpenBrewByWeightAuditStore.h"

namespace openbrewbyweight {
// RAM contract stubs: host control builds have no auditlog partition, so the
// durable store degrades to an in-memory window that keeps the flush and
// export paths coherent. Format and recovery semantics are pinned by
// audit_store_host_test against the real store implementation.
inline std::vector<AuditRecord> &hostAuditStoreWindow() {
  static std::vector<AuditRecord> window;
  return window;
}
inline AuditStoreStatus hostAuditStoreStatus{AuditStoreState::READY};

inline void auditStoreBootOpen(AuditLogLatch &latch, uint32_t &pendingAfter) {
  pendingAfter = 0;
  for (const AuditRecord &record : hostAuditStoreWindow()) {
    latch.adopt(record);
    if (record.sequence > pendingAfter) pendingAfter = record.sequence;
  }
}
inline bool auditStoreAppend(const AuditRecord &record) {
  auto &window = hostAuditStoreWindow();
  if (window.size() >= AUDIT_STORE_RECORD_CAPACITY) window.erase(window.begin());
  window.push_back(record);
  hostAuditStoreStatus.seqHigh = record.sequence;
  hostAuditStoreStatus.retained = window.size();
  return true;
}
inline size_t auditStoreCopyAfter(uint32_t afterSequence, AuditRecord *output,
                                  size_t capacity, uint32_t *) {
  size_t copied = 0;
  for (const AuditRecord &record : hostAuditStoreWindow()) {
    if (record.sequence > afterSequence && copied < capacity) {
      output[copied++] = record;
    }
  }
  return copied;
}
inline bool auditStoreEraseAll() {
  hostAuditStoreWindow().clear();
  hostAuditStoreStatus = AuditStoreStatus{AuditStoreState::READY};
  return true;
}
// clearAuditStores is defined by the control TU's serial-log fragment for
// host and target alike; it combines this stub's erase with the latch clear.
inline AuditStoreStatus auditStoreStatus() { return hostAuditStoreStatus; }
}  // namespace openbrewbyweight

#endif
