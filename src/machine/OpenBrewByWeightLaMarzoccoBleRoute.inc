// Included inside the facade's namespace after the companion route.
// Bluetooth route: reaches the selected machine while its cloud is down. The
// cloud task alone runs it; mux_ is never held during a radio or flash call.

namespace {
// Attempts in a row without the machine before its address is learned again.
constexpr uint8_t kBleRelearnFailures = 3;
// The client's callbacks run on the host task and only wake the worker.
std::atomic<TaskHandle_t> gBleWorker{nullptr};
void wakeBleWorker() {
  if (const TaskHandle_t worker = gBleWorker.load(std::memory_order_acquire)) xTaskNotifyGive(worker);
}
bool firmwareUpdating() {
  const uint32_t at = outboundFirmwareUpdateAtMs.load(std::memory_order_acquire);
  return at != 0 && millis() - at < la_marzocco_timing::kFirmwareUpdateQuietMs;
}
}  // namespace

// Under mux_, with the settings as saved. Switched off, the firmware publishes
// no account, which is not a removed one: the record stays for when it is on.
void OpenBrewByWeightLaMarzoccoService::adoptBleMachineLocked(
    const LaMarzoccoPersistedSettings &settings) {
  if (bleRecordLoaded_ && !firmwareCompatibilityMode() && bleRecord_.adopt(settings))
    bleRecordDirty_ = true;
}

void OpenBrewByWeightLaMarzoccoService::loadBleRecord() {
  LaMarzoccoBleRecord record;
  const SettingsBlobLoad loaded = loadLaMarzoccoBle(record);
  ble_.begin(wakeBleWorker);
  {
    TaskLockGuard lock(mux_);
    bleRecord_ = record;
    bleRecordLoaded_ = true;
    bleStatus_.fallback = bleRecord_.fallback != 0;
    adoptBleMachineLocked(config_);
  }
  record.forgetMachine();
  if (loaded == SettingsBlobLoad::INVALID)
    serialTraceCategoryf(LogLevel::WARNING, DebugCategory::MACHINE_LINK,
                         "La Marzocco Bluetooth record unreadable; it is requested again");
}

bool OpenBrewByWeightLaMarzoccoService::setBleFallback(bool allowed) {
  {
    TaskLockGuard lock(mux_);
    if (bleStatus_.fallback == allowed) return true;
    if (!bleRecordLoaded_) return false;
    bleRecord_.fallback = bleStatus_.fallback = allowed;
    bleRecordDirty_ = true;
  }
  if (task_ != nullptr) xTaskNotifyGive(task_);
  serialTraceCategoryf(LogLevel::INFO, DebugCategory::MACHINE_LINK, "La Marzocco Bluetooth when the cloud is down: %s",
                       allowed ? "on" : "off");
  return true;
}

// Writes a changed record, only while nothing needs the machine or the scale.
void OpenBrewByWeightLaMarzoccoService::saveBleRecord() {
  LaMarzoccoError gate;
  if (!mayActNow(gate) || shotActive_.load() || outboundShotActive.load() || scaleConnecting_.load())
    return;
  LaMarzoccoBleRecord record;
  {
    TaskLockGuard lock(mux_);
    if (!bleRecordDirty_ || (bleRecordRetryAtMs_ != 0 && !tickReached(millis(), bleRecordRetryAtMs_))) return;
    bleRecordRetryAtMs_ = 0;
    record = bleRecord_;
    bleRecordDirty_ = false;
  }
  const bool saved = saveLaMarzoccoBle(record);
  record.forgetMachine();
  if (saved) return;
  {
    TaskLockGuard lock(mux_);
    bleRecordDirty_ = true;
    bleRecordRetryAtMs_ = (millis() + la_marzocco_timing::kExhaustedCooldownMs) | 1U;
  }
  serialTraceCategoryf(LogLevel::WARNING, DebugCategory::MACHINE_LINK,
                       "La Marzocco Bluetooth record not saved; trying again in a minute");
}

// Whether the cloud, reached directly or through the companion, is keeping the
// machine's state current. Without Show power state nothing is read: a usable
// network stands for it.
bool OpenBrewByWeightLaMarzoccoService::cloudDeliversLocked() const {
  if (!config_.accountConfigured) return false;
  if ((config_.options & LA_MARZOCCO_OBSERVE_STATE) == 0) {
    LaMarzoccoError gate;
    return cloudReachable(gate) && !(desiredPower_.present && desiredPower_.cloudBlocked) &&
        !(desiredTemperature_.present && desiredTemperature_.cloudBlocked);
  }
  if (companion_.status.route == LaMarzoccoCompanionRoute::COMPANION ||
      config_.connectionType == static_cast<uint8_t>(LaMarzoccoConnectionType::WEBSOCKET))
    return liveSubscriptionLocked();
  // "Machine offline" is an error of the read, but the cloud did answer.
  return staConnected_.load() && !apActive_.load() && observationFence_.cloudAtMs != 0 &&
      (published_.error == LaMarzoccoError::NONE || observationFence_.offline) &&
      millis() - observationFence_.cloudAtMs < 2 * la_marzocco_timing::kStatePollMs;
}

