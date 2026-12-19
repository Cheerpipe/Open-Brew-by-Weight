// Shot store access for the network task: every read and mutation holds
// shotStoreMutex.
size_t copyShotRecords(ShotLogRecord *output, size_t capacity) {
  TaskLockGuard lock(shotStoreMutex);
  return shotLog.copyNewestFirst(output, capacity);
}

// Between two holds of a long read: a task waiting on the other core needs a
// moment to take the store, or the next hold starts first.
void yieldShotStore() {
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
  vTaskDelay(pdMS_TO_TICKS(1));
#endif
}

// Each statistic reads the whole log in its own hold, so the control task never
// waits behind every preset. A shot stored in between moves the epoch the
// caller read first, and it asks again.
void copyPresetShotStats(const ShotPresetBank &bank, PresetShotStats *out) {
  for (uint8_t i = 0; i < bank.count; ++i) {
    const ShotPreset &p = bank.presets[i];
    if (i > 0) yieldShotStore();
    {
      TaskLockGuard lock(shotStoreMutex);
      out[i].stats = shotLog.arrivalStats(p, out[i].arrivalsMs);
    }
    yieldShotStore();
    {
      TaskLockGuard lock(shotStoreMutex);
      out[i].firstDrop = shotLog.firstDropStats(p);
    }
    yieldShotStore();
    if (out[i].firstDrop.n == 0) {
      TaskLockGuard lock(shotStoreMutex);
      out[i].firstDrop.medianMs = shotLog.firstDropStats(p, true).medianMs;
    }
    if (p.grindHintsEnabled) {
      yieldShotStore();
      TaskLockGuard lock(shotStoreMutex);
      out[i].grindHint = shotLog.grindHint(p);
    }
  }
}

// Copies the log in slices (about 8 KB per hold) and starts over when a change
// moved its epoch, so the records always belong to `output.epoch`.
void copyShotStatsRecords(ShotStatsRecordsSnapshot &output) {
  constexpr size_t SLICE = 64;
  output.count = 0;
  for (bool more = true; more; yieldShotStore()) {
    TaskLockGuard lock(shotStoreMutex);
    const uint32_t epoch = shotLog.epoch();
    if (output.count == 0 || output.epoch != epoch) {
      output.epoch = epoch;
      output.count = 0;
    }
    const size_t copied =
        shotLog.copyNewestFirst(output.records + output.count,
                                std::min(SLICE, SHOT_LOG_CAPACITY - output.count), output.count);
    output.count += copied;
    more = copied == SLICE;
  }
}

// The cache answers under the store lock; an older curve is read from its
// pool record after the lock is released, unless the caller only asks
// whether it may be there (STORED).
ShotCurveRead copyShotCurveById(uint32_t shotId, ShotCurveRecord &curve, bool readFlash) {
  uint32_t bootId = 0, endedAtMs = 0;
  {
    const uint32_t lockStartedUs = micros();
    TaskLockGuard lock(shotStoreMutex);
    shotStoreWait.note(micros() - lockStartedUs);
    resetShotCurveRecord(curve);
    if (shotCurves.copyByShotId(shotId, curve)) return ShotCurveRead::FOUND;
    const ShotLogRecord *summary = shotLog.findNewestById(shotId);
    if (summary == nullptr) return ShotCurveRead::NONE;
    if (!readFlash) return ShotCurveRead::STORED;
    bootId = summary->bootId;
    endedAtMs = summary->endedAtMs;
  }
  return readShotCurve(shotId, bootId, endedAtMs, curve);
}

// A null curve copies the record alone (the integration snapshot).
bool copyHomeShot(ShotLogRecord &record, ShotCurveRecord *curve) {
  TaskLockGuard lock(shotStoreMutex);
  if (!shotLog.copyNewestEligible(record)) {
    if (curve) resetShotCurveRecord(*curve);
    return false;
  }
  // Curves mutate only with the shot-log epoch (ShotLog::epoch): the idle
  // Home card keeps its copy of this shot's curve instead of re-reading it on
  // every dispatch. A reset or foreign copy carries another shotId, so a
  // curve the cache has not loaded back after boot yet is looked up again.
  // The cache only: this runs under the store lock and never reads flash.
  static uint32_t copiedEpoch = 0;
  const uint32_t epoch = shotLog.epoch();
  if (curve && (curve->shotId != record.id || epoch != copiedEpoch)) {
    resetShotCurveRecord(*curve);
    (void)shotCurves.copyByShotId(record.id, *curve);
    copiedEpoch = epoch;
  }
  return true;
}

