"use strict";
import * as R from "./runtime.js?v=__FW_ASSET_TAG__";
const $ = R.$;
function scaleHistoryLabel(e) {
  const m = (e && e.mac) || "";
  if (!m) return "";
  return (
    ((e.friendlyName && String(e.friendlyName).trim()) ||
      (e.name && String(e.name).trim()) ||
      __WEBUI_TEXT__("runtime.unknown_2")) +
    " — " +
    m
  );
}
function updatePreferredScaleSelect(s) {
  const sel = $("preferredScaleSelect"),
    hint = $("preferredScalePauseHint");
  if (!sel) return;
  const pauseMs = (s.scale && s.scale.macCachePauseRemainingMs) || 0;
  if (hint)
    hint.textContent =
      pauseMs > 0
        ? R.sub(__WEBUI_TEXT__("runtime.waiting_to_look_for_a_scale"), [Math.ceil(pauseMs / 1000)])
        : "";
  sel.disabled = !R.controlsMutable;
  const history = s.scale && Array.isArray(s.scale.history) ? s.scale.history : [],
    preferred = (s.scale && s.scale.preferredMac) || "",
    prev = sel.value,
    keep = sel.dataset.pending === "1",
    draft = sel.selectedOptions && sel.selectedOptions[0],
    list = document.createElement("select");
  if (!preferred || (keep && !prev)) {
    const first = document.createElement("option"),
      mode = s.config && s.config.scaleMacCacheMode;
    first.value = "";
    first.textContent =
      mode === "only" || mode === "prefer"
        ? __WEBUI_TEXT__("runtime.first_detected")
        : __WEBUI_TEXT__("runtime.no_preferred");
    list.appendChild(first);
  }
  const seen = {};
  history.forEach((e) => {
    const mac = e && e.mac;
    if (!mac || seen[mac]) return;
    seen[mac] = 1;
    const o = document.createElement("option");
    o.value = mac;
    o.dataset.name = (e.name && String(e.name).trim()) || "";
    o.textContent = scaleHistoryLabel(e);
    list.appendChild(o);
  });
  if (preferred && !seen[preferred]) {
    const o = document.createElement("option");
    o.value = preferred;
    o.dataset.name =
      (s.scale && s.scale.preferredName && String(s.scale.preferredName).trim()) || "";
    o.textContent =
      ((s.scale && s.scale.preferredName && String(s.scale.preferredName).trim()) ||
        __WEBUI_TEXT__("runtime.unknown_2")) +
      " — " +
      preferred;
    list.appendChild(o);
  }
  if (keep && prev && !seen[prev] && prev !== preferred && draft) {
    const o = document.createElement("option");
    o.value = prev;
    o.dataset.name = draft.dataset.name || "";
    o.textContent = draft.textContent;
    list.appendChild(o);
  }
  // Rebuild only on change: a poll must not close an open list.
  if (sel.innerHTML !== list.innerHTML) sel.innerHTML = list.innerHTML;
  sel.value = keep ? prev : preferred || "";
  R.updateScalePreferenceOptions();
  const opt = sel.selectedOptions && sel.selectedOptions[0];
  R.updateScaleRenameUi(
    "preferredScaleSelectRenameWrap",
    sel.value || "",
    opt && opt.dataset ? String(opt.dataset.name || "") : "",
  );
}
function brewWarningList() {
  // Suppress only the empty-field "is required" result: it fires mid-typing
  // and is self-evident. Everything else is a true statement about the
  // pending set as a whole and self-clears as typing completes.
  return validateBrewClient().filter((e) => !e.required);
}
function refreshBrewWarnings() {
  if (!$("goalWeightG")) return;
  const warnings = brewWarningList(),
    sig = warnings.map((e) => e.id + "\u0001" + e.msg).join("\u0002");
  // Unchanged signature ⇒ zero DOM writes: poll refreshes never flicker the
  // warnings and never disturb red save errors on other fields.
  if (sig === R.uiState.brewWarnSig) return;
  R.uiState.brewWarnSig = sig;
  R.clearBrewWarningsDom();
  for (const { id, msg } of warnings) {
    const el = $(id);
    if (!el) continue;
    el.classList.add("fieldWarn");
    el.setAttribute("aria-invalid", "true");
    const s = document.createElement("small");
    s.className = "fieldWarning";
    s.id = "brewWarn" + ++R.uiState.brewWarnSeq;
    s.textContent = msg;
    (el.closest("label") || el.parentElement).appendChild(s);
    // One field can carry several warnings; link them all like markFieldError.
    const prev = el.getAttribute("aria-describedby");
    el.setAttribute("aria-describedby", (prev ? prev + " " : "") + s.id);
  }
  const chip = $("brewConflictChip");
  if (chip) {
    chip.classList.toggle("hidden", !warnings.length);
    chip.textContent = warnings.length
      ? R.plural(__WEBUI_TEXT__("settings.conflicts_will_block_saving"), warnings.length)
      : "";
  }
}
// After a failed save, red brew errors hand over to the live yellow state on
// the next edit anywhere in the panel. Scoped to brew fields so machine
// config red errors survive brew keystrokes.

