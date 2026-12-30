#pragma once

#include "OpenBrewByWeightDomain.h"
#include "OpenBrewByWeightLoopGapAudit.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace openbrewbyweight {

// What the log and the audit keep about the Wi-Fi and scale links: which end,
// how good the signal was and how each session ended. Pure logic and binary
// audit layouts, fed by readings the link owners already take.

constexpr int LINK_SIGNAL_WEAK_DBM = -80;
constexpr int LINK_SIGNAL_RECOVERED_DBM = -75;
constexpr uint32_t LINK_SIGNAL_SETTLE_MS = 15000;
constexpr uint32_t LINK_SIGNAL_REPORT_INTERVAL_MS = 10UL * 60UL * 1000UL;

enum class LinkSignalChange : uint8_t { NONE, WEAK, RECOVERED };

// LINK_SIGNAL_WEAK and LINK_SIGNAL_RECOVERED; the arguments carry the rest
// (packLinkSignal).
struct LinkSignalAudit {
  uint8_t mac[6] = {};
  uint8_t channel = 0;  // Wi-Fi only
  int8_t rssiMin = 0;
  uint8_t unreported = 0;  // weak spells the report interval kept out of the log
};

// One link's signal, from one reading a second. The average over about 16
// readings, the 5 dB between both thresholds and one report per interval keep
// a signal idling around -80 dBm from filling the log.
class LinkSignalTracker {
 public:
  // A new link. The report interval outlives it: a link that keeps dropping
  // must not report a weak signal each time it comes back.
  void begin(uint32_t nowMs) {
    if (weak_ && !weakReported_ && unreported_ < UINT8_MAX) ++unreported_;
    lastSampleMs_ = nowMs;
    ageMs_ = weakMs_ = 0;
    sum_ = 0;
    samples_ = 0;
    weak_ = weakReported_ = false;
  }

  LinkSignalChange sample(int8_t rssi, uint32_t nowMs) {
    const uint32_t elapsed = nowMs - lastSampleMs_;
    lastSampleMs_ = nowMs;
    ageMs_ += elapsed;
    if (weak_) weakMs_ += elapsed;
    averageQ8_ = samples_ == 0 ? rssi * 256 : averageQ8_ + (rssi * 256 - averageQ8_) / 16;
    min_ = samples_ == 0 ? rssi : std::min(min_, rssi);
    last_ = rssi;
    sum_ += rssi;
    ++samples_;
    if (ageMs_ < LINK_SIGNAL_SETTLE_MS) return LinkSignalChange::NONE;
    if (!weak_ && average() <= LINK_SIGNAL_WEAK_DBM) {
      weak_ = true;
      weakStartMs_ = weakMs_;
    } else if (weak_ && average() >= LINK_SIGNAL_RECOVERED_DBM) {
      weak_ = false;
      if (weakReported_) {
        weakReported_ = false;
        return LinkSignalChange::RECOVERED;
      }
      if (unreported_ < UINT8_MAX) ++unreported_;
    }
    if (weak_ && !weakReported_ &&
        (!everReported_ || nowMs - reportedAtMs_ >= LINK_SIGNAL_REPORT_INTERVAL_MS)) {
      weakReported_ = everReported_ = true;
      reportedAtMs_ = nowMs;
      return LinkSignalChange::WEAK;
    }
    return LinkSignalChange::NONE;
  }