bool shotLogSavePending() {
  TaskLockGuard lock(shotStoreMutex);
  return shotLog.dirty() || shotCurvesSavePending();
}

// Both stores, the curves and a finished shot's trace (the companion's `rs`);
// like the curves, a trace the failed pool cannot take holds nothing back.
bool recordStoresSavePending() {
  const bool trace = shotTrace().unsavedCount() != 0;
  TaskLockGuard lock(shotStoreMutex);
  const ShotTracePool &pool = shotTracePool();
  return shotLog.dirty() || historyLog.dirty() || shotCurvesSavePending() ||
         (trace && (pool.ready() || pool.lastError() == ShotTracePoolError::NONE));
}

void copyHistoryPage(HistoryPage &page, size_t offset, size_t limit,
                     ShotLogSortDir dir, uint8_t types) {
  const uint32_t lockStartedUs = micros();
  TaskLockGuard lock(shotStoreMutex);
  shotStoreWait.note(micros() - lockStartedUs);
  historyLog.copyPage(page, offset, limit, dir, types);
}

uint32_t copyHistoryEpoch() {
  TaskLockGuard lock(shotStoreMutex);
  return historyLog.epoch();
}

// A store's header counters for the companion archive's reset detection
// (plan S19): both only grow, and nextRecordId returns to 1 on a Clear or a
// factory reset; the marks tell a user's Clear and deletions apart.
RecordStoreCounters copyRecordStoreCounters(bool shots) {
  TaskLockGuard lock(shotStoreMutex);
  return shots ? RecordStoreCounters{shotLog.generation(), shotLog.nextRecordId(), shotLog.marks()}
               : RecordStoreCounters{historyLog.generation(), historyLog.nextRecordId(),
                                     historyLog.marks()};
}

uint32_t copyShotLogEpoch() {
  TaskLockGuard lock(shotStoreMutex);
  return shotLog.epoch();
}

bool deleteHistoryRecord(uint32_t id) {
  TaskLockGuard lock(shotStoreMutex);
  if (!historyLog.removeById(id, false)) return false;
  historyLog.noteDeleted(id);
  shotStoreDirtyGeneration.fetch_add(1, std::memory_order_release);
  return true;
}

bool clearHistoryLog() {
  TaskLockGuard lock(shotStoreMutex);
  const bool changed = historyLog.clear(false, true);
  if (changed) shotStoreDirtyGeneration.fetch_add(1, std::memory_order_release);
  return changed;
}

ShotStatsView copyShotStats() {
  TaskLockGuard lock(shotStoreMutex);
  return shotLog.statsView();
}

bool copyShotStoreStatus(uint32_t &bootId, PersistedLastShot &last,
                         PersistedLastShot &good, HistoryRecord &newestActivation,
                         bool &hasNewestActivation, bool includeGoodHistory) {
  const uint32_t lockStartedUs = micros();
  TaskLockGuard lock(shotStoreMutex);
  shotStoreWait.note(micros() - lockStartedUs);
  bootId = activationStores.bootId();
  // Newest activation record rides the same critical section so the status
  // publish needs no second shotStoreMutex acquisition.
  hasNewestActivation = historyLog.copyNewest(newestActivation);
  last = persistedLastShot;
  // The star rating lives in the shot-log record once the shot is committed;
  // mirror it into the status aggregate so the WebUI and HA see one value.
  if (last.valid && last.shotLogId != 0) {
    (void)shotLog.copyRatingById(last.shotLogId, last.rating);
  }
  good = persistedLastGoodShot;
  good.rating = 0;
  uint8_t rating = 0;
  if (!includeGoodHistory || !publishableLastShot(good) ||
      good.shotLogId == 0 ||
      !shotLog.copyRatingById(good.shotLogId, rating))
    return false;
  good.rating = rating;
  return true;
}