function clearBrewFieldErrors() {
  for (const el of R.settingsSectionEls("brew")) {
    el.classList.remove("invalid");
    const host = el.closest("label") || el.parentElement;
    host.querySelectorAll("small.fieldError").forEach((s) => s.remove());
    // Rebuild the aria pairing from the smalls that survive the handover:
    // the signature-skip renderer will not rewrite an unchanged set.
    R.refreshFieldAria(el);
  }
}
function validateMachineClient() {
  const m = document.documentElement.classList.contains("momentaryMachine");
  const reedMachine = m && document.documentElement.classList.contains("reedMachine");
  let e =
    rangeCheck("rinseGestureS", 0.1, 5, __WEBUI_TEXT__("runtime.rinse_gesture"), {
      unit: __WEBUI_TEXT__("runtime.s"),
    }) ||
    rangeCheck("rinseDurationS", 0.5, 10, __WEBUI_TEXT__("runtime.rinse_duration"), {
      unit: __WEBUI_TEXT__("runtime.s"),
    }) ||
    (m
      ? rangeCheck("stopPulseMs", 50, 1000, __WEBUI_TEXT__("runtime.auto_stop_pulse"), {
          int: 1,
        }) ||
        rangeCheck("maxSinglePressMs", 100, 5000, __WEBUI_TEXT__("runtime.single_press_limit"), {
          int: 1,
        }) ||
        (reedMachine
          ? rangeCheck(
              "reedConfirmTimeoutS",
              0.2,
              5,
              __WEBUI_TEXT__("runtime.reed_confirm_timeout"),
              { unit: __WEBUI_TEXT__("runtime.s") },
            )
          : "") ||
        // Reed builds ship no switch-only fields.
        ($("shotReactTimeoutS") &&
          rangeCheck("shotReactTimeoutS", 3, 30, __WEBUI_TEXT__("runtime.shot_reaction_timeout"), {
            int: 1,
            unit: __WEBUI_TEXT__("runtime.s"),
          }))
      : rangeCheck(
          "paddleReturnReminderMaxDurationMin",
          1,
          60,
          __WEBUI_TEXT__("runtime.paddle_limit"),
          { int: 1, unit: __WEBUI_TEXT__("runtime.min") },
        )) ||
    rangeCheck("retareWindowS", 0.5, 10, __WEBUI_TEXT__("runtime.retare_window"), {
      unit: __WEBUI_TEXT__("runtime.s"),
    }) ||
    rangeCheck("postTareBaselineGraceS", 0.5, 10, __WEBUI_TEXT__("runtime.post_tare_grace"), {
      unit: __WEBUI_TEXT__("runtime.s"),
    }) ||
    rangeCheck("minimumCupWeightG", 1, 500, __WEBUI_TEXT__("runtime.min_cup_weight"), {
      unit: __WEBUI_TEXT__("runtime.g"),
    }) ||
    rangeCheck("cupRemovedWeightG", -50, -0.1, __WEBUI_TEXT__("runtime.cup_removed"), {
      unit: __WEBUI_TEXT__("runtime.g"),
    }) ||
    rangeCheck("retareStabilitySamples", 2, 10, __WEBUI_TEXT__("runtime.retare_samples"), {
      int: 1,
    }) ||
    rangeCheck("retareStabilityToleranceG", 0.1, 20, __WEBUI_TEXT__("runtime.retare_tolerance"), {
      unit: __WEBUI_TEXT__("runtime.g"),
    }) ||
    rangeCheck("retareStabilityMaxGapS", 0.1, 5, __WEBUI_TEXT__("runtime.retare_sample_gap"), {
      unit: __WEBUI_TEXT__("runtime.s"),
    }) ||
    rangeCheck(
      "retareStabilityMinDurationS",
      0,
      2,
      __WEBUI_TEXT__("runtime.retare_min_stable_time"),
      { unit: __WEBUI_TEXT__("runtime.s") },
    ) ||
    rangeCheck(
      "scaleTimerStopExtraDelayMs",
      0,
      1000,
      __WEBUI_TEXT__("runtime.scale_timer_stop_extra_delay"),
      { int: 1, unit: __WEBUI_TEXT__("runtime.ms") },
    ) ||
    rangeCheck("dripDelayS", 0, 10, __WEBUI_TEXT__("runtime.drip_delay"), {
      unit: __WEBUI_TEXT__("runtime.s"),
    }) ||
    rangeCheck("dripSettleS", 1, 10, __WEBUI_TEXT__("runtime.drip_settle"), {
      unit: __WEBUI_TEXT__("runtime.s"),
    }) ||
    rangeCheck(
      "dripMaxWaitS",
      Math.max(5, R.number("dripDelayS") || 0),
      25,
      __WEBUI_TEXT__("runtime.drip_max_wait"),
      { unit: __WEBUI_TEXT__("runtime.s") },
    ) ||
    rangeCheck("lastShotCooldownMin", 5, 240, __WEBUI_TEXT__("runtime.last_shot_cooldown"), {
      int: 1,
      unit: __WEBUI_TEXT__("runtime.min"),
    });
  if (e) return e;
  const rg = R.number("rinseGestureS"),
    rd = R.number("rinseDurationS"),
    rw = R.number("retareWindowS"),
    wall = R.formNumber("operationalWallS"),
    samples = R.number("retareStabilitySamples"),
    gap = R.number("retareStabilityMaxGapS"),
    minStab = R.number("retareStabilityMinDurationS");
  if (Number.isFinite(wall)) {
    if (!m) {
      if (!(rg < wall))
        return {
          id: "rinseGestureS",
          msg: R.sub(__WEBUI_TEXT__("runtime.rinse_gesture_must_be_machine_circuit_limit"), [wall]),
        };
      if (rd > wall)
        return {
          id: "rinseDurationS",
          msg: R.sub(__WEBUI_TEXT__("runtime.rinse_duration_must_be_machine_circuit_limit"), [
            wall,
          ]),
        };
    }
    if (rw > wall)
      return {
        id: "retareWindowS",
        msg: R.sub(__WEBUI_TEXT__("runtime.retare_window_must_be_machine_circuit_limit"), [wall]),
      };
  }
  if (minStab > rw)
    return {
      id: "retareStabilityMinDurationS",
      msg: __WEBUI_TEXT__("runtime.stable_time_must_fit_the_retare_window"),
    };
  if (minStab > 0 && minStab > samples * gap)
    return {
      id: "retareStabilityMinDurationS",
      msg: __WEBUI_TEXT__("runtime.stable_time_must_fit_samples_sample_gap"),
    };
  if ($("canTareStartTimer").checked && !$("autoTare").checked)
    return {
      id: "canTareStartTimer",
      msg: __WEBUI_TEXT__("runtime.bookoo_combination_requires_shot_start_tare"),
    };
  if (!m) {
    const iv = +$("paddleReturnReminder").value || 0,
      lim = $("paddleReturnReminderMaxDurationMin")
        ? R.number("paddleReturnReminderMaxDurationMin")
        : 0;
    if (lim * 60 < iv)
      return {
        id: "paddleReturnReminderMaxDurationMin",
        msg: R.sub(__WEBUI_TEXT__("runtime.paddle_limit_must_be_reminder_interval"), [iv]),
      };
  }
  return null;
}
function machinePayload() {
  const reminder = $("paddleReturnReminder");
  return {
    preferredScaleMac: $("preferredScaleSelect")?.value,
    rinseEnabled: $("rinseEnabled").checked,
    rinseGestureMs: R.sToMs("rinseGestureS"),
    rinseDurationMs: R.sToMs("rinseDurationS"),
    rinseDoubleFlickStandby: $("rinseDoubleFlickStandby")?.checked,
    rinseByMachine: $("rinseByMachine")?.checked,
    retareWindowMs: R.sToMs("retareWindowS"),
    minimumCupWeightG: R.number("minimumCupWeightG"),
    cupRemovedWeightG: R.number("cupRemovedWeightG"),
    retareStabilitySamples: R.number("retareStabilitySamples"),
    retareStabilityToleranceG: R.number("retareStabilityToleranceG"),
    retareStabilityMaxGapMs: R.sToMs("retareStabilityMaxGapS"),
    retareStabilityMinDurationMs: R.sToMs("retareStabilityMinDurationS"),
    autoTare: $("autoTare").checked,
    autoTareOutsideBrew: $("autoTareOutsideBrew").checked,
    retareAccessoryOutsideBrew: $("retareAccessoryOutsideBrew").checked,
    postTareBaselineGraceMs: R.sToMs("postTareBaselineGraceS"),
    scaleMacCacheMode: ["first", "prefer", "only"].includes($("scalePreference")?.value)
      ? $("scalePreference").value
      : "only",
    paddleMode: $("paddleMode")
      ? ["auto", "natural", "original"].includes($("paddleMode").value)
        ? $("paddleMode").value
        : "natural"
      : undefined,
    stopPulseMs: $("stopPulseMs") ? R.number("stopPulseMs") : undefined,
    maxSinglePressMs: $("maxSinglePressMs") ? R.number("maxSinglePressMs") : undefined,
    momentaryStartEdge: $("momentaryStartEdge")
      ? ["press", "release"].includes($("momentaryStartEdge").value)
        ? $("momentaryStartEdge").value
        : "press"
      : undefined,
    reedConfirmTimeoutMs: $("reedConfirmTimeoutS") ? R.sToMs("reedConfirmTimeoutS") : undefined,
    assumeIdleWhenScaleConnects: $("assumeIdleWhenScaleConnects")?.checked ?? true,
    shotReactTimeoutS: $("shotReactTimeoutS") ? R.number("shotReactTimeoutS") || 0 : undefined,
    beanconquerorEndpoint: $("beanconquerorEndpoint").value,
    mahlkonigPushCadenceS: Number($("mahlkonigPushCadenceS").value) || 20,
    mahlkonigModel: $("mahlkonigModel").value,
    defaultPresetId: +$("defaultPresetSelect").value,
    canTareStartTimer: $("canTareStartTimer").checked,
    bookooVolume: Number($("bookooVolume").value),
    bookooKeepAwakeWhileMachineOn: $("bookooKeepAwakeWhileMachineOn").checked,
    manageScaleMode: $("manageScaleMode").checked,
    scaleTimerStopExtraDelayMs: R.number("scaleTimerStopExtraDelayMs"),
    dripDelayMs: R.sToMs("dripDelayS"),
    dripSettleMs: R.sToMs("dripSettleS"),
    dripMaxWaitMs: R.sToMs("dripMaxWaitS"),
    soundAlertsEnabled: $("soundAlertsEnabled").checked,
    firstDropBeep: $("firstDropBeep").checked,
    scaleConnectedLed: $("scaleConnectedLed").checked,
    paddleReturnReminderBeep: reminder ? !!+reminder.value : undefined,
    buzzerScaleLostBeep: $("buzzerScaleLostBeep").checked,
    buzzerAutoToManualGuardEndBeep: $("buzzerAutoToManualGuardEndBeep").checked,
    buzzerManualNoScaleBeep: $("buzzerManualNoScaleBeep").checked,
    buzzerBackflushReadyBeep: $("buzzerBackflushReadyBeep")?.checked,
    buzzerScaleConnectedBeep: $("buzzerScaleConnectedBeep").checked,
    buzzerScaleConnectedStockTone: $("buzzerScaleConnectedStockTone").checked,
    buzzerScaleLostStockTone: $("buzzerScaleLostStockTone").checked,
    buzzerExtendedPulseRate: R.extRate($("buzzerExtendedPulseRate").value),
    buzzerSlowExtendedPulseRate: R.extRate($("buzzerSlowExtendedPulseRate").value),
    alertOutputChannel: ["scale_only", "buzzer_only", "scale_priority"].includes(
      $("alertOutputChannel").value,
    )
      ? $("alertOutputChannel").value
      : "scale_priority",
    autoRetare: $("autoRetare").checked,
    paddleReturnReminderIntervalMs: reminder ? (+reminder.value || 30) * 1000 : undefined,
    paddleReturnReminderMaxDurationMs: reminder
      ? Math.round(R.number("paddleReturnReminderMaxDurationMin") * 60000)
      : undefined,
    noScaleBbwMode: $("noScaleBbwMode").value,
    noScaleAllowRinseWhileArmed: $("noScaleAllowRinseWhileArmed").checked,
    lastShotCooldownMs: Math.round(R.number("lastShotCooldownMin") * 6e4),
    ...Object.fromEntries(
      [
        "cupProtectionEnabled",
        "stopIfCupRemoved",
        "requireCupToStart",
        "avoidAccidentalTouchEnabled",
        "touchStopFallbackEnabled",
        "autoToManualGuardEnabled",
      ].map((k) => [k, $(k).checked]),
    ),
  };
}
function addBullseyePayload(p) {
  p.bullseyeMelodyEnabled = $("bullseyeMelodyEnabled").checked;
  p.bullseyeRtttl = $("bullseyeRtttl").value;
  return p;
}
function validateBullseyeClient() {
  const text = $("bullseyeRtttl").value;
  if (text.length > 500)
    return {
      id: "bullseyeRtttl",
      msg: __WEBUI_TEXT__("runtime.rtttl_must_be_at_most_500_characters"),
    };
  return null;
}
async function saveMachineConfig(patch) {
  const fail = __WEBUI_TEXT__("runtime.could_not_save_shared_settings"),
    sel = $("preferredScaleSelect");
  for (let retry = true; ; retry = false)
    try {
      await R.command("/api/v1/config", R.withBaseRev(patch), 1, "", fail);
      if (patch.preferredScaleMac !== undefined) {
        const applied = R.homeStatusCache()?.scale?.preferredMac || "";
        if (applied.toUpperCase() !== patch.preferredScaleMac.toUpperCase())
          throw new Error(__WEBUI_TEXT__("runtime.device_did_not_apply_the_change"));
        sel.dataset.pending = "0";
      }
      return true;
    } catch (e) {
      // The patch holds only this page's edits: resend it once on the newer
      // revision the Home stream brings (within 2 s).
      if (retry && e.code === "CONFIG_REVISION_STALE") {
        for (let i = 0; i < 20 && R.homeStatusCache()?.config.revision === patch.baseRevision; i++)
          await R.sleep(100);
        continue;
      }
      // Only the firmware parses RTTTL: a rejected tune is marked, not kept.
      if (e.code === "INVALID_FIELD" && "bullseyeRtttl" in patch)
        R.showFieldError("bullseyeRtttl", __WEBUI_TEXT__("settings.rtttl_not_saved"));
      else R.message(R.formatCommandError(fail, e), "error");
      return false;
    }
}
// Settings → Presets: the optional preset applied on the first scale connect
// after boot. It saves with the config section; the value rides the Home
// frame's config keys (SettingsStream only adds what Home does not carry).
// Rebuilt only when the rendered state changed, so a status repaint never
// closes an open list, and a pick still being saved stays shown.
let defaultPresetSig;
function renderDefaultPresetSelect() {
  const sel = $("defaultPresetSelect");
  if (!sel) return;
  const current = R.homeStatusCache()?.config?.defaultPresetId || 0;
  const sig = [current, !R.controlsMutable]
    .concat(R.presetState.items.map((p) => `${p.id}/${p.name}`))
    .join();
  if (sig === defaultPresetSig) return;
  defaultPresetSig = sig;
  const shown =
    R.uiState.configDirty && R.uiState.editedFields.has(sel.id) ? sel.value : String(current);
  sel.replaceChildren(
    new Option(__WEBUI_TEXT__("settings.default_preset_off"), "0"),
    ...R.presetState.items.map((p) => new Option(R.presetLabel(p.name), p.id)),
  );
  sel.value = shown;
  sel.disabled = !R.controlsMutable;
}
const LA_MARZOCCO_SWITCHES = [
  "ApplyTemperature",
  "ObserveState",
  "BoostScaleDetectionWhenOn",
  "ReduceScaleScanningWhenOff",
  "RecognizeWake",
  "PowerOnWithScale",
  "ShutdownWithScale",
  "ScaleOffWithMachine",
  "StandbyAfterShot",
  "StandbyWhenIdle",
  "BluetoothFallback",
];
const LA_MARZOCCO_STANDBY_DELAYS = ["StandbyAfterShotMinutes", "StandbyIdleMinutes"];
function laMarzoccoOptionField(id) {
  return id[0].toLowerCase() + id.slice(1) + (id === "RecognizeWake" ? "Gesture" : "");
}
// Shots and scale activity cancel cloud requests routinely: not an error.
function laMarzoccoErrorText(error) {
  if (error === "none" || error === "canceled") return "";
  return (
    {
      invalid_auth: __WEBUI_TEXT__("runtime.la_marzocco_error_auth"),
      policy_required: __WEBUI_TEXT__("runtime.la_marzocco_error_policy"),
      no_machines: __WEBUI_TEXT__("runtime.la_marzocco_error_no_machines"),
      clock_unsynchronized: __WEBUI_TEXT__("runtime.la_marzocco_error_clock"),
    }[error] || __WEBUI_TEXT__("runtime.la_marzocco_error_cloud")
  );
}
function renderLaMarzoccoMachines(machines, canEdit) {
  const list = $("laMarzoccoMachines"),
    key = machines.map((x) => x.serial).join();
  if (list.dataset.key !== key) {
    list.dataset.key = key;
    list.replaceChildren(
      ...machines.map((x) => {
        const label = document.createElement("label");
        label.className = "setupChoice";
        label.innerHTML =
          '<input type="radio" name="laMarzoccoMachine"><span><b></b><small></small></span>';
        label.firstChild.value = x.serial;
        label.querySelector("b").textContent = x.name || x.serial;
        label.querySelector("small").textContent = x.serial;
        return label;
      }),
    );
  }
  list.querySelectorAll("input").forEach((r) => (r.disabled = !canEdit));
  $("laMarzoccoSelectButton").disabled = !canEdit || !list.querySelector("input:checked");
}
function applyLaMarzoccoStatus(s) {
  const m = __LA_MARZOCCO__ && s.laMarzocco;
  if (!m) return;
  // The brew range is the machine's own, read by a cloud session: without
  // one there is no range and no brew temperature to set.
  const coffee = m.boiler?.coffee || {},
    ranged = coffee.targetMinDeciC > 0 && coffee.targetMaxDeciC > coffee.targetMinDeciC;
  const root = document.documentElement.classList,
    machineSettings = m.applyTemperature && m.accountConfigured;
  root.toggle("laMarzoccoMachineSettings", machineSettings);
  root.toggle("laMarzoccoTemperatureEnabled", machineSettings && ranged);
  // Steam power is a level on every machine but one whose steam boiler
  // reported it is set by temperature (Linea Mini).
  root.toggle("laMarzoccoSteamByLevel", m.boiler?.steam?.level !== "none");
  if (ranged && $("laMarzoccoBrewTargetC")) {
    $("laMarzoccoBrewTargetC").min = coffee.targetMinDeciC / 10;
    $("laMarzoccoBrewTargetC").max = coffee.targetMaxDeciC / 10;
  }
  const machines = m.machines || [],
    canEdit = R.controlsMutable,
    connected = m.accountConfigured,
    signingIn = !connected && ["queued", "authenticating", "listing"].includes(m.phase),
    changing = connected && R.uiState.laMarzoccoChange,
    offline = !m.staConnected || m.apActive,
    // A refused account reached the cloud: signing in again is the way out.
    noCloud = offline || (R.laMarzoccoNoCloud(m) && !m.accountProblem),
    local = m.route === "bluetooth",
    error = laMarzoccoErrorText(m.error),
    listing = changing && m.machineListing,
    shown = changing ? laMarzoccoErrorText(m.machineListError) : connected ? "" : error;
  if (!R.uiState.laMarzoccoDirty) {
    for (const id of LA_MARZOCCO_SWITCHES)
      $("laMarzocco" + id).checked = !!m[laMarzoccoOptionField(id)];
    $("laMarzoccoShutdownGrace").value = String(m.shutdownGraceSeconds || 0);
    for (const id of LA_MARZOCCO_STANDBY_DELAYS)
      $("laMarzocco" + id).value = String(m[laMarzoccoOptionField(id)]);
  }
  R.uiState.laMarzoccoChange = changing;
  // A lone listed machine is saved with the options above, once per page;
  // if that fails the choice pane takes over.
  if (connected) R.uiState.laMarzoccoSignInState = null;
  else if (
    !signingIn &&
    machines.length === 1 &&
    !["linking", "failed"].includes(R.uiState.laMarzoccoSignInState)
  ) {
    R.uiState.laMarzoccoSignInState = "linking";
    selectLaMarzocco(machines[0].serial);
  } else if (R.uiState.laMarzoccoSignInState === "pending" && !signingIn && error) {
    R.uiState.laMarzoccoSignInState = null;
    $("laMarzoccoPassword").focus();
  }
  const linking =
      R.uiState.laMarzoccoSignInState === "linking" && !connected && machines.length === 1,
    busy = signingIn || linking,
    choosing = changing || (!connected && !busy && machines.length > 0),
    stage = linking ? 2 : m.phase === "listing" ? 1 : 0,
    target = m.boiler?.coffee?.targetDeciC;
  $("laMarzoccoLegendHint").textContent =
    connected && !changing
      ? __WEBUI_TEXT__("runtime.la_marzocco_state_connected")
      : busy
        ? __WEBUI_TEXT__("runtime.la_marzocco_state_connecting")
        : choosing
          ? __WEBUI_TEXT__("runtime.la_marzocco_state_choose")
          : __WEBUI_TEXT__("runtime.not_connected");
  [...$("laMarzoccoSteps").children].forEach(
    (li, i) => (li.className = i < stage ? "ok" : i > stage ? "" : "on"),
  );
  $("laMarzoccoBusy").hidden = !busy;
  $("laMarzoccoSignIn").hidden = connected || choosing || busy;
  $("laMarzoccoChoose").hidden = !choosing;
  $("laMarzoccoConnected").hidden = !connected || changing;
  const flick = $("rinseDoubleFlickWrap");
  if (flick && flick.hidden === connected) {
    flick.hidden = !connected;
    R.updateConfigGroups(); // Quick rinse's summary names it only while it can act.
  }
  $("laMarzoccoWifiNote").classList.toggle("hidden", !offline);
  $("laMarzoccoCloudNote").classList.toggle("hidden", !noCloud);
  $("laMarzoccoConnectButton").disabled = !canEdit || offline;
  $("laMarzoccoConnectButton").classList.toggle("busy", busy);
  $("laMarzoccoProgress").textContent = listing
    ? __WEBUI_TEXT__("runtime.la_marzocco_progress_listing")
    : shown;
  $("laMarzoccoProgress").classList.toggle("error", !listing && !!shown);
  renderLaMarzoccoMachines(machines, canEdit);
  $("laMarzoccoCancelButton").disabled = !canEdit;
  $("laMarzoccoIdentity").innerText = connected ? m.selectedName + " · " + m.selectedSerial : "";
  $("laMarzoccoAccount").innerText = connected ? m.email : "";
  // Most actionable first: account, link, then the machine itself.
  const pill = $("laMarzoccoStatus"),
    power = m.optimisticOn ? "ON" : m.optimisticOff ? "OFF" : m.powerState,
    readiness = R.laMarzoccoReadiness(m),
    [label, tone, warm] = ["invalid_auth", "no_machines"].includes(m.error)
      ? [__WEBUI_TEXT__("runtime.la_marzocco_pill_account"), "error"]
      : m.error === "policy_required"
        ? [__WEBUI_TEXT__("runtime.la_marzocco_policy_required"), "error"]
        : m.apActive && !local
          ? [__WEBUI_TEXT__("runtime.ap_mode_paused"), "warn"]
          : m.error === "clock_unsynchronized" && !local
            ? [__WEBUI_TEXT__("runtime.la_marzocco_pill_clock"), "warn"]
            : (error || m.quality === "communication_error") && !local
              ? [__WEBUI_TEXT__("runtime.la_marzocco_pill_cloud"), "warn"]
              : !m.observeState
                ? [__WEBUI_TEXT__("runtime.la_marzocco_pill_monitoring_off"), ""]
                : m.machineOffline && !local
                  ? [__WEBUI_TEXT__("runtime.la_marzocco_pill_offline"), "warn"]
                  : readiness === "needs_water"
                    ? [__WEBUI_TEXT__("runtime.la_marzocco_pill_no_water"), "error"]
                    : power === "OFF"
                      ? [__WEBUI_TEXT__("runtime.la_marzocco_power_standby"), ""]
                      : power !== "ON"
                        ? [__WEBUI_TEXT__("runtime.la_marzocco_power_unknown"), ""]
                        : {
                            warming_up: [
                              __WEBUI_TEXT__("runtime.la_marzocco_pill_heating"),
                              "warn",
                              1,
                            ],
                            waiting_for_steam: [
                              __WEBUI_TEXT__("runtime.la_marzocco_pill_steam"),
                              "warn",
                              1,
                            ],
                            ready: [__WEBUI_TEXT__("runtime.la_marzocco_pill_ready"), "on", 1],
                          }[readiness] || [__WEBUI_TEXT__("runtime.la_marzocco_power_on"), "on", 1];
  pill.textContent = [
    label,
    warm && target ? R.sub(__WEBUI_TEXT__("settings.set_to_celsius"), [R.num(target / 10, 1)]) : "",
    local ? __WEBUI_TEXT__("runtime.over_bluetooth") : "",
    m.shotPaused ? __WEBUI_TEXT__("runtime.shot_paused") : "",
  ]
    .filter(Boolean)
    .join(" · ");
  pill.dataset.tone = tone;
  pill.title = error;
  $("laMarzoccoDisconnectButton").disabled = !canEdit;
  $("laMarzoccoChangeButton").disabled = !canEdit || noCloud;
  for (const id of LA_MARZOCCO_SWITCHES) $("laMarzocco" + id).disabled = !canEdit;
  updateLaMarzoccoDependentControls();
}
function updateLaMarzoccoDependentControls() {
  const canEdit = R.controlsMutable,
    observe = $("laMarzoccoObserveState").checked,
    on = $("laMarzoccoShutdownWithScale").checked;
  for (const deps of [$("laMarzoccoPowerDeps"), $("laMarzoccoScaleOffWrap")]) {
    deps.classList.toggle("fieldOff", !observe);
    deps.querySelectorAll("input").forEach((i) => (i.disabled = !canEdit || !observe));
  }
  $("laMarzoccoShutdownGrace").disabled = !canEdit || !on;
  $("laMarzoccoShutdownGraceWrap").classList.toggle("hidden", !on);
  // Each standby rule shows its delay while on; the delay is kept while off.
  $("laMarzoccoStandbyRules").classList.toggle("fieldOff", !observe);
  for (const [rule, delay] of [
    ["StandbyAfterShot", "StandbyAfterShotMinutes"],
    ["StandbyWhenIdle", "StandbyIdleMinutes"],
  ]) {
    const ruleOn = $("laMarzocco" + rule).checked;
    $("laMarzocco" + rule).disabled = !canEdit || !observe;
    $("laMarzocco" + delay).disabled = !canEdit || !observe || !ruleOn;
    $("laMarzocco" + delay + "Wrap").classList.toggle("hidden", !ruleOn);
  }
}
async function connectLaMarzocco() {
  const username = $("laMarzoccoUsername").value.trim(),
    password = $("laMarzoccoPassword").value;
  if (!username || !$("laMarzoccoUsername").validity.valid) {
    R.showFieldError("laMarzoccoUsername", __WEBUI_TEXT__("runtime.enter_valid_email"));
    return false;
  }
  if (!password) {
    R.showFieldError("laMarzoccoPassword", __WEBUI_TEXT__("runtime.enter_password"));
    return false;
  }
  $("laMarzoccoConnectButton").classList.add("busy");
  const ok = await R.command(
    "/api/v1/machine/la-marzocco",
    { action: "connect", username, password },
    false,
    __WEBUI_TEXT__("runtime.la_marzocco_connection_queued"),
    __WEBUI_TEXT__("runtime.la_marzocco_action_failed"),
  );
  $("laMarzoccoPassword").value = "";
  R.uiState.laMarzoccoSignInState = ok ? "pending" : null;
  return ok;
}
async function selectLaMarzocco(serial) {
  const ok = await saveLaMarzoccoSettings("select", serial);
  if (ok) $("laMarzoccoLinkedNote").hidden = false;
  else R.uiState.laMarzoccoSignInState = "failed";
  if (ok && R.uiState.laMarzoccoChange) endLaMarzoccoChange();
  return ok;
}
// Back to the saved machine; nothing was changed on the device.
function endLaMarzoccoChange() {
  R.uiState.laMarzoccoChange = false;
  $("laMarzoccoChoose").hidden = !($("laMarzoccoConnected").hidden = false);
  $("laMarzoccoProgress").textContent = "";
}
function laMarzoccoPayload() {
  return Object.fromEntries([
    ...LA_MARZOCCO_SWITCHES.map((id) => [laMarzoccoOptionField(id), $("laMarzocco" + id).checked]),
    ...LA_MARZOCCO_STANDBY_DELAYS.map((id) => [
      laMarzoccoOptionField(id),
      Number($("laMarzocco" + id).value),
    ]),
    ["shutdownGraceSeconds", Number($("laMarzoccoShutdownGrace").value) || 0],
  ]);
}
// Select sends every option with the chosen machine; save is a patch that
// keeps the saved transport.
function saveLaMarzoccoSettings(action, serial, options = laMarzoccoPayload()) {
  return R.command(
    "/api/v1/machine/la-marzocco",
    { action, ...options, ...(action === "select" ? { serial, connectionType: "websocket" } : {}) },
    false,
    action === "select" ? __WEBUI_TEXT__("runtime.la_marzocco_settings_queued") : "",
    __WEBUI_TEXT__("runtime.could_not_save_la_marzocco"),
  );
}
async function disconnectLaMarzocco() {
  const ok = await R.laMarzoccoAction("disconnect");
  if (ok) {
    $("laMarzoccoUsername").value = "";
    $("laMarzoccoPassword").value = "";
    R.uiState.laMarzoccoDirty = false;
  }
  return ok;
}
function loadBullseyeConfig(c) {
  if (!c || R.uiState.configDirty || !$("bullseyeMelodyEnabled")) return;
  // A toggle switched on keeps waiting while its tune is empty.
  if (c.bullseyeMelodyEnabled || $("bullseyeRtttl").value.trim())
    $("bullseyeMelodyEnabled").checked = !!c.bullseyeMelodyEnabled;
  $("bullseyeRtttl").value = typeof c.bullseyeRtttl === "string" ? c.bullseyeRtttl : "";
  R.updateBullseyeControls();
}
// Explains, below the volume, a value that does not suit the alert output;
// the value itself is always kept.
function refreshBookooVolumeWarning(s) {
  if (s) R.uiState.bookooModel = s.scale?.model;
  const volume = +$("bookooVolume").value,
    noBuzzer = !!$("alertOutputChannel").closest(".buzzerOpt.hidden"),
    channel = noBuzzer ? "scale_only" : $("alertOutputChannel").value,
    key =
      !$("soundAlertsEnabled").checked || volume === 255
        ? ""
        : volume === 0
          ? noBuzzer
            ? "noBuzzer"
            : { scale_only: "scaleOnly", scale_priority: "scaleFirst" }[channel] || ""
          : channel === "buzzer_only"
            ? "buzzer"
            : volume > 3 && R.uiState.bookooModel === "bookoo_ultra"
              ? "ultra"
              : "",
    text =
      {
        scaleOnly: __WEBUI_TEXT__("settings.bookoo_volume_warn_scale_only"),
        scaleFirst: __WEBUI_TEXT__("settings.bookoo_volume_warn_scale_first"),
        buzzer: __WEBUI_TEXT__("settings.bookoo_volume_warn_buzzer"),
        noBuzzer: __WEBUI_TEXT__("settings.bookoo_volume_warn_no_buzzer"),
        ultra: __WEBUI_TEXT__("settings.bookoo_volume_warn_ultra"),
      }[key] || "",
    warning = $("bookooVolumeWarning");
  if (warning.textContent === text) return;
  warning.textContent = text;
  warning.hidden = !text;
  if (text) $("bookooVolume").setAttribute("aria-describedby", warning.id);
  else $("bookooVolume").removeAttribute("aria-describedby");
}
// The rinse the machine does by itself, as La Marzocco has it: red only when
// it is off in its app or its time can't be read. Without an account, or with
// Machine power off, nothing reads it and Rinse duration takes its place.
let machineRinse = null,
  machineRinseAsked = false; // The option was just turned on: a toast may follow.