  int8_t last() const { return last_; }
  int8_t min() const { return min_; }
  int8_t average() const {  // over the last readings, rounded
    return static_cast<int8_t>((averageQ8_ - 128) / 256);
  }
  int8_t mean() const {  // over the whole link
    return samples_ == 0 ? int8_t{0} : static_cast<int8_t>(sum_ / static_cast<int64_t>(samples_));
  }
  uint32_t weakSeconds() const { return static_cast<uint32_t>(weakMs_ / 1000U); }
  uint32_t weakSpellSeconds() const {
    return static_cast<uint32_t>((weakMs_ - weakStartMs_) / 1000U);
  }
  uint32_t ageSeconds(uint32_t nowMs) const {
    return static_cast<uint32_t>((ageMs_ + (nowMs - lastSampleMs_)) / 1000U);
  }
  // The record of the change sample() just returned; clears the unreported count.
  LinkSignalAudit takeReport(const uint8_t (&mac)[6], uint8_t channel) {
    LinkSignalAudit report;
    std::copy(std::begin(mac), std::end(mac), report.mac);
    report.channel = channel;
    report.rssiMin = min_;
    report.unreported = std::exchange(unreported_, uint8_t{0});
    return report;
  }

 private:
  uint64_t ageMs_ = 0, weakMs_ = 0, weakStartMs_ = 0;
  int64_t sum_ = 0;
  uint32_t samples_ = 0;
  uint32_t lastSampleMs_ = 0;
  uint32_t reportedAtMs_ = 0;
  int32_t averageQ8_ = 0;
  int8_t last_ = 0, min_ = 0;
  uint8_t unreported_ = 0;
  bool weak_ = false, weakReported_ = false, everReported_ = false;
};

// Why the station joined, or how many seconds it had been without a link.
constexpr uint16_t WIFI_JOIN_AFTER_BOOT = UINT16_MAX;
constexpr uint16_t WIFI_JOIN_AFTER_REQUEST = UINT16_MAX - 1U;
// downSinceMs is 0 when no loss was noticed: the controller dropped the link.
inline uint16_t wifiJoinOffline(bool everConnected, uint32_t downSinceMs, uint32_t nowMs) {
  if (!everConnected) return WIFI_JOIN_AFTER_BOOT;
  if (downSinceMs == 0) return WIFI_JOIN_AFTER_REQUEST;
  return static_cast<uint16_t>(
      std::min<uint32_t>((nowMs - downSinceMs) / 1000U, WIFI_JOIN_AFTER_REQUEST - 1U));
}

// STA_CONNECTED; the arguments carry the access point (packStaJoin).
struct WifiJoinAudit {
  char ssid[33] = {};
  uint8_t security = 0;   // wifi_auth_mode_t
  uint8_t mode = 0;       // the newest 802.11 the access point offers: 1 b, 2 g, 3 n, 4 ax
  uint16_t offlineS = 0;  // or one of the WIFI_JOIN_AFTER_ values
};

// STA_FAILED of an established link.
struct WifiLossAudit {
  uint8_t bssid[6] = {};
  uint8_t channel = 0;
  int8_t rssiMin = 0, rssiMean = 0;
  uint32_t joinedS = 0;
  uint16_t weakS = 0;

  void measure(const LinkSignalTracker &signal, uint32_t nowMs) {
    rssiMin = signal.min();
    rssiMean = signal.mean();
    joinedS = signal.ageSeconds(nowMs);
    weakS = saturate16(signal.weakSeconds());
  }
};

// SCALE_CONNECTED; argument1: connection number, argument2: seconds since the
// previous disconnect, -1 without one.
constexpr size_t SCALE_AUDIT_NAME_BYTES = 20;
struct ScaleConnectAudit {
  uint8_t mac[6] = {};
  char name[SCALE_AUDIT_NAME_BYTES + 1] = {};
  int8_t rssi = 0;  // 0: not measured
  uint16_t readyMs = 0;  // first advertisement to ready; 0: unknown
  uint8_t failedTries = 0;    // connections that failed since the last one held
  uint8_t intensity = 0;      // BleScanIntensity
  uint16_t intervalUnits = 0;  // link interval in 1.25 ms units; 0: unknown
};

constexpr uint8_t SCALE_AUDIT_NO_BATTERY = UINT8_MAX;
constexpr uint8_t SCALE_AUDIT_NO_COMMAND = UINT8_MAX;

