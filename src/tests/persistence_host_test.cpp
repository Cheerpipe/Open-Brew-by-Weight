#define OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST
#include "../OpenBrewByWeightPersistence.h"
#include "../OpenBrewByWeightValidationFailure.h"
#include "../OpenBrewByWeightBleScanPersistence.h"
#include "../OpenBrewByWeightWebAccessStore.h"
#include "../OpenBrewByWeightDurableStores.h"
#include "../OpenBrewByWeightFirmwareMode.h"
#include "../OpenBrewByWeightRecovery.h"
#include "../OpenBrewByWeightRecoveryGesture.h"
#include "../OpenBrewByWeightShotLog.h"
#include "../OpenBrewByWeightShotCurve.h"
#include "../OpenBrewByWeightShotTracePool.h"
#include "shot_curve_test_helpers.h"
#include "../OpenBrewByWeightHistory.h"
#include "../OpenBrewByWeightActivationStores.h"
#include "../OpenBrewByWeightLastShot.h"
#include "../machine/OpenBrewByWeightLaMarzoccoSettings.h"
#include <OpenBrewByWeightErrorReasonTexts.h>
#include <cJSON.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

using namespace openbrewbyweight;

namespace {

int failures = 0;
int testsRun = 0;

#define CHECK(expression)                                                     \
  do {                                                                        \
    if (!(expression)) {                                                      \
      std::cerr << __FILE__ << ':' << __LINE__ << " CHECK failed: "          \
                << #expression << '\n';                                       \
      ++failures;                                                             \
    }                                                                         \
  } while (false)

void resetHostPersistence() {
  persistence_host::reset();
  resetNvsDiagnosticsForHostTest();
  resetDurableStorageRevision();
  ShotLog::resetHostStorage();
  HistoryLog::resetHostStorage();
  g_hostFlashIoMutexAvailable = true;
  // Reused flash scratch must never supply defaults or stale record fields.
  memset(flashIoScratchBytes(), 0xA5, FLASH_IO_SCRATCH_BYTES);
}

// Encoded schema-2 blob of `settings` at its storage revision.
std::vector<uint8_t> settingsBlob(const PersistedSettings &settings) {
  std::vector<uint8_t> blob(PERSISTED_SETTINGS_NVS_BUDGET);
  blob.resize(encodePersistedSettings(settings, settings.storageRevision, blob.data(),
                                      blob.size()));
  return blob;
}

// Recomputes the CRC after a test edits a blob in place.
void resealSettingsBlob(std::vector<uint8_t> &blob) {
  const uint32_t crc = crc32(blob.data(), blob.size() - 4U);
  memcpy(blob.data() + blob.size() - 4U, &crc, 4);
}

void putSettingsBlob(const char *slot, const std::vector<uint8_t> &blob) {
  persistence_host::putRaw(SETTINGS_NAMESPACE, slot, blob.data(), blob.size());
}

void p01_defaults_are_valid() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  CHECK(settings.staIpMode == static_cast<uint8_t>(StaIpMode::DHCP));
  CHECK(settings.staConfigState ==
        static_cast<uint8_t>(StaConfigState::CONFIRMED));
  CHECK(!settings.lkgValid);
  CHECK(settings.staWifiSleep);
  CHECK(!settings.runtime.showDiagnosticPage);
  CHECK(!settings.runtime.machinePowerControlEnabled);  // Factory reset: off.
  CHECK(settings.runtime.cleaningReminderEnabled);
  CHECK(settings.runtime.ntpSyncEnabled);
  CHECK(settings.runtime.scheduledRestartEnabled == 0);
  CHECK(settings.runtime.scheduledRestartMinuteOfDay == 720);
  CHECK(settings.runtime.timezoneAutomatic == 1);
  CHECK(settings.runtime.autoTareOutsideBrew);
  CHECK(idleAccessoryRetareEnabled(settings.runtime.noScaleBbwMode));
  CHECK(settings.runtime.idlePowerSavingEnabled);
  CHECK(settings.runtime.performanceBoostEnabled == 1);
  CHECK(!settings.webhook.deferDuringShot);
  CHECK(settings.runtime.fastSideEnabled);
  CHECK(settings.runtime.fastMarginDg == DEFAULT_FAST_MARGIN_DG);
  CHECK(settings.runtime.fastBeforeMs == DEFAULT_FAST_BEFORE_MS);
  CHECK(settings.runtime.slowSideEnabled);
  CHECK(settings.runtime.slowMarginDg == DEFAULT_SLOW_MARGIN_DG);
  CHECK(settings.runtime.slowAfterMs == DEFAULT_SLOW_AFTER_MS);
  CHECK(settings.runtime.scaleLossEnabled);
  CHECK(settings.runtime.scaleLossFixedMs == 0);
  CHECK(std::fabs(settings.runtime.weightOffsetBaselineG -
                  DEFAULT_WEIGHT_OFFSET_G) < 0.001f);
  CHECK(validPersistedSettings(settings));
  CHECK(passwordIsFactoryDefault(settings));
  CHECK(passwordIsFactoryDefault(settings));
  CHECK(settings.preferredScaleMac[0] == '\0');
  CHECK(settings.preferredScaleName[0] == '\0');
  CHECK(settings.runtime.scaleMacCacheMode ==
        static_cast<uint8_t>(ScaleMacCacheMode::PREFER));
  CHECK(settings.runtime.paddleMode ==
        static_cast<uint8_t>(PaddleMode::NATURAL));
  CHECK(runtimeStopPulseMs(settings.runtime) == COMPILED_STOP_PULSE_MS);
  CHECK(runtimeMaxSinglePressMs(settings.runtime) ==
        COMPILED_MAX_SINGLE_PRESS_MS);
  CHECK(settings.runtime.momentaryStartOnPress);
  CHECK(settings.runtime.reedConfirmTimeoutHundredMs == 0);
  CHECK(runtimeReedConfirmTimeoutMs(settings.runtime) ==
        COMPILED_REED_CONFIRM_TIMEOUT_MS);
  CHECK(settings.runtime.alertOutputChannel ==
        static_cast<uint8_t>(DEFAULT_ALERT_OUTPUT_CHANNEL));
  CHECK(!settings.runtime.soundAlertsMuted);
  CHECK(DEFAULT_ALERT_OUTPUT_CHANNEL ==
        (BUZZER_SUPPORT_ENABLED ? AlertOutputChannel::BUZZER_ONLY
                                : AlertOutputChannel::SCALE_ONLY));
  CHECK(settings.runtime.bookooVolume == DEFAULT_BOOKOO_CONNECT_BEEP_LEVEL);
  CHECK(!settings.runtime.bookooKeepAwakeWhileMachineOn);
  CHECK(settings.runtime.manageScaleMode);
  CHECK(settings.runtime.buzzerExtendedPulseRate ==
        static_cast<uint8_t>(DEFAULT_EXTENDED_PULSE_RATE));
  CHECK(settings.runtime.buzzerSlowExtendedPulseRate ==
        static_cast<uint8_t>(DEFAULT_EXTENDED_PULSE_RATE));
  CHECK(noScaleBbwModeValue(settings.runtime.noScaleBbwMode) ==
        static_cast<uint8_t>(NoScaleBbwMode::OFF));
  CHECK(noScaleAllowRinseWhileArmed(settings.runtime.noScaleBbwMode));
  CHECK(settings.runtime.cupProtectionEnabled);
  CHECK(settings.runtime.stopIfCupRemoved);
  CHECK(!settings.runtime.requireCupToStart);
  CHECK(settings.runtime.avoidAccidentalTouchEnabled);
  CHECK(std::fabs(settings.runtime.cupRemovedWeightG -
                  DEFAULT_CUP_REMOVED_WEIGHT_G) < 0.001f);
  CHECK(settings.runtime.lastShotCooldownMs == DEFAULT_LAST_SHOT_COOLDOWN_MS);
  CHECK(settings.runtime.dripDelayMs == DEFAULT_DRIP_DELAY_MS);
  CHECK(settings.runtime.postTareBaselineGraceMs ==
        DEFAULT_POST_TARE_BASELINE_GRACE_MS);
  CHECK(serialLogLevelFromRuntime(settings.runtime) == LogLevel::NONE);
  CHECK(settings.runtime.ringRetainLogLevel ==
        static_cast<uint8_t>(LogLevel::INFO));
  CHECK(settings.runtime.buzzerScaleConnectedBeep);
  CHECK(settings.runtime.buzzerScaleConnectedStockTone);
  CHECK(settings.runtime.buzzerScaleLostStockTone);
  CHECK(settings.runtime.scaleConnectedLed);
  CHECK(validPreferredScaleMac(settings.preferredScaleMac));
  CHECK(validPreferredScaleName(settings.preferredScaleName));
  CHECK(validPreferredScaleName("Pearl-S"));
  CHECK(!validPreferredScaleName("bad\"name"));
  CHECK(validPreferredScaleMac("AA:BB:CC:DD:EE:FF"));
  CHECK(validPreferredScaleMac("aa:bb:cc:dd:ee:ff"));
  CHECK(!validPreferredScaleMac("AA:BB:CC:DD:EE"));
  CHECK(!validPreferredScaleMac("GG:BB:CC:DD:EE:FF"));
}



void p02_newest_valid_slot_is_loaded() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  CHECK(savePersistedSettings(settings));
  const uint32_t firstRevision = settings.storageRevision;
  settings.runtime.goalWeightDg = 470;
  settings.runtime.noScaleBbwMode &= ~IDLE_ACCESSORY_RETARE;
  settings.runtime.soundAlertsMuted = true;
  settings.runtime.cupProtectionEnabled = false;
  settings.runtime.stopIfCupRemoved = false;
  settings.runtime.requireCupToStart = true;
  settings.runtime.avoidAccidentalTouchEnabled = false;
  settings.runtime.cupRemovedWeightG = -6.0f;
  settings.presets.presets[0].bbwEwmaOffsetG = 4.5f;
  settings.presets.presets[0].bbwEwmaAlpha = 50;
  settings.presets.presets[0].bbwAlphaLearned = 1;
  CHECK(savePersistedSettings(settings));
  CHECK(settings.storageRevision == firstRevision + 1);

  PersistedSettings loaded;
  CHECK(loadPersistedSettings(loaded));
  CHECK(loaded.runtime.goalWeightDg == 470);
  CHECK(!idleAccessoryRetareEnabled(loaded.runtime.noScaleBbwMode));
  CHECK(loaded.runtime.soundAlertsMuted);
  CHECK(!loaded.runtime.cupProtectionEnabled);
  CHECK(!loaded.runtime.stopIfCupRemoved);
  CHECK(loaded.runtime.requireCupToStart);
  CHECK(!loaded.runtime.avoidAccidentalTouchEnabled);
  CHECK(std::fabs(loaded.runtime.cupRemovedWeightG - (-6.0f)) < 0.001f);
  CHECK(std::fabs(loaded.presets.presets[0].bbwEwmaOffsetG - 4.5f) < 0.001f);
  CHECK(loaded.presets.presets[0].bbwEwmaAlpha == 50);
  CHECK(loaded.presets.presets[0].bbwAlphaLearned == 1);
}

void p02b_save_uses_ram_revision_when_slots_unreadable() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  CHECK(savePersistedSettings(settings));
  CHECK(settings.storageRevision != 0);
  persistence_host::records.clear();
  settings.runtime.goalWeightDg = 410;
  CHECK(savePersistedSettings(settings));
  PersistedSettings loaded;
  CHECK(loadPersistedSettings(loaded));
  CHECK(loaded.runtime.goalWeightDg == 410);
  CHECK(loaded.storageRevision == settings.storageRevision);
  const uint32_t revision = settings.storageRevision;
  persistence_host::corruptNextWrite = true;
  CHECK(!savePersistedSettings(settings));
  CHECK(settings.storageRevision == revision);
  CHECK(loadPersistedSettings(loaded));
  CHECK(loaded.storageRevision == revision);
}

void p02c_overlay_live_runtime_is_saved_not_stale_blob() {
  resetHostPersistence();
  PersistedSettings stale;
  CHECK(initializeDefaultSettings(stale));
  stale.runtime.goalWeightDg = 360;
  CHECK(savePersistedSettings(stale));

  RuntimeConfig live = stale.runtime;
  live.goalWeightDg = 440;
  ShotPresetBank livePresets = stale.presets;
  overlayLivePersistedSettings(stale, live, livePresets);
  CHECK(stale.runtime.goalWeightDg == 440);
  CHECK(savePersistedSettings(stale));

  PersistedSettings loaded;
  CHECK(loadPersistedSettings(loaded));
  CHECK(loaded.runtime.goalWeightDg == 440);
  CHECK(loaded.storageRevision == stale.storageRevision);
}

void p02d_single_scratch_handles_wrap_and_external_destination() {
  resetHostPersistence();
  PersistedSettings beforeWrap;
  CHECK(initializeDefaultSettings(beforeWrap));
  beforeWrap.storageRevision = UINT32_MAX;
  beforeWrap.runtime.goalWeightDg = 400;
  finalizePersistedSettings(beforeWrap);
  PersistedSettings afterWrap = beforeWrap;
  afterWrap.storageRevision = 1;
  afterWrap.runtime.goalWeightDg = 480;
  finalizePersistedSettings(afterWrap);
  putSettingsBlob(SETTINGS_SLOT_A, settingsBlob(beforeWrap));
  putSettingsBlob(SETTINGS_SLOT_B, settingsBlob(afterWrap));

  auto *loaded = static_cast<PersistedSettings *>(
      allocExternal(sizeof(PersistedSettings)));
  CHECK(loaded != nullptr);
  CHECK(loadPersistedSettings(*loaded));
  CHECK(loaded->storageRevision == 1);
  CHECK(loaded->runtime.goalWeightDg == 480);
  heapCapsFree(loaded);
}

void p03_corrupt_newest_slot_falls_back() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  settings.runtime.goalWeightDg = 400;
  CHECK(savePersistedSettings(settings));
  settings.runtime.goalWeightDg = 480;
  CHECK(savePersistedSettings(settings));
  CHECK(persistence_host::corrupt(SETTINGS_NAMESPACE, SETTINGS_SLOT_B,
                                  SETTINGS_BLOB_HEADER_BYTES + 4U));

  PersistedSettings loaded;
  CHECK(loadPersistedSettings(loaded));
  CHECK(loaded.runtime.goalWeightDg == 400);
}

void p04_crc_and_semantic_validation_reject_corruption() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  CHECK(validPersistedSettings(settings));
  std::vector<uint8_t> blob = settingsBlob(settings);
  uint32_t revision = 0;
  CHECK(settingsBlobIntact(blob.data(), blob.size(), revision));
  blob[blob.size() / 2U] ^= 1U;
  CHECK(!settingsBlobIntact(blob.data(), blob.size(), revision));
  settings.runtime.goalWeightDg = 0;
  CHECK(!validPersistedSettings(settings));
}

void p05_password_change_updates_hash() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  CHECK(!setDevicePassword(settings, DEFAULT_DEVICE_PASSWORD));
  CHECK(setDevicePassword(settings, "NuevaClaveSegura"));
  finalizePersistedSettings(settings);
  CHECK(validPersistedSettings(settings));
  CHECK(strcmp(settings.devicePassword, "NuevaClaveSegura") == 0);
  CHECK(!passwordIsFactoryDefault(settings));
}

void p18_shot_log_keeps_history_when_inactive_slot_write_fails() {
  resetHostPersistence();
  ShotLog log;
  CHECK(log.load());
  ShotLogRecord record = {};
  record.durationDs = 250;
  record.goalWeightDg = 360;
  record.actualWeightCg = 3600;
  CHECK(log.append(record));
  CHECK(log.count() == 1);

  ShotLog::setHostSaveSucceeds(false);
  ShotLogRecord second = {};
  second.durationDs = 260;
  second.goalWeightDg = 360;
  CHECK(!log.append(second));
  ShotLog::setHostSaveSucceeds(true);
  CHECK(log.count() == 1);

  ShotLog reloaded;
  CHECK(reloaded.load());
  CHECK(reloaded.count() == 1);
  ShotLogRecord out[1] = {};
  CHECK(reloaded.copyNewestFirst(out, 1) == 1);
  CHECK(out[0].durationDs == 250);
}

void p19_shot_log_weight_sentinel_allows_int16_max() {
  CHECK(shotLogWeightToCentigrams(327.67f) == INT16_MAX);
  CHECK(shotLogWeightIsMissing(SHOT_LOG_WEIGHT_MISSING));
  CHECK(!shotLogWeightIsMissing(INT16_MAX));
  CHECK(!shotLogWeightIsMissing(3600));
  CHECK(shotLogWeightToCentigrams(400.0f) == SHOT_LOG_WEIGHT_MISSING);
}

void p29_last_shot_persists_and_clears() {
  resetHostPersistence();
  LastShotStore store;
  CHECK(store.load());
  CHECK(!store.get().valid);
  CHECK(!publishableLastShot(store.getGood()));

  PersistedLastShot shot = {};
  shot.valid = true;
  shot.cycleId = 42;
  shot.durationMs = 28500;
  shot.goalWeightDg = 360;
  shot.weightValid = true;
  shot.currentWeightG = 36.2f;
  shot.shotType = static_cast<uint8_t>(LastShotType::AUTO);
  shot.noScaleShotGuardEnabled = true;
  shot.noScaleShotGuardArmed = true;
  shot.rating = 4;
  shot.shotLogId = 9;
  shot.endedAtUptimeMs = 123456;
  shot.presetId = 2;
  shot.averageFlowGps = 1.57f;
  shot.averageFlowValid = true;
  strcpy(shot.presetName, "Double");
  strcpy(shot.scaleProtocol, "acaia");
  CHECK(store.persist(shot));
  CHECK(persistence_host::records.count("lastshot/record") == 1);

  LastShotStore reloaded;
  CHECK(reloaded.load());
  CHECK(reloaded.get().valid);
  CHECK(reloaded.get().cycleId == 42);
  CHECK(reloaded.get().goalWeightDg == 360);
  CHECK(fabs(reloaded.get().currentWeightG - 36.2f) < 0.001f);
  CHECK(reloaded.get().noScaleShotGuardEnabled);
  CHECK(reloaded.get().noScaleShotGuardArmed);
  CHECK(reloaded.get().rating == 4);
  CHECK(reloaded.get().shotLogId == 9);
  CHECK(reloaded.get().endedAtUptimeMs == 123456);
  CHECK(reloaded.get().presetId == 2);
  CHECK(strcmp(reloaded.get().presetName, "Double") == 0);
  CHECK(strcmp(reloaded.get().scaleProtocol, "acaia") == 0);
  CHECK(reloaded.getGood().cycleId == 42);
  CHECK(reloaded.getGood().averageFlowValid);
  CHECK(fabs(reloaded.getGood().averageFlowGps - 1.57f) < 0.001f);

  CHECK(reloaded.clear());
  LastShotStore emptied;
  CHECK(emptied.load());
  CHECK(!emptied.get().valid);
  CHECK(!emptied.getGood().valid);

  resetHostPersistence();
  uint8_t oldBlob[sizeof(LastShotBlob) - 1] = {};
  persistence_host::putRaw("lastshot", "record", oldBlob, sizeof(oldBlob));
  LastShotStore rejected;
  CHECK(rejected.load());
  CHECK(!rejected.get().valid);
}

void p80_boot_id_advances_in_its_own_nvs_key() {
  resetHostPersistence();
  uint32_t bootId = 0;
  CHECK(advanceBootId(bootId) && bootId == 1);
  CHECK(advanceBootId(bootId) && bootId == 2);
  // A failed write keeps the boot running with a value the next boot reissues.
  persistence_host::failNextWriteForKey = "bootId";
  CHECK(!advanceBootId(bootId) && bootId == 3);
  CHECK(advanceBootId(bootId) && bootId == 3);
}

void p07_invalid_schema_uses_factory_on_missing_slots() {
  resetHostPersistence();
  PersistedSettings loaded;
  CHECK(!loadPersistedSettings(loaded));
}

void p08_factory_reset_rebuilds_defaults() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  settings.runtime.noScaleBbwMode &= ~IDLE_ACCESSORY_RETARE;
  settings.runtime.goalWeightDg = 630;
  strcpy(settings.preferredScaleMac, "AA:BB:CC:DD:EE:FF");
  strcpy(settings.preferredScaleName, "Lunar");
  settings.runtime.scaleMacCacheMode =
      static_cast<uint8_t>(ScaleMacCacheMode::ONLY);
  finalizePersistedSettings(settings);
  CHECK(savePersistedSettings(settings));
  CHECK(resetPersistedSettingsToFactory(settings));
  CHECK(idleAccessoryRetareEnabled(settings.runtime.noScaleBbwMode));
  CHECK(settings.staWifiSleep);
  CHECK(settings.runtime.goalWeightDg == DEFAULT_GOAL_WEIGHT_DG);
  CHECK(settings.runtime.fastSideEnabled);
  CHECK(settings.runtime.scaleLossEnabled);
  CHECK(settings.preferredScaleMac[0] == '\0');
  CHECK(settings.preferredScaleName[0] == '\0');
  CHECK(settings.runtime.scaleMacCacheMode ==
        static_cast<uint8_t>(ScaleMacCacheMode::PREFER));
  for (const ScaleHistoryEntry &entry : settings.scaleHistory) {
    CHECK(entry.mac[0] == '\0');
    CHECK(entry.name[0] == '\0');
    CHECK(entry.lastSeenSeq == 0);
  }
  PersistedSettings loaded;
  CHECK(loadPersistedSettings(loaded));
  CHECK(verifyFactorySettings(loaded));
  CHECK(idleAccessoryRetareEnabled(loaded.runtime.noScaleBbwMode));
  CHECK(loaded.runtime.goalWeightDg == DEFAULT_GOAL_WEIGHT_DG);
}

void p08b_scale_preference_without_mac_round_trips() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  CHECK(settings.preferredScaleMac[0] == '\0');
  CHECK(settings.runtime.scaleMacCacheMode ==
        static_cast<uint8_t>(ScaleMacCacheMode::PREFER));
  CHECK(savePersistedSettings(settings));

  PersistedSettings loaded;
  CHECK(loadPersistedSettings(loaded));
  CHECK(loaded.preferredScaleMac[0] == '\0');
  CHECK(loaded.runtime.scaleMacCacheMode ==
        static_cast<uint8_t>(ScaleMacCacheMode::PREFER));

  loaded.runtime.scaleMacCacheMode =
      static_cast<uint8_t>(ScaleMacCacheMode::FIRST);
  CHECK(savePersistedSettings(loaded));
  CHECK(loadPersistedSettings(loaded));
  CHECK(loaded.runtime.scaleMacCacheMode ==
        static_cast<uint8_t>(ScaleMacCacheMode::FIRST));
}

void p64_factory_settings_overwrite_does_not_clear_ble_namespace() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  settings.runtime.goalWeightDg = 630;
  finalizePersistedSettings(settings);
  CHECK(savePersistedSettings(settings));
  BleScanPersistedSettings ble;
  ble.scanIntensity = static_cast<uint8_t>(BleScanIntensity::RELAXED);
  CHECK(saveBleScanSettings(ble));
  CHECK(persistence_host::records.count("openbrew/bleCfgA") +
            persistence_host::records.count("openbrew/bleCfgB") >=
        1);
  CHECK(resetPersistedSettingsToFactory(settings));
  CHECK(verifyFactorySettings(settings));
  CHECK(persistence_host::records.count("openbrew/bleCfgA") +
            persistence_host::records.count("openbrew/bleCfgB") >=
        1);
  BleScanPersistedSettings reloadedBle;
  CHECK(loadBleScanSettings(reloadedBle));
  CHECK(reloadedBle.scanIntensity ==
        static_cast<uint8_t>(BleScanIntensity::RELAXED));
  PersistedSettings loaded;
  CHECK(loadPersistedSettings(loaded));
  CHECK(verifyFactorySettings(loaded));
}

void p82_ble_scan_strict_versions_and_roundtrip() {
  resetHostPersistence();
  BleScanPersistedSettings old;
  old.version = BLE_SCAN_SETTINGS_VERSION + 1;
  old.revision = 7;
  old.scanIntensity = static_cast<uint8_t>(BleScanIntensity::RELAXED);
  old.checksum = bleScanSettingsChecksum(old);
  persistence_host::putRaw(SETTINGS_NAMESPACE, BLE_SCAN_SLOT_A, &old,
                           sizeof(old));
  BleScanPersistedSettings loaded;
  CHECK(!loadBleScanSettings(loaded));
  loaded = BleScanPersistedSettings{};

  CHECK(persistBleScanSettings(
      loaded, static_cast<uint8_t>(BleScanIntensity::AGGRESSIVE),
      loaded.enabled != 0, false));
  BleScanPersistedSettings reloaded;
  CHECK(loadBleScanSettings(reloaded));
  CHECK(reloaded.scanIntensity ==
        static_cast<uint8_t>(BleScanIntensity::AGGRESSIVE));

  // All remaining fields in one call cost a single revision bump.
  const uint32_t revisionBefore = loaded.revision;
  CHECK(persistBleScanSettings(loaded,
                               static_cast<uint8_t>(BleScanIntensity::RELAXED),
                               false, true));
  CHECK(loadBleScanSettings(reloaded));
  CHECK(reloaded.revision == revisionBefore + 1);
  CHECK(reloaded.scanIntensity ==
        static_cast<uint8_t>(BleScanIntensity::RELAXED));
  CHECK(reloaded.enabled == 0);
  CHECK(reloaded.autoScaleRecord == BLE_SCAN_AUTO_SCALE_RECORD_ON);
  CHECK(!verifyFactoryBleScanSettings(reloaded));

  BleScanPersistedSettings factory;
  finalizeBleScanSettings(factory);
  CHECK(verifyFactoryBleScanSettings(factory));
}

void p82b_ble_scan_legacy_minute_bytes_stay_readable() {
  // Firmware that stored the removed backoff/boost minutes wrote non-zero
  // bytes where autoScaleRecord/reserved1 now sit. Those blobs must stay
  // loadable, the minutes must never read as automatic recording, and the
  // next durable write must clear them on disk.
  resetHostPersistence();
  BleScanPersistedSettings legacy;
  CHECK(saveBleScanSettings(legacy));
  legacy.autoScaleRecord = 240;
  legacy.reserved1 = 15;
  legacy.checksum = bleScanSettingsChecksum(legacy);
  persistence_host::putRaw(SETTINGS_NAMESPACE, BLE_SCAN_SLOT_A,
                           &legacy, sizeof(legacy));
  BleScanPersistedSettings loaded;
  CHECK(loadBleScanSettings(loaded));
  CHECK(loaded.autoScaleRecord == 0 && loaded.reserved1 == 0);
  CHECK(loaded.scanIntensity == legacy.scanIntensity);
  CHECK(loaded.enabled == 1);
  // The next durable write also clears the obsolete bytes on disk.
  CHECK(persistBleScanSettings(
      loaded, static_cast<uint8_t>(BleScanIntensity::RELAXED),
      loaded.enabled != 0, false));
  BleScanPersistedSettings onDisk;
  CHECK(readLatestBleScanSettings(onDisk));
  CHECK(onDisk.scanIntensity ==
        static_cast<uint8_t>(BleScanIntensity::RELAXED));
  CHECK(onDisk.autoScaleRecord == 0 && onDisk.reserved1 == 0);
}

void p65_factory_settings_survives_second_slot_write_fail() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  settings.runtime.goalWeightDg = 630;
  finalizePersistedSettings(settings);
  CHECK(savePersistedSettings(settings));
  persistence_host::failNextWriteForKey = SETTINGS_SLOT_B;
  CHECK(resetPersistedSettingsToFactory(settings));
  CHECK(verifyFactorySettings(settings));
  PersistedSettings loaded;
  CHECK(loadPersistedSettings(loaded));
  CHECK(verifyFactorySettings(loaded));
  CHECK(loaded.runtime.goalWeightDg == DEFAULT_GOAL_WEIGHT_DG);
}

void p66_shot_log_dual_slot_generation_flip() {
  resetHostPersistence();
  // The user deletion marks follow the records; widening a shorter image's
  // records carries them over from where that image wrote them.
  CHECK(offsetof(ShotLogStore, marks) == 132024);
  CHECK(sizeof(ShotLogStore) == 132104);
  CHECK(sizeof(ShotLogStore) % 4 == 0);
  CHECK(sizeof(ShotLogStore) <= SHOT_LOG_FLASH_SLOT_BYTES);
  CHECK(SHOT_LOG_FLASH_SLOT_COUNT * SHOT_LOG_FLASH_SLOT_BYTES <= 0xFC000);
  ShotLog log;
  CHECK(log.load());
  ShotLogRecord record = {};
  record.durationDs = 250;
  record.goalWeightDg = 360;
  record.actualWeightCg = 3600;
  CHECK(log.append(record));
  CHECK(log.count() == 1);
  // A save erases only the 33 sectors the 132,104-byte store of 1000
  // records occupies, not the 504 KiB slot.
  CHECK(ShotLog::kEraseBytes == 33 * FLASH_IO_SECTOR_BYTES);
  CHECK(ShotLog::hostEraseBytes() == ShotLog::kEraseBytes);

  // A failed inactive-slot write leaves the last-good slot active and the
  // durable history intact.
  ShotLog::setHostSaveSucceeds(false);
  ShotLogRecord second = {};
  second.durationDs = 260;
  second.goalWeightDg = 360;
  CHECK(!log.append(second));
  ShotLog::setHostSaveSucceeds(true);
  CHECK(log.count() == 1);

  // Every successful save flips to the other slot and bumps the generation;
  // load() keeps picking the newer generation across reboots.
  CHECK(log.append(second));
  CHECK(log.count() == 2);
  ShotLog reloaded;
  CHECK(reloaded.load());
  CHECK(reloaded.count() == 2);
  ShotLogRecord out[2] = {};
  CHECK(reloaded.copyNewestFirst(out, 2) == 2);
  CHECK(out[0].durationDs == 260);
  CHECK(out[1].durationDs == 250);
}