// The token comes with the account's machine list, which is otherwise read
// only when signing in: one request per installation, with the cloud steady
// and nothing else to do, and no more than one a day while it brings none.
bool OpenBrewByWeightLaMarzoccoService::bleTokenDue() {
  const uint32_t now = millis();
  LaMarzoccoError gate;
  const bool quiet = networkEligible(gate) && !shotActive_.load() && !outboundShotActive.load() &&
      !scaleConnecting_.load();
  TaskLockGuard lock(mux_);
  const bool delivers = cloudDeliversLocked();
  if (delivers != cloudSteady_) cloudSteadySinceMs_ = now;
  cloudSteady_ = delivers;
  return delivers && quiet && now - cloudSteadySinceMs_ >= la_marzocco_timing::kCloudSteadyMs &&
      bleRecord_.fallback && bleRecord_.serial[0] != '\0' && (bleRecord_.token[0] == '\0' || bleTokenRefused_) &&
      (bleTokenRetryAtMs_ == 0 || tickReached(now, bleTokenRetryAtMs_)) && !pending_.present &&
      !desiredPower_.present && !desiredTemperature_.present && !backflush_.status().busy();
}

void OpenBrewByWeightLaMarzoccoService::requestBleToken() {
  LaMarzoccoPersistedSettings settings;
  {
    TaskLockGuard lock(mux_);
    settings = config_;
  }
  bleTokenRetryAtMs_ = (millis() + la_marzocco_timing::kBleTokenRetryMs) | 1U;
  if (ensureWorkBuffer() && ensureSession(settings, false) && ensureIoBuffer()) {
    const bool answered = cloudRequest(settings, kThingsUrl, HTTP_METHOD_GET, nullptr, true,
                                       {"bluetooth_token", "/things"});
    cJSON *root = answered ? parseResponse(io_->response) : nullptr;
    storeBleToken(root, settings.selectedSerial);
    if (root != nullptr) cJSON_Delete(root);
    work_->responseUsed = 0;
    releaseIoBuffer();
  }
  wipeLaMarzoccoSettings(settings);
  // The companion route keeps no direct session open.
  if (companionRoute_.load()) releaseWorkBuffer();
  TaskLockGuard lock(mux_);
  const bool missing = bleRecord_.token[0] == '\0';
  lock.unlock();
  if (missing)
    serialTraceCategoryf(LogLevel::WARNING, DebugCategory::MACHINE_LINK,
                         "La Marzocco Bluetooth token not available: no Bluetooth fallback yet, "
                         "trying again in a day");
}

// Keeps the token of the selected machine from an account listing.
void OpenBrewByWeightLaMarzoccoService::storeBleToken(const cJSON *things, const char *serial) {
  char token[sizeof(bleRecord_.token)];
  decodeLaMarzoccoBleToken(things, serial, token, sizeof(token));
  bool stored = false;
  {
    TaskLockGuard lock(mux_);
    const bool ours = token[0] != '\0' && strcmp(bleRecord_.serial, serial) == 0;
    if (ours) bleTokenRefused_ = false;
    if (ours && strcmp(bleRecord_.token, token) != 0) {
      (void)secureCopy(bleRecord_.token, sizeof(bleRecord_.token), token);
      bleRecordDirty_ = stored = true;
    }
  }
  secureWipe(token, sizeof(token));
  if (stored)
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::MACHINE_LINK, "La Marzocco Bluetooth token received");
}

// Learns the machine's address from what the scale's search hears anyway. The
// first machine heard serves at once; until it accepts the token, or the name
// with the serial arrives, the search goes on in case it is another one.
void OpenBrewByWeightLaMarzoccoService::learnBleAddress() {
  char serial[sizeof(bleRecord_.serial)];
  bool wanted, known;
  if (ble_.linked()) bleAddressProven_ = true;
  if (bleScaleCycleActive()) {
    ble_.stopLearning();
    return;
  }
  {
    TaskLockGuard lock(mux_);
    known = bleRecord_.address.known;
    wanted = bleRecord_.fallback && bleRecord_.serial[0] != '\0' &&
        (!known || !bleAddressProven_ || bleFailures_ >= kBleRelearnFailures);
    memcpy(serial, bleRecord_.serial, sizeof(serial));
  }
  logBleSearch(wanted && !known);
  if (!wanted) {
    ble_.stopLearning();
    return;
  }
  ble_.learnAddress(serial, !known);
  LaMarzoccoBleAddress address;
  bool named;
  if (!ble_.takeAddress(address, named)) return;
  bleAddressProven_ = named;
  bleFailures_ = 0;  // It is there: if this was its address, the next three attempts use it too.
  {
    TaskLockGuard lock(mux_);
    if (strcmp(bleRecord_.serial, serial) != 0) return;
    if (memcmp(&bleRecord_.address, &address, sizeof(address)) == 0) return;
    bleRecord_.address = address;
    bleRecordDirty_ = true;
  }
  if (known) bleTokenRefused_ = false;  // It was another machine that refused it.
  const OpenBrewByWeightLaMarzoccoBle::Heard heard = ble_.heard();
  serialTraceCategoryf(LogLevel::INFO, DebugCategory::MACHINE_LINK,
                       "La Marzocco Bluetooth address learned by its %s after %lu advertisements, %lu of a La Marzocco, rssi=%d",
                       named ? "name" : "service", static_cast<unsigned long>(heard.all),
                       static_cast<unsigned long>(heard.machines), static_cast<int>(heard.rssi));
}

