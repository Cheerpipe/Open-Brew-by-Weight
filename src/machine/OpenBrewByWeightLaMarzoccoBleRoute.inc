// Included inside the facade's namespace after the companion route.
// Bluetooth route: reaches the selected machine while its cloud is down. The
// cloud task alone runs it; mux_ is never held during a radio or flash call.

namespace {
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
  return staConnected_.load() && !apActive_.load() && published_.error == LaMarzoccoError::NONE &&
      published_.sampleAtMs != 0 && !laMarzoccoPowerIsLocal(published_) &&
      millis() - published_.sampleAtMs < 2 * la_marzocco_timing::kStatePollMs;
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
      bleRecord_.fallback && bleRecord_.serial[0] != '\0' && bleRecord_.token[0] == '\0' &&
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
    if (token[0] != '\0' && strcmp(bleRecord_.serial, serial) == 0 &&
        strcmp(bleRecord_.token, token) != 0) {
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
    wanted = bleRecord_.fallback && bleRecord_.serial[0] != '\0' && !bleRecord_.address.known;
    memcpy(serial, bleRecord_.serial, sizeof(serial));
  }
  if (!wanted) {
    ble_.stopLearning();
    return;
  }
  ble_.learnAddress(serial);
  LaMarzoccoBleAddress address;
  if (!ble_.takeAddress(address)) return;
  {
    TaskLockGuard lock(mux_);
    if (strcmp(bleRecord_.serial, serial) != 0) return;
    bleRecord_.address = address;
    bleRecordDirty_ = true;
  }
  serialTraceCategoryf(LogLevel::INFO, DebugCategory::NETWORK, "La Marzocco Bluetooth address learned");
}

// What nothing over Bluetooth may overlap, whoever asks: a shot or rinse with
// or without a scale, a scale connecting, and maintenance.
bool OpenBrewByWeightLaMarzoccoService::bleAllowed() const {
  LaMarzoccoError gate;
  return mayActNow(gate) && !shotActive_.load(std::memory_order_acquire) &&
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

void OpenBrewByWeightLaMarzoccoService::serviceBluetooth() {
  ble_.service();
  bool otherMachine;
  {
    TaskLockGuard lock(mux_);
    otherMachine = bleIdentity_ != identityGeneration_;
  }
  if (otherMachine || outboundMaintenance.load()) ble_.close();
  if (bleReleased_ && millis() - bleReleasedAtMs_ >= la_marzocco_timing::kBleReleaseMs) bleReleased_ = false;
  serviceBleTest();  // Temporary.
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