function renderMachineRinse(s) {
  const m = s?.laMarzocco;
  if (m) machineRinse = m.accountConfigured && m.observeState ? m.machineRinse : null;
  const on = $("rinseEnabled").checked && $("rinseByMachine").checked,
    note = $("machineRinseNote"),
    root = document.documentElement.classList;
  if (!on || !machineRinse) machineRinseAsked = false;
  // The save that turns it on starts the check, so both arrive together.
  const settled = s?.config.rinseByMachine && machineRinse?.state !== "checking";
  if (machineRinseAsked && settled) {
    machineRinseAsked = false;
    const toast = {
      off: __WEBUI_TEXT__("settings.machine_rinse_off_toast"),
      unknown: __WEBUI_TEXT__("settings.machine_rinse_unknown_toast"),
    }[machineRinse.state];
    if (toast) R.message(toast, "error");
  }
  const state = machineRinseAsked ? "checking" : machineRinse?.state,
    text =
      on &&
      {
        checking: __WEBUI_TEXT__("settings.machine_rinse_checking"),
        on: R.sub(__WEBUI_TEXT__("settings.machine_rinse_on"), [machineRinse?.durationS]),
        off: __WEBUI_TEXT__("settings.machine_rinse_off"),
        unknown: R.sub(__WEBUI_TEXT__("settings.machine_rinse_unknown"), [val("rinseDurationS")]),
      }[state];
  root.toggle("machineRinses", on);
  root.toggle("machineRinseTimed", on && !!machineRinse);
  note.hidden = !text;
  if (note.textContent !== (text || "")) note.textContent = text || "";
  note.dataset.state = state || "";
}
function applySettingsStatus(s) {
  R.uiState.bbwReadback = { ...s.config, ...s.config.bbwDrip };
  updatePreferredScaleSelect(s);
  const sc = s.scale || {};
  syncScaleForgetKey(!(R.controlsMutable && (sc.preferredMac || sc.macCachePauseRemainingMs > 0)));
  R.loadSettingsConfig(s);
  renderDefaultPresetSelect();
  loadBullseyeConfig(s.config);
  applyLaMarzoccoStatus(s);
  if (__NATIVE_RINSE__) {
    renderMachineRinse(s);
    R.updateConfigGroups(); // Quick rinse's summary names what it found.
  }
  renderMahlkonig(s);
  // Keep-awake follows any machine integration that reports its power.
  const powerKnown = !!s.machinePowerKnown;
  $("bookooKeepAwakeWrap").classList.toggle("fieldOff", !powerKnown);
  $("bookooKeepAwakeWhileMachineOn").disabled = !R.controlsMutable || !powerKnown;
  $("bookooKeepAwakeUnavailable").hidden = powerKnown;
  refreshBookooVolumeWarning(s);
  R.updateBbwControls();
  const sl = s.scaleLoss,
    active = R.presetState.items.find((x) => x.id === R.presetState.activeId);
  if (sl && active)
    $("scaleLossProjection").textContent = R.sub(__WEBUI_TEXT__("runtime.scale_loss_projection"), [
      R.presetLabel(active.name),
      +sl.projectedS.toFixed(1),
      {
        history: __WEBUI_TEXT__("runtime.scale_loss_from_history"),
        window: __WEBUI_TEXT__("runtime.scale_loss_from_window"),
        fixed: __WEBUI_TEXT__("runtime.scale_loss_from_fixed"),
      }[sl.source],
    ]);
  // Every section bases its next edit on the shown values; a settled one
  // also drops what it had pending.
  if (R.configLoaded)
    for (const [sec, a] of Object.entries(autosave))
      if (!a.busy) {
        if (!R.uiState[sec + "Dirty"]) {
          clearTimeout(a.timer);
          a.base = {};
        }
        a.last = a.payload();
      }
  // The curve picker follows every loaded frame on its own: the review graph
  // it used to ride on returns early without shot data, which left the cards
  // and slider stale through preset applies and factory restores.
  for (const side of ["fast", "slow"]) {
    syncRampChoice(side);
    $(side + "CurveHint").textContent = RAMP_CURVE_TEXT[side][$(side + "Curve").value] || "";
  }
  paintRecipeRatio();
  refreshBrewWarnings();
}
// The Forget key lives inside the My scale dropdown: present only while a
// saved scale is the selected value, armed by a first tap (warm wash) and
// fired by the second. Outside taps, Escape, a dropdown change or a
// status-driven disable disarm it.
let forgetArmed;
function disarmForgetKey() {
  clearTimeout(forgetArmed);
  $("forgetPairedScale")?.classList.remove("arming");
}
function syncScaleForgetKey(disabled) {
  const key = $("forgetPairedScale"),
    sel = $("preferredScaleSelect");
  if (!key || !sel) return;
  if (disabled !== undefined) key.disabled = disabled;
  sel.closest(".selBox").toggleAttribute("data-paired", sel.value !== "");
  if (key.disabled) disarmForgetKey();
}
async function forgetPairedScale() {
  const key = $("forgetPairedScale");
  if (!key.classList.contains("arming")) {
    key.classList.add("arming");
    forgetArmed = setTimeout(disarmForgetKey, 2500);
    return;
  }
  disarmForgetKey();
  // A pending select draft would re-add the forgotten scale as a ghost
  // option; the explicit forget voids it.
  const sel = $("preferredScaleSelect");
  if (sel) sel.dataset.pending = "0";
  await R.command("/api/v1/scale/preferred/clear", {});
}
function selectPreferredScale() {
  const sel = $("preferredScaleSelect");
  if (!sel) return;
  const mac = sel.value || "";
  sel.dataset.pending = "1";
  const opt = sel.selectedOptions && sel.selectedOptions[0];
  R.updateScaleRenameUi(
    "preferredScaleSelectRenameWrap",
    mac,
    opt && opt.dataset ? String(opt.dataset.name || "") : "",
  );
}
// Each section autosaves its patch (R.noteEdit) for the firmware to merge and persist.
const autosave = {
  config: {
    // The toggle and its tune save together: on without a tune is a draft
    // that saves with its first tune.
    payload() {
      const p = addBullseyePayload(machinePayload());
      p.bullseyeMelodyEnabled &&= !!p.bullseyeRtttl.trim();
      return p;
    },
    valid() {
      const err = validateMachineClient() || validateBullseyeClient();
      if (err) R.showFieldError(err.id, err.msg);
      return !err;
    },
    save: saveMachineConfig,
  },
  // Conflicts already show as live warnings; the patch waits for them.
  brew: {
    payload: brewPayload,
    valid: () => !validateBrewClient().some((e) => !e.advice),
    save: (patch) => R.saveBrewPreset(patch, ""),
  },
  ...(__LA_MARZOCCO__ && {
    laMarzocco: {
      payload: laMarzoccoPayload,
      save: (patch) => saveLaMarzoccoSettings("save", "", patch),
    },
  }),
};
for (const [sec, a] of Object.entries(autosave)) R.autosaveSection(sec, a);
async function flushSettings() {
  const done = await Promise.all(Object.values(autosave).map((a) => R.flushEdits(a, true)));
  if (done.every(Boolean)) return true;
  R.message(__WEBUI_TEXT__("settings.settings_not_saved_yet"), "error");
  return false;
}
let ready = false;
// Field validation and the brew form payload; Home's quick-weight saves reach
// validateBrewClient and renderPresetReview through R.setSettingsForm.
function rangeCheck(id, min, max, label, opts) {
  const raw = $(id).value.trim(),
    v = Number(raw),
    top = opts && opts.unit ? R.withUnit(R.num(max), opts.unit) : max;
  if (raw === "" || !Number.isFinite(v))
    return {
      id,
      required: true,
      msg: R.sub(__WEBUI_TEXT__("runtime.is_required"), [label, min, top]),
    };
  if (opts && opts.int && !Number.isInteger(v))
    return {
      id,
      msg: R.sub(__WEBUI_TEXT__("runtime.must_be_an_integer_from"), [label, min, top]),
    };
  if (opts && opts.step && Math.abs(v / opts.step - Math.round(v / opts.step)) > 1e-6)
    return {
      id,
      msg: R.sub(__WEBUI_TEXT__("runtime.must_be_in_steps_of"), [label, min, top, opts.step]),
    };
  if (v < min || v > max)
    return {
      id,
      msg: R.sub(__WEBUI_TEXT__("runtime.must_be_from"), [label, min, top]),
    };
  return null;
}
// Brew validation message values: formatted per the input's step so every
// R.number shows the precision the field itself uses ("34.0 g", never "34 g"
// for a 0.1-step field, and never a rounded-off typed value).
function brewFieldValue(id) {
  const raw = $(id).value.trim(),
    v = Number(raw);
  if (raw === "" || !Number.isFinite(v)) return "";
  const step = Number($(id).step),
    dec = step > 0 && step < 1 ? (String(step).split(".")[1] || "").length : 0,
    fixed = v.toFixed(dec);
  return Number(fixed) === v ? fixed : String(v);
}
const BREW_FIELD_TEXT = {
    doseG: [__WEBUI_TEXT__("runtime.dose"), __WEBUI_TEXT__("runtime.g"), "recipe"],
    goalWeightG: [__WEBUI_TEXT__("runtime.target_yield"), __WEBUI_TEXT__("runtime.g"), "recipe"],
    operationalWallS: [
      __WEBUI_TEXT__("runtime.max_bbw_time"),
      __WEBUI_TEXT__("runtime.s"),
      "limits",
    ],
    bbwProtectionS: [
      __WEBUI_TEXT__("runtime.bbw_protection"),
      __WEBUI_TEXT__("runtime.s"),
      "limits",
    ],
    laMarzoccoBrewTargetC: [
      __WEBUI_TEXT__("runtime.brew_temperature"),
      __WEBUI_TEXT__("runtime.c"),
      "presetMachine",
    ],
    fastBeforeS: [__WEBUI_TEXT__("runtime.window_start"), __WEBUI_TEXT__("runtime.s"), "recipe"],
    fastMarginG: [__WEBUI_TEXT__("runtime.fast_margin"), __WEBUI_TEXT__("runtime.g"), "fast"],
    slowAfterS: [__WEBUI_TEXT__("runtime.window_end"), __WEBUI_TEXT__("runtime.s"), "recipe"],
    slowMarginG: [__WEBUI_TEXT__("runtime.slow_margin"), __WEBUI_TEXT__("runtime.g"), "slow"],
    fastRampS: [__WEBUI_TEXT__("settings.fast_ramp"), __WEBUI_TEXT__("runtime.s"), "fast"],
    slowRampS: [__WEBUI_TEXT__("settings.slow_ramp"), __WEBUI_TEXT__("runtime.s"), "slow"],
    fastCurveHardness: [__WEBUI_TEXT__("settings.ramp_hardness"), "%", "fast"],
    slowCurveHardness: [__WEBUI_TEXT__("settings.ramp_hardness"), "%", "slow"],
    scaleLossFixedS: [
      __WEBUI_TEXT__("runtime.scale_loss_override"),
      __WEBUI_TEXT__("runtime.s"),
      "limits",
    ],
  },
  BREW_SECTION_TEXT = {
    recipe: __WEBUI_TEXT__("settings.recipe"),
    presetMachine: __WEBUI_TEXT__("settings.machine"),
    fast: __WEBUI_TEXT__("settings.fast_shots"),
    slow: __WEBUI_TEXT__("settings.slow_shots"),
    limits: __WEBUI_TEXT__("settings.shot_limits"),
  },
  BREW_CROSS_TEXT = {
    gt: __WEBUI_TEXT__("settings.err_greater"),
    lt: __WEBUI_TEXT__("settings.err_less"),
    ge: __WEBUI_TEXT__("settings.err_at_least"),
    le: __WEBUI_TEXT__("settings.err_not_exceed"),
  },
  BREW_REL = {
    ">": (a, b) => a > b,
    "<": (a, b) => a < b,
  },
  // Cross-field rules as [fieldA, fieldB, violation(fieldA, fieldB + offset),
  // messageA, messageB, offset]: each message is phrased from its own field's
  // side and names the other field's value, label, and settings section. The
  // retare floor entry is single-sided: its bound is computed, not an edited field.
  BREW_CROSS_RULES = [
    ["bbwProtectionS", "operationalWallS", ">", "le", "ge"],
    ["bbwProtectionS", "retareFloor", "<", "ge"],
    ["fastBeforeS", "bbwProtectionS", "<", "ge", "le", 2],
    ["slowAfterS", "operationalWallS", ">", "le", "ge", -1],
  ];