bool deleteShotRecord(uint32_t id) {
  TaskLockGuard lock(shotStoreMutex);
  const bool hadCurve = shotCurves.removeById(id);
  const bool removed = shotLog.removeById(id, false);
  if (removed) shotLog.noteDeleted(id);
  else if (!hadCurve) return false;
  shotStoreDirtyGeneration.fetch_add(1, std::memory_order_release);
  return true;
}

bool clearShotLog() {
  TaskLockGuard lock(shotStoreMutex);
  if (!shotLog.clear(false, true)) return false;
  shotCurves.clear();
  // The pool clears before this clear is persisted; the unsaved trace of a
  // cleared shot is not written.
  shotTrace().consumeCompleted();
  shotTracePoolClearRequested.store(true, std::memory_order_release);
  shotStoreDirtyGeneration.fetch_add(1, std::memory_order_release);
  return true;
}

void clearLastShotRuntimeState() OBBW_REQUIRES(shotStoreMutex) {
  lastShotNvsDirty = false;
}

#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
bool resetAllDurableStoresForNetwork(PersistedSettings &settings) {
  TaskLockGuard lock(shotStoreMutex);
  TaskLockGuard poolWriter(shotTracePoolWriterMutex);
  const bool reset = resetAllDurableStores(settings, bleScanPersistedSettings, shotLog,
                                           historyLog, lastShotStore);
  // Whatever the reset reached: the shot log may already restart its ids.
  resetShotRecordsForFactoryReset();
  if (!reset) return false;
  // The wiped stores are a mutation like any other: bump so the status
  // gather guard re-fetches and the persistence fast path keeps flowing
  // until the reset state is acknowledged as persisted.
  shotStoreDirtyGeneration.fetch_add(1, std::memory_order_release);
  // Factory reset includes the saved scale profile: drop its durable header
  // and any frozen RAM copy left by an unsaved session.
  if (!scaleProfiler().clearForFactoryReset()) {
    return false;
  }
  scaleProfileRequest.store(ScaleProfilerRequest::NONE,
                            std::memory_order_release);
  scaleProfiler().setAutoStart(false);
  // Drop transient dirty state only after the durable factory reset succeeds.
  // A staged scan setting must not survive the reset's default write.
  clearLastShotRuntimeState();
  bleScanPersistMux.lock();
  bleScanPersistPending = false;
  bleScanEnabledPersistPending = false;
  bleScanAutoScaleRecordPersistPending = false;
  pendingBleScanRequestIdCount = 0;
  bleScanPersistFailLatched = false;
  bleScanPersistMux.unlock();
  // The next boot re-arms the factory presets and starts learning empty; no
  // staged copy may land first.
  bbwQuickStartMux.lock();
  bbwQuickStartPersistPending = false;
  bbwQuickStartMux.unlock();
  bbwLearningMux.lock();
  bbwLearningPersistPending = false;
  bbwLearningMux.unlock();
  return true;
}

bool releaseNvsSpaceForFactoryResetForNetwork() {
  TaskLockGuard lock(shotStoreMutex);
  return releaseNvsSpaceForFactoryReset(lastShotStore);
}
#endif

bool rateShotRecord(uint32_t id, uint8_t rating) {
  TaskLockGuard lock(shotStoreMutex);
  if (id == 0 || rating > SHOT_LOG_RATING_MAX) {
    return false;
  }
  const bool changed = shotLog.updateRating({id, rating}, false);
  if (changed) shotStoreDirtyGeneration.fetch_add(1, std::memory_order_release);
  return changed;
}

bool rateLastShot(uint8_t rating) {
  TaskLockGuard lock(shotStoreMutex);
  ShotLogRecord latest = {};
  if (rating > SHOT_LOG_RATING_MAX || !shotLog.copyNewestEligible(latest))
    return false;
  const bool changed = shotLog.updateRating({latest.id, rating}, false);
  if (changed) shotStoreDirtyGeneration.fetch_add(1, std::memory_order_release);
  return changed;
}
