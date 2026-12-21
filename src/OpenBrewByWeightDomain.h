#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <iterator>
#include <memory>
#include <new>
#include <type_traits>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "OpenBrewByWeightBuildProfile.h"
#include "OpenBrewByWeightCleaning.h"
#include "OpenBrewByWeightShotCurveRecord.h"
#include "OpenBrewByWeightResetHistory.h"
#include "OpenBrewByWeightSafety.h"
#include "OpenBrewByWeightHwmon.h"
#include "OpenBrewByWeightBbwTypes.h"
#if defined(ESP_PLATFORM)
#include "esp_rom_crc.h"
#endif

// Map ESP-IDF Kconfig (main/Kconfig.projbuild) onto the
// OPEN_BREW_BY_WEIGHT_* macros. Command-line -DOPEN_BREW_BY_WEIGHT_*=… wins (ifndef).
#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST) && __has_include("sdkconfig.h")
#include "sdkconfig.h"
#ifndef OPEN_BREW_BY_WEIGHT_ENABLE_REMOTE_MACHINE_CONTROL
#ifdef CONFIG_OPEN_BREW_BY_WEIGHT_ENABLE_REMOTE_MACHINE_CONTROL
#define OPEN_BREW_BY_WEIGHT_ENABLE_REMOTE_MACHINE_CONTROL 1
#else
#define OPEN_BREW_BY_WEIGHT_ENABLE_REMOTE_MACHINE_CONTROL 0
#endif
#endif
#ifndef OPEN_BREW_BY_WEIGHT_ENABLE_BUZZER
#ifdef CONFIG_OPEN_BREW_BY_WEIGHT_ENABLE_BUZZER
#define OPEN_BREW_BY_WEIGHT_ENABLE_BUZZER CONFIG_OPEN_BREW_BY_WEIGHT_ENABLE_BUZZER
#endif
#endif
#ifndef OPEN_BREW_BY_WEIGHT_MACHINE_TYPE
#ifdef CONFIG_OPEN_BREW_BY_WEIGHT_MACHINE_TYPE
#define OPEN_BREW_BY_WEIGHT_MACHINE_TYPE CONFIG_OPEN_BREW_BY_WEIGHT_MACHINE_TYPE
#endif
#endif
#ifndef OPEN_BREW_BY_WEIGHT_DEVELOPMENT
#ifdef CONFIG_OPEN_BREW_BY_WEIGHT_DEVELOPMENT
#define OPEN_BREW_BY_WEIGHT_DEVELOPMENT 1
#else
#define OPEN_BREW_BY_WEIGHT_DEVELOPMENT 0
#endif
#endif
#ifndef OPEN_BREW_BY_WEIGHT_ENABLE_JTAG
#ifdef CONFIG_OPEN_BREW_BY_WEIGHT_ENABLE_JTAG
#define OPEN_BREW_BY_WEIGHT_ENABLE_JTAG CONFIG_OPEN_BREW_BY_WEIGHT_ENABLE_JTAG
#endif
#endif
#endif

#include "OpenBrewByWeightMachineTypes.h"
#include "OpenBrewByWeightMachinePaddleConfig.h"
#include "OpenBrewByWeightScaleTypes.h"
#include "OpenBrewByWeightBrewTypes.h"
#include "OpenBrewByWeightNetworkTypes.h"
#include "OpenBrewByWeightOtaResult.h"
#include "OpenBrewByWeightTimeZone.h"
#include "OpenBrewByWeightTimingTypes.h"

