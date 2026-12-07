// Guided cleaning: control owns the one CleaningProgram and translates its
// outputs through the machine façade. Relay safety keeps every limit; the
// program never closes the circuit without the barista's own paddle or press.
void configureCleaningProgram() {
  cleaning.configure(CLEANING_PROGRAM, CLEANING_PROGRAM_STAGES, cleaningControlFor(OPEN_BREW_BY_WEIGHT_MACHINE_TYPE),
                     machineCleaningSensorWaitMs());
}

// The newest Full clean record says when the group was last cleaned and
// whether cleaner may still be in it; none after a clear. Caller holds the
// store mutex.
void loadCleaningMemory() {
  HistoryRecord record;
  const bool found =
      historyLog.copyNewest(record, 1U << static_cast<uint8_t>(HistoryType::CLEANING));
  cleaningRinseNeeded = found && (record.flags & HISTORY_FLAG_CLEANER_LEFT) != 0;
  cleaningLastUtc =
      found && (record.flags & HISTORY_FLAG_WALL_TIME) != 0 ? record.endedAtUnixSec : 0;
}

// Only a Full clean moves that memory: the machine's own quick backflush
// (Backflush or Other) never clears the Rinse needed mark.
void appendCleaningHistory(HistoryType type, uint32_t durationMs, bool cleanerLeft) {
  const CycleWallTime wall = captureCycleWallTime();
  appendHistoryRecord(type, durationMs, true, &wall,
                      cleanerLeft ? HISTORY_FLAG_CLEANER_LEFT : 0);
  if (type != HistoryType::CLEANING) return;
  cleaningRinseNeeded = cleanerLeft;
  cleaningLastUtc = wall.available ? wall.utcSec : 0;
}

// A run that started water lands in History; unless it finished its rinse,
// it keeps an earlier cleaner mark (a rinse only, or a skip to the rinse).
void endCleaning(CleaningEnd end) {
  if (cleaning.control() == CleaningControl::LATCH && relayCircuitClosed()) machineRequestStop();
  cleaningForward = false;
  if (cleaning.pumpedThisRun()) {
    appendCleaningHistory(HistoryType::CLEANING, elapsedMs(cleaningStartedAtMs),
                          cleaning.cleanerPumped() ||
                              (end != CleaningEnd::DONE && cleaningRinseNeeded));
  }
  cleaningLastEnd = end;
  serialTraceCategoryf(LogLevel::INFO, DebugCategory::STATE, "Guided cleaning ended: %s",
                       cleaningEndName(end));
  if (stopperState == StopperState::CLEANING) transitionTo(StopperState::REQUIRES_OFF);
}

bool beginCleaning(bool rinseOnly) {
  // REQUIRES_OFF admits a start: the program waits for OFF itself, so a
  // rinse offered right after a stop does not wait for the paddle first.
  const bool wasActive = cleaning.active();
  if (!wasActive && ((stopperState != StopperState::READY &&
                      stopperState != StopperState::REQUIRES_OFF) || session.active ||
                     machineIsRunning() || machineWakePassthroughActive ||
                     backflushObservation.busy() || !firmwareInitializationComplete ||
                     maintenanceLease.active)) {
    return false;
  }
  const uint32_t now = millis();
  const bool paddleOn = machineLastIntention().physicalOn;
  cleaning.setSensorWaitMs(machineCleaningSensorWaitMs());
  if (!(rinseOnly ? cleaning.beginRinse(now, paddleOn) : cleaning.begin(now, paddleOn))) {
    return false;
  }
  if (wasActive) return true;
  cleaningStartedAtMs = now;
  cleaningForward = false;
  cleaningLastEnd = CleaningEnd::NONE;
  cleaningLoggedView = CleaningView::IDLE;
  transitionTo(StopperState::CLEANING);
  serialTraceCategoryf(LogLevel::INFO, DebugCategory::STATE, "Guided cleaning started%s",
                       rinseOnly ? " (rinse only)" : "");
  return true;
}

void serviceCleaning(const MachineIntention &intent) {
  const auto relay = getRelaySafetySnapshot();
  const uint32_t now = millis();
  // A maintenance lease (an unsafe Web UI override) holds the relay open.
  if (relay.tripped || relay.operationalTripped || relay.state == RelaySafetyState::LOCKOUT ||
      stopperState != StopperState::CLEANING || maintenanceLease.active) {
    cleaning.abort(now);
  }
  const bool latch = cleaning.control() == CleaningControl::LATCH;
  const CleaningOutputs out = cleaning.update(
      {now, intent.physicalOn, intent.pressed, latch && intent.turnedOff, machineCleaningWater()});
  cleaningForward = out.forward;
  machineSetActivatorRestExpected(cleaning.status(now).view == CleaningView::REST);
  if (out.stopPress && !machineCleaningStopPress()) {
    serialTraceCategoryf(LogLevel::WARNING, DebugCategory::RELAY, "Guided cleaning stop press failed");
  }
  if (latch && out.pump && !relay.closed) {
    machineSetActivatorDriveAllowed(true);
    machineAllowCurrentActivatorHold();
    // A refused close ends the run as a safety stop on the next loop.
    if (!servicePowerManagement() ||
        !machineRequestStart(cleaning.status(now).phaseLeftMs + 1000U, false)) {
      cleaning.abort(now);
    }
  } else if (latch && !out.pump && relay.closed) {
    machineRequestStop();
  }
  switch (out.alert) {
    case CleaningAlert::NONE: break;
    case CleaningAlert::DONE: emitAlert(AlertEvent::CLEANING_DONE); break;
    case CleaningAlert::EXIT:
    case CleaningAlert::TIMEOUT: emitAlert(AlertEvent::CLEANING_EXIT); break;
    default: emitAlert(AlertEvent::CLEANING_CALL); break;
  }
  if (out.ended != CleaningEnd::NONE) {
    endCleaning(out.ended);
    return;
  }
  // Timed pump/rest phases are not logged one by one; every gate is.
  const CleaningStatus status = cleaning.status(now);
  if (status.stage != cleaningLoggedStage ||
      (status.view != cleaningLoggedView && status.view != CleaningView::PUMP &&
       status.view != CleaningView::REST)) {
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::STATE, "Guided cleaning stage %u cycle %u: %s",
                         status.stage + 1U, status.cycle + 1U, cleaningViewName(status.view));
  }
  cleaningLoggedStage = status.stage;
  cleaningLoggedView = status.view;
}

bool applyCleaningCommand(WebCommandType type) {
  const uint32_t now = millis();
  switch (type) {
    case WebCommandType::CLEANING_START: return beginCleaning(false);
    case WebCommandType::CLEANING_RINSE: return beginCleaning(true);
    case WebCommandType::CLEANING_CONFIRM: return cleaning.confirm(now);
    default:
      if (!cleaning.active()) return false;
      cleaning.stop(now);
      return true;
  }
}