// While the machine is still to be found, says what is heard: after a minute,
// and then ever less often, up to once an hour.
void OpenBrewByWeightLaMarzoccoService::logBleSearch(bool searching) {
  const uint32_t now = millis();
  if (!searching) {
    bleSearchLogMs_ = 0;
  } else if (bleSearchLogMs_ == 0) {
    bleSearchLogMs_ = la_marzocco_timing::kBleRetryMaxMs;
    bleSearchLoggedAtMs_ = now;
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::MACHINE_LINK,
                         "La Marzocco Bluetooth: looking for the machine while the scale is searched for");
  } else if (now - bleSearchLoggedAtMs_ >= bleSearchLogMs_) {
    bleSearchLogMs_ = std::min(2 * bleSearchLogMs_, la_marzocco_timing::kBleLogCountMs);
    bleSearchLoggedAtMs_ = now;
    const OpenBrewByWeightLaMarzoccoBle::Heard heard = ble_.heard();
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::MACHINE_LINK,
                         "La Marzocco Bluetooth: machine not found yet, %lu advertisements heard, %lu of a La Marzocco",
                         static_cast<unsigned long>(heard.all), static_cast<unsigned long>(heard.machines));
  }
}

// A shot or rinse, with or without a scale.
bool OpenBrewByWeightLaMarzoccoService::bleCycleActive() const {
  return shotActive_.load(std::memory_order_acquire) || outboundShotActive.load(std::memory_order_acquire) ||
      outboundRinseActive.load(std::memory_order_acquire);
}

// One with a scale, until its final weight is taken and even if the scale is
// lost: the radio is the scale's alone, to read it or to reconnect it.
bool OpenBrewByWeightLaMarzoccoService::bleScaleCycleActive() const {
  return (bleCycleActive() || outboundDripActive.load(std::memory_order_acquire)) &&
      (bleScaleCycle_.load(std::memory_order_acquire) || outboundScaleConnected.load(std::memory_order_acquire));
}

// What nothing over Bluetooth may overlap, whoever asks: a shot or rinse with a
// scale, a scale connecting, maintenance and a firmware update.
bool OpenBrewByWeightLaMarzoccoService::bleAllowed() const {
  LaMarzoccoError gate;
  return mayActNow(gate) && !firmwareUpdating() && !bleScaleCycleActive() &&
      !scaleConnecting_.load(std::memory_order_acquire);
}

// The machine is never told to change during a shot or rinse, with or without a scale.
bool OpenBrewByWeightLaMarzoccoService::bleMayOrder() const { return bleAllowed() && !bleCycleActive(); }

bool OpenBrewByWeightLaMarzoccoService::openBle(uint32_t turnLimitMs) {
  LaMarzoccoBleRecord record;
  {
    TaskLockGuard lock(mux_);
    record = bleRecord_;
    bleIdentity_ = identityGeneration_;
  }
  const bool opened = bleAllowed() && ble_.open(record.address, record.token, turnLimitMs);
  record.forgetMachine();
  return opened;
}

// Leaves the machine's only slot to the official app for a while.
void OpenBrewByWeightLaMarzoccoService::releaseBle() {
  bleReleased_ = true;
  bleReleasedAtMs_ = millis();
  ble_.close();
  serialTraceCategoryf(LogLevel::INFO, DebugCategory::MACHINE_LINK, "La Marzocco Bluetooth left free for %lu minutes",
                       static_cast<unsigned long>(la_marzocco_timing::kBleReleaseMs / 60000));
}

void OpenBrewByWeightLaMarzoccoService::noteBleReading() {
  const time_t now = time(nullptr);
  TaskLockGuard lock(mux_);
  bleStatus_.readAtUtcSec = now >= 1700000000 ? static_cast<uint32_t>(now) : 0;
  bleStatus_.rssi = ble_.rssi();
}

void OpenBrewByWeightLaMarzoccoService::noteBleCommand(const char *command, BleStep step) {
  const time_t now = time(nullptr);
  TaskLockGuard lock(mux_);
  bleStatus_.command = command;
  bleStatus_.commandResult = step == BleStep::DONE ? "done"
      : step == BleStep::ALREADY ? "already"
      : step == BleStep::UNCONFIRMED ? "not_confirmed"
      : step == BleStep::CANCELED ? "withdrawn" : "interrupted";
  bleStatus_.commandAtUtcSec = now >= 1700000000 ? static_cast<uint32_t>(now) : 0;
}