// SCALE_DISCONNECTED; the arguments carry the cause (packScaleDisconnect).
struct ScaleDisconnectAudit {
  uint8_t mac[6] = {};
  uint32_t linkedS = 0;
  int8_t rssiLast = 0, rssiMin = 0, rssiMean = 0;  // all 0: never measured
  uint16_t weakS = 0;
  uint8_t batteryPct = SCALE_AUDIT_NO_BATTERY;
  uint16_t longestGapMs = 0;
  uint16_t gaps = 0;
  uint16_t rejectedPackets = 0;
  uint8_t command = SCALE_AUDIT_NO_COMMAND;  // in flight when the link ended
  uint16_t commandMs = 0;
  uint8_t duringShot = 0;
};

inline void encodeWifiJoinAudit(const WifiJoinAudit &in, uint8_t *out) {
  using namespace loop_gap_audit_detail;
  uint8_t *cursor = out;
  *cursor++ = AUDIT_LAYOUT_WIFI_JOIN;
  putText(cursor, in.ssid, sizeof(in.ssid) - 1);
  *cursor++ = in.security;
  *cursor++ = in.mode;
  put16(cursor, in.offlineS);
}
static_assert(1 + 32 + 2 + 2 <= AUDIT_EXTENSION_BYTES, "Wi-Fi join layout outgrew the extension");

inline bool decodeWifiJoinAudit(const uint8_t *in, WifiJoinAudit &out) {
  using namespace loop_gap_audit_detail;
  out = WifiJoinAudit{};
  if (in[0] != AUDIT_LAYOUT_WIFI_JOIN) return false;
  const uint8_t *cursor = in + 1;
  // Any byte is legal in an SSID; the log and its JSON take printable ASCII.
  for (size_t i = 0; i < sizeof(out.ssid) - 1; ++i) {
    const uint8_t value = *cursor++;
    out.ssid[i] = value == 0 || (value >= 0x20U && value < 0x7FU) ? static_cast<char>(value) : '?';
  }
  out.security = *cursor++;
  out.mode = *cursor++;
  out.offlineS = get16(cursor);
  return true;
}

inline void encodeWifiLossAudit(const WifiLossAudit &in, uint8_t *out) {
  using namespace loop_gap_audit_detail;
  uint8_t *cursor = out;
  *cursor++ = AUDIT_LAYOUT_WIFI_LOSS;
  cursor = std::copy(std::begin(in.bssid), std::end(in.bssid), cursor);
  *cursor++ = in.channel;
  *cursor++ = static_cast<uint8_t>(in.rssiMin);
  *cursor++ = static_cast<uint8_t>(in.rssiMean);
  put16(cursor, static_cast<uint16_t>(in.joinedS));
  put16(cursor, static_cast<uint16_t>(in.joinedS >> 16));
  put16(cursor, in.weakS);
}

inline bool decodeWifiLossAudit(const uint8_t *in, WifiLossAudit &out) {
  using namespace loop_gap_audit_detail;
  out = WifiLossAudit{};
  if (in[0] != AUDIT_LAYOUT_WIFI_LOSS) return false;
  const uint8_t *cursor = in + 1;
  std::copy_n(cursor, sizeof(out.bssid), out.bssid);
  cursor += sizeof(out.bssid);
  out.channel = *cursor++;
  out.rssiMin = static_cast<int8_t>(*cursor++);
  out.rssiMean = static_cast<int8_t>(*cursor++);
  out.joinedS = get16(cursor);
  out.joinedS |= static_cast<uint32_t>(get16(cursor)) << 16;
  out.weakS = get16(cursor);
  return true;
}

inline void encodeScaleConnectAudit(const ScaleConnectAudit &in, uint8_t *out) {
  using namespace loop_gap_audit_detail;
  uint8_t *cursor = out;
  *cursor++ = AUDIT_LAYOUT_SCALE_CONNECT;
  cursor = std::copy(std::begin(in.mac), std::end(in.mac), cursor);
  putText(cursor, in.name, SCALE_AUDIT_NAME_BYTES);
  *cursor++ = static_cast<uint8_t>(in.rssi);
  put16(cursor, in.readyMs);
  *cursor++ = in.failedTries;
  *cursor++ = in.intensity;
  put16(cursor, in.intervalUnits);
}
static_assert(1 + 6 + SCALE_AUDIT_NAME_BYTES + 1 + 2 + 2 + 2 <= AUDIT_EXTENSION_BYTES,
              "scale connect layout outgrew the extension");

