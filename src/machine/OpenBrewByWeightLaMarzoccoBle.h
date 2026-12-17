#pragma once

// The controller's Bluetooth client for one La Marzocco machine. It knows how
// a link works, not who asks for one, why, or who else uses the radio.
// Except where noted, one task owns it: nothing here waits, service() advances
// it and state() tells what came of the last request.

#include "OpenBrewByWeightLaMarzoccoBleRecord.h"
#include "OpenBrewByWeightLaMarzoccoTypes.h"

#include <cstdint>

namespace openbrewbyweight {

class OpenBrewByWeightLaMarzoccoBle {
 public:
  // `wake` runs on the host task whenever there is something for service().
  void begin(void (*wake)()) { wake_ = wake; }

  // The client never searches: it waits for the machine with this serial
  // among the advertisements that any search under way already receives. Its
  // name proves it; with `byService` the first nameless machine will do.
  void learnAddress(const char *serial, bool byService);
  void stopLearning();
  // The address once it was heard; hands it over a single time.
  bool takeAddress(LaMarzoccoBleAddress &address, bool &named);
  // What was heard since it began to learn.
  struct Heard {
    uint32_t all = 0, machines = 0;  // Advertisements, and those with the machines' service.
    int8_t rssi = 0;                 // Of the last of these.
  };
  static Heard heard();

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
  // Times another client's search found the radio taken since the start.
  static uint32_t searchWaits();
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
  uint32_t readAtMs_ = 0, lookedUpAtMs_ = 0;
  uint32_t syncGeneration_ = 0;
  int32_t code_ = 0;
  uint16_t brewTarget_ = 0, received_ = 0;
  int8_t rssi_ = 0;
  LaMarzoccoBleState state_ = LaMarzoccoBleState::IDLE;
  LaMarzoccoBleError error_ = LaMarzoccoBleError::NONE;
  LaMarzoccoPowerState power_ = LaMarzoccoPowerState::UNKNOWN;
  Request request_ = Request::NONE;
  bool reading_ = false, rereading_ = false;
  bool denied_ = false, deniedAgain_ = false;
};

}  // namespace openbrewbyweight