namespace openbrewbyweight {

// Settings blob epoch. Schema 2 is the tagged encoding that grows by adding
// fields; bump only for a change that encoding cannot express (see
// ARCHITECTURE.md). Other epochs are rejected.
constexpr uint32_t CONFIG_SCHEMA_VERSION = 2;

constexpr size_t NTP_SERVER_HOST_CAPACITY = 64;
constexpr uint32_t NTP_RESYNC_INTERVAL_MS = 3600UL * 1000UL;
constexpr uint32_t NTP_UNSYNCED_RETRY_MS = 15UL * 1000UL;
constexpr uint32_t NTP_FIRST_SYNC_TIMEOUT_MS = 10UL * 1000UL;
// Post-GOT_IP settle before SNTP may arm. IP is already assigned (the link
// reads connected only after IP_EVENT_STA_GOT_IP), so this only covers brief
// DHCP/gateway warm-up; failures self-heal via retry plus server failover.
constexpr uint32_t NTP_STA_SETTLE_MS = 1000;
constexpr uint32_t NTP_STALE_AFTER_MS = 24UL * 3600UL * 1000UL;
constexpr uint32_t NTP_ANCHOR_REBASE_SEC = 7UL * 24UL * 3600UL;
constexpr uint8_t NTP_MAX_CONSECUTIVE_FAILURES = 255;

enum class NtpServerPreset : uint8_t {
  POOL = 0,
  GOOGLE = 1,
  CLOUDFLARE = 2,
  NIST = 3
};

// Single source for NTP preset renderings (API id and hostname), indexed by
// NtpServerPreset; invalid presets fall back to POOL like the old switches.
inline constexpr struct {
  const char *hostname;
  const char *apiId;
} kNtpPresetLabels[] = {
    {"pool.ntp.org", "pool"},
    {"time.google.com", "google"},
    {"time.cloudflare.com", "cloudflare"},
    {"time.nist.gov", "nist"},
};

constexpr size_t kNtpPresetLabelCount =
    sizeof(kNtpPresetLabels) / sizeof(kNtpPresetLabels[0]);

static_assert(kNtpPresetLabelCount == 4,
              "keep kNtpPresetLabels in sync with NtpServerPreset");

inline size_t ntpPresetLabelIndex(uint8_t preset) {
  return preset < kNtpPresetLabelCount ? preset : 0U;
}

inline const char *ntpPresetHostname(uint8_t preset) {
  return kNtpPresetLabels[ntpPresetLabelIndex(preset)].hostname;
}

inline const char *ntpPresetId(uint8_t preset) {
  return kNtpPresetLabels[ntpPresetLabelIndex(preset)].apiId;
}

enum class NoScaleBbwMode : uint8_t {
  OFF = 0,
  WARN_ONCE = 1,
  REQUIRE_SCALE = 2
};

// Independent option bits share this persisted byte; low bits stay 0–2.
constexpr uint8_t NO_SCALE_ALLOW_RINSE_WHILE_ARMED = 0x80U;
constexpr uint8_t IDLE_ACCESSORY_RETARE = 0x40U;

inline uint8_t noScaleBbwModeValue(uint8_t stored) {
  return static_cast<uint8_t>(stored & 0x03U);
}

inline bool noScaleAllowRinseWhileArmed(uint8_t stored) {
  return (stored & NO_SCALE_ALLOW_RINSE_WHILE_ARMED) != 0;
}

inline bool idleAccessoryRetareEnabled(uint8_t stored) {
  return (stored & IDLE_ACCESSORY_RETARE) != 0;
}

inline uint8_t packNoScaleBbwMode(uint8_t mode, bool allowRinseWhileArmed) {
  return static_cast<uint8_t>(
      (mode & 0x03U) | (allowRinseWhileArmed ? NO_SCALE_ALLOW_RINSE_WHILE_ARMED : 0U));
}

inline bool validNoScaleBbwMode(uint8_t stored) {
  return (stored & ~0xC3U) == 0 &&
         noScaleBbwModeValue(stored) <=
             static_cast<uint8_t>(NoScaleBbwMode::REQUIRE_SCALE);
}

inline bool noScaleBbwEnabled(uint8_t stored) {
  return noScaleBbwModeValue(stored) != static_cast<uint8_t>(NoScaleBbwMode::OFF);
}

inline bool noScaleBbwRequiresScale(uint8_t stored) {
  return noScaleBbwModeValue(stored) ==
         static_cast<uint8_t>(NoScaleBbwMode::REQUIRE_SCALE);
}

inline const char *noScaleBbwModeId(uint8_t stored) {
  switch (static_cast<NoScaleBbwMode>(noScaleBbwModeValue(stored))) {
    case NoScaleBbwMode::OFF: return "off";
    case NoScaleBbwMode::WARN_ONCE: return "warn_once";
    case NoScaleBbwMode::REQUIRE_SCALE: return "require_scale";
  }
  return "off";
}

inline bool validNtpHostnameChar(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '-' || c == '.';
}

inline bool validNtpHostname(const char *host) {
  if (host == nullptr) {
    return false;
  }
  const size_t length = strnlen(host, NTP_SERVER_HOST_CAPACITY);
  if (length == 0 || length >= NTP_SERVER_HOST_CAPACITY) {
    return false;
  }
  if (host[0] == '-' || host[0] == '.' || host[length - 1] == '-' ||
      host[length - 1] == '.') {
    return false;
  }
  for (size_t index = 0; index < length; ++index) {
    if (!validNtpHostnameChar(host[index])) {
      return false;
    }
  }
  return true;
}

constexpr size_t TIMEZONE_ID_CAPACITY = 64;
constexpr size_t WIFI_SSID_CAPACITY = 33;
constexpr size_t WIFI_PASSWORD_CAPACITY = 64;

// Live interface addresses and identities for the Wi-Fi/AP/NTP state. Shared
// by NetworkStatusSnapshot and SerialCliNetworkDump so the two views cannot
// drift apart; persisted settings keep their own schema.
struct NetworkInterfaceSnapshot {
  char apIp[16] = "192.168.4.1";
  char staIp[16] = {};
  char staSsid[WIFI_SSID_CAPACITY] = {};
  char configuredIp[16] = {};
  char configuredNetmask[16] = {};
  char configuredGateway[16] = {};
  char configuredDns1[16] = {};
  char configuredDns2[16] = {};
  char staMac[18] = {};
  char staBssid[18] = {};
  char apMac[18] = {};
  char apSsid[WIFI_SSID_CAPACITY] = {};
  char ntpActiveServer[NTP_SERVER_HOST_CAPACITY] = {};
};

constexpr size_t WEB_COMMAND_QUEUE_LENGTH = 4;
constexpr size_t DEBUG_EVENT_CAPACITY = 512;
// Text logs are formatted into 128-byte views throughout the firmware. Keep
// the retained record at the same bound instead of paying for unreachable
// bytes in both the PSRAM ring and the HTTP copy batch.
constexpr size_t DEBUG_EVENT_TEXT_CAPACITY = 128;

#ifndef OPEN_BREW_BY_WEIGHT_ENABLE_REMOTE_MACHINE_CONTROL
#define OPEN_BREW_BY_WEIGHT_ENABLE_REMOTE_MACHINE_CONTROL 0
#endif

constexpr bool REMOTE_MACHINE_CONTROL_ENABLED =
    OPEN_BREW_BY_WEIGHT_ENABLE_REMOTE_MACHINE_CONTROL == 1;
static_assert(OPEN_BREW_BY_WEIGHT_ENABLE_REMOTE_MACHINE_CONTROL == 0 ||
                  OPEN_BREW_BY_WEIGHT_ENABLE_REMOTE_MACHINE_CONTROL == 1,
              "OPEN_BREW_BY_WEIGHT_ENABLE_REMOTE_MACHINE_CONTROL must be 0 or 1");

#ifndef OPEN_BREW_BY_WEIGHT_ENABLE_BUZZER
#define OPEN_BREW_BY_WEIGHT_ENABLE_BUZZER 0
#endif

constexpr bool BUZZER_SUPPORT_ENABLED = OPEN_BREW_BY_WEIGHT_ENABLE_BUZZER != 0;
static_assert(OPEN_BREW_BY_WEIGHT_ENABLE_BUZZER == 0 ||
                  OPEN_BREW_BY_WEIGHT_ENABLE_BUZZER == 1,
              "OPEN_BREW_BY_WEIGHT_ENABLE_BUZZER must be 0 (off) or 1 (passive RTTTL)");
#ifdef OPEN_BREW_BY_WEIGHT_SPEAKER_PRESENT
static_assert(!BUZZER_SUPPORT_ENABLED || OPEN_BREW_BY_WEIGHT_SPEAKER_PRESENT == 1,
              "Buzzer support requires speaker hardware");
#endif

inline const char *compiledBuzzerModeId() {
  if (OPEN_BREW_BY_WEIGHT_ENABLE_BUZZER == 1) {
    return "passive";
  }
  return "off";
}

#ifndef OPEN_BREW_BY_WEIGHT_DEVELOPMENT
#define OPEN_BREW_BY_WEIGHT_DEVELOPMENT 0
#endif

constexpr bool DEVELOPMENT_BUILD = OPEN_BREW_BY_WEIGHT_DEVELOPMENT == 1;
static_assert(OPEN_BREW_BY_WEIGHT_DEVELOPMENT == 0 || OPEN_BREW_BY_WEIGHT_DEVELOPMENT == 1,
              "OPEN_BREW_BY_WEIGHT_DEVELOPMENT must be 0 or 1");

#ifndef OPEN_BREW_BY_WEIGHT_ENABLE_JTAG
#define OPEN_BREW_BY_WEIGHT_ENABLE_JTAG 0
#endif

static_assert(OPEN_BREW_BY_WEIGHT_ENABLE_JTAG == 0 || OPEN_BREW_BY_WEIGHT_ENABLE_JTAG == 1,
              "OPEN_BREW_BY_WEIGHT_ENABLE_JTAG must be 0 (off) or 1 (USB Serial/JTAG)");

// Why the USB Serial/JTAG console started at boot (latch). Live IO4 is separate.
enum class UsbSerialEnableSource : uint8_t {
  OFF = 0,
  COMPILE_FLAG = 1,
  JUMPER = 2,
};

inline const char *usbSerialStateId(UsbSerialEnableSource source) {
  switch (source) {
  case UsbSerialEnableSource::COMPILE_FLAG:
    return "enabled_jtag";
  case UsbSerialEnableSource::JUMPER:
    return "enabled_io4";
  case UsbSerialEnableSource::OFF:
  default:
    return "disabled";
  }
}

inline const char *usbConsoleIo4StateId(bool closed) {
  return closed ? "closed" : "open";
}

#ifndef OPEN_BREW_BY_WEIGHT_MACHINE_TYPE
#define OPEN_BREW_BY_WEIGHT_MACHINE_TYPE 0
#endif
#ifndef OPEN_BREW_BY_WEIGHT_STOP_PULSE_MS
#define OPEN_BREW_BY_WEIGHT_STOP_PULSE_MS 300
#endif
#ifndef OPEN_BREW_BY_WEIGHT_MAX_SINGLE_PRESS_MS
#define OPEN_BREW_BY_WEIGHT_MAX_SINGLE_PRESS_MS 1000
#endif
#ifndef OPEN_BREW_BY_WEIGHT_REED_CONFIRM_TIMEOUT_MS
#define OPEN_BREW_BY_WEIGHT_REED_CONFIRM_TIMEOUT_MS 1000
#endif

static_assert(OPEN_BREW_BY_WEIGHT_MACHINE_TYPE >= 0 && OPEN_BREW_BY_WEIGHT_MACHINE_TYPE <= 2,
              "OPEN_BREW_BY_WEIGHT_MACHINE_TYPE must be 0 (paddle/latch), 1 (momentary), "
              "or 2 (momentary+reed)");
static_assert(OPEN_BREW_BY_WEIGHT_STOP_PULSE_MS >= 50 &&
                  OPEN_BREW_BY_WEIGHT_STOP_PULSE_MS <= 1000,
              "OPEN_BREW_BY_WEIGHT_STOP_PULSE_MS must be 50–1000");
static_assert(OPEN_BREW_BY_WEIGHT_MAX_SINGLE_PRESS_MS >= 100 &&
                  OPEN_BREW_BY_WEIGHT_MAX_SINGLE_PRESS_MS <= 5000,
              "OPEN_BREW_BY_WEIGHT_MAX_SINGLE_PRESS_MS must be 100–5000");
static_assert(OPEN_BREW_BY_WEIGHT_REED_CONFIRM_TIMEOUT_MS >= 200 &&
                  OPEN_BREW_BY_WEIGHT_REED_CONFIRM_TIMEOUT_MS <= 5000,
              "OPEN_BREW_BY_WEIGHT_REED_CONFIRM_TIMEOUT_MS must be 200–5000");

constexpr uint32_t COMPILED_STOP_PULSE_MS =
    static_cast<uint32_t>(OPEN_BREW_BY_WEIGHT_STOP_PULSE_MS);
constexpr uint32_t COMPILED_MAX_SINGLE_PRESS_MS =
    static_cast<uint32_t>(OPEN_BREW_BY_WEIGHT_MAX_SINGLE_PRESS_MS);
constexpr uint32_t COMPILED_REED_CONFIRM_TIMEOUT_MS =
    static_cast<uint32_t>(OPEN_BREW_BY_WEIGHT_REED_CONFIRM_TIMEOUT_MS);
constexpr uint32_t MIN_REED_CONFIRM_TIMEOUT_MS = 200;
constexpr uint32_t MAX_REED_CONFIRM_TIMEOUT_MS = 5000;
constexpr uint32_t COMPILED_SHOT_REACT_TIMEOUT_MS = 12000;
constexpr uint8_t MIN_SHOT_REACT_TIMEOUT_S = 3;
constexpr uint8_t MAX_SHOT_REACT_TIMEOUT_S = 30;

constexpr const char *compiledMachineTypeId() {
  return OPEN_BREW_BY_WEIGHT_MACHINE_TYPE == 1   ? "momentary"
         : OPEN_BREW_BY_WEIGHT_MACHINE_TYPE == 2 ? "momentary_reed"
                                                 : "paddle";
}

enum class BuzzerPattern : uint8_t {
  NONE = 0,
  SINGLE = 1,
  TRIPLE = 2,
  DOUBLE = 3,
  LONG = 4,
  PULSE_TRAIN = 5,
  PULSE_3HZ = 6,
  PULSE_4HZ = 7,
  PULSE_5HZ = 8,
  CHIME = 9,
  SWING = 10,
  ECHO = 11,
  MORSE = 12,
  SNAP = 13,
  ECHO_INVERTED = 14,
  RECOVERY_LONG = 15,
  RECOVERY_NETWORK_OK = 16,
  RECOVERY_FACTORY_OK = 17,
  RECOVERY_ERROR = 18
};

inline bool buzzerPatternIsPulseTrain(BuzzerPattern pattern) {
  return pattern == BuzzerPattern::PULSE_TRAIN ||
         pattern == BuzzerPattern::PULSE_3HZ ||
         pattern == BuzzerPattern::PULSE_4HZ ||
         pattern == BuzzerPattern::PULSE_5HZ;
}

inline bool buzzerPatternIsSequence(BuzzerPattern pattern) {
  return pattern == BuzzerPattern::CHIME ||
         pattern == BuzzerPattern::SWING ||
         pattern == BuzzerPattern::ECHO ||
         pattern == BuzzerPattern::ECHO_INVERTED ||
         pattern == BuzzerPattern::MORSE ||
         pattern == BuzzerPattern::SNAP ||
         pattern == BuzzerPattern::RECOVERY_NETWORK_OK ||
         pattern == BuzzerPattern::RECOVERY_FACTORY_OK ||
         pattern == BuzzerPattern::RECOVERY_ERROR;
}

constexpr uint8_t BOOKOO_BEEP_LEVEL_MAX = 5;
constexpr uint8_t DEFAULT_BOOKOO_CONNECT_BEEP_LEVEL = 3;
// Bookoo volume value that leaves the scale's own volume untouched.
constexpr uint8_t BOOKOO_VOLUME_KEEP = 0xFF;
inline bool validBookooVolume(uint8_t volume) {
  return volume <= BOOKOO_BEEP_LEVEL_MAX || volume == BOOKOO_VOLUME_KEEP;
}

// A manual scale command: Diagnostic actions and the Bookoo volume policy.
enum class ScaleDebugAction : uint8_t {
  START = 0, STOP, TARE, COMBINED, BEEP, VOLUME, RESET, KEEP_AWAKE, POWER_OFF
};

// Where alert sounds are routed when local buzzer support is compiled in.
enum class AlertOutputChannel : uint8_t {
  SCALE_ONLY = 0,
  BUZZER_ONLY = 1,
  SCALE_PRIORITY = 2
};

inline bool validAlertOutputChannel(uint8_t channel) {
  return channel <= static_cast<uint8_t>(AlertOutputChannel::SCALE_PRIORITY);
}

constexpr AlertOutputChannel DEFAULT_ALERT_OUTPUT_CHANNEL =
    BUZZER_SUPPORT_ENABLED ? AlertOutputChannel::BUZZER_ONLY
                           : AlertOutputChannel::SCALE_ONLY;

inline const char *alertOutputChannelId(uint8_t channel) {
  switch (static_cast<AlertOutputChannel>(channel)) {
    case AlertOutputChannel::SCALE_ONLY:
      return "scale_only";
    case AlertOutputChannel::BUZZER_ONLY:
      return "buzzer_only";
    case AlertOutputChannel::SCALE_PRIORITY:
      return "scale_priority";
  }
  return BUZZER_SUPPORT_ENABLED ? "buzzer_only" : "scale_only";
}

inline bool parseAlertOutputChannel(const char *text, uint8_t &channel) {
  if (text == nullptr) {
    return false;
  }
  if (strcmp(text, "scale_only") == 0) {
    channel = static_cast<uint8_t>(AlertOutputChannel::SCALE_ONLY);
    return true;
  }
  if (strcmp(text, "buzzer_only") == 0) {
    channel = static_cast<uint8_t>(AlertOutputChannel::BUZZER_ONLY);
    return true;
  }
  if (strcmp(text, "scale_priority") == 0) {
    channel = static_cast<uint8_t>(AlertOutputChannel::SCALE_PRIORITY);
    return true;
  }
  return false;
}

// Builds without buzzer always behave as scale-only regardless of stored value.
inline AlertOutputChannel effectiveAlertOutputChannel(uint8_t stored) {
  if (!BUZZER_SUPPORT_ENABLED) {
    return AlertOutputChannel::SCALE_ONLY;
  }
  if (!validAlertOutputChannel(stored)) {
    return DEFAULT_ALERT_OUTPUT_CHANNEL;
  }
  return static_cast<AlertOutputChannel>(stored);
}

// Local-buzzer pulse rate while Fast/Slow extraction guards are extended.
enum class ExtendedPulseRate : uint8_t {
  OFF = 0,
  SLOW = 1,
  MEDIUM = 2,
  FAST = 3,
  RAPID = 4
};

constexpr ExtendedPulseRate DEFAULT_EXTENDED_PULSE_RATE = ExtendedPulseRate::FAST;

inline bool validExtendedPulseRate(uint8_t rate) {
  return rate <= static_cast<uint8_t>(ExtendedPulseRate::RAPID);
}

inline const char *extendedPulseRateId(uint8_t rate) {
  switch (static_cast<ExtendedPulseRate>(rate)) {
    case ExtendedPulseRate::OFF:
      return "disabled";
    case ExtendedPulseRate::SLOW:
      return "slow";
    case ExtendedPulseRate::MEDIUM:
      return "medium";
    case ExtendedPulseRate::FAST:
      return "fast";
    case ExtendedPulseRate::RAPID:
      return "rapid";
  }
  return "fast";
}

inline bool parseExtendedPulseRate(const char *text, uint8_t &rate) {
  if (text == nullptr) {
    return false;
  }
  if (strcmp(text, "disabled") == 0) {
    rate = static_cast<uint8_t>(ExtendedPulseRate::OFF);
    return true;
  }
  if (strcmp(text, "slow") == 0) {
    rate = static_cast<uint8_t>(ExtendedPulseRate::SLOW);
    return true;
  }
  if (strcmp(text, "medium") == 0) {
    rate = static_cast<uint8_t>(ExtendedPulseRate::MEDIUM);
    return true;
  }
  if (strcmp(text, "fast") == 0) {
    rate = static_cast<uint8_t>(ExtendedPulseRate::FAST);
    return true;
  }
  if (strcmp(text, "rapid") == 0) {
    rate = static_cast<uint8_t>(ExtendedPulseRate::RAPID);
    return true;
  }
  return false;
}

enum class LogLevel : uint8_t {
  CRITICAL = 0,
  ERROR = 1,
  WARNING = 2,
  INFO = 3,
  DEBUG = 4,
  NONE = 5
};

// Home hero card styles (wire names heroCardModeId); Colorful is default.
constexpr uint8_t HERO_CARD_TECHNICAL = 0;
constexpr uint8_t HERO_CARD_COLORFUL = 1;
inline const char *heroCardModeId(uint8_t mode) {
  return mode == HERO_CARD_COLORFUL ? "colorful" : "technical";
}

// The machine Beanconqueror imports shots from (wire names
// beanconquerorEndpointId; docs/schemas/README.md); Off by default.
constexpr uint8_t BEANCONQUEROR_OFF = 0;
constexpr uint8_t BEANCONQUEROR_GAGGIUINO = 1;
constexpr uint8_t BEANCONQUEROR_GAGGIMATE = 2;
constexpr uint8_t BEANCONQUEROR_ENDPOINT_COUNT = 3;
inline const char *beanconquerorEndpointId(uint8_t endpoint) {
  return endpoint == BEANCONQUEROR_GAGGIUINO   ? "gaggiuino"
         : endpoint == BEANCONQUEROR_GAGGIMATE ? "gaggimate"
                                               : "off";
}

// Mahlkönig grinder models (Settings → Mahlkönig, wire names gbsModelId;
// docs/MAHLKONIG_GBS.md): none until one is chosen.
constexpr uint8_t GBS_MODEL_NONE = 0, GBS_MODEL_E64WS = 1, GBS_MODEL_E65W = 2, GBS_MODEL_E65T = 3,
                  GBS_MODEL_E80W = 4, GBS_MODEL_E80T = 5, GBS_MODEL_COUNT = 6;
constexpr size_t GBS_HOST_CAPACITY = 48;  // an IP or a short name the grinder shows
// How often the controller asks an E65/E80 for a new grind without the
// companion (D12): 15, 20 (the default) or 25 s; anything else reads as 20.
constexpr uint8_t GBS_CADENCE_DEFAULT_S = 20;
inline bool gbsCadenceValid(uint8_t seconds) { return seconds == 15 || seconds == 20 || seconds == 25; }
inline uint8_t gbsCadenceS(uint8_t seconds) { return gbsCadenceValid(seconds) ? seconds : GBS_CADENCE_DEFAULT_S; }
inline const char *gbsModelId(uint8_t model) {
  static const char *const ids[] = {"none", "e64ws", "e65w", "e65t", "e80w", "e80t"};
  return model < GBS_MODEL_COUNT ? ids[model] : ids[0];
}

// Every member needs a row in OpenBrewByWeightSettingsCodec.h.
struct RuntimeConfig {
  uint32_t revision = 1;
  uint16_t goalWeightDg = DEFAULT_GOAL_WEIGHT_DG;
  // Global power settings, never copied into a preset.
  bool idlePowerSavingEnabled = true;
  uint8_t timezoneAutomatic = 1;
  float weightOffsetG = DEFAULT_WEIGHT_OFFSET_G;
  // Seed for Reset learned stop offset (DEFAULT_WEIGHT_OFFSET_G).
  float weightOffsetBaselineG = DEFAULT_WEIGHT_OFFSET_G;
  bool autoTare = true;
  bool touchStopFallbackEnabled = true;
  // 0/1; fills padding. A blob without it inherits idle saving on load.
  uint8_t performanceBoostEnabled = 1;
  // BEANCONQUEROR_*: the public, read-only shot address; fills padding.
  uint8_t beanconquerorEndpoint = BEANCONQUEROR_OFF;
  uint32_t postTareBaselineGraceMs = DEFAULT_POST_TARE_BASELINE_GRACE_MS;
  // Internal polarity: true disables weight stop. UI/API brewByWeight is the inverse.
  bool timerOnly = false;
  bool canTareStartTimer = true;
  // Admin → Machine control: off refuses every manual machine on/off request
  // from any network client; scale automations keep their own options. Fills
  // padding.
  bool machinePowerControlEnabled = false;
  // Settings → Mahlkönig: the grinder model (GBS_MODEL_*). An E65/E80's
  // address belongs to its pairing (gbs_ident), not to these settings.
  // Fills padding.
  uint8_t mahlkonigModel = GBS_MODEL_NONE;
  // Optional pad after the scale timer catches up to circuit whole seconds.
  uint32_t scaleTimerStopExtraDelayMs = DEFAULT_SCALE_TIMER_STOP_EXTRA_DELAY_MS;
  // Optional beep when the first coffee drop is detected.
  bool firstDropBeep = true;
  // Remind the user to release the physical paddle after machine circuit has opened.
  bool paddleReturnReminderBeep = OPEN_BREW_BY_WEIGHT_DEFAULT_PADDLE_RETURN_REMINDER;
  bool soundAlertsMuted = false;
  // Settings → Mahlkönig: gbsCadenceS seconds (D12). Fills padding.
  uint8_t mahlkonigPushCadenceS = GBS_CADENCE_DEFAULT_S;
  uint32_t paddleReturnReminderIntervalMs =
      DEFAULT_PADDLE_RETURN_REMINDER_INTERVAL_MS;
  uint32_t paddleReturnReminderMaxDurationMs =
      DEFAULT_PADDLE_RETURN_REMINDER_MAX_DURATION_MS;
  uint8_t paddleMode = OPEN_BREW_BY_WEIGHT_DEFAULT_PADDLE_MODE;
  // Local buzzer alerts (active when OPEN_BREW_BY_WEIGHT_ENABLE_BUZZER is 1).
  bool buzzerScaleLostBeep = true;
  bool buzzerAutoToManualGuardEndBeep = true;
  bool buzzerManualNoScaleBeep = true;
  bool buzzerScaleConnectedBeep = true;
  // Imitate the connected scale's own power-on / power-off tone when known.
  bool buzzerScaleConnectedStockTone = true;
  bool buzzerScaleLostStockTone = true;
  // Cue when a supervised backflush awaits paddle ON (machine integrations).
  bool buzzerBackflushReadyBeep = true;
  // Onboard GPIO LED: solid when a BLE scale is connected, fast blink while
  // connecting, slow blink while the weight stream is stale.
  bool scaleConnectedLed = true;
  uint8_t buzzerExtendedPulseRate =
      static_cast<uint8_t>(DEFAULT_EXTENDED_PULSE_RATE);
  uint8_t buzzerSlowExtendedPulseRate =
      static_cast<uint8_t>(DEFAULT_EXTENDED_PULSE_RATE);
  // scale_only | buzzer_only | scale_priority (ignored when buzzer not compiled).
  // Default: buzzer_only with OPEN_BREW_BY_WEIGHT_ENABLE_BUZZER, else scale_only.
  uint8_t alertOutputChannel =
      static_cast<uint8_t>(DEFAULT_ALERT_OUTPUT_CHANNEL);
  uint32_t rinseGestureMs = DEFAULT_RINSE_GESTURE_MS;  // machine-owned detection
  uint32_t rinseDurationMs = DEFAULT_RINSE_DURATION_MS;  // rinse clock
  bool autoRetare = true;
  // Settings → Presets: optional preset (0 = keep the last one) applied on
  // the first scale connect after boot. Placed here to use existing padding.
  uint8_t defaultPresetId = 0;
  // Drip settle time and maximum wait (see dripDelayMs); fill padding.
  uint16_t dripSettleMs = DEFAULT_DRIP_SETTLE_MS;
  uint32_t retareWindowMs = DEFAULT_RETARE_WINDOW_MS;
  float minimumCupWeightG = DEFAULT_MINIMUM_CUP_WEIGHT_G;
  uint8_t retareStabilitySamples = DEFAULT_RETARE_STABILITY_SAMPLES;
  bool cleaningReminderEnabled = true;  // Admin → Maintenance; fills padding.
  uint16_t dripMaxWaitMs = DEFAULT_DRIP_MAX_WAIT_MS;
  float retareStabilityToleranceG = DEFAULT_RETARE_STABILITY_TOLERANCE_G;
  uint32_t retareStabilityMaxGapMs = DEFAULT_RETARE_STABILITY_MAX_GAP_MS;
  uint32_t retareStabilityMinDurationMs = DEFAULT_RETARE_STABILITY_MIN_DURATION_MS;
  uint32_t bbwProtectionMs = DEFAULT_BBW_PROTECTION_MS;
  uint32_t operationalWallMs = DEFAULT_OPERATIONAL_WALL_MS;
  // Empty until browser detection or manual selection.
  char timezoneId[TIMEZONE_ID_CAPACITY] = {};
  uint64_t firstTimezoneAutoUptimeUs = 0;
  uint32_t firstTimezoneAutoUtcSec = 0;
  uint32_t firstTimezoneAutoBootId = 0;
  uint8_t timezoneSource = 0;  // 0 pending, 1 detected, 2 manual; 3/4 commands.
  uint8_t firstTimezoneAutoClockQuality = 0;  // 0 absent, 1 unknown, 2 device UTC
  uint8_t ntpServerPreset = static_cast<uint8_t>(NtpServerPreset::POOL);
  char ntpServerCustom[NTP_SERVER_HOST_CAPACITY] = {};
  // Recipe mirror of the active preset (smooth-cut window and side margins).
  bool fastSideEnabled = true;
  uint8_t fastCurveHardnessPct = RAMP_HARDNESS_PCT_UNSET;  // fills padding
  uint16_t fastMarginDg = DEFAULT_FAST_MARGIN_DG;
  uint32_t fastBeforeMs = DEFAULT_FAST_BEFORE_MS;
  bool slowSideEnabled = true;
  uint8_t slowCurveHardnessPct = RAMP_HARDNESS_PCT_UNSET;
  uint16_t slowMarginDg = DEFAULT_SLOW_MARGIN_DG;
  uint32_t slowAfterMs = DEFAULT_SLOW_AFTER_MS;
  uint16_t fastRampMs = DEFAULT_RAMP_MS;
  uint16_t slowRampMs = DEFAULT_RAMP_MS;
  uint8_t fastCurve = RAMP_CURVE_EVEN;
  uint8_t fastCurveHardness = RAMP_HARDNESS_SOFT;
  uint8_t slowCurve = RAMP_CURVE_EVEN;
  uint8_t slowCurveHardness = RAMP_HARDNESS_SOFT;
  uint32_t scaleLossFixedMs = 0;  // Recipe mirror; 0 = no fixed time.
  // Device-level: the scale-loss backup applies to every preset.
  bool scaleLossEnabled = true;
  uint8_t scaleMacCacheMode =
      static_cast<uint8_t>(ScaleMacCacheMode::PREFER);
  // 0-5, or BOOKOO_VOLUME_KEEP; see bookooDesiredVolume().
  uint8_t bookooVolume = DEFAULT_BOOKOO_CONNECT_BEEP_LEVEL;
  bool cupProtectionEnabled = true;
  bool stopIfCupRemoved = true;
  bool requireCupToStart = false;
  bool avoidAccidentalTouchEnabled = true;
  float cupRemovedWeightG = DEFAULT_CUP_REMOVED_WEIGHT_G;
  // Low bits OFF/WARN_ONCE/REQUIRE_SCALE; bits 6/7 are idle accessory
  // retare (on)/armed rinse (on).
  uint8_t noScaleBbwMode = static_cast<uint8_t>(NoScaleBbwMode::OFF) |
                           IDLE_ACCESSORY_RETARE |
                           NO_SCALE_ALLOW_RINSE_WHILE_ARMED;
  // Restart the Bookoo auto-off countdown while a machine integration
  // reports a confirmed ON and no cycle runs; off keeps the scale's own
  // auto-off. Placed here to use existing padding.
  bool bookooKeepAwakeWhileMachineOn = false;
  // Admin → Integrations: whether Settings shows and the controller serves
  // Beanconqueror (on) and the Mahlkönig grinder (off). Off keeps the stored
  // setup. Fill padding.
  bool integrationBeanconqueror = true;
  bool integrationMahlkonig = false;
  uint32_t lastShotCooldownMs = DEFAULT_LAST_SHOT_COOLDOWN_MS;
  // Minimum level sent to the ESP-IDF serial backend. NONE is off; CLI
  // request/reply traffic remains independent.
  uint8_t serialLogLevel = static_cast<uint8_t>(LogLevel::NONE);
  // Minimum level retained in the RAM debug ring (WebUI Log). NONE disables.
  uint8_t ringRetainLogLevel = static_cast<uint8_t>(LogLevel::NONE);
  // Momentary Switch timings packed to keep NVS size; 0 = compiled default.
  uint8_t stopPulseTenMs =
      static_cast<uint8_t>((OPEN_BREW_BY_WEIGHT_STOP_PULSE_MS + 5) / 10);
  uint8_t maxSinglePressHundredMs =
      static_cast<uint8_t>((OPEN_BREW_BY_WEIGHT_MAX_SINGLE_PRESS_MS + 50) / 100);
  // Minimum wait after shot end before capturing the post-drip weight.
  uint32_t dripDelayMs = DEFAULT_DRIP_DELAY_MS;
  // Start/stop on press (default) vs release. Reed confirm window.
  bool momentaryStartOnPress = OPEN_BREW_BY_WEIGHT_DEFAULT_MOMENTARY_START_ON_PRESS;
  uint8_t reedConfirmTimeoutHundredMs = 0;
  // Switch-only inferred-state sync. 0 timeout = compiled 12 s default.
  bool assumeIdleWhenScaleConnects = OPEN_BREW_BY_WEIGHT_DEFAULT_ASSUME_IDLE_ON_SCALE_CONNECT;
  uint8_t shotReactTimeoutS = OPEN_BREW_BY_WEIGHT_DEFAULT_SHOT_REACTION_TIMEOUT_S;
  // Firmware rinse on/off. Default off for every machine type.
  bool rinseEnabled = OPEN_BREW_BY_WEIGHT_DEFAULT_RINSE_ENABLED;
  // Read-only Diagnostic view without Admin unlock.
  bool showDiagnosticPage = false;
  // Home hero card style (HERO_CARD_*); Colorful is the machine default.
  uint8_t heroCardMode = HERO_CARD_COLORFUL;
  // Retare even when no brew is active.
  bool autoTareOutsideBrew = true;
  bool ntpSyncEnabled = true;  // NTP sync master switch; Sync now still works.
  // Daily restart at a local minute of day.
  uint8_t scheduledRestartEnabled = 0;
  uint16_t scheduledRestartMinuteOfDay = 12 * 60;
};

#include "domain/OpenBrewByWeightTimeZoneState.inc"

// Shared shape of the runtime timeout accessors/setters: the stored raw field
// is scaled milliseconds; zero means the compiled default and an out-of-range
// stored value falls back to it too. Setters clamp then round with
// scale/2 before storing.
template <uint32_t ScaleMs, uint32_t MinMs, uint32_t MaxMs, uint32_t FallbackMs,
          typename FieldT>
inline uint32_t runtimeScaledMs(FieldT raw) {
  if (raw == 0) {
    return FallbackMs;
  }
  const uint32_t ms = static_cast<uint32_t>(raw) * ScaleMs;
  if (ms < MinMs || ms > MaxMs) {
    return FallbackMs;
  }
  return ms;
}

template <uint32_t ScaleMs, uint32_t MinMs, uint32_t MaxMs, typename FieldT>
inline void setRuntimeScaledMs(FieldT &raw, uint32_t ms) {
  if (ms < MinMs) {
    ms = MinMs;
  }
  if (ms > MaxMs) {
    ms = MaxMs;
  }
  raw = static_cast<FieldT>((ms + ScaleMs / 2U) / ScaleMs);
}

inline uint32_t runtimeStopPulseMs(const RuntimeConfig &config) {
  return runtimeScaledMs<10U, 50U, 1000U, COMPILED_STOP_PULSE_MS>(
      config.stopPulseTenMs);
}

inline uint32_t runtimeMaxSinglePressMs(const RuntimeConfig &config) {
  return runtimeScaledMs<100U, 100U, 5000U, COMPILED_MAX_SINGLE_PRESS_MS>(
      config.maxSinglePressHundredMs);
}

inline void setRuntimeStopPulseMs(RuntimeConfig &config, uint32_t ms) {
  setRuntimeScaledMs<10U, 50U, 1000U>(config.stopPulseTenMs, ms);
}

inline void setRuntimeMaxSinglePressMs(RuntimeConfig &config, uint32_t ms) {
  setRuntimeScaledMs<100U, 100U, 5000U>(config.maxSinglePressHundredMs, ms);
}

inline uint32_t runtimeReedConfirmTimeoutMs(const RuntimeConfig &config) {
  return runtimeScaledMs<100U, MIN_REED_CONFIRM_TIMEOUT_MS,
                         MAX_REED_CONFIRM_TIMEOUT_MS,
                         COMPILED_REED_CONFIRM_TIMEOUT_MS>(
      config.reedConfirmTimeoutHundredMs);
}

inline void setRuntimeReedConfirmTimeoutMs(RuntimeConfig &config, uint32_t ms) {
  setRuntimeScaledMs<100U, MIN_REED_CONFIRM_TIMEOUT_MS,
                     MAX_REED_CONFIRM_TIMEOUT_MS>(
      config.reedConfirmTimeoutHundredMs, ms);
}

inline uint32_t runtimeShotReactTimeoutMs(const RuntimeConfig &config) {
  // Seconds-based field: the [3,30] s range equals [3000,30000] ms scaled.
  return runtimeScaledMs<1000U,
                         static_cast<uint32_t>(MIN_SHOT_REACT_TIMEOUT_S) *
                             1000U,
                         static_cast<uint32_t>(MAX_SHOT_REACT_TIMEOUT_S) *
                             1000U,
                         COMPILED_SHOT_REACT_TIMEOUT_MS>(
      config.shotReactTimeoutS);
}

inline uint8_t runtimeShotReactTimeoutS(const RuntimeConfig &config) {
  return static_cast<uint8_t>(runtimeShotReactTimeoutMs(config) / 1000U);
}

struct CycleConfigSnapshot {
  uint8_t bbwAlgorithm = static_cast<uint8_t>(BbwAlgorithm::LINEAR_EWMA);
  uint8_t bbwAlpha = DEFAULT_BBW_EWMA_ALPHA;
  uint8_t bbwProfileVersion = BBW_PROFILE_VERSION;
  uint32_t bbwLearningGeneration = 0;
  uint32_t revision = 1;
  uint16_t goalWeightDg = DEFAULT_GOAL_WEIGHT_DG;
  float weightOffsetG = DEFAULT_WEIGHT_OFFSET_G;
  bool autoTare = true;
  bool touchStopFallbackEnabled = true;
  uint32_t postTareBaselineGraceMs = DEFAULT_POST_TARE_BASELINE_GRACE_MS;
  bool timerOnly = false;
  bool canTareStartTimer = true;
  uint32_t scaleTimerStopExtraDelayMs = DEFAULT_SCALE_TIMER_STOP_EXTRA_DELAY_MS;
  uint32_t dripDelayMs = DEFAULT_DRIP_DELAY_MS;
  bool firstDropBeep = true;
  bool paddleReturnReminderBeep = true;
  uint32_t paddleReturnReminderIntervalMs =
      DEFAULT_PADDLE_RETURN_REMINDER_INTERVAL_MS;
  uint32_t paddleReturnReminderMaxDurationMs =
      DEFAULT_PADDLE_RETURN_REMINDER_MAX_DURATION_MS;
  uint8_t paddleMode = static_cast<uint8_t>(PaddleMode::NATURAL);
  uint32_t rinseDurationMs = DEFAULT_RINSE_DURATION_MS;
  bool rinseEnabled = false;
  bool autoRetare = true;
  // Drip settle time and maximum wait (see dripDelayMs); fill padding.
  uint16_t dripSettleMs = DEFAULT_DRIP_SETTLE_MS;
  uint32_t retareWindowMs = DEFAULT_RETARE_WINDOW_MS;
  float minimumCupWeightG = DEFAULT_MINIMUM_CUP_WEIGHT_G;
  uint8_t retareStabilitySamples = DEFAULT_RETARE_STABILITY_SAMPLES;
  uint16_t dripMaxWaitMs = DEFAULT_DRIP_MAX_WAIT_MS;
  float retareStabilityToleranceG = DEFAULT_RETARE_STABILITY_TOLERANCE_G;
  uint32_t retareStabilityMaxGapMs = DEFAULT_RETARE_STABILITY_MAX_GAP_MS;
  uint32_t retareStabilityMinDurationMs = DEFAULT_RETARE_STABILITY_MIN_DURATION_MS;
  uint32_t bbwProtectionMs = DEFAULT_BBW_PROTECTION_MS;
  uint32_t operationalWallMs = DEFAULT_OPERATIONAL_WALL_MS;
  bool fastSideEnabled = true;
  uint8_t fastCurveHardnessPct = RAMP_HARDNESS_PCT_UNSET;
  uint16_t fastMarginDg = DEFAULT_FAST_MARGIN_DG;
  uint32_t fastBeforeMs = DEFAULT_FAST_BEFORE_MS;
  bool slowSideEnabled = true;
  uint8_t slowCurveHardnessPct = RAMP_HARDNESS_PCT_UNSET;
  uint16_t slowMarginDg = DEFAULT_SLOW_MARGIN_DG;
  uint32_t slowAfterMs = DEFAULT_SLOW_AFTER_MS;
  uint16_t fastRampMs = DEFAULT_RAMP_MS;
  uint16_t slowRampMs = DEFAULT_RAMP_MS;
  uint8_t fastCurve = RAMP_CURVE_EVEN;
  uint8_t fastCurveHardness = RAMP_HARDNESS_SOFT;
  uint8_t slowCurve = RAMP_CURVE_EVEN;
  uint8_t slowCurveHardness = RAMP_HARDNESS_SOFT;
  bool scaleLossEnabled = true;
  uint32_t scaleLossFixedMs = 0;
  bool cupProtectionEnabled = true;
  bool stopIfCupRemoved = true;
  bool requireCupToStart = false;
  bool avoidAccidentalTouchEnabled = true;
  float cupRemovedWeightG = DEFAULT_CUP_REMOVED_WEIGHT_G;
};

inline CycleConfigSnapshot snapshotConfig(const RuntimeConfig &config) {
  CycleConfigSnapshot snapshot;
  snapshot.revision = config.revision;
  snapshot.goalWeightDg = config.goalWeightDg;
  snapshot.weightOffsetG = config.weightOffsetG;
  snapshot.autoTare = config.autoTare;
  snapshot.postTareBaselineGraceMs = config.postTareBaselineGraceMs;
  snapshot.timerOnly = config.timerOnly;
  snapshot.canTareStartTimer = config.canTareStartTimer;
  snapshot.scaleTimerStopExtraDelayMs = config.scaleTimerStopExtraDelayMs;
  snapshot.dripDelayMs = config.dripDelayMs;
  snapshot.dripSettleMs = config.dripSettleMs;
  snapshot.dripMaxWaitMs = config.dripMaxWaitMs;
  snapshot.firstDropBeep = config.firstDropBeep;
  snapshot.paddleReturnReminderBeep = config.paddleReturnReminderBeep;
  snapshot.paddleReturnReminderIntervalMs =
      config.paddleReturnReminderIntervalMs;
  snapshot.paddleReturnReminderMaxDurationMs =
      config.paddleReturnReminderMaxDurationMs;
  snapshot.paddleMode = config.paddleMode;
  snapshot.rinseDurationMs = config.rinseDurationMs;
  snapshot.rinseEnabled = config.rinseEnabled;
  snapshot.autoRetare = config.autoRetare;
  snapshot.retareWindowMs = config.retareWindowMs;
  snapshot.minimumCupWeightG = config.minimumCupWeightG;
  snapshot.retareStabilitySamples = config.retareStabilitySamples;
  snapshot.retareStabilityToleranceG = config.retareStabilityToleranceG;
  snapshot.retareStabilityMaxGapMs = config.retareStabilityMaxGapMs;
  snapshot.retareStabilityMinDurationMs = config.retareStabilityMinDurationMs;
  snapshot.bbwProtectionMs = config.bbwProtectionMs;
  snapshot.operationalWallMs = config.operationalWallMs;
  snapshot.fastSideEnabled = config.fastSideEnabled;
  snapshot.fastMarginDg = config.fastMarginDg;
  snapshot.fastBeforeMs = config.fastBeforeMs;
  snapshot.slowSideEnabled = config.slowSideEnabled;
  snapshot.slowMarginDg = config.slowMarginDg;
  snapshot.slowAfterMs = config.slowAfterMs;
  snapshot.fastRampMs = config.fastRampMs;
  snapshot.slowRampMs = config.slowRampMs;
  snapshot.fastCurve = config.fastCurve;
  snapshot.fastCurveHardness = config.fastCurveHardness;
  snapshot.fastCurveHardnessPct = config.fastCurveHardnessPct;
  snapshot.slowCurve = config.slowCurve;
  snapshot.slowCurveHardness = config.slowCurveHardness;
  snapshot.slowCurveHardnessPct = config.slowCurveHardnessPct;
  snapshot.scaleLossEnabled = config.scaleLossEnabled;
  snapshot.scaleLossFixedMs = config.scaleLossFixedMs;
  snapshot.cupProtectionEnabled = config.cupProtectionEnabled;
  snapshot.stopIfCupRemoved = config.stopIfCupRemoved;
  snapshot.requireCupToStart = config.requireCupToStart;
  snapshot.avoidAccidentalTouchEnabled = config.avoidAccidentalTouchEnabled;
  snapshot.touchStopFallbackEnabled = config.touchStopFallbackEnabled;
  snapshot.cupRemovedWeightG = config.cupRemovedWeightG;
  return snapshot;
}

enum class ConfigValidationError : uint8_t {
  NONE,
  GOAL_WEIGHT,
  WEIGHT_OFFSET,
  RINSE_GESTURE,
  RINSE_DURATION,
  RETARE_WINDOW,
  MINIMUM_CUP_WEIGHT,
  RETARE_STABILITY_SAMPLES,
  RETARE_STABILITY_TOLERANCE,
  RETARE_STABILITY_MAX_GAP,
  RETARE_STABILITY_MIN_DURATION,
  RETARE_STABILITY_RELATION,
  BBW_PROTECTION_TIMEOUT,
  BBW_PROTECTION_RETARE_RELATION,
  OPERATIONAL_WALL,
  PADDLE_REMINDER_INTERVAL,
  PADDLE_REMINDER_MAX_DURATION,
  TIMING_RELATION,
  COMBINED_TARE_REQUIRES_AUTOTARE,
  POST_TARE_BASELINE_GRACE,
  SCALE_TIMER_STOP_EXTRA_DELAY,
  TIMEZONE_ID,
  NTP_SERVER_PRESET,
  NTP_SERVER_CUSTOM,
  FAST_MARGIN,
  FAST_BEFORE,
  SLOW_MARGIN,
  SLOW_AFTER,
  SCALE_LOSS_FIXED,
  WEIGHT_OFFSET_BASELINE,
  SCALE_MAC_CACHE_MODE,
  ALERT_OUTPUT_CHANNEL,
  EXTENDED_PULSE_RATE,
  SLOW_EXTENDED_PULSE_RATE,
  BOOKOO_CONNECT_BEEP_LEVEL,
  NO_SCALE_BBW_MODE,
  LAST_SHOT_COOLDOWN,
  DRIP_DELAY,
  SERIAL_LOG_LEVEL,
  RING_RETAIN_LOG_LEVEL,
  PADDLE_MODE,
  CUP_REMOVED_WEIGHT,
  STOP_PULSE,
  MAX_SINGLE_PRESS,
  REED_CONFIRM_TIMEOUT,
  SHOT_REACT_TIMEOUT,
  SCHEDULED_RESTART,
  FAST_RAMP,
  FAST_CURVE,
  SLOW_RAMP,
  SLOW_CURVE,
  DRIP_SETTLE,
  DRIP_MAX_WAIT
};

constexpr size_t MAX_SHOT_PRESETS = 8;
constexpr size_t SHOT_PRESET_NAME_CAPACITY = 24;
// Permanent factory presets (Restore available, never deletable): ids 1–4
// plus the two reserved ones. Ristretto and Manual use reserved ids because
// user presets are allocated from 5 and shot history is keyed by preset id.
constexpr uint8_t FACTORY_PRESET_ID_DOUBLE_ADAPTIVE = 1;
constexpr uint8_t FACTORY_PRESET_ID_SINGLE_ADAPTIVE = 2;
constexpr uint8_t FACTORY_PRESET_ID_DOUBLE_FIXED = 3;
constexpr uint8_t FACTORY_PRESET_ID_SINGLE_FIXED = 4;
constexpr uint8_t FACTORY_PRESET_COUNT = 4;
constexpr uint8_t FACTORY_PRESET_ID_RISTRETTO = 254;
constexpr uint8_t FACTORY_PRESET_ID_MANUAL = 255;
inline bool factoryShotPresetId(uint8_t id) {
  return (id >= 1 && id <= FACTORY_PRESET_COUNT) ||
         id == FACTORY_PRESET_ID_RISTRETTO || id == FACTORY_PRESET_ID_MANUAL;
}
constexpr float FACTORY_SINGLE_WEIGHT_OFFSET_G = DEFAULT_WEIGHT_OFFSET_G;
constexpr uint16_t FACTORY_SINGLE_GOAL_WEIGHT_DG = 180;
constexpr uint16_t FACTORY_SINGLE_FAST_MARGIN_DG = 40;
constexpr uint16_t FACTORY_SINGLE_ADAPTIVE_FAST_MARGIN_DG = 30;
constexpr uint16_t FACTORY_SINGLE_SLOW_MARGIN_DG = 15;
constexpr uint32_t FACTORY_SINGLE_FAST_BEFORE_MS = 23000;
constexpr uint32_t FACTORY_SINGLE_SLOW_AFTER_MS = 32000;
constexpr uint16_t FACTORY_SINGLE_DOSE_DG = 90;

// Ristretto cuts the Double recipe early (1:1.5) without a finer grind. The
// window maps the Double band through the shared pour trajectory: with the
// preinfusion phase P kept whole and the main pour scaled by 27/36,
// t = P + 0.75 * (T_double - P), giving [22.0, 28.75] s at P = 7 s (rounded
// to the 500 ms grid) and a 25.5 s center. The 92.0 °C brew target rounds
// the shorter extraction.
constexpr uint16_t FACTORY_RISTRETTO_GOAL_WEIGHT_DG = 270;
constexpr uint32_t FACTORY_RISTRETTO_FAST_BEFORE_MS = 22000;
constexpr uint32_t FACTORY_RISTRETTO_SLOW_AFTER_MS = 29000;
constexpr uint16_t FACTORY_RISTRETTO_BREW_TARGET_DECI_C = 920;

// Largest encoded settings blob any firmware may write or must read. It never
// shrinks, so earlier firmware can still read a later blob. The 101-page nvs
// partition keeps ample room for both slots.
constexpr size_t PERSISTED_SETTINGS_NVS_BUDGET = 4096;

enum class PresetAction : uint8_t {
  APPLY = 0,
  SAVE = 1,
  CREATE = 2,
  DELETE = 3,
  DUPLICATE = 4,
  RENAME = 5,
  RESTORE_FACTORY_VALUES = 6,
  NEW_COFFEE = 7,  // Restarts the preset's shot statistics.
  RESTORE_FACTORY_RECIPE = 8  // Factory values; the learned data stays.
};

// Recipe fields a preset save carries; a save writes only the present ones.
enum PresetRecipeField : uint32_t {
  PRESET_RECIPE_BREW_BY_WEIGHT = 1U << 0,
  PRESET_RECIPE_GOAL_WEIGHT = 1U << 1,
  PRESET_RECIPE_OPERATIONAL_WALL = 1U << 2,
  PRESET_RECIPE_BBW_PROTECTION = 1U << 3,
  PRESET_RECIPE_FAST_ENABLED = 1U << 4,
  PRESET_RECIPE_FAST_MARGIN = 1U << 5,
  PRESET_RECIPE_FAST_BEFORE = 1U << 6,
  PRESET_RECIPE_SLOW_ENABLED = 1U << 7,
  PRESET_RECIPE_SLOW_MARGIN = 1U << 8,
  PRESET_RECIPE_SLOW_AFTER = 1U << 9,
  PRESET_RECIPE_SCALE_LOSS_FIXED = 1U << 10,
  PRESET_RECIPE_FAST_RAMP = 1U << 11,
  PRESET_RECIPE_FAST_CURVE = 1U << 12,
  PRESET_RECIPE_FAST_CURVE_HARDNESS = 1U << 13,
  PRESET_RECIPE_SLOW_RAMP = 1U << 14,
  PRESET_RECIPE_SLOW_CURVE = 1U << 15,
  PRESET_RECIPE_SLOW_CURVE_HARDNESS = 1U << 16,
  PRESET_RECIPE_ALL = (1U << 17) - 1U,
};

#include "domain/OpenBrewByWeightPresetTypes.inc"

inline uint32_t effectiveRetareWindowMs(const RuntimeConfig &config) {
  return config.autoRetare ? config.retareWindowMs : 0U;
}

inline uint32_t minimumBbwProtectionMs(const RuntimeConfig &config) {
  return effectiveRetareWindowMs(config) + MIN_BBW_PROTECTION_AFTER_RETARE_MS;
}

inline ConfigValidationError validateRuntimeConfig(
    const RuntimeConfig &config) {
  if (config.goalWeightDg < MIN_GOAL_WEIGHT_DG ||
      config.goalWeightDg > MAX_GOAL_WEIGHT_DG) {
    return ConfigValidationError::GOAL_WEIGHT;
  }
  if (!std::isfinite(config.weightOffsetG) || config.weightOffsetG < 0.0f ||
      config.weightOffsetG > MAX_OFFSET_G) {
    return ConfigValidationError::WEIGHT_OFFSET;
  }
  if (!std::isfinite(config.weightOffsetBaselineG) ||
      config.weightOffsetBaselineG < 0.0f ||
      config.weightOffsetBaselineG > MAX_OFFSET_G) {
    return ConfigValidationError::WEIGHT_OFFSET_BASELINE;
  }
  if (config.rinseGestureMs < 100 || config.rinseGestureMs > 5000) {
    return ConfigValidationError::RINSE_GESTURE;
  }
  if (config.rinseDurationMs < 500 || config.rinseDurationMs > 10000) {
    return ConfigValidationError::RINSE_DURATION;
  }
  if (config.retareWindowMs < MIN_RETARE_WINDOW_MS ||
      config.retareWindowMs > MAX_RETARE_WINDOW_MS) {
    return ConfigValidationError::RETARE_WINDOW;
  }
  if (!std::isfinite(config.minimumCupWeightG) ||
      config.minimumCupWeightG < MIN_MINIMUM_CUP_WEIGHT_G ||
      config.minimumCupWeightG > MAX_MINIMUM_CUP_WEIGHT_G) {
    return ConfigValidationError::MINIMUM_CUP_WEIGHT;
  }
  if (config.retareStabilitySamples < MIN_RETARE_STABILITY_SAMPLES ||
      config.retareStabilitySamples > MAX_RETARE_STABILITY_SAMPLES) {
    return ConfigValidationError::RETARE_STABILITY_SAMPLES;
  }
  if (!std::isfinite(config.retareStabilityToleranceG) ||
      config.retareStabilityToleranceG < MIN_RETARE_STABILITY_TOLERANCE_G ||
      config.retareStabilityToleranceG > MAX_RETARE_STABILITY_TOLERANCE_G) {
    return ConfigValidationError::RETARE_STABILITY_TOLERANCE;
  }
  if (config.retareStabilityMaxGapMs < MIN_RETARE_STABILITY_MAX_GAP_MS ||
      config.retareStabilityMaxGapMs > MAX_RETARE_STABILITY_MAX_GAP_MS) {
    return ConfigValidationError::RETARE_STABILITY_MAX_GAP;
  }
  if (config.retareStabilityMinDurationMs >
      MAX_RETARE_STABILITY_MIN_DURATION_MS) {
    return ConfigValidationError::RETARE_STABILITY_MIN_DURATION;
  }
  if (config.retareStabilityMinDurationMs > config.retareWindowMs) {
    return ConfigValidationError::RETARE_STABILITY_RELATION;
  }
  if (config.retareStabilityMinDurationMs > 0U &&
      config.retareStabilityMinDurationMs >
          static_cast<uint32_t>(config.retareStabilitySamples) *
              config.retareStabilityMaxGapMs) {
    return ConfigValidationError::RETARE_STABILITY_RELATION;
  }
  if (config.bbwProtectionMs < MIN_BBW_PROTECTION_MS ||
      config.bbwProtectionMs > MAX_BBW_PROTECTION_MS) {
    return ConfigValidationError::BBW_PROTECTION_TIMEOUT;
  }
  if (config.bbwProtectionMs <
      minimumBbwProtectionMs(config)) {
    return ConfigValidationError::BBW_PROTECTION_RETARE_RELATION;
  }
  if (config.operationalWallMs < 5000 ||
      config.operationalWallMs > HARD_MAX_CIRCUIT_CLOSED_MS) {
    return ConfigValidationError::OPERATIONAL_WALL;
  }
  if (config.paddleReturnReminderIntervalMs <
          MIN_PADDLE_RETURN_REMINDER_INTERVAL_MS ||
      config.paddleReturnReminderIntervalMs >
          MAX_PADDLE_RETURN_REMINDER_INTERVAL_MS) {
    return ConfigValidationError::PADDLE_REMINDER_INTERVAL;
  }
  if (config.paddleReturnReminderMaxDurationMs <
          MIN_PADDLE_RETURN_REMINDER_MAX_DURATION_MS ||
      config.paddleReturnReminderMaxDurationMs >
          MAX_PADDLE_RETURN_REMINDER_MAX_DURATION_MS ||
      config.paddleReturnReminderMaxDurationMs <
          config.paddleReturnReminderIntervalMs) {
    return ConfigValidationError::PADDLE_REMINDER_MAX_DURATION;
  }
  // Retare and BBW protection run in parallel from paddle ON — each alone
  // must fit under the machine circuit wall (do not sum them).
  if (!(config.rinseGestureMs < config.operationalWallMs) ||
      config.rinseDurationMs > config.operationalWallMs ||
      config.retareWindowMs > config.operationalWallMs ||
      config.bbwProtectionMs > config.operationalWallMs) {
    return ConfigValidationError::TIMING_RELATION;
  }
  if (config.canTareStartTimer && !config.autoTare) {
    return ConfigValidationError::COMBINED_TARE_REQUIRES_AUTOTARE;
  }
  if (config.postTareBaselineGraceMs < MIN_POST_TARE_BASELINE_GRACE_MS ||
      config.postTareBaselineGraceMs > MAX_POST_TARE_BASELINE_GRACE_MS) {
    return ConfigValidationError::POST_TARE_BASELINE_GRACE;
  }
  if (config.scaleTimerStopExtraDelayMs > MAX_SCALE_TIMER_STOP_EXTRA_DELAY_MS) {
    return ConfigValidationError::SCALE_TIMER_STOP_EXTRA_DELAY;
  }
  if (!validTimeZoneState(config)) {
    return ConfigValidationError::TIMEZONE_ID;
  }
  if (config.ntpServerPreset >
      static_cast<uint8_t>(NtpServerPreset::NIST)) {
    return ConfigValidationError::NTP_SERVER_PRESET;
  }
  if (config.ntpServerCustom[0] != '\0' &&
      !validNtpHostname(config.ntpServerCustom)) {
    return ConfigValidationError::NTP_SERVER_CUSTOM;
  }
  if (!validScaleMacCacheMode(config.scaleMacCacheMode)) {
    return ConfigValidationError::SCALE_MAC_CACHE_MODE;
  }
  if (!validAlertOutputChannel(config.alertOutputChannel)) {
    return ConfigValidationError::ALERT_OUTPUT_CHANNEL;
  }
  if (!validExtendedPulseRate(config.buzzerExtendedPulseRate)) {
    return ConfigValidationError::EXTENDED_PULSE_RATE;
  }
  if (!validExtendedPulseRate(config.buzzerSlowExtendedPulseRate)) {
    return ConfigValidationError::SLOW_EXTENDED_PULSE_RATE;
  }
  if (!validBookooVolume(config.bookooVolume)) {
    return ConfigValidationError::BOOKOO_CONNECT_BEEP_LEVEL;
  }
  if (!validNoScaleBbwMode(config.noScaleBbwMode)) {
    return ConfigValidationError::NO_SCALE_BBW_MODE;
  }
  if (config.lastShotCooldownMs < MIN_LAST_SHOT_COOLDOWN_MS ||
      config.lastShotCooldownMs > MAX_LAST_SHOT_COOLDOWN_MS) {
    return ConfigValidationError::LAST_SHOT_COOLDOWN;
  }
  if (config.dripDelayMs > MAX_DRIP_DELAY_MS) {
    return ConfigValidationError::DRIP_DELAY;
  }
  if (config.dripSettleMs < MIN_DRIP_SETTLE_MS || config.dripSettleMs > MAX_DRIP_SETTLE_MS) {
    return ConfigValidationError::DRIP_SETTLE;
  }
  if (config.dripMaxWaitMs < MIN_DRIP_MAX_WAIT_MS || config.dripMaxWaitMs > MAX_DRIP_MAX_WAIT_MS ||
      config.dripMaxWaitMs < config.dripDelayMs) {
    return ConfigValidationError::DRIP_MAX_WAIT;
  }
  if (config.stopPulseTenMs != 0 &&
      (config.stopPulseTenMs < 5 || config.stopPulseTenMs > 100)) {
    return ConfigValidationError::STOP_PULSE;
  }
  if (config.maxSinglePressHundredMs > 50) {
    return ConfigValidationError::MAX_SINGLE_PRESS;
  }
  if (config.reedConfirmTimeoutHundredMs != 0 &&
      (config.reedConfirmTimeoutHundredMs < 2 ||
       config.reedConfirmTimeoutHundredMs > 50)) {
    return ConfigValidationError::REED_CONFIRM_TIMEOUT;
  }
  if (config.shotReactTimeoutS != 0 &&
      (config.shotReactTimeoutS < MIN_SHOT_REACT_TIMEOUT_S ||
       config.shotReactTimeoutS > MAX_SHOT_REACT_TIMEOUT_S)) {
    return ConfigValidationError::SHOT_REACT_TIMEOUT;
  }
  if (config.ringRetainLogLevel >
      static_cast<uint8_t>(LogLevel::NONE)) {
    return ConfigValidationError::RING_RETAIN_LOG_LEVEL;
  }
  if (config.serialLogLevel > static_cast<uint8_t>(LogLevel::NONE)) {
    return ConfigValidationError::SERIAL_LOG_LEVEL;
  }
  if (!validPaddleMode(config.paddleMode)) {
    return ConfigValidationError::PADDLE_MODE;
  }
  if (!std::isfinite(config.cupRemovedWeightG) ||
      config.cupRemovedWeightG < MIN_CUP_REMOVED_WEIGHT_G ||
      config.cupRemovedWeightG > MAX_CUP_REMOVED_WEIGHT_G) {
    return ConfigValidationError::CUP_REMOVED_WEIGHT;
  }
  // Smooth-cut recipe: the window is always valid; a side's margin
  // is checked only while that side is on.
  if (config.fastSideEnabled &&
      (config.fastMarginDg < MIN_SIDE_MARGIN_DG ||
       config.fastMarginDg > MAX_SIDE_MARGIN_DG ||
       config.fastMarginDg > config.goalWeightDg / 2 ||
       config.goalWeightDg + config.fastMarginDg > MAX_GOAL_WEIGHT_DG)) {
    return ConfigValidationError::FAST_MARGIN;
  }
  if (config.slowSideEnabled &&
      (config.slowMarginDg < MIN_SIDE_MARGIN_DG ||
       config.slowMarginDg > MAX_SIDE_MARGIN_DG ||
       config.goalWeightDg < MIN_SLOW_FLOOR_DG + config.slowMarginDg)) {
    return ConfigValidationError::SLOW_MARGIN;
  }
  if (config.fastBeforeMs % WINDOW_STEP_MS != 0 ||
      config.fastBeforeMs < config.bbwProtectionMs + MIN_WINDOW_AFTER_DELAY_MS ||
      config.fastBeforeMs + MIN_WINDOW_SPAN_MS > config.slowAfterMs) {
    return ConfigValidationError::FAST_BEFORE;
  }
  if (config.slowAfterMs % WINDOW_STEP_MS != 0 ||
      config.slowAfterMs + MIN_WINDOW_BEFORE_WALL_MS > config.operationalWallMs) {
    return ConfigValidationError::SLOW_AFTER;
  }
  // A side's transition, like its margin, is checked only while it is on.
  const auto rampValid = [](uint16_t ms) { return ms <= MAX_RAMP_MS && ms % RAMP_STEP_MS == 0; };
  if (config.fastSideEnabled && !rampValid(config.fastRampMs)) return ConfigValidationError::FAST_RAMP;
  if (config.fastSideEnabled && !rampChoiceValid(config.fastCurve, config.fastCurveHardness,
                                                 config.fastCurveHardnessPct))
    return ConfigValidationError::FAST_CURVE;
  if (config.slowSideEnabled && !rampValid(config.slowRampMs)) return ConfigValidationError::SLOW_RAMP;
  if (config.slowSideEnabled && !rampChoiceValid(config.slowCurve, config.slowCurveHardness,
                                                 config.slowCurveHardnessPct))
    return ConfigValidationError::SLOW_CURVE;
  if (config.scaleLossFixedMs != 0 &&
      (config.scaleLossFixedMs < config.bbwProtectionMs ||
       config.scaleLossFixedMs > config.operationalWallMs)) {
    return ConfigValidationError::SCALE_LOSS_FIXED;
  }
  if (config.scheduledRestartEnabled > 1 ||
      config.scheduledRestartMinuteOfDay >= 24 * 60) {
    return ConfigValidationError::SCHEDULED_RESTART;
  }
  return ConfigValidationError::NONE;
}

inline const char *configValidationErrorName(ConfigValidationError error) {
  switch (error) {
    case ConfigValidationError::NONE: return "none";
    case ConfigValidationError::GOAL_WEIGHT: return "goalWeightG";
    case ConfigValidationError::WEIGHT_OFFSET: return "weightOffsetG";
    case ConfigValidationError::RINSE_GESTURE: return "rinseGestureMs";
    case ConfigValidationError::RINSE_DURATION: return "rinseDurationMs";
    case ConfigValidationError::RETARE_WINDOW: return "retareWindowMs";
    case ConfigValidationError::MINIMUM_CUP_WEIGHT: return "minimumCupWeightG";
    case ConfigValidationError::RETARE_STABILITY_SAMPLES:
      return "retareStabilitySamples";
    case ConfigValidationError::RETARE_STABILITY_TOLERANCE:
      return "retareStabilityToleranceG";
    case ConfigValidationError::RETARE_STABILITY_MAX_GAP:
      return "retareStabilityMaxGapMs";
    case ConfigValidationError::RETARE_STABILITY_MIN_DURATION:
      return "retareStabilityMinDurationMs";
    case ConfigValidationError::RETARE_STABILITY_RELATION:
      return "retareStabilityRelation";
    case ConfigValidationError::BBW_PROTECTION_TIMEOUT:
      return "bbwProtectionMs";
    case ConfigValidationError::BBW_PROTECTION_RETARE_RELATION:
      return "bbwProtectionRetareRelation";
    case ConfigValidationError::OPERATIONAL_WALL:
      return "operationalWallMs";
    case ConfigValidationError::PADDLE_REMINDER_INTERVAL:
      return "paddleReturnReminderIntervalMs";
    case ConfigValidationError::PADDLE_REMINDER_MAX_DURATION:
      return "paddleReturnReminderMaxDurationMs";
    case ConfigValidationError::TIMING_RELATION: return "timingRelation";
    case ConfigValidationError::COMBINED_TARE_REQUIRES_AUTOTARE:
      return "canTareStartTimer";
    case ConfigValidationError::POST_TARE_BASELINE_GRACE:
      return "postTareBaselineGraceMs";
    case ConfigValidationError::SCALE_TIMER_STOP_EXTRA_DELAY:
      return "scaleTimerStopExtraDelayMs";
    case ConfigValidationError::TIMEZONE_ID:
      return "timezoneId";
    case ConfigValidationError::NTP_SERVER_PRESET:
      return "ntpServerPreset";
    case ConfigValidationError::NTP_SERVER_CUSTOM:
      return "ntpServerCustom";
    case ConfigValidationError::FAST_MARGIN:
      return "fastMarginG";
    case ConfigValidationError::FAST_BEFORE:
      return "fastBeforeS";
    case ConfigValidationError::SLOW_MARGIN:
      return "slowMarginG";
    case ConfigValidationError::SLOW_AFTER:
      return "slowAfterS";
    case ConfigValidationError::SCALE_LOSS_FIXED:
      return "scaleLossFixedS";
    case ConfigValidationError::WEIGHT_OFFSET_BASELINE:
      return "weightOffsetBaselineG";
    case ConfigValidationError::SCALE_MAC_CACHE_MODE:
      return "scaleMacCacheMode";
    case ConfigValidationError::ALERT_OUTPUT_CHANNEL:
      return "alertOutputChannel";
    case ConfigValidationError::EXTENDED_PULSE_RATE:
      return "buzzerExtendedPulseRate";
    case ConfigValidationError::SLOW_EXTENDED_PULSE_RATE:
      return "buzzerSlowExtendedPulseRate";
    case ConfigValidationError::BOOKOO_CONNECT_BEEP_LEVEL:
      return "bookooVolume";
    case ConfigValidationError::NO_SCALE_BBW_MODE:
      return "noScaleBbwMode";
    case ConfigValidationError::LAST_SHOT_COOLDOWN:
      return "lastShotCooldownMs";
    case ConfigValidationError::DRIP_DELAY:
      return "dripDelayMs";
    case ConfigValidationError::DRIP_SETTLE:
      return "dripSettleMs";
    case ConfigValidationError::DRIP_MAX_WAIT:
      return "dripMaxWaitMs";
    case ConfigValidationError::SERIAL_LOG_LEVEL:
      return "serialLogLevel";
    case ConfigValidationError::STOP_PULSE:
      return "stopPulseMs";
    case ConfigValidationError::MAX_SINGLE_PRESS:
      return "maxSinglePressMs";
    case ConfigValidationError::REED_CONFIRM_TIMEOUT:
      return "reedConfirmTimeoutMs";
    case ConfigValidationError::SHOT_REACT_TIMEOUT:
      return "shotReactTimeoutS";
    case ConfigValidationError::RING_RETAIN_LOG_LEVEL:
      return "ringRetainLogLevel";
    case ConfigValidationError::PADDLE_MODE:
      return "paddleMode";
    case ConfigValidationError::CUP_REMOVED_WEIGHT:
      return "cupRemovedWeightG";
    case ConfigValidationError::SCHEDULED_RESTART:
      return "scheduledRestartMinuteOfDay";
    case ConfigValidationError::FAST_RAMP:
      return "fastRampS";
    case ConfigValidationError::FAST_CURVE:
      return "fastCurve";
    case ConfigValidationError::SLOW_RAMP:
      return "slowRampS";
    case ConfigValidationError::SLOW_CURVE:
      return "slowCurve";
  }
  return "unknown";
}


inline bool boundedCString(const char *value, size_t capacity,
                           size_t *length = nullptr) {
  if (value == nullptr || capacity == 0) {
    return false;
  }
  size_t count = 0;
  while (count < capacity && value[count] != '\0') {
    ++count;
  }
  if (count == capacity) {
    return false;
  }
  if (length != nullptr) {
    *length = count;
  }
  return true;
}

inline bool validWifiSsid(const char *ssid) {
  size_t length = 0;
  return boundedCString(ssid, WIFI_SSID_CAPACITY, &length) && length >= 1 &&
         length <= 32;
}

inline bool validWifiPassword(const char *password, bool openNetwork) {
  size_t length = 0;
  if (!boundedCString(password, WIFI_PASSWORD_CAPACITY, &length)) {
    return false;
  }
  return openNetwork ? length == 0 : length >= 8 && length <= 63;
}

inline bool shouldReuseSavedWifiCredentials(const char *ssid,
                                            const char *password,
                                            bool openNetwork,
                                            bool staConfigured,
                                            const char *savedSsid,
                                            bool savedOpen) {
  return password != nullptr && password[0] == '\0' && staConfigured &&
         validWifiSsid(ssid) && validWifiSsid(savedSsid) &&
         strcmp(ssid, savedSsid) == 0 && openNetwork == savedOpen;
}

// Host-testable Wi-Fi modem-sleep policy. Device maps NONE/MIN_MODEM onto
// WIFI_PS_NONE / WIFI_PS_MIN_MODEM. Never MAX_MODEM or WIFI_OFF.
// Admin "Wi-Fi sleep" is sticky: scale connect/GATT-up does not flip PS.
enum class WifiPowerSaveMode : uint8_t { NONE = 0, MIN_MODEM = 1 };

inline WifiPowerSaveMode desiredWifiPowerSave(bool sleepAllowed, bool apActive,
                                              bool staAssociated,
                                              bool otaBusy) {
  if (!sleepAllowed || apActive || !staAssociated || otaBusy) {
    return WifiPowerSaveMode::NONE;
  }
  return WifiPowerSaveMode::MIN_MODEM;
}

// Settings / shot-store NVS flushes. Defer while a shot (or machine circuit)
// is busy or the scale is mid-connect; dirty state stays in RAM.
inline bool durableFlashWriteAllowed(bool shotOrMachineBusy,
                                     bool scaleMidConnect) {
  return !shotOrMachineBusy && !scaleMidConnect;
}

// A scale connection defers starting a station association, but never longer
// than this after a lost link (downSinceMs, 0 = link not lost): a scale that
// keeps failing to connect must not keep the controller off the network.
constexpr uint32_t STA_SCALE_DEFER_LIMIT_MS = 60000;
inline bool scaleDefersStation(bool connecting, uint32_t downSinceMs,
                               uint32_t nowMs) {
  return connecting &&
         (downSinceMs == 0 || nowMs - downSinceMs < STA_SCALE_DEFER_LIMIT_MS);
}

// Live STA power-save reported by the driver (diagnostic). May be MAX_MODEM
// if IDF restored it; applyWifiPowerSave never requests that.
enum class WifiPsLive : uint8_t {
  UNKNOWN = 0,
  NONE = 1,
  MIN_MODEM = 2,
  MAX_MODEM = 3
};

inline const char *wifiPsLiveName(WifiPsLive ps) {
  switch (ps) {
    case WifiPsLive::NONE:
      return "NONE";
    case WifiPsLive::MIN_MODEM:
      return "MIN_MODEM";
    case WifiPsLive::MAX_MODEM:
      return "MAX_MODEM";
    default:
      return "UNKNOWN";
  }
}

inline bool validDevicePassword(const char *password) {
  return validWifiPassword(password, false);
}

inline bool ipv4IsZero(const uint8_t ip[4]) {
  return ip != nullptr && ip[0] == 0 && ip[1] == 0 && ip[2] == 0 && ip[3] == 0;
}

inline uint32_t ipv4ToHostOrder(const uint8_t ip[4]) {
  if (ip == nullptr) {
    return 0;
  }
  return (static_cast<uint32_t>(ip[0]) << 24) |
         (static_cast<uint32_t>(ip[1]) << 16) |
         (static_cast<uint32_t>(ip[2]) << 8) |
         static_cast<uint32_t>(ip[3]);
}

inline void formatIpv4(const uint8_t ip[4], char output[16]) {
  if (output == nullptr) {
    return;
  }
  if (ip == nullptr) {
    output[0] = '\0';
    return;
  }
  snprintf(output, 16, "%u.%u.%u.%u", static_cast<unsigned>(ip[0]),
           static_cast<unsigned>(ip[1]), static_cast<unsigned>(ip[2]),
           static_cast<unsigned>(ip[3]));
}

inline bool parseIpv4(const char *text, uint8_t output[4]) {
  if (text == nullptr || output == nullptr) {
    return false;
  }
  unsigned parts[4] = {};
  char trailer = '\0';
  if (sscanf(text, "%u.%u.%u.%u%c", &parts[0], &parts[1], &parts[2], &parts[3],
             &trailer) != 4) {
    return false;
  }
  for (size_t index = 0; index < 4; ++index) {
    if (parts[index] > 255U) {
      return false;
    }
    output[index] = static_cast<uint8_t>(parts[index]);
  }
  return true;
}

inline bool validIpv4Netmask(const uint8_t netmask[4]) {
  if (netmask == nullptr || ipv4IsZero(netmask)) {
    return false;
  }
  const uint32_t mask = ipv4ToHostOrder(netmask);
  // Valid netmasks are a contiguous run of 1-bits followed by 0-bits.
  const uint32_t inverted = ~mask;
  return (inverted & (inverted + 1U)) == 0U;
}

inline bool ipv4SameSubnet(const uint8_t left[4], const uint8_t right[4],
                           const uint8_t netmask[4]) {
  if (left == nullptr || right == nullptr || netmask == nullptr) {
    return false;
  }
  const uint32_t mask = ipv4ToHostOrder(netmask);
  return (ipv4ToHostOrder(left) & mask) == (ipv4ToHostOrder(right) & mask);
}

inline bool ipv4InSoftApSubnet(const uint8_t ip[4]) {
  return ip != nullptr && ip[0] == 192 && ip[1] == 168 && ip[2] == 4;
}

inline bool validStaIpMode(uint8_t mode) {
  return mode == static_cast<uint8_t>(StaIpMode::DHCP) ||
         mode == static_cast<uint8_t>(StaIpMode::STATIC);
}

inline bool validStaConfigState(uint8_t state) {
  return state == static_cast<uint8_t>(StaConfigState::CONFIRMED) ||
         state == static_cast<uint8_t>(StaConfigState::PENDING);
}

inline bool validStaAddressConfig(uint8_t mode, const uint8_t ip[4],
                                  const uint8_t netmask[4],
                                  const uint8_t gateway[4],
                                  const uint8_t dns1[4],
                                  const uint8_t dns2[4]) {
  if (!validStaIpMode(mode)) {
    return false;
  }
  if (mode == static_cast<uint8_t>(StaIpMode::DHCP)) {
    return ipv4IsZero(ip) && ipv4IsZero(netmask) && ipv4IsZero(gateway) &&
           ipv4IsZero(dns1) && ipv4IsZero(dns2);
  }
  if (ipv4IsZero(ip) || ipv4IsZero(gateway) || ipv4IsZero(dns1) ||
      !validIpv4Netmask(netmask) || ipv4InSoftApSubnet(ip) ||
      ipv4InSoftApSubnet(gateway) || memcmp(ip, gateway, 4) == 0 ||
      !ipv4SameSubnet(ip, gateway, netmask)) {
    return false;
  }
  // Host bits must not be all-zero (network) or all-one (broadcast).
  const uint32_t mask = ipv4ToHostOrder(netmask);
  const uint32_t host = ipv4ToHostOrder(ip) & ~mask;
  if (host == 0U || host == ~mask) {
    return false;
  }
  return dns2 != nullptr;
}

inline const char *staIpModeName(uint8_t mode) {
  return mode == static_cast<uint8_t>(StaIpMode::STATIC) ? "static" : "dhcp";
}

inline const char *staConfigStateName(uint8_t state) {
  return state == static_cast<uint8_t>(StaConfigState::PENDING) ? "PENDING"
                                                               : "CONFIRMED";
}

enum class WebCommandType : uint8_t {
  REMOTE_ON,
  REMOTE_OFF,
  RINSE,
  STOP,
  STOP_HEARTBEAT,
  APPLY_CONFIG,
  RESET_WEIGHT_OFFSET,
  RESET_AUTO_TO_MANUAL_GUARD_SAMPLES,
  QUICK_SETTING,
  PRESET_OP,
  SAVE_NETWORK,
  FORGET_NETWORK,
  CHANGE_DEVICE_PASSWORD,
  RESET_DEVICE_PASSWORD,
  RESTART,
  RESET_NETWORK_AP,
  FACTORY_RESET,
  CLEAR_SHOT_LOG,
  CLEAR_RESET_HISTORY,
  SAVE_WEBHOOK,
  SAVE_LA_MARZOCCO,
  CLEAR_PREFERRED_SCALE,
  SELECT_PREFERRED_SCALE,
  PERSIST_RUNTIME,
  START_WIFI_SCAN,
  BUZZER_TEST,
  SCALE_DEBUG,
  WIFI_CONNECT,
  WIFI_DISCONNECT,
  WIFI_RESTART,
  AP_START,
  AP_STOP,
  WEBUI_START,
  WEBUI_STOP,
  WEBUI_RESTART,
  BLE_SCAN_INTENSITY,
  TASK_PROFILER_START,
  TASK_PROFILER_STOP,
  SCALE_PROFILE_START,
  SCALE_PROFILE_STOP,
  SCALE_PROFILE_DELETE,
  SCALE_PROFILE_AUTO,
  STATE_OVERRIDE_OFF,
  STATE_OVERRIDE_ON,
  FORCE_SWITCH_PULSE,
  MAINTENANCE_COMPLETE,
  SET_SCALE_FRIENDLY_NAME,
  CLEANING_START,
  CLEANING_RINSE,
  CLEANING_CONFIRM,
  CLEANING_STOP
};
inline const char *webCommandTypeName(WebCommandType type) {
  switch (type) {
    case WebCommandType::REMOTE_ON: return "remote web on";
    case WebCommandType::REMOTE_OFF: return "remote web off";
    case WebCommandType::RINSE: return "rinse web";
    case WebCommandType::STOP: return "web stop";
    case WebCommandType::STOP_HEARTBEAT: return "web heartbeat stop";
    case WebCommandType::FORCE_SWITCH_PULSE: return "forced web switch pulse";
    case WebCommandType::APPLY_CONFIG: return "save workflow";
    case WebCommandType::RESET_WEIGHT_OFFSET: return "reset learned weight offset";
    case WebCommandType::RESET_AUTO_TO_MANUAL_GUARD_SAMPLES:
      return "reset auto-to-manual guard samples";
    case WebCommandType::QUICK_SETTING: return "change quick setting";
    case WebCommandType::PRESET_OP: return "preset operation";
    case WebCommandType::SAVE_NETWORK: return "save STA network";
    case WebCommandType::FORGET_NETWORK: return "forget STA network";
    case WebCommandType::CHANGE_DEVICE_PASSWORD: return "change device password";
    case WebCommandType::RESET_DEVICE_PASSWORD: return "restore device password";
    case WebCommandType::RESTART: return "restart";
    case WebCommandType::RESET_NETWORK_AP: return "recover network/AP";
    case WebCommandType::FACTORY_RESET: return "restore factory settings";
    case WebCommandType::CLEAR_SHOT_LOG: return "clear shot history";
    case WebCommandType::CLEAR_RESET_HISTORY: return "clear reset history";
    case WebCommandType::SAVE_WEBHOOK: return "save webhook";
    case WebCommandType::SAVE_LA_MARZOCCO: return "save La Marzocco settings";
    case WebCommandType::CLEAR_PREFERRED_SCALE: return "forget paired scale";
    case WebCommandType::SELECT_PREFERRED_SCALE: return "select preferred scale";
    case WebCommandType::PERSIST_RUNTIME: return "persist workflow";
    case WebCommandType::START_WIFI_SCAN: return "scan Wi-Fi networks";
    case WebCommandType::BUZZER_TEST: return "buzzer test";
    case WebCommandType::SCALE_DEBUG: return "scale debug";
    case WebCommandType::WIFI_CONNECT: return "Wi-Fi connect";
    case WebCommandType::WIFI_DISCONNECT: return "Wi-Fi disconnect";
    case WebCommandType::WIFI_RESTART: return "Wi-Fi restart";
    case WebCommandType::AP_START: return "start access point";
    case WebCommandType::AP_STOP: return "stop access point";
    case WebCommandType::WEBUI_START: return "start Web UI";
    case WebCommandType::WEBUI_STOP: return "stop Web UI";
    case WebCommandType::WEBUI_RESTART: return "restart Web UI";
    case WebCommandType::BLE_SCAN_INTENSITY: return "set BLE scan settings";
    case WebCommandType::TASK_PROFILER_START: return "start task profiler";
    case WebCommandType::TASK_PROFILER_STOP: return "stop task profiler";
    case WebCommandType::SCALE_PROFILE_START: return "start scale profile";
    case WebCommandType::SCALE_PROFILE_STOP: return "stop scale profile";
    case WebCommandType::SCALE_PROFILE_DELETE: return "delete scale profile";
    case WebCommandType::SCALE_PROFILE_AUTO: return "set automatic scale recording";
    case WebCommandType::STATE_OVERRIDE_OFF: return "override inferred idle";
    case WebCommandType::STATE_OVERRIDE_ON: return "override inferred brewing";
    case WebCommandType::MAINTENANCE_COMPLETE: return "maintenance result";
    case WebCommandType::SET_SCALE_FRIENDLY_NAME: return "rename scale";
    case WebCommandType::CLEANING_START: return "start guided cleaning";
    case WebCommandType::CLEANING_RINSE: return "start cleaning rinse";
    case WebCommandType::CLEANING_CONFIRM: return "confirm cleaning basket";
    case WebCommandType::CLEANING_STOP: return "stop guided cleaning";
  }
  return "unknown web command";
}
inline bool isCliNetworkAction(WebCommandType type) {
  switch (type) {
    case WebCommandType::WIFI_CONNECT:
    case WebCommandType::WIFI_DISCONNECT:
    case WebCommandType::WIFI_RESTART:
    case WebCommandType::AP_START:
    case WebCommandType::AP_STOP:
    case WebCommandType::WEBUI_START:
    case WebCommandType::WEBUI_STOP:
    case WebCommandType::WEBUI_RESTART:
      return true;
    default:
      return false;
  }
}

inline LogLevel serialLogLevelFromRuntime(const RuntimeConfig &config) {
  return static_cast<LogLevel>(config.serialLogLevel);
}

inline void setSerialLogLevel(RuntimeConfig &config, LogLevel level) {
  config.serialLogLevel = static_cast<uint8_t>(level);
}

enum class CommandResultState : uint8_t {
  NONE,
  QUEUED,
  RESERVED,
  APPLIED,
  PERSISTED,
  FAILED,
  CANCELED
};

struct WebCommandNetworkPayload {
  char ssid[WIFI_SSID_CAPACITY] = {};
  char password[WIFI_PASSWORD_CAPACITY] = {};
  bool openNetwork = false;
  // Admin "Wi-Fi sleep". USB leaves wifiSleepSpecified false so
  // SET_WIFI does not clobber the persisted flag.
  bool wifiSleep = false;
  bool wifiSleepSpecified = false;
  // USB SET_WIFI only. Web UI keeps the HTTP confirm window.
  bool commitConfirmed = false;
  // /setup onboarding: connect live under the SoftAP instead of restarting;
  // for a password change, keep the running SoftAP until its next start.
  bool applyLive = false;
  // mDNS device name; optional (USB SET_WIFI keeps the stored name).
  char deviceName[DEVICE_NAME_CAPACITY] = {};
  bool deviceNameSpecified = false;
  uint8_t staIpMode = static_cast<uint8_t>(StaIpMode::DHCP);
  uint8_t staIp[4] = {};
  uint8_t staNetmask[4] = {};
  uint8_t staGateway[4] = {};
  uint8_t staDns1[4] = {};
  uint8_t staDns2[4] = {};
  // SELECT_PREFERRED_SCALE and SET_SCALE_FRIENDLY_NAME payload (also safe
  // unused for other commands).
  char scaleSelectMac[PREFERRED_SCALE_MAC_CAPACITY] = {};
  char scaleSelectName[PREFERRED_SCALE_NAME_CAPACITY] = {};
};

struct WebCommand {
  WebCommandType type = WebCommandType::STOP;
  uint32_t requestId = 0;
  // Set by the network task after an explicit WebUI unlock; it permits this
  // command to bypass the configuration gate but never changes relay safety.
  bool unsafeWebUiOverride = false;
  bool viaCompanion = false;  // Relayed by the companion; named in the log only.
  uint32_t maintenanceLeaseId = 0;
  union {
    RuntimeConfig config = {};
    WebCommandNetworkPayload network;
    uint32_t resetHistoryUnsafeCount;
  };
  // The 501-byte RTTTL text is staged in a fixed PSRAM mailbox instead of
  // inflating every four-deep FreeRTOS command queue element in internal RAM.
  bool bullseyeConfigSpecified = false;
  uint32_t bullseyeStageRequestId = 0;
  uint32_t stagedConfigRequestId = 0;
  // PRESET_OP payload (keep small — no full bank on the queue element).
  uint8_t presetAction = 0;
  uint8_t presetId = 0;
  bool laMarzoccoBrewTargetSpecified = false;
  uint16_t laMarzoccoBrewTargetDeciC = 0;
  int8_t laMarzoccoSteamEnabled = -1;  // Negative means omitted.
  uint8_t laMarzoccoSteamLevel = 0;    // Zero means omitted.
  char presetName[24] = {};
  bool persistPresets = false;
  bool bbwBaselineSpecified = true;
  uint8_t bbwAlphaBaseline = 0;  // Zero means omitted; valid bases are 1–100.
  uint16_t presetDoseDg = 0;     // Zero means omitted.
  int8_t presetGrindHints = -1;  // Negative means omitted.
  int8_t presetRatioLinked = -1;  // Negative means omitted.
  uint32_t presetRecipeFields = PRESET_RECIPE_ALL;
  bool bbwFullReset = false;
  bool bbwSetDrip = false;  // Set drip: config.weightOffsetBaselineG is the value.
  bool bbwQuickStart = false;  // Quick start alone: the drip and speed stay.
  bool bbwResetRevisionSpecified = false;
  BuzzerPattern buzzerPattern = BuzzerPattern::NONE;
  ScaleDebugAction scaleDebugAction = ScaleDebugAction::START;
  uint8_t bookooBeepLevel = 0;
  BleScanCommandPayload bleScan = {};
  // APPLY_CONFIG carries identity separately from the persisted runtime schema.
  bool preferredScaleSpecified = false;
  char preferredScaleMac[PREFERRED_SCALE_MAC_CAPACITY] = {};
  // Only these builders activate the network member. Queue/copy operations
  // remain trivial; presets retain config plus their separate preset fields.
  void setNetworkType(WebCommandType next) {
    type = next;
    ::new (static_cast<void *>(&network)) WebCommandNetworkPayload{};
  }
  void wipePassword() {
    if (type == WebCommandType::SAVE_NETWORK ||
        type == WebCommandType::CHANGE_DEVICE_PASSWORD) {
      memset(network.password, 0, sizeof(network.password));
    }
  }
  bool succeeded = false;
  CommandResultState resultState = CommandResultState::NONE;
};

static_assert(sizeof(WebCommand) <= 440, "WebCommand too large for queue");
static_assert(std::is_trivially_copyable<WebCommand>::value,
              "FreeRTOS queues copy WebCommand as bytes");

inline const char *commandResultStateName(CommandResultState state) {
  switch (state) {
    case CommandResultState::NONE: return "NONE";
    case CommandResultState::QUEUED: return "QUEUED";
    case CommandResultState::RESERVED: return "RESERVED";
    case CommandResultState::APPLIED: return "APPLIED";
    case CommandResultState::PERSISTED: return "PERSISTED";
    case CommandResultState::FAILED: return "FAILED";
    case CommandResultState::CANCELED: return "CANCELED";
  }
  return "UNKNOWN";
}

struct LastCycleSummary {
  bool valid = false;
  uint32_t cycleId = 0;
  uint32_t durationMs = 0;
  uint32_t endedAtMs = 0;
  EndReason endReason = EndReason::NONE;
  ControlSource source = ControlSource::NONE;
  bool weightValid = false;
  float lastWeightG = 0.0f;
  uint32_t weightAgeAtEndMs = 0;
  WeightControlState weightControlState = WeightControlState::INACTIVE;
  bool calibrationEligible = false;
};

enum class LastShotType : uint8_t {
  AUTO = 0,
  TIMER_ONLY = 1,
  MANUAL = 2,
  RINSE = 3
};

inline const char *lastShotTypeName(LastShotType type) {
  switch (type) {
    case LastShotType::AUTO: return "auto";
    case LastShotType::TIMER_ONLY: return "timer_only";
    case LastShotType::MANUAL: return "manual";
    case LastShotType::RINSE: return "rinse";
  }
  return "unknown";
}

inline LastShotType lastShotTypeFromCycle(StopperState state,
                                          bool startedWithScale, bool timerOnly,
                                          bool automaticBrew) {
  if (state == StopperState::RINSE) {
    return LastShotType::RINSE;
  }
  if (state == StopperState::MANUAL_NO_SCALE || !startedWithScale) {
    return LastShotType::MANUAL;
  }
  if (timerOnly) {
    return LastShotType::TIMER_ONLY;
  }
  if (automaticBrew) {
    return LastShotType::AUTO;
  }
  return LastShotType::MANUAL;
}

struct PersistedLastShot {
  bool valid = false;
  uint32_t cycleId = 0;
  uint32_t durationMs = 0;
  EndReason endReason = EndReason::NONE;
  float currentWeightG = 0.0f;
  bool weightValid = false;
  uint16_t goalWeightDg = 0;
  bool extractionExtended = false;
  float activeStopWeightG = 0.0f;
  uint32_t firstDropElapsedMs = 0;
  uint32_t tareElapsedMs = 0;
  bool retarePerformed = false;
  uint8_t shotType = 0;
  bool scaleAvailable = false;
  bool fastExtractionGuardEnabled = false;
  bool slowExtractionGuardEnabled = false;
  bool slowExtractionExtended = false;
  bool autoToManualGuardEnabled = false;
  bool autoToManualGuardEnforced = false;
  bool autoToManualGuardArmed = false;
  uint32_t autoToManualGuardRemainingMs = 0;
  uint32_t minBbwBrewTimeRemainingMs = 0;
  bool noScaleShotGuardEnabled = false;
  bool noScaleShotGuardArmed = false;
  char scaleProtocol[20] = "none";
  uint8_t rating = 0;
  uint8_t noScaleBbwMode = static_cast<uint8_t>(NoScaleBbwMode::OFF);
  uint32_t shotLogId = 0;
  uint32_t endedAtUptimeMs = 0;
  uint8_t presetId = 0;
  char presetName[24] = {};
  char scaleName[SCALE_FRIENDLY_NAME_MAX_LEN + 1] = {};
  float averageFlowGps = 0.0f;
  bool averageFlowValid = false;
  // Wall-clock shot end; zero/hasWallTime=false if the clock was not synced.
  uint32_t endedAtUnixSec = 0;
  uint32_t endedAtLocalSec = 0;
  uint8_t hasWallTime = 0;
  uint8_t verdict = 3;     // corridor::Verdict; 3 = not classified.
  uint32_t arrivalMs = 0;  // Arrival at the target; 0 = unknown.
};

inline bool publishableLastShot(const PersistedLastShot &last) { return last.valid && last.presetId != 0 && static_cast<LastShotType>(last.shotType) <= LastShotType::MANUAL; }

struct RecipeSnapshot {
  ShotPresetBank presets = {};
  RuntimeConfig runtime = {};
};

enum class BootState : uint8_t {
  BOOTING,
  READY,
  DEGRADED_SAFE,
  FAULT_LATCHED
};

// Boot policy is deliberately split by responsibility. Connectivity can be
// unavailable while the local controller is fully initialized; safety,
// durability and the scale/control worker are mandatory for READY.
struct BootCapabilities {
  bool evaluated = false;
  bool platformClock = false;
  bool relaySafetyTimers = false;
  bool taskWatchdog = false;
  bool persistentStorage = false;
  bool settingsLoaded = false;
  bool settingsPersistenceWorker = false;
  bool scaleWorker = false;
  bool webCommandQueue = false;
  bool network = false;
  bool psram = false;
  bool criticalFaultLatched = false;

