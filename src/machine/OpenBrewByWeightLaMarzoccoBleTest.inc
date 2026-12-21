// Temporary: the Bluetooth test buttons in Diagnostics, included after the
// Bluetooth route. A test uses the route's own functions, never the cloud,
// and is never retried. Deleting this file, its header, its web endpoint and
// the lines named bleTest removes them all.
namespace {
constexpr uint32_t kBleTestHoldMs = 10U * 60U * 1000U;  // A link opened by hand, unused.
constexpr uint32_t kBleTestTurnMs = 15000;              // For the scale to lend the radio.
}  // namespace

// Any task: takes the request or says why not. The cloud task runs it.
LaMarzoccoBleTestRefusal OpenBrewByWeightLaMarzoccoService::startBleTest(LaMarzoccoBleTest test) {
  const bool power = test == LaMarzoccoBleTest::POWER_ON || test == LaMarzoccoBleTest::POWER_OFF;
  const bool allowed = bleMayOrder();
  TaskLockGuard lock(mux_);
  if (task_ == nullptr || test == LaMarzoccoBleTest::NONE || !config_.accountConfigured ||
      bleRecord_.serial[0] == '\0' ||
      (test != LaMarzoccoBleTest::SETUP && (bleRecord_.token[0] == '\0' || !bleRecord_.address.known)))
    return LaMarzoccoBleTestRefusal::NOT_READY;
  LaMarzoccoRequest request;
  request.type = test == LaMarzoccoBleTest::POWER_ON ? LaMarzoccoRequestType::SET_POWER_ON
                                                     : LaMarzoccoRequestType::SET_STANDBY;
  request.origin = LaMarzoccoRequestOrigin::MANUAL;
  if (power && !powerAllowed(request, config_, manualPower_)) return LaMarzoccoBleTestRefusal::POWER_DISABLED;
  if (!allowed || backflush_.status().busy() || (test == LaMarzoccoBleTest::CONNECT && apActive_.load()))
    return LaMarzoccoBleTestRefusal::CYCLE_ACTIVE;
  if (bleTestStatus_.running || desiredPower_.present || desiredTemperature_.present)
    return LaMarzoccoBleTestRefusal::BUSY;
  bleTestStatus_.test = test;
  bleTestStatus_.running = bleTestRequested_ = true;
  bleTestStatus_.result = "running";
  bleTestStatus_.durationMs = 0;
  xTaskNotifyGive(task_);
  return LaMarzoccoBleTestRefusal::NONE;
}

LaMarzoccoBleTestStatus OpenBrewByWeightLaMarzoccoService::bleTestStatus() const {
  TaskLockGuard lock(mux_);
  return bleTestStatus_;
}

void OpenBrewByWeightLaMarzoccoService::finishBleTest(const char *result) {
  LaMarzoccoBleTestStatus status;
  {
    TaskLockGuard lock(mux_);
    bleTestStatus_.running = false;
    bleTestStatus_.result = result;
    bleTestStatus_.durationMs = millis() - bleTestStartedAtMs_;
    status = bleTestStatus_;
  }
  bleTestHoldAtMs_ = millis();
  serialTraceCategoryf(LogLevel::INFO, DebugCategory::MACHINE_LINK, "La Marzocco Bluetooth test %s: %s in %lu ms",
                       laMarzoccoBleTestName(status.test), result,
                       static_cast<unsigned long>(status.durationMs));
}

