// The texts of coded events: one rendering for the USB console, the Web UI log
// and the audit log. Included by OpenBrewByWeightDomain.h inside its namespace.

inline bool formatScaleSampleDebugMessage(const DebugEvent &event, char *message,
                                          size_t capacity) {
  if (message == nullptr || capacity == 0) {
    return false;
  }
  char weightText[24] = {};
  char referenceText[24] = {};
  switch (event.code) {
    case DebugCode::SCALE_SAMPLE_REJECTED_INVALID:
    case DebugCode::SCALE_SAMPLE_REJECTED_PRE_CYCLE:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      snprintf(message, capacity, "%s (%s)", debugCodeName(event.code),
               weightText);
      return true;
    case DebugCode::SCALE_SAMPLE_REJECTED_RANGE:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      formatWeightCentigrams(event.argument2, referenceText,
                             sizeof(referenceText));
      snprintf(message, capacity, "%s (%s, limit=%s)",
               debugCodeName(event.code), weightText, referenceText);
      return true;
    case DebugCode::SCALE_SAMPLE_REJECTED_SLEW:
    case DebugCode::SCALE_SAMPLE_REJECTED_RECOVERY:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      formatWeightCentigrams(event.argument2, referenceText,
                             sizeof(referenceText));
      snprintf(message, capacity, "%s (weight=%s, reference=%s)",
               debugCodeName(event.code), weightText, referenceText);
      return true;
    case DebugCode::SCALE_LATE_TARE_RECOGNIZED:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      formatWeightCentigrams(event.argument2, referenceText,
                             sizeof(referenceText));
      snprintf(message, capacity, "%s (software zero %s dropped, kept %s)",
               debugCodeName(event.code), weightText, referenceText);
      return true;
    case DebugCode::SCALE_LATE_TARE_UNDONE:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      formatWeightCentigrams(event.argument2, referenceText,
                             sizeof(referenceText));
      snprintf(message, capacity, "%s (cup back: software zero %s restored at %s)",
               debugCodeName(event.code), weightText, referenceText);
      return true;
    case DebugCode::SCALE_POST_TARE_BASELINE_TIMEOUT:
      formatWeightCentigrams(event.argument2, weightText, sizeof(weightText));
      snprintf(message, capacity, "%s after %ld ms, software zero %s",
               debugCodeName(event.code), static_cast<long>(event.argument1),
               event.argument2 == INT32_MIN ? "none" : weightText);
      return true;
    case DebugCode::SCALE_TARE_BASELINE_CONFIRMED:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      snprintf(message, capacity, "%s at %s after %ld ms", debugCodeName(event.code),
               weightText, static_cast<long>(event.argument2));
      return true;
    case DebugCode::CUP_REMOVED_CONFIRMED:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      snprintf(message, capacity, "shot stopped: cup removed (%s, %ld ms after start)",
               weightText, static_cast<long>(event.argument2));
      return true;
    case DebugCode::CUP_PRESENCE_CHANGED:
      formatWeightCentigrams(event.argument2, weightText, sizeof(weightText));
      snprintf(message, capacity, "%s (%s)",
               event.argument1 == static_cast<int32_t>(CupPresenceEvent::PLACED) ? "cup placed"
               : event.argument1 == static_cast<int32_t>(CupPresenceEvent::REMOVED) ? "cup lifted"
               : "cup kept: settled dip is the new zero", weightText);
      return true;
    default:
      return false;
  }
}

inline const char *runtimePersistReasonLabel(int32_t reasonBits) {
  return (reasonBits & RUNTIME_PERSIST_REASON_OFFSET) != 0 ? "learned weight offset"
                                                           : "runtime config";
}