// Message label for a brew field: the Settings form labels carry the unit in
// parentheses, so every error and warning opens with the exact field name the
// user sees, never the field's own current value.
const brewFieldLabel = (id) => {
  const [label, unit] = BREW_FIELD_TEXT[id];
  return label + " (" + unit + ")";
};
function brewCrossErr(kind, id, other, off = 0) {
  const [ref, refUnit, refSection] = BREW_FIELD_TEXT[other],
    limit = off ? R.num(R.number(other) + off, 1) : R.num(brewFieldValue(other)),
    named = off ? ref + (off > 0 ? " + " : " − ") + R.withUnit(R.num(Math.abs(off)), refUnit) : ref;
  return R.sub(BREW_CROSS_TEXT[kind], [
    brewFieldLabel(id),
    R.withUnit(limit, refUnit),
    named,
    BREW_SECTION_TEXT[refSection],
  ]);
}
// The fields the user changed: the baseline follows the device for every
// field without a pending edit, so programmatic writes (the Home quick-weight
// sheet) count as edits too.
function editedBrewFields() {
  const edited = new Set();
  if (!R.uiState.formBaseline) return edited;
  for (const el of R.settingsSectionEls("brew"))
    if (el.id && R.uiState.formBaseline[el.id] !== (el.type === "checkbox" ? el.checked : el.value))
      edited.add(el.id);
  return edited;
}
function validateBrewClient() {
  const errors = [],
    edited = editedBrewFields(),
    fastOn = $("fastExtractionGuardEnabled").checked,
    slowOn = $("slowExtractionGuardEnabled").checked,
    brewRange = (id, min, max, opts) =>
      rangeCheck(id, min, max, brewFieldLabel(id), {
        unit: BREW_FIELD_TEXT[id][1],
        ...opts,
      }),
    add = (e) => e && errors.push(e);
  add(brewRange("goalWeightG", 10, 200, { step: 0.1 }));
  add(brewRange("operationalWallS", 5, 60, { int: 1 }));
  add(brewRange("bbwProtectionS", 0.5, 30));
  // The brew temperature is held to the machine's range only while it is
  // being changed. A saved value the range no longer allows stays as saved:
  // the controller sends the nearest value the machine accepts, and the note
  // says which.
  if (document.documentElement.classList.contains("laMarzoccoTemperatureEnabled")) {
    const field = $("laMarzoccoBrewTargetC"),
      min = +field.min,
      max = +field.max,
      value = Number(field.value);
    if (edited.has("laMarzoccoBrewTargetC")) add(brewRange("laMarzoccoBrewTargetC", min, max));
    else if (field.value.trim() !== "" && (value < min || value > max))
      add({
        id: "laMarzoccoBrewTargetC",
        advice: true,
        msg: R.sub(__WEBUI_TEXT__("settings.brew_temperature_adjusted"), {
          min: R.num(min, 1),
          max: R.num(max, 1),
          sent: R.num(value < min ? min : max, 1),
          value: R.num(value, 1),
        }),
      });
  }
  add(brewRange("doseG", 5, 30, { step: 0.1 }));
  add(brewRange("fastBeforeS", 2.5, 58, { step: 0.5 }));
  add(brewRange("slowAfterS", 3.5, 59, { step: 0.5 }));
  if (fastOn) add(brewRange("fastMarginG", 0.5, 25.5, { step: 0.1 }));
  if (slowOn) add(brewRange("slowMarginG", 0.5, 25.5, { step: 0.1 }));
  if (fastOn) add(brewRange("fastRampS", 0, 25.5, { step: 0.5 }));
  if (slowOn) add(brewRange("slowRampS", 0, 25.5, { step: 0.5 }));
  if (fastOn) add(brewRange("fastCurveHardness", 0, 100, { step: 0.5 }));
  if (slowOn) add(brewRange("slowCurveHardness", 0, 100, { step: 0.5 }));
  if (brewFieldValue("scaleLossFixedS") !== "")
    add(
      brewRange(
        "scaleLossFixedS",
        R.formNumber("bbwProtectionS"),
        R.formNumber("operationalWallS"),
      ),
    );
  const rw = R.formNumber("retareWindowS"),
    withRetare = !!$("autoRetare") && $("autoRetare").checked && Number.isFinite(rw),
    floor = (withRetare ? rw : 0) + 3;
  for (const [a, b, rel, kindA, kindB, off = 0] of BREW_CROSS_RULES) {
    const retareRule = b === "retareFloor";
    // An empty or non-numeric participant already produced its self-range
    // error; cross rules only compare well-formed values (Number("") is 0).
    if (brewFieldValue(a) === "" || (!retareRule && brewFieldValue(b) === "")) continue;
    const x = R.number(a),
      y = retareRule ? floor : R.number(b) + off;
    if (!BREW_REL[rel](x, y)) continue;
    if (retareRule) {
      const unit = BREW_FIELD_TEXT[a][1],
        fixed = floor.toFixed(1),
        bound = R.withUnit(R.num(Number(fixed) === floor ? fixed : floor), unit);
      errors.push({
        id: a,
        msg: withRetare
          ? R.sub(BREW_CROSS_TEXT.ge, [
              brewFieldLabel(a),
              bound,
              R.sub(__WEBUI_TEXT__("settings.err_retare_sum"), [
                R.num(brewFieldValue("retareWindowS")),
              ]),
              __WEBUI_TEXT__("settings.tare"),
            ])
          : R.sub(__WEBUI_TEXT__("settings.err_at_least_plain"), [brewFieldLabel(a), bound]),
      });
      continue;
    }
    const blamed = [a, b].filter((id) => edited.has(id));
    for (const id of blamed.length ? blamed : [a])
      errors.push({
        id,
        msg: brewCrossErr(id === a ? kindA : kindB, id, id === a ? b : a, id === a ? off : -off),
      });
  }
  if (
    brewFieldValue("fastBeforeS") !== "" &&
    brewFieldValue("slowAfterS") !== "" &&
    R.number("slowAfterS") < R.number("fastBeforeS") + 1
  )
    errors.push({
      id: "slowAfterS",
      msg: R.sub(__WEBUI_TEXT__("runtime.window_min_length"), [
        +(R.number("fastBeforeS") + 1).toFixed(1),
      ]),
    });
  // Margins are relative to the target: extra yield at most half of it,
  // and an early stop that still leaves 5 g in the cup.
  const goal = brewFieldValue("goalWeightG") === "" ? NaN : R.number("goalWeightG"),
    recipe = BREW_SECTION_TEXT.recipe;
  if (fastOn && brewFieldValue("fastMarginG") !== "" && R.number("fastMarginG") > goal / 2)
    errors.push({
      id: "fastMarginG",
      msg: R.sub(BREW_CROSS_TEXT.le, [
        brewFieldLabel("fastMarginG"),
        R.withUnit(R.num(goal / 2, 1), R.UNIT.g),
        __WEBUI_TEXT__("runtime.half_of_target"),
        recipe,
      ]),
    });
  if (slowOn && brewFieldValue("slowMarginG") !== "" && R.number("slowMarginG") > goal - 5)
    errors.push({
      id: "slowMarginG",
      msg: R.sub(BREW_CROSS_TEXT.le, [
        brewFieldLabel("slowMarginG"),
        R.withUnit(R.num(goal - 5, 1), R.UNIT.g),
        BREW_FIELD_TEXT.goalWeightG[0] + " − " + R.withUnit(R.num(5), R.UNIT.g),
        recipe,
      ]),
    });
  return errors;
}
function brewPayload() {
  return {
    ...Object.fromEntries([
      ...["doseG", "goalWeightG", "fastBeforeS", "slowAfterS", "fastMarginG", "slowMarginG"].map(
        (k) => [k, R.number(k)],
      ),
      ...["operationalWall", "bbwProtection"].map((k) => [k + "Ms", R.sToMs(k + "S")]),
      ...[
        "brewByWeight",
        "fastExtractionGuardEnabled",
        "slowExtractionGuardEnabled",
        "grindHintsEnabled",
        "ratioLinked",
      ].map((k) => [k, $(k).checked]),
    ]),
    // Empty means "use your recent shots": the firmware stores it as 0.
    scaleLossFixedS: R.number("scaleLossFixedS"),
    ...Object.fromEntries(
      ["fast", "slow"].flatMap((s) => [
        [s + "RampS", R.number(s + "RampS")],
        [s + "Curve", $(s + "Curve").value],
        [s + "CurveHardness", R.number(s + "CurveHardness")],
      ]),
    ),
    // Sent only when changed: an untouched value may lie outside the range
    // the machine reports now, and a save must not be refused for it.
    ...(document.documentElement.classList.contains("laMarzoccoTemperatureEnabled") &&
    editedBrewFields().has("laMarzoccoBrewTargetC")
      ? { laMarzoccoBrewTargetC: R.number("laMarzoccoBrewTargetC") }
      : {}),
    ...(document.documentElement.classList.contains("laMarzoccoMachineSettings")
      ? {
          laMarzoccoSteamEnabled: $("laMarzoccoSteamEnabled").checked,
          laMarzoccoSteamLevel: Number($("laMarzoccoSteamLevel").value),
        }
      : {}),
  };
}
// Each side's transition hint follows where the curve is steepest, which
// reads differently per side; the cards themselves carry static names.
const RAMP_CURVE_TEXT = {
  fast: {
    early: __WEBUI_TEXT__("settings.ramp_fast_early"),
    even: __WEBUI_TEXT__("settings.ramp_fast_even"),
    late: __WEBUI_TEXT__("settings.ramp_fast_late"),
  },
  slow: {
    early: __WEBUI_TEXT__("settings.ramp_slow_early"),
    even: __WEBUI_TEXT__("settings.ramp_slow_even"),
    late: __WEBUI_TEXT__("settings.ramp_slow_late"),
  },
};
// The curve radios and the hardness slider stand in for their hidden fields,
// which keep the form's edit, autosave and revert behavior. Each curve label
// draws and names the curve it picks at the current hardness.
function rampIcon(curve) {
  let d = "M0 3H8";
  for (let i = 1; i <= 24; i++) d += `L${8 + i} ${(3 + 14 * R.rampEase(curve, i / 24)).toFixed(2)}`;
  return d + "H40";
}
// The slider's live percent readout: one decimal only when the value has one.
function paintHardnessSlider(side, value) {
  const range = $(side + "CurveHardnessRange"),
    pct = $(side + "CurveHardnessPct");
  if (!range) return;
  range.style.setProperty("--p", value + "%");
  if (pct) pct.textContent = R.percent(R.num(value, value % 1 ? 1 : 0));
}
function syncRampChoice(side) {
  const type = $(side + "Curve"),
    hardness = $(side + "CurveHardness"),
    box = type.closest(".rampChoice");
  if (!box._bound) {
    box._bound = true;
    box.addEventListener("change", (e) => {
      const radio = e.target.closest("input[data-ramp]"),
        select = radio && $(radio.dataset.ramp);
      if (!select || select.disabled) return;
      select.value = radio.value;
      select.dispatchEvent(new Event("change"));
    });
  }
  // The slider writes the hidden field through the shared change pipeline and
  // paints the rail. A pointer drag owns the thumb: while it lasts, a config
  // sync must not snap the value back (focus is unreliable on touch ranges).
  const range = $(side + "CurveHardnessRange");
  if (range && !range._bound) {
    range._bound = true;
    range.addEventListener("pointerdown", () => {
      range._dragging = true;
    });
    for (const end of ["pointerup", "pointercancel"])
      range.addEventListener(end, () => {
        range._dragging = false;
      });
    range.addEventListener("input", () => {
      const v = Math.min(100, Math.max(0, +range.value));
      if (!hardness.disabled) {
        hardness.value = String(v);
        hardness.dispatchEvent(new Event("change"));
      }
      paintHardnessSlider(side, v);
    });
  }
  if (range && !range._dragging && document.activeElement !== range) {
    // A garbage or empty hidden value keeps the thumb where it is; only a
    // real number moves it.
    const loaded = parseFloat(hardness.value);
    const v = Number.isFinite(loaded)
      ? Math.min(100, Math.max(0, Math.round(loaded * 2) / 2))
      : Math.min(100, Math.max(0, +range.value || 0));
    range.value = String(v);
    paintHardnessSlider(side, v);
  }
  for (const radio of box.querySelectorAll("input[data-ramp]")) {
    const select = $(radio.dataset.ramp);
    radio.checked = radio.value === select.value;
    radio.disabled = select.disabled;
    if (select !== type) continue;
    const curve = R.rampCurveIndex(radio.value, hardness.value),
      label = radio.closest("label");
    label.querySelector("path").setAttribute("d", rampIcon(curve));
  }
}
// Recipe ratio. Linked, dose and target yield move together at linkRatio,
// kept apart from the 0.1 g fields so repeated steps never drift; the slider
// sets the yield for the dose. Both write the fields before the shared
// autosave reads them, and a value the other field cannot take shows that
// field's usual warning instead of being clamped.
let linkRatio = 0;
const RATIO_ZONES = [
  [1.3, __WEBUI_TEXT__("settings.ratio_zone_ristretto")],
  [1.6, __WEBUI_TEXT__("settings.ratio_zone_ristretto_espresso")],
  [2.3, __WEBUI_TEXT__("settings.ratio_zone_espresso")],
  [2.7, __WEBUI_TEXT__("settings.ratio_zone_espresso_lungo")],
  [4, __WEBUI_TEXT__("settings.ratio_zone_lungo")],
  [Infinity, __WEBUI_TEXT__("settings.ratio_zone_longer")],
];
function linkRecipe(id) {
  if (!["doseG", "goalWeightG", "ratioLinked", "recipeRatio"].includes(id)) return;
  const dose = $("doseG"),
    goal = $("goalWeightG"),
    src = $(id),
    follow = (el, v) => {
      const text = R.roundTo(v).toFixed(1);
      if (!(v > 0) || el.value === text) return;
      el.value = text;
      R.uiState.editedFields.add(el.id);
      el.parentElement.classList.remove("ratioFlash");
      void el.parentElement.offsetWidth;
      el.parentElement.classList.add("ratioFlash");
    };
  if (id === "recipeRatio") {
    linkRatio = +src.value;
    follow(goal, +dose.value * linkRatio);
  } else if (
    id !== "ratioLinked" &&
    $("ratioLinked").checked &&
    linkRatio > 0 &&
    src.value !== "" &&
    +src.value >= +src.min &&
    +src.value <= +src.max
  )
    src === dose ? follow(goal, +dose.value * linkRatio) : follow(dose, +goal.value / linkRatio);
  paintRecipeRatio();
}
// Unlinked, the ratio is the fields'. Linked, it is re-read from them only
// when no edit is pending and it explains them in neither direction (preset
// switch): 35.9 g over 18.0 g keeps 1:2 once 17.95 rounds to 18.0.
function paintRecipeRatio() {
  const range = $("recipeRatio");
  if (!range) return;
  const dose = $("doseG"),
    goal = $("goalWeightG"),
    linked = $("ratioLinked").checked,
    d = R.formNumber("doseG"),
    g = R.formNumber("goalWeightG");
  const explains = R.roundTo(d * linkRatio) === g || R.roundTo(g / linkRatio) === d;
  if (d > 0 && g > 0 && (!linked || (!R.uiState.brewDirty && !explains)))
    linkRatio = R.linkedRatio(d, g);
  const ok = linkRatio > 0 && Number.isFinite(linkRatio),
    r = R.roundTo(linkRatio),
    shown = ok ? R.num(r, 1) : "?",
    zone = ok ? RATIO_ZONES.find(([max]) => r <= max)[1] : "";
  if (ok) range.value = String(Math.min(4, Math.max(1, r)));
  range.style.setProperty("--p", ((Math.min(4, Math.max(1, +range.value)) - 1) / 3) * 100 + "%");
  range.setAttribute("aria-valuetext", "1:" + shown + (zone ? ", " + zone : ""));
  $("recipeRatioOut").textContent =
    "1:" + shown + (g > 0 ? " · " + R.withUnit(R.num(g, 1), R.UNIT.g) : "");
  $("recipeRatioMax").textContent = r > 4 ? "1:4+" : "1:4";
  $("recipeRatioMax").classList.toggle("ratioOver", r > 4);
  $("recipeRatioZone").textContent = zone;
  document.querySelectorAll(".ratioZones span").forEach((el, i) => {
    const w = ok ? Math.max(0, 1 - Math.abs(linkRatio - (i + 1)) / 0.8) : 0;
    el.style.opacity = String(0.65 + 0.35 * w);
    el.classList.toggle("near", w > 0.4);
  });
  $("ratioLinkHint").textContent = linked
    ? R.sub(__WEBUI_TEXT__("settings.ratio_linked_hint"), [shown])
    : __WEBUI_TEXT__("settings.ratio_unlinked_hint");
  // A key is off when its step would leave a range: its field's, or linked,
  // the other field's. A step back toward the range always stays on.
  for (const [el, other, toOther] of [
    [dose, goal, (v) => v * linkRatio],
    [goal, dose, (v) => v / linkRatio],
  ])
    el.parentElement.querySelectorAll("button").forEach((b, up) => {
      const next = R.roundTo(+el.value + (up ? 0.1 : -0.1)),
        o = R.roundTo(toOther(next));
      b.disabled = up
        ? next > +el.max || (linked && o > +other.max)
        : next < +el.min || (linked && o < +other.min);
    });
}
// The page header shrinks while scrolling on phones: its measured bottom
// edge is where the pinned Fast or Slow header starts.
let rampTopObserver = null;
function pinRampSections() {
  if (rampTopObserver) return;
  const bar = document.querySelector(".topBar"),
    set = () =>
      document.body.style.setProperty("--rampTop", bar.getBoundingClientRect().bottom + "px");
  rampTopObserver = new ResizeObserver(set);
  rampTopObserver.observe(bar);
  set();
}
// Each side's transition, drawn from the cut law on a fixed 12.5 s span with
// at least 6 g of margin room and room under the lower level, in the review
// graph's language: zones under the cut line, dotted target and held levels,
// the scrub marker and its pill. A side that is off draws flat and dimmed.
function renderRampPreviews(m) {
  for (const side of ["fast", "slow"]) {
    const host = $(side + "RampPreview"),
      fast = side === "fast";
    syncRampChoice(side);
    $(side + "CurveHint").textContent = RAMP_CURVE_TEXT[side][$(side + "Curve").value] || "";
    const pad = parseFloat(getComputedStyle(host).paddingLeft) || 0,
      W = host.clientWidth && host.clientWidth - 2 * pad,
      group = host.closest("details");
    // Drawn when its group opens or resizes, like the review graph.
    host._draw = renderPresetReview;
    host._w = host.clientWidth;
    R.observePresetHost(host);
    pinRampSections();
    if (!W) continue;
    group.style.setProperty("--rampSum", group.querySelector("summary").offsetHeight + "px");
    const H = 124,
      L = 46,
      Rt = W - 8,
      T = 26,
      B = H - 22,
      f = (v) => v.toFixed(1),
      n = (v) => +(+v).toFixed(1),
      secs = (v) => R.withUnit(R.num(n(v)), R.UNIT.s),
      grams = (v) => R.withUnit(R.num(n(v)), R.UNIT.g),
      edge = fast ? m.t1 : m.t2,
      t0 = fast ? edge - 11 : edge - 1.5,
      span = 12.5,
      room = Math.max(6, (fast ? m.ceil - m.goal : m.goal - m.floor) + 1),
      X = (t) => L + ((Rt - L) * (t - t0)) / span,
      // The lower level sits above the base, so the zones under it have height.
      lo = T + (B - T) * 0.64,
      Y = (g) =>
        fast ? lo - ((lo - T) * (g - m.goal)) / room : T + ((lo - T) * (m.goal - g)) / room,
      a = fast ? Math.max(m.prot, m.t1 - m.dFast) : m.t2,
      b = fast ? m.t1 : Math.min(m.wall, m.t2 + m.dSlow),
      from = Math.max(t0, m.prot),
      to = Math.min(t0 + span, m.wall),
      held = fast ? m.ceil : m.floor,
      gy = Y(m.goal),
      hy = Y(held),
      on = fast ? m.fast : m.slow,
      curve = fast ? m.curveFast : m.curveSlow,
      P = (t, g) => f(X(t)) + " " + f(Y(g)),
      // Exact curve, like the review graph: hold, transition, hold.
      [g0, g1] = on ? (fast ? [m.ceil, m.goal] : [m.goal, m.floor]) : [m.goal, m.goal],
      lineAt = (t) =>
        t <= a ? g0 : t >= b ? g1 : g0 + (g1 - g0) * R.rampEase(curve, (t - a) / (b - a));
    let line = `M${P(from, g0)}L${P(a, g0)}`;
    for (let i = 1; i <= 60; i++)
      line += `L${P(a + ((b - a) * i) / 60, g0 + (g1 - g0) * R.rampEase(curve, i / 60))}`;
    line += `L${P(to, g1)}`;
    const zones = fast
        ? [
            ["rvFastFull", from, a, on],
            ["rvFastPart", a, m.t1, on],
            ["rvWindow", m.t1, to, true],
          ]
        : [
            ["rvWindow", from, m.t2, true],
            ["rvSlowPart", m.t2, b, on],
            ["rvSlowFull", b, to, on],
          ],
      zone = ([cls, z0, z1, lit]) => {
        if (z1 <= z0) return "";
        let d = `M${P(z0, lineAt(z0))}`;
        for (let i = 1; i <= 40; i++) {
          const t = z0 + ((z1 - z0) * i) / 40;
          d += `L${P(t, lineAt(t))}`;
        }
        return `<path class="${lit ? cls : "rvBandOff"}" d="${d}L${f(X(z1))} ${B}L${f(X(z0))} ${B}Z" fill="url(#${side}Ramp${cls})"/>`;
      },
      fills = [
        ["rvFastFull", "gFast", 0.36, 0],
        ["rvFastPart", "gFast", 0.18, 0],
        ["rvWindow", "ok", 0.42, 0.02],
        ["rvSlowPart", "gSlow", 0.18, 0],
        ["rvSlowFull", "gSlow", 0.36, 0],
      ]
        .map(([c, k, top, base]) => R.fadeFill(side + "Ramp" + c, `var(--${k})`, top, base))
        .join(""),
      label = (x, y, text, cls = "", anchor = "middle") =>
        `<text class="rvLbl ${cls}" x="${f(x)}" y="${f(y)}" text-anchor="${anchor}">${R.escHtml(text)}</text>`,
      apart = Math.abs(hy - gy) >= 12,
      length = b - a,
      // No weight cut before the earliest weight stop or after the max shot time.
      limited = fast ? m.t1 - m.dFast < m.prot : m.t2 + m.dSlow > m.wall,
      noCut = fast ? Math.min(Rt, X(m.prot)) - L : Rt - Math.max(L, X(m.wall));
    host.innerHTML =
      `<svg width="${W}" height="${H}" viewBox="0 0 ${W} ${H}">` +
      `<defs>${fills}<pattern id="${side}RampHatch" width="6" height="6" patternUnits="userSpaceOnUse" patternTransform="rotate(45)"><path class="rvHatchLine" d="M0 0V6"/></pattern></defs>` +
      zones.map(zone).join("") +
      (noCut > 0
        ? `<rect x="${f(fast ? L : X(m.wall))}" y="${T - 4}" width="${f(noCut)}" height="${B - T + 8}" fill="url(#${side}RampHatch)"/>`
        : "") +
      `<path class="rvTarget" d="M${L} ${f(gy)}H${Rt}"/>` +
      // The held Fast or Slow level gets the same dotted line, under the cut line.
      (on && held !== m.goal ? `<path class="rvTarget" d="M${L} ${f(hy)}H${Rt}"/>` : "") +
      `<path class="rvWin" d="M${f(X(edge))} ${T - 4}V${B + 4}"/>` +
      `<path class="rvCut${on ? "" : " off"}" d="${line}"/>` +
      (length > 0
        ? `<path class="rampSpan" d="M${f(X(a))} ${T - 8}v-5H${f(X(b))}v5"/>` +
          // The bracket end away from the window drops to its time label.
          `<path class="rampGuide" d="M${f(X(fast ? a : b))} ${T - 8}V${H - 16}"/>`
        : "") +
      label(
        (X(a) + X(b)) / 2,
        T - 17,
        length > 0 ? secs(length) : __WEBUI_TEXT__("settings.ramp_step"),
        "strong",
      ) +
      label(L - 6, gy + 4, grams(m.goal), "strong", "end") +
      (apart ? label(L - 6, hy + 4, grams(held), "", "end") : "") +
      label(X(fast ? a : edge), H - 4, secs(fast ? a : edge)) +
      (X(b) - X(a) >= 34 ? label(X(fast ? edge : b), H - 4, secs(fast ? edge : b)) : "") +
      (noCut >= 84
        ? label(
            fast ? L + noCut / 2 : X(m.wall) + noCut / 2,
            (T + B) / 2 + 4,
            __WEBUI_TEXT__("runtime.graph_legend_no_cut"),
            "rvHalo",
          )
        : "") +
      `<g class="rvScrub" role="slider" tabindex="0" aria-label="${R.escHtml(__WEBUI_TEXT__("runtime.graph_scrub"))}" aria-valuemin="${f(from)}" aria-valuemax="${f(to)}"><path class="rvGuide"/><circle class="rvHandle" r="5"/>${R.PILL}</g>` +
      "</svg>" +
      (limited
        ? `<small class="fieldHint">${R.sub(
            fast
              ? __WEBUI_HTML__("settings.ramp_limited_fast")
              : __WEBUI_HTML__("settings.ramp_limited_slow"),
            [n(length), n(fast ? m.prot : m.wall)],
          )}</small>`
        : "");
    host._view = { m, X, Y, T, B, from, to, tAt: (px) => t0 + ((px - L) * span) / (Rt - L) };
    if (!(host._s >= from && host._s <= to)) host._s = Math.round((a + b) * 5) / 10;
    if (!host.dataset.scrub) {
      host.dataset.scrub = "1";
      R.bindScrub(
        host,
        (x) => host._view.tAt(x - host.querySelector("svg").getBoundingClientRect().left),
        (t) => {
          const v = host._view;
          host._s = Math.max(v.from, Math.min(v.to, Math.round(t * 10) / 10));
          positionRampScrub(host);
        },
        () => host._s,
        ".rvScrub",
        ".rvScrub .rvHandle",
      );
    }
    positionRampScrub(host);
  }
}
// The marker rides the side's cut line like the review graph's scrubber;
// held, the same pill reads when and at what weight the shot would be cut.
function positionRampScrub(host) {
  const v = host._view,
    g = host.querySelector(".rvScrub");
  if (!v || !g) return;
  const stop = host._s,
    w = R.cutLine(stop, v.m),
    [guide, handle, pill] = g.children,
    hx = v.X(stop),
    text = R.sub(__WEBUI_TEXT__("runtime.graph_cut_pill"), [0, 0, "", R.num(w, 1), R.num(stop, 1)]);
  guide.setAttribute("d", `M${hx.toFixed(1)} ${v.T - 4}V${v.B + 4}`);
  handle.setAttribute("cx", hx.toFixed(2));
  handle.setAttribute("cy", v.Y(w).toFixed(2));
  R.placePill(pill, R.escHtml(text), hx, v.Y(w));
  g.setAttribute("aria-valuenow", stop.toFixed(1));
  g.setAttribute("aria-valuetext", text);
}
// Review graph of the preset under review: pace curves fan out from the
// origin into corridors whose boundaries are the preset's thresholds, colored
// only under the cut line. Unsaved edits redraw live over the ghosted saved line.
function renderPresetReview() {
  const host = $("presetReviewGraph");
  // Settings redraws it on entry; hidden, it would redraw on every Home frame.
  if (!host || R.activeView !== "settings") return;
  const goalNow = R.formNumber("goalWeightG"),
    grams = (v) => (Number.isFinite(v) ? R.num(v, 1) : "\u2014");
  for (const [id, key, w] of [
    [
      "fastMarginResult",
      __WEBUI_TEXT__("runtime.margin_up_to"),
      goalNow + R.formNumber("fastMarginG"),
    ],
    [
      "slowMarginResult",
      __WEBUI_TEXT__("runtime.margin_down_to"),
      goalNow - R.formNumber("slowMarginG"),
    ],
  ])
    $(id).textContent = R.sub(key, [grams(w), R.brewRatio(w, R.formNumber("doseG"))]);
  const id = R.presetState.selectedId || R.presetState.activeId,
    saved = R.presetState.items.find((x) => x.id === id),
    savedModel = R.buildRuleChartModel(saved),
    draft =
      R.configLoaded && R.uiState.brewDirty && R.bbwFormPresetId === id
        ? R.buildRuleChartModel({ ...saved, ...brewPayload() })
        : null,
    m = draft && draft.mode !== "empty" ? draft : savedModel,
    shape = (x) => JSON.stringify([x.pts, x.curveFast, x.curveSlow]),
    ghost = shape(m) !== shape(savedModel) ? savedModel : null;
  // The Brew by weight switch says what happens with it off, so there is no graph.
  $("presetReview").hidden = savedModel.mode === "empty" || m.mode === "timerOnly";
  const statsLine = R.shotStatsLine(saved);
  $("windowStatsText").textContent = statsLine || __WEBUI_TEXT__("runtime.no_shots_yet");
  if (savedModel.mode === "empty") return;
  renderRampPreviews(m);
  // Past arrivals were judged against the saved target: hidden while it is edited.
  const arrivals = m.goal === savedModel.goal ? saved.arrivalsS || [] : [];
  host._draw = renderPresetReview;
  const view = R.drawPresetGraph(host, m, { ghost, arrivals }, $("presetReviewReadout"), id);
  if (!view) return;
  const legend = $("presetReviewLegend");
  if (!legend.childElementCount)
    legend.innerHTML =
      '<span class="rvLeg rvLegCut"><i></i>' +
      __WEBUI_HTML__("runtime.graph_legend_cut") +
      "</span>" +
      '<span class="rvLeg rvLegPace"><i></i>' +
      __WEBUI_HTML__("runtime.graph_legend_pace") +
      "</span>" +
      '<span class="rvLeg rvLegExample"><i></i>' +
      __WEBUI_HTML__("runtime.graph_legend_example") +
      "</span>" +
      '<span class="rvLeg rvLegArrivals"><i></i>' +
      __WEBUI_HTML__("runtime.graph_legend_arrivals") +
      "</span>" +
      '<span class="rvLeg rvLegWindow"><i></i>' +
      __WEBUI_HTML__("runtime.graph_legend_corridor") +
      "</span>" +
      '<span class="rvLeg rvLegFast"><i></i><i></i>' +
      __WEBUI_HTML__("runtime.graph_legend_fast") +
      "</span>" +
      '<span class="rvLeg rvLegSlow"><i></i><i></i>' +
      __WEBUI_HTML__("runtime.graph_legend_slow") +
      "</span>" +
      '<span class="rvLeg rvLegNoCut"><i></i>' +
      __WEBUI_HTML__("runtime.graph_legend_no_cut") +
      "</span>" +
      '<span class="rvLeg rvLegSaved"><i></i>' +
      __WEBUI_HTML__("runtime.graph_legend_saved") +
      "</span>" +
      '<small class="rvNote"></small>';
  legend.lastChild.textContent =
    __WEBUI_TEXT__("runtime.graph_pace_note") + " " + R.paceStartNote(m);
  legend.classList.toggle("ghosted", !!ghost);
  legend.classList.toggle("hasArrivals", view.arrivals > 0);
  legend.classList.toggle("noFast", !m.fast);
  legend.classList.toggle("noSlow", !m.slow);
}
export function applyStatus(s) {
  R.updateBuzzerAlertVisibility(s.buzzerSupported);
  applySettingsStatus(s);
  // A config-only save from another screen reaches the select and the On
  // connect chip through the Home delta alone; both renders are no-ops when
  // nothing changed.
  R.renderAllPresetUi();
  updateSettingsOverrides(s);
  updateCupMinGuidance(s);
  const reminder = $("paddleReturnReminder");
  if (reminder && !R.uiState.configDirty && !R.uiState.brewDirty) {
    // A stored interval the list lacks gets its own entry instead of being
    // snapped to another value, which would also mark the form edited.
    const v = String(
      s.config.paddleReturnReminderBeep ? s.config.paddleReturnReminderIntervalMs / 1000 : 0,
    );
    if (![...reminder.options].some((o) => o.value === v)) reminder.add(new Option(v, v));
    reminder.value = v;
    if (R.uiState.formBaseline) R.uiState.formBaseline.paddleReturnReminder = v;
  }
  // Deep link (Home's Micra hint): open the group once it is laid out.
  const group = location.hash && document.getElementById(location.hash.slice(1));
  if (group?.offsetParent) {
    history.replaceState(null, "", location.pathname);
    group.open = true;
    group.scrollIntoView({ block: "start" });
  }
}

