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
    adoptBleMachineLocked(config_);
  }
  record.forgetMachine();
  if (loaded == SettingsBlobLoad::INVALID)
    serialTraceCategoryf(LogLevel::WARNING, DebugCategory::NETWORK,
                         "La Marzocco Bluetooth record unreadable; it is requested again");
}

// Writes a changed record, only while nothing needs the machine or the scale.
void OpenBrewByWeightLaMarzoccoService::saveBleRecord() {
  LaMarzoccoError gate;
  if (!mayActNow(gate) || shotActive_.load() || outboundShotActive.load() || scaleConnecting_.load())
    return;
  LaMarzoccoBleRecord record;
  {
    TaskLockGuard lock(mux_);
    if (!bleRecordDirty_ || !tickReached(millis(), bleRecordRetryAtMs_)) return;
    record = bleRecord_;
    bleRecordDirty_ = false;
  }
  const bool saved = saveLaMarzoccoBle(record);
  record.forgetMachine();
  if (saved) return;
  {
    TaskLockGuard lock(mux_);
    bleRecordDirty_ = true;
    bleRecordRetryAtMs_ = millis() + la_marzocco_timing::kExhaustedCooldownMs;
  }
  serialTraceCategoryf(LogLevel::WARNING, DebugCategory::NETWORK,
                       "La Marzocco Bluetooth record not saved; trying again in a minute");
}

// Whether the cloud, reached directly or through the companion, is keeping the
// machine's state current. Without Show power state nothing is read: a usable
// network stands for it.
bool OpenBrewByWeightLaMarzoccoService::cloudDeliversLocked() const {
  if (!config_.accountConfigured) return false;
  if ((config_.options & LA_MARZOCCO_OBSERVE_STATE) == 0) {
    LaMarzoccoError gate;
    return cloudReachable(gate);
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
    serialTraceCategoryf(LogLevel::WARNING, DebugCategory::NETWORK,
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
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::NETWORK, "La Marzocco Bluetooth token received");
}

// Learns the machine's address from what the scale's search hears anyway.
void OpenBrewByWeightLaMarzoccoService::learnBleAddress() {
  char serial[sizeof(bleRecord_.serial)];
  bool wanted;
  {
    TaskLockGuard lock(mux_);
    wanted = bleRecord_.fallback && bleRecord_.serial[0] != '\0' &&
        (!bleRecord_.address.known || bleFailures_ >= kBleRelearnFailures);
    memcpy(serial, bleRecord_.serial, sizeof(serial));
  }
  if (!wanted) {
    ble_.stopLearning();
    return;
  }
  ble_.learnAddress(serial);
  LaMarzoccoBleAddress address;
  if (!ble_.takeAddress(address)) return;
  bleFailures_ = 0;  // It is there: if this was its address, the next three attempts use it too.
  {
    TaskLockGuard lock(mux_);
    if (strcmp(bleRecord_.serial, serial) != 0) return;
    if (memcmp(&bleRecord_.address, &address, sizeof(address)) == 0) return;
    bleRecord_.address = address;
    bleRecordDirty_ = true;
  }
  serialTraceCategoryf(LogLevel::INFO, DebugCategory::NETWORK, "La Marzocco Bluetooth address learned");
}

bool firmwareUpdating() {
  const uint32_t at = outboundFirmwareUpdateAtMs.load(std::memory_order_acquire);
  return at != 0 && millis() - at < la_marzocco_timing::kFirmwareUpdateQuietMs;
}

// What nothing over Bluetooth may overlap, whoever asks: a shot or rinse with
// or without a scale, a scale connecting, maintenance and a firmware update.
bool OpenBrewByWeightLaMarzoccoService::bleAllowed() const {
  LaMarzoccoError gate;
  return mayActNow(gate) && !firmwareUpdating() && !shotActive_.load(std::memory_order_acquire) &&
      !outboundShotActive.load(std::memory_order_acquire) && !scaleConnecting_.load(std::memory_order_acquire);
}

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
}