// Builds Web UI /api/v1/log lines for NVS persist failures with origin clues.
inline bool formatPersistDebugMessage(const DebugEvent &event, char *message,
                                      size_t capacity) {
  if (message == nullptr || capacity == 0) {
    return false;
  }
  switch (event.code) {
    case DebugCode::SHOT_LOG_PERSIST_FAILED:
      snprintf(message, capacity,
               "shot history NVS write failed "
               "(ShotLog.save shotlog/records bytes=%ld count=%ld)",
               static_cast<long>(event.argument1),
               static_cast<long>(event.argument2));
      return true;
    case DebugCode::RUNTIME_PERSIST_FAILED:
      snprintf(message, capacity,
               "workflow NVS write failed "
               "(PERSIST_RUNTIME settingsA/B rev=%ld; %s)",
               static_cast<long>(event.argument1),
               runtimePersistReasonLabel(event.argument2));
      return true;
    default:
      return false;
  }
}

// EspressoScaleBLE::connectStepId(): the client's State, in its order.
inline const char *scaleConnectStepDebugName(int32_t step) {
  switch (step) {
    case 1: return "scan";
    case 2:
    case 3: return "settle";
    case 4: return "connect";
    case 5:
    case 6:
    case 7: return "discover";
    case 8: return "subscribe";
    case 9: return "init writes";
    case 12: return "mtu";
    default: return "idle";
  }
}

inline const char *endReasonDebugName(EndReason reason) {
  const EndReasonLabel *label = findEndReasonLabel(reason);
  return label != nullptr ? label->debugName : "unknown";
}

// Station link codes carried by STA_FAILED diagnostics (wifidrv::StaLink,
// numbered as Arduino's wl_status_t so older logs decode the same).
inline const char *wifiStatusName(int32_t status) {
  switch (status) {
    case 0: return "idle";
    case 1: return "no SSID available";
    case 2: return "scan completed";
    case 3: return "connected";
    case 4: return "connect failed";
    case 5: return "connection lost";
    case 6: return "disconnected";
    case 254: return "stopped";
    default: return "unknown";
  }
}

// STA_FAILED argument2: 802.11 disconnect reason (bits 0-7) and the driver's
// disconnect RSSI in dBm (bits 8-15); 0 means none was reported.
inline int32_t packStaDisconnectDetail(uint8_t reason, int8_t rssi) {
  return static_cast<int32_t>(reason | (static_cast<uint8_t>(rssi) << 8));
}

// STA_CONNECTED arguments: the access point's MAC, its channel and its signal.
struct StaJoinArguments {
  int32_t argument1, argument2;
};
inline StaJoinArguments packStaJoin(const uint8_t (&bssid)[6], uint8_t channel, int8_t rssi) {
  return {static_cast<int32_t>(static_cast<uint32_t>(bssid[0]) << 24 | bssid[1] << 16 |
                               bssid[2] << 8 | bssid[3]),
          static_cast<int32_t>(static_cast<uint32_t>(bssid[4]) << 24 | bssid[5] << 16 |
                               channel << 8 | static_cast<uint8_t>(rssi))};
}

// SCALE_DISCONNECTED argument2: the library's status in 16 bits, a plain HCI
// reason unless SCALE_DROP_LOCAL is set. 0: older records, or no status.
constexpr int32_t SCALE_DROP_POWERED_OFF = 1 << 16;  // by the controller's own order
constexpr int32_t SCALE_DROP_LOCAL = 1 << 17;
inline int32_t packScaleDisconnect(const ScaleBleDiagnostics &link, bool poweredOff) {
  // NimBLE adds 0x200 to an HCI reason; its GAP events carry it either way.
  const bool local = link.disconnectOrigin != ScaleBleDisconnectOrigin::Gap;
  return (link.disconnectStatus & (local ? 0xFFFF : 0xFF)) | (local ? SCALE_DROP_LOCAL : 0) |
         (poweredOff ? SCALE_DROP_POWERED_OFF : 0);
}

// What an HCI reason says about who ended the link. A scale whose auto-off or
// button turns it off reports 0x13 or 0x15; which of the two is not told.
inline const char *scaleDropCause(uint8_t hciReason) {
  switch (hciReason) {
    case 0x08: return "signal lost";
    case 0x13: return "the scale ended it";
    case 0x15: return "the scale powered off";
    case 0x16: return "the controller ended it";
    case 0x3E: return "the connection never settled";
    default: return nullptr;
  }
}