// Generations keep flipping slots past UINT32_MAX: the wrapped generation 1
// must still beat the stale slot left at UINT32_MAX, instead of tying with it.
void p66d_shot_log_generation_wraps_without_tie() {
  resetHostPersistence();
  struct Probe : ShotLog {
    using ShotLog::savedGeneration_;
    using ShotLog::store_;
  } log;
  CHECK(log.load());
  log.store_.header.generation = log.savedGeneration_ = UINT32_MAX - 2;
  ShotLogRecord record = {};
  record.goalWeightDg = 360;
  for (uint16_t duration = 1; duration <= 3; ++duration) {
    record.durationDs = duration;
    CHECK(log.append(record));
  }
  CHECK(log.store_.header.generation == 1);
  ShotLog reloaded;
  CHECK(reloaded.load());
  CHECK(reloaded.count() == 3);
  ShotLogRecord out = {};
  CHECK(reloaded.copyNewestFirst(&out, 1) == 1 && out.durationDs == 3);
}

template <typename Log>
void captureImage(const Log &live, Log &image) {
  size_t offset = 0;
  while (!live.captureSlice(image, offset)) {}
}

void captureImage(const ActivationStores &live, ActivationStores &image) {
  ActivationStores::CaptureCursor cursor;
  while (!live.captureSlice(image, cursor)) {}
}

template <typename Log, typename Record>
void check_snapshot_persistence(Record record) {
  Log::resetHostStorage();
  Log live;
  CHECK(live.load());
  Log reloaded;
  for (size_t count = 1; count <= 4; ++count) {
    CHECK(live.append(record, false));
    Log image;
    captureImage(live, image);
    CHECK(image.flushStep() == FlashStoreStepResult::COMPLETE);
    live.acknowledgePersisted(image, true);
    CHECK(!live.dirty());
    CHECK(reloaded.load());
    CHECK(reloaded.count() == count);
  }

  // A newer RAM edit must survive acknowledgement of an older snapshot.
  CHECK(live.append(record, false));
  Log image;
  captureImage(live, image);
  CHECK(live.append(record, false));
  CHECK(image.flushStep() == FlashStoreStepResult::COMPLETE);
  live.acknowledgePersisted(image, false);
  CHECK(live.dirty());
  CHECK(live.count() == 6);
  CHECK(reloaded.load());
  CHECK(reloaded.count() == 5);
  captureImage(live, image);
  CHECK(image.flushStep() == FlashStoreStepResult::COMPLETE);
  live.acknowledgePersisted(image, true);
  CHECK(reloaded.load());
  CHECK(reloaded.count() == 6);

  CHECK(live.append(record, false));
  captureImage(live, image);
  Log::setHostSaveSucceeds(false);
  CHECK(image.flushStep() == FlashStoreStepResult::FAILED);
  live.acknowledgePersisted(image, false);
  CHECK(live.dirty());
  CHECK(reloaded.load());
  CHECK(reloaded.count() == 6);
  Log::setHostSaveSucceeds(true);
  captureImage(live, image);
  CHECK(image.flushStep() == FlashStoreStepResult::COMPLETE);
  live.acknowledgePersisted(image, true);
  CHECK(reloaded.load());
  CHECK(reloaded.count() == 7);

  CHECK(live.clear(false));
  captureImage(live, image);
  CHECK(image.flushStep() == FlashStoreStepResult::COMPLETE);
  live.acknowledgePersisted(image, true);
  CHECK(reloaded.load());
  CHECK(reloaded.count() == 0);
  Log cleanImage = image;
  CHECK(live.append(record));
  captureImage(live, cleanImage);
  CHECK(!cleanImage.dirty() && cleanImage.count() == 0);
  CHECK(live.clear());
  CHECK(reloaded.load());
  CHECK(reloaded.count() == 0);
}

// One change moves a store's epoch once: its save, the acknowledgement and the
// next boot all keep it, and the write counter never runs ahead of the flash.
template <typename Log, typename Record>
void check_epoch_moves_once(Record record) {
  Log::resetHostStorage();
  Log live, image, reloaded;
  CHECK(live.load());
  const auto saved = [&] {
    captureImage(live, image);
    const bool ok = image.flushStep() == FlashStoreStepResult::COMPLETE;
    live.acknowledgePersisted(image, ok);
    return ok;
  };
  uint32_t last = live.epoch(), counter = live.generation();
  const auto change = [&](bool done) {
    CHECK(done);
    const uint32_t epoch = live.epoch();
    CHECK(epoch != last && live.generation() == counter);
    CHECK(saved() && live.epoch() == epoch && live.generation() > counter);
    CHECK(reloaded.load() && reloaded.epoch() == epoch);
    CHECK(reloaded.generation() == live.generation());
    last = epoch;
    counter = live.generation();
  };
  for (int i = 0; i < 3; ++i) change(live.append(record, false));
  change(live.removeById(2, false));
  change(live.clear(false, true));
  change(live.append(record, false));

  // A change during a save keeps its own epoch through the older
  // acknowledgement and wins the next one.
  CHECK(live.append(record, false));
  captureImage(live, image);
  CHECK(live.append(record, false));
  const uint32_t newest = live.epoch();
  CHECK(image.flushStep() == FlashStoreStepResult::COMPLETE);
  live.acknowledgePersisted(image, false);
  CHECK(live.dirty() && live.epoch() == newest && saved() && live.epoch() == newest);
  CHECK(reloaded.load() && reloaded.epoch() == newest);

  // A save that failed leaves the counters alone.
  CHECK(live.append(record, false));
  const uint32_t failed = live.epoch();
  counter = live.generation();
  Log::setHostSaveSucceeds(false);
  CHECK(!saved() && live.epoch() == failed && live.generation() == counter);
  Log::setHostSaveSucceeds(true);
  CHECK(saved() && live.epoch() == failed);

  // A direct save meanwhile (a factory reset) overtakes the older image, whose
  // late acknowledgement must not point back at the slot it replaced.
  CHECK(live.append(record, false));
  captureImage(live, image);
  CHECK(live.clear(true));
  live.acknowledgePersisted(image, false);
  CHECK(live.append(record, true));
  CHECK(reloaded.load() && reloaded.count() == 1 && reloaded.epoch() == live.epoch());
}

void p66e_epoch_moves_once_per_change() {
  resetHostPersistence();
  ShotLogRecord shot = {};
  shot.durationDs = 280;
  shot.actualWeightCg = 3690;
  check_epoch_moves_once<ShotLog>(shot);
  HistoryRecord activation = {};
  activation.durationDs = 280;
  check_epoch_moves_once<HistoryLog>(activation);
}

void p66b_snapshot_acknowledgement_preserves_newest_generation() {
  resetHostPersistence();
  ShotLogRecord shot = {};
  shot.durationDs = 280;
  shot.actualWeightCg = 3690;
  check_snapshot_persistence<ShotLog>(shot);
  check_snapshot_persistence<HistoryLog>(HistoryRecord{});
  ShotCurveRecord curve = emptyShotCurveRecord();
  curve.shotId = 1;
  CHECK(appendShotCurvePoint(curve, 3690, 0, false));
  CHECK(validShotCurveRecord(curve));
}

void p09_fast_extraction_guard_validation() {
  // Schema 1 recipe: margins relative to the target, window in 0.5 s steps.
  RuntimeConfig config = {};
  CHECK(validateRuntimeConfig(config) == ConfigValidationError::NONE);
  config.fastMarginDg = 0;
  CHECK(validateRuntimeConfig(config) == ConfigValidationError::FAST_MARGIN);
  config.fastSideEnabled = false;
  CHECK(validateRuntimeConfig(config) == ConfigValidationError::NONE);
  config = {};
  config.slowMarginDg = 320;
  CHECK(validateRuntimeConfig(config) == ConfigValidationError::SLOW_MARGIN);
  config = {};
  config.slowAfterMs = config.fastBeforeMs;
  CHECK(validateRuntimeConfig(config) == ConfigValidationError::FAST_BEFORE);
  config = {};
  config.operationalWallMs = config.slowAfterMs;
  CHECK(validateRuntimeConfig(config) == ConfigValidationError::SLOW_AFTER);
  // Each side's transition: 0–10 s in 0.5 s steps and a known curve, checked
  // like its margin only while the side is on.
  config = {};
  config.fastRampMs = 0;
  config.slowRampMs = MAX_RAMP_MS;
  CHECK(validateRuntimeConfig(config) == ConfigValidationError::NONE);
  config.fastRampMs = MAX_RAMP_MS + RAMP_STEP_MS;
  CHECK(validateRuntimeConfig(config) == ConfigValidationError::FAST_RAMP);
  config.fastSideEnabled = false;
  CHECK(validateRuntimeConfig(config) == ConfigValidationError::NONE);
  config = {};
  config.slowRampMs = 2250;
  CHECK(validateRuntimeConfig(config) == ConfigValidationError::SLOW_RAMP);
  config = {};
  config.fastCurveHardness = RAMP_HARDNESS_LEVELS;
  CHECK(validateRuntimeConfig(config) == ConfigValidationError::FAST_CURVE);
  config = {};
  config.slowCurve = RAMP_CURVE_TYPES;
  CHECK(validateRuntimeConfig(config) == ConfigValidationError::SLOW_CURVE);
  CHECK(strcmp(configValidationErrorName(ConfigValidationError::SLOW_CURVE), "slowCurve") == 0);
}

void p10_auto_to_manual_guard_trend_and_validation() {
  RuntimeConfig config = {};
  config.scaleLossFixedMs = 5000;  // Before the earliest weight stop.
  CHECK(validateRuntimeConfig(config) == ConfigValidationError::SCALE_LOSS_FIXED);
  config.scaleLossFixedMs = 30000;
  CHECK(validateRuntimeConfig(config) == ConfigValidationError::NONE);
  config.weightOffsetBaselineG = -0.1f;
  CHECK(validateRuntimeConfig(config) ==
        ConfigValidationError::WEIGHT_OFFSET_BASELINE);
  config.weightOffsetBaselineG = MAX_OFFSET_G + 0.1f;
  CHECK(validateRuntimeConfig(config) ==
        ConfigValidationError::WEIGHT_OFFSET_BASELINE);
  config.weightOffsetBaselineG = 2.25f;
  CHECK(validateRuntimeConfig(config) == ConfigValidationError::NONE);
}

void p11_config_validation_catalog_agreement() {
  // The INVALID_CONFIG failure for every validation error resolves from the
  // err.* locale catalog: parameterized rules format their message with the
  // generated printf form, plain codes resolve the catalog sentence. This is
  // the permanent guard that an emitted message equals the catalog template
  // with the failure's params substituted (docs/INTEGRATION_API.md).
  CHECK(configValidationFailure(ConfigValidationError::NONE).reason == nullptr);
  FILE *catalogFile = fopen(ERROR_REASON_CATALOG_PATH, "rb");
  CHECK(catalogFile != nullptr);
  if (catalogFile == nullptr) return;
  std::string catalogJson;
  char chunk[4096];
  size_t read = 0;
  while ((read = fread(chunk, 1, sizeof(chunk), catalogFile)) > 0) {
    catalogJson.append(chunk, read);
  }
  fclose(catalogFile);
  cJSON *catalog = cJSON_Parse(catalogJson.c_str());
  CHECK(catalog != nullptr);
  if (catalog == nullptr) return;
  const cJSON *strings = cJSON_GetObjectItemCaseSensitive(catalog, "strings");
  CHECK(strings != nullptr);
  if (strings == nullptr) {
    cJSON_Delete(catalog);
    return;
  }
  const ConfigValidationError values[] = {
      ConfigValidationError::GOAL_WEIGHT,
      ConfigValidationError::WEIGHT_OFFSET,
      ConfigValidationError::RINSE_GESTURE,
      ConfigValidationError::RINSE_DURATION,
      ConfigValidationError::RETARE_WINDOW,
      ConfigValidationError::MINIMUM_CUP_WEIGHT,
      ConfigValidationError::RETARE_STABILITY_SAMPLES,
      ConfigValidationError::RETARE_STABILITY_TOLERANCE,
      ConfigValidationError::RETARE_STABILITY_MAX_GAP,
      ConfigValidationError::RETARE_STABILITY_MIN_DURATION,
      ConfigValidationError::RETARE_STABILITY_RELATION,
      ConfigValidationError::BBW_PROTECTION_TIMEOUT,
      ConfigValidationError::BBW_PROTECTION_RETARE_RELATION,
      ConfigValidationError::OPERATIONAL_WALL,
      ConfigValidationError::PADDLE_REMINDER_INTERVAL,
      ConfigValidationError::PADDLE_REMINDER_MAX_DURATION,
      ConfigValidationError::TIMING_RELATION,
      ConfigValidationError::COMBINED_TARE_REQUIRES_AUTOTARE,
      ConfigValidationError::POST_TARE_BASELINE_GRACE,
      ConfigValidationError::SCALE_TIMER_STOP_EXTRA_DELAY,
      ConfigValidationError::TIMEZONE_ID,
      ConfigValidationError::NTP_SERVER_PRESET,
      ConfigValidationError::NTP_SERVER_CUSTOM,
      ConfigValidationError::FAST_MARGIN,
      ConfigValidationError::FAST_BEFORE,
      ConfigValidationError::SLOW_MARGIN,
      ConfigValidationError::SLOW_AFTER,
      ConfigValidationError::SCALE_LOSS_FIXED,
      ConfigValidationError::WEIGHT_OFFSET_BASELINE,
      ConfigValidationError::SCALE_MAC_CACHE_MODE,
      ConfigValidationError::ALERT_OUTPUT_CHANNEL,
      ConfigValidationError::EXTENDED_PULSE_RATE,
      ConfigValidationError::SLOW_EXTENDED_PULSE_RATE,
      ConfigValidationError::BOOKOO_CONNECT_BEEP_LEVEL,
      ConfigValidationError::NO_SCALE_BBW_MODE,
      ConfigValidationError::LAST_SHOT_COOLDOWN,
      ConfigValidationError::DRIP_DELAY,
      ConfigValidationError::SERIAL_LOG_LEVEL,
      ConfigValidationError::RING_RETAIN_LOG_LEVEL,
      ConfigValidationError::PADDLE_MODE,
      ConfigValidationError::CUP_REMOVED_WEIGHT,
      ConfigValidationError::STOP_PULSE,
      ConfigValidationError::MAX_SINGLE_PRESS,
      ConfigValidationError::REED_CONFIRM_TIMEOUT,
      ConfigValidationError::SHOT_REACT_TIMEOUT,
      ConfigValidationError::SCHEDULED_RESTART,
      ConfigValidationError::FAST_RAMP,
      ConfigValidationError::FAST_CURVE,
      ConfigValidationError::SLOW_RAMP,
      ConfigValidationError::SLOW_CURVE,
  };
  for (const ConfigValidationError value : values) {
    const ValidationFailure failure = configValidationFailure(value);
    CHECK(failure.reason != nullptr);
    if (failure.reason == nullptr) continue;
    std::string key = "err.";
    for (const char *at = failure.reason; *at != '\0'; ++at) {
      key += *at >= 'A' && *at <= 'Z'
                 ? static_cast<char>(*at - 'A' + 'a')
                 : *at;
    }
    const cJSON *entry =
        cJSON_GetObjectItemCaseSensitive(strings, key.c_str());
    CHECK(entry != nullptr && cJSON_IsString(entry));
    if (entry == nullptr || !cJSON_IsString(entry)) continue;
    const char *catalogText = entry->valuestring;
    if (failure.params[0] == nullptr) {
      const char *plain = errorReasonText(failure.reason);
      CHECK(plain != nullptr && strcmp(plain, catalogText) == 0);
      continue;
    }
    char message[160] = {};
    CHECK(formatErrorReason(message, sizeof(message), failure.reason,
                            failure.params));
    std::string expected;
    for (const char *at = catalogText; *at != '\0'; ++at) {
      if (at[0] == '{' && at[1] >= '0' && at[1] <= '2' && at[2] == '}') {
        const char *param = failure.params[at[1] - '0'];
        CHECK(param != nullptr);
        if (param != nullptr) expected += param;
        at += 2;
      } else {
        expected += *at;
      }
    }
    CHECK(strcmp(message, expected.c_str()) == 0);
  }
  cJSON_Delete(catalog);
}

void p12_shot_log_persists_compact_blob() {
  resetHostPersistence();
  ShotLog log;
  CHECK(log.load());
  ShotLogRecord record = {};
  record.durationDs = 250;
  record.goalWeightDg = 360;
  record.actualWeightCg = 3600;
  record.actualWeightSource =
      static_cast<uint8_t>(ActualWeightSource::POST_DRIP);
  strcpy(record.presetName, "Double");
  record.tareAtDs = 34;
  strcpy(record.scaleName, "Lunar");
  CHECK(log.append(record));
  CHECK(log.count() == 1);

  ShotLog reloaded;
  CHECK(reloaded.load());
  CHECK(reloaded.count() == 1);
  ShotLogRecord out[1] = {};
  CHECK(reloaded.copyNewestFirst(out, 1) == 1);
  CHECK(out[0].goalWeightDg == 360);
  CHECK(out[0].actualWeightSource ==
        static_cast<uint8_t>(ActualWeightSource::POST_DRIP));
  CHECK(strcmp(out[0].presetName, "Double") == 0);
  CHECK(out[0].tareAtDs == 34);
  CHECK(strcmp(out[0].scaleName, "Lunar") == 0);
  CHECK(shotLogPackGuardFlags(true, true) ==
        (SHOT_LOG_FAST_GUARD_BIT | SHOT_LOG_SLOW_GUARD_BIT));
  CHECK(shotLogSlowGuardEnabled(shotLogPackGuardFlags(false, true)));
  CHECK(shotLogSlowExtended(shotLogPackExtendedFlags(false, true)));
  CHECK(strcmp(shotLogStopDetailName(ShotLogStopDetail::SLOW_MAX_TIME),
               "slow_max_time") == 0);
  CHECK(strcmp(shotLogStopDetailName(ShotLogStopDetail::SLOW_MIN_WEIGHT),
               "slow_min_weight") == 0);
}

void p47_rejects_non_current_schema_blob() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  std::vector<uint8_t> blob = settingsBlob(settings);
  const uint16_t foreignSchema = 31;
  memcpy(blob.data() + 4, &foreignSchema, sizeof(foreignSchema));
  resealSettingsBlob(blob);
  // Another schema epoch never loads, even with a matching CRC.
  putSettingsBlob(SETTINGS_SLOT_A, blob);
  PersistedSettings loaded;
  CHECK(!loadPersistedSettings(loaded));
}

void p47f_bullseye_melody_persists_as_fixed_record() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  settings.bullseyeMelody.enabled = true;
  copyCString(settings.bullseyeMelody.rtttl,
              sizeof(settings.bullseyeMelody.rtttl),
              "bullseye:d=8,o=5,b=180:c,e,g,c6");
  CHECK(savePersistedSettings(settings));
  PersistedSettings loaded;
  CHECK(loadPersistedSettings(loaded));
  CHECK(loaded.bullseyeMelody.enabled);
  CHECK(strcmp(loaded.bullseyeMelody.rtttl,
               "bullseye:d=8,o=5,b=180:c,e,g,c6") == 0);
}

void p47h_webhook_url_validation_is_http_only() {
  CHECK(validWebhookUrl("http://192.168.1.10/hook"));
  CHECK(validWebhookUrl("http://server.local:8123/api/webhook?x=1"));
  CHECK(validWebhookUrl("http://[fd00::1]:8123/hook"));
  CHECK(!validWebhookUrl("https://server.local/hook"));
  CHECK(!validWebhookUrl("HTTP://server.local/hook"));
  CHECK(!validWebhookUrl("http://user@server.local/hook"));
  CHECK(!validWebhookUrl("http://server.local/hook#fragment"));
  CHECK(!validWebhookUrl("http://server.local/bad path"));
  CHECK(!validWebhookUrl("http://server.local/\"bad\""));
  CHECK(!validWebhookUrl("http://:80/hook"));
  CHECK(!validWebhookUrl("http://server.local:/hook"));
  CHECK(!validWebhookUrl("http://server.local:0/hook"));
  CHECK(!validWebhookUrl("http://server.local:65536/hook"));
  CHECK(!validWebhookUrl("http://server.local:abc/hook"));
  WebhookConfig disabled;
  CHECK(validWebhookConfig(disabled));
  copyCString(disabled.url, sizeof(disabled.url), "https://server.local/hook");
  CHECK(!validWebhookConfig(disabled));
  disabled.url[0] = '\0';
  disabled.enabled = true;
  CHECK(!validWebhookConfig(disabled));
}

void p47c_desired_wifi_power_save_policy() {
  using M = WifiPowerSaveMode;
  CHECK(desiredWifiPowerSave(false, false, true, false) == M::NONE);
  CHECK(desiredWifiPowerSave(false, true, false, false) == M::NONE);
  CHECK(desiredWifiPowerSave(true, false, true, false) == M::MIN_MODEM);
  CHECK(desiredWifiPowerSave(true, true, true, false) == M::NONE);
  CHECK(desiredWifiPowerSave(true, false, false, false) == M::NONE);
  CHECK(desiredWifiPowerSave(true, true, true, true) == M::NONE);
  CHECK(desiredWifiPowerSave(true, false, true, true) == M::NONE);
  CHECK(strcmp(wifiPsLiveName(WifiPsLive::NONE), "NONE") == 0);
  CHECK(strcmp(wifiPsLiveName(WifiPsLive::MIN_MODEM), "MIN_MODEM") == 0);
  CHECK(strcmp(wifiPsLiveName(WifiPsLive::MAX_MODEM), "MAX_MODEM") == 0);
  CHECK(strcmp(wifiPsLiveName(WifiPsLive::UNKNOWN), "UNKNOWN") == 0);
  // A scale connection defers reassociation only up to the limit after a
  // lost link; while the link is not lost (0) it defers as before.
  CHECK(!scaleDefersStation(false, 1000, 1000));
  CHECK(scaleDefersStation(true, 0, 500000));
  CHECK(scaleDefersStation(true, 1000, 1000 + STA_SCALE_DEFER_LIMIT_MS - 1));
  CHECK(!scaleDefersStation(true, 1000, 1000 + STA_SCALE_DEFER_LIMIT_MS));
  CHECK(!scaleDefersStation(true, UINT32_MAX - 10, STA_SCALE_DEFER_LIMIT_MS));
}

void p47d_durable_flash_write_gate() {
  CHECK(durableFlashWriteAllowed(false, false));
  CHECK(!durableFlashWriteAllowed(true, false));
  CHECK(!durableFlashWriteAllowed(false, true));
  CHECK(!durableFlashWriteAllowed(true, true));
  ControlGateSnapshot idle;
  idle.state = StopperState::READY;
  CHECK(!controlDefersDurableWrites(idle));
  for (bool ControlGateSnapshot::*busy :
       {&ControlGateSnapshot::activeCycle, &ControlGateSnapshot::relayClosed,
        &ControlGateSnapshot::machineRunning, &ControlGateSnapshot::physicalActivatorOn}) {
    ControlGateSnapshot control = idle;
    control.*busy = true;
    CHECK(controlDefersDurableWrites(control));
  }
  // A paddle left on after a stop defers nothing until it starts a cycle.
  ControlGateSnapshot leftOn = idle;
  leftOn.state = StopperState::REQUIRES_OFF;
  leftOn.physicalActivatorOn = true;
  CHECK(!controlDefersDurableWrites(leftOn));
  leftOn.relayClosed = true;
  CHECK(controlDefersDurableWrites(leftOn));
  leftOn.state = StopperState::BREW;
  leftOn.relayClosed = false;
  CHECK(controlDefersDurableWrites(leftOn));
}

void p46_ring_retain_log_level_persists_round_trip() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  CHECK(settings.runtime.ringRetainLogLevel ==
        static_cast<uint8_t>(LogLevel::INFO));
  settings.runtime.ringRetainLogLevel = static_cast<uint8_t>(LogLevel::WARNING);
  CHECK(savePersistedSettings(settings));

  PersistedSettings loaded;
  CHECK(loadPersistedSettings(loaded));
  CHECK(loaded.runtime.ringRetainLogLevel ==
        static_cast<uint8_t>(LogLevel::WARNING));
}

void p43_scale_history_upsert_and_lru() {
  ScaleHistoryEntry entries[SCALE_HISTORY_CAPACITY] = {};
  uint32_t seq = 0;
  CHECK(upsertScaleHistory(entries, seq, "AA:BB:CC:DD:EE:01", "One"));
  CHECK(upsertScaleHistory(entries, seq, "AA:BB:CC:DD:EE:02", "Two"));
  CHECK(!upsertScaleHistory(entries, seq, "AA:BB:CC:DD:EE:01", "One"));
  // Case-insensitive: lowercase must not create a duplicate slot.
  CHECK(!upsertScaleHistory(entries, seq, "aa:bb:cc:dd:ee:01", "One"));
  CHECK(scaleHistoryOccupiedCount(entries) == 2);
  CHECK(strcmp(entries[0].mac, "AA:BB:CC:DD:EE:01") == 0);
  for (uint8_t i = 3; i <= 9; ++i) {
    char mac[PREFERRED_SCALE_MAC_CAPACITY];
    snprintf(mac, sizeof(mac), "AA:BB:CC:DD:EE:%02X", i);
    CHECK(upsertScaleHistory(entries, seq, mac, "X"));
  }
  CHECK(scaleHistoryOccupiedCount(entries) == SCALE_HISTORY_CAPACITY);
  bool foundOne = false;
  bool foundTwo = false;
  for (size_t i = 0; i < SCALE_HISTORY_CAPACITY; ++i) {
    if (strcmp(entries[i].mac, "AA:BB:CC:DD:EE:01") == 0) {
      foundOne = true;
    }
    if (strcmp(entries[i].mac, "AA:BB:CC:DD:EE:02") == 0) {
      foundTwo = true;
    }
  }
  // Refreshing :01 made it newest; :02 is the LRU victim when the table fills.
  CHECK(foundOne);
  CHECK(!foundTwo);
}

void p73_scale_friendly_name_validates_and_survives_upsert() {
  CHECK(validScaleFriendlyName(""));
  CHECK(validScaleFriendlyName("Bookoo Themis mini"));
  CHECK(validScaleFriendlyName("A9"));
  CHECK(!validScaleFriendlyName(nullptr));
  CHECK(!validScaleFriendlyName("bad name!"));
  CHECK(!validScaleFriendlyName(" leading"));
  CHECK(!validScaleFriendlyName("trailing "));
  CHECK(!validScaleFriendlyName("trailing-"));
  CHECK(validScaleFriendlyName("spaces ok"));
  char maxName[SCALE_FRIENDLY_NAME_MAX_LEN + 2] = {};
  memset(maxName, 'A', SCALE_FRIENDLY_NAME_MAX_LEN);
  CHECK(validScaleFriendlyName(maxName));
  maxName[SCALE_FRIENDLY_NAME_MAX_LEN] = 'A';
  maxName[SCALE_FRIENDLY_NAME_MAX_LEN + 1] = '\0';
  CHECK(!validScaleFriendlyName(maxName));

  ScaleHistoryEntry entries[SCALE_HISTORY_CAPACITY] = {};
  ScaleHistoryEntry reference[SCALE_HISTORY_CAPACITY] = {};
  uint32_t seq = 0;
  CHECK(upsertScaleHistory(entries, seq, "AA:BB:CC:DD:EE:01", "One"));
  CHECK(upsertScaleHistory(entries, seq, "AA:BB:CC:DD:EE:02", "Two"));
  copyCString(entries[0].friendlyName,
              sizeof(entries[0].friendlyName), "Bookoo mini");
  memcpy(reference, entries, sizeof(entries));
  // A re-advertised name keeps the stored friendly override.
  CHECK(upsertScaleHistory(entries, seq, "AA:BB:CC:DD:EE:01", "One-Renamed"));
  CHECK(strcmp(entries[0].name, "One-Renamed") == 0);
  CHECK(strcmp(entries[0].friendlyName, "Bookoo mini") == 0);
  // Friendly-name changes are identity changes (they must persist).
  CHECK(!scaleHistoryIdentityEqual(entries, reference));
  reference[0] = entries[0];
  CHECK(scaleHistoryIdentityEqual(entries, reference));
  // Refreshing :01 made it newest; :02 is the LRU victim when the table fills,
  // and a new occupant never inherits the previous friendly name.
  for (uint8_t i = 3; i <= 9; ++i) {
    char mac[PREFERRED_SCALE_MAC_CAPACITY];
    snprintf(mac, sizeof(mac), "AA:BB:CC:DD:EE:%02X", i);
    CHECK(upsertScaleHistory(entries, seq, mac, "X"));
  }
  CHECK(scaleHistoryOccupiedCount(entries) == SCALE_HISTORY_CAPACITY);
  for (size_t i = 0; i < SCALE_HISTORY_CAPACITY; ++i) {
    if (strcmp(entries[i].mac, "AA:BB:CC:DD:EE:01") == 0) {
      CHECK(strcmp(entries[i].friendlyName, "Bookoo mini") == 0);
      CHECK(strcmp(entries[i].name, "One-Renamed") == 0);
    } else {
      CHECK(entries[i].friendlyName[0] == '\0');
    }
  }
  char friendly[PREFERRED_SCALE_NAME_CAPACITY] = {};
  CHECK(findScaleHistoryFriendlyName(entries, "aa:bb:cc:dd:ee:01", friendly,
                                     sizeof(friendly)));
  CHECK(strcmp(friendly, "Bookoo mini") == 0);

  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  memcpy(settings.scaleHistory, entries, sizeof(settings.scaleHistory));
  finalizePersistedSettings(settings);
  CHECK(validPersistedSettings(settings));
  settings.scaleHistory[0].friendlyName[0] = '"';
  CHECK(!validPersistedSettings(settings));
}

