#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace openbrewbyweight {

// Never defined: reaching it while a literal is checked stops the build.
void literalRejected(const char *why);

// An HTTP status line. Literals are checked at compile time, so an error code
// or a sentence in its place does not build.
struct HttpStatus {
  const char *line;
  consteval explicit HttpStatus(const char *text) : line(text) {
    for (size_t i = 0; i < 3; ++i)
      if (text[i] < '0' || text[i] > '9') literalRejected("a status line starts with three digits");
    if (text[3] != ' ') literalRejected("a status line names its code");
  }
  constexpr operator const char *() const { return line; }
};

// An upper-case word of the HTTP API (an error code, a confirmation), checked
// like HttpStatus and written "LIKE_THIS"_api; named() takes one from a lookup
// table at run time.
struct ApiToken {
  const char *text;
  consteval explicit ApiToken(const char *literal) : text(literal) {
    if (*literal == '\0') literalRejected("an API word is not empty");
    for (; *literal != '\0'; ++literal)
      if (*literal != '_' && (*literal < 'A' || *literal > 'Z') && (*literal < '0' || *literal > '9'))
        literalRejected("an API word holds A-Z, 0-9 and _");
  }
  static constexpr ApiToken named(const char *word) {
    ApiToken token("UNNAMED");
    token.text = word;
    return token;
  }
};
consteval ApiToken operator""_api(const char *literal, size_t) { return ApiToken(literal); }

// Network identity and STA configuration types shared by persistence and the
// network service (keeps OpenBrewByWeightDomain.h within its line ceiling).

// User-facing device name advertised over mDNS. The stored form allows
// letters, digits, spaces, and hyphens; deviceNameToMdnsHost() derives the
// RFC 1123 host label announced as <host>.local.
constexpr size_t DEVICE_NAME_CAPACITY = 33;
constexpr char DEFAULT_DEVICE_NAME[] = "openbrewbyweight";
static_assert(sizeof(DEFAULT_DEVICE_NAME) <= DEVICE_NAME_CAPACITY,
              "Default device name must fit its persisted capacity");

inline bool validDeviceName(const char *name) {
  if (name == nullptr) {
    return false;
  }
  const size_t length = strnlen(name, DEVICE_NAME_CAPACITY);
  if (length == 0 || length >= DEVICE_NAME_CAPACITY) {
    return false;
  }
  if (name[0] == ' ' || name[0] == '-' || name[length - 1] == ' ' ||
      name[length - 1] == '-') {
    return false;
  }
  for (size_t index = 0; index < length; ++index) {
    const char c = name[index];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '-' || c == ' ')) {
      return false;
    }
  }
  return true;
}

// Maps a valid device name onto a mDNS/Bonjour display instance name:
// words of the name in title case joined by single spaces (e.g. the default
// name yields "Openbrewbyweight"). Returns the length, or 0 when the
// arguments are unusable.
inline size_t deviceNameToInstanceLabel(char *out, size_t capacity,
                                         const char *name) {
  if (out == nullptr || name == nullptr || capacity == 0) {
    return 0;
  }
  size_t length = 0;
  bool atWordStart = true;
  for (size_t index = 0; index < DEVICE_NAME_CAPACITY && name[index] != '\0';
       ++index) {
    char c = name[index];
    if (c == ' ' || c == '-') {
      c = ' ';
      if (!atWordStart && length > 0) {
        if (length + 1 >= capacity) {
          return 0;
        }
        out[length++] = c;
      }
      atWordStart = true;
      continue;
    }
    if (c >= 'a' && c <= 'z' && atWordStart) {
      c = static_cast<char>(c - 'a' + 'A');
    }
    if (length + 1 >= capacity) {
      return 0;
    }
    out[length++] = c;
    atWordStart = false;
  }
  while (length > 0 && out[length - 1] == ' ') {
    --length;
  }
  out[length] = '\0';
  return length;
}

// Maps a valid device name onto its mDNS host label: lowercase, spaces to
// hyphens, collapsed and trimmed hyphens. Returns the label length, or 0
// when the arguments are unusable. A valid name always yields length >= 1
// and well under the 63-byte DNS label limit.
inline size_t deviceNameToMdnsHost(char *out, size_t capacity,
                                   const char *name) {
  if (out == nullptr || name == nullptr || capacity == 0) {
    return 0;
  }
  size_t length = 0;
  bool previousHyphen = true;  // Trims a leading hyphen for free.
  for (size_t index = 0; index < DEVICE_NAME_CAPACITY && name[index] != '\0';
       ++index) {
    char c = name[index];
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
    if (c == ' ') {
      c = '-';
    }
    if (c == '-') {
      if (previousHyphen) {
        continue;
      }
      previousHyphen = true;
    } else {
      previousHyphen = false;
    }
    if (length + 1 >= capacity) {
      return 0;
    }
    out[length++] = c;
  }
  while (length > 0 && out[length - 1] == '-') {
    --length;
  }
  out[length] = '\0';
  return length;
}