// Settings shows saved values; a note flags the ones a header-panel override
// currently hides (mask bits follow the firmware QuickSettingField order).
const QUICK_FIELDS = [
  "brewByWeight",
  "noScaleBbwMode",
  "autoToManualGuardEnabled",
  "slowExtractionGuardEnabled",
  "fastExtractionGuardEnabled",
  "avoidAccidentalTouchEnabled",
  "cupProtectionEnabled",
];
let overrideStatus = {};
function updateSettingsOverrides(s = overrideStatus) {
  overrideStatus = s;
  const mask = s.quickRevert?.overrides | 0,
    activePreset = (R.presetState.selectedId || R.presetState.activeId) === R.presetState.activeId;
  QUICK_FIELDS.forEach((k, bit) => {
    const label = $(k)?.closest("label");
    if (!label) return;
    let note = label.nextElementSibling?.classList.contains("qsOverride")
      ? label.nextElementSibling
      : null;
    const presetField = bit === 0 || bit === 3 || bit === 4;
    if (!(mask & (1 << bit)) || (presetField && !activePreset)) return note?.remove();
    if (!note) {
      note = document.createElement("p");
      note.className = "fieldWarning qsOverride";
      note.innerHTML = `${R.escHtml(__WEBUI_TEXT__("settings.quick_override_note"))} <button type="button" class="qsReset" data-saved="${k}">${R.escHtml(__WEBUI_TEXT__("settings.quick_override_use_saved"))}</button>`;
      label.after(note);
    }
    note.querySelector("button").disabled = !R.controlsMutable || !!s.cycle?.active;
  });
}
// Sending the saved value (the baseline, not a draft edit) drops that override.
document.addEventListener("click", async (e) => {
  const button = e.target.closest?.(".qsOverride button[data-saved]");
  if (!button) return;
  const input = $(button.dataset.saved),
    saved = R.uiState.formBaseline?.[input.id];
  button.disabled = true;
  try {
    await R.api("/api/v1/integration/quick-settings", {
      method: "PUT",
      body: R.body({
        baseRevision: overrideStatus.config?.revision,
        [input.id]: saved ?? (input.type === "checkbox" ? input.checked : input.value),
      }),
    });
  } catch (err) {
    R.message(err.message, "error");
    button.disabled = false;
  }
});