void p70_scale_history_session_consumption_is_bounded_and_reopenable() {
  ScaleHistoryEntry entries[SCALE_HISTORY_CAPACITY] = {};
  uint32_t seq = 0;
  for (uint8_t i = 0; i < SCALE_HISTORY_CAPACITY; ++i) {
    char mac[PREFERRED_SCALE_MAC_CAPACITY];
    snprintf(mac, sizeof(mac), "AA:BB:CC:DD:EE:%02X", i);
    CHECK(consumeScaleHistorySessionConnection(entries, seq, mac, "Bookoo"));
    CHECK(!consumeScaleHistorySessionConnection(entries, seq, mac, "Bookoo"));
  }
  CHECK(scaleHistoryOccupiedCount(entries) == SCALE_HISTORY_CAPACITY);
  CHECK(!consumeScaleHistorySessionConnection(
      entries, seq, "AA:BB:CC:DD:EE:99", "Overflow"));
  CHECK(scaleHistoryOccupiedCount(entries) == SCALE_HISTORY_CAPACITY);

  for (ScaleHistoryEntry &entry : entries) {
    clearScaleHistorySessionMarker(entry);
  }
  CHECK(consumeScaleHistorySessionConnection(
      entries, seq, "AA:BB:CC:DD:EE:03", "Bookoo"));
}

void p45_scale_mac_nvs_ignores_seq_and_defers_while_linked() {
  ScaleHistoryEntry left[SCALE_HISTORY_CAPACITY] = {};
  ScaleHistoryEntry right[SCALE_HISTORY_CAPACITY] = {};
  uint32_t seq = 0;
  CHECK(upsertScaleHistory(left, seq, "AA:BB:CC:DD:EE:01", "One"));
  memcpy(right, left, sizeof(left));
  CHECK(scaleHistoryIdentityEqual(left, right));
  CHECK(!upsertScaleHistory(left, seq, "AA:BB:CC:DD:EE:01", "One"));
  CHECK(left[0].lastSeenSeq != right[0].lastSeenSeq);
  CHECK(scaleHistoryIdentityEqual(left, right));
  CHECK(memcmp(left, right, sizeof(left)) != 0);

  CHECK(decideScaleMacNvsAction(true, false, false) ==
        ScaleMacNvsAction::CLEAR_DIRTY);
  CHECK(decideScaleMacNvsAction(true, true, true) ==
        ScaleMacNvsAction::CLEAR_DIRTY);
  CHECK(decideScaleMacNvsAction(false, true, false) == ScaleMacNvsAction::DEFER);
  CHECK(decideScaleMacNvsAction(false, false, true) == ScaleMacNvsAction::DEFER);
  CHECK(decideScaleMacNvsAction(false, false, false) == ScaleMacNvsAction::QUEUE);
  CHECK(!scaleMacNvsWriteAllowed(true, false));
  CHECK(!scaleMacNvsWriteAllowed(false, true));
  CHECK(scaleMacNvsWriteAllowed(false, false));

  CHECK(upsertScaleHistory(left, seq, "AA:BB:CC:DD:EE:02", "Two"));
  CHECK(!scaleHistoryIdentityEqual(left, right));
}

void p44_scale_history_canonicalizes_mac_case() {
  ScaleHistoryEntry entries[SCALE_HISTORY_CAPACITY] = {};
  uint32_t seq = 0;
  CHECK(upsertScaleHistory(entries, seq, "aa:bb:cc:dd:ee:10", "Pearl"));
  CHECK(strcmp(entries[0].mac, "AA:BB:CC:DD:EE:10") == 0);
  CHECK(preferredScaleMacEqual(entries[0].mac, "Aa:Bb:Cc:Dd:Ee:10"));
  char name[PREFERRED_SCALE_NAME_CAPACITY] = {};
  CHECK(findScaleHistoryName(entries, "AA:BB:CC:DD:EE:10", name, sizeof(name)));
  CHECK(strcmp(name, "Pearl") == 0);
  CHECK(findScaleHistoryName(entries, "aa:bb:cc:dd:ee:10", name, sizeof(name)));
  CHECK(strcmp(name, "Pearl") == 0);
}

void p24_preset_bank_size_and_crud_budgets() {
  CHECK(PERSISTED_SETTINGS_ENCODED_MAX_BYTES <= PERSISTED_SETTINGS_NVS_BUDGET);
  CHECK(FLASH_IO_SCRATCH_BYTES >= PERSISTED_SETTINGS_NVS_BUDGET);
  // 6920: +8 bytes for the hero tint; 6944: +24 for the drip chart; 6952: +8
  // for its ten shots; 7432: the delta-stream curve record (external
  // work-area growth; see OpenBrewByWeightControlStatusTypes.inc); 7448: +16
  // for the charted shots' drip notes; 7616: their details, in the external
  // half; 7656: +40 for each charted shot's number; 7680: +24 for the guided
  // cleaning status.
  CHECK(sizeof(ControlStatusSnapshot) <= 7680);
  CHECK(sizeof(ControlGateSnapshot) <= 32);
  CHECK(sizeof(WebCommand) <= 440);
  WebCommand command;
  command.type = WebCommandType::PRESET_OP;
  command.config.goalWeightDg = 420;
  command.presetId = 3;
  command.wipePassword();
  CHECK(command.config.goalWeightDg == 420);
  WebCommand copied = command;
  CHECK(copied.config.goalWeightDg == 420 && copied.presetId == 3);
  command.setNetworkType(WebCommandType::SAVE_NETWORK);
  copyCString(command.network.ssid, sizeof(command.network.ssid), "test-network");
  copyCString(command.network.password, sizeof(command.network.password), "test-password");
  memcpy(&copied, &command, sizeof(command));
  CHECK(strcmp(copied.network.ssid, "test-network") == 0);
  command.wipePassword();
  CHECK(command.network.password[0] == '\0');
  CHECK(strcmp(copied.network.password, "test-password") == 0);
  command = WebCommand{};
  CHECK(command.config.goalWeightDg == RuntimeConfig{}.goalWeightDg);
  CHECK(weightToCentigrams(INFINITY) == 0);
  CHECK(weightToCentigrams(NAN) == 0);
  CHECK(weightToCentigrams(1e30f) == INT32_MAX);
  CHECK(weightToCentigrams(-1e30f) == INT32_MIN);
  CHECK(weightToCentigrams(-1.25f) == -125);
  CHECK(weightToCentigrams(36.1f) == 3610 && weightToCentigrams(-0.3f) == -30);
  CHECK(shotLogWeightToCentigrams(36.1f - 36.0f) == 10);
  char formatted[32] = {};
  formatWeightCentigrams(-25, formatted, sizeof(formatted));
  CHECK(strcmp(formatted, "-0.25g") == 0);
  formatWeightCentigrams(INT32_MIN, formatted, sizeof(formatted));
  CHECK(strcmp(formatted, "-21474836.48g") == 0);
  formatWeightCentigrams(INT32_MAX, formatted, sizeof(formatted));
  CHECK(strcmp(formatted, "21474836.47g") == 0);
  // Fresh bank: six permanent factory presets, Manual active.
  ShotPresetBank bank;
  seedDefaultShotPresetBank(bank);
  CHECK(bank.count == FACTORY_PRESET_COUNT + 2 && bank.nextId == 5);
  CHECK(bank.activeId == FACTORY_PRESET_ID_MANUAL);
  const struct {
    const char *name;
    uint16_t dose, goal, fast, slow;
    uint32_t t1, t2;
    bool sides;
    float offset;
  } factory[] = {
      {"Double \xC2\xB7 Adaptive", 180, 360, 60, 30, 27000, 36000, true, DEFAULT_WEIGHT_OFFSET_G},
      {"Single \xC2\xB7 Adaptive", 90, 180, 30, 15, 23000, 32000, true, FACTORY_SINGLE_WEIGHT_OFFSET_G},
      {"Double \xC2\xB7 Fixed", 180, 360, 60, 30, 27000, 36000, false, DEFAULT_WEIGHT_OFFSET_G},
      {"Single \xC2\xB7 Fixed", 90, 180, 40, 15, 23000, 32000, false, FACTORY_SINGLE_WEIGHT_OFFSET_G},
  };
  for (uint8_t i = 0; i < FACTORY_PRESET_COUNT; ++i) {
    const ShotPreset &preset = bank.presets[i];
    CHECK(preset.id == i + 1 && preset.isFactory && preset.brewByWeight);
    CHECK(strcmp(preset.name, factory[i].name) == 0);
    CHECK(preset.doseDg == factory[i].dose && preset.goalWeightDg == factory[i].goal);
    CHECK(preset.fastMarginDg == factory[i].fast && preset.slowMarginDg == factory[i].slow);
    CHECK(preset.fastBeforeMs == factory[i].t1 && preset.slowAfterMs == factory[i].t2);
    CHECK(preset.fastSideEnabled == factory[i].sides &&
          preset.slowSideEnabled == factory[i].sides);
    const uint32_t ramp = factory[i].sides ? FACTORY_RAMP_MS : DEFAULT_RAMP_MS;
    CHECK(preset.fastRampMs == ramp && preset.slowRampMs == ramp);
    CHECK(preset.fastCurve == (factory[i].sides ? RAMP_CURVE_EARLY : RAMP_CURVE_EVEN) &&
          preset.slowCurve == (factory[i].sides ? RAMP_CURVE_LATE : RAMP_CURVE_EVEN) &&
          preset.fastCurveHardness == RAMP_HARDNESS_SOFT &&
          preset.slowCurveHardness == RAMP_HARDNESS_SOFT);
    CHECK(preset.bbwProtectionMs == DEFAULT_BBW_PROTECTION_MS &&
          preset.operationalWallMs == DEFAULT_OPERATIONAL_WALL_MS);
    CHECK(preset.scaleLossFixedMs == 0 && preset.grindHintsEnabled);
    CHECK(preset.bbwEwmaOffsetG == factory[i].offset);
    CHECK(preset.bbwEwmaAlpha == DEFAULT_BBW_EWMA_ALPHA);
    CHECK(validateShotPresetRecipe(preset, DEFAULT_RETARE_WINDOW_MS, true));
    CHECK(!deleteShotPreset(bank, preset.id));
  }
  {
    // Ristretto: the Double recipe cut early at 1:1.5, never extended.
    const ShotPreset &ristretto = bank.presets[FACTORY_PRESET_COUNT];
    CHECK(ristretto.id == FACTORY_PRESET_ID_RISTRETTO && ristretto.isFactory &&
          ristretto.brewByWeight);
    CHECK(strcmp(ristretto.name, "Ristretto") == 0);
    CHECK(ristretto.doseDg == factory[0].dose &&
          ristretto.goalWeightDg == FACTORY_RISTRETTO_GOAL_WEIGHT_DG);
    CHECK(ristretto.fastMarginDg == factory[0].fast && ristretto.slowMarginDg == factory[0].slow);
    CHECK(!ristretto.fastSideEnabled && !ristretto.slowSideEnabled);
    CHECK(ristretto.fastRampMs == DEFAULT_RAMP_MS && ristretto.fastCurve == RAMP_CURVE_EVEN &&
          ristretto.slowRampMs == DEFAULT_RAMP_MS && ristretto.slowCurve == RAMP_CURVE_EVEN);
    CHECK(ristretto.fastBeforeMs == FACTORY_RISTRETTO_FAST_BEFORE_MS &&
          ristretto.slowAfterMs == FACTORY_RISTRETTO_SLOW_AFTER_MS);
    CHECK(ristretto.laMarzoccoBrewTargetDeciC == FACTORY_RISTRETTO_BREW_TARGET_DECI_C);
    CHECK(ristretto.bbwProtectionMs == DEFAULT_BBW_PROTECTION_MS &&
          ristretto.operationalWallMs == DEFAULT_OPERATIONAL_WALL_MS);
    CHECK(validateShotPresetRecipe(ristretto, DEFAULT_RETARE_WINDOW_MS, true));
    CHECK(!deleteShotPreset(bank, ristretto.id));
    ShotPresetBank restored = bank;
    ShotPreset *edited = mutableShotPreset(restored, FACTORY_PRESET_ID_RISTRETTO);
    CHECK(edited != nullptr);
    edited->goalWeightDg = 400;
    edited->laMarzoccoBrewTargetDeciC = 910;
    CHECK(restoreFactoryShotPresetValues(restored, FACTORY_PRESET_ID_RISTRETTO));
    const ShotPreset *back = findShotPreset(restored, FACTORY_PRESET_ID_RISTRETTO);
    CHECK(back->goalWeightDg == FACTORY_RISTRETTO_GOAL_WEIGHT_DG &&
          back->laMarzoccoBrewTargetDeciC == FACTORY_RISTRETTO_BREW_TARGET_DECI_C);
    CHECK(strcmp(back->name, "Ristretto") == 0);
  }
  {
    // Manual: Double · Adaptive values that never stop by weight.
    const ShotPreset &manual = bank.presets[FACTORY_PRESET_COUNT + 1];
    CHECK(manual.id == FACTORY_PRESET_ID_MANUAL && manual.isFactory);
    CHECK(strcmp(manual.name, "Manual") == 0 && !manual.brewByWeight);
    CHECK(!manual.fastSideEnabled && !manual.slowSideEnabled);
    CHECK(manual.fastRampMs == DEFAULT_RAMP_MS && manual.fastCurve == RAMP_CURVE_EVEN &&
          manual.slowRampMs == DEFAULT_RAMP_MS && manual.slowCurve == RAMP_CURVE_EVEN);
    CHECK(manual.goalWeightDg == factory[0].goal && manual.fastBeforeMs == factory[0].t1);
    CHECK(validateShotPresetRecipe(manual, DEFAULT_RETARE_WINDOW_MS, true));
    CHECK(!deleteShotPreset(bank, manual.id));
    ShotPresetBank restored = bank;
    mutableShotPreset(restored, FACTORY_PRESET_ID_MANUAL)->brewByWeight = true;
    CHECK(restoreFactoryShotPresetValues(restored, FACTORY_PRESET_ID_MANUAL));
    CHECK(!findShotPreset(restored, FACTORY_PRESET_ID_MANUAL)->brewByWeight);
    restored.activeId = FACTORY_PRESET_ID_MANUAL;
    CHECK(composeEffectiveConfig(RuntimeConfig{}, restored).timerOnly);
    // Wrapped allocation never hands a user preset a factory id.
    restored.nextId = FACTORY_PRESET_ID_MANUAL;
    uint8_t wrappedId = 0;
    CHECK(createUntitledShotPreset(restored, wrappedId));
    CHECK(wrappedId == FACTORY_PRESET_COUNT + 1);
    // Same guarantee while the boot upgrade has not inserted Ristretto yet
    // (full bank or taken name on a pre-Ristretto controller).
    ShotPresetBank unupgraded = restored;
    CHECK(deleteShotPreset(unupgraded, wrappedId));
    unupgraded.nextId = FACTORY_PRESET_ID_RISTRETTO;
    uint8_t skippedId = 0;
    CHECK(createUntitledShotPreset(unupgraded, skippedId));
    CHECK(skippedId == FACTORY_PRESET_COUNT + 1);
  }

  {
    // Device-level protections never travel with a preset.
    ShotPreset recipe{};
    RuntimeConfig cfg{};
    cfg.cupProtectionEnabled = false;
    cfg.requireCupToStart = true;
    cfg.avoidAccidentalTouchEnabled = false;
    cfg.scaleLossEnabled = false;
    cfg.scaleLossFixedMs = 30000;
    copyUserRecipeFromConfig(cfg, recipe);
    CHECK(recipe.scaleLossFixedMs == 30000);
    CHECK(recipe.bbwEwmaOffsetG == DEFAULT_WEIGHT_OFFSET_G);
    RuntimeConfig other{};
    applyShotPresetToConfig(recipe, other);
    CHECK(other.cupProtectionEnabled && !other.requireCupToStart);
    CHECK(other.avoidAccidentalTouchEnabled && other.scaleLossEnabled);
    CHECK(other.scaleLossFixedMs == 30000);
  }

  ShotPresetBank resetBank = bank;
  ShotPreset *single = mutableShotPreset(resetBank, FACTORY_PRESET_ID_SINGLE_FIXED);
  CHECK(single != nullptr);
  single->fastSideEnabled = true;
  single->goalWeightDg = 200;
  copyCString(single->name, sizeof(single->name), "My single");
  CHECK(restoreFactoryShotPresetValues(resetBank, FACTORY_PRESET_ID_SINGLE_FIXED));
  single = mutableShotPreset(resetBank, FACTORY_PRESET_ID_SINGLE_FIXED);
  CHECK(!single->fastSideEnabled && single->goalWeightDg == 180);
  CHECK(strcmp(single->name, "My single") == 0);

  ShotPreset *dbl = mutableShotPreset(bank, FACTORY_PRESET_ID_DOUBLE_ADAPTIVE);
  CHECK(dbl != nullptr);
  dbl->goalWeightDg = 40;
  CHECK(restoreFactoryShotPresetValues(bank, FACTORY_PRESET_ID_DOUBLE_ADAPTIVE));
  CHECK(findShotPreset(bank, FACTORY_PRESET_ID_DOUBLE_ADAPTIVE)->goalWeightDg ==
        DEFAULT_GOAL_WEIGHT_DG);

  uint8_t newId = 0;
  CHECK(createUntitledShotPreset(bank, newId));
  CHECK(newId != 0);
  CHECK(bank.activeId == newId);
  const ShotPreset *created = findShotPreset(bank, newId);
  CHECK(created != nullptr);
  CHECK(created->goalWeightDg == 360);
  CHECK(created->weightOffsetBaselineG == DEFAULT_WEIGHT_OFFSET_G);
  CHECK(created->bbwEwmaOffsetG == DEFAULT_WEIGHT_OFFSET_G);
  CHECK(!created->isFactory && deleteShotPreset(bank, newId));
  CHECK(createUntitledShotPreset(bank, newId));
  // Six factory presets leave one slot fewer for the copies below.
  CHECK(deleteShotPreset(bank, newId));

  uint8_t copyId = 0;
  CHECK(duplicateShotPreset(bank, FACTORY_PRESET_ID_DOUBLE_ADAPTIVE, copyId));
  const ShotPreset *copy = findShotPreset(bank, copyId);
  CHECK(copy != nullptr);
  // Long names keep a 15-byte base so " copy 99" always fits.
  CHECK(strcmp(copy->name, "Double \xC2\xB7 Adapt copy") == 0);
  CHECK(!copy->isFactory);

  uint8_t copy2 = 0;
  CHECK(duplicateShotPreset(bank, FACTORY_PRESET_ID_DOUBLE_ADAPTIVE, copy2));
  const ShotPreset *copyB = findShotPreset(bank, copy2);
  CHECK(copyB != nullptr);
  CHECK(strcmp(copyB->name, "Double \xC2\xB7 Adapt copy 2") == 0);

  CHECK(renameShotPreset(bank, copyId, "Double light"));
  CHECK(strcmp(findShotPreset(bank, copyId)->name, "Double light") == 0);
  CHECK(!renameShotPreset(bank, copy2, "Double light"));
  // Seven three-byte characters fit in a name, eight do not; a copy cuts its
  // base between characters.
  CHECK(renameShotPreset(bank, copy2, "\u4E00\u4E8C\u4E09\u56DB\u4E94\u516D\u4E03"));
  CHECK(!renameShotPreset(bank, copy2, "\u4E00\u4E8C\u4E09\u56DB\u4E94\u516D\u4E03\u516B"));
  static const char *const copies[][2] = {
      {"Caf\u00E9 de la ma\u00F1ana", "Caf\u00E9 de la ma copy"},
      {"\u044D\u0441\u043F\u0440\u0435\u0441\u0441\u043E \u0434\u0432",
       "\u044D\u0441\u043F\u0440\u0435\u0441\u0441 copy"},
      {"a\u4E00\u4E8C\u4E09\u56DB\u4E94\u516D", "a\u4E00\u4E8C\u4E09\u56DB copy"},
      {"\u2615 \U0001F468\U0001F680\U0001F331\U0001F331", "\u2615 \U0001F468\U0001F680 copy"},
      {"\u00D1and\u00FA copy 2", "\u00D1and\u00FA copy"}};
  CHECK(deleteShotPreset(bank, copyId));
  for (const auto &[name, copyName] : copies) {
    uint8_t copy3 = 0;
    CHECK(renameShotPreset(bank, copy2, name));
    CHECK(duplicateShotPreset(bank, copy2, copy3));
    CHECK(strcmp(findShotPreset(bank, copy3)->name, copyName) == 0);
    CHECK(deleteShotPreset(bank, copy3));
  }
  CHECK(renameShotPreset(bank, copy2, "Other") && createUntitledShotPreset(bank, copyId));

  RuntimeConfig machine = {};
  machine.retareWindowMs = DEFAULT_RETARE_WINDOW_MS;
  machine.autoRetare = true;
  machine.timerOnly = true;  // stale controller-wide Manual from earlier firmware
  RuntimeConfig composed = composeEffectiveConfig(machine, bank);
  CHECK(!composed.timerOnly);  // stop mode follows the active preset only
  CHECK(composed.goalWeightDg == activeShotPreset(bank).goalWeightDg);

  while (bank.count < MAX_SHOT_PRESETS) {
    uint8_t id = 0;
    CHECK(createUntitledShotPreset(bank, id));
  }
  uint8_t overflow = 0;
  CHECK(!createUntitledShotPreset(bank, overflow));
  CHECK(!duplicateShotPreset(bank, FACTORY_PRESET_ID_SINGLE_ADAPTIVE, overflow));
}


void p25_invalid_active_id_keeps_customs() {
  ShotPresetBank bank;
  seedDefaultShotPresetBank(bank);
  uint8_t customId = 0;
  CHECK(createUntitledShotPreset(bank, customId));
  CHECK(bank.count == FACTORY_PRESET_COUNT + 3);
  bank.activeId = 99;  // missing
  ensureShotPresetBank(bank, DEFAULT_RETARE_WINDOW_MS, true);
  CHECK(bank.count == FACTORY_PRESET_COUNT + 3);
  CHECK(findShotPresetIndex(bank, customId) >= 0);
  CHECK(findShotPresetIndex(bank, bank.activeId) >= 0);

  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  CHECK(createUntitledShotPreset(settings.presets, customId));
  settings.presets.activeId = 99;
  settings.runtime.timerOnly = true;
  ensurePersistedPresetBank(settings);
  CHECK(settings.presets.count == FACTORY_PRESET_COUNT + 3);
  CHECK(findShotPresetIndex(settings.presets, customId) >= 0);
  const ShotPreset *dbl =
      findShotPreset(settings.presets, FACTORY_PRESET_ID_DOUBLE_ADAPTIVE);
  CHECK(dbl != nullptr);
  CHECK(dbl->brewByWeight);  // a stale controller-wide Manual never leaks in
}

void p26_save_candidate_validation_does_not_require_live_mutation() {
  ShotPresetBank bank;
  seedDefaultShotPresetBank(bank);
  ShotPreset *preset = mutableShotPreset(bank, FACTORY_PRESET_ID_DOUBLE_ADAPTIVE);
  CHECK(preset != nullptr);
  const uint16_t originalGoal = preset->goalWeightDg;
  ShotPreset candidate = *preset;
  candidate.goalWeightDg = 50;  // invalid
  CHECK(!validateShotPresetRecipe(candidate, DEFAULT_RETARE_WINDOW_MS, true));
  CHECK(preset->goalWeightDg == originalGoal);
}

void p35_invalid_fast_extraction_recipe_keeps_custom() {
  ShotPresetBank bank;
  seedDefaultShotPresetBank(bank);
  uint8_t customId = 0;
  CHECK(createUntitledShotPreset(bank, customId));
  CHECK(bank.count == FACTORY_PRESET_COUNT + 3);
  ShotPreset *custom = mutableShotPreset(bank, customId);
  CHECK(custom != nullptr);
  custom->fastSideEnabled = true;
  custom->fastMarginDg = 0;  // Unusable margin: the recipe resets, the slot stays.
  ensureShotPresetBank(bank, DEFAULT_RETARE_WINDOW_MS, true);
  CHECK(bank.count == FACTORY_PRESET_COUNT + 3);
  const ShotPreset *kept = findShotPreset(bank, customId);
  CHECK(kept != nullptr);
  CHECK(validateShotPresetRecipe(*kept, DEFAULT_RETARE_WINDOW_MS, true));
  CHECK(kept->fastMarginDg == DEFAULT_FAST_MARGIN_DG);
}

void p38_invalid_slow_extraction_recipe_keeps_custom() {
  ShotPresetBank bank;
  seedDefaultShotPresetBank(bank);
  uint8_t customId = 0;
  CHECK(createUntitledShotPreset(bank, customId));
  CHECK(bank.count == FACTORY_PRESET_COUNT + 3);
  ShotPreset *custom = mutableShotPreset(bank, customId);
  CHECK(custom != nullptr);
  custom->slowAfterMs = custom->fastBeforeMs;  // Repaired to a 1 s window.
  ensureShotPresetBank(bank, DEFAULT_RETARE_WINDOW_MS, true);
  CHECK(bank.count == FACTORY_PRESET_COUNT + 3);
  const ShotPreset *kept = findShotPreset(bank, customId);
  CHECK(kept != nullptr);
  CHECK(kept->slowAfterMs == kept->fastBeforeMs + MIN_WINDOW_SPAN_MS);
  CHECK(validateShotPresetRecipe(*kept, DEFAULT_RETARE_WINDOW_MS, true));
}

// Boot upgrade from a bank saved before Ristretto existed: it lands after
// the recipe-factory block (before Manual and user presets), repeated boots
// are idempotent, and a full bank or a taken name skips until it fits.
void p24b_missing_ristretto_preset_upgrades_on_boot() {
  ShotPresetBank bank;
  seedDefaultShotPresetBank(bank);
  // Shrink to a pre-Ristretto bank: [1, 2, 3, 4, Manual].
  for (uint8_t i = FACTORY_PRESET_COUNT; i + 1 < bank.count; ++i)
    bank.presets[i] = bank.presets[i + 1];
  bank.count = FACTORY_PRESET_COUNT + 1;
  uint8_t customId = 0;
  CHECK(createUntitledShotPreset(bank, customId));  // Appended after Manual.
  CHECK(bank.count == FACTORY_PRESET_COUNT + 2);
  CHECK(findShotPresetIndex(bank, FACTORY_PRESET_ID_RISTRETTO) < 0);

  addMissingRistrettoShotPreset(bank);
  CHECK(bank.count == FACTORY_PRESET_COUNT + 3);
  CHECK(findShotPresetIndex(bank, FACTORY_PRESET_ID_RISTRETTO) == FACTORY_PRESET_COUNT);
  CHECK(bank.presets[FACTORY_PRESET_COUNT + 1].id == FACTORY_PRESET_ID_MANUAL);
  CHECK(bank.presets[FACTORY_PRESET_COUNT + 2].id == customId);
  CHECK(validateShotPresetBank(bank, DEFAULT_RETARE_WINDOW_MS, true));
  addMissingRistrettoShotPreset(bank);  // Idempotent.
  CHECK(bank.count == FACTORY_PRESET_COUNT + 3);

  // A user preset named Ristretto blocks the upgrade until it is deleted.
  ShotPresetBank clash = bank;
  for (uint8_t i = FACTORY_PRESET_COUNT; i + 1 < clash.count; ++i)
    clash.presets[i] = clash.presets[i + 1];
  clash.count = FACTORY_PRESET_COUNT + 2;  // Back to [1, 2, 3, 4, Manual, custom].
  CHECK(renameShotPreset(clash, customId, "Ristretto"));
  addMissingRistrettoShotPreset(clash);
  CHECK(clash.count == FACTORY_PRESET_COUNT + 2);
  CHECK(findShotPresetIndex(clash, FACTORY_PRESET_ID_RISTRETTO) < 0);
  CHECK(deleteShotPreset(clash, customId));
  addMissingRistrettoShotPreset(clash);
  CHECK(clash.count == FACTORY_PRESET_COUNT + 2);
  CHECK(findShotPresetIndex(clash, FACTORY_PRESET_ID_RISTRETTO) == FACTORY_PRESET_COUNT);

  // A full pre-Ristretto bank has no room; it upgrades once a slot frees.
  ShotPresetBank full;
  seedDefaultShotPresetBank(full);
  for (uint8_t i = FACTORY_PRESET_COUNT; i + 1 < full.count; ++i)
    full.presets[i] = full.presets[i + 1];
  full.count = FACTORY_PRESET_COUNT + 1;
  while (full.count < MAX_SHOT_PRESETS) {
    uint8_t id = 0;
    CHECK(createUntitledShotPreset(full, id));
  }
  CHECK(full.count == MAX_SHOT_PRESETS);
  addMissingRistrettoShotPreset(full);
  CHECK(full.count == MAX_SHOT_PRESETS);
  CHECK(findShotPresetIndex(full, FACTORY_PRESET_ID_RISTRETTO) < 0);
}