  bool mandatorySafetyReady() const {
    return platformClock && relaySafetyTimers && taskWatchdog;
  }

  bool mandatoryDurabilityReady() const {
    return persistentStorage && settingsLoaded && settingsPersistenceWorker;
  }

  bool mandatoryControlReady() const { return scaleWorker; }

  BootState state() const {
    if (!evaluated) {
      return BootState::BOOTING;
    }
    if (criticalFaultLatched) {
      return BootState::FAULT_LATCHED;
    }
    return mandatorySafetyReady() && mandatoryDurabilityReady() &&
                   mandatoryControlReady()
               ? BootState::READY
               : BootState::DEGRADED_SAFE;
  }
};

inline const char *bootStateName(BootState state) {
  switch (state) {
    case BootState::BOOTING: return "BOOTING";
    case BootState::READY: return "READY";
    case BootState::DEGRADED_SAFE: return "DEGRADED_SAFE";
    case BootState::FAULT_LATCHED: return "FAULT_LATCHED";
  }
  return "BOOTING";
}

// One shot of the drip chart (ShotLog::recentDrips): the drip it needed (cg;
// 0 = not computable), what the chart's detail pill shows, and the shot's
// DripLearnNote. localSec is 0 without wall time; yieldCg keeps the record's
// missing-weight sentinel.
struct DripChartShot {
  uint32_t id, number, localSec;  // number: as Shots shows it
  uint16_t durationDs, goalDg;
  int16_t neededCg, yieldCg, usedCg;
  uint8_t note;
};

#include "domain/OpenBrewByWeightControlStatusTypes.inc"

inline ControlGateSnapshot controlGateOf(const ControlStatusSnapshot &status) {
  ControlGateSnapshot gate;
  gate.bootState = status.bootState;
  gate.state = status.state;
  gate.activeCycle = status.activeCycle;
  gate.relayClosed = status.relayClosed;
  gate.machineRunning = status.machineRunning;
  gate.physicalActivatorOn = status.physicalActivatorOn;
  gate.maintenanceLeaseActive = status.maintenanceLeaseActive;
  gate.maintenanceLeaseId = status.maintenanceLeaseId;
  gate.source = status.source;
  return gate;
}

inline bool controlAllowsConfiguration(const ControlGateSnapshot &status) {
  // Relay safety independently keeps the circuit open during lockout without
  // blocking recovery configuration. Config locks on "machine working", not
  // merely "K1 energized"; those states coincide for paddle machines.
  return status.state == StopperState::READY && !status.activeCycle &&
         !status.machineRunning && !status.physicalActivatorOn &&
         !status.maintenanceLeaseActive;
}

inline bool controlAllowsConfiguration(const ControlStatusSnapshot &status) {
  return controlAllowsConfiguration(controlGateOf(status));
}

// Machine activity that defers durable flash writes. A paddle left on after a
// stop (REQUIRES_OFF, relay open) cannot pour: the next shot needs an off edge.
inline bool controlDefersDurableWrites(const ControlGateSnapshot &control) {
  return control.activeCycle || control.relayClosed || control.machineRunning ||
         (control.physicalActivatorOn && control.state != StopperState::REQUIRES_OFF);
}

// Shot-log / last-shot NVS. WebUI override may mutate config during a pour;
// it must not disable flash cache while the machine is working.
inline bool controlAllowsHistoryMutation(const ControlGateSnapshot &status) {
  return !status.activeCycle && !status.machineRunning;
}

enum class DebugCategory : uint8_t {
  ACTIVATOR,
  RELAY,
  STATE,
  SCALE,
  CONFIG,
  NETWORK,
  SECURITY,
  WEB,
  BOOT,
  SYSTEM,
  BLE  // appended: persisted audit records keep their category values
};

enum class CircuitArmFailReason : uint8_t {
  INVALID_LIMIT = 1,
  SAFETY_LOCKOUT = 2,
  SUPERVISOR_UNAVAILABLE = 3,
  FEEDBACK_STUCK_CLOSED = 4,
  TIMER_ARM_FAILED = 5,
  ARM_CANCELED = 6
};

enum class DebugCode : uint8_t {
  ACTIVATOR_ON,
  ACTIVATOR_OFF,
  RELAY_CLOSED,
  RELAY_OPENED,
  HARD_LIMIT,
  OPERATIONAL_LIMIT,
  STATE_TRANSITION,
  SCALE_CONNECTING,
  SCALE_CONNECTED,
  SCALE_DISCONNECTED,
  SCALE_TIMER_START_OK,
  SCALE_TIMER_START_FAILED,
  SCALE_TIMER_STOP_OK,
  SCALE_TIMER_STOP_FAILED,
  SCALE_BEEP_OK,
  SCALE_BEEP_FAILED,
  SCALE_BEEP_UNSUPPORTED,
  SCALE_PADDLE_REMINDER_BEEP_OK,
  SCALE_PADDLE_REMINDER_BEEP_FAILED,
  SCALE_PADDLE_REMINDER_BEEP_UNSUPPORTED,
  SCALE_DEBUG_OK,
  SCALE_DEBUG_FAILED,
  SCALE_DEBUG_UNSUPPORTED,
  CONFIG_ACCEPTED,
  CONFIG_REJECTED,
  WEIGHT_OFFSET_RESET,
  AUTO_TO_MANUAL_GUARD_SAMPLES_RESET,
  AUTO_TO_MANUAL_GUARD_ARMED,
  AUTO_TO_MANUAL_GUARD_ENFORCED,
  AUTO_TO_MANUAL_GUARD_CLEARED,
  AUTO_TO_MANUAL_GUARD_FIRED,
  CONFIG_PERSISTED,
  AP_STARTED,
  AP_STOPPED,
  STA_CONNECTING,
  STA_CONNECTED,
  STA_FAILED,
  WIFI_SCAN_STARTED,
  WIFI_SCAN_COMPLETE,
  WIFI_SCAN_ERROR,
  WIFI_SCAN_CANCELED,
  WEB_REMOTE_ON,
  WEB_REMOTE_OFF,
  WEB_RINSE,
  WEB_COMMAND_ACCEPTED,
  WEB_COMMAND_REJECTED,
  WEB_STOP,
  RESTART_REQUESTED,
  NETWORK_RESET,
  FACTORY_RESET,
  MAINTENANCE_RESERVED,
  MAINTENANCE_COMPLETED,
  MAINTENANCE_CANCELED,
  COMMAND_RETRY,
  COMMAND_FAILED,
  SCALE_EVENT_DROPPED,
  SCALE_SAMPLE_REJECTED_INVALID,
  SCALE_SAMPLE_REJECTED_RANGE,
  SCALE_SAMPLE_REJECTED_SLEW,
  SCALE_SAMPLE_REJECTED_RECOVERY,
  SCALE_SAMPLE_REJECTED_PRE_CYCLE,
  // argument1: ms since the tare; argument2: software zero (cg), INT32_MIN if none.
  SCALE_POST_TARE_BASELINE_TIMEOUT,
  SCALE_STREAM_STALE,
  SCALE_CONTROL_SUSPENDED,
  SCALE_CONTROL_RECOVERED,
  SCALE_THRESHOLD_CONFIRMED,
  SCALE_OVERLOAD_CONFIRMED,
  SCALE_STALE_EVENT_REJECTED,
  SCALE_PACKET_GAP,
  NETWORK_RETRY,
  INITIALIZATION_FAILED,
  TIME_SYNC_OK,
  TIME_SYNC_FAIL,
  FIRST_DROP_DURING_RETARE,
  FAST_EXTRACTION_ENTERED,
  FAST_EXTRACTION_STOP_MAX,  // retired; ordinal kept for exported logs
  CHANNELING_DETECTED,
  SLOW_EXTRACTION_ENTERED,
  SLOW_EXTRACTION_STOP_MAX_TIME,    // retired; ordinal kept for exported logs
  SLOW_EXTRACTION_STOP_MIN_WEIGHT,  // retired; ordinal kept for exported logs
  ACCIDENTAL_TOUCH_HOLD,
  ACCIDENTAL_TOUCH_RELEASE,
  ACCIDENTAL_TOUCH_HANDOFF,
  ACCIDENTAL_TOUCH_SUSTAINED,
  SHOT_LOG_PERSIST_FAILED,
  RUNTIME_PERSIST_FAILED,
  BOOT_BANNER,
  BOOT_RESET_REASON,
  BOOT_SUBSYSTEM,
  BOOT_RUNTIME_CONFIG,
  BOOT_READY,
  SAFETY_LOCKOUT_ACTIVE,
  CIRCUIT_ARM_FAILED,
  CYCLE_STARTED,
  CYCLE_ENDED,
  BREW_STARTED,
  TIMER_ONLY_BREW_STARTED,
  MANUAL_CYCLE_STARTED,
  NO_SCALE_SHOT_GUARD_BLOCKED,
  NO_SCALE_SHOT_GUARD_ARMED,
  NO_SCALE_SHOT_GUARD_CONSUMED,
  CUP_START_GUARD_BLOCKED,
  CUP_REMOVED_CONFIRMED,
  RINSE_CLASSIFIED,
  SYSTEM_LOG_OVERRUN,
  DEVICE_PASSWORD_RESET,
  HEALTH_HEAP_LOW,
  HEALTH_HEAP_RESTART,
  HEALTH_STACK_LOW,
  HEALTH_LOOP_GAP,
  OTA_UPLOAD_STARTED,
  OTA_IMAGE_STAGED,
  OTA_UPLOAD_REJECTED,
  OTA_FLASH_COMMITTED,
  OTA_IMAGE_CONFIRMED,
  OTA_ROLLBACK_ARMED,
  OTA_ROLLBACK_FAILED,
  RELAY_GPIO_DESYNC,
  SCALE_SCAN_STARTED,
  SCALE_SCAN_WAITING,
  SCALE_GATT_CONNECTING,
  SCALE_CONNECT_ATTEMPT_FAILED,
  SCALE_CONNECT_FAILED,
  // Anomalous Micra-service mutex acquisition on the control loop's backflush
  // poll: argument1 is the acquisition wait in microseconds, argument2 the
  // previous holder's tenure in microseconds.
  MACHINE_MUX_WAIT,
  // A bounded message emitted by the application logger. This exists for
  // legacy diagnostics whose values cannot be represented by two integers.
  LOG_TEXT,
  // Daily scheduled restart; appended so stored audit codes keep their values.
  // argument1 is a ScheduledRestartCause, argument2 the local minute of day.
  SCHEDULED_RESTART_ARMED,
  SCHEDULED_RESTART_DEFERRED,
  SCHEDULED_RESTART_FIRED,
  SCHEDULED_RESTART_SKIPPED,
  // argument1: loopTask stack bytes the last boot recovery never used;
  // argument2: its RecoveryOperation (1 network access, 2 factory reset).
  BOOT_RECOVERY_STACK,
  BLE_LINK_PARAMS_OVERRIDDEN,
  // argument1: the software zero dropped (cg); argument2: coffee kept (cg).
  SCALE_LATE_TARE_RECOGNIZED,
  // argument1: the software zero restored (cg); argument2: shot weight (cg).
  SCALE_LATE_TARE_UNDONE,
  // argument1: baseline weight (cg); argument2: ms since the tare.
  SCALE_TARE_BASELINE_CONFIRMED,
  // argument1: CupPresenceEvent; argument2: raw weight (cg).
  CUP_PRESENCE_CHANGED,
  // What a paddle edge did to the running shot; argument1: its PaddleMode.
  PADDLE_ENDS_SHOT,
  PADDLE_STARTS_RINSE,
  PADDLE_KEEPS_RUNNING,
  PADDLE_TO_NATURAL,
  // A good shot left the drip correction alone; argument1: DripLearnNote;
  // argument2: the drip it needed (cg), INT32_MIN when not measured.
  DRIP_LEARN_SKIPPED,
  // A latched loop-gap episode: hourly while it lasts, then once when it
  // clears. argument1: episode max gap (ms); argument2: duration (s).
  HEALTH_LOOP_GAP_EPISODE,
  CRASH_CAPTURE,  // OpenBrewByWeightLoopGapAudit.h layout 4; arg1: crashed bootId, arg2: PC
  CRASH_TEST,    // Admin armed a deliberate crash; arg1: CrashTestMode
  HEALTH_LOOP_GAP_STACK,  // Layout 6, after HEALTH_LOOP_GAP; arg1: gap ms, arg2: blocked ms
  BOOT_CLOCK_SET  // First sync of a boot that began without a clock; arg1: bootId, arg2: uptime s
};
// Codes in use; a code appended above must move this (asserted after
// debugCodeName).
constexpr size_t DEBUG_CODE_COUNT = static_cast<size_t>(DebugCode::BOOT_CLOCK_SET) + 1U;

enum class ScheduledRestartCause : uint8_t {
  NONE = 0,
  SHOT,                // brewing, or less than 5 min since it ended
  UPDATE,              // firmware upload or staged image, or < 5 min since
  UPDATE_UNCONFIRMED,  // running image not confirmed yet (restart = rollback)
  RECENT_BOOT,         // under 30 min of uptime at the target
  BUSY,                // maintenance or another restart in progress
  NO_CLOCK,
  NO_TIMEZONE,
  CLOCK_STALE          // FIRED annotation: no NTP sync for over a day
};

inline const char *scheduledRestartCauseName(int32_t cause) {
  switch (static_cast<ScheduledRestartCause>(cause)) {
    case ScheduledRestartCause::NONE: return "none";
    case ScheduledRestartCause::SHOT: return "shot";
    case ScheduledRestartCause::UPDATE: return "update";
    case ScheduledRestartCause::UPDATE_UNCONFIRMED: return "update_unconfirmed";
    case ScheduledRestartCause::RECENT_BOOT: return "recent_boot";
    case ScheduledRestartCause::BUSY: return "busy";
    case ScheduledRestartCause::NO_CLOCK: return "no_clock";
    case ScheduledRestartCause::NO_TIMEZONE: return "no_timezone";
    case ScheduledRestartCause::CLOCK_STALE: return "clock_stale";
  }
  return "unknown";
}

// argument1 for SCALE_SCAN_STARTED / SCALE_GATT_CONNECTING.
constexpr int32_t SCALE_SCAN_TARGET_ANY = 0;
constexpr int32_t SCALE_SCAN_TARGET_PREFERRED = 1;
// argument1 for SCALE_SCAN_WAITING.
constexpr int32_t SCALE_SCAN_WAIT_NO_ADVERT = 0;
constexpr int32_t SCALE_SCAN_WAIT_OTHER_SCALE = 1;

// Health telemetry thresholds. Never close or open the machine circuit from
// these samples. Sustained internal-heap pressure may request a safe restart
// only from Ready with the circuit open (see HEALTH_HEAP_LOW_RESTART_MS).
// Clear values are higher than alert values for hysteresis / rising-edge only.
constexpr uint32_t HEALTH_HEAP_FREE_ALERT_BYTES = 49152;   // 48 KiB
constexpr uint32_t HEALTH_HEAP_FREE_CLEAR_BYTES = 65536;   // 64 KiB
constexpr uint32_t HEALTH_HEAP_LARGEST_ALERT_BYTES = 16384; // 16 KiB
constexpr uint32_t HEALTH_HEAP_LARGEST_CLEAR_BYTES = 24576; // 24 KiB
constexpr uint32_t HEALTH_HEAP_LOW_RESTART_MS = 5UL * 60UL * 1000UL;
// ESP-IDF Xtensa watermarks are bytes. UINT32_MAX means not sampled; zero
// is a valid exhausted watermark, never a missing-data marker.
constexpr uint32_t HEALTH_STACK_MIN_ALERT_BYTES = 1024;
constexpr uint32_t HEALTH_STACK_MIN_CLEAR_BYTES = 1536;
constexpr uint32_t HEALTH_LOOP_GAP_ALERT_MS = 200;
constexpr uint32_t HEALTH_LOOP_GAP_CLEAR_MS = 80;
// Alert limit while a Hunt session runs, so medium gaps get a detailed record.
constexpr uint32_t HEALTH_LOOP_GAP_HUNT_ALERT_MS = 100;

// Bitmask for argument2 on RUNTIME_PERSIST_FAILED (what was pending in NVS).
constexpr int32_t RUNTIME_PERSIST_REASON_OFFSET = 1;
constexpr int32_t RUNTIME_PERSIST_REASON_USER = 4;
constexpr int32_t RUNTIME_PERSIST_REASON_SCALE_MAC = 8;
constexpr int32_t RUNTIME_PERSIST_REASON_BLE_SCAN = 16;
constexpr int32_t RUNTIME_PERSIST_REASON_BBW_QUICK_START = 32;
constexpr int32_t RUNTIME_PERSIST_REASON_BBW_LEARNING = 64;

// argument1 values for BOOT_SUBSYSTEM / INITIALIZATION_FAILED.
constexpr int32_t BOOT_SUBSYSTEM_CPU = 1;
constexpr int32_t BOOT_SUBSYSTEM_PERSISTENCE = 2;
constexpr int32_t BOOT_SUBSYSTEM_BLE = 3;
constexpr int32_t BOOT_SUBSYSTEM_SETTINGS_SAVE = 4;
constexpr int32_t BOOT_SUBSYSTEM_RELAY_TIMERS = 5;
constexpr int32_t BOOT_SUBSYSTEM_TASK_WDT = 6;
constexpr int32_t BOOT_SUBSYSTEM_SCALE_WORKER = 7;
constexpr int32_t BOOT_SUBSYSTEM_WEB_QUEUE = 8;
constexpr int32_t BOOT_SUBSYSTEM_NETWORK = 9;
constexpr int32_t BOOT_SUBSYSTEM_MACHINE_INTEGRATION = 10;
constexpr int32_t BOOT_SUBSYSTEM_PSRAM = 11;
constexpr int32_t BOOT_SUBSYSTEM_RECOVERY = 12;
struct DebugEvent {
  uint32_t sequence = 0;
  uint32_t atMs = 0;
  uint32_t wallSec = 0;
  LogLevel level = LogLevel::INFO;
  DebugCategory category = DebugCategory::STATE;
  DebugCode code = DebugCode::STATE_TRANSITION;
  int32_t argument1 = 0;
  int32_t argument2 = 0;
  char text[DEBUG_EVENT_TEXT_CAPACITY] = {};
};

static_assert(sizeof(DebugEvent) <= 160,
              "DebugEvent exceeded its retained-log RAM budget");

struct DebugLogReadMetadata {
  uint32_t historyOverwritten = 0, missedEvents = 0, serialDropped = 0,
           serialTruncated = 0;
  bool hasMore = false, cursorInvalid = false;
};
class DebugRingBuffer {
 public:
#if !defined(ESP_PLATFORM)  // Host harnesses reuse one ring across cases.
  void clear() {
    nextSequence_ = 1;
    count_ = 0;
    writeIndex_ = 0;
    overwritten_ = 0;
    alarmSequence_ = 0;
    std::fill(std::begin(events_), std::end(events_), DebugEvent{});
  }
#endif