// Setup help: something rests on the platform but reads below the configured
// cup minimum, so cup detection and late tare will not see it as a cup. It
// follows the live weight on the Home stream.
function updateCupMinGuidance(s) {
  const hint = $("cupMinGuidance");
  if (!hint) return;
  const observed = typeof s.scale?.observedWeightG === "number" ? s.scale.observedWeightG : null,
    min = R.number("minimumCupWeightG");
  const show = observed !== null && Number.isFinite(min) && observed > 0.5 && observed < min;
  hint.hidden = !show;
  if (show)
    hint.textContent = R.sub(__WEBUI_TEXT__("settings.cup_min_guidance"), {
      x: R.fixed(observed),
      n: R.num(min, 1),
    });
}
// Shot card colors drive only the Colorful hero; Technical tints its own
// graph zones, so the selector is read-only while Technical is resolved.
function syncHeroTintAvailability() {
  if ($("appHeroTint")) $("appHeroTint").disabled = R.heroCardMode() === "technical";
}
// What each newest shot needed against the drip in use, oldest bar first.
// Markers show where the owner set the drip and where quick start decided;
// the chosen bar's pill gives its shot's details and how it counted.
function renderDripChart(c) {
  // What a charted shot did to the drip correction, by DripLearnNote number
  // (firmware OpenBrewByWeightBbwTypes.h); 0 trained it and 16 trained it
  // without counting toward quick start, which the legend already shows.
  const NOTES = [
    "",
    __WEBUI_TEXT__("runtime.drip_note_manual"),
    __WEBUI_TEXT__("runtime.drip_note_timer"),
    __WEBUI_TEXT__("runtime.drip_note_disturbed"),
    __WEBUI_TEXT__("runtime.drip_note_channeling"),
    __WEBUI_TEXT__("runtime.drip_note_no_rate"),
    __WEBUI_TEXT__("runtime.drip_note_not_weight"),
    __WEBUI_TEXT__("runtime.drip_note_no_final"),
    __WEBUI_TEXT__("runtime.drip_note_too_low"),
    __WEBUI_TEXT__("runtime.drip_note_not_fresh"),
    __WEBUI_TEXT__("runtime.drip_note_range"),
    __WEBUI_TEXT__("runtime.drip_note_preset_gone"),
    __WEBUI_TEXT__("runtime.drip_note_old"),
    __WEBUI_TEXT__("runtime.drip_note_restarted"),
    __WEBUI_TEXT__("runtime.drip_note_impossible"),
    __WEBUI_TEXT__("runtime.drip_note_outlier"),
    "",
    __WEBUI_TEXT__("runtime.drip_note_cut_short"),
    __WEBUI_TEXT__("runtime.drip_note_level_shift"),
    __WEBUI_TEXT__("runtime.drip_note_touch_stop"),
    __WEBUI_TEXT__("runtime.drip_note_overload"),
    __WEBUI_TEXT__("runtime.drip_note_weight_jump"),
    __WEBUI_TEXT__("runtime.drip_note_cup_lifted"),
    __WEBUI_TEXT__("runtime.drip_note_scale_lost"),
  ];
  const dripNum = (g) => (g > 0 ? R.num(g, 2) : R.num(0)),
    dripText = (g) => R.withUnit(dripNum(g), R.UNIT.g),
    dripRange = (v) => dripNum(Math.min(...v)) + "–" + dripText(Math.max(...v));
  const recent = c?.bbwRecentG || [],
    skip = (i) => (c?.bbwRecentSkipped >> i) & 1,
    note = (i) => c?.bbwRecentNote?.[i] || 0,
    q = c?.bbwQuickStart || {},
    n = recent.length,
    use = c?.bbwEwmaOffsetG || 0,
    armed = q.state === "armed",
    afterSet =
      c?.bbwRecentAfterSet >= 0 && (c.bbwRecentAfterSet < n || n < 10) ? c.bbwRecentAfterSet : -1,
    afterQuick =
      c?.bbwRecentAfterQuick >= 0 && c.bbwRecentAfterQuick < n ? c.bbwRecentAfterQuick : -1,
    mode = armed
      ? "quick"
      : afterQuick < 0
        ? "learning"
        : q.state === "applied"
          ? "applied"
          : "varied",
    marked = mode !== "learning",
    shots = recent
      .slice(0, armed ? 9 : 10)
      .map((g, i) => ({ g, i }))
      .reverse(),
    counted = (s) =>
      marked &&
      s.g != null &&
      !skip(s.i) &&
      note(s.i) !== 16 &&
      (afterSet < 0 || s.i < afterSet) &&
      s.i >= Math.max(afterQuick, 0),
    old = (s) => marked && afterSet >= 0 && s.i >= afterSet,
    pad = 10 - shots.length - (armed ? 1 : 0),
    // Only trained shots size the chart; a wild skipped value would squash
    // them, and its own bar clamps at full height instead of overflowing.
    top = Math.max(...recent.filter((g, i) => g != null && !skip(i)), use, 0.5) * 1.3,
    h = (g) => Math.min(100, (Math.max(0, g) / top) * 100) + "%",
    slots = [...Array(pad).fill({}), ...shots, ...(armed ? [{ next: true }] : [])],
    at = (after) => pad + shots.length - Math.min(after, shots.length),
    marks = [];
  if (marked && afterSet >= 0)
    marks.push([
      at(afterSet),
      R.sub(__WEBUI_TEXT__("runtime.drip_quick_from"), [dripText(q.setG)]),
      "",
    ]);
  if (mode === "applied")
    marks.push([
      at(afterQuick),
      R.sub(__WEBUI_TEXT__("runtime.drip_quick_set"), [dripText(q.quickG)]),
      " end",
    ]);
  // Built with element.style: the firmware CSP drops style attributes in markup.
  const el = (tag, cls, ...kids) => {
    const e = document.createElement(tag);
    e.className = cls;
    e.append(...kids);
    return e;
  };
  const bars = $("dripBars");
  bars.classList.toggle("twoMarks", marks.length > 1);
  bars.replaceChildren(
    ...slots.map((s) => {
      const bar = el(
        "div",
        "dcBar" +
          (old(s) ? " old" : "") +
          (counted(s) ? " qs" : "") +
          (skip(s.i) ? " skip" : "") +
          (s.next ? " next" : ""),
      );
      if (s.next || s.g != null) {
        const fill = el("i", "");
        if (!s.next) fill.style.height = h(s.g);
        bar.append(fill);
      }
      return bar;
    }),
    ...marks.map(([k, label, end], i) => {
      const mark = el(
        "div",
        "dcMark" + end + (marks.length > 1 && !i ? " up" : "") + (!end && k > 5 ? " flip" : ""),
        el("span", "", label),
      );
      mark.style.left = `calc((100% + var(--dcGap)) * ${k} / 10 - var(--dcGap) / 2)`;
      return mark;
    }),
  );
  if (c) {
    const line = el(
      "div",
      "dcUse",
      el("span", "", __WEBUI_TEXT__("runtime.drip_in_use"), " ", el("br", ""), dripText(use)),
    );
    line.style.bottom = h(use);
    bars.append(line);
  }
  const last = slots.length - 1 - (armed ? 1 : 0);
  $("dripBarX").innerHTML = slots
    .map(
      (s, k) =>
        `<span class="${old(s) ? "old" : ""}">` +
        (s.g != null
          ? `<b>${dripNum(s.g)}<span class="u">${R.escHtml(R.withUnit("", R.UNIT.g))}</span></b>`
          : "i" in s
            ? __WEBUI_HTML__("runtime.drip_skipped")
            : s.next
              ? __WEBUI_HTML__("runtime.drip_next")
              : "") +
        (k === last && "i" in s ? __WEBUI_HTML__("runtime.drip_last_shot") : "") +
        "</span>",
    )
    .join("");
  // The legend names only the kinds of bar drawn, hatched first as the bars are.
  const KINDS = {
      "": __WEBUI_TEXT__("runtime.drip_legend_current"),
      qs: __WEBUI_TEXT__("runtime.drip_legend_quick"),
      old: R.sub(__WEBUI_TEXT__("runtime.drip_legend_before"), [dripText(q.setG)]),
      skip: __WEBUI_TEXT__("runtime.drip_legend_unused"),
    },
    kind = (s) => (skip(s.i) ? "skip" : old(s) ? "old" : counted(s) ? "qs" : ""),
    kinds = new Set(slots.filter((s) => s.g != null).map(kind));
  $("dripLegend").replaceChildren(
    ...Object.entries(KINDS)
      .filter(([k]) => kinds.has(k))
      .map(([k, text]) => el("span", "", el("i", k), text)),
  );
  $("dripLegend").hidden = !kinds.size;
  const needed = recent.filter(
    (g, i) => g != null && !skip(i) && (mode === "learning" || counted({ g, i })),
  );
  // The median of the newest three, in whole centigrams: one odd shot or an
  // older drip says nothing about the correction in use.
  const cg = (g) => Math.round(g * 100),
    latest = needed
      .slice(0, 3)
      .map(cg)
      .sort((a, b) => a - b),
    median = (latest[(latest.length - 1) >> 1] + latest[latest.length >> 1]) / 2;
  // A running quick start has no verdict yet: each shot still sets the
  // correction, and the status and the bars show its progress.
  const verdict =
    !needed.length || mode === "quick" || mode === "applied"
      ? ""
      : R.sub(
          mode === "varied"
            ? __WEBUI_TEXT__("runtime.drip_varied")
            : Math.abs(cg(use) - median) <= 10
              ? __WEBUI_TEXT__("runtime.drip_on_track")
              : __WEBUI_TEXT__("runtime.drip_last_needed"),
          [dripRange(needed)],
        );
  // Always laid out, so the chart keeps its place when there is nothing to say.
  $("dripVerdict").textContent = verdict;
  $("dripHint").textContent = !n
    ? __WEBUI_TEXT__("runtime.drip_hint_none")
    : mode === "learning"
      ? __WEBUI_TEXT__("runtime.drip_hint_learning")
      : "";
  $("dripHint").hidden = !$("dripHint").textContent;
  // The chart cursor (bound in init) reads each charted shot from here:
  // [shot number, local time s, duration ds, yield cg, target dg, drip used cg].
  bars._range = [pad, pad + shots.length - 1];
  bars._pick = (k) => {
    const s = slots[k],
      [num, t, ds, y, goal, used] = c?.bbwRecentShot?.[s.i] || [];
    return {
      kind: kind(s),
      y: h(s.g ?? 0),
      lines: [
        [
          num > 0 && "#" + num,
          t > 0 && R.formatHumanTime(t),
          ds > 0 && R.withUnit(R.num(ds / 10, 1), R.UNIT.s),
        ]
          .filter(Boolean)
          .join(" · "),
        y != null &&
          goal > 0 &&
          R.sub(__WEBUI_TEXT__("runtime.drip_pill_yield"), [R.fixed(y / 100), R.num(goal / 10, 1)]),
        R.sub(__WEBUI_TEXT__("runtime.drip_pill_drip"), [
          s.g != null ? dripText(s.g) : "—",
          dripText((used ?? 0) / 100),
        ]),
        KINDS[kind(s)] + (NOTES[note(s.i)] ? ": " + NOTES[note(s.i)] : ""),
      ].filter(Boolean),
    };
  };
  // A new shot shifts every bar, so the choice resets; otherwise it stays.
  if (bars._key !== (bars._key = n + ":" + c?.bbwRecentShot?.[0])) bars._at = null;
  bars._seek?.(bars._at);
  $("dripQuickStart").hidden = !c || armed;
  $("dripStatus").className = "dcStatus" + (armed || mode === "applied" ? " quick" : "");
  $("dripStatus").lastElementChild.textContent = armed
    ? R.sub(__WEBUI_TEXT__("runtime.drip_status_quick"), [q.count || 0])
    : mode === "applied"
      ? __WEBUI_TEXT__("runtime.drip_status_applied")
      : __WEBUI_TEXT__("runtime.drip_status_learning");
}
// Settings → Coffee apps → Beanconqueror (docs/schemas/README.md): the format,
// the address to paste, and the last shot as the serving side answers it.
const BC_FORMATS = {
  gaggiuino: { name: "Gaggiuino", since: "8.2" },
  gaggimate: { name: "GaggiMate", since: "8.8" },
};
// The format the preview shows or is reading, "busy" while a shot runs, or "".
let bcShown = "";
// The address in use, always over HTTP: the controller's as typed, or the
// companion's while it serves Beanconqueror too (else the controller's).
// `here` says the side that served this page answers it, so it can preview.
async function beanconquerorAddress(home) {
  const here = await R.companionHere(),
    path = "/beanconqueror";
  if (!here?.paired) {
    const ip = /\.local$/i.test(location.hostname) && home.network?.staIp;
    return { here: true, url: "http://" + location.host + path, ip: ip && "http://" + ip + path };
  }
  // A companion from before this feature reports no format and serves none.
  if (!home.companion?.beanconqueror || here.beanconqueror === undefined)
    return {
      url: "http://" + (home.network?.staIp || "") + path,
      note: __WEBUI_TEXT__("settings.beanconqueror_companion_off"),
    };
  const port = here.httpPort > 0 && here.httpPort !== 80 ? ":" + here.httpPort : "";
  return {
    here: true,
    url: "http://" + location.hostname + port + path,
    ip: here.ip && "http://" + here.ip + port + path,
    note: __WEBUI_TEXT__("settings.beanconqueror_companion_serves"),
  };
}
// Drawn only while the row is open, and written only when it changes: the
// note is a live region, and this runs with every Settings paint.
async function renderBeanconqueror() {
  if (!$("beanconquerorChoices").closest("details").open) return;
  const format = $("beanconquerorEndpoint").value,
    f = BC_FORMATS[format],
    put = (id, text) => $(id).textContent !== text && ($(id).textContent = text);
  for (const radio of document.querySelectorAll("[name=beanconquerorChoice]")) {
    radio.checked = radio.value === format;
    radio.disabled = !R.controlsMutable;
  }
  $("beanconquerorPublic").hidden = $("beanconquerorHelp").hidden = !f;
  if (!f) {
    $("beanconquerorPreview").hidden = true;
    bcShown = "";
    return;
  }
  put("beanconquerorPublic", R.sub(__WEBUI_TEXT__("settings.beanconqueror_public"), [f.name]));
  const importLabel = R.sub(__WEBUI_TEXT__("settings.beanconqueror_import"), [f.name]),
    steps = $("beanconquerorSteps");
  if (steps.dataset.format !== format) {
    steps.dataset.format = format;
    steps.replaceChildren(
      ...[
        R.sub(__WEBUI_TEXT__("settings.beanconqueror_step_preparation"), [f.since]),
        R.sub(__WEBUI_TEXT__("settings.beanconqueror_step_machine"), [f.name]),
        __WEBUI_TEXT__("settings.beanconqueror_step_url"),
        R.sub(__WEBUI_TEXT__("settings.beanconqueror_step_import"), [importLabel]),
      ].map((text) => Object.assign(document.createElement("li"), { textContent: text })),
    );
  }
  const home = R.settingsStatus() || {},
    a = await beanconquerorAddress(home);
  // The companion's answer may arrive after another choice.
  if ($("beanconquerorEndpoint").value !== format) return;
  put("beanconquerorUrl", a.url);
  put(
    "beanconquerorAlt",
    [a.ip && R.sub(__WEBUI_TEXT__("settings.beanconqueror_alt"), [a.ip]), a.note]
      .filter(Boolean)
      .join(" "),
  );
  // Only what this side answers, once the controller holds the choice (it is
  // saved a moment after the tap), and again after each shot.
  if (
    a.here &&
    home.config?.beanconquerorEndpoint === format &&
    (bcShown !== format || R.shotRunning())
  )
    loadBeanconquerorPreview(format, importLabel);
}
// The served bytes, decoded as Beanconqueror reads them, from the side that
// served this page: one request at a time through the device slot, read only
// while the row is open and never during a shot (Wi-Fi traffic economy).
async function loadBeanconquerorPreview(format, importLabel) {
  const box = $("beanconquerorPreview"),
    say = (text) =>
      box.replaceChildren(
        Object.assign(document.createElement("p"), { className: "bcEmpty", textContent: text }),
      );
  box.hidden = false;
  if (R.shotRunning()) {
    if (bcShown !== "busy") say(__WEBUI_TEXT__("settings.beanconqueror_busy"));
    bcShown = "busy";
    return;
  }
  bcShown = format;
  say(__WEBUI_TEXT__("settings.beanconqueror_loading"));
  const get = async (path, binary) => {
    let body;
    try {
      body = await R.apiBinary("/beanconqueror" + path);
    } catch (e) {
      if (e.status === 404) return null;
      throw e;
    }
    return binary ? new DataView(await body.arrayBuffer()) : JSON.parse(await body.text());
  };
  try {
    const shot = await (format === "gaggiuino" ? gaggiuinoPreview : gaggimatePreview)(get);
    if (bcShown !== format) return;
    if (shot) return renderBeanconquerorPreview(box, format, shot, importLabel);
    if (shot === null) return say(__WEBUI_TEXT__("settings.beanconqueror_empty"));
    // Not answered here yet (the format is on its way): the next paint asks again.
    box.hidden = true;
    bcShown = "";
  } catch (e) {
    if (bcShown !== format) return;
    // Busy outside a shot (a rinse, a scale connecting) reads again on the
    // next paint; any other failure waits for the row to be reopened.
    const busy = e.status === 503;
    say(
      busy
        ? __WEBUI_TEXT__("settings.beanconqueror_busy")
        : __WEBUI_TEXT__("settings.beanconqueror_failed"),
    );
    if (busy) bcShown = "";
  }
}
// Each preview: the shot, null without one, undefined when the format is not served.
async function gaggiuinoPreview(get) {
  const latest = await get("/api/shots/latest");
  if (!latest) return;
  const id = latest[0]?.lastShotId,
    j = id && (await get("/api/shots/" + id));
  if (!j) return null;
  const d = j.datapoints,
    n = d.timeInShot.length;
  return {
    id,
    profile: j.profile?.name,
    timestamp: j.timestamp,
    timeS: n ? d.timeInShot[n - 1] / 10 : j.duration / 10,
    yieldG: n ? d.shotWeight[n - 1] / 10 : null,
    tempC: j.profile?.waterTemperature || 0,
    points: d.timeInShot.map((t, i) => [t / 10, d.shotWeight[i] / 10, d.pumpFlow[i] / 10]),
  };
}
async function gaggimatePreview(get) {
  const index = await get("/api/history/recent.bin?limit=1", true);
  if (!index) return;
  if (index.byteLength < 160 || index.getUint32(8, true) < 1) return null;
  const text = (view, at, size) =>
    new TextDecoder().decode(new Uint8Array(view.buffer, at, size)).replace(/\0.*$/s, "");
  const id = index.getUint32(32, true),
    slog = await get("/api/history/" + String(id).padStart(6, "0") + ".slog", true),
    notes = await get("/api/history/" + id + ".json");
  if (!slog) return null;
  const count = slog.getUint32(16, true),
    points = [];
  for (let i = 0, at = 512; i < count && at + 30 <= slog.byteLength; i++, at += 30)
    points.push([
      slog.getUint32(at, true) / 1000,
      slog.getUint16(at + 20, true) / 10,
      slog.getInt16(at + 18, true) / 100,
    ]);
  return {
    id,
    profile: text(index, 80, 48),
    timestamp: index.getUint32(36, true),
    timeS: index.getUint32(40, true) / 1000,
    // Beanconqueror takes the yield from the last reading, as with a Gaggiuino.
    yieldG: points.length ? points.at(-1)[1] : index.getUint16(44, true) / 10,
    rating: index.getUint8(46),
    doseG: parseFloat(notes?.doseIn) || 0,
    tempC: count ? slog.getUint16(516, true) / 10 : 0,
    points,
  };
}
function renderBeanconquerorPreview(box, format, s, importLabel) {
  const g = (v) => R.withUnit(R.fixed(v), R.UNIT.g),
    gaggimate = format === "gaggimate",
    rows = [
      [
        "sent",
        __WEBUI_TEXT__("settings.beanconqueror_brew_time"),
        R.withUnit(R.num(s.timeS, 1), R.UNIT.s),
        gaggimate
          ? __WEBUI_TEXT__("settings.beanconqueror_brew_time_exact")
          : __WEBUI_TEXT__("settings.beanconqueror_brew_time_drip"),
      ],
      [
        "sent",
        __WEBUI_TEXT__("settings.beanconqueror_yield"),
        s.yieldG == null ? "—" : g(s.yieldG),
        __WEBUI_TEXT__("settings.beanconqueror_yield_note"),
      ],
      ...(gaggimate
        ? [
            [
              s.doseG ? "sent" : "none",
              __WEBUI_TEXT__("settings.beanconqueror_dose"),
              s.doseG ? g(s.doseG) : "—",
              s.doseG
                ? __WEBUI_TEXT__("settings.beanconqueror_dose_note")
                : __WEBUI_TEXT__("settings.beanconqueror_dose_missing"),
            ],
            [
              s.rating ? "sent" : "none",
              __WEBUI_TEXT__("settings.beanconqueror_rating"),
              s.rating
                ? R.sub(__WEBUI_TEXT__("settings.beanconqueror_rating_value"), [s.rating])
                : "—",
              __WEBUI_TEXT__("settings.beanconqueror_rating_note"),
            ],
          ]
        : []),
      [
        s.tempC ? "sent" : "none",
        __WEBUI_TEXT__("settings.beanconqueror_temperature"),
        s.tempC ? R.withUnit(R.num(s.tempC, 1), __WEBUI_TEXT__("runtime.c")) : "—",
        gaggimate
          ? __WEBUI_TEXT__("settings.beanconqueror_temperature_target")
          : __WEBUI_TEXT__("settings.beanconqueror_temperature_note"),
      ],
      [
        "sent",
        __WEBUI_TEXT__("settings.beanconqueror_profile"),
        s.profile || "—",
        __WEBUI_TEXT__("settings.beanconqueror_profile_note"),
      ],
      [
        s.timestamp ? "sent" : "none",
        __WEBUI_TEXT__("settings.beanconqueror_date"),
        s.timestamp
          ? R.formatDate(s.timestamp * 1000, { dateStyle: "medium", timeStyle: "short" })
          : "—",
        __WEBUI_TEXT__("settings.beanconqueror_date_note"),
      ],
      [
        "sent",
        __WEBUI_TEXT__("settings.beanconqueror_graph"),
        __WEBUI_TEXT__("settings.beanconqueror_graph_value"),
        gaggimate
          ? __WEBUI_TEXT__("settings.beanconqueror_graph_weight")
          : __WEBUI_TEXT__("settings.beanconqueror_graph_pump"),
      ],
      [
        "bc",
        __WEBUI_TEXT__("settings.beanconqueror_first_drip"),
        __WEBUI_TEXT__("settings.beanconqueror_first_drip_value"),
        __WEBUI_TEXT__("settings.beanconqueror_first_drip_note"),
      ],
      [
        "none",
        __WEBUI_TEXT__("settings.beanconqueror_pressure"),
        "—",
        __WEBUI_TEXT__("settings.beanconqueror_pressure_note"),
      ],
      ...(gaggimate
        ? [
            [
              "none",
              __WEBUI_TEXT__("settings.beanconqueror_notes"),
              "—",
              __WEBUI_TEXT__("settings.beanconqueror_notes_note"),
            ],
          ]
        : [
            [
              "none",
              __WEBUI_TEXT__("settings.beanconqueror_dose"),
              "—",
              __WEBUI_TEXT__("settings.beanconqueror_dose_missing"),
            ],
            ["none", __WEBUI_TEXT__("settings.beanconqueror_rating"), "—", ""],
          ]),
    ];
  const el = (tag, cls, text) =>
    Object.assign(document.createElement(tag), { className: cls, textContent: text ?? "" });
  const head = el("div", "bcHead");
  head.append(
    el("h3", "", __WEBUI_TEXT__("settings.beanconqueror_preview")),
    el(
      "small",
      "",
      R.sub(__WEBUI_TEXT__("settings.beanconqueror_preview_shot"), [
        s.timestamp
          ? R.formatDate(s.timestamp * 1000, { day: "numeric", month: "short" })
          : "#" + s.id,
        s.profile || "—",
      ]),
    ),
  );
  const groups = [
    [__WEBUI_TEXT__("settings.beanconqueror_filled"), "sent"],
    [__WEBUI_TEXT__("settings.beanconqueror_worked_out"), "bc"],
    [__WEBUI_TEXT__("settings.beanconqueror_not_sent"), "none"],
  ].map(([title, state]) => {
    const group = el("div", "bcGroup");
    group.append(el("h4", "", title));
    for (const [rowState, label, value, note] of rows.filter((r) => r[0] === state)) {
      const row = el("div", "bcRow " + rowState);
      const mark = el("span", "bcState " + rowState, { sent: "✓", bc: "≈", none: "–" }[rowState]);
      mark.setAttribute("aria-hidden", "true"); // the group heading says it
      row.append(mark, el("span", "k", label), el("span", "v", value));
      if (note) row.append(el("small", "", note));
      group.append(row);
    }
    return group;
  });
  box.replaceChildren(
    head,
    beanconquerorChart(s.points),
    ...groups,
    el(
      "p",
      "bcFoot",
      R.sub(__WEBUI_TEXT__("settings.beanconqueror_footer"), [
        gaggimate
          ? __WEBUI_TEXT__("settings.beanconqueror_shots_gaggimate")
          : __WEBUI_TEXT__("settings.beanconqueror_shots_gaggiuino"),
        importLabel,
      ]),
    ),
  );
}
// Weight in the coffee neutral, flow as a quiet line, on the shot's own scale.
function beanconquerorChart(points) {
  const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg"),
    tMax = Math.max(1, ...points.map((p) => p[0])),
    wMax = Math.max(1, ...points.map((p) => p[1])),
    fMax = Math.max(1, ...points.map((p) => p[2])),
    line = (k, max) =>
      points
        .map(
          (p, i) =>
            (i ? "L" : "M") +
            ((p[0] / tMax) * 296 + 2).toFixed(1) +
            " " +
            (82 - (p[k] / max) * 78).toFixed(1),
        )
        .join(""),
    path = (cls, d) => {
      const e = document.createElementNS(svg.namespaceURI, "path");
      e.setAttribute("class", cls);
      e.setAttribute("d", d);
      return e;
    };
  svg.setAttribute("viewBox", "0 0 300 84");
  svg.setAttribute("class", "bcChart");
  svg.setAttribute("aria-hidden", "true");
  if (points.length) svg.append(path("bcFlow", line(2, fMax)), path("bcWeight", line(1, wMax)));
  return svg;
}
// Settings → Mahlkönig (docs/settings/mahlkonig.md): the grinder's setup and
// what reached it. The firmware runs the protocol; this words its state and
// sends the person's choices.
const GBS_MODELS = { e64ws: "E64 WS", e65w: "E65W", e65t: "E65T", e80w: "E80W", e80t: "E80T" };
// The ages a frame carries tick on here, from when each last changed.
const gbsAges = {};
function gbsElapsed(key, value) {
  const was = gbsAges[key];
  if (!was || was.value !== value) gbsAges[key] = { value, at: Date.now() };
  return Math.floor((Date.now() - gbsAges[key].at) / 1000);
}
const gbsAge = (key, value) => (value < 0 ? -1 : value + gbsElapsed(key, value));
function gbsSpan(s) {
  return s < 60
    ? R.sub(__WEBUI_TEXT__("settings.gbs_seconds"), [s])
    : s < 3600
      ? R.sub(__WEBUI_TEXT__("settings.gbs_minutes"), [Math.floor(s / 60)])
      : R.sub(__WEBUI_TEXT__("settings.gbs_hours"), [Math.floor(s / 3600)]);
}
// The E64 WS address follows Beanconqueror's rule (beanconquerorAddress): the
// companion's while it answers the grinder, with the controller's as the way
// back; otherwise the controller's, saying why. The grinder only uses port 80.
async function gbsAddress(s) {
  const here = await R.companionHere(),
    controller = s.network?.staIp || location.hostname;
  if (!here?.paired) return { addr: controller };
  // An older companion reports no `gbs`; one not answering an E64 WS, no `pull`.
  if (!s.companion?.gbs || here.gbs?.pull !== true)
    return { addr: controller, note: __WEBUI_TEXT__("settings.gbs_note_off") };
  if (here.httpPort > 0 && here.httpPort !== 80)
    return {
      addr: controller,
      note: R.sub(__WEBUI_TEXT__("settings.gbs_note_port"), [here.httpPort]),
    };
  return {
    addr: here.ip || location.hostname,
    alt: R.sub(__WEBUI_TEXT__("settings.gbs_cant_connect"), [controller]),
    note: __WEBUI_TEXT__("settings.gbs_note_companion"),
    companion: true,
  };
}
// Change grinder shows the chooser at once; the model clears on the device.
let gbsChoosing = false;
function gbsPhase(s) {
  const g = s.gbs || {},
    model = s.config?.mahlkonigModel;
  if (!GBS_MODELS[model] || gbsChoosing) return "choose";
  const via = g.route === "companion";
  if (model === "e64ws") {
    if (g.pull === "armed" || g.pull === "brewing") return "armed";
    const seen = gbsAge("seen", g.seenAgeS ?? -1);
    if (via && g.companion === "seen") return "synced";
    if (seen >= 0 && seen < 30) return "synced";
    return seen < 0 && !(via && g.companion === "lost") ? "pull-setup" : "lost";
  }
  if (g.pairing === "applying" || g.pairing === "accepting") return "push-code";
  if (g.pairing === "need_id") return "push-id";
  if (!g.paired) return "push-setup";
  const link = via ? g.companion : g.link;
  return { unreach: "unreach", unpaired: "unpaired", identity: "identity" }[link] || "synced";
}
function gbsLegend(s, phase) {
  const name = GBS_MODELS[s.config?.mahlkonigModel];
  if (!name || phase === "choose") return __WEBUI_TEXT__("settings.gbs_hint_not_set");
  const text = {
    "pull-setup": __WEBUI_TEXT__("settings.gbs_hint_waiting"),
    "push-setup": __WEBUI_TEXT__("settings.gbs_hint_not_paired"),
    "push-code": __WEBUI_TEXT__("settings.gbs_hint_pairing"),
    "push-id": __WEBUI_TEXT__("settings.gbs_hint_pairing"),
    synced: __WEBUI_TEXT__("settings.gbs_hint_synced"),
    armed: __WEBUI_TEXT__("settings.gbs_hint_armed"),
    lost: __WEBUI_TEXT__("settings.gbs_hint_lost"),
    unreach: __WEBUI_TEXT__("settings.gbs_hint_unreach"),
    unpaired: __WEBUI_TEXT__("settings.gbs_hint_unpaired"),
    identity: __WEBUI_TEXT__("settings.gbs_hint_identity"),
  }[phase];
  return R.sub(text, [name]);
}
function gbsDelivery(g) {
  const last = g.last || {};
  if (!last.id) return "";
  return !last.success
    ? __WEBUI_TEXT__("settings.gbs_cancelled")
    : last.delivered
      ? __WEBUI_TEXT__("settings.gbs_received")
      : __WEBUI_TEXT__("settings.gbs_pending");
}
const gbsShow = (id, on) => ($(id).hidden = !on);
const gbsText = (id, text) => $(id).textContent !== text && ($(id).textContent = text);
async function renderMahlkonig(s = R.settingsStatus() || {}) {
  const on = s.config?.integrationMahlkonig === true;
  gbsShow("mahlkonigSettings", on);
  gbsShow("coffeeAppsSettings", s.config?.integrationBeanconqueror !== false);
  if (!on) return;
  const g = s.gbs || {},
    model = s.config?.mahlkonigModel,
    phase = gbsPhase(s),
    pull = model === "e64ws",
    via = g.route === "companion";
  gbsText("gbsLegendHint", gbsLegend(s, phase));
  for (const radio of document.querySelectorAll("[name=gbsModel]")) {
    radio.checked = radio.value === $("mahlkonigModel").value;
    radio.disabled = !R.controlsMutable;
  }
  gbsShow("gbsChoose", phase === "choose");
  gbsShow("gbsPullSetup", phase === "pull-setup");
  gbsShow("gbsPushSetup", phase === "push-setup");
  gbsShow("gbsPushCode", phase === "push-code");
  gbsShow("gbsPushId", phase === "push-id");
  const ready = ["synced", "armed", "lost", "unreach", "unpaired", "identity"].includes(phase);
  gbsShow("gbsStatus", ready);
  gbsShow("gbsSync", ready);
  gbsShow("gbsPairFailed", phase === "push-setup" && g.pairing === "failed");
  if (phase === "push-setup" && !$("gbsHost").value && g.host) $("gbsHost").value = g.host;
  gbsText("gbsStepFound", R.sub(__WEBUI_TEXT__("settings.gbs_step_found"), [g.host || ""]));
  const code = g.pairing === "accepting" && g.code ? String(g.code) : "";
  if ($("gbsCode").dataset.code !== code) {
    $("gbsCode").dataset.code = code;
    $("gbsCode").replaceChildren(
      ...[...(code || "…")].map((d) =>
        Object.assign(document.createElement("span"), { textContent: d }),
      ),
    );
  }
  const a = pull ? await gbsAddress(s) : null;
  if (pull && phase === "pull-setup") {
    gbsText("gbsAddr", a.addr);
    gbsText("gbsAddrAlt", a.alt || "");
    gbsShow("gbsAddrAlt", !!a.alt);
    gbsText("gbsAddrNote", a.note || "");
    gbsShow("gbsAddrNote", !!a.note);
  }
  if (ready) {
    const where = pull ? (via ? a.addr : s.network?.staIp || location.hostname) : g.host;
    gbsText("gbsModelName", GBS_MODELS[model]);
    gbsText(
      "gbsWhereLabel",
      pull
        ? via
          ? __WEBUI_TEXT__("settings.gbs_answered_by")
          : __WEBUI_TEXT__("settings.gbs_address_on_grinder")
        : __WEBUI_TEXT__("settings.gbs_grinder"),
    );
    gbsText(
      "gbsWhere",
      pull && via
        ? a.companion
          ? R.sub(__WEBUI_TEXT__("settings.gbs_companion_at"), [a.addr])
          : __WEBUI_TEXT__("settings.gbs_companion")
        : where || "",
    );
    const seen = gbsAge("seen", g.seenAgeS ?? -1),
      ok = gbsAge("ok", g.okAgeS ?? -1);
    const [pill, tone, age] = {
      synced: [
        __WEBUI_TEXT__("settings.gbs_connected"),
        "on",
        pull
          ? seen >= 0 && R.sub(__WEBUI_TEXT__("settings.gbs_checked_in"), [gbsSpan(seen)])
          : !via && ok >= 0 && R.sub(__WEBUI_TEXT__("settings.gbs_reached"), [gbsSpan(ok)]),
      ],
      armed: [__WEBUI_TEXT__("settings.gbs_connected"), "on", ""],
      lost: [
        seen < 0
          ? __WEBUI_TEXT__("settings.gbs_never_seen")
          : R.sub(__WEBUI_TEXT__("settings.gbs_not_seen"), [gbsSpan(seen)]),
        "warn",
        "",
      ],
      unreach: [__WEBUI_TEXT__("settings.gbs_unreachable"), "warn", ""],
      unpaired: [__WEBUI_TEXT__("settings.gbs_pairing_removed"), "error", ""],
      identity: [__WEBUI_TEXT__("settings.gbs_identity_changed"), "error", ""],
    }[phase];
    gbsText("gbsConnection", pill);
    $("gbsConnection").dataset.tone = tone;
    gbsText("gbsConnectionAge", age || "");
    gbsShow("gbsCheckedRow", !pull);
    const cadence = $("mahlkonigPushCadenceS").value;
    gbsText(
      "gbsCheckedBy",
      via
        ? __WEBUI_TEXT__("settings.gbs_checked_companion")
        : R.sub(__WEBUI_TEXT__("settings.gbs_checked_controller"), [cadence]),
    );
    // D12: the controller's own cadence, for the four models it must ask;
    // through the companion the choice is kept for when it checks itself.
    gbsShow("gbsCadence", !pull);
    gbsShow("gbsCadenceCompanion", via);
    for (const radio of document.querySelectorAll("[name=gbsCadence]")) {
      radio.checked = radio.value === cadence;
      radio.disabled = !R.controlsMutable || via;
    }
    const note =
      {
        lost: R.sub(__WEBUI_TEXT__("settings.gbs_lost_note"), [where || ""]),
        unreach: R.sub(__WEBUI_TEXT__("settings.gbs_unreach_note"), [g.host || ""]),
        unpaired: __WEBUI_TEXT__("settings.gbs_unpaired_note"),
        identity: __WEBUI_TEXT__("settings.gbs_identity_note"),
      }[phase] ||
      (!pull && !via ? R.plural(__WEBUI_TEXT__("settings.gbs_direct_note"), +cadence) : "");
    gbsText("gbsStatusNote", note);
    gbsShow("gbsStatusNote", !!note);
    $("gbsStatusNote").classList.toggle("isErr", phase === "unpaired" || phase === "identity");
    gbsShow("gbsTrust", phase === "identity");
    gbsShow("gbsRepair", phase === "unpaired");
    gbsText(
      "gbsForget",
      pull || phase === "unpaired"
        ? __WEBUI_TEXT__("settings.gbs_forget")
        : __WEBUI_TEXT__("settings.gbs_unpair"),
    );
    // Shot sync: the wait, the last shot and its delivery, the Brew Time tip.
    const wait = Math.max(0, (g.waitS ?? 0) - gbsElapsed("wait", g.waitS ?? 0));
    gbsShow("gbsArmed", phase === "armed");
    gbsText(
      "gbsArmedText",
      R.sub(__WEBUI_TEXT__("settings.gbs_armed"), [
        Math.floor(wait / 60) + ":" + String(wait % 60).padStart(2, "0"),
      ]),
    );
    const last = g.last || {},
      lastAge = gbsAge("last", last.ageS ?? -1);
    gbsText(
      "gbsLastShot",
      !last.id
        ? __WEBUI_TEXT__("settings.gbs_last_none")
        : last.success
          ? R.sub(__WEBUI_TEXT__("settings.gbs_last_value"), [
              R.num(+last.timeS, 1),
              R.fixed(+last.g),
              gbsSpan(Math.max(0, lastAge)),
            ])
          : R.sub(__WEBUI_TEXT__("settings.gbs_last_cancelled"), [
              R.num(+last.timeS, 1),
              gbsSpan(Math.max(0, lastAge)),
            ]),
    );
    gbsShow("gbsDeliveryRow", !!last.id);
    gbsText("gbsDelivery", gbsDelivery(g));
    $("gbsDelivery").dataset.tone = last.success && last.delivered ? "on" : "warn";
    const p = R.presetState.items.find((x) => x.id === R.presetState.activeId);
    const t1 = +p?.fastBeforeS,
      t2 = +p?.slowAfterS;
    gbsText(
      "gbsBrewTime",
      p && t2 > t1
        ? R.sub(__WEBUI_TEXT__("settings.gbs_brew_time"), [
            Math.round((t1 + t2) / 2),
            R.presetLabel(p.name),
            +t1,
            +t2,
          ])
        : "",
    );
  }
}
async function gbsAction(body, button) {
  button?.classList.add("busy");
  try {
    await R.api("/api/v1/mahlkonig", { method: "POST", body: R.body(body) });
    return true;
  } catch (e) {
    R.message(
      R.formatCommandError(__WEBUI_TEXT__("runtime.could_not_save_shared_settings"), e),
      "error",
    );
    return false;
  } finally {
    button?.classList.remove("busy");
  }
}
function initMahlkonig() {
  const fs = $("mahlkonigSettings");
  // A model or cadence writes its hidden field, which saves with the config section.
  const choose = (id, value) => {
    $(id).value = value;
    $(id).dispatchEvent(new Event("change"));
    renderMahlkonig();
  };
  fs.addEventListener("change", ({ target }) => {
    const id = { gbsModel: "mahlkonigModel", gbsCadence: "mahlkonigPushCadenceS" }[target.name];
    if (id && R.controlsMutable) choose(id, target.value);
  });
  $("gbsPushSetup").onsubmit = async (event) => {
    event.preventDefault();
    const host = $("gbsHost").value.trim(),
      labels = host.split(".");
    // The firmware's gbsHostValid: a name whose last label is not all digits,
    // or four parts up to 255, under 8 after a leading zero (read as octal).
    const valid =
      host.length < 48 &&
      labels.every((label) => /^[A-Za-z0-9]([A-Za-z0-9-]*[A-Za-z0-9])?$/.test(label)) &&
      (!/^\d+$/.test(labels.at(-1)) ||
        (labels.length === 4 &&
          labels.every((part) => /^\d{1,3}$/.test(part) && +part <= (part[0] === "0" ? 7 : 255))));
    if (!valid) return R.showFieldError("gbsHost", __WEBUI_TEXT__("settings.gbs_address_wrong"));
    R.clearFieldErrors();
    await gbsAction({ action: "pair", host }, event.submitter);
  };
  $("gbsPushId").onsubmit = async (event) => {
    event.preventDefault();
    const id = $("gbsPairingId").value.trim();
    if (!/^[1-9][0-9]{0,9}$/.test(id) || +id > 4294967295)
      return R.showFieldError("gbsPairingId", __WEBUI_TEXT__("settings.gbs_pairing_id_wrong"));
    R.clearFieldErrors();
    await gbsAction({ action: "pairing_id", pairingId: +id }, event.submitter);
  };
  fs.addEventListener("click", async (event) => {
    const button = event.target.closest("[data-gbs]");
    if (!button || !R.controlsMutable) return;
    const s = R.settingsStatus() || {},
      act = button.dataset.gbs;
    if (act === "change") {
      // Forgetting the grinder ends its pairing; the model goes with it.
      if (s.gbs?.paired) await gbsAction({ action: "forget" }, button);
      if (GBS_MODELS[s.config?.mahlkonigModel]) gbsChoosing = true;
      choose("mahlkonigModel", "none");
      await R.flushEdits(autosave.config, true);
      gbsChoosing = false;
    } else if (act === "repair" && s.gbs?.host) {
      await gbsAction({ action: "pair", host: s.gbs.host }, button);
    } else if (act !== "repair") {
      await gbsAction({ action: act }, button);
    }
    renderMahlkonig();
  });
  // Ages and the wait count on between frames while the section is shown.
  setInterval(() => !$("mahlkonigSettings").hidden && renderMahlkonig(), 1000);
}
// Each group row summarizes its current values and follows the form while it
// is edited; keys are the groups' data-g names.
const on = (id) => !!$(id)?.checked,
  val = (id) => ($(id)?.value.trim() ? R.num(+$(id).value) : "?"),
  picked = (id) => $(id)?.selectedOptions[0]?.textContent.trim() || "",
  OFF = __WEBUI_TEXT__("settings.disabled"),
  ON = __WEBUI_TEXT__("runtime.on_2");