// Advances one request on an open link; `power` false is a plain read.
OpenBrewByWeightLaMarzoccoService::BleStep OpenBrewByWeightLaMarzoccoService::stepBle(
    BleOrder &order, bool power, bool allowed) {
  using Phase = BleOrder::Phase;
  if (ble_.state() == LaMarzoccoBleState::BUSY) return BleStep::PENDING;
  if (ble_.state() != LaMarzoccoBleState::READY) return BleStep::FAILED;
  const bool held = order.target != 0 ? ble_.brewTargetDeciC() == order.target : ble_.power() == order.wanted;
  if (order.phase == Phase::READING || order.phase == Phase::CONFIRMING) noteBleReading();
  if (order.phase == Phase::CONFIRMING) {
    if (held) return BleStep::DONE;
    if (millis() - order.orderedAtMs >= la_marzocco_timing::kBleConfirmMs) return BleStep::UNCONFIRMED;
  } else if (order.phase == Phase::READING) {
    if (!power) return BleStep::DONE;
    if (held && !order.force) return BleStep::ALREADY;
  }
  if (!allowed) return BleStep::CANCELED;
  bool asked;
  if (order.phase == Phase::READING) {
    order.phase = Phase::ORDERING;
    order.orderedAtMs = millis();
    asked = order.target != 0 ? ble_.orderBrewTarget(order.target)
                              : ble_.orderPower(order.wanted == LaMarzoccoPowerState::ON);
  } else {
    if (order.phase == Phase::ORDERING) {
      ++bleStay_.commands;
      bool named;  // What the machine writes is its own: never log its identity.
      {
        TaskLockGuard lock(mux_);
        named = (bleRecord_.serial[0] != '\0' && strstr(ble_.orderAnswer(), bleRecord_.serial) != nullptr) ||
            (bleRecord_.token[0] != '\0' && strstr(ble_.orderAnswer(), bleRecord_.token) != nullptr);
      }
      serialTraceCategoryf(LogLevel::INFO, DebugCategory::MACHINE_LINK, "La Marzocco Bluetooth order answered: %.80s",
                           named ? "(hidden: it names the machine)" : ble_.orderAnswer());
    }
    order.phase = order.phase == Phase::START ? Phase::READING : Phase::CONFIRMING;
    asked = order.target != 0 ? ble_.readBrewTarget() : ble_.readPower();
  }
  return asked ? BleStep::PENDING : BleStep::FAILED;
}

LaMarzoccoBleStatus OpenBrewByWeightLaMarzoccoService::bleStatus() const {
  TaskLockGuard lock(mux_);
  return bleStatus_;
}

// Publishes what the link just read as the machine's state.
void OpenBrewByWeightLaMarzoccoService::publishBleReading() {
  bleSuspended_ = false;
  LaMarzoccoObservation update;
  update.source = LaMarzoccoObservationSource::BLUETOOTH;
  update.mode = ble_.power() == LaMarzoccoPowerState::ON ? LaMarzoccoObservedMode::BREWING
                                                         : LaMarzoccoObservedMode::STANDBY;
  update.powerPresent = ble_.power() != LaMarzoccoPowerState::UNKNOWN;
  update.stamp = bleReadStamp_;
  update.receivedAtMs = millis();
  TaskLockGuard lock(mux_);
  (void)mergeReadLocked(update);
}

// What the policy needs to know. An old reading is held from when it was
// taken, unless a shot or a scale connection keeps it from being renewed, or
// did until a moment ago.
LaMarzoccoRouteFacts OpenBrewByWeightLaMarzoccoService::routeFacts(uint32_t now) {
  LaMarzoccoRouteFacts facts;
  facts.cloudPaused = !bleAllowed();
  if (facts.cloudPaused) blePausedAtMs_ = now;
  facts.wifi = staConnected_.load(std::memory_order_acquire);
  TaskLockGuard lock(mux_);
  const bool local = laMarzoccoPowerIsLocal(published_);
  facts.usable = config_.accountConfigured && bleRecord_.fallback && bleRecord_.token[0] != '\0' &&
      bleRecord_.address.known && !bleTokenRefused_ && !bleReleased_;
  facts.observing = (config_.options & LA_MARZOCCO_OBSERVE_STATE) != 0;
  facts.cloudDelivers = cloudDeliversLocked();
  facts.stateReturned = !local;
  facts.bleCurrent = (bleSuspended_ || (bleRouteLink_ && ble_.linked())) &&
      (!facts.observing || (local && (bleSuspended_ || now - blePausedAtMs_ < la_marzocco_timing::kBleConfirmMs || laMarzoccoLocalPowerFresh(published_, now))));
  facts.ordering = bleOrdering_;
  facts.commandWaiting = desiredPower_.present || desiredTemperature_.present;
  facts.commandBlocked = (desiredPower_.present && desiredPower_.cloudBlocked) ||
      (desiredTemperature_.present && desiredTemperature_.cloudBlocked);
  if (local) powerState_.hold(published_, facts.observing, now);
  return facts;
}