// LINK_SIGNAL_* argument1: which link, its average and its last reading.
enum class DiagnosticLink : uint8_t { WIFI, SCALE };
inline int32_t packLinkSignal(DiagnosticLink link, int8_t average, int8_t last) {
  return static_cast<int32_t>(link) | static_cast<uint8_t>(average) << 8 |
         static_cast<uint8_t>(last) << 16;
}

// ESP-IDF wifi_err_reason_t values seen on home networks; others print as numbers.
inline const char *wifiDisconnectReasonName(uint32_t reason) {
  switch (reason) {
    case 2: return "auth expired";
    case 3: return "deauthenticated";
    case 8: return "disassociated";
    case 15: return "4-way timeout";
    case 200: return "beacon timeout";
    case 201: return "no AP found";
    case 202: return "auth failed";
    case 204: return "handshake timeout";
    default: return "";
  }
}

inline bool formatLifecycleDebugMessage(const DebugEvent &event, char *message,
                                        size_t capacity) {
  if (message == nullptr || capacity == 0) {
    return false;
  }
  char weightText[24] = {};
  char offsetText[24] = {};
  switch (event.code) {
    case DebugCode::SCHEDULED_RESTART_ARMED:
    case DebugCode::SCHEDULED_RESTART_DEFERRED:
    case DebugCode::SCHEDULED_RESTART_FIRED:
    case DebugCode::SCHEDULED_RESTART_SKIPPED:
      snprintf(message, capacity, "%s at %02ld:%02ld%s%s", debugCodeName(event.code),
               static_cast<long>(event.argument2 / 60), static_cast<long>(event.argument2 % 60),
               event.argument1 != 0 ? ": " : "",
               event.argument1 != 0 ? scheduledRestartCauseName(event.argument1) : "");
      return true;
    case DebugCode::BOOT_BANNER:
      snprintf(message, capacity, "firmware boot (bootId=%ld)", static_cast<long>(event.argument1));
      return true;
    case DebugCode::BOOT_CLOCK_SET:
      snprintf(message, capacity, "clock set %ld s after boot %ld",
               static_cast<long>(event.argument2), static_cast<long>(event.argument1));
      return true;
    case DebugCode::MACHINE_POWER_STATE: {
      const bool on = (event.argument1 & 1) != 0;
      const MachinePowerCause cause = static_cast<MachinePowerCause>(event.argument1 >> 8 & 0xFF);
      const int used = snprintf(message, capacity, "Power state: %s%s, cause=%s",
                                cause == MachinePowerCause::FIRST_READING ? ""
                                : on ? "standby -> " : "on -> ",
                                on ? "on" : "standby", machinePowerCauseName(cause));
      if (event.argument2 >= 0 && used > 0 && static_cast<size_t>(used) < capacity)
        snprintf(message + used, capacity - used, ", %ld s after it",
                 static_cast<long>(event.argument2));
      return true;
    }
    case DebugCode::MACHINE_REACHABLE:
      snprintf(message, capacity, event.argument1 >= 0 ? "%s after %ld s" : "%s",
               debugCodeName(event.code), static_cast<long>(event.argument1));
      return true;
    case DebugCode::MACHINE_CLOUD_FAILED:
    case DebugCode::WEBHOOK_DROPPED:
      snprintf(message, capacity, "%s: http=%ld err=0x%lx", debugCodeName(event.code),
               static_cast<long>(event.argument1), static_cast<unsigned long>(event.argument2));
      return true;
    case DebugCode::RELAY_CLOSED:
      if (event.argument1 <= 0) return false;
      snprintf(message, capacity, "%s (limit %ld s)", debugCodeName(event.code),
               static_cast<long>(event.argument1 / 1000));
      return true;
    case DebugCode::RELAY_OPENED:
      snprintf(message, capacity, "%s after %.1f s%s%s", debugCodeName(event.code),
               event.argument1 / 1000.0, event.argument2 != 0 ? ": " : "",
               event.argument2 != 0
                   ? relaySafetyFaultName(static_cast<RelaySafetyFault>(event.argument2)) : "");
      return true;
    case DebugCode::CONFIG_ACCEPTED:
    case DebugCode::CONFIG_PERSISTED:
      if (event.argument1 == 0) return false;
      snprintf(message, capacity, "%s (revision %lu)", debugCodeName(event.code),
               static_cast<unsigned long>(event.argument1));
      return true;
    case DebugCode::CONFIG_REJECTED:
      if (event.argument1 <= 0 || event.argument1 > UINT8_MAX) return false;
      snprintf(message, capacity, "%s: %s", debugCodeName(event.code),
               configValidationErrorName(static_cast<ConfigValidationError>(event.argument1)));
      return true;
    case DebugCode::MAINTENANCE_RESERVED:
      snprintf(message, capacity, "%s for %s (%lu)", debugCodeName(event.code),
               webCommandTypeName(static_cast<WebCommandType>(event.argument2)),
               static_cast<unsigned long>(event.argument1));
      return true;
    case DebugCode::MAINTENANCE_COMPLETED:
    case DebugCode::MAINTENANCE_CANCELED:
      snprintf(message, capacity, "%s (%lu)", debugCodeName(event.code),
               static_cast<unsigned long>(event.argument1));
      return true;
    case DebugCode::COMMAND_RETRY:
    case DebugCode::COMMAND_FAILED:
      snprintf(message, capacity, "%s (%lu, try %ld)", debugCodeName(event.code),
               static_cast<unsigned long>(event.argument1), static_cast<long>(event.argument2));
      return true;
    case DebugCode::NETWORK_RETRY:
      snprintf(message, capacity, "%s %ld in %ld ms", debugCodeName(event.code),
               static_cast<long>(event.argument1), static_cast<long>(event.argument2));
      return true;
    case DebugCode::BOOT_RESET_REASON:
      formatResetReasonLine(event.argument1, event.argument2, message, capacity);
      return true;
    case DebugCode::CRASH_CAPTURE:
      formatCrashHeadline({event.argument1, event.argument2}, message, capacity);
      return true;
    case DebugCode::CRASH_TEST:
      snprintf(message, capacity, "%s armed", crashTestModeName(event.argument1));
      return true;
    case DebugCode::TIME_SYNC_OK:  // A one-second step is only rounding.
      if (event.argument1 >= -1 && event.argument1 <= 1) return false;
      snprintf(message, capacity, "clock synchronized, moved %+ld s",
               static_cast<long>(event.argument1));
      return true;
    case DebugCode::BOOT_RECOVERY_STACK:
      snprintf(message, capacity, "%s left %ld B of loopTask stack unused",
               event.argument2 == 2 ? "factory reset" : "network access reset",
               static_cast<long>(event.argument1));
      return true;
    case DebugCode::BLE_LINK_PARAMS_OVERRIDDEN:
      snprintf(message, capacity,
               "scale asked for a %ld ms link interval; %ld ms applied",
               static_cast<long>(event.argument1), static_cast<long>(event.argument2));
      return true;
    case DebugCode::BOOT_SUBSYSTEM:
      snprintf(message, capacity, "%s=%s",
               bootSubsystemName(event.argument1),
               event.argument2 != 0 ? "ok" : "fail");
      return true;
    case DebugCode::BOOT_RUNTIME_CONFIG:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      formatWeightCentigrams(event.argument2, offsetText, sizeof(offsetText));
      snprintf(message, capacity, "runtime config goal=%s offset=%s",
               weightText, offsetText);
      return true;
    case DebugCode::CIRCUIT_ARM_FAILED:
      snprintf(message, capacity, "cannot close the machine circuit: %s",
               circuitArmFailReasonName(event.argument1 >= 0 && event.argument1 <= UINT8_MAX
                                            ? static_cast<CircuitArmFailReason>(event.argument1)
                                            : CircuitArmFailReason{}));
      return true;
    case DebugCode::CYCLE_STARTED:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      formatWeightCentigrams(event.argument2, offsetText, sizeof(offsetText));
      snprintf(message, capacity, "cycle started; goal=%s offset=%s",
               weightText, offsetText);
      return true;
    case DebugCode::NO_SCALE_SHOT_GUARD_BLOCKED:
      snprintf(message, capacity, "no-scale BBW shot blocked");
      return true;
    case DebugCode::NO_SCALE_SHOT_GUARD_ARMED:
      snprintf(message, capacity, "no-scale BBW guard armed");
      return true;
    case DebugCode::NO_SCALE_SHOT_GUARD_CONSUMED:
      snprintf(message, capacity, "no-scale BBW guard consumed");
      return true;
    case DebugCode::CUP_START_GUARD_BLOCKED:
      snprintf(message, capacity, "brew blocked: cup required");
      return true;
    case DebugCode::CYCLE_ENDED:
      snprintf(message, capacity, "cycle ended by %s",
               endReasonDebugName(static_cast<EndReason>(event.argument1)));
      return true;
    case DebugCode::PADDLE_ENDS_SHOT:
    case DebugCode::PADDLE_STARTS_RINSE:
    case DebugCode::PADDLE_KEEPS_RUNNING:
    case DebugCode::PADDLE_TO_NATURAL:
      snprintf(message, capacity, "%s%s (%s mode)", debugCodeName(event.code),
               event.code == DebugCode::PADDLE_KEEPS_RUNNING ? "; ON then OFF stops it"
               : event.code == DebugCode::PADDLE_TO_NATURAL  ? "; OFF stops it"
                                                             : "",
               paddleModeId(static_cast<uint8_t>(event.argument1)));
      return true;
    case DebugCode::DRIP_LEARN_SKIPPED: {
      // A disturbance carries its time (ms since the circuit closed), any
      // other skip the drip it would have needed.
      const uint8_t note = static_cast<uint8_t>(event.argument1);
      char detail[40] = "";
      if (event.argument2 != INT32_MIN && dripLearnNoteIsDisturbance(note)) {
        snprintf(detail, sizeof(detail), " at %.1f s", event.argument2 / 1000.0);
      } else if (event.argument2 != INT32_MIN) {
        formatWeightCentigrams(event.argument2, weightText, sizeof(weightText));
        snprintf(detail, sizeof(detail), " (needed %s)", weightText);
      }
      snprintf(message, capacity, "drip learning skipped: %s%s; correction unchanged",
               dripLearnNoteText(note), detail);
      return true;
    }
    case DebugCode::SHOT_STOP_FORECAST: {
      char predicted[32] = "no predicted stop";
      if (event.argument2 != 0)
        snprintf(predicted, sizeof(predicted), "predicted stop at %.1f s", event.argument2 / 1000.0);
      snprintf(message, capacity, "%s: %.2f g/s; %s", debugCodeName(event.code),
               event.argument1 / 1000.0, predicted);
      return true;
    }
    case DebugCode::DRIP_SETTLED:
    case DebugCode::DRIP_READING_REFUSED:
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      formatWeightCentigrams(event.argument2, offsetText, sizeof(offsetText));
      if (event.code == DebugCode::DRIP_SETTLED)
        snprintf(message, capacity, "drip settled at %s; the yield stays at %s or more", weightText,
                 offsetText);
      else
        snprintf(message, capacity, "post-stop reading %s ignored: %s %s", weightText,
                 event.argument1 > event.argument2 ? "above the drip ceiling" : "below", offsetText);
      return true;
    case DebugCode::DRIP_LEARNED: {
      const int step = event.argument2 >> 8;
      char detail[40] = "";
      if (step == DRIP_LEARNED_STEP)
        snprintf(detail, sizeof(detail), "; two shots agree on a new drip");
      else if (step != 0)
        snprintf(detail, sizeof(detail), "; quick start shot %d", step);
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      snprintf(message, capacity, "drip correction now %s, learning speed %d%%%s", weightText,
               static_cast<int>(event.argument2 & 0xFF), detail);
      return true;
    }
    case DebugCode::SHOT_YIELD_CHOSEN: {
      const int used = snprintf(message, capacity, "yield: %s",
                                yieldRuleText(static_cast<uint32_t>(event.argument2)));
      formatWeightCentigrams(event.argument1, weightText, sizeof(weightText));
      if (event.argument1 != INT16_MIN && used > 0 && static_cast<size_t>(used) < capacity)
        snprintf(message + used, capacity - used, " (not used: %s)", weightText);
      return true;
    }
    case DebugCode::MACHINE_STOP_UNCONFIRMED:
      snprintf(message, capacity, "%s",
               event.argument1 == 1
                   ? "The machine still pours after the stop press: pressing once more"
                   : "Stop not confirmed: water may still be running");
      return true;
    case DebugCode::SCALE_TIMER_NOT_RUNNING:
      snprintf(message, capacity,
               "Scale timer did not run: the scale accepted the start, but its timer stayed at %.1f s",
               static_cast<double>(event.argument1) / 1000.0);
      return true;
    case DebugCode::SYSTEM_LOG_OVERRUN:
      snprintf(message, capacity, "diagnostic log overrun dropped=%ld",
               static_cast<long>(event.argument1));
      return true;
    case DebugCode::HEALTH_HEAP_LOW:
      snprintf(message, capacity,
               "health heap low free=%ld largest=%ld (limits %lu/%lu bytes)",
               static_cast<long>(event.argument1),
               static_cast<long>(event.argument2),
               static_cast<unsigned long>(HEALTH_HEAP_FREE_ALERT_BYTES),
               static_cast<unsigned long>(HEALTH_HEAP_LARGEST_ALERT_BYTES));
      return true;
    case DebugCode::HEALTH_HEAP_RESTART:
      snprintf(message, capacity, "health heap restart free=%ld largest=%ld",
               static_cast<long>(event.argument1), static_cast<long>(event.argument2));
      return true;
    case DebugCode::HEALTH_STACK_LOW:
      snprintf(message, capacity, "health stack low loop=%ld scale=%ld bytes",
               static_cast<long>(event.argument1), static_cast<long>(event.argument2));
      return true;
    case DebugCode::HEALTH_LOOP_GAP: {
      // argument2 is the loop's own CPU inside the gap; older records hold 0.
      const int used = snprintf(message, capacity,
                                "health loop gap high max=%ld ms (limit %lu ms)",
                                static_cast<long>(event.argument1),
                                static_cast<unsigned long>(HEALTH_LOOP_GAP_ALERT_MS));
      if (event.argument2 > 0 && used > 0 && static_cast<size_t>(used) < capacity)
        snprintf(message + used, capacity - used, " loop cpu=%ld us",
                 static_cast<long>(event.argument2));
      return true;
    }
    case DebugCode::HEALTH_LOOP_GAP_EPISODE:
      snprintf(message, capacity, "health loop gap episode max=%ld ms over %ld s",
               static_cast<long>(event.argument1), static_cast<long>(event.argument2));
      return true;
    case DebugCode::HEALTH_LOOP_GAP_STACK:
      snprintf(message, capacity, "loop blocked %ld ms into a %ld ms gap",
               static_cast<long>(event.argument2), static_cast<long>(event.argument1));
      return true;
    case DebugCode::MACHINE_MUX_WAIT:
      snprintf(message, capacity, "machine service mux wait=%ld us hold=%ld us",
               static_cast<long>(event.argument1), static_cast<long>(event.argument2));
      return true;
    case DebugCode::STA_FAILED: {
      const int used = snprintf(message, capacity,
                                "station connection failed: %s (status %ld)",
                                wifiStatusName(event.argument1),
                                static_cast<long>(event.argument1));
      const uint32_t reason = static_cast<uint32_t>(event.argument2) & 0xFFu;
      if (reason != 0 && used > 0 && static_cast<size_t>(used) < capacity) {
        const char *name = wifiDisconnectReasonName(reason);
        snprintf(message + used, capacity - used, " reason=%lu%s%s rssi=%d dBm",
                 static_cast<unsigned long>(reason), name[0] != '\0' ? " " : "",
                 name, static_cast<int8_t>(event.argument2 >> 8));
      }
      return true;
    }
    case DebugCode::STA_CONNECTED: {
      if (event.argument1 == 0 && event.argument2 == 0) return false;
      const uint32_t high = static_cast<uint32_t>(event.argument1);
      const uint32_t low = static_cast<uint32_t>(event.argument2);
      snprintf(message, capacity, "Wi-Fi joined ch %u %02X:%02X:%02X:%02X:%02X:%02X at %d dBm",
               static_cast<unsigned>(low >> 8 & 0xFFU), static_cast<unsigned>(high >> 24),
               static_cast<unsigned>(high >> 16 & 0xFFU), static_cast<unsigned>(high >> 8 & 0xFFU),
               static_cast<unsigned>(high & 0xFFU), static_cast<unsigned>(low >> 24),
               static_cast<unsigned>(low >> 16 & 0xFFU), static_cast<int8_t>(low));
      return true;
    }
    case DebugCode::LINK_SIGNAL_WEAK:
    case DebugCode::LINK_SIGNAL_RECOVERED: {
      const bool weak = event.code == DebugCode::LINK_SIGNAL_WEAK;
      char spell[24] = {};
      formatResetUptime(static_cast<uint32_t>(event.argument2), spell, sizeof(spell));
      snprintf(message, capacity, "%s signal %s: average %d dBm, last %d%s%s",
               static_cast<uint8_t>(event.argument1) == static_cast<uint8_t>(DiagnosticLink::SCALE)
                   ? "Scale" : "Wi-Fi",
               weak ? "weak" : "recovered", static_cast<int8_t>(event.argument1 >> 8),
               static_cast<int8_t>(event.argument1 >> 16), weak ? "" : ", weak for ",
               weak ? "" : spell);
      return true;
    }
    case DebugCode::SCALE_SCAN_STARTED:
      snprintf(message, capacity, "scale scan started (%s, intensity=%s)",
               event.argument1 == SCALE_SCAN_TARGET_PREFERRED ? "preferred"
                                                              : "any",
               bleScanIntensityName(clampBleScanIntensity(
                   static_cast<uint8_t>(event.argument2))));
      return true;
    case DebugCode::SCALE_SCAN_WAITING:
      snprintf(message, capacity, "scale scan waiting: %s",
               event.argument1 == SCALE_SCAN_WAIT_OTHER_SCALE
                   ? "other scale seen"
                   : "no advertisement");
      return true;
    case DebugCode::SCALE_GATT_CONNECTING:
      snprintf(message, capacity, "scale GATT connecting (%s)",
               event.argument1 == SCALE_SCAN_TARGET_PREFERRED ? "preferred"
                                                              : "any");
      return true;
    case DebugCode::SCALE_CONNECT_ATTEMPT_FAILED:
      snprintf(message, capacity,
               "scale GAP connect attempt %ld failed (step=%s)",
               static_cast<long>(event.argument1),
               scaleConnectStepDebugName(event.argument2));
      return true;
    case DebugCode::SCALE_CONNECT_FAILED:
      snprintf(message, capacity, "scale connect failed: %s (step=%s)",
               scaleDisconnectReasonDebugName(event.argument1),
               scaleConnectStepDebugName(event.argument2));
      return true;
    case DebugCode::SCALE_CONNECTED:
      if (event.argument1 == 0) return false;
      snprintf(message, capacity, "scale connected #%lu",
               static_cast<unsigned long>(event.argument1));
      return true;
    case DebugCode::SCALE_DISCONNECTED: {
      const unsigned status = static_cast<unsigned>(event.argument2 & 0xFFFF);
      const char *cause = (event.argument2 & SCALE_DROP_POWERED_OFF) != 0
                              ? "the controller turned it off"
                          : (event.argument2 & SCALE_DROP_LOCAL) == 0
                              ? scaleDropCause(static_cast<uint8_t>(status)) : nullptr;
      if (cause == nullptr && event.argument1 > 0)
        cause = scaleDisconnectReasonDebugName(event.argument1);
      char code[16] = {};
      if (status != 0) snprintf(code, sizeof(code), " (0x%02X)", status);
      snprintf(message, capacity, "scale disconnected%s%s%s", cause != nullptr ? ": " : "",
               cause != nullptr ? cause : "", code);
      return true;
    }
    case DebugCode::SCALE_PACKET_GAP:
      snprintf(message, capacity, "scale packet gap seq=%ld dt=%ld ms",
               static_cast<long>(event.argument1),
               static_cast<long>(event.argument2));
      return true;
    case DebugCode::OTA_UPLOAD_STARTED:
      snprintf(message, capacity, "OTA upload started size=%ld KiB",
               static_cast<long>(event.argument1));
      return true;
    case DebugCode::OTA_IMAGE_STAGED:
      snprintf(message, capacity, "OTA image staged size=%ld KiB packed=0x%08lx",
               static_cast<long>(event.argument1),
               static_cast<unsigned long>(event.argument2));
      return true;
    case DebugCode::OTA_UPLOAD_REJECTED:
      snprintf(message, capacity, "OTA upload rejected reason=%s at %ld KiB",
               otaResultName(static_cast<OtaResult>(event.argument1)),
               static_cast<long>(event.argument2));
      return true;
    case DebugCode::OTA_FLASH_COMMITTED:
      snprintf(message, capacity,
               "OTA boot image switched packed=0x%08lx; restarting",
               static_cast<unsigned long>(event.argument1));
      return true;
    case DebugCode::OTA_ROLLBACK_ARMED:
      snprintf(message, capacity,
               "OTA rollback armed after %ld s without a Web UI",
               static_cast<long>(event.argument1));
      return true;
    default:
      return false;
  }
}