enum class StaIpMode : uint8_t { DHCP = 0, STATIC = 1 };

enum class StaConfigState : uint8_t { CONFIRMED = 0, PENDING = 1 };

// Signal bars (1-3, 0 unknown) with a 3 dB hysteresis: a level moves only
// once the reading clears its -60/-80 dBm boundary by the margin, so a link
// idling on a boundary does not flap the header and its stream delta.
inline uint8_t connectionSignalLevel(uint8_t previous, bool valid, int8_t rssi) {
  if (!valid || rssi > 0) return 0;
  const auto level = [](int dbm) -> uint8_t { return dbm >= -60 ? 3 : dbm >= -80 ? 2 : 1; };
  if (previous == 0) return level(rssi);
  const uint8_t up = level(rssi - 3), down = level(rssi + 3);
  return up > previous ? up : down < previous ? down : previous;
}

// Station link, numbered as the status codes the Web UI log has always shown
// (wifiStatusName).
enum class StaLink : uint8_t {
  IDLE = 0,
  NO_SSID = 1,
  CONNECTED = 3,
  CONNECT_FAILED = 4,
  CONNECTION_LOST = 5,
  DISCONNECTED = 6,
  STOPPED = 254,
};

// The link after a station disconnect with this 802.11 reason (non-zero), and
// whether the driver associates again: only after the boot's first failure,
// never after its own disconnect (8). An expired authentication (2) keeps the
// link; a later association failure (203) is final.
struct StaDisconnectStep {
  StaLink link;
  bool retry;
};
inline StaDisconnectStep staDisconnectStep(uint8_t reason, bool firstDisconnect, StaLink link) {
  if (reason == 201) link = StaLink::NO_SSID;
  else if (reason == 202 && !firstDisconnect) link = StaLink::CONNECT_FAILED;
  else if (reason == 200 || reason == 204) link = StaLink::CONNECTION_LOST;
  else if (reason != 2) link = StaLink::DISCONNECTED;
  if (reason == 8) return {link, false};
  if (!firstDisconnect && reason == 203) link = StaLink::CONNECT_FAILED;
  return {link, firstDisconnect};
}

// Captive-portal DNS reply to a UDP query of `length` bytes, written to
// `reply`, which has room for length + 16 bytes; 0 drops the query. One
// standard question comes back with an A record for `address` (TTL 60 s) when
// it asks for A or ANY and with no answer otherwise; any other query gets a
// bare NXDOMAIN header. Responses, short packets and a question name without
// its terminator are dropped.
inline uint16_t captiveDnsReply(const uint8_t *query, uint16_t length,
                                const uint8_t address[4], uint8_t *reply) {
  constexpr uint16_t HEADER = 12;
  if (length < HEADER + 5 || (query[2] & 0x80) != 0) return 0;
  const auto read16 = [query](uint16_t at) { return uint16_t(query[at] << 8 | query[at + 1]); };
  const bool single = read16(4) == 1 && read16(6) == 0 && read16(8) == 0;
  uint16_t nameEnd = HEADER;
  while (nameEnd < length - 4 && query[nameEnd] != 0) ++nameEnd;
  if (single && nameEnd >= length - 4) return 0;
  const bool answer = single && ((query[2] >> 3) & 0x0F) == 0;
  const uint16_t questionEnd = answer ? nameEnd + 5 : HEADER;
  const uint16_t type = answer ? read16(nameEnd + 1) : 0;
  const bool withAddress = type == 1 || type == 255;
  memcpy(reply, query, questionEnd);
  reply[2] |= 0x80;
  if (!answer) reply[3] = static_cast<uint8_t>((reply[3] & 0xF0) | 3);
  const uint8_t counts[8] = {0, answer, 0, withAddress, 0, 0, 0, 0};
  memcpy(reply + 4, counts, sizeof(counts));
  if (!withAddress) return questionEnd;
  const uint8_t record[12] = {0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4};
  memcpy(reply + questionEnd, record, sizeof(record));
  memcpy(reply + questionEnd + sizeof(record), address, 4);
  return static_cast<uint16_t>(questionEnd + sizeof(record) + 4);
}

}  // namespace openbrewbyweight
