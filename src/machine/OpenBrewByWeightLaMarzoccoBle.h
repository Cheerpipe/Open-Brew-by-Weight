#pragma once

// The controller's Bluetooth client for one La Marzocco machine. It knows how
// a link works and nothing of the cloud, the routes, the scale or who may ask.
// Except where noted, one task owns it: nothing here waits, service() advances
// it and state() tells what came of the last request.

#include "OpenBrewByWeightLaMarzoccoBleRecord.h"
#include "OpenBrewByWeightLaMarzoccoTypes.h"

#include <cstdint>

namespace openbrewbyweight {

enum class LaMarzoccoBleState : uint8_t {
  IDLE,
  WAITING_TURN,    // For the radio to wake and for the turn to connect.
  CONNECTING,
  PREPARING,       // Finding the characteristics.
  AUTHENTICATING,  // Until the machine accepts the token and reports its mode.
  READY,
  BUSY,            // One read or one order.
  CLOSING,
  LOST             // The host never confirmed the end: looked up until it does.
};
enum class LaMarzoccoBleError : uint8_t {
  NONE,
  RADIO_BUSY,
  CONNECT_FAILED,
  CONNECT_TIMEOUT,
  LINK_LOST,
  UNSUPPORTED,    // The expected characteristics are missing.
  TOKEN_REFUSED,  // Answered on a healthy link: asking again will not help.
  NO_ANSWER,
  BAD_ANSWER,
  NO_MEMORY,
  HOST_RESET,
  COUNT
};
const char *laMarzoccoBleStateName(LaMarzoccoBleState state);
const char *laMarzoccoBleErrorName(LaMarzoccoBleError error);

// What Diagnostics shows. The token itself never leaves the service.
struct LaMarzoccoBleStatus {
  const char *route = "none";  // A laMarzoccoRouteName(), or "released" while the slot is left free.
  LaMarzoccoBleState state = LaMarzoccoBleState::IDLE;
  LaMarzoccoBleError error = LaMarzoccoBleError::NONE;  // Of the last attempt or link.
  int32_t code = 0;
  uint32_t readAtUtcSec = 0;  // Last state read over Bluetooth; 0 for none.
  int8_t rssi = 0;            // Signal at that reading; 0 for unknown.
  const char *command = "none";  // Last order carried over Bluetooth, and how it ended.
  const char *commandResult = "";
  uint32_t commandAtUtcSec = 0;
  // Since the start, test buttons left out.
  uint32_t links = 0, failures = 0;
  uint32_t cloudUpAttempts = 0;  // Attempts while the cloud delivered the state.
  uint32_t scaleWaits = 0;       // Times the scale found the radio taken.
  bool fallback = true;       // The owner lets Bluetooth stand in for the cloud.
  bool tokenPresent = false;
  bool addressKnown = false;
};

class OpenBrewByWeightLaMarzoccoBle {
 public:
  // `wake` runs on the host task whenever there is something for service().
  void begin(void (*wake)()) { wake_ = wake; }

  // The client never searches: it waits for the machine with this serial
  // among the advertisements that the scale's own search already receives.
  void learnAddress(const char *serial);
  void stopLearning();
  // The address once it was heard; hands it over a single time.
  bool takeAddress(LaMarzoccoBleAddress &address);

  // Connects and authenticates; READY is proven by a first reading. Refused
  // unless IDLE. `turnLimitMs` bounds the wait for the radio.
  bool open(const LaMarzoccoBleAddress &address, const char *token, uint32_t turnLimitMs);
  void close();
  // One request at a time, refused unless READY. READY again means it
  // succeeded; any failure closes the link.
  bool readPower();
  bool readBrewTarget();
  bool orderPower(bool on);
  bool orderBrewTarget(uint16_t deciC);
  void service();

  LaMarzoccoBleState state() const { return state_; }
  bool linked() const { return state_ == LaMarzoccoBleState::READY || state_ == LaMarzoccoBleState::BUSY; }
  // Why the last attempt or link ended, and the host's own code.
  LaMarzoccoBleError lastError() const { return error_; }
  int32_t lastCode() const { return code_; }
  LaMarzoccoPowerState power() const { return power_; }
  uint32_t powerAtMs() const { return powerAtMs_; }  // When it was asked for.
  // Times the scale found the radio taken since the start.
  static uint32_t scaleWaits();
  int8_t rssi() const { return rssi_; }              // Measured with it; 0 for unknown.
  uint16_t brewTargetDeciC() const { return brewTarget_; }
  // What the machine said to the last order, until the next request.
  const char *orderAnswer() const;

 private:
  enum class Request : uint8_t { NONE, TOKEN, MODE, BOILERS, ORDER };
  struct Workspace;

  void enter(LaMarzoccoBleState state, uint32_t limitMs);
  void enterIdle(LaMarzoccoBleError error, int32_t code = 0);
  void fail(LaMarzoccoBleError error, int32_t code = 0);
  void beginClosing();
  void connect();
  void discover();
  bool request(Request request, const char *text, size_t length);
  void read();
  void answered();
  bool submitted(int status);
  void returnTurn();

  void (*wake_)() = nullptr;
  Workspace *work_ = nullptr;  // In PSRAM, only while not IDLE.
  LaMarzoccoBleAddress address_;
  uint32_t enteredAtMs_ = 0, limitMs_ = 0, stepAtMs_ = 0;
  uint32_t requestedAtMs_ = 0, powerAtMs_ = 0, rereadAtMs_ = 0, lookedUpAtMs_ = 0;
  uint32_t syncGeneration_ = 0;
  int32_t code_ = 0;
  uint16_t brewTarget_ = 0, received_ = 0;
  int8_t rssi_ = 0;
  LaMarzoccoBleState state_ = LaMarzoccoBleState::IDLE;
  LaMarzoccoBleError error_ = LaMarzoccoBleError::NONE;
  LaMarzoccoPowerState power_ = LaMarzoccoPowerState::UNKNOWN;
  Request request_ = Request::NONE;
  bool reading_ = false, rereading_ = false, denied_ = false, terminated_ = false;
};

}  // namespace openbrewbyweight