  void add(Instant at, LogLevel level, DebugCategory category, DebugCode code,
           int32_t argument1 = 0, int32_t argument2 = 0,
           const char *text = nullptr) {
    // Zero is reserved (a cursor of zero means "from the oldest"), so it is
    // never a sequence — including the very first add on a zero-initialized
    // ring whose constructor has not run yet (early boot logs).
    if (nextSequence_ == 0) {
      nextSequence_ = 1;
    }
    if (count_ == DEBUG_EVENT_CAPACITY) {
      ++overwritten_;
    } else {
      ++count_;
    }
    DebugEvent &event = events_[writeIndex_];
    event.sequence = nextSequence_++;
    if (nextSequence_ == 0) {
      nextSequence_ = 1;
    }
    if (level <= LogLevel::WARNING) alarmSequence_ = event.sequence;
    event.atMs = at.monotonicMs;
    event.wallSec = at.utcSec;
    event.level = level;
    event.category = category;
    event.code = code;
    event.argument1 = argument1;
    event.argument2 = argument2;
    // Slots alternate between text and structured records. Clear the old
    // payload so an overwritten structured event never retains stale text.
    event.text[0] = '\0';
    if (text != nullptr) {
      copyCString(event.text, sizeof(event.text), text);
    }
    writeIndex_ = (writeIndex_ + 1) % DEBUG_EVENT_CAPACITY;
  }