// Follows a disagreement between a cloud just back and Bluetooth to its end.
void OpenBrewByWeightLaMarzoccoService::serviceDisagreement(const LaMarzoccoRouteFacts &facts, uint32_t now) {
  const char *news = nullptr;
  {
    TaskLockGuard lock(mux_);
    if (!facts.cloudDelivers) observationFence_.cloudDiffers = false;
    if (!observationFence_.cloudDiffers) {
      disagreeing_ = false;
      return;
    }
    if (facts.cloudPaused || bleCycleActive()) return;  // Never settled in the middle of a shot.
    if (!disagreeing_) {
      disagreeing_ = true;
      disagreementReads_ = 0;
      disagreementAtMs_ = now;
      news = published_.powerState == LaMarzoccoPowerState::ON ? "cloud says off, Bluetooth on: keeping Bluetooth's"
                                                               : "cloud says on, Bluetooth off: keeping Bluetooth's";
    }
    const uint32_t lasted = now - disagreementAtMs_;
    if (!facts.bleCurrent || lasted >= la_marzocco_timing::kDisagreementEndMs) {
      observationFence_.endDisagreement(published_, powerState_, now);
      mirrorPowerLocked();
      news = observationFence_.refusesOff ? "state unknown, the cloud's off could not be confirmed"
                                          : "settled with the cloud's state";
    } else if (!pending_.present && disagreementReads_ < std::size(la_marzocco_timing::kDisagreementReadMs) &&
               lasted >= la_marzocco_timing::kDisagreementReadMs[disagreementReads_]) {
      ++disagreementReads_;
      pending_ = {};
      pending_.request.type = LaMarzoccoRequestType::OBSERVE_STATE;
      pending_.request.requestId = nextAutomaticRequestId_++;
      pending_.request.configGeneration = configGeneration_;
      pending_.identityGeneration = identityGeneration_;
      pending_.present = true;
    }
  }
  if (news != nullptr)
    serialTraceCategoryf(LogLevel::WARNING, DebugCategory::MACHINE, "Power conflict: %s", news);
}

// Holds the link while the policy wants it, and keeps the state read over it.
void OpenBrewByWeightLaMarzoccoService::serviceBleRoute() {
  const uint32_t now = millis();
  const LaMarzoccoRouteFacts facts = routeFacts(now);
  const LaMarzoccoRoute before = routePolicy_.route();
  const LaMarzoccoRoute route = routePolicy_.update(facts, now);
  if (route != before && (route == LaMarzoccoRoute::BLUETOOTH || before == LaMarzoccoRoute::BLUETOOTH))
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::MACHINE_LINK, "La Marzocco state route: %s -> %s",
                         laMarzoccoRouteName(before), laMarzoccoRouteName(route));
  serviceDisagreement(facts, now);
  bleUsable_ = facts.usable;
  bleCommands_ = routePolicy_.carriesCommands(facts);
  logBleStay(now);
  if (!routePolicy_.wantsLink()) {
    if (bleTestLink_) bleRouteLink_ = bleOpening_ = false;  // Temporary: that link outlives the route.
    if (bleRouteLink_ || bleOpening_) ble_.close();
    bleRouteLink_ = bleOpening_ = bleReading_ = bleOrdering_ = bleSuspended_ = false;
    if (now - bleLostAtMs_ >= la_marzocco_timing::kBleRetryMaxMs) bleFailures_ = 0;
    return;
  }
  if (bleTestStatus().running) return;  // Temporary.
  if (ble_.linked()) {
    if (!bleRouteLink_) {
      bleNextAtMs_ = now;
      ++bleLinks_;
    }
    bleRouteLink_ = true;
    bleOpening_ = false;
    bleFailures_ = 0;
    if (bleReading_ || (!orderPowerOverBle(now) && !orderTargetOverBle(now))) readBleState(facts, now);
  } else if (ble_.state() == LaMarzoccoBleState::IDLE) {
    if ((bleOpening_ || bleRouteLink_) && ble_.lastError() != LaMarzoccoBleError::NONE) noteBleLinkLost(facts, now);
    bleRouteLink_ = bleOpening_ = bleReading_ = bleOrdering_ = false;
    // An open link survives the setup network, shots included; a new one waits for it to close.
    if (!facts.cloudPaused && (bleSuspended_ || !apActive_.load(std::memory_order_acquire)) && !bleTokenRefused_ &&
        (bleFailures_ == 0 || now - bleLostAtMs_ >= bleWaitMs(facts.commandWaiting))) {
      bleOpening_ = openBle(la_marzocco_timing::kBleTurnWaitMs);
      if (bleOpening_ && facts.cloudDelivers) ++bleCloudUpAttempts_;
    }
  }
}