void p16_static_ip_address_validation() {
  uint8_t ip[4] = {192, 168, 1, 50};
  uint8_t mask[4] = {255, 255, 255, 0};
  uint8_t gateway[4] = {192, 168, 1, 1};
  uint8_t dns1[4] = {1, 1, 1, 1};
  uint8_t dns2[4] = {0, 0, 0, 0};
  CHECK(validStaAddressConfig(static_cast<uint8_t>(StaIpMode::STATIC), ip, mask,
                              gateway, dns1, dns2));
  uint8_t softAp[4] = {192, 168, 4, 10};
  CHECK(!validStaAddressConfig(static_cast<uint8_t>(StaIpMode::STATIC), softAp,
                               mask, gateway, dns1, dns2));
  uint8_t zero[4] = {0, 0, 0, 0};
  CHECK(validStaAddressConfig(static_cast<uint8_t>(StaIpMode::DHCP), zero, zero,
                              zero, zero, zero));
  CHECK(!validStaAddressConfig(static_cast<uint8_t>(StaIpMode::DHCP), ip, mask,
                               gateway, dns1, dns2));

  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  settings.staConfigured = true;
  strcpy(settings.staSsid, "CafeLAN");
  strcpy(settings.staPassword, "CafePass1");
  settings.staIpMode = static_cast<uint8_t>(StaIpMode::STATIC);
  memcpy(settings.staIp, ip, 4);
  memcpy(settings.staNetmask, mask, 4);
  memcpy(settings.staGateway, gateway, 4);
  memcpy(settings.staDns1, dns1, 4);
  settings.staConfigState = static_cast<uint8_t>(StaConfigState::PENDING);
  copyActiveStaToLkg(settings);
  finalizePersistedSettings(settings);
  CHECK(validPersistedSettings(settings));
  CHECK(restoreLkgToActive(settings));
  CHECK(settings.staConfigState ==
        static_cast<uint8_t>(StaConfigState::CONFIRMED));
}

void p16b_usb_set_wifi_commits_confirmed_lkg() {
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  settings.staConfigured = true;
  strcpy(settings.staSsid, "CafeLAN");
  strcpy(settings.staPassword, "CafePass1");
  finalizeSavedStaCredentials(settings, true);
  CHECK(settings.staConfigState ==
        static_cast<uint8_t>(StaConfigState::CONFIRMED));
  CHECK(settings.lkgValid);
  CHECK(strcmp(settings.lkgSsid, "CafeLAN") == 0);
  CHECK(strcmp(settings.lkgPassword, "CafePass1") == 0);
  finalizePersistedSettings(settings);
  CHECK(validPersistedSettings(settings));

  PersistedSettings pending;
  CHECK(initializeDefaultSettings(pending));
  pending.staConfigured = true;
  strcpy(pending.staSsid, "CafeLAN");
  strcpy(pending.staPassword, "CafePass1");
  finalizeSavedStaCredentials(pending, false);
  CHECK(pending.staConfigState ==
        static_cast<uint8_t>(StaConfigState::PENDING));
  CHECK(!pending.lkgValid);
  finalizePersistedSettings(pending);
  CHECK(validPersistedSettings(pending));
}

// The Web UI access blob: a missing or corrupt record loads as "login off".
void p91_web_access_store_round_trip_and_corruption() {
  resetHostPersistence();
  WebAccessStored loaded;
  loaded.enabled = 1;
  CHECK(loadWebAccessStored(loaded) == WebAccessLoad::MISSING);
  CHECK(loaded.enabled == 0 && loaded.rememberedMask == 0);
  WebAccessStored stored;
  stored.enabled = 1;
  stored.reserved = 1;  // an older record's dismissed access note stays valid
  stored.rememberedMask = 0x05;
  stored.remembered[2].usedUtc = 1767225600UL;
  stored.remembered[2].token[0] = 0x5A;
  CHECK(saveWebAccessStored(stored));
  CHECK(loadWebAccessStored(loaded) == WebAccessLoad::LOADED);
  CHECK(memcmp(&loaded, &stored, sizeof(stored)) == 0);
  {
    OpenBrewByWeightPreferences preferences(NvsSubsystem::WEB_ACCESS);
    CHECK(preferences.begin(SETTINGS_NAMESPACE, false));
    stored.enabled = 0;  // checksum no longer matches
    CHECK(preferences.putBytes(WEB_ACCESS_KEY, &stored, sizeof(stored)) == sizeof(stored));
    preferences.end();
  }
  CHECK(loadWebAccessStored(loaded) == WebAccessLoad::INVALID);
  CHECK(loaded.enabled == 0 && loaded.reserved == 0 &&
        loaded.rememberedMask == 0);
  // A record of another length is invalid.
  const uint8_t shorter[sizeof(WebAccessStored) - 4] = {};
  persistence_host::putRaw(SETTINGS_NAMESPACE, WEB_ACCESS_KEY, shorter, sizeof(shorter));
  CHECK(loadWebAccessStored(loaded) == WebAccessLoad::INVALID);
  // Factory reset erases the record, and erasing a missing one succeeds.
  CHECK(saveWebAccessStored(stored));
  CHECK(eraseWebAccessStored());
  CHECK(loadWebAccessStored(loaded) == WebAccessLoad::MISSING);
  CHECK(eraseWebAccessStored());
}

// Each browser keeps its Home card dismissals now: the record older firmware
// kept for all of them goes at boot, and erasing it once gone still succeeds.
void p91c_stale_card_dismissals_erased() {
  resetHostPersistence();
  const uint8_t old[368] = {0x31, 0x53, 0x44, 0x43};
  persistence_host::putRaw(SETTINGS_NAMESPACE, "cardDismissals", old, sizeof(old));
  CHECK(eraseStaleCardDismissals());
  OpenBrewByWeightPreferences preferences(NvsSubsystem::CARD_DISMISSALS);
  CHECK(preferences.begin(SETTINGS_NAMESPACE, true));
  CHECK(!preferences.isKey("cardDismissals"));
  preferences.end();
  CHECK(eraseStaleCardDismissals());
}

void p48_ble_scan_defaults_and_dual_slot_round_trip() {
  resetHostPersistence();
  CHECK(sizeof(BleScanPersistedSettings) == 20);
  BleScanPersistedSettings settings;
  CHECK(settings.enabled == 1);
  CHECK(settings.scanIntensity ==
        static_cast<uint8_t>(BleScanIntensity::BALANCED));
  settings.scanIntensity = 9;
  finalizeBleScanSettings(settings);
  CHECK(settings.scanIntensity == 0);
  CHECK(settings.enabled == 1);
  CHECK(settings.version == BLE_SCAN_SETTINGS_VERSION);
  CHECK(saveBleScanSettings(settings));
  CHECK(settings.revision == 1);
  CHECK(verifyFactoryBleScanSettings(settings));
  settings.scanIntensity =
      static_cast<uint8_t>(BleScanIntensity::AGGRESSIVE);
  CHECK(saveBleScanSettings(settings));
  CHECK(settings.revision == 2);
  BleScanPersistedSettings loaded;
  CHECK(loadBleScanSettings(loaded));
  CHECK(loaded.enabled == 1);
  CHECK(loaded.scanIntensity ==
        static_cast<uint8_t>(BleScanIntensity::AGGRESSIVE));
  CHECK(loaded.revision == 2);
  CHECK(loaded.version == BLE_SCAN_SETTINGS_VERSION);
  CHECK(validBleScanSettingsBlob(loaded));
  BleScanPersistedSettings onDisk;
  CHECK(readLatestBleScanSettings(onDisk));
  CHECK(!verifyFactoryBleScanSettings(onDisk));

  // Foreign schema versions are rejected outright: the store never upgrades
  // an older blob, in memory or from NVS.
  BleScanPersistedSettings stale = {};
  stale.magic = BLE_SCAN_SETTINGS_MAGIC;
  stale.version = BLE_SCAN_SETTINGS_VERSION - 1;
  stale.structureSize = sizeof(BleScanPersistedSettings);
  stale.revision = 3;
  stale.enabled = 0;
  stale.scanIntensity = static_cast<uint8_t>(BleScanIntensity::AGGRESSIVE);
  stale.checksum = bleScanSettingsChecksum(stale);
  CHECK(!validBleScanSettingsBlob(stale));
  CHECK(!verifyFactoryBleScanSettings(stale));
  BleScanPersistedSettings newer = stale;
  newer.version = BLE_SCAN_SETTINGS_VERSION + 1;
  newer.checksum = bleScanSettingsChecksum(newer);
  CHECK(!validBleScanSettingsBlob(newer));
  // Current-version blobs carry the switch: only 0/1 is a legal value.
  BleScanPersistedSettings current = stale;
  current.version = BLE_SCAN_SETTINGS_VERSION;
  current.checksum = bleScanSettingsChecksum(current);
  CHECK(validBleScanSettingsBlob(current));
  CHECK(!verifyFactoryBleScanSettings(current));
  current.enabled = 2;
  current.checksum = bleScanSettingsChecksum(current);
  CHECK(!validBleScanSettingsBlob(current));
  current.enabled = 0;
  current.checksum = bleScanSettingsChecksum(current);
  CHECK(validBleScanSettingsBlob(current));

  resetHostPersistence();
  CHECK(lockSettingsNvs());
  OpenBrewByWeightPreferences preferences(NvsSubsystem::BLE_SCAN);
  CHECK(preferences.begin(SETTINGS_NAMESPACE, false));
  current.enabled = 1;
  current.checksum = bleScanSettingsChecksum(current);
  CHECK(preferences.putBytes(BLE_SCAN_SLOT_A, &current, sizeof(current)) ==
        sizeof(current));
  preferences.end();
  unlockSettingsNvs();
  CHECK(loadBleScanSettings(loaded));
  CHECK(loaded.version == BLE_SCAN_SETTINGS_VERSION);
  CHECK(loaded.enabled == 1);
  CHECK(loaded.scanIntensity ==
        static_cast<uint8_t>(BleScanIntensity::AGGRESSIVE));
  CHECK(validBleScanSettingsBlob(loaded));
  // The master switch shares the combined save; disabled is durable.
  CHECK(persistBleScanSettings(loaded,
                               static_cast<uint8_t>(BleScanIntensity::AGGRESSIVE),
                               false, false));
  CHECK(readLatestBleScanSettings(onDisk));
  CHECK(onDisk.version == BLE_SCAN_SETTINGS_VERSION);
  CHECK(onDisk.enabled == 0);
  CHECK(onDisk.scanIntensity ==
        static_cast<uint8_t>(BleScanIntensity::AGGRESSIVE));
  CHECK(validBleScanSettingsBlob(onDisk));
  CHECK(!verifyFactoryBleScanSettings(onDisk));
}

void p49_ble_scan_corruption_falls_back_to_factory_default() {
  resetHostPersistence();
  BleScanPersistedSettings settings;
  CHECK(saveBleScanSettings(settings));
  settings.scanIntensity = static_cast<uint8_t>(BleScanIntensity::RELAXED);
  CHECK(saveBleScanSettings(settings));
  CHECK(persistence_host::corrupt(SETTINGS_NAMESPACE, BLE_SCAN_SLOT_B,
                                  offsetof(BleScanPersistedSettings,
                                           checksum)));
  BleScanPersistedSettings loaded;
  CHECK(loadBleScanSettings(loaded));
  CHECK(loaded.scanIntensity ==
        static_cast<uint8_t>(BleScanIntensity::BALANCED));
  CHECK(loaded.revision == 1);
  CHECK(validBleScanSettingsBlob(loaded));
  CHECK(resetBleScanSettings(loaded));
  CHECK(loaded.enabled == 1);
  CHECK(loaded.scanIntensity ==
        static_cast<uint8_t>(BleScanIntensity::BALANCED));
  BleScanPersistedSettings onDisk;
  CHECK(readLatestBleScanSettings(onDisk));
  CHECK(verifyFactoryBleScanSettings(onDisk));
}

RecoveryGestureResult recoveryEdge(RecoveryGestureRecognizer &recognizer,
                                   uint32_t atMs, bool activatorOn) {
  return recognizer.update(atMs, activatorOn, activatorOn, !activatorOn);
}

void p50_recovery_three_cycles_confirm_network_reset() {
  CHECK(recoveryGestureEntryAllowed(true, true));
  CHECK(!recoveryGestureEntryAllowed(false, true));
  CHECK(!recoveryGestureEntryAllowed(true, false));
  RecoveryGestureRecognizer recognizer;
  recognizer.begin(0);
  CHECK(recoveryEdge(recognizer, 100, false) == RecoveryGestureResult::NONE);
  CHECK(recoveryEdge(recognizer, 200, true) == RecoveryGestureResult::NONE);
  CHECK(recoveryEdge(recognizer, 300, false) == RecoveryGestureResult::NONE);
  CHECK(recoveryEdge(recognizer, 400, true) == RecoveryGestureResult::NONE);
  CHECK(recoveryEdge(recognizer, 500, false) == RecoveryGestureResult::NONE);
  CHECK(recoveryEdge(recognizer, 600, true) == RecoveryGestureResult::NONE);
  CHECK(recognizer.update(3599, true, false, false) ==
        RecoveryGestureResult::NONE);
  CHECK(recognizer.update(3600, true, false, false) ==
        RecoveryGestureResult::NETWORK_ACCESS_RESET);
}

void p51_recovery_five_cycles_upgrade_factory_candidate() {
  RecoveryGestureRecognizer recognizer;
  recognizer.begin(0);
  for (uint32_t cycle = 0; cycle < 5; ++cycle) {
    CHECK(recoveryEdge(recognizer, 100 + cycle * 200, false) ==
          RecoveryGestureResult::NONE);
    CHECK(recoveryEdge(recognizer, 200 + cycle * 200, true) ==
          RecoveryGestureResult::NONE);
  }
  CHECK(recognizer.completedCycles == 5);
  CHECK(recognizer.update(3999, true, false, false) ==
        RecoveryGestureResult::NONE);
  CHECK(recognizer.update(4000, true, false, false) ==
        RecoveryGestureResult::FACTORY_RESET);
}

void p52_recovery_rejects_four_slow_and_late_confirmation() {
  RecoveryGestureRecognizer recognizer;
  recognizer.begin(0);
  for (uint32_t cycle = 0; cycle < 4; ++cycle) {
    (void)recoveryEdge(recognizer, 100 + cycle * 200, false);
    (void)recoveryEdge(recognizer, 200 + cycle * 200, true);
  }
  CHECK(recognizer.update(5101, true, false, false) ==
        RecoveryGestureResult::NONE);
  CHECK(!recognizer.attemptActive);

  recognizer.begin(0);
  for (uint32_t cycle = 0; cycle < 6; ++cycle) {
    (void)recoveryEdge(recognizer, 100 + cycle * 200, false);
    (void)recoveryEdge(recognizer, 200 + cycle * 200, true);
  }
  CHECK(!recognizer.attemptActive);
  CHECK(recognizer.update(5000, true, false, false) ==
        RecoveryGestureResult::NONE);

  (void)recoveryEdge(recognizer, 10000, false);
  (void)recoveryEdge(recognizer, 16000, true);
  CHECK(recognizer.completedCycles == 0);
  CHECK(!recognizer.attemptActive);

  recognizer.begin(0);
  (void)recoveryEdge(recognizer, 58000, false);
  (void)recoveryEdge(recognizer, 58200, true);
  (void)recoveryEdge(recognizer, 58400, false);
  (void)recoveryEdge(recognizer, 58600, true);
  (void)recoveryEdge(recognizer, 58800, false);
  (void)recoveryEdge(recognizer, 59000, true);
  CHECK(recognizer.update(59999, true, false, false) ==
        RecoveryGestureResult::NONE);
  CHECK(recognizer.update(60000, true, false, false) ==
        RecoveryGestureResult::TIMED_OUT);
}

void p53_recovery_boundaries_and_millis_wraparound() {
  RecoveryGestureRecognizer recognizer;
  recognizer.begin(0);
  (void)recoveryEdge(recognizer, 0, false);
  (void)recoveryEdge(recognizer, 1000, true);
  (void)recoveryEdge(recognizer, 2000, false);
  (void)recoveryEdge(recognizer, 3000, true);
  (void)recoveryEdge(recognizer, 4000, false);
  (void)recoveryEdge(recognizer, 5000, true);
  CHECK(recognizer.update(8000, true, false, false) ==
        RecoveryGestureResult::NETWORK_ACCESS_RESET);

  constexpr uint32_t base = UINT32_MAX - 1000U;
  recognizer.begin(base);
  (void)recoveryEdge(recognizer, base + 100U, false);
  (void)recoveryEdge(recognizer, base + 200U, true);
  (void)recoveryEdge(recognizer, base + 300U, false);
  (void)recoveryEdge(recognizer, base + 400U, true);
  (void)recoveryEdge(recognizer, base + 500U, false);
  (void)recoveryEdge(recognizer, base + 600U, true);
  CHECK(recognizer.update(base + 3600U, true, false, false) ==
        RecoveryGestureResult::NETWORK_ACCESS_RESET);
}

void p87_recovery_grace_beeps_six_times_then_elapses() {
  RecoveryGraceWindow grace;
  grace.begin(0);
  CHECK(grace.update(0, true) == RecoveryGraceResult::BEEP_DUE);
  CHECK(grace.update(1, true) == RecoveryGraceResult::HOLDING);
  CHECK(grace.update(4999, true) == RecoveryGraceResult::HOLDING);
  uint8_t beeps = 1;
  for (uint32_t atMs = RECOVERY_GRACE_BEEP_INTERVAL_MS;
       atMs < RECOVERY_ENTRY_GRACE_MS; atMs += RECOVERY_GRACE_BEEP_INTERVAL_MS) {
    CHECK(grace.update(atMs - 1, true) == RecoveryGraceResult::HOLDING);
    CHECK(grace.update(atMs, true) == RecoveryGraceResult::BEEP_DUE);
    ++beeps;
  }
  CHECK(beeps == 6);
  CHECK(grace.update(RECOVERY_ENTRY_GRACE_MS - 1, true) ==
        RecoveryGraceResult::HOLDING);
  CHECK(grace.update(RECOVERY_ENTRY_GRACE_MS, true) ==
        RecoveryGraceResult::ELAPSED);
  CHECK(grace.update(RECOVERY_ENTRY_GRACE_MS + 1, true) ==
        RecoveryGraceResult::HOLDING);
}

void p88_recovery_grace_release_aborts_and_wins_over_expiry() {
  RecoveryGraceWindow grace;
  grace.begin(0);
  CHECK(grace.update(0, true) == RecoveryGraceResult::BEEP_DUE);
  CHECK(grace.update(12000, false) == RecoveryGraceResult::ABORTED);
  CHECK(grace.update(30000, true) == RecoveryGraceResult::HOLDING);
  CHECK(!grace.active);

  grace.begin(500);
  CHECK(grace.update(500, true) == RecoveryGraceResult::BEEP_DUE);
  CHECK(grace.update(30500, false) == RecoveryGraceResult::ABORTED);

  grace.begin(0);
  CHECK(grace.update(29999, true) == RecoveryGraceResult::BEEP_DUE);
  CHECK(grace.update(30000, false) == RecoveryGraceResult::ABORTED);
}

void p89_recovery_grace_late_updates_and_wraparound() {
  RecoveryGraceWindow grace;
  grace.begin(0);
  CHECK(grace.update(7000, true) == RecoveryGraceResult::BEEP_DUE);
  CHECK(grace.update(7100, true) == RecoveryGraceResult::HOLDING);
  CHECK(grace.update(10000, true) == RecoveryGraceResult::BEEP_DUE);
  CHECK(grace.update(26000, true) == RecoveryGraceResult::BEEP_DUE);
  CHECK(grace.update(30000, true) == RecoveryGraceResult::ELAPSED);

  constexpr uint32_t base = UINT32_MAX - 1000U;
  grace.begin(base);
  CHECK(grace.update(base, true) == RecoveryGraceResult::BEEP_DUE);
  CHECK(grace.update(base + 4999U, true) == RecoveryGraceResult::HOLDING);
  CHECK(grace.update(base + 5000U, true) == RecoveryGraceResult::BEEP_DUE);
  CHECK(grace.update(base + RECOVERY_ENTRY_GRACE_MS, true) ==
        RecoveryGraceResult::ELAPSED);
}

void p54_recovery_intent_round_trip_corruption_and_clear() {
  resetHostPersistence();
  CHECK(saveRecoveryIntent(RecoveryOperation::FACTORY_RESET));
  CHECK(recoveryIntentRecordPresent());
  RecoveryIntent intent;
  CHECK(loadRecoveryIntent(intent));
  CHECK(intent.operation ==
        static_cast<uint8_t>(RecoveryOperation::FACTORY_RESET));
  CHECK(persistence_host::corrupt(RECOVERY_NAMESPACE, RECOVERY_INTENT_KEY,
                                  offsetof(RecoveryIntent, checksum)));
  CHECK(!loadRecoveryIntent(intent));
  CHECK(recoveryIntentRecordPresent());
  CHECK(clearRecoveryIntent());
  CHECK(!recoveryIntentRecordPresent());

  persistence_host::failNextWrite = true;
  CHECK(!saveRecoveryIntent(RecoveryOperation::NETWORK_ACCESS_RESET));
}

void p55_network_access_reset_preserves_non_network_settings() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  settings.runtime.goalWeightDg = 410;
  strcpy(settings.preferredScaleMac, "AA:BB:CC:DD:EE:FF");
  strcpy(settings.preferredScaleName, "Lunar");
  settings.staConfigured = true;
  settings.staOpen = false;
  settings.staWifiSleep = true;
  strcpy(settings.staSsid, "CafeLAN");
  strcpy(settings.staPassword, "CafePass1");
  settings.staIpMode = static_cast<uint8_t>(StaIpMode::STATIC);
  settings.staIp[0] = 192;
  settings.staIp[1] = 168;
  settings.staIp[2] = 10;
  settings.staIp[3] = 50;
  settings.staNetmask[0] = 255;
  settings.staNetmask[1] = 255;
  settings.staNetmask[2] = 255;
  settings.staGateway[0] = 192;
  settings.staGateway[1] = 168;
  settings.staGateway[2] = 10;
  settings.staGateway[3] = 1;
  settings.staDns1[0] = 1;
  settings.staDns1[1] = 1;
  settings.staDns1[2] = 1;
  settings.staDns1[3] = 1;
  settings.lkgValid = true;
  settings.lkgOpen = false;
  strcpy(settings.lkgSsid, "OldCafeLAN");
  strcpy(settings.lkgPassword, "OldCafe1");
  settings.lkgIpMode = static_cast<uint8_t>(StaIpMode::DHCP);
  CHECK(setDevicePassword(settings, "NewAccess1"));
  finalizePersistedSettings(settings);
  CHECK(savePersistedSettings(settings));

  PersistedSettings reset;
  CHECK(resetPersistedNetworkAccess(reset));
  CHECK(!reset.staConfigured);
  CHECK(!reset.lkgValid);
  CHECK(reset.staWifiSleep);
  CHECK(reset.staIpMode == static_cast<uint8_t>(StaIpMode::DHCP));
  CHECK(passwordIsFactoryDefault(reset));
  CHECK(reset.runtime.goalWeightDg == 410);
  CHECK(strcmp(reset.preferredScaleMac, "AA:BB:CC:DD:EE:FF") == 0);
  CHECK(strcmp(reset.preferredScaleName, "Lunar") == 0);
}

void p56_shot_log_stale_slot_and_foreign_schema_rejected() {
  ShotLogStore current = {};
  resetShotLogStore(current);
  current.header.count = 1;
  current.header.writeIndex = 1;
  current.header.nextRecordId = 2;
  current.records[0].id = 1;
  current.records[0].bootId = 4;
  current.records[0].goalWeightDg = 360;
  current.records[0].actualWeightCg = 3600;
  current.records[0].actualWeightSource =
      static_cast<uint8_t>(ActualWeightSource::POST_DRIP);
  strcpy(current.records[0].presetName, "Double");
  finalizeShotLogStore(current);
  CHECK(current.header.schemaVersion == SHOT_LOG_SCHEMA_VERSION);
  CHECK(current.records[0].goalWeightDg == 360);
  CHECK(strcmp(current.records[0].presetName, "Double") == 0);

  // A corrupted checksum makes the slot invalid even with intact records.
  ShotLogStore corrupt = current;
  corrupt.header.checksum ^= 1;
  CHECK(!validShotLogStore(corrupt));

  // Unknown schemas are rejected even with an intact record CRC.
  ShotLogStore foreign = current;
  foreign.header.schemaVersion = 31;
  foreign.header.checksum = 0;
  foreign.header.checksum = shotLogChecksum(foreign);
  CHECK(!validShotLogStore(foreign));
  foreign.header.schemaVersion = 0;  // The 1.0 epoch.
  foreign.header.checksum = 0;
  foreign.header.checksum = shotLogChecksum(foreign);
  CHECK(!validShotLogStore(foreign));

  // The stale generation loses to the newer slot.
  ShotLogStore stale = current;
  resetShotLogStore(stale);
  stale.header.generation = current.header.generation - 1;
  CHECK(secondRevisionIsNewer(stale.header.generation,
                              current.header.generation));
}

void p58_reset_all_durable_stores_and_mid_fail_keeps_settings() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  settings.runtime.goalWeightDg = 410;
  finalizePersistedSettings(settings);
  CHECK(savePersistedSettings(settings));

  ShotLog log;
  CHECK(log.load());
  ShotLogRecord record = {};
  record.durationDs = 250;
  record.goalWeightDg = 360;
  record.actualWeightCg = 3600;
  CHECK(log.append(record));

  HistoryLog history;
  CHECK(history.load());
  HistoryRecord activation = {};
  activation.durationDs = 250;
  activation.type = static_cast<uint8_t>(HistoryType::SHOT);
  activation.flags = HISTORY_FLAG_WALL_TIME;
  activation.endedAtUnixSec = 1700000000;
  activation.endedAtLocalSec = 1700000000;
  CHECK(history.append(activation));


  LastShotStore lastShot;
  CHECK(lastShot.load());
  PersistedLastShot shot = {};
  shot.valid = true;
  shot.cycleId = 3;
  CHECK(lastShot.persist(shot));

  BleScanPersistedSettings ble;
  ble.scanIntensity = static_cast<uint8_t>(BleScanIntensity::RELAXED);
  CHECK(saveBleScanSettings(ble));
  CHECK(saveQuickStart(QuickStartRecord{}));
  BbwLearningRecord learning;
  CHECK(saveBbwLearning(learning));
  uint32_t rejectedAccount = 5;
  CHECK(saveSettingsBlob(NvsSubsystem::SETTINGS, LA_MARZOCCO_REJECTED_KEY, rejectedAccount));
  GbsIdentity grinder;
  grinder.paired = 1;
  CHECK(saveGbsIdentity(grinder));
  LaMarzoccoBleRecord machine;
  strcpy(machine.serial, "MR001234");
  strcpy(machine.token, "token");
  CHECK(saveLaMarzoccoBle(machine) && loadLaMarzoccoBle(machine) == SettingsBlobLoad::LOADED);

  WifiUsualAp usual;
  strcpy(usual.ssid, "Home");
  usual.channel = 3;
  CHECK(saveWifiUsualAp(usual) && loadWifiUsualAp().channel == 3);

  CHECK(resetAllDurableStores(settings, ble, log, history, lastShot));
  CHECK(loadWifiUsualAp().channel == 0);
  CHECK(loadLaMarzoccoBle(machine) == SettingsBlobLoad::MISSING && machine.token[0] == '\0');
  // The Mahlkönig pairing goes with a factory reset.
  CHECK(loadGbsIdentity(grinder) == SettingsBlobLoad::MISSING && !grinder.paired);
  CHECK(loadSettingsBlob(NvsSubsystem::SETTINGS, LA_MARZOCCO_REJECTED_KEY, rejectedAccount,
                         [](uint32_t) { return true; }) == SettingsBlobLoad::MISSING);
  CHECK(verifyFactorySettings(settings));
  // Without its record the next boot quick starts every factory preset, and
  // drip learning starts with an empty memory.
  QuickStartRecord quickStart;
  CHECK(!loadQuickStart(quickStart));
  CHECK(loadBbwLearning(learning) == SettingsBlobLoad::MISSING);
  CHECK(bootQuickStart(quickStart, false, settings.presets, nullptr));
  CHECK(log.count() == 0);
  CHECK(history.count() == 0);
  CHECK(!lastShot.get().valid);
  CHECK(ble.enabled == 1);
  CHECK(ble.scanIntensity ==
        static_cast<uint8_t>(BleScanIntensity::BALANCED));
  BleScanPersistedSettings onDisk;
  CHECK(readLatestBleScanSettings(onDisk));
  CHECK(verifyFactoryBleScanSettings(onDisk));

  settings.runtime.goalWeightDg = 400;
  finalizePersistedSettings(settings);
  CHECK(savePersistedSettings(settings));
  CHECK(log.append(record));
  ShotLog::setHostSaveSucceeds(false);
  CHECK(!resetAllDurableStores(settings, ble, log, history, lastShot));
  ShotLog::setHostSaveSucceeds(true);
  PersistedSettings loaded;
  CHECK(loadPersistedSettings(loaded));
  CHECK(loaded.runtime.goalWeightDg == 400);
  ShotLog reloaded;
  CHECK(reloaded.load());
  // A failed clear keeps the last-good slot: the dual-slot flip never erases
  // the only durable copy.
  CHECK(reloaded.count() == 1);
}