// One text rendering of an event for the USB console and the WebUI log.
inline void formatDebugEventMessage(const DebugEvent &event, char *message,
                                    size_t capacity, const char *firmwareVersion) {
  if (message == nullptr || capacity == 0) {
    return;
  }
  if (event.text[0] != '\0') {
    // A structured code keeps its headline; the emitter's detail follows it,
    // as one more field after the power state's comma-separated ones. A link's
    // detail brings its own punctuation.
    if (formatScaleSampleDebugMessage(event, message, capacity) ||
        formatPersistDebugMessage(event, message, capacity) ||
        formatLifecycleDebugMessage(event, message, capacity)) {
      const size_t used = strlen(message);
      if (used + 1 < capacity)
        snprintf(message + used, capacity - used, "%s%s",
                 event.code == DebugCode::MACHINE_POWER_STATE       ? ", "
                 : event.text[0] == ',' || event.text[0] == ':' ? "" : " ",
                 event.text);
    } else {
      copyCString(message, capacity, event.text);
    }
    return;
  }
  if (event.code == DebugCode::BOOT_BANNER) {
    snprintf(message, capacity, "Open Brew by Weight %s (bootId=%ld)",
             firmwareVersion, static_cast<long>(event.argument1));
    return;
  }
  if (event.code == DebugCode::STATE_TRANSITION &&
      event.argument1 >= static_cast<int32_t>(StopperState::REQUIRES_OFF) &&
      event.argument1 <= static_cast<int32_t>(StopperState::MANUAL_NO_SCALE) &&
      event.argument2 >= static_cast<int32_t>(StopperState::REQUIRES_OFF) &&
      event.argument2 <= static_cast<int32_t>(StopperState::MANUAL_NO_SCALE)) {
    snprintf(message, capacity, "%s -> %s",
             stopperStateName(static_cast<StopperState>(event.argument1)),
             stopperStateName(static_cast<StopperState>(event.argument2)));
    return;
  }
  if (formatScaleSampleDebugMessage(event, message, capacity) ||
      formatPersistDebugMessage(event, message, capacity) ||
      formatLifecycleDebugMessage(event, message, capacity)) {
    return;
  }
  if ((event.code == DebugCode::WEB_COMMAND_ACCEPTED ||
       event.code == DebugCode::WEB_COMMAND_REJECTED) &&
      event.argument1 >= static_cast<int32_t>(WebCommandType::REMOTE_ON) &&
      event.argument1 <=
          static_cast<int32_t>(WebCommandType::MAINTENANCE_COMPLETE)) {
    snprintf(message, capacity, "%s: %s", debugCodeName(event.code),
             webCommandTypeName(
                 static_cast<WebCommandType>(event.argument1)));
    return;
  }
  copyCString(message, capacity, debugCodeName(event.code));
}