// A long outage must not fill the log: failures are counted, told by the hour
// and summed up when Bluetooth is no longer needed.
void OpenBrewByWeightLaMarzoccoService::logBleStay(uint32_t now) {
  const bool wanted = routePolicy_.wantsLink();
  if (wanted && !bleStay_.active) {
    bleStay_ = {};
    bleStay_.active = true;
    bleStay_.startedAtMs = bleStay_.countedAtMs = now;
  }
  if (!bleStay_.active || (wanted && now - bleStay_.countedAtMs < la_marzocco_timing::kBleLogCountMs)) return;
  if (wanted) {
    if (bleStay_.thisHour != 0)
      serialTraceCategoryf(LogLevel::WARNING, DebugCategory::MACHINE_LINK, "La Marzocco Bluetooth: %u failures in the last hour",
                           static_cast<unsigned>(bleStay_.thisHour));
    bleStay_.countedAtMs = now;
    bleStay_.told = bleStay_.thisHour = 0;
    return;
  }
  bleStay_.active = false;
  char failures[160] = "none";
  size_t used = 0;
  for (size_t error = 0; error < std::size(bleStay_.failures); ++error)
    if (bleStay_.failures[error] != 0 && used < sizeof(failures))
      used += snprintf(failures + used, sizeof(failures) - used, "%s%s=%u", used != 0 ? " " : "",
                       laMarzoccoBleErrorName(static_cast<LaMarzoccoBleError>(error)),
                       static_cast<unsigned>(bleStay_.failures[error]));
  if (used == 0 && bleStay_.reads == 0 && bleStay_.commands == 0) return;
  serialTraceCategoryf(LogLevel::INFO, DebugCategory::MACHINE_LINK,
                       "La Marzocco Bluetooth no longer needed after %lu s: reads=%lu commands=%lu failures: %s",
                       static_cast<unsigned long>((now - bleStay_.startedAtMs) / 1000),
                       static_cast<unsigned long>(bleStay_.reads), static_cast<unsigned long>(bleStay_.commands), failures);
}

// What the radio is left to the scale's search between two attempts: longer
// each time the machine does not answer, and shorter with a command waiting.
uint32_t OpenBrewByWeightLaMarzoccoService::bleWaitMs(bool commandWaiting) const {
  const uint32_t first = commandWaiting ? la_marzocco_timing::kBleCommandRetryMs : la_marzocco_timing::kBleRetryMs;
  return std::min(first << (bleFailures_ - 1U), la_marzocco_timing::kBleRetryMaxMs);
}

void OpenBrewByWeightLaMarzoccoService::noteBleLinkLost(const LaMarzoccoRouteFacts &facts, uint32_t now) {
  const LaMarzoccoBleError error = ble_.lastError();
  const auto cause = static_cast<uint8_t>(error);
  const bool told = (bleStay_.told & (1U << cause)) != 0;
  ++bleFailed_;
  if (bleStay_.failures[cause] != UINT16_MAX) ++bleStay_.failures[cause];
  ++bleStay_.thisHour;
  bleStay_.told |= static_cast<uint16_t>(1U << cause);
  bleLostAtMs_ = now;
  bleSuspended_ = false;
  {
    // With Wi-Fi the cloud gets another try before the next attempt.
    TaskLockGuard lock(mux_);
    desiredPower_.cloudBlocked = desiredTemperature_.cloudBlocked = false;
  }
  if (error == LaMarzoccoBleError::TOKEN_REFUSED) {
    bleTokenRefused_ = true;
    bleTokenRetryAtMs_ = 0;
    bleAddressProven_ = false;
    serialTraceCategoryf(LogLevel::WARNING, DebugCategory::MACHINE_LINK,
                         "La Marzocco machine refused the Bluetooth token: no Bluetooth until the cloud gives another");
    return;
  }
  // A radio the scale did not leave says nothing about the machine or its address.
  if (bleFailures_ <= kBleRelearnFailures && (error != LaMarzoccoBleError::RADIO_BUSY || bleFailures_ == 0))
    ++bleFailures_;
  if (told) return;
  serialTraceCategoryf(LogLevel::WARNING, DebugCategory::MACHINE_LINK,
                       "La Marzocco Bluetooth %s (%s, code %ld), next attempt in %lu s",
                       bleRouteLink_ ? "link lost" : "connection failed", laMarzoccoBleErrorName(error),
                       static_cast<long>(ble_.lastCode()),
                       static_cast<unsigned long>(bleWaitMs(facts.commandWaiting) / 1000));
}

// A cloud attempt that did not get through leaves its command to Bluetooth,
// unless the cloud is otherwise alive: then today's retries stand.
bool OpenBrewByWeightLaMarzoccoService::handOverToBle(const LaMarzoccoRequest &request) {
  if (!bleUsable_ || work_ == nullptr || !work_->transportFailure) return false;
  {
    TaskLockGuard lock(mux_);
    const bool observing = (config_.options & LA_MARZOCCO_OBSERVE_STATE) != 0;
    if (observing && cloudDeliversLocked()) return false;
    if (desiredPower_.present && sameCommandRequest(desiredPower_.request, request)) {
      desiredPower_.cloudBlocked = true;
      desiredPower_.retryAtMs = millis();
    } else if (desiredTemperature_.present && sameCommandRequest(desiredTemperature_.request, request)) {
      desiredTemperature_.cloudBlocked = true;
      desiredTemperature_.retryAtMs = millis();
    } else {
      return false;
    }
  }
  serialTraceCategoryf(LogLevel::INFO, DebugCategory::MACHINE_LINK,
                       "La Marzocco cloud not reached: the command goes over Bluetooth");
  return true;
}