void p59_deferred_shot_log_append_writes_only_on_flush() {
  resetHostPersistence();
  ShotLog log;
  CHECK(log.load());
  ShotLogRecord record = {};
  record.durationDs = 250;
  record.goalWeightDg = 360;
  CHECK(log.append(record, false));
  CHECK(log.dirty());
  CHECK(log.count() == 1);
  // Nothing reached the durable slots yet: a fresh reader still sees empty.
  ShotLog reader;
  CHECK(reader.load());
  CHECK(reader.count() == 0);
  CHECK(log.flush());
  CHECK(!log.dirty());
  CHECK(reader.load());
  CHECK(reader.count() == 1);
}

void p60_factory_intent_survives_failed_store_reset() {
  resetHostPersistence();
  CHECK(saveRecoveryIntent(RecoveryOperation::FACTORY_RESET));
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  settings.runtime.goalWeightDg = 410;
  finalizePersistedSettings(settings);
  CHECK(savePersistedSettings(settings));
  ShotLog log;
  CHECK(log.load());
  HistoryLog history;
  CHECK(history.load());
  LastShotStore lastShot;
  CHECK(lastShot.load());
  BleScanPersistedSettings ble;
  ShotLog::setHostSaveSucceeds(false);
  CHECK(!resetAllDurableStores(settings, ble, log, history, lastShot));
  ShotLog::setHostSaveSucceeds(true);
  RecoveryIntent intent;
  CHECK(loadRecoveryIntent(intent));
  CHECK(intent.operation ==
        static_cast<uint8_t>(RecoveryOperation::FACTORY_RESET));
}

void p67_ensure_recovery_intent_skips_rewrite_when_valid() {
  resetHostPersistence();
  CHECK(saveRecoveryIntent(RecoveryOperation::FACTORY_RESET));
  persistence_host::failNextWrite = true;
  CHECK(ensureRecoveryIntent(RecoveryOperation::FACTORY_RESET));
  CHECK(recoveryIntentMatches(RecoveryOperation::FACTORY_RESET));
  CHECK(!ensureRecoveryIntent(RecoveryOperation::NETWORK_ACCESS_RESET));
  RecoveryIntent intent;
  CHECK(inspectPendingRecovery(intent) == PendingRecoveryKind::VALID);
  CHECK(intent.operation ==
        static_cast<uint8_t>(RecoveryOperation::FACTORY_RESET));
}

void p68_malformed_recovery_intent_is_abandoned() {
  resetHostPersistence();
  CHECK(saveRecoveryIntent(RecoveryOperation::FACTORY_RESET));
  CHECK(persistence_host::corrupt(RECOVERY_NAMESPACE, RECOVERY_INTENT_KEY,
                                  offsetof(RecoveryIntent, checksum)));
  RecoveryIntent intent;
  CHECK(inspectPendingRecovery(intent) == PendingRecoveryKind::MALFORMED);
  CHECK(abandonRecoveryIntent());
  CHECK(inspectPendingRecovery(intent) == PendingRecoveryKind::NONE);
  CHECK(!recoveryIntentRecordPresent());
}

void p69_history_log_round_trip_eviction_and_paging() {
  resetHostPersistence();
  CHECK(sizeof(HistoryRecord) == 16);
  CHECK(offsetof(HistoryStore, marks) == 16024);
  CHECK(sizeof(HistoryStore) == 16104);
  CHECK(sizeof(HistoryStore) % 4 == 0);
  CHECK(sizeof(HistoryStore) <= HISTORY_FLASH_SLOT_BYTES);
  CHECK(HISTORY_FLASH_SLOT_COUNT * HISTORY_FLASH_SLOT_BYTES == 0x8000);
  CHECK(historyClampPageLimit(0) == 1);
  CHECK(historyClampPageLimit(1000) == HISTORY_PAGE_MAX);
  CHECK(historyTypeFromCycle(true, 30000, DEFAULT_BBW_PROTECTION_MS) ==
        HistoryType::RINSE);
  CHECK(historyTypeFromCycle(false, DEFAULT_BBW_PROTECTION_MS,
                            DEFAULT_BBW_PROTECTION_MS) == HistoryType::OTHER);
  CHECK(historyTypeFromCycle(false, DEFAULT_BBW_PROTECTION_MS + 1,
                            DEFAULT_BBW_PROTECTION_MS) == HistoryType::SHOT);
  CHECK(strcmp(historyTypeName(HistoryType::SHOT), "shot") == 0);
  CHECK(strcmp(historyTypeName(HistoryType::RINSE), "rinse") == 0);
  CHECK(strcmp(historyTypeName(HistoryType::OTHER), "other") == 0);
  CHECK(strcmp(historyTypeName(HistoryType::POWER_ON), "power_on") == 0);
  CHECK(strcmp(historyTypeName(HistoryType::BACKFLUSH), "backflush") == 0);
  CHECK(strcmp(historyTypeName(HistoryType::CLEANING), "cleaning") == 0);
  CHECK(strcmp(historyTypeName(static_cast<HistoryType>(255)), "unknown") == 0);
  CHECK(strcmp(historyTypeName(HistoryType::NO_SCALE_GUARD_ABORTED),
               "no_scale_guard_aborted") == 0);

  HistoryLog log;
  CHECK(log.load());
  CHECK(log.count() == 0);
  HistoryRecord record = {};
  record.type = static_cast<uint8_t>(HistoryType::SHOT);
  record.flags = HISTORY_FLAG_WALL_TIME;
  record.endedAtUnixSec = 1700000000;
  record.endedAtLocalSec = 1700003600;
  record.durationDs = 281;
  CHECK(log.append(record, false));
  record.durationDs = 62;
  record.type = static_cast<uint8_t>(HistoryType::OTHER);
  CHECK(log.append(record, false));
  record.durationDs = 40;
  record.type = static_cast<uint8_t>(HistoryType::BACKFLUSH);
  CHECK(log.append(record, false));
  CHECK(log.dirty());
  CHECK(log.flush());
  CHECK(!log.dirty());
  // The 16024-byte history store fills its 16 KiB slot: the erase is the slot.
  CHECK(HistoryLog::kEraseBytes == HISTORY_FLASH_SLOT_BYTES);
  CHECK(HistoryLog::hostEraseBytes() == HISTORY_FLASH_SLOT_BYTES);

  HistoryLog reloaded;
  CHECK(reloaded.load());
  CHECK(reloaded.count() == 3);
  HistoryPage page;
  reloaded.copyPage(page, 0, HISTORY_PAGE_DEFAULT, ShotLogSortDir::Desc);
  CHECK(page.total == 3 && page.count == 3 && !page.hasMore);
  CHECK(page.records[0].type == static_cast<uint8_t>(HistoryType::BACKFLUSH));
  CHECK(page.records[2].durationDs == 281);
  CHECK(page.records[0].id == 3 && page.records[2].id == 1);
  reloaded.copyPage(page, 0, HISTORY_PAGE_DEFAULT, ShotLogSortDir::Asc);
  CHECK(page.records[0].id == 1 && page.records[2].id == 3);
  reloaded.copyPage(page, 1, 1, ShotLogSortDir::Desc);
  CHECK(page.total == 3 && page.count == 1 && page.hasMore);
  CHECK(page.records[0].id == 2);
  // A type filter pages and counts its matches only, in either order.
  const uint8_t shotOrFlush = (1U << static_cast<uint8_t>(HistoryType::SHOT)) |
                              (1U << static_cast<uint8_t>(HistoryType::BACKFLUSH));
  reloaded.copyPage(page, 0, 1, ShotLogSortDir::Desc, shotOrFlush);
  CHECK(page.total == 2 && page.count == 1 && page.hasMore && page.records[0].id == 3);
  reloaded.copyPage(page, 1, 1, ShotLogSortDir::Desc, shotOrFlush);
  CHECK(page.total == 2 && page.start == 1 && page.count == 1 && !page.hasMore &&
        page.records[0].id == 1);
  reloaded.copyPage(page, 0, HISTORY_PAGE_DEFAULT, ShotLogSortDir::Asc, shotOrFlush);
  CHECK(page.count == 2 && page.records[0].id == 1 && page.records[1].id == 3);
  reloaded.copyPage(page, 5, 1, ShotLogSortDir::Desc,
                    1U << static_cast<uint8_t>(HistoryType::RINSE));
  CHECK(page.total == 0 && page.start == 0 && page.count == 0 && !page.hasMore);

  CHECK(reloaded.removeById(2));
  CHECK(reloaded.findNewestById(2) == nullptr);
  CHECK(reloaded.count() == 2);
  HistoryLog afterDelete;
  CHECK(afterDelete.load());
  CHECK(afterDelete.count() == 2);
  CHECK(!afterDelete.removeById(2));

  CHECK(reloaded.clear());
  HistoryLog emptied;
  CHECK(emptied.load());
  CHECK(emptied.count() == 0);

  // Ring eviction: capacity keeps the newest HISTORY_CAPACITY activations.
  record.type = static_cast<uint8_t>(HistoryType::SHOT);
  for (uint32_t i = 0; i < HISTORY_CAPACITY + 3; ++i) {
    record.durationDs = static_cast<uint16_t>(100 + i);
    CHECK(emptied.append(record, false));
  }
  CHECK(emptied.count() == HISTORY_CAPACITY);
  CHECK(emptied.flush());
  HistoryLog evicted;
  CHECK(evicted.load());
  CHECK(evicted.count() == HISTORY_CAPACITY);
  CHECK(evicted.nextRecordId() == HISTORY_CAPACITY + 4);
  evicted.copyPage(page, 0, 1, ShotLogSortDir::Desc);
  CHECK(page.records[0].durationDs == 100 + HISTORY_CAPACITY + 2);
  evicted.copyPage(page, 0, 1, ShotLogSortDir::Asc);
  CHECK(page.records[0].durationDs == 103);
}

// The record index deltas (sendRecordsIndex) need both stores listed strictly
// id-descending, through the copies the index reads, after every mutation.
void p69b_record_index_copies_stay_strictly_id_descending() {
  resetHostPersistence();
  static ShotLog shots;
  static ShotLogRecord rows[SHOT_LOG_CAPACITY];
  HistoryLog history;
  HistoryPage page;
  auto shotsDescending = [&](size_t expected) {
    const size_t count = shots.copyNewestFirst(rows, SHOT_LOG_CAPACITY);
    bool ok = count == expected && count == shots.count();
    for (size_t n = 1; ok && n < count; ++n) ok = rows[n].id < rows[n - 1].id;
    return ok;
  };
  size_t pages = 0;
  auto historyDescending = [&](size_t expected) {
    size_t listed = 0;
    uint32_t previous = 0;
    bool ok = true;
    for (pages = 1;; ++pages) {
      history.copyPage(page, listed, HISTORY_PAGE_MAX, ShotLogSortDir::Desc, 0);
      for (size_t n = 0; n < page.count; ++n, ++listed) {
        ok = ok && (listed == 0 || page.records[n].id < previous);
        previous = page.records[n].id;
      }
      if (!page.hasMore || !page.count) break;
    }
    return ok && listed == expected && listed == history.count();
  };
  CHECK(shots.load() && history.load());
  ShotLogRecord shot = {};
  HistoryRecord activation = {};
  for (int i = 0; i < 5; ++i) CHECK(shots.append(shot, false) && history.append(activation, false));
  CHECK(shotsDescending(5) && historyDescending(5));
  CHECK(shots.updateRating({3, 4}, false) && shotsDescending(5));
  CHECK(shots.removeById(3, false) && history.removeById(3, false));
  CHECK(shotsDescending(4) && historyDescending(4));
  // Past capacity the ring overwrites its oldest and wraps its write index.
  for (size_t i = 0; i < SHOT_LOG_CAPACITY + 7; ++i)
    CHECK(shots.append(shot, false) && history.append(activation, false));
  CHECK(shotsDescending(SHOT_LOG_CAPACITY) && historyDescending(HISTORY_CAPACITY) && pages > 1);
  // A middle removal on the wrapped ring compacts it before the memmove.
  CHECK(shots.removeById(500, false) && history.removeById(500, false));
  CHECK(shotsDescending(SHOT_LOG_CAPACITY - 1) && historyDescending(HISTORY_CAPACITY - 1));
  CHECK(shots.flush() && history.flush() && shots.load() && history.load());
  CHECK(shotsDescending(SHOT_LOG_CAPACITY - 1) && historyDescending(HISTORY_CAPACITY - 1));
  // Clear restarts ids at 1; the new contents still list strictly descending.
  CHECK(shots.clear(false) && history.clear(false));
  for (int i = 0; i < 3; ++i) CHECK(shots.append(shot, false) && history.append(activation, false));
  CHECK(shotsDescending(3) && rows[0].id == 3 && historyDescending(3) && page.records[0].id == 3);
}

void p71_nvs_capacity_budget_keeps_compaction_margin() {
  constexpr size_t pageEntries = 126;
  constexpr size_t conservativeEntries =
      (EXPECTED_NVS_PARTITION_BYTES / 4096U - 2U) * pageEntries;
  constexpr size_t settingsEntries =
      2U * nvsBlobRequiredEntries(PERSISTED_SETTINGS_NVS_BUDGET);
  // The shot log and activation history moved to dedicated flash partitions;
  // the last-shot record is the remaining history blob in NVS.
  constexpr size_t lastShotEntries = nvsBlobRequiredEntries(sizeof(LastShotBlob));
  constexpr size_t remainingRecords = lastShotEntries + 6U + 3U + 24U + 32U;
  constexpr size_t applicationEntries = settingsEntries + remainingRecords;
  CHECK(EXPECTED_NVS_PARTITION_BYTES == 0x65000U);
  CHECK(settingsEntries == 260U);
  CHECK(lastShotEntries == 14U);
  CHECK(applicationEntries == 339U);
  CHECK(conservativeEntries == 12474U);
  CHECK(conservativeEntries - applicationEntries == 12135U);
}

void p72_factory_intent_recovers_only_from_nvs_no_space() {
  resetHostPersistence();
  ShotLog log;
  LastShotStore lastShot;
  CHECK(log.load());
  CHECK(lastShot.load());
  ShotLogRecord record = {};
  record.durationDs = 250;
  record.goalWeightDg = 360;
  CHECK(log.append(record));
  PersistedLastShot shot = {};
  shot.valid = true;
  shot.cycleId = 9;
  CHECK(lastShot.persist(shot));

  persistence_host::failNextWrite = true;
  persistence_host::failNextWriteError = HOST_NVS_NOT_ENOUGH_SPACE;
  unsigned releases = 0;
  CHECK(ensureFactoryResetIntent([&]() {
    ++releases;
    return releaseNvsSpaceForFactoryReset(lastShot);
  }));
  CHECK(releases == 1U);
  CHECK(recoveryIntentMatches(RecoveryOperation::FACTORY_RESET));
  CHECK(persistence_host::records.count("lastshot/record") == 0);

  const NvsDiagnosticSnapshot nvs = captureNvsDiagnostics();
  CHECK(nvs.failureCount == 1U);
  CHECK(nvs.lastFailure.present);
  CHECK(nvs.lastFailure.subsystem == NvsSubsystem::RECOVERY_INTENT);
  CHECK(nvs.lastFailure.operation == NvsOperation::WRITE_BLOB);
  CHECK(nvs.lastFailure.errorCode == HOST_NVS_NOT_ENOUGH_SPACE);
  CHECK(nvs.lastFailure.requiredEntries ==
        nvsBlobRequiredEntries(sizeof(RecoveryIntent)));
}

void p73_factory_intent_does_not_free_data_for_other_failures() {
  resetHostPersistence();
  unsigned releases = 0;
  persistence_host::failNextWrite = true;
  CHECK(!ensureFactoryResetIntent([&]() {
    ++releases;
    return true;
  }));
  CHECK(releases == 0U);

  resetHostPersistence();
  releases = 0;
  persistence_host::corruptNextWrite = true;
  CHECK(!ensureFactoryResetIntent([&]() {
    ++releases;
    return true;
  }));
  CHECK(releases == 0U);

  resetHostPersistence();
  releases = 0;
  g_hostFlashIoMutexAvailable = false;
  CHECK(!ensureFactoryResetIntent([&]() {
    ++releases;
    return true;
  }));
  CHECK(releases == 0U);
  g_hostFlashIoMutexAvailable = true;
}

void p74_factory_intent_second_failure_keeps_settings() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  settings.runtime.goalWeightDg = 400;
  finalizePersistedSettings(settings);
  CHECK(savePersistedSettings(settings));

  persistence_host::failNextWrite = true;
  persistence_host::failNextWriteError = HOST_NVS_NOT_ENOUGH_SPACE;
  unsigned releases = 0;
  CHECK(!ensureFactoryResetIntent([&]() {
    ++releases;
    persistence_host::failNextWrite = true;
    persistence_host::failNextWriteError = HOST_NVS_ERROR;
    return true;
  }));
  CHECK(releases == 1U);
  PersistedSettings loaded;
  CHECK(loadPersistedSettings(loaded));
  CHECK(loaded.runtime.goalWeightDg == 400);
  RecoveryIntent intent;
  CHECK(inspectPendingRecovery(intent) == PendingRecoveryKind::NONE);
}

void p63_flash_io_lock_fails_closed_without_mutex() {
  resetHostPersistence();
  const uint32_t before = flashIoLockTimeouts();
  g_hostFlashIoMutexAvailable = false;
  CHECK(!tryLockFlashIo());
  CHECK(!lockFlashIo());
  CHECK(flashIoLockTimeouts() == before + 2);
  g_hostFlashIoMutexAvailable = true;
  CHECK(tryLockFlashIo());
  unlockFlashIo();
  CHECK(FLASH_IO_LOCK_TIMEOUT_MS == 3000);
}

void p85_schema1_is_strict_and_la_marzocco_defaults_round_trip() {
  CHECK(validDeviceName(DEFAULT_DEVICE_NAME));
  CHECK(strcmp(DEFAULT_DEVICE_NAME, "openbrewbyweight") == 0);
  CHECK(validDeviceName("Cafe Bar 2"));
  CHECK(!validDeviceName(""));
  CHECK(!validDeviceName(" leading"));
  CHECK(!validDeviceName("trailing-"));
  CHECK(!validDeviceName("bad_underscore"));
  char host[DEVICE_NAME_CAPACITY];
  CHECK(deviceNameToMdnsHost(host, sizeof(host), "Cafe Bar 2") == 10);
  CHECK(strcmp(host, "cafe-bar-2") == 0);
  CHECK(deviceNameToMdnsHost(host, sizeof(host), DEFAULT_DEVICE_NAME) == 16);
  CHECK(strcmp(host, "openbrewbyweight") == 0);
  CHECK(deviceNameToMdnsHost(host, sizeof(host), "A--  B") == 3);
  CHECK(strcmp(host, "a-b") == 0);
  CHECK(deviceNameToInstanceLabel(host, sizeof(host), "open brew by weight") == 19);
  CHECK(strcmp(host, "Open Brew By Weight") == 0);
  CHECK(deviceNameToInstanceLabel(host, sizeof(host), "cafe bar 2") == 10);
  CHECK(strcmp(host, "Cafe Bar 2") == 0);
  CHECK(deviceNameToInstanceLabel(host, sizeof(host), "down-stairs-espresso") == 20);
  CHECK(strcmp(host, "Down Stairs Espresso") == 0);
  CHECK(deviceNameToInstanceLabel(host, sizeof(host), "A--  B") == 3);
  CHECK(strcmp(host, "A B") == 0);

  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  CHECK(settings.laMarzocco.options == LA_MARZOCCO_DEFAULT_OPTIONS);
  CHECK(settings.laMarzocco.scaleOptions == LA_MARZOCCO_KNOWN_SCALE_OPTIONS);
  CHECK(settings.laMarzocco.connectionType == 0);

  // A CRC-corrupt record must be rejected, never repaired.
  std::vector<uint8_t> blob = settingsBlob(settings);
  blob[SETTINGS_BLOB_HEADER_BYTES + 8U] ^= 1U;
  putSettingsBlob(SETTINGS_SLOT_A, blob);
  PersistedSettings migrated;
  CHECK(!loadPersistedSettings(migrated));
  settings.laMarzocco.connectionType = 0;
  settingsSchemaWritesAdmitted.store(false);
  const auto trialRecords = persistence_host::records;
  CHECK(!savePersistedSettings(settings));
  CHECK(!resetPersistedSettingsToFactory(settings));
  CHECK(persistence_host::records == trialRecords);
  settingsSchemaWritesAdmitted.store(true);

  // A schema-1 sized record of another layout never loads.
  uint8_t oldBlob[3055] = {};
  persistence_host::putRaw(SETTINGS_NAMESPACE, SETTINGS_SLOT_A, oldBlob,
                           sizeof(oldBlob));
  PersistedSettings rejected;
  CHECK(!loadPersistedSettings(rejected));

  // An intact blob is accepted without conversion.
  putSettingsBlob(SETTINGS_SLOT_B, settingsBlob(settings));
  PersistedSettings loaded;
  CHECK(loadPersistedSettings(loaded));
  CHECK(loaded.laMarzocco.scaleOptions == settings.laMarzocco.scaleOptions);
  CHECK(loaded.laMarzocco.options == settings.laMarzocco.options);
  CHECK(strcmp(loaded.laMarzocco.username, settings.laMarzocco.username) == 0);
  // A corrupted CRC stays invalid.
  blob = settingsBlob(settings);
  blob.back() ^= 0xffU;
  putSettingsBlob(SETTINGS_SLOT_B, blob);
  CHECK(!loadPersistedSettings(rejected));

  strcpy(settings.laMarzocco.username, "barista@example.com");
  strcpy(settings.laMarzocco.password, "correct horse battery staple");
  memset(settings.laMarzocco.installationPrivateKey, 0x5a,
         sizeof(settings.laMarzocco.installationPrivateKey));
  strcpy(settings.laMarzocco.selectedSerial, "MR123456");
  strcpy(settings.laMarzocco.selectedName, "Kitchen Micra");
  settings.laMarzocco.accountConfigured = true;
  settings.laMarzocco.connectionType = static_cast<uint8_t>(LaMarzoccoConnectionType::API);
  setLaMarzoccoOptions(settings.laMarzocco, true, true, true,
                              false, false, 0, false, false, false);
  strcpy(settings.deviceName, "Cafe Bar 2");
  settings.presets.presets[0].laMarzoccoBrewTargetDeciC = 935;
  CHECK(savePersistedSettings(settings));
  CHECK(loadPersistedSettings(settings));
  CHECK(settings.laMarzocco.options ==
        (LA_MARZOCCO_APPLY_MACHINE_SETTINGS | LA_MARZOCCO_OBSERVE_STATE |
         LA_MARZOCCO_RECOGNIZE_WAKE));
  CHECK(settings.laMarzocco.accountConfigured);
  CHECK(settings.laMarzocco.connectionType == static_cast<uint8_t>(LaMarzoccoConnectionType::API));
  CHECK(strcmp(settings.laMarzocco.username, "barista@example.com") == 0);
  CHECK(strcmp(settings.laMarzocco.selectedSerial, "MR123456") == 0);
  CHECK(settings.presets.presets[0].laMarzoccoBrewTargetDeciC == 935);
  CHECK(strcmp(settings.deviceName, "Cafe Bar 2") == 0);
  // The standby rules round-trip; a delay this image does not offer falls
  // back to its default and keeps the account.
  CHECK(!settings.laMarzocco.standbyAfterShot && !settings.laMarzocco.standbyWhenIdle &&
        settings.laMarzocco.standbyAfterShotMinutes == 15 &&
        settings.laMarzocco.standbyIdleMinutes == 60);
  settings.laMarzocco.standbyAfterShot = true;
  settings.laMarzocco.standbyAfterShotMinutes = 5;
  settings.laMarzocco.standbyWhenIdle = true;
  settings.laMarzocco.standbyIdleMinutes = 180;
  CHECK(savePersistedSettings(settings));
  CHECK(loadPersistedSettings(settings));
  CHECK(settings.laMarzocco.standbyAfterShot && settings.laMarzocco.standbyAfterShotMinutes == 5 &&
        settings.laMarzocco.standbyWhenIdle && settings.laMarzocco.standbyIdleMinutes == 180);
  {
    PersistedSettings odd = settings;
    odd.laMarzocco.standbyIdleMinutes = 7;
    CHECK(repairPersistedSettings(odd) && odd.laMarzocco.accountConfigured &&
          odd.laMarzocco.standbyWhenIdle && odd.laMarzocco.standbyIdleMinutes == 60 &&
          odd.laMarzocco.standbyAfterShotMinutes == 5 &&
          strcmp(odd.laMarzocco.selectedSerial, "MR123456") == 0);
  }

  setLaMarzoccoOptions(settings.laMarzocco, false, false, false,
                              true, false, 3, false, false, false);
  CHECK(savePersistedSettings(settings));
  CHECK(loadPersistedSettings(settings));
  CHECK(settings.laMarzocco.options ==
        (LA_MARZOCCO_SHUTDOWN_WITH_SCALE |
         (3U << LA_MARZOCCO_SHUTDOWN_GRACE_SHIFT)));
  disconnectLaMarzocco(settings.laMarzocco);
  CHECK(validLaMarzoccoSettings(settings.laMarzocco));
  CHECK(settings.laMarzocco.options ==
        (LA_MARZOCCO_SHUTDOWN_WITH_SCALE |
         (3U << LA_MARZOCCO_SHUTDOWN_GRACE_SHIFT)));
  CHECK(resetPersistedNetworkAccess(settings));
  CHECK(strcmp(settings.deviceName, "Cafe Bar 2") == 0);

  ShotPresetBank bank = settings.presets;
  mutableShotPreset(bank, bank.activeId)->laMarzoccoBrewTargetDeciC = 947;
  mutableShotPreset(bank, bank.activeId)->laMarzoccoSteamEnabled = false;
  mutableShotPreset(bank, bank.activeId)->laMarzoccoSteamLevel = 1;
  uint8_t duplicateId = 0;
  CHECK(duplicateShotPreset(bank, bank.activeId, duplicateId));
  CHECK(findShotPreset(bank, duplicateId)->laMarzoccoBrewTargetDeciC == 947);
  CHECK(!findShotPreset(bank, duplicateId)->laMarzoccoSteamEnabled);
  CHECK(findShotPreset(bank, duplicateId)->laMarzoccoSteamLevel == 1);
  uint8_t createdId = 0;
  CHECK(createUntitledShotPreset(bank, createdId));
  CHECK(findShotPreset(bank, createdId)->laMarzoccoBrewTargetDeciC == 910);
  CHECK(findShotPreset(bank, createdId)->laMarzoccoSteamEnabled);
  CHECK(findShotPreset(bank, createdId)->laMarzoccoSteamLevel == 3);
  settings.presets = bank;
  CHECK(savePersistedSettings(settings));
  CHECK(loadPersistedSettings(settings));
  CHECK(!findShotPreset(settings.presets, duplicateId)->laMarzoccoSteamEnabled);
  CHECK(findShotPreset(settings.presets, duplicateId)->laMarzoccoSteamLevel == 1);
  CHECK(resetPersistedSettingsToFactory(settings));
  CHECK(settings.laMarzocco.options == LA_MARZOCCO_DEFAULT_OPTIONS);
  CHECK(settings.laMarzocco.scaleOptions == LA_MARZOCCO_KNOWN_SCALE_OPTIONS);
  CHECK(strcmp(settings.deviceName, DEFAULT_DEVICE_NAME) == 0);
  CHECK(settings.presets.presets[0].laMarzoccoBrewTargetDeciC == 910);
  CHECK(settings.presets.presets[0].laMarzoccoSteamEnabled);
  CHECK(settings.presets.presets[0].laMarzoccoSteamLevel == 3);
}

struct TestCase {
  const char *id;
  void (*function)();
};

