// Included inside the facade's namespace after the companion route.
// Bluetooth route: reaches the selected machine while its cloud is down. The
// cloud task alone runs it; mux_ is never held during a radio or flash call.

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

void OpenBrewByWeightLaMarzoccoService::serviceBluetooth() {
  saveBleRecord();
}