  size_t copyAfter(uint32_t afterSequence, DebugEvent *output,
                   size_t outputCapacity,
                   DebugLogReadMetadata *metadata = nullptr) const {
    if (metadata != nullptr) {
      *metadata = DebugLogReadMetadata{};
      metadata->historyOverwritten = overwritten_;
    }
    if (count_ == 0) return 0;
    const size_t oldest = (writeIndex_ + DEBUG_EVENT_CAPACITY - count_) %
                          DEBUG_EVENT_CAPACITY;
    const DebugEvent &oldestEvent = events_[oldest];
    const DebugEvent &newestEvent = events_[(writeIndex_ + DEBUG_EVENT_CAPACITY - 1) %
                                           DEBUG_EVENT_CAPACITY];
    if (metadata != nullptr) {
      if (afterSequence != 0 &&
          sequenceAfter(oldestEvent.sequence, afterSequence)) {
        metadata->missedEvents = missedBefore(afterSequence,
                                               oldestEvent.sequence);
      } else if (afterSequence != 0 && afterSequence != newestEvent.sequence &&
                 sequenceAfter(afterSequence, newestEvent.sequence)) {
        metadata->cursorInvalid = true;
      }
    }
    // Sequences run on from the oldest (zero skipped on wrap): the cursor's
    // offset is computed, so a one-event read never scans the whole ring.
    const size_t start = afterSequence == 0 || sequenceAfter(oldestEvent.sequence, afterSequence)
        ? 0 : afterSequence - oldestEvent.sequence + (afterSequence < oldestEvent.sequence ? 0 : 1);
    size_t copied = 0;
    for (size_t index = start; index < count_; ++index) {
      if (output == nullptr || copied == outputCapacity) {
        if (metadata != nullptr) metadata->hasMore = true;
        break;
      }
      output[copied++] = events_[(oldest + index) % DEBUG_EVENT_CAPACITY];
    }
    return copied;
  }