void p86_timezone_preference_and_durable_initialization() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  CHECK(settings.runtime.timezoneAutomatic == 1);
  CHECK(!durableTimezoneSaved().load());
  strcpy(settings.runtime.timezoneId, "America/Santiago");
  settings.runtime.timezoneSource = 1;
  settings.runtime.timezoneAutomatic = 0;
  persistence_host::failNextWrite = true;
  CHECK(!savePersistedSettings(settings));
  CHECK(!durableTimezoneSaved().load());
  persistence_host::corruptNextWrite = true;
  CHECK(!savePersistedSettings(settings));
  CHECK(!durableTimezoneSaved().load());
  CHECK(savePersistedSettings(settings));
  CHECK(durableTimezoneSaved().load());
  resetDurableStorageRevision();
  PersistedSettings loaded;
  CHECK(loadPersistedSettings(loaded));
  CHECK(durableTimezoneSaved().load());
  CHECK(loaded.runtime.timezoneAutomatic == 0);
  settings.runtime.timezoneAutomatic = 1;
  CHECK(savePersistedSettings(settings));
  CHECK(loadPersistedSettings(loaded));
  CHECK(loaded.runtime.timezoneAutomatic == 1);

  settings.runtime.ntpSyncEnabled = false;
  CHECK(savePersistedSettings(settings));
  CHECK(loadPersistedSettings(loaded));
  CHECK(!loaded.runtime.ntpSyncEnabled);
  settings.runtime.ntpSyncEnabled = true;
  CHECK(savePersistedSettings(settings));
  CHECK(loadPersistedSettings(loaded));
  CHECK(loaded.runtime.ntpSyncEnabled);
  settings.runtime.scheduledRestartEnabled = 1;
  settings.runtime.scheduledRestartMinuteOfDay = 1439;
  CHECK(savePersistedSettings(settings));
  CHECK(loadPersistedSettings(loaded));
  CHECK(loaded.runtime.scheduledRestartEnabled == 1 &&
        loaded.runtime.scheduledRestartMinuteOfDay == 1439);
  // Stale tail padding from an older blob must not read as a schedule; only
  // the schedule is repaired, every other setting and Wi-Fi survive.
  for (const auto corrupt : {0, 1}) {
    resetHostPersistence();
    PersistedSettings raw = settings;
    if (corrupt == 0) raw.runtime.scheduledRestartEnabled = 0xA5;
    else raw.runtime.scheduledRestartMinuteOfDay = 24 * 60;
    putSettingsBlob(SETTINGS_SLOT_A, settingsBlob(raw));
    bool repaired = false;
    CHECK(loadPersistedSettings(loaded, &repaired) && repaired);
    CHECK(loaded.runtime.scheduledRestartEnabled == 0 &&
          loaded.runtime.scheduledRestartMinuteOfDay == 720);
    CHECK(loaded.runtime.timezoneAutomatic == 1 && loaded.runtime.ntpSyncEnabled);
    CHECK(loaded.staConfigured == settings.staConfigured &&
          strcmp(loaded.staSsid, settings.staSsid) == 0);
    CHECK(validPersistedSettings(loaded));
  }
  settings.runtime.scheduledRestartEnabled = 0;
  settings.runtime.scheduledRestartMinuteOfDay = 720;

  // An out-of-range preference byte resets the runtime section only; a slot
  // that validates as-is still wins over a repair.
  resetHostPersistence();
  PersistedSettings bad = settings;
  bad.runtime.timezoneAutomatic = 0xA5;
  putSettingsBlob(SETTINGS_SLOT_A, settingsBlob(bad));
  bool repaired = false;
  CHECK(loadPersistedSettings(loaded, &repaired) && repaired);
  CHECK(loaded.runtime.timezoneAutomatic == RuntimeConfig{}.timezoneAutomatic);
  CHECK(strcmp(loaded.devicePassword, settings.devicePassword) == 0);
  CHECK(!durableTimezoneSaved().load());
  PersistedSettings older = settings;
  older.storageRevision = bad.storageRevision - 1;
  putSettingsBlob(SETTINGS_SLOT_B, settingsBlob(older));
  CHECK(loadPersistedSettings(loaded, &repaired) && !repaired);
  CHECK(loaded.storageRevision == older.storageRevision);

  // A damaged blob (CRC mismatch) is still rejected outright.
  resetHostPersistence();
  std::vector<uint8_t> damaged = settingsBlob(bad);
  damaged[SETTINGS_BLOB_HEADER_BYTES + 8U] ^= 1U;
  putSettingsBlob(SETTINGS_SLOT_A, damaged);
  CHECK(!loadPersistedSettings(loaded));
}

void p90_firmware_mode_store_round_trip_and_factory_reset() {
  resetHostPersistence();
  // A fresh controller (no record) starts transparent.
  CHECK(loadFirmwareMode() == FirmwareMode::COMPATIBILITY);
  CHECK(saveFirmwareMode(FirmwareMode::FULL));
  CHECK(loadFirmwareMode() == FirmwareMode::FULL);
  CHECK(saveFirmwareMode(FirmwareMode::COMPATIBILITY));
  CHECK(loadFirmwareMode() == FirmwareMode::COMPATIBILITY);
  CHECK(!saveFirmwareMode(static_cast<FirmwareMode>(0)));
  CHECK(loadFirmwareMode() == FirmwareMode::COMPATIBILITY);
  bool damaged = true;
  CHECK(loadFirmwareMode(&damaged) == FirmwareMode::COMPATIBILITY);
  CHECK(!damaged);
  // An invalid stored byte keeps the relay's limits and says so at boot.
  const uint8_t invalid = 0x7F;
  persistence_host::putRaw(FIRMWARE_MODE_NAMESPACE, FIRMWARE_MODE_KEY, &invalid,
                           sizeof(invalid));
  CHECK(loadFirmwareMode(&damaged) == FirmwareMode::FULL);
  CHECK(damaged);
  // So does a record of the wrong length.
  const uint8_t tooLong[2] = {1, 2};
  persistence_host::putRaw(FIRMWARE_MODE_NAMESPACE, FIRMWARE_MODE_KEY, tooLong, sizeof(tooLong));
  CHECK(loadFirmwareMode() == FirmwareMode::FULL);
  // Factory reset clears the record: the controller is fresh again.
  CHECK(saveFirmwareMode(FirmwareMode::FULL));
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  CHECK(savePersistedSettings(settings));
  ShotLog log;
  CHECK(log.load());
  HistoryLog history;
  CHECK(history.load());
  LastShotStore lastShot;
  CHECK(lastShot.load());
  BleScanPersistedSettings ble;
  CHECK(resetAllDurableStores(settings, ble, log, history, lastShot));
  CHECK(loadFirmwareMode() == FirmwareMode::COMPATIBILITY);
}

void p90b_setup_intent_commits_with_its_wifi() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  CHECK(settings.presets.count > 1);
  const uint8_t presetId = settings.presets.presets[1].id;
  CHECK(settings.presets.activeId != presetId);
  settings.staConfigured = true;
  copyCString(settings.staSsid, sizeof(settings.staSsid), "Cafe");
  copyCString(settings.staPassword, sizeof(settings.staPassword), "espresso1");
  settings.staConfigState = static_cast<uint8_t>(StaConfigState::PENDING);
  CHECK(savePersistedSettings(settings));
  SetupIntent intent;
  intent.presetId = presetId;
  intent.bound = true;
  intent.staCrc = staConfigCrc(settings);
  CHECK(saveSetupIntent(intent));
  // Pending Wi-Fi: undecided, so nothing is applied and the record stays.
  resolveSetupIntent(settings);
  CHECK(loadFirmwareMode() == FirmwareMode::COMPATIBILITY);
  CHECK(loadSetupIntent(intent));
  // Its confirmed Wi-Fi commits both halves (Wi-Fi sleep is not bound).
  settings.staWifiSleep = !settings.staWifiSleep;
  settings.staConfigState = static_cast<uint8_t>(StaConfigState::CONFIRMED);
  CHECK(savePersistedSettings(settings));
  resolveSetupIntent(settings);
  CHECK(loadFirmwareMode() == FirmwareMode::FULL);
  CHECK(!loadSetupIntent(intent));
  PersistedSettings loaded;
  CHECK(loadPersistedSettings(loaded));
  CHECK(loaded.presets.activeId == presetId);
  // A reverted (different) Wi-Fi drops the choice: neither half is applied.
  CHECK(saveFirmwareMode(FirmwareMode::COMPATIBILITY));
  intent.presetId = presetId;
  CHECK(saveSetupIntent(intent));
  copyCString(settings.staSsid, sizeof(settings.staSsid), "Other");
  CHECK(savePersistedSettings(settings));
  resolveSetupIntent(settings);
  CHECK(loadFirmwareMode() == FirmwareMode::COMPATIBILITY);
  CHECK(!loadSetupIntent(intent));
  // Part one of setup saves the choice unbound: boot applies it whatever the
  // Wi-Fi state, a pending (unsaved) network included.
  CHECK(saveFirmwareMode(FirmwareMode::COMPATIBILITY));
  settings.staConfigState = static_cast<uint8_t>(StaConfigState::PENDING);
  CHECK(savePersistedSettings(settings));
  intent = SetupIntent{};
  intent.presetId = presetId;
  CHECK(saveSetupIntent(intent));
  resolveSetupIntent(settings);
  CHECK(loadFirmwareMode() == FirmwareMode::FULL);
  CHECK(!loadSetupIntent(intent));
  // An unbound choice is always applied; factory reset clears it.
  intent.presetId = presetId;
  intent.bound = false;
  CHECK(setupIntentVerdict(intent, settings) == SetupIntentVerdict::APPLY);
  CHECK(saveSetupIntent(intent));
  CHECK(clearFirmwareMode());
  CHECK(!loadSetupIntent(intent));
}

uint32_t curveFuzzState = 0x9E3779B9U;
uint32_t curveFuzzRand() {
  return curveFuzzState = curveFuzzState * 1664525U + 1013904223U;
}

// Deterministic firmware-producible record: monotonic atMs <= 60000,
// non-missing weights, bitmap bits only below count (clean tails).
ShotCurveRecord curveFuzzRecord(uint32_t id) {
  ShotCurveRecord r = emptyShotCurveRecord();
  r.shotId = id;
  const bool truncated = (curveFuzzRand() & 1U) != 0U;
  r.firstDrop.atMs = static_cast<uint16_t>(curveFuzzRand() % 60000U);
  r.firstDrop.weightCg = static_cast<int16_t>(curveFuzzRand() % 30000U);
  r.extended.atMs = static_cast<uint16_t>(curveFuzzRand() % 60000U);
  r.extended.weightCg = static_cast<int16_t>(curveFuzzRand() % 30000U);
  uint32_t at = 0;
  int32_t weight = 0;
  const uint16_t wanted = static_cast<uint16_t>(curveFuzzRand() % 260U);
  for (size_t i = 0; i < wanted; ++i) {
    at += curveFuzzRand() % 700U;
    if (at > 60000U) break;
    int32_t dw = static_cast<int32_t>(curveFuzzRand() % 512U) - 256;
    if (curveFuzzRand() % 16U == 0U) dw = (curveFuzzRand() & 1U) ? 20000 : -20000;
    weight += dw;
    if (weight > 32767) weight -= 40000;
    else if (weight < -32767) weight += 40000;
    const bool split = (curveFuzzRand() & 1U) != 0U;
    const bool held = (curveFuzzRand() & 2U) != 0U;
    (void)appendShotCurvePoint(r, static_cast<int16_t>(weight), at, split, held);
  }
  r.truncated = truncated;  // After the points: a truncated curve takes no more.
  return r;
}

// Boundary deltas: dt 254/255/256 and 128 (byte 0x80 in time position),
// dw +/-127/+/-128, dw -1 (byte 0xFF in weight position), escaped absolutes
// with low bytes 0xFF/0x80, the maximum domain gap, and full int16 swing.
ShotCurveRecord curveBoundaryRecord(uint32_t id) {
  static const uint16_t at[9] = {0, 254, 509, 765, 893, 1404, 1404, 1915, 60000};
  static const int16_t weight[9] = {0, 127, 0, 255, 127, 126, 510, -32767, 32767};
  ShotCurveRecord r = emptyShotCurveRecord();
  r.shotId = id;
  // Two bitmap bytes exercise tail masking (9 % 8 == 1). Index 8 starts a
  // segment; indices 0 and 7 were held.
  for (size_t i = 0; i < 9; ++i)
    (void)appendShotCurvePoint(r, weight[i], at[i], i == 8, i == 0 || i == 7);
  return r;
}

// The curve section of a pool record, encoded and decoded as the pool
// worker and its readers do (the payload alone).
uint8_t curveSection[SHOT_CURVE_SECTION_MAX_BYTES + 8];
bool decodeCurveSection(const uint8_t *section, size_t bytes, uint32_t shotId,
                        ShotCurveRecord &out) {
  return decodeShotCurveSection(shotId, out, bytes, [&](size_t at, void *to, size_t n) {
    if (at + n > bytes) return false;
    memcpy(to, section + at, n);
    return true;
  });
}
bool curveSectionRoundTrip(const ShotCurveRecord &in, ShotCurveRecord &out,
                           size_t *bytes = nullptr) {
  const size_t encoded = encodeShotCurveSection(in, curveSection);
  if (bytes != nullptr) *bytes = encoded;
  return encoded <= SHOT_CURVE_SECTION_MAX_BYTES &&
         decodeCurveSection(curveSection, encoded, in.shotId, out);
}

void p61c_timestamped_capacity_and_dense_sections() {
  ShotCurveSampler sampler;
  sampler.reset(UINT32_MAX - 1000U);
  sampler.latchFirstDrop(sampler.startMs + 1057U, 0.5f);
  CHECK(sampler.firstDrop.atMs == 1057);
  for (uint32_t t = 0; t <= 60000; t += 50)
    sampler.accept(12.34f, sampler.startMs + t);
  CHECK(sampler.count == 1201);
  CHECK(!sampler.truncated);
  CHECK(curvePoint(sampler, 0).atMs == 0 && curvePoint(sampler, 1200).atMs == 60000);
  sampler.accept(12.34f, sampler.startMs + 60000);
  CHECK(sampler.truncated && sampler.count == 1201);
  ShotCurveRecord complete;
  sampler.snapshot(complete, 101);
  complete.truncated = false;
  // A dense curve's section: the delta stream halves the payload.
  static ShotCurveRecord restored;
  size_t bytes = 0;
  CHECK(curveSectionRoundTrip(complete, restored, &bytes) && bytes == 2728);
  CHECK(restored.count == 1201 && !restored.truncated && curvePoint(restored, 1200).atMs == 60000);
  CHECK(restored.firstDrop.atMs == 1057);
  ShotCurveRecord full;
  sampler.snapshot(full, 101);
  CHECK(validShotCurveRecord(full));
  CHECK(curveSectionRoundTrip(full, restored) && restored.truncated);
  char json[SHOT_CURVE_JSON_CAPACITY] = {};
  CHECK(formatShotCurveJsonBody(json, sizeof(json), full));
  CHECK(strstr(json, "\"wTruncated\":true") != nullptr);

  // Genuine repeated weights, duplicate timestamps and healthy slow cadence.
  sampler.reset(0);
  sampler.accept(1, 0);
  sampler.accept(1, 500);
  sampler.accept(1, 500);
  sampler.markBreak();
  sampler.accept(2, 1250);
  CHECK(sampler.count == 4 && curvePoint(sampler, 2).atMs == 500);
  ShotCurveRecord sparse;
  sampler.snapshot(sparse, 1);
  CHECK(!shotCurveBreakBefore(sparse, 1));
  CHECK(shotCurveBreakBefore(sparse, 3));
  sampler.captureEnd(1400, 2);
  sampler.accept(3, 1600);
  CHECK(sampler.count == 4);
  sampler.snapshot(sparse, 1);
  CHECK(settleShotCurveEndWeight(sparse, 3));
  CHECK(curvePoint(sparse, 3).cg == 200 && sparse.ended.weightCg == 300);
}

void p61b_shot_curve_held_and_break_bits_round_trip() {
  ShotCurveRecord current = emptyShotCurveRecord();
  current.shotId = 43;
  for (size_t i = 0; i < 9; ++i)  // Two bitmap bytes: 9 % 8 == 1.
    CHECK(appendShotCurvePoint(current, static_cast<int16_t>(i * 40U),
                               static_cast<uint32_t>(i * 100U), i == 8, i == 2 || i == 3));
  static ShotCurveRecord loaded;
  CHECK(curveSectionRoundTrip(current, loaded));
  CHECK(loaded.count == 9 && curvePoint(loaded, 8).cg == 320);
  CHECK(shotCurveHeld(loaded, 2) && shotCurveHeld(loaded, 3) &&
        !shotCurveHeld(loaded, 4) && shotCurveBreakBefore(loaded, 8));
  char json[SHOT_CURVE_JSON_CAPACITY] = {};
  CHECK(formatShotCurveJsonBody(json, sizeof(json), loaded));
  CHECK(strstr(json, "\"wBreakBefore\":[8],\"wHeld\":[2,3]") != nullptr);
  CHECK(formatShotCurveJsonBody(json, sizeof(json), loaded, 3));
  CHECK(strstr(json, "\"wRef\":[200,80],") == json);
  CHECK(strstr(json, "\"wHeld\":[3]") != nullptr);
  CHECK(formatShotCurveJsonBody(json, sizeof(json), loaded, 4));
  CHECK(strstr(json, "\"wBreakBefore\":[8]") != nullptr && strstr(json, "wHeld") == nullptr);
}

// The PSRAM curve cache: the newest SHOT_CURVE_CAPACITY curves; the ones
// not in the pool yet are its newest suffix, saved oldest first; a load
// after boot fills only the older end and never displaces a newer curve.
void p61k_shot_curve_cache_keeps_the_newest_and_their_pending_suffix() {
  static ShotCurveCache cache;
  cache.clear();
  ShotCurveRecord curve = emptyShotCurveRecord();
  CHECK(appendShotCurvePoint(curve, 100, 0, false));
  auto add = [&](uint32_t id, bool saved) {
    curve.shotId = id;
    return saved ? cache.prependSaved(curve) : cache.append(curve);
  };
  CHECK(add(10, false) && add(11, false) && cache.pending() == 2);
  CHECK(cache.oldestPending()->shotId == 10);
  cache.markSaved(11);  // Not the oldest pending: ignored.
  CHECK(cache.pending() == 2);
  cache.markSaved(10);
  CHECK(cache.pending() == 1 && cache.oldestPending()->shotId == 11);
  CHECK(add(9, true) && add(8, true) && !add(8, true) && cache.pending() == 1);
  static ShotCurveRecord order[4];
  CHECK(cache.copyNewestFirst(order, 4) == 4 && order[0].shotId == 11 && order[3].shotId == 8);
  CHECK(cache.removeById(11) && cache.pending() == 0 && cache.oldestPending() == nullptr);
  for (uint32_t id = 100; cache.count() < SHOT_CURVE_CAPACITY; ++id) CHECK(add(id, false));
  const uint32_t generation = cache.generation();
  curve.shotId = 5;
  CHECK(!cache.prependSaved(curve) && cache.full());
  CHECK(cache.copyNewestFirst(order, 1) == 1 && order[0].shotId == 100U + SHOT_CURVE_CAPACITY - 4U);
  CHECK(cache.containsShotId(8) && add(1000, false) && !cache.containsShotId(8));
  cache.clear();
  CHECK(cache.count() == 0 && cache.pending() == 0 && cache.generation() == generation + 1U);
}

void p61f_shot_curve_section_round_trip_is_lossless() {
  static ShotCurveRecord records[52] = {};
  size_t n = 0;
  records[n] = emptyShotCurveRecord();  // Zero points is a legal curve.
  records[n++].shotId = 1;
  records[n] = emptyShotCurveRecord();
  records[n].shotId = 2;
  CHECK(appendShotCurvePoint(records[n++], -32767, 60000, false));
  records[n++] = curveBoundaryRecord(3);
  records[n] = emptyShotCurveRecord();  // Typical dense curve, all direct.
  records[n].shotId = 4;
  for (size_t i = 0; i < SHOT_CURVE_MAX_POINTS; ++i)
    CHECK(appendShotCurvePoint(records[n], 1234, static_cast<uint32_t>(i * 50U), false));
  ++n;
  for (uint32_t id = 5; id <= 52; ++id) records[n++] = curveFuzzRecord(id);
  for (size_t i = 0; i < n; ++i) {
    static ShotCurveRecord out;
    out = {};
    size_t bytes = 0;
    CHECK(curveSectionRoundTrip(records[i], out, &bytes));
    CHECK(bytes == SHOT_CURVE_SECTION_FIXED_BYTES + records[i].bytes +
                       2U * ((records[i].count + 7U) / 8U));
    CHECK(memcmp(&out, &records[i], sizeof(out)) == 0);
  }
}

// Escaped stream: 1000 ms gaps with one weight escape.
ShotCurveRecord curveEscapeRecord(uint32_t id, uint16_t count) {
  ShotCurveRecord r = emptyShotCurveRecord();
  r.shotId = id;
  for (size_t i = 0; i < count; ++i)
    (void)appendShotCurvePoint(r, i == 1 ? 3000 : 0,
                               i >= 3 ? 3100U : static_cast<uint32_t>(1000U * (i + 1U)),
                               i == 2, i == 1);
  return r;
}

void p61g_shot_curve_section_worst_case_stays_within_budget() {
  static ShotCurveRecord r;
  r = emptyShotCurveRecord();
  r.shotId = 1;
  // Byte-maximum valid record: 235 time escapes (255 ms each stay under the
  // 60000 ms domain; more are impossible) and a weight escape on every point.
  for (size_t i = 0; i < SHOT_CURVE_MAX_POINTS; ++i)
    CHECK(appendShotCurvePoint(r, static_cast<int16_t>(i % 2U == 0U ? 32767 : -32767),
                               i < 235U ? 255U * (i + 1U) : 59925U, true, true));
  CHECK(r.count == SHOT_CURVE_MAX_POINTS && r.bytes == SHOT_CURVE_STREAM_BYTES);
  // The same record is the Web UI's worst case too.
  static char json[SHOT_CURVE_JSON_CAPACITY];
  CHECK(formatShotCurveJsonBody(json, sizeof(json), r));
  CHECK(strlen(json) + 1U <= SHOT_CURVE_JSON_CAPACITY);
  static ShotCurveRecord out;
  out = {};
  size_t bytes = 0;
  CHECK(curveSectionRoundTrip(r, out, &bytes));
  CHECK(bytes == SHOT_CURVE_SECTION_MAX_BYTES && bytes == 5598);
  CHECK(memcmp(&out, &r, sizeof(out)) == 0);
  // With a full trace it still fits one pool record.
  CHECK(sizeof(ShotTracePoolRecordHeader) + 2U * sizeof(ShotTracePoolSectionHeader) +
            ((bytes + 3U) & ~size_t(3U)) + 16384U <= SHOT_TRACE_POOL_MAX_RECORD_BYTES);
}

void p61h_shot_curve_section_malformed_payloads_are_rejected() {
  // The pool's CRC guards the bytes; these are framing and semantic gates.
  for (int kind = 0; kind < 7; ++kind) {
    const ShotCurveRecord in = curveEscapeRecord(1, 5);
    size_t bytes = encodeShotCurveSection(in, curveSection);
    if (kind == 0) curveSection[0] = 6;  // Stream shorter than count implies.
    else if (kind == 1) curveSection[SHOT_CURVE_SECTION_FIXED_BYTES + in.bytes - 1U] = 0x80;  // Marker last.
    else if (kind == 2) curveSection[2] = 2;  // Unknown flag.
    else if (kind == 3) curveSection[3] = 1;  // Reserved byte.
    else if (kind == 4) { curveSection[22 + 4] = 0x64; curveSection[22 + 5] = 0x00; }  // Point 2 at 100 ms.
    else if (kind == 5) bytes = SHOT_CURVE_SECTION_FIXED_BYTES + 1U;  // Shorter than its bitmaps.
    else bytes += 4U;  // Stream framed longer than the points.
    ShotCurveRecord out = {};
    CHECK(!decodeCurveSection(curveSection, bytes, 1, out));
  }
  ShotCurveRecord out = {};
  CHECK(!decodeCurveSection(curveSection, SHOT_CURVE_SECTION_FIXED_BYTES - 1U, 1, out));
  // A count past the capacity is refused before anything is read into the
  // record, even with a length that frames it.
  static ShotCurveRecord big;
  big = curveBoundaryRecord(2);
  size_t bytes = encodeShotCurveSection(big, curveSection);
  curveSection[0] = static_cast<uint8_t>(SHOT_CURVE_MAX_POINTS + 1U);
  curveSection[1] = static_cast<uint8_t>((SHOT_CURVE_MAX_POINTS + 1U) >> 8);
  bytes = SHOT_CURVE_SECTION_FIXED_BYTES + 2U * ((SHOT_CURVE_MAX_POINTS + 8U) / 8U) + 40U;
  size_t reads = 0;
  CHECK(!decodeShotCurveSection(2, out, bytes, [&](size_t at, void *to, size_t n) {
    memcpy(to, curveSection + at, n);
    return ++reads, true;
  }));
  CHECK(reads == 1);  // Only the fixed bytes.
  CHECK(!decodeCurveSection(curveSection, SHOT_CURVE_SECTION_MAX_BYTES + 4U, 1, out));
}

void p61i_shot_curve_section_wire_format_is_pinned() {
  // Hand-built golden section: the wire format is pinned from the outside,
  // so a symmetric encode/decode bug (both sides wrong the same way) cannot
  // hide. Marker bytes appear in both positions (dt 128 stores 0x80, dw -1
  // stores 0xFF), escapes store little-endian absolutes, and dirty bitmap
  // tail bits must load masked.
  static const uint8_t stream[36] = {
      0x00, 0x00,                             // dt 0, dw 0
      0xFE, 0x7F,                             // dt 254, dw +127
      0xFF, 0xFD, 0x01, 0x80, 0xFF, 0x00,     // dt 255 (509), dw +128 (255)
      0xFF, 0xFD, 0x02, 0x80, 0x7F, 0x00,     // dt 256 (765), dw -128 (127)
      0x80, 0xFF,                             // dt 128, dw -1
      0xFF, 0x7C, 0x05, 0x80, 0xFE, 0x01,     // dt 511 (1404), dw +384 (510)
      0x00, 0xFF,                             // dt 0, dw -1
      0x7F, 0x80, 0x01, 0x80,                 // dt 127, dw -33276 (-32767)
      0xFF, 0x60, 0xEA, 0x80, 0xFF, 0x7F};    // dt 58469 (60000), dw +65534
  static const uint16_t at[9] = {0, 254, 509, 765, 893, 1404, 1404, 1531, 60000};
  static const int16_t weight[9] = {0, 127, 255, 127, 126, 510, 509, -32767, 32767};
  ShotCurveRecord expected = emptyShotCurveRecord();
  expected.shotId = 44;
  // Indices 3 and 8 start segments; indices 0 and 7 were held.
  for (size_t i = 0; i < 9; ++i)
    CHECK(appendShotCurvePoint(expected, weight[i], at[i], i == 3 || i == 8, i == 0 || i == 7));
  expected.truncated = true;
  CHECK(expected.bytes == sizeof(stream) && memcmp(expected.stream, stream, sizeof(stream)) == 0);
  uint8_t golden[62] = {9, 0, 1, 0};  // count 9, truncated, reserved 0.
  memcpy(golden + 4, &expected.atmClearedMs, 18);
  memcpy(golden + 22, stream, sizeof(stream));
  golden[58] = expected.breakBefore[0];
  golden[59] = 0x01;  // Index 8.
  golden[60] = expected.held[0];
  golden[61] = 0x00;
  CHECK(encodeShotCurveSection(expected, curveSection) == sizeof(golden) &&
        memcmp(curveSection, golden, sizeof(golden)) == 0);
  golden[59] = 0xFF;  // Index 8 plus dirty tail bits 9-15.
  golden[61] = 0xFE;  // Dirty tail bits 9-15; index 8 was never held.
  ShotCurveRecord loaded = {};
  CHECK(decodeCurveSection(golden, sizeof(golden), 44, loaded));
  CHECK(memcmp(&loaded, &expected, sizeof(loaded)) == 0);
  CHECK(shotCurveBreakBefore(loaded, 8));
  CHECK(shotCurveHeld(loaded, 7) && !shotCurveHeld(loaded, 8));
}

void p66c_activation_capture_skips_clean_payloads() {
  resetHostPersistence();
  ActivationStores live;
  ActivationStores image;
  CHECK(live.begin() && live.shotLog.flush());
  // Stale clean payloads in the reused image must neither copy nor flush.
  CHECK(image.shotLog.append(ShotLogRecord{}, false));
  HistoryRecord activation = {};
  activation.type = static_cast<uint8_t>(HistoryType::POWER_ON);
  CHECK(live.historyLog.append(activation, false));
  const size_t erasesBefore = ShotLog::hostEraseBytes();
  captureImage(live, image);
  CHECK(!image.shotLog.dirty() && image.shotLog.count() == 1);
  CHECK(image.historyLog.dirty());
  ActivationStoresFlushReport report;
  do { report = image.serviceStep(0, nullptr); } while (!report.complete && !report.anyFail);
  CHECK(!report.anyFail);
  live.acknowledgePersisted(image, true);
  CHECK(!live.historyLog.dirty());
  CHECK(ShotLog::hostEraseBytes() == erasesBefore);
  HistoryLog reboot;
  CHECK(reboot.load() && reboot.count() == 1);
  HistoryRecord stored;
  CHECK(reboot.copyNewestFirst(&stored, 1) == 1);
  CHECK(stored.type == static_cast<uint8_t>(HistoryType::POWER_ON));
}

// Golden settings blob of schema 2, written once at the tagged-encoding
// cutover. Every later firmware must load it unchanged: OTA updates between
// releases keep settings. Regenerate (GOLDEN_SETTINGS_WRITE=1) only for a new
// schema epoch.
std::string goldenSettingsPath() {
  const std::string file(__FILE__);
  return file.substr(0, file.find_last_of('/')) + "/fixtures/settings_schema2_golden_hex.txt";
}