const GROUP_SUMMARIES = {
  mahlkonigGrinder: () => {
    const s = R.settingsStatus() || {};
    return gbsLegend(s, gbsPhase(s));
  },
  mahlkonigSync: () => gbsDelivery(R.settingsStatus()?.gbs || {}),
  beanconqueror: () =>
    ({
      gaggiuino: __WEBUI_TEXT__("settings.beanconqueror_gaggiuino"),
      gaggimate: __WEBUI_TEXT__("settings.beanconqueror_gaggimate"),
    })[$("beanconquerorEndpoint")?.value] || OFF,
  recipe: () =>
    on("brewByWeight")
      ? R.sub(__WEBUI_TEXT__("settings.sum_recipe"), [
          val("doseG"),
          val("goalWeightG"),
          R.brewRatio(R.number("goalWeightG"), R.number("doseG")),
        ])
      : __WEBUI_TEXT__("runtime.manual"),
  fast: () =>
    on("fastExtractionGuardEnabled")
      ? R.sub(__WEBUI_TEXT__("settings.sum_extend"), [val("fastMarginG")])
      : OFF,
  slow: () =>
    on("slowExtractionGuardEnabled")
      ? R.sub(__WEBUI_TEXT__("settings.sum_shorten"), [val("slowMarginG")])
      : OFF,
  limits: () => R.sub(__WEBUI_TEXT__("settings.sum_max_s"), [val("operationalWallS")]),
  drip: () => {
    const g = $("learnedOffsetG").textContent;
    if (!on("brewByWeight")) return __WEBUI_TEXT__("settings.sum_not_used");
    return g && g !== "—" ? R.withUnit(g, R.UNIT.g) : "";
  },
  account: () => __WEBUI_TEXT__("settings.sum_signed_in"),
  power: () => {
    if (!on("laMarzoccoObserveState")) return OFF;
    const deps = [
        ...$("laMarzoccoPowerDeps").querySelectorAll("input"),
        $("laMarzoccoStandbyAfterShot"),
        $("laMarzoccoStandbyWhenIdle"),
      ],
      n = deps.filter((i) => i.checked).length;
    return n === deps.length
      ? __WEBUI_TEXT__("settings.sum_all_on")
      : R.sub(__WEBUI_TEXT__("settings.sum_n_of_m"), [n + 1, deps.length + 1]);
  },
  auto: () =>
    [
      on("laMarzoccoPowerOnWithScale") && __WEBUI_TEXT__("settings.sum_wake"),
      on("laMarzoccoShutdownWithScale") && __WEBUI_TEXT__("settings.sum_standby"),
      on("laMarzoccoObserveState") &&
        on("laMarzoccoScaleOffWithMachine") &&
        __WEBUI_TEXT__("settings.sum_scale_off"),
    ]
      .filter(Boolean)
      .join(" + ") || OFF,
  presetMachine: () =>
    [
      document.documentElement.classList.contains("laMarzoccoTemperatureEnabled") &&
        R.withUnit(val("laMarzoccoBrewTargetC"), __WEBUI_TEXT__("runtime.c")),
      !on("laMarzoccoSteamEnabled")
        ? __WEBUI_TEXT__("settings.sum_steam_off")
        : document.documentElement.classList.contains("laMarzoccoSteamByLevel")
          ? R.sub(__WEBUI_TEXT__("settings.sum_steam_level"), [$("laMarzoccoSteamLevel").value])
          : __WEBUI_TEXT__("settings.sum_steam_on"),
    ]
      .filter(Boolean)
      .join(" · "),
  laMarzoccoPresets: () =>
    on("laMarzoccoApplyTemperature") ? __WEBUI_TEXT__("settings.sum_sends_machine_settings") : OFF,
  paddle: () => picked("paddleMode"),
  switch: () =>
    $("momentaryStartEdge").value === "release"
      ? __WEBUI_TEXT__("settings.sum_on_release")
      : __WEBUI_TEXT__("settings.sum_on_press"),
  rinse: () =>
    on("rinseEnabled")
      ? __NATIVE_RINSE__ && on("rinseByMachine")
        ? machineRinse?.state === "off"
          ? __WEBUI_TEXT__("settings.sum_machine_rinse_off")
          : R.sub(__WEBUI_TEXT__("settings.sum_machine_rinse"), [
              machineRinse?.state === "on" ? machineRinse.durationS : val("rinseDurationS"),
            ])
        : R.sub(
            on("rinseDoubleFlickStandby") && !$("rinseDoubleFlickWrap").hidden
              ? __WEBUI_TEXT__("settings.sum_seconds_double_flick")
              : __WEBUI_TEXT__("settings.sum_seconds"),
            [val("rinseDurationS")],
          )
      : OFF,
  scale: () => picked("scalePreference"),
  dripWait: () =>
    R.sub(__WEBUI_TEXT__("settings.sum_seconds"), [`${val("dripDelayS")}–${val("dripMaxWaitS")}`]),
  bookoo: () =>
    ({
      255: __WEBUI_TEXT__("settings.bookoo_volume_keep"),
      0: __WEBUI_TEXT__("settings.sum_silent"),
    })[$("bookooVolume").value] ||
    R.sub(__WEBUI_TEXT__("settings.sum_volume"), [$("bookooVolume").value]),
  tare: () => {
    const cup = on("autoTareOutsideBrew"),
      start = on("autoTare");
    if (cup && start) return __WEBUI_TEXT__("settings.sum_tare_both");
    if (cup) return __WEBUI_TEXT__("settings.sum_tare_cup");
    return start ? __WEBUI_TEXT__("settings.sum_tare_start") : OFF;
  },
  cup: () => R.sub(__WEBUI_TEXT__("settings.sum_min_g"), [val("minimumCupWeightG")]),
  protect: () => {
    const touch = on("avoidAccidentalTouchEnabled");
    if (on("cupProtectionEnabled")) return touch ? __WEBUI_TEXT__("settings.sum_on_touch") : ON;
    return touch ? __WEBUI_TEXT__("settings.sum_touch_only") : OFF;
  },
  noScale: () =>
    ({
      off: __WEBUI_TEXT__("settings.allow_manual_brewing"),
      warn_once: __WEBUI_TEXT__("settings.sum_warn_once"),
      require_scale: __WEBUI_TEXT__("settings.require_a_scale"),
    })[$("noScaleBbwMode").value],
  finish: () => (on("autoToManualGuardEnabled") ? ON : OFF),
  alerts: () => {
    const channel = $("alertOutputChannel");
    if (!on("soundAlertsEnabled")) return OFF;
    if (channel.closest(".buzzerOpt.hidden")) return ON;
    return channel.value === "scale_priority"
      ? __WEBUI_TEXT__("settings.sum_scale_then_buzzer")
      : picked("alertOutputChannel");
  },
};
function minutesText(minutes) {
  const h = Math.floor(minutes / 60),
    m = minutes % 60;
  return [
    h && R.withUnit(R.num(h), __WEBUI_TEXT__("diagnostic.unit_hour")),
    m && R.withUnit(R.num(m), R.UNIT.min),
  ]
    .filter(Boolean)
    .join(" ");
}
// The language of this device. A change loads the new texts first, so the page
// never reloads into a language it cannot show, then starts over in it; the
// browser asks before that drops an unsaved edit.
function initLanguage() {
  const select = $("appLanguage"),
    { all, saved, choose, tag } = globalThis.obbwLanguages;
  select.append(
    ...all.map((l) => Object.assign(new Option(l.name, l.tag), { lang: l.tag, dir: "auto" })),
  );
  // A saved language that this firmware lacks stays saved for the next update.
  let shown = (select.value = all.some((l) => l.tag === saved) ? saved : "");
  select.onchange = async () => {
    const next = choose(select.value).tag;
    select.disabled = true;
    const ready = next === all[0].tag || (await R.languages.fetch(next));
    select.disabled = false;
    if (!ready || !R.languages.save(select.value)) {
      select.value = shown;
      return R.message(__WEBUI_TEXT__("settings.app_language_failed"), "error");
    }
    shown = select.value;
    if (next !== tag) location.reload();
  };
}
// Off until this device turns it on. A toggle is this device's choice and says
// so whether or not notifications can work; a choice they cannot meet has the
// reason below it, and starts working once the reason is gone.
let refreshAppPush = () => {};
function initAppPush() {
  const rows = [
    ["appPush", "shot_result"],
    ["appPushTerms", "la_marzocco_policy"],
    ["appPushStandby", "la_marzocco_standby"],
  ].filter(([id]) => $(id));
  let changing = false;
  const paint = async () => {
    const topics = await R.pushTopics().catch(() => []),
      problem = R.pushProblem();
    if (changing) return;
    for (const [id, topic] of rows) {
      const note = $(id + "Note");
      $(id).checked = topics.includes(topic);
      note.hidden = !($(id).checked && problem);
      note.querySelector("span").textContent = problem && R.pushProblemText(problem);
    }
  };
  for (const [id, topic] of rows)
    $(id).onchange = async () => {
      // One subscription holds every topic, so one change at a time.
      changing = true;
      for (const [other] of rows) $(other).disabled = true;
      try {
        await R.pushSetTopic(topic, $(id).checked);
      } finally {
        changing = false;
        for (const [other] of rows) $(other).disabled = false;
      }
      await paint();
    };
  // Each entry and return to the page: the companion may be paired by now, or
  // the permission allowed in the system settings.
  refreshAppPush = async () => {
    if (changing || !R.webUiStandalone()) return;
    if ((await R.pushTopics().catch(() => [])).length) {
      await R.companionHere(true);
      await R.pushApply();
    }
    await paint();
  };
  R.companionHere().then(paint);
}
export function start() {
  refreshAppPush();
}
export function init() {
  if (ready) return;
  ready = true;
  R.initGroupRows($("workflowPanel"));
  R.registerViewStatus("settings", (s) => {
    applyStatus(s);
    syncHeroTintAvailability();
  });
  R.setSettingsForm({ validateBrewClient, renderPresetReview, renderDefaultPresetSelect });
  renderDefaultPresetSelect();
  R.registerViewStatus("settingsLive", (s) => {
    updateCupMinGuidance(s);
    refreshBookooVolumeWarning(s);
  });
  $("presetCards")?.addEventListener("click", () => setTimeout(updateSettingsOverrides));
  R.uiState.flushSettings = flushSettings;
  if ($("presetNewBtn"))
    $("presetNewBtn").onclick = async () => {
      if (!(await flushSettings())) return;
      R.invalidateSettingsHydration();
      R.command("/api/v1/presets", { action: "new" });
    };
  if ($("presetDupBtn"))
    $("presetDupBtn").onclick = async () => {
      if (!(await flushSettings())) return;
      R.invalidateSettingsHydration();
      R.command("/api/v1/presets", {
        action: "duplicate",
        id: R.presetState.selectedId || R.presetState.activeId,
      });
    };
  if ($("presetResetBtn"))
    $("presetResetBtn").onclick = async () => {
      const p = R.selectedPreset();
      if (!p || !p.isFactory) return;
      // Recipe only is the default answer; the learning reset is the lighter one.
      const answer = await R.askConfirm(
        R.sub(__WEBUI_TEXT__("settings.restore_confirm"), [R.presetLabel(p.name)]),
        __WEBUI_TEXT__("settings.restore_recipe"),
        false,
        __WEBUI_TEXT__("settings.restore_learning"),
      );
      if (!answer) return;
      if (R.uiState.brewDirty) R.clearBrewDirty();
      R.invalidateSettingsHydration();
      R.command("/api/v1/presets", {
        action: answer === "alt" ? "restore_factory_values" : "restore_factory_recipe",
        id: p.id,
      });
    };
  if ($("presetNewCoffeeBtn"))
    $("presetNewCoffeeBtn").onclick = () => R.startNewCoffee(R.selectedPreset().id);
  if ($("presetDeleteBtn"))
    $("presetDeleteBtn").onclick = async () => {
      const p = R.selectedPreset();
      if (!p || p.isFactory) return;
      if (
        await R.askConfirm(
          R.sub(__WEBUI_TEXT__("settings.delete_confirm"), [R.presetLabel(p.name)]),
          __WEBUI_TEXT__("settings.delete"),
          true,
        )
      )
        R.command("/api/v1/presets", { action: "delete", id: p.id });
    };
  if ($("scalePreference")) $("scalePreference").onchange = R.updateScalePreferenceOptions;
  $("forgetPairedScale").onclick = forgetPairedScale;
  document.addEventListener("pointerdown", (e) => {
    if (!e.target.closest(".selBox")) disarmForgetKey();
  });
  document.addEventListener("keydown", (e) => e.key === "Escape" && disarmForgetKey());
  if ($("preferredScaleSelect"))
    $("preferredScaleSelect").onchange = () => {
      disarmForgetKey();
      syncScaleForgetKey();
      selectPreferredScale();
      R.updateScalePreferenceOptions();
    };
  const preferredScaleRename = $("preferredScaleRename");
  if (preferredScaleRename)
    preferredScaleRename.onclick = (e) => {
      e.preventDefault();
      if (preferredScaleRename.getAttribute("aria-disabled") === "true") return;
      R.renameScale();
    };
  // Builds without the Micra integration ship none of its controls.
  if (__LA_MARZOCCO__) {
    if ($("laMarzoccoConnectButton")) $("laMarzoccoConnectButton").onclick = connectLaMarzocco;
    if ($("laMarzoccoSelectButton"))
      $("laMarzoccoSelectButton").onclick = () =>
        selectLaMarzocco($("laMarzoccoMachines").querySelector("input:checked")?.value);
    if ($("laMarzoccoMachines"))
      $("laMarzoccoMachines").onchange = () => ($("laMarzoccoSelectButton").disabled = false);
    if ($("laMarzoccoCancelButton"))
      $("laMarzoccoCancelButton").onclick = () =>
        R.uiState.laMarzoccoChange ? endLaMarzoccoChange() : R.laMarzoccoAction("disconnect");
    if ($("laMarzoccoChangeButton"))
      $("laMarzoccoChangeButton").onclick = async () => {
        $("laMarzoccoLinkedNote").hidden = R.uiState.laMarzoccoChange = true;
        if (!(await R.laMarzoccoAction("relist"))) endLaMarzoccoChange();
      };
    if ($("laMarzoccoDisconnectButton"))
      $("laMarzoccoDisconnectButton").onclick = () =>
        confirm(__WEBUI_TEXT__("settings.disconnect_account_confirm")) && disconnectLaMarzocco();
    for (const id of [
      "laMarzoccoObserveState",
      "laMarzoccoShutdownWithScale",
      "laMarzoccoStandbyAfterShot",
      "laMarzoccoStandbyWhenIdle",
    ])
      if ($(id)) $(id).onchange = updateLaMarzoccoDependentControls;
  }
  // Every #workflowPanel field autosaves its section and refreshes the
  // dependent groups through the shared listener below.
  $("bullseyeTestLink").onclick = (e) => {
    e.preventDefault();
    if (!R.controlsMutable) return;
    R.command(
      "/api/v1/bullseye/test",
      { bullseyeRtttl: $("bullseyeRtttl").value },
      false,
      __WEBUI_TEXT__("settings.playing_rtttl_test"),
      __WEBUI_TEXT__("settings.could_not_play_rtttl_test"),
    );
  };
  // Links between related settings that live in different groups.
  document.querySelectorAll("[data-jump]").forEach((link) => {
    link.onclick = () => {
      const field = $(link.dataset.jump);
      field.closest("details").open = true;
      field.scrollIntoView({ block: "center" });
      field.focus({ preventScroll: true });
    };
  });
  document
    .querySelectorAll("#workflowPanel input,#workflowPanel select,#workflowPanel textarea")
    .forEach((el) => {
      if (
        ["presetRenameInput", "dripSetG", "alphaSet"].includes(el.id) ||
        el.closest("#laMarzoccoSignIn,#laMarzoccoChoose,[data-g=app],.gbsLocal")
      )
        return;
      // Typing waits for a pause; leaving the field (a trusted change) saves
      // now. The number keys' synthetic change counts as typing, and so does
      // a slider drag: releasing it saves.
      const typed = el.tagName === "TEXTAREA" || ["text", "number", "range"].includes(el.type);
      const fn = (e) => {
        linkRecipe(el.id);
        const sec = R.settingsSectionOf(el.id);
        R.uiState.editedFields.add(el.id);
        if (sec === "laMarzocco") $("laMarzoccoLinkedNote").hidden = true;
        if (__NATIVE_RINSE__) {
          if (el.id === "rinseByMachine") machineRinseAsked = el.checked;
          renderMachineRinse();
        }
        R.noteEdit(autosave[sec], !typed ? 300 : e.type === "change" && e.isTrusted ? 0 : 1200);
        R.updateConfigGroups();
        // Failed-save red marks on brew fields hand over to the live yellow
        // preview, which re-runs over the pending set as a whole.
        clearBrewFieldErrors();
        refreshBrewWarnings();
        refreshBookooVolumeWarning();
        renderPresetReview();
      };
      el.addEventListener("input", fn);
      el.addEventListener("change", fn);
    });
  // Set drip and Set learning speed apply at once; the field keeps the
  // owner's value until the readback confirms it. Their two keys move inside
  // the field, left of the − key, and show only while an edit is pending
  // (input[data-edited]): Set applies (as the form's submit button it also
  // answers Enter); the undo key puts the value in use back without
  // applying anything.
  for (const [input, button, undo, key] of [
    ["dripSetG", "dripSetButton", "dripUndoButton", "dripG"],
    ["alphaSet", "alphaSetButton", "alphaUndoButton", "alpha"],
  ]) {
    const apply = $(button),
      restore = $(undo);
    $(input).closest(".numBox").append(apply, restore);
    $(input).addEventListener("input", () => {
      $(input).dataset.edited = "1";
      R.updateBbwControls();
    });
    apply.onclick = () => {
      if (apply.disabled) return;
      delete $(input).dataset.edited;
      R.command("/api/v1/calibration/reset", { [key]: R.number(input), baseRevision: R.formRev });
    };
    restore.onclick = () => {
      if (restore.disabled) return;
      delete $(input).dataset.edited;
      $(input).blur();
      R.updateBbwControls();
    };
  }
  // Quick start alone: the next 3 shots may move the drip at once; the drip
  // in use and the learning speed stay.
  $("dripQuickStartButton").onclick = () =>
    R.command("/api/v1/calibration/reset", { quickStart: true, baseRevision: R.formRev });
  // The "This device" group is browser-local: every control applies at once
  // and nothing in it reaches the controller.
  for (const [id, key] of [
    ["appKeepAwake", "awake"],
    ["appAutoLive", "live"],
    ["appLiveLandscape", "liveLandscape"],
    ["appVibrate", "vibrate"],
    ["appBatteryPct", "batteryPct"],
  ]) {
    if (!$(id)) continue;
    $(id).checked = R.appSetting(key);
    $(id).onchange = () => R.setAppSetting(key, $(id).checked);
  }
  if (__LANGUAGE_CHOICE__) initLanguage();
  for (const option of document.querySelectorAll(
    "#laMarzoccoStandbyRules option,#paddleReturnReminder option",
  ))
    if (!option.text)
      option.text = option.closest("#paddleReturnReminder")
        ? R.withUnit(R.num(+option.value), R.UNIT.s)
        : minutesText(+option.value);
  if ($("appPush")) initAppPush();
  if ($("appSplash")) {
    $("appSplash").checked = R.appSetting("splash");
    $("appSplash").onchange = () => R.setAppSetting("splash", $("appSplash").checked);
  }
  if ($("appHeroTint")) {
    $("appHeroTint").value = R.heroTintMode();
    $("appHeroTint").onchange = () => R.setHeroTintMode($("appHeroTint").value);
  }
  if ($("appHeroCard")) {
    $("appHeroCard").value = R.heroCardOverride() || "default";
    $("appHeroCard").onchange = () => {
      R.setHeroCardOverride($("appHeroCard").value);
      syncHeroTintAvailability();
    };
  }
  syncHeroTintAvailability();
  initMahlkonig();
  // A choice writes the hidden field, which saves with the config section.
  $("beanconquerorChoices").onchange = ({ target }) => {
    if (target.name !== "beanconquerorChoice" || !R.controlsMutable) return;
    $("beanconquerorEndpoint").value = target.value;
    $("beanconquerorEndpoint").dispatchEvent(new Event("change"));
    renderBeanconqueror();
  };
  $("beanconquerorChoices")
    .closest("details")
    .addEventListener("toggle", (e) => {
      bcShown = e.target.open ? "" : bcShown;
      renderBeanconqueror();
    });
  $("beanconquerorCopy").onclick = ({ currentTarget: b }) => {
    // execCommand copies on the plain-HTTP device UI, which has no async
    // clipboard; refused, the address stays selected for a manual copy.
    getSelection().selectAllChildren($("beanconquerorUrl"));
    if (!document.execCommand("copy")) return;
    b.textContent = __WEBUI_TEXT__("settings.beanconqueror_copied");
    setTimeout(() => (b.textContent = __WEBUI_TEXT__("settings.beanconqueror_copy")), 1500);
  };
  // Drip chart cursor, as on the Shots charts: a dot on the chosen bar and a
  // pill with its shot, kept until the chart loses focus or a shot arrives.
  const bars = $("dripBars"),
    make = (tag, cls) => Object.assign(document.createElement(tag), { className: cls });
  bars._seek = (v) => {
    bars.querySelector(".dcSel")?.remove();
    const [lo, hi] = bars._range || [0, -1];
    bars._at = v == null || hi < lo ? null : Math.max(lo, Math.min(hi, v));
    if (bars._at == null) return bars.removeAttribute("aria-valuetext");
    const p = bars._pick(bars._at),
      sel = make("div", "dcSel " + p.kind),
      dot = make("b", ""),
      pill = make("div", "dcPill");
    sel.style.left = `calc((100% + var(--dcGap)) * ${bars._at + 0.5} / 10 - var(--dcGap) / 2)`;
    dot.style.bottom = p.y;
    pill.style.bottom = `calc(${p.y} + 10px)`;
    pill.append(...p.lines.map((t) => Object.assign(make("span", ""), { textContent: t })));
    sel.append(dot, pill);
    bars.append(sel);
    // Above the dot, centred on it and kept within the chart's width.
    const fig = bars.parentElement.getBoundingClientRect(),
      x = sel.getBoundingClientRect().left,
      w = pill.offsetWidth;
    pill.style.left = Math.max(fig.left - x, Math.min(fig.right - x - w, -w / 2)) + "px";
    bars.setAttribute("aria-valuetext", p.lines.join(", "));
  };
  R.bindScrub(
    bars,
    (x) => {
      const b = bars.getBoundingClientRect();
      return Math.round(((x - b.left) / b.width) * 10 - 0.5);
    },
    (v) => bars._seek(v > bars._at ? Math.ceil(v) : Math.floor(v)),
    () => bars._at ?? bars._range?.[1],
  );
  bars.addEventListener("blur", () => bars._seek(null));
  R.setSettingsRenderer((c) => {
    renderDripChart(c);
    R.renderGroupRows($("workflowPanel"), GROUP_SUMMARIES);
    renderBeanconqueror();
  });
}