// Carries the waiting power command over the open link: reads, writes once if
// the machine is not there yet, and reads until it is. True while it needs the link.
bool OpenBrewByWeightLaMarzoccoService::orderPowerOverBle(uint32_t now) {
  if (bleOrdering_ && bleOrder_.target != 0) return false;
  if (!bleOrdering_) {
    TaskLockGuard lock(mux_);
    if (!bleCommands_ || !bleMayOrder() || !desiredPower_.present || !tickReached(now, desiredPower_.retryAtMs))
      return false;
    bleRequest_ = desiredPower_.request;
    bleRequestGeneration_ = desiredPower_.machineConfigGeneration;
    bleReadStamp_ = observationFence_.stamp(bleIdentity_, powerState_.generation());
    bleOrder_ = {};
    bleOrder_.wanted = bleRequest_.type == LaMarzoccoRequestType::SET_STANDBY ? LaMarzoccoPowerState::OFF
                                                                                       : LaMarzoccoPowerState::ON;
    bleOrder_.force = desiredPower_.canceledInFlight;
    bleOrdering_ = true;
  }
  const bool standby = bleOrder_.wanted == LaMarzoccoPowerState::OFF;
  const char *origin = laMarzoccoRequestOriginName(bleRequest_.origin), *type = standby ? "standby" : "on";
  const bool reading = bleOrder_.phase == BleOrder::Phase::READING;
  const BleStep step = stepBle(bleOrder_, true, bleMayOrder() && powerRequestCurrent(bleRequest_, bleRequestGeneration_));
  if (reading && bleOrder_.phase == BleOrder::Phase::ORDERING) {
    {
      TaskLockGuard lock(mux_);
      powerLog_.wantedBy = laMarzoccoPowerCause(bleRequest_.origin);
      powerLog_.wanted = bleOrder_.wanted;
      powerLog_.wantedAtMs = now;
      if (desiredPower_.present)
        (sameCommandRequest(desiredPower_.request, bleRequest_) ? desiredPower_.sentOverBle
                                                                : desiredPower_.canceledInFlight) = true;
    }
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::MACHINE, "Power command: %s sent over Bluetooth (%s)", type, origin);
  }
  if (step == BleStep::PENDING) return true;
  bleOrdering_ = false;
  noteBleCommand(standby ? "off" : "on", step);
  bleNextAtMs_ = now;
  switch (step) {
    case BleStep::DONE:
    case BleStep::ALREADY: {
      publishBleReading();
      bleNextAtMs_ = now + la_marzocco_timing::kBleReadMs;
      {
        TaskLockGuard lock(mux_);
        if (desiredPower_.present && sameCommandRequest(desiredPower_.request, bleRequest_)) desiredPower_ = {};
      }
      serialTraceCategoryf(LogLevel::INFO, DebugCategory::MACHINE, "Power command: %s %s over Bluetooth (%s)", type,
                           step == BleStep::ALREADY ? "not needed" : "confirmed", origin);
      break;
    }
    case BleStep::UNCONFIRMED:
      deferPower(bleRequest_, LaMarzoccoError::UNCONFIRMED, la_marzocco_timing::kExhaustedCooldownMs, true, true);
      break;
    default:
      serialTraceCategoryf(LogLevel::INFO, DebugCategory::MACHINE, "Power command: %s over Bluetooth %s%s (%s)", type,
                           step == BleStep::CANCELED ? "withdrawn" : "interrupted",
                           bleOrder_.orderedAtMs != 0 ? " after it was sent" : "", origin);
  }
  return true;
}

// The same for a preset's coffee temperature, inside the range the machine
// itself reported. Its steam settings belong to the cloud alone.
bool OpenBrewByWeightLaMarzoccoService::orderTargetOverBle(uint32_t now) {
  bool cleaning;
  {
    TaskLockGuard lock(mux_);
    cleaning = backflush_.status().busy();
    if (!bleOrdering_) {
      if (!bleCommands_ || !bleMayOrder() || cleaning || !desiredTemperature_.present ||
          !tickReached(now, desiredTemperature_.retryAtMs)) return false;
      LaMarzoccoStatus range;
      range.targetMinDeciC = bleRecord_.targetMinDeciC;
      range.targetMaxDeciC = bleRecord_.targetMaxDeciC;
      bleRequest_ = desiredTemperature_.request;
      bleRequestGeneration_ = desiredTemperature_.machineConfigGeneration;
      bleOrder_ = {};
      bleOrder_.target = laMarzoccoSendableBrewTarget(range, bleRequest_.targetDeciC);
      bleOrdering_ = bleOrder_.target != 0;
      if (bleOrdering_) published_.temperatureState = LaMarzoccoTemperatureState::RUNNING;
    }
  }
  if (!bleOrdering_) {
    serialTraceCategoryf(LogLevel::WARNING, DebugCategory::MACHINE,
                         "La Marzocco temperature not sent: the machine has reported no brew range");
    deferTemperature(bleRequest_, LaMarzoccoError::REJECTED, la_marzocco_timing::kExhaustedCooldownMs, true, true);
    return false;
  }
  const BleStep step = stepBle(bleOrder_, true, bleMayOrder() && !cleaning &&
                                                    temperatureRequestCurrent(bleRequest_, bleRequestGeneration_));
  if (step == BleStep::PENDING) return true;
  bleOrdering_ = false;
  noteBleCommand("temperature", step);
  if (step == BleStep::UNCONFIRMED) {
    deferTemperature(bleRequest_, LaMarzoccoError::UNCONFIRMED, la_marzocco_timing::kExhaustedCooldownMs, true, true);
  } else if (step == BleStep::DONE || step == BleStep::ALREADY) {
    {
      TaskLockGuard lock(mux_);
      if (!desiredTemperature_.present || !sameCommandRequest(desiredTemperature_.request, bleRequest_)) return true;
      desiredTemperature_ = {};
      published_.targetDeciC = published_.appliedTargetDeciC = bleOrder_.target;
      published_.targetValid = true;
      published_.temperatureState = LaMarzoccoTemperatureState::CONFIRMED;
      published_.temperatureError = LaMarzoccoError::NONE;
      published_.temperatureCommandAccepted = step == BleStep::DONE;
      published_.temperatureRetryable = false;
    }
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::MACHINE,
                         "La Marzocco preset=%u temperature %u.%u %s over Bluetooth; steam is set only through the cloud",
                         static_cast<unsigned>(bleRequest_.presetId), static_cast<unsigned>(bleOrder_.target / 10U),
                         static_cast<unsigned>(bleOrder_.target % 10U),
                         step == BleStep::DONE ? "confirmed" : "already set");
  }
  return true;
}