void p91_schema2_golden_settings_blob_loads() {
  resetHostPersistence();
  if (getenv("GOLDEN_SETTINGS_WRITE") != nullptr) {
    PersistedSettings settings;
    CHECK(initializeDefaultSettings(settings));
    settings.storageRevision = 7;
    settings.runtime.scaleLossEnabled = false;
    settings.runtime.cupProtectionEnabled = false;
    settings.runtime.touchStopFallbackEnabled = false;
    ShotPreset &dbl = *mutableShotPreset(settings.presets, FACTORY_PRESET_ID_DOUBLE_ADAPTIVE);
    dbl.fastBeforeMs = 26500;
    dbl.fastMarginDg = 35;
    dbl.scaleLossFixedMs = 31000;
    dbl.doseDg = 185;
    dbl.grindHintsEnabled = false;
    dbl.learningEpoch = 42;
    dbl.laMarzoccoBrewTargetDeciC = 940;
    uint8_t customId = 0;
    CHECK(duplicateShotPreset(settings.presets, FACTORY_PRESET_ID_SINGLE_FIXED, customId));
    CHECK(renameShotPreset(settings.presets, customId, "Golden"));
    settings.presets.activeId = FACTORY_PRESET_ID_SINGLE_ADAPTIVE;
    finalizePersistedSettings(settings);
    const std::vector<uint8_t> blob = settingsBlob(settings);
    FILE *out = fopen(goldenSettingsPath().c_str(), "w");
    CHECK(out != nullptr);
    if (out == nullptr) return;
    for (size_t i = 0; i < blob.size(); ++i)
      fprintf(out, "%02x%s", blob[i], (i + 1) % 32 == 0 ? "\n" : "");
    fclose(out);
  }
  FILE *in = fopen(goldenSettingsPath().c_str(), "r");
  CHECK(in != nullptr);
  if (in == nullptr) return;
  std::string hex;
  for (int c; (c = fgetc(in)) != EOF;) if (c != '\n') hex += static_cast<char>(c);
  fclose(in);
  std::vector<uint8_t> golden(hex.size() / 2);
  for (size_t i = 0; i < golden.size(); ++i)
    golden[i] = static_cast<uint8_t>(strtoul(hex.substr(2 * i, 2).c_str(), nullptr, 16));
  CHECK(!golden.empty() && golden.size() <= PERSISTED_SETTINGS_NVS_BUDGET);
  putSettingsBlob(SETTINGS_SLOT_A, golden);
  PersistedSettings loaded;
  bool repaired = true;
  CHECK(loadPersistedSettings(loaded, &repaired) && !repaired);
  CHECK(loaded.storageRevision == 7 && loaded.runtime.goalWeightDg == DEFAULT_GOAL_WEIGHT_DG);
  CHECK(!loaded.runtime.scaleLossEnabled && !loaded.runtime.cupProtectionEnabled);
  CHECK(!loaded.runtime.touchStopFallbackEnabled && loaded.runtime.avoidAccidentalTouchEnabled);
  CHECK(loaded.runtime.scheduledRestartEnabled == 0 &&
        loaded.runtime.scheduledRestartMinuteOfDay == 720);
  // The blob predates the scale-connect default: it loads as off.
  CHECK(loaded.runtime.defaultPresetId == 0);
  CHECK(loaded.presets.count == FACTORY_PRESET_COUNT + 2);  // Manual, Golden
  CHECK(loaded.presets.activeId == FACTORY_PRESET_ID_SINGLE_ADAPTIVE);
  const ShotPreset *dbl = findShotPreset(loaded.presets, FACTORY_PRESET_ID_DOUBLE_ADAPTIVE);
  CHECK(dbl != nullptr && dbl->fastBeforeMs == 26500 && dbl->fastMarginDg == 35);
  CHECK(dbl->scaleLossFixedMs == 31000 && dbl->doseDg == 185 && !dbl->grindHintsEnabled);
  CHECK(dbl->learningEpoch == 42 && dbl->laMarzoccoBrewTargetDeciC == 940);
  CHECK(!dbl->ratioLinked);  // The blob predates the ratio link.
  // The blob predates the per-side transitions: they load as the original cut.
  for (uint8_t i = 0; i < loaded.presets.count; ++i) {
    const ShotPreset &p = loaded.presets.presets[i];
    CHECK(p.fastRampMs == DEFAULT_RAMP_MS && p.slowRampMs == DEFAULT_RAMP_MS);
    CHECK(p.fastCurve == RAMP_CURVE_EVEN && p.fastCurveHardness == RAMP_HARDNESS_SOFT);
    CHECK(p.slowCurve == RAMP_CURVE_EVEN && p.slowCurveHardness == RAMP_HARDNESS_SOFT);
  }
  CHECK(loaded.runtime.fastRampMs == DEFAULT_RAMP_MS && loaded.runtime.slowCurve == RAMP_CURVE_EVEN);
  const ShotPreset *custom = findShotPreset(loaded.presets, FACTORY_PRESET_COUNT + 1);
  CHECK(custom != nullptr && strcmp(custom->name, "Golden") == 0 && !custom->isFactory);
  CHECK(!custom->fastSideEnabled && custom->goalWeightDg == FACTORY_SINGLE_GOAL_WEIGHT_DG);
  // The blob predates Ristretto: the boot upgrade inserts it after the
  // recipe-factory block, before Manual and the custom preset.
  addMissingRistrettoShotPreset(loaded.presets);
  CHECK(loaded.presets.count == FACTORY_PRESET_COUNT + 3);
  const ShotPreset &upgraded = loaded.presets.presets[FACTORY_PRESET_COUNT];
  CHECK(upgraded.id == FACTORY_PRESET_ID_RISTRETTO && upgraded.isFactory &&
        strcmp(upgraded.name, "Ristretto") == 0);
  CHECK(loaded.presets.presets[FACTORY_PRESET_COUNT + 1].id == FACTORY_PRESET_ID_MANUAL);
  CHECK(loaded.presets.presets[FACTORY_PRESET_COUNT + 2].id == FACTORY_PRESET_COUNT + 1);
  CHECK(validateShotPresetBank(loaded.presets, DEFAULT_RETARE_WINDOW_MS, true));
  addMissingRistrettoShotPreset(loaded.presets);  // Idempotent.
  CHECK(loaded.presets.count == FACTORY_PRESET_COUNT + 3);
}

// Assigns every table member a value that differs from its default.
template <size_t N>
void fillSettingsFields(const SettingsField (&fields)[N], void *object, uint8_t seed) {
  auto *base = static_cast<uint8_t *>(object);
  for (const SettingsField &field : fields) {
    uint8_t *member = base + field.offset;
    const uint8_t mark = static_cast<uint8_t>(seed + field.tag);
    switch (field.kind) {
      case SettingsFieldKind::BOOL:
        *reinterpret_cast<bool *>(member) = !*reinterpret_cast<bool *>(member);
        break;
      case SettingsFieldKind::TEXT:
        memset(member, 'a' + mark % 26, field.size - 1U);
        member[field.size - 1U] = '\0';
        break;
      default:
        for (size_t i = 0; i < field.size; ++i) member[i] = static_cast<uint8_t>(mark + i * 7U + 1U);
    }
  }
}

template <size_t N>
bool settingsFieldsEqual(const SettingsField (&fields)[N], const void *a, const void *b) {
  for (const SettingsField &field : fields) {
    if (memcmp(static_cast<const uint8_t *>(a) + field.offset,
               static_cast<const uint8_t *>(b) + field.offset, field.size) != 0) {
      return false;
    }
  }
  return true;
}

// Builds an intact blob around a hand-written body.
std::vector<uint8_t> settingsBlobWithBody(const std::vector<uint8_t> &body) {
  std::vector<uint8_t> blob(SETTINGS_BLOB_HEADER_BYTES, 0);
  const uint32_t magic = PERSISTED_SETTINGS_MAGIC, revision = 3;
  const uint16_t schema = static_cast<uint16_t>(CONFIG_SCHEMA_VERSION);
  const uint16_t length = static_cast<uint16_t>(body.size());
  memcpy(blob.data(), &magic, 4);
  memcpy(blob.data() + 4, &schema, 2);
  memcpy(blob.data() + 6, &length, 2);
  memcpy(blob.data() + 8, &revision, 4);
  blob.insert(blob.end(), body.begin(), body.end());
  blob.resize(blob.size() + 4U);
  resealSettingsBlob(blob);
  return blob;
}

// A stored transition out of range falls back to the factory one, side on or
// off, so the cut kernel never receives an unbounded ramp.
void p91c_preset_transitions_repair_out_of_range() {
  ShotPresetBank bank;
  seedDefaultShotPresetBank(bank);
  ShotPreset &p = bank.presets[0];
  p.fastSideEnabled = false;
  p.fastRampMs = MAX_RAMP_MS + RAMP_STEP_MS;
  p.slowRampMs = 1234;
  p.fastCurve = RAMP_CURVE_TYPES;
  p.slowCurveHardness = RAMP_HARDNESS_LEVELS;
  bank.presets[1].fastRampMs = 0;
  bank.presets[1].slowCurve = RAMP_CURVE_LATE;
  bank.presets[1].slowCurveHardness = RAMP_HARDNESS_HARD;
  bank.presets[1].slowCurveHardnessPct = rampHardnessPctOf(RAMP_HARDNESS_HARD);
  ensureShotPresetBank(bank, DEFAULT_RETARE_WINDOW_MS, true);
  CHECK(p.fastRampMs == DEFAULT_RAMP_MS && p.slowRampMs == DEFAULT_RAMP_MS);
  CHECK(p.fastCurve == RAMP_CURVE_EVEN && p.slowCurveHardness == RAMP_HARDNESS_SOFT);
  CHECK(bank.presets[1].fastRampMs == 0 && bank.presets[1].slowCurve == RAMP_CURVE_LATE &&
        bank.presets[1].slowCurveHardness == RAMP_HARDNESS_HARD);
  // A valid pct refreshes the legacy enum mirror to the nearest level.
  p.fastCurveHardnessPct = 149;
  p.fastCurveHardness = RAMP_HARDNESS_HARD;
  ensureShotPresetBank(bank, DEFAULT_RETARE_WINDOW_MS, true);
  CHECK(p.fastCurveHardness == RAMP_HARDNESS_MEDIUM && p.fastCurveHardnessPct == 149);
}

// A pre-continuous settings blob (no pct fields) keeps the defaults' UNSET
// sentinel, the sanitize pass derives it from the legacy enum, and the cut
// line is then bit-identical to the legacy integer curve the old image drew.
void p91d_legacy_blob_derives_identical_curve() {
  // The body a pre-continuous image wrote: enum hardness, never pct.
  const std::vector<uint8_t> body = {
      SETTINGS_GROUP_PRESET, 23,
      1, 1, 7,                                    // id
      2, 6, 'L', 'e', 'g', 'a', 'c', 'y',         // name
      26, 1, RAMP_CURVE_LATE,                     // fastCurve
      27, 1, RAMP_HARDNESS_HARD,                  // fastCurveHardness
      28, 1, RAMP_CURVE_EARLY,                    // slowCurve
      29, 1, RAMP_HARDNESS_MEDIUM};               // slowCurveHardness
  const std::vector<uint8_t> blob = settingsBlobWithBody(body);
  PersistedSettings settings;
  uint32_t malformed = 0;
  CHECK(decodePersistedSettings(blob.data(), blob.size(), settings, malformed) &&
        malformed == 0);
  ShotPreset &decoded = settings.presets.presets[0];
  CHECK(decoded.fastCurveHardnessPct == RAMP_HARDNESS_PCT_UNSET &&
        decoded.slowCurveHardnessPct == RAMP_HARDNESS_PCT_UNSET);
  ensureShotPresetBank(settings.presets, DEFAULT_RETARE_WINDOW_MS, true);
  CHECK(decoded.fastCurveHardnessPct == 200 && decoded.slowCurveHardnessPct == 100);
  RuntimeConfig config;
  applyShotPresetToConfig(decoded, config);
  corridor::Params p;
  p.goalDg = config.goalWeightDg;
  p.fastMarginDg = config.fastMarginDg;
  p.slowMarginDg = config.slowMarginDg;
  p.fastOn = p.slowOn = true;
  p.delayMs = config.bbwProtectionMs;
  p.fastBeforeMs = config.fastBeforeMs;
  p.slowAfterMs = config.slowAfterMs;
  p.wallMs = config.operationalWallMs;
  p.fastRampMs = p.slowRampMs = MAX_RAMP_MS;
  p.fastCurve = corridor::rampCurveIndex(config.fastCurve, config.fastCurveHardness);
  p.slowCurve = corridor::rampCurveIndex(config.slowCurve, config.slowCurveHardness);
  p.fastCurveHardnessPct = config.fastCurveHardnessPct;
  p.slowCurveHardnessPct = config.slowCurveHardnessPct;
  // The legacy line composed straight from rampDg at the stored index.
  const int32_t a = corridor::fastRampStartMs(p), b = corridor::slowRampEndMs(p);
  for (int32_t t = p.delayMs; t <= p.wallMs; t += 997) {
    int32_t legacy = p.goalDg;
    if (t < p.fastBeforeMs) {
      legacy = t < a ? p.goalDg + p.fastMarginDg
                     : p.goalDg + corridor::rampDg(p.fastMarginDg, {t - a, p.fastBeforeMs - a},
                                                   p.fastCurve, false);
    } else if (t > p.slowAfterMs && t < b) {
      legacy = p.goalDg - corridor::rampDg(p.slowMarginDg, {t - p.slowAfterMs, b - p.slowAfterMs},
                                           p.slowCurve, true);
    } else if (t >= b) {
      legacy = p.goalDg - p.slowMarginDg;
    }
    CHECK(corridor::cutLineDg(p, t) == legacy);
  }
}

// Tag 3 was the single power setting before the split: a blob without tag 88
// keeps that choice for both settings; a later blob keeps them independent.
void p91e_power_split_migrates_single_setting() {
  const struct {
    std::vector<uint8_t> runtime;
    bool idle;
    uint8_t boost;
  } cases[] = {
      {{3, 1, 0}, false, 0},
      {{3, 1, 1}, true, 1},
      {{3, 1, 0, 88, 1, 1}, false, 1},
      {{3, 1, 1, 88, 1, 0}, true, 0},
  };
  for (const auto &c : cases) {
    std::vector<uint8_t> body = {SETTINGS_GROUP_RUNTIME,
                                 static_cast<uint8_t>(c.runtime.size())};
    body.insert(body.end(), c.runtime.begin(), c.runtime.end());
    const std::vector<uint8_t> blob = settingsBlobWithBody(body);
    PersistedSettings settings;
    uint32_t malformed = 0;
    CHECK(decodePersistedSettings(blob.data(), blob.size(), settings, malformed) &&
          malformed == 0);
    CHECK(settings.runtime.idlePowerSavingEnabled == c.idle);
    CHECK(settings.runtime.performanceBoostEnabled == c.boost);
  }
  PersistedSettings empty;
  uint32_t malformed = 0;
  const std::vector<uint8_t> blob = settingsBlobWithBody({});
  CHECK(decodePersistedSettings(blob.data(), blob.size(), empty, malformed));
  CHECK(empty.runtime.idlePowerSavingEnabled && empty.runtime.performanceBoostEnabled == 1);
  PersistedSettings corrupt;  // An out-of-range byte returns to factory; the rest survives.
  corrupt.runtime.idlePowerSavingEnabled = false;
  corrupt.runtime.performanceBoostEnabled = 7;
  CHECK(repairPersistedSettings(corrupt) && corrupt.runtime.performanceBoostEnabled == 1 &&
        !corrupt.runtime.idlePowerSavingEnabled);
}

// Tags 89/90 are additive: an older blob keeps both stock tones on.
void p91f_scale_stock_tone_tags_round_trip() {
  const std::vector<uint8_t> runtime = {89, 1, 0, 90, 1, 1};
  std::vector<uint8_t> body = {SETTINGS_GROUP_RUNTIME,
                               static_cast<uint8_t>(runtime.size())};
  body.insert(body.end(), runtime.begin(), runtime.end());
  PersistedSettings settings;
  uint32_t malformed = 0;
  std::vector<uint8_t> blob = settingsBlobWithBody(body);
  CHECK(decodePersistedSettings(blob.data(), blob.size(), settings, malformed) &&
        malformed == 0);
  CHECK(!settings.runtime.buzzerScaleConnectedStockTone);
  CHECK(settings.runtime.buzzerScaleLostStockTone);
  blob = settingsBlobWithBody({});
  PersistedSettings older;
  CHECK(decodePersistedSettings(blob.data(), blob.size(), older, malformed));
  CHECK(older.runtime.buzzerScaleConnectedStockTone &&
        older.runtime.buzzerScaleLostStockTone);
}

// Tag 91 is additive: an older blob, and so every OTA from an earlier image,
// starts with the Beanconqueror address Off; an out-of-range byte repairs to Off.
void p91g_beanconqueror_endpoint_tag() {
  const std::vector<uint8_t> runtime = {91, 1, BEANCONQUEROR_GAGGIMATE};
  std::vector<uint8_t> body = {SETTINGS_GROUP_RUNTIME, static_cast<uint8_t>(runtime.size())};
  body.insert(body.end(), runtime.begin(), runtime.end());
  PersistedSettings settings;
  uint32_t malformed = 0;
  std::vector<uint8_t> blob = settingsBlobWithBody(body);
  CHECK(decodePersistedSettings(blob.data(), blob.size(), settings, malformed) &&
        malformed == 0 && settings.runtime.beanconquerorEndpoint == BEANCONQUEROR_GAGGIMATE);
  blob = settingsBlobWithBody({});
  PersistedSettings older;
  CHECK(decodePersistedSettings(blob.data(), blob.size(), older, malformed) &&
        older.runtime.beanconquerorEndpoint == BEANCONQUEROR_OFF);
  older.runtime.beanconquerorEndpoint = BEANCONQUEROR_ENDPOINT_COUNT;
  CHECK(repairPersistedSettings(older) && older.runtime.beanconquerorEndpoint == BEANCONQUEROR_OFF);
  CHECK(strcmp(beanconquerorEndpointId(BEANCONQUEROR_GAGGIUINO), "gaggiuino") == 0);
}

// Tags 96-99, 103, 106 and 107 are additive: an older blob, so every OTA from an
// earlier image, starts with Beanconqueror on, the Mahlkönig grinder off and
// unset, the 20 s cadence, the cleaning reminder on, and the daily update check
// on without betas; written values
// round-trip, others repair.
void p91k_integrations_and_mahlkonig_tags() {
  const std::vector<uint8_t> runtime = {96, 1, 0, 97, 1, 1, 98, 1, GBS_MODEL_E80T, 99, 1, 15,
                                        103, 1, 0, 106, 1, 0, 107, 1, 1};
  std::vector<uint8_t> body = {SETTINGS_GROUP_RUNTIME, static_cast<uint8_t>(runtime.size())};
  body.insert(body.end(), runtime.begin(), runtime.end());
  PersistedSettings settings;
  uint32_t malformed = 0;
  std::vector<uint8_t> blob = settingsBlobWithBody(body);
  CHECK(decodePersistedSettings(blob.data(), blob.size(), settings, malformed) && malformed == 0);
  CHECK(!settings.runtime.integrationBeanconqueror && settings.runtime.integrationMahlkonig &&
        settings.runtime.mahlkonigModel == GBS_MODEL_E80T && settings.runtime.mahlkonigPushCadenceS == 15 &&
        !settings.runtime.cleaningReminderEnabled && !settings.runtime.updateCheckEnabled &&
        settings.runtime.updateBetaEnabled);
  blob = settingsBlobWithBody({});
  PersistedSettings older;
  CHECK(decodePersistedSettings(blob.data(), blob.size(), older, malformed));
  CHECK(older.runtime.integrationBeanconqueror && !older.runtime.integrationMahlkonig &&
        older.runtime.mahlkonigModel == GBS_MODEL_NONE && older.runtime.mahlkonigPushCadenceS == 20 &&
        older.runtime.cleaningReminderEnabled && older.runtime.updateCheckEnabled &&
        !older.runtime.updateBetaEnabled);
  older.runtime.mahlkonigModel = GBS_MODEL_COUNT;
  older.runtime.mahlkonigPushCadenceS = 16;
  CHECK(repairPersistedSettings(older) && older.runtime.mahlkonigModel == GBS_MODEL_NONE &&
        older.runtime.mahlkonigPushCadenceS == 20);
  for (const uint8_t s : {15, 20, 25}) CHECK(gbsCadenceS(s) == s);
  for (const uint8_t s : {0, 10, 19, 21, 30, 255}) CHECK(gbsCadenceS(s) == 20);
  CHECK(strcmp(gbsModelId(GBS_MODEL_E64WS), "e64ws") == 0 && strcmp(gbsModelId(99), "none") == 0);
}

// gbs_ident: its own NVS record, outside the settings (no backup carries it);
// a damaged one reads as never paired, Forget erases it.
void p91l_mahlkonig_identity_store() {
  resetHostPersistence();
  GbsIdentity identity;
  CHECK(loadGbsIdentity(identity) == SettingsBlobLoad::MISSING);
  snprintf(identity.brewDeviceId, sizeof(identity.brewDeviceId), "3f2b8c1e-5d4a-4e6f-9a7b-1c2d3e4f5a6b");
  snprintf(identity.host, sizeof(identity.host), "192.168.1.87");
  identity.pairingId = 4821;
  identity.paired = identity.pinned = 1;
  identity.pin[0] = 0xAB;
  CHECK(saveGbsIdentity(identity));
  GbsIdentity loaded;
  CHECK(loadGbsIdentity(loaded) == SettingsBlobLoad::LOADED && memcmp(&loaded, &identity, sizeof(loaded)) == 0);
  // Zero-padded parts under 8 reach the intended grinder: a pairing stored so survives an update.
  snprintf(identity.host, sizeof(identity.host), "192.168.001.007");
  CHECK(saveGbsIdentity(identity) && loadGbsIdentity(loaded) == SettingsBlobLoad::LOADED && loaded.paired);
  GbsIdentityStored bad;
  bad.identity = identity;
  snprintf(bad.identity.host, sizeof(bad.identity.host), "a/b");
  bad.checksum = gbsIdentityChecksum(bad);
  persistence_host::putRaw(SETTINGS_NAMESPACE, GBS_IDENTITY_KEY, &bad, sizeof(bad));
  CHECK(loadGbsIdentity(loaded) == SettingsBlobLoad::INVALID && !loaded.paired);
  CHECK(eraseGbsIdentity() && loadGbsIdentity(loaded) == SettingsBlobLoad::MISSING);
}

// wifi_ap: a damaged record reads as no usual access point.
void p91m_wifi_usual_ap_store() {
  resetHostPersistence();
  CHECK(loadWifiUsualAp().channel == 0);
  WifiUsualAp usual;
  strcpy(usual.ssid, "Home");
  usual.bssid[5] = 0x43;
  usual.channel = 11;
  usual.missed = 2;
  CHECK(saveWifiUsualAp(usual));
  const WifiUsualAp loaded = loadWifiUsualAp();
  CHECK(memcmp(&loaded, &usual, sizeof(usual)) == 0);
  CHECK(saveWifiUsualAp(WifiUsualAp{}) && loadWifiUsualAp().channel == 0);
  WifiUsualApStored bad;
  bad.ap = usual;
  bad.ap.channel = 15;
  bad.checksum = wifiUsualApChecksum(bad);
  persistence_host::putRaw(SETTINGS_NAMESPACE, WIFI_USUAL_AP_KEY, &bad, sizeof(bad));
  CHECK(loadWifiUsualAp().channel == 0);
  bad.ap.channel = 11;
  persistence_host::putRaw(SETTINGS_NAMESPACE, WIFI_USUAL_AP_KEY, &bad, sizeof(bad));
  CHECK(loadWifiUsualAp().channel == 0);
}

// Tags 94 and 104 are additive: an older blob, so every OTA upgrade, keeps the
// Bookoo awake option off and the scale's mode managed; a blob with them
// round-trips.
void p91i_bookoo_keep_awake_and_mode_tags() {
  PersistedSettings on;
  CHECK(initializeDefaultSettings(on));
  on.runtime.bookooKeepAwakeWhileMachineOn = true;
  on.runtime.manageScaleMode = false;
  std::vector<uint8_t> blob = settingsBlob(on);
  PersistedSettings decoded;
  uint32_t malformed = 0;
  CHECK(decodePersistedSettings(blob.data(), blob.size(), decoded, malformed) &&
        malformed == 0 && decoded.runtime.bookooKeepAwakeWhileMachineOn &&
        !decoded.runtime.manageScaleMode);
  blob = settingsBlobWithBody({});
  PersistedSettings older;
  CHECK(decodePersistedSettings(blob.data(), blob.size(), older, malformed) &&
        !older.runtime.bookooKeepAwakeWhileMachineOn && older.runtime.manageScaleMode);
}

// Tag 95 replaced the retired mute toggle (55) and level (56). A blob without
// it keeps what the saved alert mode played: an unmuted Buzzer only becomes
// Don't change, everything else keeps its level. Tag 95 wins when present,
// and an out-of-range value repairs to the default alone.
void p91j_bookoo_volume_migrates_retired_tags() {
  const uint8_t buzzer = static_cast<uint8_t>(AlertOutputChannel::BUZZER_ONLY),
                scale = static_cast<uint8_t>(AlertOutputChannel::SCALE_ONLY);
  const struct {
    std::vector<uint8_t> runtime;
    uint8_t volume;
  } cases[] = {
      {{55, 1, 1, 56, 1, 4, 26, 1, buzzer}, 4},
      // A build without a buzzer always played on the scale.
      {{55, 1, 0, 56, 1, 4, 26, 1, buzzer}, BUZZER_SUPPORT_ENABLED ? BOOKOO_VOLUME_KEEP : uint8_t{4}},
      {{55, 1, 0, 56, 1, 2, 26, 1, scale}, 2},
      {{55, 1, 1, 56, 1, 0, 26, 1, scale}, 0},
      // Muted sound alerts silenced the scale even in unmuted Buzzer only.
      {{15, 1, 1, 55, 1, 0, 56, 1, 4, 26, 1, buzzer}, 4},
      {{55, 1, 0, 56, 1, 2, 26, 1, buzzer, 95, 1, 5}, 5},
      {{26, 1, scale}, DEFAULT_BOOKOO_CONNECT_BEEP_LEVEL},
  };
  for (const auto &c : cases) {
    std::vector<uint8_t> body = {SETTINGS_GROUP_RUNTIME,
                                 static_cast<uint8_t>(c.runtime.size())};
    body.insert(body.end(), c.runtime.begin(), c.runtime.end());
    const std::vector<uint8_t> blob = settingsBlobWithBody(body);
    PersistedSettings settings;
    uint32_t malformed = 0;
    CHECK(decodePersistedSettings(blob.data(), blob.size(), settings, malformed) &&
          malformed == 0);
    CHECK(settings.runtime.bookooVolume == c.volume);
  }
  PersistedSettings saved;
  CHECK(initializeDefaultSettings(saved));
  saved.runtime.bookooVolume = BOOKOO_VOLUME_KEEP;
  std::vector<uint8_t> blob = settingsBlob(saved);
  PersistedSettings decoded;
  uint32_t malformed = 0;
  CHECK(decodePersistedSettings(blob.data(), blob.size(), decoded, malformed) &&
        decoded.runtime.bookooVolume == BOOKOO_VOLUME_KEEP);
  PersistedSettings corrupt;
  corrupt.runtime.bookooVolume = 9;
  corrupt.runtime.goalWeightDg = DEFAULT_GOAL_WEIGHT_DG + 10;
  CHECK(repairPersistedSettings(corrupt) &&
        corrupt.runtime.bookooVolume == DEFAULT_BOOKOO_CONNECT_BEEP_LEVEL &&
        corrupt.runtime.goalWeightDg == DEFAULT_GOAL_WEIGHT_DG + 10);
}

// Tag 93 is additive: a blob without it (every earlier image, so every OTA
// upgrade) reads Machine control off; a blob with it round-trips, and an
// image that does not know the tag (an OTA downgrade) skips it like any
// unknown field, so the rest of the group still loads.
void p91h_machine_power_control_tag() {
  PersistedSettings on;
  CHECK(initializeDefaultSettings(on));
  on.runtime.machinePowerControlEnabled = true;
  std::vector<uint8_t> blob = settingsBlob(on);
  PersistedSettings decoded;
  uint32_t malformed = 0;
  CHECK(decodePersistedSettings(blob.data(), blob.size(), decoded, malformed) &&
        malformed == 0 && decoded.runtime.machinePowerControlEnabled);
  blob = settingsBlobWithBody({});
  PersistedSettings older;
  CHECK(decodePersistedSettings(blob.data(), blob.size(), older, malformed) &&
        !older.runtime.machinePowerControlEnabled);
  const std::vector<uint8_t> newer = settingsBlobWithBody({
      SETTINGS_GROUP_RUNTIME, 10,
      93, 1, 1,                              // machinePowerControlEnabled
      0xC8, 0x01, 1, 1,                      // a later image's tag 200
      2, 1, 7});                             // goalWeightDg still loads
  PersistedSettings mixed;
  malformed = 0;
  CHECK(decodePersistedSettings(newer.data(), newer.size(), mixed, malformed) &&
        malformed == 0 && mixed.runtime.machinePowerControlEnabled &&
        mixed.runtime.goalWeightDg == 7);
  const std::vector<uint8_t> invalid = settingsBlobWithBody({SETTINGS_GROUP_RUNTIME, 3, 93, 1, 2});
  PersistedSettings rejected;
  malformed = 0;
  CHECK(decodePersistedSettings(invalid.data(), invalid.size(), rejected, malformed) &&
        malformed == 1 && !rejected.runtime.machinePowerControlEnabled);
}

// Tag 105, the double flick, is additive like tag 93: off in every earlier
// blob, and a malformed value leaves it off.
void p91n_double_flick_tag() {
  PersistedSettings on;
  CHECK(initializeDefaultSettings(on) && !on.runtime.rinseDoubleFlickStandby);
  on.runtime.rinseDoubleFlickStandby = true;
  const std::vector<uint8_t> blob = settingsBlob(on);
  PersistedSettings decoded;
  uint32_t malformed = 0;
  CHECK(decodePersistedSettings(blob.data(), blob.size(), decoded, malformed) &&
        malformed == 0 && decoded.runtime.rinseDoubleFlickStandby);
  const std::vector<uint8_t> older = settingsBlobWithBody({SETTINGS_GROUP_RUNTIME, 3, 2, 1, 7});
  PersistedSettings upgraded;
  CHECK(decodePersistedSettings(older.data(), older.size(), upgraded, malformed) &&
        malformed == 0 && upgraded.runtime.goalWeightDg == 7 &&
        !upgraded.runtime.rinseDoubleFlickStandby);
  const std::vector<uint8_t> invalid = settingsBlobWithBody({SETTINGS_GROUP_RUNTIME, 3, 105, 1, 2});
  PersistedSettings rejected;
  CHECK(decodePersistedSettings(invalid.data(), invalid.size(), rejected, malformed) &&
        malformed == 1 && !rejected.runtime.rinseDoubleFlickStandby);
}