inline bool decodeScaleConnectAudit(const uint8_t *in, ScaleConnectAudit &out) {
  using namespace loop_gap_audit_detail;
  out = ScaleConnectAudit{};
  if (in[0] != AUDIT_LAYOUT_SCALE_CONNECT) return false;
  const uint8_t *cursor = in + 1;
  std::copy_n(cursor, sizeof(out.mac), out.mac);
  cursor += sizeof(out.mac);
  getText(cursor, out.name, SCALE_AUDIT_NAME_BYTES);
  out.rssi = static_cast<int8_t>(*cursor++);
  out.readyMs = get16(cursor);
  out.failedTries = *cursor++;
  out.intensity = *cursor++;
  out.intervalUnits = get16(cursor);
  return true;
}

inline void encodeScaleDisconnectAudit(const ScaleDisconnectAudit &in, uint8_t *out) {
  using namespace loop_gap_audit_detail;
  uint8_t *cursor = out;
  *cursor++ = AUDIT_LAYOUT_SCALE_DISCONNECT;
  cursor = std::copy(std::begin(in.mac), std::end(in.mac), cursor);
  put16(cursor, static_cast<uint16_t>(in.linkedS));
  put16(cursor, static_cast<uint16_t>(in.linkedS >> 16));
  *cursor++ = static_cast<uint8_t>(in.rssiLast);
  *cursor++ = static_cast<uint8_t>(in.rssiMin);
  *cursor++ = static_cast<uint8_t>(in.rssiMean);
  put16(cursor, in.weakS);
  *cursor++ = in.batteryPct;
  put16(cursor, in.longestGapMs);
  put16(cursor, in.gaps);
  put16(cursor, in.rejectedPackets);
  *cursor++ = in.command;
  put16(cursor, in.commandMs);
  *cursor++ = in.duringShot;
}

inline bool decodeScaleDisconnectAudit(const uint8_t *in, ScaleDisconnectAudit &out) {
  using namespace loop_gap_audit_detail;
  out = ScaleDisconnectAudit{};
  if (in[0] != AUDIT_LAYOUT_SCALE_DISCONNECT) return false;
  const uint8_t *cursor = in + 1;
  std::copy_n(cursor, sizeof(out.mac), out.mac);
  cursor += sizeof(out.mac);
  out.linkedS = get16(cursor);
  out.linkedS |= static_cast<uint32_t>(get16(cursor)) << 16;
  out.rssiLast = static_cast<int8_t>(*cursor++);
  out.rssiMin = static_cast<int8_t>(*cursor++);
  out.rssiMean = static_cast<int8_t>(*cursor++);
  out.weakS = get16(cursor);
  out.batteryPct = *cursor++;
  out.longestGapMs = get16(cursor);
  out.gaps = get16(cursor);
  out.rejectedPackets = get16(cursor);
  out.command = *cursor++;
  out.commandMs = get16(cursor);
  out.duringShot = *cursor++;
  return true;
}

inline void encodeLinkSignalAudit(const LinkSignalAudit &in, uint8_t *out) {
  uint8_t *cursor = out;
  *cursor++ = AUDIT_LAYOUT_LINK_SIGNAL;
  cursor = std::copy(std::begin(in.mac), std::end(in.mac), cursor);
  *cursor++ = in.channel;
  *cursor++ = static_cast<uint8_t>(in.rssiMin);
  *cursor++ = in.unreported;
}