void OpenBrewByWeightLaMarzoccoService::readBleState(const LaMarzoccoRouteFacts &facts, uint32_t now) {
  if (!bleReading_) {
    // The state is the cloud's again: the link only waits for it to be steady.
    if (facts.cloudDelivers && facts.stateReturned) return;
    if (!facts.observing || facts.cloudPaused || !tickReached(now, bleNextAtMs_)) return;
    bleRead_ = {};
    bleReading_ = true;
    TaskLockGuard lock(mux_);
    bleReadStamp_ = observationFence_.stamp(bleIdentity_, powerState_.generation());
  }
  const BleStep step = stepBle(bleRead_, false, !facts.cloudPaused);
  if (step == BleStep::PENDING) return;
  bleReading_ = false;
  bleNextAtMs_ = now + la_marzocco_timing::kBleReadMs;
  if (step != BleStep::DONE) return;
  ++bleStay_.reads;
  publishBleReading();
}

void OpenBrewByWeightLaMarzoccoService::serviceBluetooth() {
  bleScaleCycle_.store(bleScaleCycleActive(), std::memory_order_release);
  if (bleScaleCycle_.load(std::memory_order_acquire)) {  // The route's link opens again after it.
    bleSuspended_ = bleSuspended_ || (bleRouteLink_ && ble_.linked());
    ble_.close();
  }
  bool otherMachine;
  {
    TaskLockGuard lock(mux_);
    otherMachine = bleIdentity_ != identityGeneration_;
  }
  if (otherMachine) bleTokenRefused_ = false;
  // Other maintenance only keeps new operations from starting.
  if (otherMachine || firmwareUpdating()) {
    bleSuspended_ = false;
    ble_.close();
  }
  if (bleReleaseRequested_.exchange(false, std::memory_order_acq_rel)) releaseBle();
  ble_.service();  // After whatever closes it, so nothing more is asked.
  if (bleReleased_ && millis() - bleReleasedAtMs_ >= la_marzocco_timing::kBleReleaseMs) bleReleased_ = false;
  serviceBleTest();  // Temporary.
  serviceBleRoute();
  learnBleAddress();
  {
    // The machine's own brew range is kept, so a preset can be applied without the cloud.
    TaskLockGuard lock(mux_);
    if (published_.targetMinDeciC != 0 && bleRecord_.serial[0] != '\0' &&
        (bleRecord_.targetMinDeciC != published_.targetMinDeciC ||
         bleRecord_.targetMaxDeciC != published_.targetMaxDeciC)) {
      bleRecord_.targetMinDeciC = published_.targetMinDeciC;
      bleRecord_.targetMaxDeciC = published_.targetMaxDeciC;
      bleRecordDirty_ = true;
    }
    bleStatus_.route = bleReleased_ && routePolicy_.route() != LaMarzoccoRoute::CLOUD
        ? "released" : laMarzoccoRouteName(routePolicy_.route());
    bleStatus_.state = ble_.state();
    bleStatus_.error = ble_.lastError();
    bleStatus_.code = ble_.lastCode();
    bleStatus_.tokenPresent = bleRecord_.token[0] != '\0' && !bleTokenRefused_;  // One being asked for again is not.
    bleStatus_.addressKnown = bleRecord_.address.known;
    bleStatus_.links = bleLinks_;
    bleStatus_.failures = bleFailed_;
    bleStatus_.cloudUpAttempts = bleCloudUpAttempts_;
    bleStatus_.scaleWaits = ble_.searchWaits();
  }
  if (bleTokenDue()) requestBleToken();  // After the status, which shows it is being asked for.
  saveBleRecord();
}