void p91o_machine_rinse_tag() {
  for (const bool byMachine : {true, false}) {
    PersistedSettings saved;
    CHECK(initializeDefaultSettings(saved));
    CHECK(saved.runtime.rinseByMachine == (NATIVE_RINSE_GESTURE_MS != 0));
    saved.runtime.rinseByMachine = byMachine;
    saved.runtime.rinseEnabled = true;
    const std::vector<uint8_t> blob = settingsBlob(saved);
    PersistedSettings decoded;
    uint32_t malformed = 0;
    CHECK(decodePersistedSettings(blob.data(), blob.size(), decoded, malformed) && malformed == 0 &&
          decoded.runtime.rinseByMachine == byMachine);
  }
  // Settings from before the option: a Quick rinse left on stays the
  // controller's, and with it off the machine goes on rinsing by itself.
  for (const uint8_t quickRinse : {0, 1}) {
    const std::vector<uint8_t> older =
        settingsBlobWithBody({SETTINGS_GROUP_RUNTIME, 3, 73, 1, quickRinse});
    PersistedSettings upgraded;
    uint32_t malformed = 0;
    CHECK(decodePersistedSettings(older.data(), older.size(), upgraded, malformed) && malformed == 0);
    CHECK(upgraded.runtime.rinseEnabled == (quickRinse != 0));
    CHECK(upgraded.runtime.rinseByMachine == (NATIVE_RINSE_GESTURE_MS != 0 && quickRinse == 0));
  }
  const std::vector<uint8_t> invalid = settingsBlobWithBody({SETTINGS_GROUP_RUNTIME, 3, 108, 1, 2});
  PersistedSettings rejected;
  uint32_t malformed = 0;
  CHECK(decodePersistedSettings(invalid.data(), invalid.size(), rejected, malformed) &&
        malformed == 1 && rejected.runtime.rinseByMachine == (NATIVE_RINSE_GESTURE_MS != 0));
}

void p91b_settings_codec_round_trips_and_evolves() {
  // Every persisted member survives an encode/decode round trip.
  PersistedSettings original;
  fillSettingsFields(SETTINGS_RUNTIME_FIELDS, &original.runtime, 1);
  fillSettingsFields(SETTINGS_BULLSEYE_FIELDS, &original.bullseyeMelody, 2);
  fillSettingsFields(SETTINGS_DEVICE_FIELDS, &original, 3);
  original.presets.count = MAX_SHOT_PRESETS;
  for (uint8_t i = 0; i < MAX_SHOT_PRESETS; ++i)
    fillSettingsFields(SETTINGS_PRESET_FIELDS, &original.presets.presets[i], 10 + i);
  fillSettingsFields(SETTINGS_PRESET_BANK_FIELDS, &original.presets, 4);
  for (uint8_t i = 0; i < SCALE_HISTORY_CAPACITY; ++i)
    fillSettingsFields(SETTINGS_SCALE_HISTORY_FIELDS, &original.scaleHistory[i], 30 + i);
  fillSettingsFields(SETTINGS_WEBHOOK_FIELDS, &original.webhook, 5);
  fillSettingsFields(SETTINGS_LA_MARZOCCO_FIELDS, &original.laMarzocco, 6);
  std::vector<uint8_t> blob(PERSISTED_SETTINGS_NVS_BUDGET);
  blob.resize(encodePersistedSettings(original, 9, blob.data(), blob.size()));
  CHECK(blob.size() == PERSISTED_SETTINGS_ENCODED_MAX_BYTES);
  uint32_t revision = 0, malformed = 0;
  CHECK(settingsBlobIntact(blob.data(), blob.size(), revision) && revision == 9);
  PersistedSettings decoded;
  CHECK(decodePersistedSettings(blob.data(), blob.size(), decoded, malformed) && malformed == 0);
  CHECK(settingsFieldsEqual(SETTINGS_RUNTIME_FIELDS, &original.runtime, &decoded.runtime));
  CHECK(settingsFieldsEqual(SETTINGS_BULLSEYE_FIELDS, &original.bullseyeMelody,
                            &decoded.bullseyeMelody));
  CHECK(settingsFieldsEqual(SETTINGS_DEVICE_FIELDS, &original, &decoded));
  CHECK(decoded.presets.count == MAX_SHOT_PRESETS);
  for (uint8_t i = 0; i < MAX_SHOT_PRESETS; ++i)
    CHECK(settingsFieldsEqual(SETTINGS_PRESET_FIELDS, &original.presets.presets[i],
                              &decoded.presets.presets[i]));
  CHECK(settingsFieldsEqual(SETTINGS_PRESET_BANK_FIELDS, &original.presets, &decoded.presets));
  for (uint8_t i = 0; i < SCALE_HISTORY_CAPACITY; ++i)
    CHECK(settingsFieldsEqual(SETTINGS_SCALE_HISTORY_FIELDS, &original.scaleHistory[i],
                              &decoded.scaleHistory[i]));
  CHECK(settingsFieldsEqual(SETTINGS_WEBHOOK_FIELDS, &original.webhook, &decoded.webhook));
  CHECK(settingsFieldsEqual(SETTINGS_LA_MARZOCCO_FIELDS, &original.laMarzocco, &decoded.laMarzocco));

  // Unknown groups and fields are skipped, missing fields keep defaults, and
  // integers convert between widths while they fit.
  const std::vector<uint8_t> evolved = settingsBlobWithBody({
      99, 2, 0x01, 0x02,                     // unknown group
      SETTINGS_GROUP_RUNTIME, 12,
      0xC8, 0x01, 2, 0xAA, 0xBB,             // unknown field tag 200
      2, 1, 7,                               // goalWeightDg in one byte
      48, 2, 0x10, 0x27});                   // fastBeforeMs in two bytes
  PersistedSettings fresh;
  malformed = 0;
  CHECK(settingsBlobIntact(evolved.data(), evolved.size(), revision));
  CHECK(decodePersistedSettings(evolved.data(), evolved.size(), fresh, malformed) &&
        malformed == 0);
  CHECK(fresh.runtime.goalWeightDg == 7 && fresh.runtime.fastBeforeMs == 10000);
  CHECK(fresh.runtime.slowAfterMs == RuntimeConfig{}.slowAfterMs);
  CHECK(fresh.presets.count == 0 && fresh.webhook.brewState);

  // Malformed values keep their defaults and are counted.
  const std::vector<uint8_t> bad = settingsBlobWithBody({
      SETTINGS_GROUP_RUNTIME, 21,
      2, 3, 0x70, 0x11, 0x01,                // goalWeightDg: 70000 does not fit
      7, 1, 2,                               // autoTare: not a bool
      5, 2, 0, 0,                            // weightOffsetG: not 4 bytes
      38, 2, 'a', 0,                         // timezoneId: embedded NUL
      1, 0,                                  // revision: empty integer
      66, 1, 9});                            // stopPulseTenMs: valid
  PersistedSettings defaults;
  malformed = 0;
  CHECK(decodePersistedSettings(bad.data(), bad.size(), defaults, malformed) && malformed == 5);
  CHECK(defaults.runtime.goalWeightDg == DEFAULT_GOAL_WEIGHT_DG && defaults.runtime.autoTare);
  CHECK(defaults.runtime.timezoneId[0] == '\0' && defaults.runtime.stopPulseTenMs == 9);

  // A field running past its group, or a group past the body, does not frame.
  for (const std::vector<uint8_t> &torn :
       {settingsBlobWithBody({SETTINGS_GROUP_RUNTIME, 3, 2, 5, 1}),
        settingsBlobWithBody({SETTINGS_GROUP_RUNTIME, 9, 2, 1, 7})}) {
    PersistedSettings target;
    malformed = 0;
    CHECK(settingsBlobIntact(torn.data(), torn.size(), revision));
    CHECK(!decodePersistedSettings(torn.data(), torn.size(), target, malformed));
  }
  std::vector<uint8_t> truncated = settingsBlob(PersistedSettings{});
  truncated.pop_back();
  CHECK(!settingsBlobIntact(truncated.data(), truncated.size(), revision));

  // Through the loader: a later firmware's longer blob loads as is, a
  // malformed value loads as a repair, and an oversized blob never loads.
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  settings.storageRevision = 5;
  settings.runtime.goalWeightDg = 400;
  std::vector<uint8_t> later = settingsBlob(settings);
  later.resize(later.size() - 4U);
  const std::vector<uint8_t> future = {120, 4, 1, 2, 0xDE, 0xAD};
  later.insert(later.end(), future.begin(), future.end());
  const uint16_t body = static_cast<uint16_t>(later.size() - SETTINGS_BLOB_HEADER_BYTES);
  memcpy(later.data() + 6, &body, 2);
  later.resize(later.size() + 4U);
  resealSettingsBlob(later);
  putSettingsBlob(SETTINGS_SLOT_A, later);
  PersistedSettings loaded;
  bool repaired = true;
  CHECK(loadPersistedSettings(loaded, &repaired) && !repaired);
  CHECK(loaded.runtime.goalWeightDg == 400 && loaded.storageRevision == 5);

  // Runtime group: header, group tag, two length bytes, then the fields
  // revision (6 B), goalWeightDg (4 B), two bools, two floats and autoTare.
  std::vector<uint8_t> wrong = settingsBlob(settings);
  const size_t autoTare = SETTINGS_BLOB_HEADER_BYTES + 3U + 6U + 4U + 3U + 3U + 6U + 6U;
  CHECK(wrong[autoTare] == 7 && wrong[autoTare + 1U] == 1);
  wrong[autoTare + 2U] = 2;
  resealSettingsBlob(wrong);
  putSettingsBlob(SETTINGS_SLOT_A, wrong);
  CHECK(loadPersistedSettings(loaded, &repaired) && repaired);
  CHECK(loaded.runtime.autoTare && loaded.runtime.goalWeightDg == 400);

  std::vector<uint8_t> oversized(PERSISTED_SETTINGS_NVS_BUDGET + 4U, 0);
  persistence_host::putRaw(SETTINGS_NAMESPACE, SETTINGS_SLOT_A, oversized.data(),
                           oversized.size());
  CHECK(!loadPersistedSettings(loaded));
}

// The scale-connect default repairs like the boot does, and an unknown
// runtime tag is skipped without marking the blob malformed.
void p91c_default_preset_repair_and_unknown_tag_skip() {
  resetHostPersistence();
  PersistedSettings settings;
  CHECK(initializeDefaultSettings(settings));
  settings.runtime.defaultPresetId = 99;
  repairDefaultPresetId(settings.runtime, settings.presets);
  CHECK(settings.runtime.defaultPresetId == 0);
  settings.runtime.defaultPresetId = FACTORY_PRESET_ID_DOUBLE_ADAPTIVE;
  repairDefaultPresetId(settings.runtime, settings.presets);
  CHECK(settings.runtime.defaultPresetId == FACTORY_PRESET_ID_DOUBLE_ADAPTIVE);

  // An unknown runtime tag (here ahead of a known row) is skipped: the known
  // fields around it decode and the blob is not marked malformed.
  RuntimeConfig runtime;
  SettingsWriter writer;
  uint8_t buffer[16] = {};
  writer.out = buffer;
  writer.capacity = sizeof(buffer);
  writer.varint(200);  // Unknown runtime tag; 1-101 used, 55/56 retired.
  writer.varint(2);
  const uint8_t unknown[2] = {1, 2};
  writer.bytes(unknown, sizeof(unknown));
  writer.varint(102);
  writer.varint(1);
  const uint8_t ristretto = FACTORY_PRESET_ID_RISTRETTO;
  writer.bytes(&ristretto, 1);
  CHECK(writer.ok);
  SettingsReader reader{buffer, buffer + writer.at};
  uint32_t malformed = 0;
  CHECK(decodeSettingsFields(reader, SETTINGS_RUNTIME_FIELDS,
                             std::size(SETTINGS_RUNTIME_FIELDS), &runtime,
                             malformed));
  CHECK(malformed == 0 && runtime.defaultPresetId == FACTORY_PRESET_ID_RISTRETTO);
}

// Golden shot-log blob of schema 2 (W4b): header plus two records, each a
// self-contained snapshot of the cut parameters. Later firmware must accept it.
std::string goldenShotLogPath() {
  const std::string file(__FILE__);
  return file.substr(0, file.find_last_of('/')) + "/fixtures/shotlog_schema2_golden_hex.txt";
}

void p92_schema2_golden_shot_log_loads() {
  if (getenv("GOLDEN_SHOTLOG_WRITE") != nullptr) {
    ShotLogStore store;
    resetShotLogStore(store);
    for (uint16_t i = 0; i < 2; ++i) {
      ShotLogRecord &r = store.records[i];
      r.id = 41U + i;
      r.bootId = 7;
      r.durationDs = i == 0 ? 245 : 352;
      r.goalWeightDg = 360;
      r.actualWeightCg = i == 0 ? 3880 : 3340;
      r.shotType = static_cast<uint8_t>(ShotLogType::AUTO);
      shotLogSetPresetId(r, FACTORY_PRESET_ID_DOUBLE_ADAPTIVE);
      r.sideFlags = shotLogPackRating(shotLogPackGuardFlags(true, true), 4);
      r.extractionExtended = shotLogPackExtendedFlags(i == 0, i == 1);
      r.stopDetail = static_cast<uint8_t>(i == 0 ? ShotLogStopDetail::EXTENDED_MAX_WEIGHT
                                                 : ShotLogStopDetail::SLOW_MIN_WEIGHT);
      r.verdict = corridor::packVerdict(i == 0 ? corridor::Verdict::FAST
                                               : corridor::Verdict::SLOW,
                                        false, corridor::LossSource::PROJECTION, false);
      r.cutLineCg = i == 0 ? 3850 : 3340;
      r.arrivalDs = i == 0 ? 232 : 371;
      r.fastBeforeDs = 270;
      r.slowAfterDs = 340;
      r.delayDs = 120;
      r.wallDs = 500;
      r.fastMarginDg = 40;
      r.slowMarginDg = 30;
      r.cutRampDs = 50;
      r.targetTempDeciC = i == 0 ? 935 : 0;
      r.doseDg = 180;
      r.ratioX100 = static_cast<uint16_t>(10 * (i == 0 ? 3880 : 3340) / 180);
      copyCString(r.presetName, sizeof(r.presetName), "Double \xC2\xB7 Adaptive");
      copyCString(r.scaleName, sizeof(r.scaleName), "Lunar");
    }
    store.header.count = 2;
    store.header.writeIndex = 2;
    store.header.nextRecordId = 43;
    finalizeShotLogStore(store);
    FILE *out = fopen(goldenShotLogPath().c_str(), "w");
    CHECK(out != nullptr);
    if (out == nullptr) return;
    const auto *bytes = reinterpret_cast<const uint8_t *>(&store);
    const size_t used = sizeof(ShotLogHeader) + 2 * sizeof(ShotLogRecord);
    for (size_t i = 0; i < used; ++i)
      fprintf(out, "%02x%s", bytes[i], (i + 1) % 32 == 0 ? "\n" : "");
    fclose(out);
  }
  FILE *in = fopen(goldenShotLogPath().c_str(), "r");
  CHECK(in != nullptr);
  if (in == nullptr) return;
  std::string hex;
  for (int c; (c = fgetc(in)) != EOF;) if (c != '\n') hex += static_cast<char>(c);
  fclose(in);
  CHECK(hex.size() == 2 * (sizeof(ShotLogHeader) + 2 * SHOT_LOG_MIN_RECORD_BYTES));
  static ShotLogStore store;
  memset(&store, 0, sizeof(store));
  auto *bytes = reinterpret_cast<uint8_t *>(&store);
  for (size_t i = 0; i < hex.size() / 2; ++i)
    bytes[i] = static_cast<uint8_t>(strtoul(hex.substr(2 * i, 2).c_str(), nullptr, 16));
  CHECK(validShotLogStore(store));
  widenShotLogRecords(store);  // A later image with longer records widens the fixture.
  CHECK(store.header.count == 2 && store.header.nextRecordId == 43);
  const ShotLogRecord &fast = store.records[0];
  CHECK(fast.id == 41 && corridor::verdictOf(fast.verdict) == corridor::Verdict::FAST);
  CHECK(fast.cutLineCg == 3850 && fast.arrivalDs == 232 && shotLogRating(fast.sideFlags) == 4);
  CHECK(fast.fastBeforeDs == 270 && fast.slowAfterDs == 340 && fast.delayDs == 120);
  CHECK(fast.wallDs == 500 && fast.fastMarginDg == 40 && fast.slowMarginDg == 30);
  CHECK(fast.cutRampDs == 50 && shotLogPresetId(fast) == FACTORY_PRESET_ID_DOUBLE_ADAPTIVE);
  // The widened tail reads as the record's single ramp and smoothstep.
  CHECK(fast.slowRampCode == 0 && shotLogSlowRampDs(fast) == 50);
  CHECK(fast.fastCurve == 0 && fast.slowCurve == 0);
  CHECK(fast.targetTempDeciC == 935 && fast.doseDg == 180 && fast.ratioX100 == 215);
  CHECK(corridor::verdictOf(store.records[1].verdict) == corridor::Verdict::SLOW);
  CHECK(store.records[1].targetTempDeciC == 0 && store.records[1].ratioX100 == 185);
  store.header.schemaVersion = 0;  // Another schema never loads.
  store.header.checksum = 0;
  store.header.checksum = shotLogChecksum(store);
  CHECK(!validShotLogStore(store));
}

// Records stored by an image with shorter records keep their bytes at the
// new stride; the appended tail reads as zero, the good shots take their
// numbers oldest first, and the marks that image wrote after its records stay.
void p92b_shorter_shot_log_records_widen_on_load() {
  static ShotLogStore store, packed;
  resetShotLogStore(store);
  for (uint16_t i = 0; i < 3; ++i) {
    memset(&store.records[i], 0x40 + i, sizeof(ShotLogRecord));
    store.records[i].id = 10U + i;
  }
  store.records[1].durationDs = 50;  // A short, bad shot takes no number.
  store.header.count = 3;
  store.header.writeIndex = 3;
  store.marks.clears = 7;
  recordMarksGone(store.marks, 9);
  constexpr size_t shorter = 100;
  memcpy(&packed, &store, sizeof(packed));
  auto *bytes = reinterpret_cast<uint8_t *>(packed.records);
  for (size_t i = 0; i < 3; ++i) memcpy(bytes + i * shorter, &store.records[i], shorter);
  memcpy(bytes + SHOT_LOG_CAPACITY * shorter, &store.marks, sizeof(store.marks));
  packed.marks = {};
  packed.header.recordSize = shorter;
  widenShotLogRecords(packed);
  CHECK(packed.header.recordSize == sizeof(ShotLogRecord));
  constexpr size_t tail = offsetof(ShotLogRecord, shotNumber) - shorter;
  const uint8_t zeros[tail] = {};
  for (size_t i = 0; i < 3; ++i) {
    const auto *record = reinterpret_cast<const uint8_t *>(&packed.records[i]);
    CHECK(memcmp(record, &store.records[i], shorter) == 0);
    CHECK(memcmp(record + shorter, zeros, sizeof(zeros)) == 0);
  }
  CHECK(packed.records[2].id == 12);
  CHECK(packed.records[0].shotNumber == 1 && packed.records[1].shotNumber == 0 &&
        packed.records[2].shotNumber == 2);
  CHECK(packed.marks.clears == 7 && packed.marks.goneCount == 1 && packed.marks.gone[0] == 9);
  // The current size is left alone; a shorter size than any image wrote is
  // never valid.
  widenShotLogRecords(store);
  CHECK(store.records[0].id == 10 && store.header.recordSize == sizeof(ShotLogRecord));
  finalizeShotLogStore(store);
  CHECK(validShotLogStore(store));
  store.header.recordSize = SHOT_LOG_MIN_RECORD_BYTES - 1U;
  store.header.checksum = 0;
  store.header.checksum = shotLogChecksum(store);
  CHECK(!validShotLogStore(store));
}

// A shot log an image of 500-record capacity saved (500 records, compacted
// to write index 0) loads at 1000 as its 500 records, never as 1000 with
// stale bytes past them, and keeps appending after the newest.
struct SlotShotLog : ShotLog {
  static ShotLogStore &slot(uint8_t i) { return hostSlots_[i]; }
};
void p92c_a_full_500_record_log_loads_at_1000() {
  resetHostPersistence();
  static ShotLog log;
  CHECK(log.load());
  ShotLogRecord record = {};
  record.durationDs = 250;
  record.actualWeightCg = 3600;
  for (int i = 0; i < 500; ++i) CHECK(log.append(record, false));
  CHECK(log.save());
  for (uint8_t i = 0; i < 2; ++i) {
    ShotLogStore &slot = SlotShotLog::slot(i);
    if (slot.header.count != 500) continue;
    slot.header.writeIndex = 0;  // As the 500-capacity image compacted it.
    for (size_t n = 500; n < SHOT_LOG_CAPACITY; ++n) {
      memset(&slot.records[n], 0x5A, sizeof(ShotLogRecord));
      slot.records[n].id = 7777;
    }
    finalizeShotLogStore(slot);
    CHECK(validShotLogStore(slot));
  }
  static ShotLog loaded;
  CHECK(loaded.load() && loaded.count() == 500);
  static ShotLogRecord rows[SHOT_LOG_CAPACITY];
  CHECK(loaded.copyNewestFirst(rows, SHOT_LOG_CAPACITY) == 500);
  CHECK(rows[0].id == 500 && rows[499].id == 1 && loaded.findNewestById(7777) == nullptr);
  CHECK(loaded.append(record, false) && loaded.copyNewestFirst(rows, 2) == 2);
  CHECK(rows[0].id == 501 && rows[1].id == 500 && loaded.count() == 501);
}

const TestCase tests[] = {
    {"P66C", p66c_activation_capture_skips_clean_payloads},
    {"P61C", p61c_timestamped_capacity_and_dense_sections},
    {"P90", p90_firmware_mode_store_round_trip_and_factory_reset},
    {"P11", p11_config_validation_catalog_agreement},
    {"P91", p91_web_access_store_round_trip_and_corruption},
    {"P91c", p91c_stale_card_dismissals_erased},
    {"P90b", p90b_setup_intent_commits_with_its_wifi},
    {"P86", p86_timezone_preference_and_durable_initialization},
    {"P85", p85_schema1_is_strict_and_la_marzocco_defaults_round_trip},
    {"P91", p91_schema2_golden_settings_blob_loads},
    {"P91b", p91b_settings_codec_round_trips_and_evolves},
    {"P91c", p91c_default_preset_repair_and_unknown_tag_skip},
    {"P92", p92_schema2_golden_shot_log_loads},
    {"P92b", p92b_shorter_shot_log_records_widen_on_load},
    {"P92c", p92c_a_full_500_record_log_loads_at_1000},
    {"P82", p82_ble_scan_strict_versions_and_roundtrip},
    {"P82B", p82b_ble_scan_legacy_minute_bytes_stay_readable},
    {"P80", p80_boot_id_advances_in_its_own_nvs_key},
    {"P01", p01_defaults_are_valid},
    {"P02", p02_newest_valid_slot_is_loaded},
    {"P02B", p02b_save_uses_ram_revision_when_slots_unreadable},
    {"P02C", p02c_overlay_live_runtime_is_saved_not_stale_blob},
    {"P02D", p02d_single_scratch_handles_wrap_and_external_destination},
    {"P03", p03_corrupt_newest_slot_falls_back},
    {"P04", p04_crc_and_semantic_validation_reject_corruption},
    {"P05", p05_password_change_updates_hash},
    {"P07", p07_invalid_schema_uses_factory_on_missing_slots},
    {"P08", p08_factory_reset_rebuilds_defaults},
    {"P08B", p08b_scale_preference_without_mac_round_trips},
    {"P64", p64_factory_settings_overwrite_does_not_clear_ble_namespace},
    {"P65", p65_factory_settings_survives_second_slot_write_fail},
    {"P66", p66_shot_log_dual_slot_generation_flip},
    {"P66B", p66b_snapshot_acknowledgement_preserves_newest_generation},
    {"P66E", p66e_epoch_moves_once_per_change},
    {"P66D", p66d_shot_log_generation_wraps_without_tie},
    {"P09", p09_fast_extraction_guard_validation},
    {"P10", p10_auto_to_manual_guard_trend_and_validation},
    {"P12", p12_shot_log_persists_compact_blob},
    {"P47", p47_rejects_non_current_schema_blob},
    {"P47F", p47f_bullseye_melody_persists_as_fixed_record},
    {"P47H", p47h_webhook_url_validation_is_http_only},
    {"P47C", p47c_desired_wifi_power_save_policy},
    {"P47D", p47d_durable_flash_write_gate},
    {"P46", p46_ring_retain_log_level_persists_round_trip},
    {"P43", p43_scale_history_upsert_and_lru},
    {"P73", p73_scale_friendly_name_validates_and_survives_upsert},
    {"P70", p70_scale_history_session_consumption_is_bounded_and_reopenable},
    {"P45", p45_scale_mac_nvs_ignores_seq_and_defers_while_linked},
    {"P44", p44_scale_history_canonicalizes_mac_case},
    {"P24", p24_preset_bank_size_and_crud_budgets},
    {"P24B", p24b_missing_ristretto_preset_upgrades_on_boot},
    {"P25", p25_invalid_active_id_keeps_customs},
    {"P26", p26_save_candidate_validation_does_not_require_live_mutation},
    {"P35", p35_invalid_fast_extraction_recipe_keeps_custom},
    {"P38", p38_invalid_slow_extraction_recipe_keeps_custom},
    {"P16", p16_static_ip_address_validation},
    {"P16B", p16b_usb_set_wifi_commits_confirmed_lkg},
    {"P18", p18_shot_log_keeps_history_when_inactive_slot_write_fails},
    {"P19", p19_shot_log_weight_sentinel_allows_int16_max},
    {"P29", p29_last_shot_persists_and_clears},
    {"P48", p48_ble_scan_defaults_and_dual_slot_round_trip},
    {"P49", p49_ble_scan_corruption_falls_back_to_factory_default},
    {"P50", p50_recovery_three_cycles_confirm_network_reset},
    {"P51", p51_recovery_five_cycles_upgrade_factory_candidate},
    {"P52", p52_recovery_rejects_four_slow_and_late_confirmation},
    {"P53", p53_recovery_boundaries_and_millis_wraparound},
    {"P87", p87_recovery_grace_beeps_six_times_then_elapses},
    {"P88", p88_recovery_grace_release_aborts_and_wins_over_expiry},
    {"P89", p89_recovery_grace_late_updates_and_wraparound},
    {"P54", p54_recovery_intent_round_trip_corruption_and_clear},
    {"P55", p55_network_access_reset_preserves_non_network_settings},
    {"P56", p56_shot_log_stale_slot_and_foreign_schema_rejected},
    {"P58", p58_reset_all_durable_stores_and_mid_fail_keeps_settings},
    {"P59", p59_deferred_shot_log_append_writes_only_on_flush},
    {"P60", p60_factory_intent_survives_failed_store_reset},
    {"P67", p67_ensure_recovery_intent_skips_rewrite_when_valid},
    {"P68", p68_malformed_recovery_intent_is_abandoned},
    {"P69", p69_history_log_round_trip_eviction_and_paging},
    {"P69B", p69b_record_index_copies_stay_strictly_id_descending},
    {"P71", p71_nvs_capacity_budget_keeps_compaction_margin},
    {"P72", p72_factory_intent_recovers_only_from_nvs_no_space},
    {"P73", p73_factory_intent_does_not_free_data_for_other_failures},
    {"P74", p74_factory_intent_second_failure_keeps_settings},
    {"P91C", p91c_preset_transitions_repair_out_of_range},
    {"P91D", p91d_legacy_blob_derives_identical_curve},
    {"P91E", p91e_power_split_migrates_single_setting},
    {"P91F", p91f_scale_stock_tone_tags_round_trip},
    {"P91G", p91g_beanconqueror_endpoint_tag},
    {"P91H", p91h_machine_power_control_tag},
    {"P91N", p91n_double_flick_tag},
    {"P91O", p91o_machine_rinse_tag},
    {"P91I", p91i_bookoo_keep_awake_and_mode_tags},
    {"P91J", p91j_bookoo_volume_migrates_retired_tags},
    {"P91K", p91k_integrations_and_mahlkonig_tags},
    {"P91L", p91l_mahlkonig_identity_store},
    {"P91M", p91m_wifi_usual_ap_store},
    {"P61B", p61b_shot_curve_held_and_break_bits_round_trip},
    {"P61F", p61f_shot_curve_section_round_trip_is_lossless},
    {"P61K", p61k_shot_curve_cache_keeps_the_newest_and_their_pending_suffix},
    {"P61G", p61g_shot_curve_section_worst_case_stays_within_budget},
    {"P61H", p61h_shot_curve_section_malformed_payloads_are_rejected},
    {"P61I", p61i_shot_curve_section_wire_format_is_pinned},
    {"P63", p63_flash_io_lock_fails_closed_without_mutex},
};

}  // namespace

int main() {
  for (const TestCase &test : tests) {
    const int before = failures;
    test.function();
    ++testsRun;
    std::cout << test.id << (failures == before ? " PASS" : " FAIL") << '\n';
  }
  std::cout << testsRun << " persistence tests, " << failures
            << " failures\n";
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