inline bool decodeLinkSignalAudit(const uint8_t *in, LinkSignalAudit &out) {
  out = LinkSignalAudit{};
  if (in[0] != AUDIT_LAYOUT_LINK_SIGNAL) return false;
  const uint8_t *cursor = in + 1;
  std::copy_n(cursor, sizeof(out.mac), out.mac);
  cursor += sizeof(out.mac);
  out.channel = *cursor++;
  out.rssiMin = static_cast<int8_t>(*cursor++);
  out.unreported = *cursor++;
  return true;
}

// wifi_auth_mode_t values a home network uses; others print as numbers.
inline const char *wifiSecurityName(uint8_t mode) {
  switch (mode) {
    case 0: return "open";
    case 1: return "WEP";
    case 2: return "WPA";
    case 3: return "WPA2";
    case 4: return "WPA/WPA2";
    case 6: return "WPA3";
    case 7: return "WPA2/WPA3";
    default: return nullptr;
  }
}

inline void appendLinkDuration(char *output, size_t capacity, size_t &used, const char *before,
                               uint32_t seconds, const char *after = "") {
  char text[24] = {};
  formatResetUptime(seconds, text, sizeof(text));
  loop_gap_audit_detail::append(output, capacity, used, "%s%s%s", before, text, after);
}