void OpenBrewByWeightLaMarzoccoService::noteBleReading() {
  const time_t now = time(nullptr);
  TaskLockGuard lock(mux_);
  bleStatus_.readAtUtcSec = now >= 1700000000 ? static_cast<uint32_t>(now) : 0;
}

// Advances one request on an open link; `power` false is a plain read.
OpenBrewByWeightLaMarzoccoService::BleStep OpenBrewByWeightLaMarzoccoService::stepBle(
    BleOrder &order, bool power, bool allowed) {
  using Phase = BleOrder::Phase;
  if (ble_.state() == LaMarzoccoBleState::BUSY) return BleStep::PENDING;
  if (ble_.state() != LaMarzoccoBleState::READY) return BleStep::FAILED;
  if (order.phase == Phase::READING || order.phase == Phase::CONFIRMING) noteBleReading();
  if (order.phase == Phase::CONFIRMING) {
    if (ble_.power() == order.wanted) return BleStep::DONE;
    if (millis() - order.orderedAtMs >= la_marzocco_timing::kBleConfirmMs) return BleStep::UNCONFIRMED;
  } else if (order.phase == Phase::READING) {
    if (!power) return BleStep::DONE;
    if (ble_.power() == order.wanted) return BleStep::ALREADY;
  }
  if (!allowed) return BleStep::CANCELED;
  bool asked;
  if (order.phase == Phase::READING) {
    order.phase = Phase::ORDERING;
    order.orderedAtMs = millis();
    asked = ble_.orderPower(order.wanted == LaMarzoccoPowerState::ON);
  } else {
    if (order.phase == Phase::ORDERING)
      serialTraceCategoryf(LogLevel::INFO, DebugCategory::NETWORK, "La Marzocco Bluetooth order answered: %.80s",
                           ble_.orderAnswer());
    order.phase = order.phase == Phase::START ? Phase::READING : Phase::CONFIRMING;
    asked = ble_.readPower();
  }
  return asked ? BleStep::PENDING : BleStep::FAILED;
}

LaMarzoccoBleStatus OpenBrewByWeightLaMarzoccoService::bleStatus() const {
  TaskLockGuard lock(mux_);
  return bleStatus_;
}

// Publishes what the link just read as the machine's state.
void OpenBrewByWeightLaMarzoccoService::publishBleReading() {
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
// taken, unless only a shot or a scale connection keeps it from being renewed.
LaMarzoccoRouteFacts OpenBrewByWeightLaMarzoccoService::routeFacts(uint32_t now) {
  LaMarzoccoRouteFacts facts;
  facts.cloudPaused = !bleAllowed();
  facts.wifi = staConnected_.load(std::memory_order_acquire);
  TaskLockGuard lock(mux_);
  const bool local = laMarzoccoPowerIsLocal(published_);
  facts.usable = config_.accountConfigured && bleRecord_.fallback && bleRecord_.token[0] != '\0' &&
      bleRecord_.address.known && !bleTokenRefused_ && !bleReleased_;
  facts.observing = (config_.options & LA_MARZOCCO_OBSERVE_STATE) != 0;
  facts.cloudDelivers = cloudDeliversLocked();
  facts.stateReturned = !local;
  facts.bleCurrent = bleRouteLink_ && ble_.linked() &&
      (!facts.observing || (local && (facts.cloudPaused || laMarzoccoLocalPowerFresh(published_, now))));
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
    if (facts.cloudPaused) return;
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
      news = observationFence_.refusesOff ? "unknown: the cloud's off could not be confirmed" : "taken from the cloud";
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
    serialTraceCategoryf(LogLevel::WARNING, DebugCategory::NETWORK, "La Marzocco power state: %s", news);
}

// Holds the link while the policy wants it, and keeps the state read over it.
void OpenBrewByWeightLaMarzoccoService::serviceBleRoute() {
  const uint32_t now = millis();
  const LaMarzoccoRouteFacts facts = routeFacts(now);
  const LaMarzoccoRoute before = routePolicy_.route();
  const LaMarzoccoRoute route = routePolicy_.update(facts, now);
  if (route != before && (route == LaMarzoccoRoute::BLUETOOTH || before == LaMarzoccoRoute::BLUETOOTH))
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::NETWORK, "La Marzocco state route: %s -> %s",
                         laMarzoccoRouteName(before), laMarzoccoRouteName(route));
  serviceDisagreement(facts, now);
  if (!routePolicy_.wantsLink()) {
    // A link a test button opened outlives the route.
    if ((bleRouteLink_ || bleOpening_) && !bleTestLink_) ble_.close();
    bleRouteLink_ = bleOpening_ = bleReading_ = false;
    bleFailures_ = 0;
    bleNextAtMs_ = now;
    return;
  }
  if (bleTestStatus().running) return;  // Temporary.
  if (ble_.linked()) {
    if (!bleRouteLink_) bleNextAtMs_ = now;
    bleRouteLink_ = true;
    bleOpening_ = false;
    bleFailures_ = 0;
    readBleState(facts, now);
  } else if (ble_.state() == LaMarzoccoBleState::IDLE) {
    if (bleOpening_ || bleRouteLink_) noteBleLinkLost(now);
    bleRouteLink_ = bleOpening_ = bleReading_ = false;
    // An open link survives the setup network; a new one waits for it to close.
    if (!facts.cloudPaused && !apActive_.load(std::memory_order_acquire) && !bleTokenRefused_ &&
        tickReached(now, bleNextAtMs_))
      bleOpening_ = openBle(la_marzocco_timing::kBleTurnWaitMs);
  }
}