  uint32_t overwritten() const { return overwritten_; }
  uint32_t latestSequence() const { return count_ == 0 ? 0 : nextSequence_ - 1; }
  // The newest CRITICAL/ERROR/WARNING event: the companion link flushes those
  // at once instead of waiting for the next piggyback heartbeat (plan G).
  uint32_t latestAlarmSequence() const { return alarmSequence_; }
 private:
  static bool sequenceAfter(uint32_t sequence, uint32_t reference) {
    return tickAfter(sequence, reference);
  }
  static uint32_t missedBefore(uint32_t afterSequence, uint32_t oldestSequence) {
    uint32_t distance = oldestSequence - afterSequence;
    // Sequence zero is reserved and skipped on wrap.
    if (oldestSequence < afterSequence) --distance;
    return distance > 0 ? distance - 1 : 0;
  }

  DebugEvent events_[DEBUG_EVENT_CAPACITY] = {};
  uint32_t nextSequence_ = 1;
  uint32_t alarmSequence_ = 0;
  size_t count_ = 0;
  size_t writeIndex_ = 0;
  uint32_t overwritten_ = 0;
};

static_assert(sizeof(DebugRingBuffer) <= 80 * 1024,
              "Debug ring exceeded its PSRAM budget");

inline const char *logLevelName(LogLevel level) {
  switch (level) {
    case LogLevel::CRITICAL: return "critical";
    case LogLevel::ERROR: return "error";
    case LogLevel::WARNING: return "warning";
    case LogLevel::INFO: return "info";
    case LogLevel::DEBUG: return "debug";
    case LogLevel::NONE: return "none";
  }
  return "unknown";
}

inline bool parseLogLevel(const char *text, uint8_t &level) {
  if (text == nullptr) {
    return false;
  }
  if (strcmp(text, "critical") == 0) {
    level = static_cast<uint8_t>(LogLevel::CRITICAL);
    return true;
  }
  if (strcmp(text, "error") == 0) {
    level = static_cast<uint8_t>(LogLevel::ERROR);
    return true;
  }
  if (strcmp(text, "warning") == 0) {
    level = static_cast<uint8_t>(LogLevel::WARNING);
    return true;
  }
  if (strcmp(text, "info") == 0) {
    level = static_cast<uint8_t>(LogLevel::INFO);
    return true;
  }
  if (strcmp(text, "debug") == 0) {
    level = static_cast<uint8_t>(LogLevel::DEBUG);
    return true;
  }
  if (strcmp(text, "none") == 0) {
    level = static_cast<uint8_t>(LogLevel::NONE);
    return true;
  }
  return false;
}

inline bool logLevelAtMost(LogLevel level, LogLevel threshold) {
  // NONE is the serial-off sentinel, not "more verbose than DEBUG".
  if (threshold == LogLevel::NONE) {
    return false;
  }
  return static_cast<uint8_t>(level) <= static_cast<uint8_t>(threshold);
}

inline LogLevel debugCodeDefaultLevel(DebugCode code) {
  switch (code) {
    case DebugCode::INITIALIZATION_FAILED:
    case DebugCode::CIRCUIT_ARM_FAILED:
    case DebugCode::SAFETY_LOCKOUT_ACTIVE:
    case DebugCode::HARD_LIMIT:
      return LogLevel::CRITICAL;
    case DebugCode::SCALE_TIMER_START_FAILED:
    case DebugCode::SCALE_TIMER_STOP_FAILED:
    case DebugCode::SCALE_BEEP_FAILED:
    case DebugCode::SCALE_PADDLE_REMINDER_BEEP_FAILED:
    case DebugCode::SCALE_DEBUG_FAILED:
    case DebugCode::STA_FAILED:
    case DebugCode::COMMAND_FAILED:
    case DebugCode::SHOT_LOG_PERSIST_FAILED:
    case DebugCode::RUNTIME_PERSIST_FAILED:
    case DebugCode::SCALE_STREAM_STALE:
    case DebugCode::SCALE_CONTROL_SUSPENDED:
    case DebugCode::SCALE_BEEP_UNSUPPORTED:
    case DebugCode::SCALE_PADDLE_REMINDER_BEEP_UNSUPPORTED:
    case DebugCode::SCALE_DEBUG_UNSUPPORTED:
    case DebugCode::CRASH_CAPTURE:
      return LogLevel::ERROR;
    case DebugCode::SCALE_SAMPLE_REJECTED_INVALID:
    case DebugCode::SCALE_SAMPLE_REJECTED_RANGE:
    case DebugCode::SCALE_SAMPLE_REJECTED_SLEW:
    case DebugCode::SCALE_SAMPLE_REJECTED_RECOVERY:
    case DebugCode::SCALE_SAMPLE_REJECTED_PRE_CYCLE:
    case DebugCode::SCALE_POST_TARE_BASELINE_TIMEOUT:
    case DebugCode::SCALE_EVENT_DROPPED:
    case DebugCode::SCALE_PACKET_GAP:
    case DebugCode::CONFIG_REJECTED:
    case DebugCode::NETWORK_RETRY:
    case DebugCode::WIFI_SCAN_ERROR:
    case DebugCode::WIFI_SCAN_CANCELED:
    case DebugCode::TIME_SYNC_FAIL:
    case DebugCode::WEB_COMMAND_REJECTED:
    case DebugCode::COMMAND_RETRY:
    case DebugCode::OPERATIONAL_LIMIT:
    case DebugCode::SYSTEM_LOG_OVERRUN:
    case DebugCode::FIRST_DROP_DURING_RETARE:
    case DebugCode::HEALTH_HEAP_LOW:
    case DebugCode::HEALTH_HEAP_RESTART:
    case DebugCode::HEALTH_STACK_LOW:
    case DebugCode::HEALTH_LOOP_GAP:
    case DebugCode::HEALTH_LOOP_GAP_EPISODE:
    case DebugCode::HEALTH_LOOP_GAP_STACK:
    case DebugCode::OTA_UPLOAD_REJECTED:
    case DebugCode::RELAY_GPIO_DESYNC:
    case DebugCode::SCALE_CONNECT_ATTEMPT_FAILED:
    case DebugCode::SCALE_CONNECT_FAILED:
    case DebugCode::MACHINE_MUX_WAIT:
    case DebugCode::SCHEDULED_RESTART_FIRED:
    case DebugCode::SCHEDULED_RESTART_SKIPPED:
    case DebugCode::CRASH_TEST:
    case DebugCode::BLE_LINK_PARAMS_OVERRIDDEN:
    case DebugCode::SCALE_LATE_TARE_RECOGNIZED:
    case DebugCode::SCALE_LATE_TARE_UNDONE:
      return LogLevel::WARNING;
    case DebugCode::OTA_ROLLBACK_ARMED:
    case DebugCode::OTA_ROLLBACK_FAILED:
      return LogLevel::CRITICAL;
    case DebugCode::SCALE_CONNECTING:
    case DebugCode::SCALE_SCAN_WAITING:
    case DebugCode::SCALE_TIMER_START_OK:
    case DebugCode::SCALE_TIMER_STOP_OK:
    case DebugCode::SCALE_BEEP_OK:
    case DebugCode::SCALE_PADDLE_REMINDER_BEEP_OK:
    case DebugCode::SCALE_DEBUG_OK:
    case DebugCode::STA_CONNECTING:
    case DebugCode::WIFI_SCAN_STARTED:
    case DebugCode::WIFI_SCAN_COMPLETE:
    case DebugCode::WEB_COMMAND_ACCEPTED:
    case DebugCode::MAINTENANCE_RESERVED:
    case DebugCode::MAINTENANCE_COMPLETED:
    case DebugCode::MAINTENANCE_CANCELED:
      return LogLevel::DEBUG;
    default:
      return LogLevel::INFO;
  }
}

inline const char *debugCategoryName(DebugCategory category) {
  switch (category) {
    case DebugCategory::ACTIVATOR: return "activator";
    case DebugCategory::RELAY: return "relay";
    case DebugCategory::STATE: return "state";
    case DebugCategory::SCALE: return "scale";
    case DebugCategory::CONFIG: return "config";
    case DebugCategory::NETWORK: return "network";
    case DebugCategory::SECURITY: return "security";
    case DebugCategory::WEB: return "web";
    case DebugCategory::BOOT: return "boot";
    case DebugCategory::SYSTEM: return "system";
    case DebugCategory::BLE: return "ble";
  }
  return "unknown";
}

inline const char *circuitArmFailReasonName(CircuitArmFailReason reason) {
  switch (reason) {
    case CircuitArmFailReason::INVALID_LIMIT: return "invalid safety limit";
    case CircuitArmFailReason::SAFETY_LOCKOUT: return "safety lockout is active";
    case CircuitArmFailReason::SUPERVISOR_UNAVAILABLE:
      return "safety supervisor unavailable";
    case CircuitArmFailReason::FEEDBACK_STUCK_CLOSED:
      return "feedback is already closed";
    case CircuitArmFailReason::TIMER_ARM_FAILED:
      return "failed to arm safety deadline";
    case CircuitArmFailReason::ARM_CANCELED:
      return "arm transaction was canceled";
  }
  return "unknown";
}
inline const char *bootSubsystemName(int32_t subsystem) {
  switch (subsystem) {
    case BOOT_SUBSYSTEM_CPU: return "cpu";
    case BOOT_SUBSYSTEM_PERSISTENCE: return "persistence";
    case BOOT_SUBSYSTEM_BLE: return "ble";
    case BOOT_SUBSYSTEM_SETTINGS_SAVE: return "settings_save";
    case BOOT_SUBSYSTEM_RELAY_TIMERS: return "relay_timers";
    case BOOT_SUBSYSTEM_TASK_WDT: return "task_watchdog";
    case BOOT_SUBSYSTEM_SCALE_WORKER: return "scale_worker";
    case BOOT_SUBSYSTEM_WEB_QUEUE: return "web_queue";
    case BOOT_SUBSYSTEM_NETWORK: return "network";
    case BOOT_SUBSYSTEM_MACHINE_INTEGRATION: return "machine_integration";
    case BOOT_SUBSYSTEM_PSRAM: return "psram";
    case BOOT_SUBSYSTEM_RECOVERY: return "recovery";
    default: return "unknown";
  }
}

constexpr const char *debugCodeName(DebugCode code) {
  switch (code) {
    case DebugCode::LOG_TEXT: return "log text";
    case DebugCode::SCHEDULED_RESTART_ARMED: return "scheduled restart armed";
    case DebugCode::SCHEDULED_RESTART_DEFERRED:
      return "scheduled restart deferred";
    case DebugCode::SCHEDULED_RESTART_FIRED: return "scheduled restart";
    case DebugCode::SCHEDULED_RESTART_SKIPPED:
      return "scheduled restart skipped";
    case DebugCode::BOOT_RECOVERY_STACK: return "boot recovery stack";
    case DebugCode::BLE_LINK_PARAMS_OVERRIDDEN: return "scale link interval overridden";
    case DebugCode::SCALE_LATE_TARE_RECOGNIZED: return "late scale tare recognized";
    case DebugCode::SCALE_LATE_TARE_UNDONE: return "late scale tare was a cup lift";
    case DebugCode::SCALE_TARE_BASELINE_CONFIRMED: return "scale tare confirmed";
    case DebugCode::CUP_PRESENCE_CHANGED: return "cup presence changed";
    case DebugCode::PADDLE_ENDS_SHOT: return "paddle OFF stops shot";
    case DebugCode::PADDLE_STARTS_RINSE: return "paddle OFF starts rinse";
    case DebugCode::PADDLE_KEEPS_RUNNING: return "paddle OFF keeps shot as Original";
    case DebugCode::PADDLE_TO_NATURAL: return "paddle ON switches shot to Natural";
    case DebugCode::DRIP_LEARN_SKIPPED: return "drip learning skipped";
    case DebugCode::ACTIVATOR_ON: return "activator on";
    case DebugCode::ACTIVATOR_OFF: return "activator off";
    case DebugCode::RELAY_CLOSED: return "machine circuit closed";
    case DebugCode::RELAY_OPENED: return "machine circuit opened";
    case DebugCode::HARD_LIMIT: return "hard limit reached";
    case DebugCode::OPERATIONAL_LIMIT:
      return "configured wall limit reached";
    case DebugCode::STATE_TRANSITION: return "state transition";
    case DebugCode::SCALE_CONNECTING: return "scale connecting";
    case DebugCode::SCALE_SCAN_STARTED: return "scale scan started";
    case DebugCode::SCALE_SCAN_WAITING: return "scale scan waiting";
    case DebugCode::SCALE_GATT_CONNECTING: return "scale GATT connecting";
    case DebugCode::SCALE_CONNECT_ATTEMPT_FAILED:
      return "scale GAP connect attempt failed";
    case DebugCode::SCALE_CONNECT_FAILED: return "scale connect failed";
    case DebugCode::MACHINE_MUX_WAIT: return "machine mux wait";
    case DebugCode::SCALE_CONNECTED: return "scale connected";
    case DebugCode::SCALE_DISCONNECTED: return "scale disconnected";
    case DebugCode::SCALE_TIMER_START_OK: return "scale timer started";
    case DebugCode::SCALE_TIMER_START_FAILED: return "scale timer start failed";
    case DebugCode::SCALE_TIMER_STOP_OK: return "scale timer stopped";
    case DebugCode::SCALE_TIMER_STOP_FAILED: return "scale timer stop failed";
    case DebugCode::SCALE_BEEP_OK: return "scale first-drop beep sent";
    case DebugCode::SCALE_BEEP_FAILED: return "scale first-drop beep failed";
    case DebugCode::SCALE_BEEP_UNSUPPORTED:
      return "scale has no state-safe beep command";
    case DebugCode::SCALE_PADDLE_REMINDER_BEEP_OK:
      return "scale paddle-return reminder beep sent";
    case DebugCode::SCALE_PADDLE_REMINDER_BEEP_FAILED:
      return "scale paddle-return reminder beep failed";
    case DebugCode::SCALE_PADDLE_REMINDER_BEEP_UNSUPPORTED:
      return "scale has no state-safe paddle-return reminder beep command";
    case DebugCode::SCALE_DEBUG_OK: return "scale debug command sent";
    case DebugCode::SCALE_DEBUG_FAILED: return "scale debug command failed";
    case DebugCode::SCALE_DEBUG_UNSUPPORTED:
      return "scale debug command unsupported";
    case DebugCode::CONFIG_ACCEPTED: return "configuration accepted";
    case DebugCode::CONFIG_REJECTED: return "configuration rejected";
    case DebugCode::WEIGHT_OFFSET_RESET:
      return "learned weight offset reset to default";
    case DebugCode::FAST_EXTRACTION_STOP_MAX:
    case DebugCode::SLOW_EXTRACTION_STOP_MAX_TIME:
    case DebugCode::SLOW_EXTRACTION_STOP_MIN_WEIGHT:
      return "retired event";
    case DebugCode::AUTO_TO_MANUAL_GUARD_SAMPLES_RESET:
      return "preset shot statistics restarted (new coffee)";
    case DebugCode::AUTO_TO_MANUAL_GUARD_ARMED:
      return "auto-to-manual guard armed";
    case DebugCode::AUTO_TO_MANUAL_GUARD_ENFORCED:
      return "auto-to-manual guard enforced";
    case DebugCode::AUTO_TO_MANUAL_GUARD_CLEARED:
      return "auto-to-manual guard enforcement cleared";
    case DebugCode::AUTO_TO_MANUAL_GUARD_FIRED:
      return "auto-to-manual guard opened machine circuit";
    case DebugCode::CONFIG_PERSISTED: return "configuration persisted";
    case DebugCode::AP_STARTED: return "access point started";
    case DebugCode::AP_STOPPED: return "access point stopped";
    case DebugCode::STA_CONNECTING: return "station connecting";
    case DebugCode::STA_CONNECTED: return "station connected";
    case DebugCode::STA_FAILED: return "station connection failed";
    case DebugCode::WIFI_SCAN_STARTED: return "WiFi scan started";
    case DebugCode::WIFI_SCAN_COMPLETE: return "WiFi scan completed";
    case DebugCode::WIFI_SCAN_ERROR: return "WiFi scan failed";
    case DebugCode::WIFI_SCAN_CANCELED:
      return "WiFi scan canceled for active control";
    case DebugCode::WEB_REMOTE_ON: return "remote web on";
    case DebugCode::WEB_REMOTE_OFF: return "remote web off";
    case DebugCode::WEB_RINSE: return "rinse web started";
    case DebugCode::WEB_COMMAND_ACCEPTED: return "web command accepted";
    case DebugCode::WEB_COMMAND_REJECTED: return "web command rejected";
    case DebugCode::WEB_STOP: return "web safe stop";
    case DebugCode::RESTART_REQUESTED: return "restart requested";
    case DebugCode::NETWORK_RESET: return "network settings reset";
    case DebugCode::DEVICE_PASSWORD_RESET: return "Device password restored";
    case DebugCode::FACTORY_RESET: return "factory settings restored";
    case DebugCode::MAINTENANCE_RESERVED: return "maintenance lease reserved";
    case DebugCode::MAINTENANCE_COMPLETED: return "maintenance lease completed";
    case DebugCode::MAINTENANCE_CANCELED: return "maintenance lease canceled";
    case DebugCode::COMMAND_RETRY: return "durable command retry";
    case DebugCode::COMMAND_FAILED: return "durable command failed";
    case DebugCode::SCALE_EVENT_DROPPED: return "scale event dropped";
    case DebugCode::SCALE_SAMPLE_REJECTED_INVALID:
      return "scale sample rejected: invalid weight";
    case DebugCode::SCALE_SAMPLE_REJECTED_RANGE:
      return "scale sample rejected: out of automation range";
    case DebugCode::SCALE_SAMPLE_REJECTED_SLEW:
      return "scale sample rejected: implausible slew";
    case DebugCode::SCALE_SAMPLE_REJECTED_RECOVERY:
      return "scale sample rejected: recovery failed";
    case DebugCode::SCALE_SAMPLE_REJECTED_PRE_CYCLE:
      return "scale sample rejected: pre-cycle event";
    case DebugCode::SCALE_POST_TARE_BASELINE_TIMEOUT:
      return "scale post-tare baseline timeout";
    case DebugCode::SCALE_STREAM_STALE: return "scale weight stream stale";
    case DebugCode::SCALE_CONTROL_SUSPENDED:
      return "weight control suspended";
    case DebugCode::SCALE_CONTROL_RECOVERED:
      return "weight control recovered";
    case DebugCode::SCALE_THRESHOLD_CONFIRMED:
      return "scale stop threshold confirmed";
    case DebugCode::SCALE_OVERLOAD_CONFIRMED:
      return "scale overload confirmed";
    case DebugCode::SCALE_STALE_EVENT_REJECTED:
      return "stale scale event rejected";
    case DebugCode::SCALE_PACKET_GAP: return "scale packet gap";
    case DebugCode::NETWORK_RETRY: return "network startup retry";
    case DebugCode::INITIALIZATION_FAILED:
      return "subsystem initialization failed";
    case DebugCode::TIME_SYNC_OK: return "clock synchronized";
    case DebugCode::TIME_SYNC_FAIL: return "clock sync failed";
    case DebugCode::FIRST_DROP_DURING_RETARE:
      return "first coffee drop detected during retare";
    case DebugCode::FAST_EXTRACTION_ENTERED:
      return "cut line raised above the target";
    case DebugCode::CHANNELING_DETECTED:
      return "channeling: cut line capped at the target";
    case DebugCode::SLOW_EXTRACTION_ENTERED:
      return "cut line lowered below the target";
    case DebugCode::ACCIDENTAL_TOUCH_HOLD:
      return "accidental touch holding weight cut";
    case DebugCode::ACCIDENTAL_TOUCH_RELEASE:
      return "accidental touch released";
    case DebugCode::ACCIDENTAL_TOUCH_HANDOFF:
      return "accidental touch trend handoff";
    case DebugCode::ACCIDENTAL_TOUCH_SUSTAINED:
      return "accidental touch sustained weight accepted";
    case DebugCode::SHOT_LOG_PERSIST_FAILED:
      return "shot history NVS persist failed";
    case DebugCode::RUNTIME_PERSIST_FAILED:
      return "workflow NVS persist failed";
    case DebugCode::BOOT_BANNER: return "firmware boot";
    case DebugCode::BOOT_RESET_REASON: return "reset reason";
    case DebugCode::BOOT_CLOCK_SET: return "clock set";
    case DebugCode::BOOT_SUBSYSTEM: return "boot subsystem";
    case DebugCode::BOOT_RUNTIME_CONFIG: return "runtime config loaded";
    case DebugCode::BOOT_READY: return "boot ready";
    case DebugCode::SAFETY_LOCKOUT_ACTIVE: return "safety lockout active";
    case DebugCode::CIRCUIT_ARM_FAILED: return "cannot close the machine circuit";
    case DebugCode::CYCLE_STARTED: return "cycle started";
    case DebugCode::CYCLE_ENDED: return "cycle ended";
    case DebugCode::BREW_STARTED: return "brew started";
    case DebugCode::TIMER_ONLY_BREW_STARTED: return "timer-only brew started";
    case DebugCode::MANUAL_CYCLE_STARTED: return "manual cycle started";
    case DebugCode::NO_SCALE_SHOT_GUARD_BLOCKED:
      return "no-scale BBW shot blocked";
    case DebugCode::NO_SCALE_SHOT_GUARD_ARMED:
      return "no-scale BBW guard armed";
    case DebugCode::NO_SCALE_SHOT_GUARD_CONSUMED:
      return "no-scale BBW guard consumed";
    case DebugCode::CUP_START_GUARD_BLOCKED:
      return "brew blocked: cup required";
    case DebugCode::CUP_REMOVED_CONFIRMED:
      return "shot stopped: cup removed";
    case DebugCode::RINSE_CLASSIFIED: return "rinse classified";
    case DebugCode::SYSTEM_LOG_OVERRUN: return "diagnostic log overrun";
    case DebugCode::HEALTH_HEAP_LOW: return "health heap low";
    case DebugCode::HEALTH_HEAP_RESTART: return "health heap restart";
    case DebugCode::HEALTH_STACK_LOW: return "health stack low";
    case DebugCode::HEALTH_LOOP_GAP: return "health loop gap high";
    case DebugCode::HEALTH_LOOP_GAP_EPISODE: return "health loop gap episode";
    case DebugCode::HEALTH_LOOP_GAP_STACK: return "health loop gap stack";
    case DebugCode::OTA_UPLOAD_STARTED: return "OTA upload started";
    case DebugCode::OTA_IMAGE_STAGED: return "OTA image staged";
    case DebugCode::OTA_UPLOAD_REJECTED: return "OTA upload rejected";
    case DebugCode::OTA_FLASH_COMMITTED: return "OTA boot image switched";
    case DebugCode::OTA_IMAGE_CONFIRMED: return "OTA image confirmed";
    case DebugCode::OTA_ROLLBACK_ARMED: return "OTA rollback armed";
    case DebugCode::OTA_ROLLBACK_FAILED: return "OTA rollback failed";
    case DebugCode::RELAY_GPIO_DESYNC: return "relay GPIO desync";
    case DebugCode::CRASH_CAPTURE: return "crash capture";
    case DebugCode::CRASH_TEST: return "crash test";
  }
  return "unknown";
}
static_assert(constexprTextEquals(debugCodeName(static_cast<DebugCode>(DEBUG_CODE_COUNT)), "unknown") &&
                  !constexprTextEquals(debugCodeName(static_cast<DebugCode>(DEBUG_CODE_COUNT - 1U)),
                                       "unknown"),
              "DEBUG_CODE_COUNT must follow the last named DebugCode");

inline bool formatScaleSampleDebugMessage(const DebugEvent &event, char *message,
                                          size_t capacity) {
  if (message == nullptr || capacity == 0) {
    return false;
  }
  char weightText[24] = {};
  char referenceText[24] = {};
  switch (event.code) {
    case DebugCode::SCALE_SAMPLE_REJECTED_INVALID:
    case DebugCode::SCALE_SAMPLE_REJECTED_PRE_CYCLE:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      snprintf(message, capacity, "%s (%s)", debugCodeName(event.code),
               weightText);
      return true;
    case DebugCode::SCALE_SAMPLE_REJECTED_RANGE:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      formatWeightCentigrams(event.argument2, referenceText,
                             sizeof(referenceText));
      snprintf(message, capacity, "%s (%s, limit=%s)",
               debugCodeName(event.code), weightText, referenceText);
      return true;
    case DebugCode::SCALE_SAMPLE_REJECTED_SLEW:
    case DebugCode::SCALE_SAMPLE_REJECTED_RECOVERY:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      formatWeightCentigrams(event.argument2, referenceText,
                             sizeof(referenceText));
      snprintf(message, capacity, "%s (weight=%s, reference=%s)",
               debugCodeName(event.code), weightText, referenceText);
      return true;
    case DebugCode::SCALE_LATE_TARE_RECOGNIZED:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      formatWeightCentigrams(event.argument2, referenceText,
                             sizeof(referenceText));
      snprintf(message, capacity, "%s (software zero %s dropped, kept %s)",
               debugCodeName(event.code), weightText, referenceText);
      return true;
    case DebugCode::SCALE_LATE_TARE_UNDONE:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      formatWeightCentigrams(event.argument2, referenceText,
                             sizeof(referenceText));
      snprintf(message, capacity, "%s (cup back: software zero %s restored at %s)",
               debugCodeName(event.code), weightText, referenceText);
      return true;
    case DebugCode::SCALE_POST_TARE_BASELINE_TIMEOUT:
      formatWeightCentigrams(event.argument2, weightText, sizeof(weightText));
      snprintf(message, capacity, "%s after %ld ms, software zero %s",
               debugCodeName(event.code), static_cast<long>(event.argument1),
               event.argument2 == INT32_MIN ? "none" : weightText);
      return true;
    case DebugCode::SCALE_TARE_BASELINE_CONFIRMED:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      snprintf(message, capacity, "%s at %s after %ld ms", debugCodeName(event.code),
               weightText, static_cast<long>(event.argument2));
      return true;
    case DebugCode::CUP_REMOVED_CONFIRMED:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      snprintf(message, capacity, "shot stopped: cup removed (%s, %ld ms after start)",
               weightText, static_cast<long>(event.argument2));
      return true;
    case DebugCode::CUP_PRESENCE_CHANGED:
      formatWeightCentigrams(event.argument2, weightText, sizeof(weightText));
      snprintf(message, capacity, "%s (%s)",
               event.argument1 == static_cast<int32_t>(CupPresenceEvent::PLACED) ? "cup placed"
               : event.argument1 == static_cast<int32_t>(CupPresenceEvent::REMOVED) ? "cup lifted"
               : "cup kept: settled dip is the new zero", weightText);
      return true;
    default:
      return false;
  }
}

inline const char *runtimePersistReasonLabel(int32_t reasonBits) {
  return (reasonBits & RUNTIME_PERSIST_REASON_OFFSET) != 0 ? "learned weight offset"
                                                           : "runtime config";
}

// Builds Web UI /api/v1/log lines for NVS persist failures with origin clues.
inline bool formatPersistDebugMessage(const DebugEvent &event, char *message,
                                      size_t capacity) {
  if (message == nullptr || capacity == 0) {
    return false;
  }
  switch (event.code) {
    case DebugCode::SHOT_LOG_PERSIST_FAILED:
      snprintf(message, capacity,
               "shot history NVS write failed "
               "(ShotLog.save shotlog/records bytes=%ld count=%ld)",
               static_cast<long>(event.argument1),
               static_cast<long>(event.argument2));
      return true;
    case DebugCode::RUNTIME_PERSIST_FAILED:
      snprintf(message, capacity,
               "workflow NVS write failed "
               "(PERSIST_RUNTIME settingsA/B rev=%ld; %s)",
               static_cast<long>(event.argument1),
               runtimePersistReasonLabel(event.argument2));
      return true;
    default:
      return false;
  }
}

inline const char *scaleConnectStepDebugName(int32_t step) {
  switch (step) {
    case 1: return "settle";
    case 2: return "connect";
    case 3: return "discover";
    case 4: return "configure";
    case 5: return "subscribe";
    case 6: return "init writes";
    default: return "idle";
  }
}

inline const char *endReasonDebugName(EndReason reason) {
  const EndReasonLabel *label = findEndReasonLabel(reason);
  return label != nullptr ? label->debugName : "unknown";
}

// Station link codes carried by STA_FAILED diagnostics (wifidrv::StaLink,
// numbered as Arduino's wl_status_t so older logs decode the same).
inline const char *wifiStatusName(int32_t status) {
  switch (status) {
    case 0: return "idle";
    case 1: return "no SSID available";
    case 2: return "scan completed";
    case 3: return "connected";
    case 4: return "connect failed";
    case 5: return "connection lost";
    case 6: return "disconnected";
    case 254: return "stopped";
    default: return "unknown";
  }
}

// STA_FAILED argument2: 802.11 disconnect reason (bits 0-7) and the driver's
// disconnect RSSI in dBm (bits 8-15); 0 means none was reported.
inline int32_t packStaDisconnectDetail(uint8_t reason, int8_t rssi) {
  return static_cast<int32_t>(reason | (static_cast<uint8_t>(rssi) << 8));
}

// ESP-IDF wifi_err_reason_t values seen on home networks; others print as numbers.
inline const char *wifiDisconnectReasonName(uint32_t reason) {
  switch (reason) {
    case 2: return "auth expired";
    case 3: return "deauthenticated";
    case 8: return "disassociated";
    case 15: return "4-way timeout";
    case 200: return "beacon timeout";
    case 201: return "no AP found";
    case 202: return "auth failed";
    case 204: return "handshake timeout";
    default: return "";
  }
}

inline bool formatLifecycleDebugMessage(const DebugEvent &event, char *message,
                                        size_t capacity) {
  if (message == nullptr || capacity == 0) {
    return false;
  }
  char weightText[24] = {};
  char offsetText[24] = {};
  switch (event.code) {
    case DebugCode::SCHEDULED_RESTART_ARMED:
    case DebugCode::SCHEDULED_RESTART_DEFERRED:
    case DebugCode::SCHEDULED_RESTART_FIRED:
    case DebugCode::SCHEDULED_RESTART_SKIPPED:
      snprintf(message, capacity, "%s at %02ld:%02ld%s%s", debugCodeName(event.code),
               static_cast<long>(event.argument2 / 60), static_cast<long>(event.argument2 % 60),
               event.argument1 != 0 ? ": " : "",
               event.argument1 != 0 ? scheduledRestartCauseName(event.argument1) : "");
      return true;
    case DebugCode::BOOT_BANNER:
      snprintf(message, capacity, "firmware boot (bootId=%ld)", static_cast<long>(event.argument1));
      return true;
    case DebugCode::BOOT_CLOCK_SET:
      snprintf(message, capacity, "clock set %ld s after boot %ld",
               static_cast<long>(event.argument2), static_cast<long>(event.argument1));
      return true;
    case DebugCode::BOOT_RESET_REASON:
      formatResetReasonLine(event.argument1, event.argument2, message, capacity);
      return true;
    case DebugCode::CRASH_CAPTURE:
      formatCrashHeadline({event.argument1, event.argument2}, message, capacity);
      return true;
    case DebugCode::CRASH_TEST:
      snprintf(message, capacity, "%s armed", crashTestModeName(event.argument1));
      return true;
    case DebugCode::TIME_SYNC_OK:  // A one-second step is only rounding.
      if (event.argument1 >= -1 && event.argument1 <= 1) return false;
      snprintf(message, capacity, "clock synchronized, moved %+ld s",
               static_cast<long>(event.argument1));
      return true;
    case DebugCode::BOOT_RECOVERY_STACK:
      snprintf(message, capacity, "%s left %ld B of loopTask stack unused",
               event.argument2 == 2 ? "factory reset" : "network access reset",
               static_cast<long>(event.argument1));
      return true;
    case DebugCode::BLE_LINK_PARAMS_OVERRIDDEN:
      snprintf(message, capacity,
               "scale asked for a %ld ms link interval; %ld ms applied",
               static_cast<long>(event.argument1), static_cast<long>(event.argument2));
      return true;
    case DebugCode::BOOT_SUBSYSTEM:
      snprintf(message, capacity, "%s=%s",
               bootSubsystemName(event.argument1),
               event.argument2 != 0 ? "ok" : "fail");
      return true;
    case DebugCode::BOOT_RUNTIME_CONFIG:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      formatWeightCentigrams(event.argument2, offsetText, sizeof(offsetText));
      snprintf(message, capacity, "runtime config goal=%s offset=%s",
               weightText, offsetText);
      return true;
    case DebugCode::CIRCUIT_ARM_FAILED:
      snprintf(message, capacity, "cannot close the machine circuit: %s",
               circuitArmFailReasonName(event.argument1 >= 0 && event.argument1 <= UINT8_MAX
                                            ? static_cast<CircuitArmFailReason>(event.argument1)
                                            : CircuitArmFailReason{}));
      return true;
    case DebugCode::CYCLE_STARTED:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      formatWeightCentigrams(event.argument2, offsetText, sizeof(offsetText));
      snprintf(message, capacity, "cycle started; goal=%s offset=%s",
               weightText, offsetText);
      return true;
    case DebugCode::NO_SCALE_SHOT_GUARD_BLOCKED:
      snprintf(message, capacity, "no-scale BBW shot blocked");
      return true;
    case DebugCode::NO_SCALE_SHOT_GUARD_ARMED:
      snprintf(message, capacity, "no-scale BBW guard armed");
      return true;
    case DebugCode::NO_SCALE_SHOT_GUARD_CONSUMED:
      snprintf(message, capacity, "no-scale BBW guard consumed");
      return true;
    case DebugCode::CUP_START_GUARD_BLOCKED:
      snprintf(message, capacity, "brew blocked: cup required");
      return true;
    case DebugCode::CYCLE_ENDED:
      snprintf(message, capacity, "cycle ended by %s",
               endReasonDebugName(static_cast<EndReason>(event.argument1)));
      return true;
    case DebugCode::PADDLE_ENDS_SHOT:
    case DebugCode::PADDLE_STARTS_RINSE:
    case DebugCode::PADDLE_KEEPS_RUNNING:
    case DebugCode::PADDLE_TO_NATURAL:
      snprintf(message, capacity, "%s%s (%s mode)", debugCodeName(event.code),
               event.code == DebugCode::PADDLE_KEEPS_RUNNING ? "; ON then OFF stops it"
               : event.code == DebugCode::PADDLE_TO_NATURAL  ? "; OFF stops it"
                                                             : "",
               paddleModeId(static_cast<uint8_t>(event.argument1)));
      return true;
    case DebugCode::DRIP_LEARN_SKIPPED: {
      // A disturbance carries its time (ms since the circuit closed), any
      // other skip the drip it would have needed.
      const uint8_t note = static_cast<uint8_t>(event.argument1);
      char detail[40] = "";
      if (event.argument2 != INT32_MIN && dripLearnNoteIsDisturbance(note)) {
        snprintf(detail, sizeof(detail), " at %.1f s", event.argument2 / 1000.0);
      } else if (event.argument2 != INT32_MIN) {
        formatWeightCentigrams(event.argument2, weightText, sizeof(weightText));
        snprintf(detail, sizeof(detail), " (needed %s)", weightText);
      }
      snprintf(message, capacity, "drip learning skipped: %s%s; correction unchanged",
               dripLearnNoteText(note), detail);
      return true;
    }
    case DebugCode::SYSTEM_LOG_OVERRUN:
      snprintf(message, capacity, "diagnostic log overrun dropped=%ld",
               static_cast<long>(event.argument1));
      return true;
    case DebugCode::HEALTH_HEAP_LOW:
      snprintf(message, capacity,
               "health heap low free=%ld largest=%ld (limits %lu/%lu bytes)",
               static_cast<long>(event.argument1),
               static_cast<long>(event.argument2),
               static_cast<unsigned long>(HEALTH_HEAP_FREE_ALERT_BYTES),
               static_cast<unsigned long>(HEALTH_HEAP_LARGEST_ALERT_BYTES));
      return true;
    case DebugCode::HEALTH_HEAP_RESTART:
      snprintf(message, capacity, "health heap restart free=%ld largest=%ld",
               static_cast<long>(event.argument1), static_cast<long>(event.argument2));
      return true;
    case DebugCode::HEALTH_STACK_LOW:
      snprintf(message, capacity, "health stack low loop=%ld scale=%ld bytes",
               static_cast<long>(event.argument1), static_cast<long>(event.argument2));
      return true;
    case DebugCode::HEALTH_LOOP_GAP: {
      // argument2 is the loop's own CPU inside the gap; older records hold 0.
      const int used = snprintf(message, capacity,
                                "health loop gap high max=%ld ms (limit %lu ms)",
                                static_cast<long>(event.argument1),
                                static_cast<unsigned long>(HEALTH_LOOP_GAP_ALERT_MS));
      if (event.argument2 > 0 && used > 0 && static_cast<size_t>(used) < capacity)
        snprintf(message + used, capacity - used, " loop cpu=%ld us",
                 static_cast<long>(event.argument2));
      return true;
    }
    case DebugCode::HEALTH_LOOP_GAP_EPISODE:
      snprintf(message, capacity, "health loop gap episode max=%ld ms over %ld s",
               static_cast<long>(event.argument1), static_cast<long>(event.argument2));
      return true;
    case DebugCode::HEALTH_LOOP_GAP_STACK:
      snprintf(message, capacity, "loop blocked %ld ms into a %ld ms gap",
               static_cast<long>(event.argument2), static_cast<long>(event.argument1));
      return true;
    case DebugCode::MACHINE_MUX_WAIT:
      snprintf(message, capacity, "machine service mux wait=%ld us hold=%ld us",
               static_cast<long>(event.argument1), static_cast<long>(event.argument2));
      return true;
    case DebugCode::STA_FAILED: {
      const int used = snprintf(message, capacity,
                                "station connection failed: %s (status %ld)",
                                wifiStatusName(event.argument1),
                                static_cast<long>(event.argument1));
      const uint32_t reason = static_cast<uint32_t>(event.argument2) & 0xFFu;
      if (reason != 0 && used > 0 && static_cast<size_t>(used) < capacity) {
        const char *name = wifiDisconnectReasonName(reason);
        snprintf(message + used, capacity - used, " reason=%lu%s%s rssi=%d dBm",
                 static_cast<unsigned long>(reason), name[0] != '\0' ? " " : "",
                 name, static_cast<int8_t>(event.argument2 >> 8));
      }
      return true;
    }
    case DebugCode::SCALE_SCAN_STARTED:
      snprintf(message, capacity, "scale scan started (%s, intensity=%s)",
               event.argument1 == SCALE_SCAN_TARGET_PREFERRED ? "preferred"
                                                              : "any",
               bleScanIntensityName(clampBleScanIntensity(
                   static_cast<uint8_t>(event.argument2))));
      return true;
    case DebugCode::SCALE_SCAN_WAITING:
      snprintf(message, capacity, "scale scan waiting: %s",
               event.argument1 == SCALE_SCAN_WAIT_OTHER_SCALE
                   ? "other scale seen"
                   : "no advertisement");
      return true;
    case DebugCode::SCALE_GATT_CONNECTING:
      snprintf(message, capacity, "scale GATT connecting (%s)",
               event.argument1 == SCALE_SCAN_TARGET_PREFERRED ? "preferred"
                                                              : "any");
      return true;
    case DebugCode::SCALE_CONNECT_ATTEMPT_FAILED:
      snprintf(message, capacity,
               "scale GAP connect attempt %ld failed (step=%s)",
               static_cast<long>(event.argument1),
               scaleConnectStepDebugName(event.argument2));
      return true;
    case DebugCode::SCALE_CONNECT_FAILED:
      snprintf(message, capacity, "scale connect failed: %s (step=%s)",
               scaleDisconnectReasonDebugName(event.argument1),
               scaleConnectStepDebugName(event.argument2));
      return true;
    case DebugCode::SCALE_DISCONNECTED:
      if (event.argument1 <= 0) {
        copyCString(message, capacity, debugCodeName(event.code));
      } else {
        snprintf(message, capacity, "scale disconnected: %s",
                 scaleDisconnectReasonDebugName(event.argument1));
      }
      return true;
    case DebugCode::SCALE_PACKET_GAP:
      snprintf(message, capacity, "scale packet gap seq=%ld dt=%ld ms",
               static_cast<long>(event.argument1),
               static_cast<long>(event.argument2));
      return true;
    case DebugCode::OTA_UPLOAD_STARTED:
      snprintf(message, capacity, "OTA upload started size=%ld KiB",
               static_cast<long>(event.argument1));
      return true;
    case DebugCode::OTA_IMAGE_STAGED:
      snprintf(message, capacity, "OTA image staged size=%ld KiB packed=0x%08lx",
               static_cast<long>(event.argument1),
               static_cast<unsigned long>(event.argument2));
      return true;
    case DebugCode::OTA_UPLOAD_REJECTED:
      snprintf(message, capacity, "OTA upload rejected reason=%s at %ld KiB",
               otaResultName(static_cast<OtaResult>(event.argument1)),
               static_cast<long>(event.argument2));
      return true;
    case DebugCode::OTA_FLASH_COMMITTED:
      snprintf(message, capacity,
               "OTA boot image switched packed=0x%08lx; restarting",
               static_cast<unsigned long>(event.argument1));
      return true;
    case DebugCode::OTA_ROLLBACK_ARMED:
      snprintf(message, capacity,
               "OTA rollback armed after %ld s without a Web UI",
               static_cast<long>(event.argument1));
      return true;
    default:
      return false;
  }
}

// One text rendering of an event for the USB console and the WebUI log.
inline void formatDebugEventMessage(const DebugEvent &event, char *message,
                                    size_t capacity, const char *firmwareVersion) {
  if (message == nullptr || capacity == 0) {
    return;
  }
  if (event.text[0] != '\0') {
    // A structured code keeps its headline; the emitter's detail follows it.
    if (formatScaleSampleDebugMessage(event, message, capacity) ||
        formatPersistDebugMessage(event, message, capacity) ||
        formatLifecycleDebugMessage(event, message, capacity)) {
      const size_t used = strlen(message);
      if (used + 1 < capacity) snprintf(message + used, capacity - used, " %s", event.text);
    } else {
      copyCString(message, capacity, event.text);
    }
    return;
  }
  if (event.code == DebugCode::BOOT_BANNER) {
    snprintf(message, capacity, "Open Brew by Weight %s (bootId=%ld)",
             firmwareVersion, static_cast<long>(event.argument1));
    return;
  }
  if (event.code == DebugCode::STATE_TRANSITION &&
      event.argument1 >= static_cast<int32_t>(StopperState::REQUIRES_OFF) &&
      event.argument1 <= static_cast<int32_t>(StopperState::MANUAL_NO_SCALE) &&
      event.argument2 >= static_cast<int32_t>(StopperState::REQUIRES_OFF) &&
      event.argument2 <= static_cast<int32_t>(StopperState::MANUAL_NO_SCALE)) {
    snprintf(message, capacity, "%s -> %s",
             stopperStateName(static_cast<StopperState>(event.argument1)),
             stopperStateName(static_cast<StopperState>(event.argument2)));
    return;
  }
  if (formatScaleSampleDebugMessage(event, message, capacity) ||
      formatPersistDebugMessage(event, message, capacity) ||
      formatLifecycleDebugMessage(event, message, capacity)) {
    return;
  }
  if ((event.code == DebugCode::WEB_COMMAND_ACCEPTED ||
       event.code == DebugCode::WEB_COMMAND_REJECTED) &&
      event.argument1 >= static_cast<int32_t>(WebCommandType::REMOTE_ON) &&
      event.argument1 <=
          static_cast<int32_t>(WebCommandType::MAINTENANCE_COMPLETE)) {
    snprintf(message, capacity, "%s: %s", debugCodeName(event.code),
             webCommandTypeName(
                 static_cast<WebCommandType>(event.argument1)));
    return;
  }
  copyCString(message, capacity, debugCodeName(event.code));
}

inline uint32_t crc32Update(uint32_t crc, const uint8_t *data, size_t length) {
#if defined(ESP_PLATFORM)
  // Same reflected CRC-32 through the ROM table routine, ~8x faster than the
  // bit loop; esp_rom_crc32_le complements its state on entry and exit.
  return ~esp_rom_crc32_le(~crc, data, static_cast<uint32_t>(length));
#else
  for (size_t index = 0; index < length; ++index) {
    crc ^= data[index];
    for (uint8_t bit = 0; bit < 8; ++bit) {
      const uint32_t mask = -(crc & 1U);
      crc = (crc >> 1U) ^ (0xEDB88320U & mask);
    }
  }
  return crc;
#endif
}

inline uint32_t crc32(const uint8_t *data, size_t length) {
  return ~crc32Update(0xFFFFFFFFU, data, length);
}

}  // namespace openbrewbyweight