inline void appendLinkMac(char *output, size_t capacity, size_t &used, const char *before,
                          const uint8_t (&mac)[6]) {
  loop_gap_audit_detail::append(output, capacity, used, "%s%02X:%02X:%02X:%02X:%02X:%02X", before,
                                mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

// Every rendering below continues the event's headline, so it starts with its
// own punctuation. The most useful fields come first: the log splits a line
// that is too long at a comma.
inline void formatWifiJoinAudit(const WifiJoinAudit &join, char *output, size_t capacity,
                                size_t &used) {
  using loop_gap_audit_detail::append;
  static constexpr const char *kModes[] = {"", ", 11b", ", 11g", ", 11n", ", 11ax"};
  append(output, capacity, used, ", \"%s\"", join.ssid);
  if (const char *security = wifiSecurityName(join.security)) {
    append(output, capacity, used, ", %s", security);
  } else {
    append(output, capacity, used, ", security %u", join.security);
  }
  if (join.mode < std::size(kModes)) append(output, capacity, used, "%s", kModes[join.mode]);
  if (join.offlineS == WIFI_JOIN_AFTER_BOOT) {
    append(output, capacity, used, ", after boot");
  } else if (join.offlineS == WIFI_JOIN_AFTER_REQUEST) {
    append(output, capacity, used, ", after a requested reconnect");
  } else {
    appendLinkDuration(output, capacity, used, ", after ", join.offlineS, " offline");
  }
}

inline void formatWifiLossAudit(const WifiLossAudit &loss, char *output, size_t capacity,
                                size_t &used) {
  using loop_gap_audit_detail::append;
  append(output, capacity, used, ", ch %u", loss.channel);
  appendLinkMac(output, capacity, used, " ", loss.bssid);
  appendLinkDuration(output, capacity, used, ", joined for ", loss.joinedS);
  if (loss.rssiMin != 0)
    append(output, capacity, used, ", min %d avg %d dBm", loss.rssiMin, loss.rssiMean);
  if (loss.weakS != 0) appendLinkDuration(output, capacity, used, ", weak for ", loss.weakS);
}

inline void formatScaleConnectAudit(const ScaleConnectAudit &link, int32_t awayS, char *output,
                                    size_t capacity, size_t &used) {
  using loop_gap_audit_detail::append;
  append(output, capacity, used, ": %s", link.name[0] != '\0' ? link.name : "(unknown)");
  appendLinkMac(output, capacity, used, " ", link.mac);
  if (link.rssi != 0) append(output, capacity, used, ", %d dBm", link.rssi);
  if (link.readyMs != 0)
    append(output, capacity, used, ", ready in %u.%u s", link.readyMs / 1000U,
           link.readyMs / 100U % 10U);
  if (link.failedTries != 0)
    append(output, capacity, used, ", %u failed %s", link.failedTries,
           link.failedTries == 1 ? "try" : "tries");
  if (awayS >= 0)
    appendLinkDuration(output, capacity, used, ", away ", static_cast<uint32_t>(awayS));
  if (link.intervalUnits != 0)
    append(output, capacity, used, ", link %u ms", link.intervalUnits * 125U / 100U);
  append(output, capacity, used, ", %s search",
         bleScanIntensityName(clampBleScanIntensity(link.intensity)));
}

inline void formatScaleDisconnectAudit(const ScaleDisconnectAudit &link, char *output,
                                       size_t capacity, size_t &used) {
  using loop_gap_audit_detail::append;
  appendLinkDuration(output, capacity, used, ", linked for ", link.linkedS);
  if (link.duringShot != 0) append(output, capacity, used, ", during a shot");
  appendLinkMac(output, capacity, used, ", ", link.mac);
  if (link.rssiLast != 0)
    append(output, capacity, used, ", signal %d min %d avg %d dBm", link.rssiLast, link.rssiMin,
           link.rssiMean);
  if (link.weakS != 0) appendLinkDuration(output, capacity, used, ", weak for ", link.weakS);
  if (link.batteryPct != SCALE_AUDIT_NO_BATTERY)
    append(output, capacity, used, ", battery %u%%", link.batteryPct);
  if (link.gaps != 0)
    append(output, capacity, used, ", %u weight %s up to %u ms", link.gaps,
           link.gaps == 1 ? "gap" : "gaps", link.longestGapMs);
  if (link.rejectedPackets != 0)
    append(output, capacity, used, ", %u rejected %s", link.rejectedPackets,
           link.rejectedPackets == 1 ? "packet" : "packets");
  if (link.command != SCALE_AUDIT_NO_COMMAND)
    append(output, capacity, used, ", %u ms into %s", link.commandMs,
           scaleBleCommandName(link.command));
}

inline void formatLinkSignalAudit(const LinkSignalAudit &signal, char *output, size_t capacity,
                                  size_t &used) {
  using loop_gap_audit_detail::append;
  append(output, capacity, used, ", min %d", signal.rssiMin);
  if (signal.channel != 0) append(output, capacity, used, ", ch %u", signal.channel);
  appendLinkMac(output, capacity, used, signal.channel != 0 ? " " : ", ", signal.mac);
  if (signal.unreported != 0)
    append(output, capacity, used, ", %u weak %s not logged", signal.unreported,
           signal.unreported == 1 ? "spell" : "spells");
}

// Renders a link layout after `used` bytes already in `output`.
inline bool formatLinkAuditExtension(const uint8_t *extension, int32_t argument2, char *output,
                                     size_t capacity, size_t &used) {
  switch (extension[0]) {
    case AUDIT_LAYOUT_WIFI_JOIN: {
      WifiJoinAudit join;
      decodeWifiJoinAudit(extension, join);
      formatWifiJoinAudit(join, output, capacity, used);
      return true;
    }
    case AUDIT_LAYOUT_WIFI_LOSS: {
      WifiLossAudit loss;
      decodeWifiLossAudit(extension, loss);
      formatWifiLossAudit(loss, output, capacity, used);
      return true;
    }
    case AUDIT_LAYOUT_SCALE_CONNECT: {
      ScaleConnectAudit link;
      decodeScaleConnectAudit(extension, link);
      formatScaleConnectAudit(link, argument2, output, capacity, used);
      return true;
    }
    case AUDIT_LAYOUT_SCALE_DISCONNECT: {
      ScaleDisconnectAudit link;
      decodeScaleDisconnectAudit(extension, link);
      formatScaleDisconnectAudit(link, output, capacity, used);
      return true;
    }
    case AUDIT_LAYOUT_LINK_SIGNAL: {
      LinkSignalAudit signal;
      decodeLinkSignalAudit(extension, signal);
      formatLinkSignalAudit(signal, output, capacity, used);
      return true;
    }
    default:
      return false;
  }
}

}  // namespace openbrewbyweight