// Leaves the radio to the scale's search before the next attempt, longer each
// time the machine does not answer.
void OpenBrewByWeightLaMarzoccoService::noteBleLinkLost(uint32_t now) {
  const LaMarzoccoBleError error = ble_.lastError();
  const uint32_t waitMs = std::min(la_marzocco_timing::kBleRetryMs << bleFailures_, la_marzocco_timing::kBleRetryMaxMs);
  bleNextAtMs_ = now + waitMs;
  if (error == LaMarzoccoBleError::RADIO_BUSY) return;
  if (error == LaMarzoccoBleError::TOKEN_REFUSED) {
    bleTokenRefused_ = true;
    bleTokenRetryAtMs_ = 0;
    serialTraceCategoryf(LogLevel::WARNING, DebugCategory::NETWORK,
                         "La Marzocco machine refused the Bluetooth token: no Bluetooth until the cloud gives another");
    return;
  }
  // Once the waits are the longest, every attempt would log the same.
  if (bleFailures_ >= kBleRelearnFailures) return;
  ++bleFailures_;
  serialTraceCategoryf(LogLevel::WARNING, DebugCategory::NETWORK,
                       "La Marzocco Bluetooth %s (%s), next attempt in %lu s",
                       bleRouteLink_ ? "link lost" : "connection failed", laMarzoccoBleErrorName(error),
                       static_cast<unsigned long>(waitMs / 1000));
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
  if (step == BleStep::DONE) publishBleReading();
}

void OpenBrewByWeightLaMarzoccoService::serviceBluetooth() {
  ble_.service();
  bool otherMachine;
  {
    TaskLockGuard lock(mux_);
    otherMachine = bleIdentity_ != identityGeneration_;
  }
  if (otherMachine) bleTokenRefused_ = false;
  // Other maintenance only keeps new operations from starting.
  if (otherMachine || firmwareUpdating()) ble_.close();
  if (bleReleased_ && millis() - bleReleasedAtMs_ >= la_marzocco_timing::kBleReleaseMs) bleReleased_ = false;
  serviceBleTest();  // Temporary.
  serviceBleRoute();
  learnBleAddress();
  if (bleTokenDue()) requestBleToken();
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
    bleStatus_.state = ble_.state();
    bleStatus_.error = ble_.lastError();
    bleStatus_.code = ble_.lastCode();
    bleStatus_.tokenPresent = bleRecord_.token[0] != '\0';
    bleStatus_.addressKnown = bleRecord_.address.known;
  }
  saveBleRecord();
}