void OpenBrewByWeightLaMarzoccoService::serviceBleTest() {
  bool starts, running, permitted;
  LaMarzoccoBleTest test;
  {
    TaskLockGuard lock(mux_);
    starts = bleTestRequested_;
    bleTestRequested_ = false;
    running = bleTestStatus_.running;
    test = bleTestStatus_.test;
    permitted = manualPower_ && !backflush_.status().busy();
  }
  if (starts) {
    bleTestStartedAtMs_ = millis();
    bleTestOrder_ = {};
    bleTestOrder_.wanted = test == LaMarzoccoBleTest::POWER_ON ? LaMarzoccoPowerState::ON : LaMarzoccoPowerState::OFF;
    if (test == LaMarzoccoBleTest::CONNECT) {
      bleReleased_ = false;
      if (!ble_.linked() && ble_.state() == LaMarzoccoBleState::IDLE && !openBle(kBleTestTurnMs)) {
        finishBleTest("not_possible");
        return;
      }
      bleTestLink_ = true;
    } else if (test == LaMarzoccoBleTest::DISCONNECT) {
      releaseBle();
    } else if (test == LaMarzoccoBleTest::SETUP) {
      // Starts over as after signing in, except that the token stays until the
      // cloud sends it again: a failed request must not end the fallback.
      TaskLockGuard lock(mux_);
      const bool fallback = bleRecord_.fallback, cloud = cloudDeliversLocked();
      if (fallback && cloud) {
        bleRecord_.address = {};
        bleIdentity_ = identityGeneration_;
      }
      lock.unlock();
      if (!fallback) return finishBleTest("not_possible");
      if (!cloud) return finishBleTest("no_token");
      ble_.close();
      bleTestLink_ = false;
      bleTokenRefused_ = true;  // Asks for it again.
      bleTokenRetryAtMs_ = 0;
      bleFailures_ = 0;
    } else if (!ble_.linked()) {
      finishBleTest("not_connected");
      return;
    }
  }
  if (!running) {
    if (bleTestLink_ && (!ble_.linked() || millis() - bleTestHoldAtMs_ >= kBleTestHoldMs)) {
      bleTestLink_ = false;
      if (!routePolicy_.wantsLink()) ble_.close();
    }
    return;
  }
  const LaMarzoccoBleState state = ble_.state();
  switch (test) {
    case LaMarzoccoBleTest::CONNECT:
      if (state == LaMarzoccoBleState::READY) {
        noteBleReading();
        finishBleTest("ok");
      } else if (state == LaMarzoccoBleState::IDLE) {
        finishBleTest(ble_.lastError() == LaMarzoccoBleError::NONE ? "canceled"
                                                                   : laMarzoccoBleErrorName(ble_.lastError()));
      }
      break;
    case LaMarzoccoBleTest::DISCONNECT:
      if (state == LaMarzoccoBleState::IDLE) {
        bleTestLink_ = false;
        finishBleTest("ok");
      }
      break;
    case LaMarzoccoBleTest::SETUP: {
      TaskLockGuard lock(mux_);
      const bool current = bleRecord_.fallback && bleIdentity_ == identityGeneration_;
      const bool found = bleRecord_.address.known;
      lock.unlock();
      const bool denied = bleTokenRefused_ && bleTokenRetryAtMs_ != 0;
      if (!current || denied) bleTokenRefused_ = false;
      if (!current) finishBleTest("canceled");
      else if (denied) finishBleTest("no_token");
      else if (found && !bleTokenRefused_) finishBleTest("ok");
      break;
    }
    default: {
      const bool power = test != LaMarzoccoBleTest::READ;
      switch (stepBle(bleTestOrder_, power, power ? bleMayOrder() && permitted : bleAllowed())) {
        case BleStep::PENDING: return;
        case BleStep::DONE: finishBleTest("ok"); break;
        case BleStep::ALREADY: finishBleTest("already"); break;
        case BleStep::UNCONFIRMED: finishBleTest("not_confirmed"); break;
        case BleStep::CANCELED: finishBleTest("canceled"); break;
        case BleStep::FAILED:
          finishBleTest(ble_.lastError() == LaMarzoccoBleError::NONE ? "canceled"
                                                                     : laMarzoccoBleErrorName(ble_.lastError()));
      }
    }
  }
  TaskLockGuard lock(mux_);
  if (ble_.power() != LaMarzoccoPowerState::UNKNOWN)
    bleTestStatus_.power = ble_.power() == LaMarzoccoPowerState::ON ? "on" : "off";
}
