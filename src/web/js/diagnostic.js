"use strict";
import * as R from "./runtime.js?v=__FW_ASSET_TAG__";
const $ = R.$;
const CLOCK = { hour: "numeric", minute: "numeric", second: "numeric" },
  DATE = { year: "numeric", month: "numeric", day: "numeric" };
const dateTime = (at) => R.formatDate(at, { ...DATE, ...CLOCK });
const dbm = (v) => R.withUnit(R.num(v), __WEBUI_TEXT__("runtime.dbm"));
const mhz = (v) => R.withUnit(R.num(v), __WEBUI_TEXT__("runtime.mhz"));
function renderLaMarzoccoCloudDiagnostic(lm, viaCompanion) {
  ensureLaMarzoccoRows();
  const set = (id, value) => {
    const el = $("dLaMarzocco" + id);
    if (el) el.textContent = value;
  };
  const none = __WEBUI_TEXT__("diagnostic.cloud_no_call"),
    call = lm.cloudCall;
  set("CloudEmail", lm.email || __WEBUI_TEXT__("diagnostic.cloud_no_account"));
  set(
    "CloudMachine",
    lm.accountConfigured
      ? lm.selectedName || lm.selectedSerial
      : __WEBUI_TEXT__("diagnostic.cloud_no_machine"),
  );
  set("CloudTime", call ? (call.startedAtUtcSec ? utcTime(call.startedAtUtcSec) : "—") : none);
  set("CloudApi", call ? call.method + " " + call.api : none);
  const label = __WEBUI_TEXT__("diagnostic.cloud_results").split("|")[
    [
      "success",
      "canceled",
      "http_error",
      "transport_error",
      "invalid_response",
      "response_too_large",
      "setup_error",
    ].indexOf(call?.result)
  ];
  set(
    "CloudResult",
    call
      ? (label || call.result) +
          (call.httpStatus ? " · HTTP " + call.httpStatus : "") +
          (call.transportStatus ? " · " + call.transportStatus : "")
      : none,
  );
  set("CloudDuration", call ? R.withUnit(R.num(call.durationMs), R.UNIT.ms) : none);
  renderLaMarzoccoWebSocket(lm, set, viaCompanion);
}

const utcTime = (utcSec) =>
  R.sub(__WEBUI_TEXT__("diagnostic.utc_moment"), [R.formatWallTimeLocal(utcSec)]);
const bluetoothName = (list, keys, value) => list.split("|")[keys.indexOf(value)] || value,
  bluetoothError = (error) =>
    bluetoothName(
      __WEBUI_TEXT__("diagnostic.bluetooth_errors"),
      [
        "none",
        "radio_busy",
        "connect_failed",
        "connect_timeout",
        "link_lost",
        "unsupported",
        "token_refused",
        "no_answer",
        "bad_answer",
        "no_memory",
        "host_reset",
      ],
      error,
    );
function renderLaMarzoccoBluetooth(route, ble) {
  if (!ble) return;
  $("dLaMarzoccoBleRoute").textContent = bluetoothName(
    __WEBUI_TEXT__("diagnostic.bluetooth_routes"),
    ["cloud", "waiting", "bluetooth", "none", "released"],
    route,
  );
  $("dLaMarzoccoBleState").textContent =
    bluetoothName(
      __WEBUI_TEXT__("diagnostic.bluetooth_states"),
      [
        "idle",
        "waiting_radio",
        "connecting",
        "preparing",
        "authenticating",
        "ready",
        "busy",
        "closing",
        "lost",
      ],
      ble.state,
    ) + (ble.rssi && ["ready", "busy"].includes(ble.state) ? " · " + dbm(ble.rssi) : "");
  $("dLaMarzoccoBleRead").textContent = ble.readAtUtcSec
    ? utcTime(ble.readAtUtcSec)
    : __WEBUI_TEXT__("diagnostic.cloud_no_call");
  $("dLaMarzoccoBleCommand").textContent =
    ble.command === "none"
      ? __WEBUI_TEXT__("diagnostic.cloud_no_call")
      : bluetoothName(
          __WEBUI_TEXT__("diagnostic.bluetooth_commands"),
          ["on", "off", "temperature"],
          ble.command,
        ) +
        ": " +
        bluetoothName(
          __WEBUI_TEXT__("diagnostic.bluetooth_command_results"),
          ["done", "already", "not_confirmed", "withdrawn", "interrupted"],
          ble.commandResult,
        ) +
        (ble.commandAtUtcSec ? " · " + utcTime(ble.commandAtUtcSec) : "");
  $("dLaMarzoccoBleLinks").textContent = R.sub(__WEBUI_TEXT__("diagnostic.bluetooth_links_count"), [
    ble.links,
    ble.failures,
  ]);
  $("dLaMarzoccoBleQuiet").textContent =
    R.plural(__WEBUI_TEXT__("diagnostic.bluetooth_cloud_up_attempts"), ble.cloudUpAttempts) +
    " · " +
    R.plural(__WEBUI_TEXT__("diagnostic.bluetooth_scale_waits"), ble.scaleWaits);
  $("dLaMarzoccoBleError").textContent =
    bluetoothError(ble.error) + (ble.code ? " · " + ble.code : "");
  $("dLaMarzoccoBleSetup").textContent = __WEBUI_TEXT__("diagnostic.bluetooth_setups").split("|")[
    !ble.token ? 0 : !ble.address ? 1 : 2
  ];
}

// The Bluetooth test buttons.
function renderBleTest(s) {
  const test = s.laMarzocco.bleTest,
    ble = s.laMarzocco.bluetooth;
  if (!test || !ble) return;
  const pick = (key, index) => key.split("|")[index],
    label = (action) =>
      [...$("bleTestButtons").children]
        .find((b) => b.dataset.bleTest === action)
        .textContent.trim(),
    results = [
      "ok",
      "already",
      "not_confirmed",
      "canceled",
      "not_possible",
      "not_connected",
      "no_token",
    ],
    result = results.indexOf(test.result),
    power = !!s.machineControl?.power,
    linked = ble.state === "ready";
  $("bleTestResult").textContent =
    test.action === "none"
      ? __WEBUI_TEXT__("diagnostic.ble_test_none")
      : label(test.action) +
        ": " +
        (test.running
          ? __WEBUI_TEXT__("diagnostic.ble_test_running")
          : (result < 0
              ? bluetoothError(test.result)
              : pick(__WEBUI_TEXT__("diagnostic.ble_test_results"), result)) +
            (["on", "off"].includes(test.power) &&
            ["ok", "already"].includes(test.result) &&
            !["disconnect", "setup"].includes(test.action)
              ? " · " +
                pick(__WEBUI_TEXT__("diagnostic.ble_test_power"), test.power === "on" ? 0 : 1)
              : "") +
            " · " +
            R.withUnit(R.num(test.durationMs / 1000, 1), R.UNIT.s));
  for (const b of $("bleTestButtons").children) {
    const action = b.dataset.bleTest;
    b.disabled =
      !R.webUiOwner ||
      test.running ||
      (action !== "setup" && (!ble.token || !ble.address || (action !== "connect" && !linked))) ||
      (["on", "off"].includes(action) && !power);
  }
  $("bleTestHint").textContent = power
    ? __WEBUI_TEXT__("diagnostic.ble_test_hint")
    : __WEBUI_TEXT__("diagnostic.ble_test_power_off");
}

// On the companion route the state comes from the companion's feed: the row
// says so, and the controller's own socket figures (traffic, pong, heap) hide.
function renderLaMarzoccoWebSocket(lm, set, via) {
  const ws = lm.websocket || {},
    unknown = "—",
    api = lm.connectionType === "api",
    link = api ? 0 : ws.live ? 1 : ws.state === "paused" ? 2 : 0;
  const age = (value) =>
    value && ws.nowMs != null
      ? R.withUnit(R.num(((ws.nowMs - value) >>> 0) / 1000, 1), R.UNIT.s)
      : unknown;
  set(
    "WsState",
    (via
      ? __WEBUI_TEXT__("diagnostic.ws_via_companion")
      : (api ? "API" : (ws.state || unknown).replace(/_/g, " ")) +
        (ws.reason && ws.reason !== "none" ? " · " + ws.reason.replace(/_/g, " ") : "")) +
      (link ? " · " + __WEBUI_TEXT__("diagnostic.ws_links").split("|")[link - 1] : ""),
  );
  set(
    "WsTiming",
    [
      R.sub(__WEBUI_TEXT__("diagnostic.ws_message_age"), [age(ws.messageAtMs)]),
      R.sub(__WEBUI_TEXT__("diagnostic.ws_power_age"), [age(ws.powerAtMs)]),
      ...(via
        ? []
        : [
            "pong " + age(ws.pongAtMs),
            R.sub(__WEBUI_TEXT__("diagnostic.ws_retry"), [ws.retryRemainingMs || 0]),
            R.sub(__WEBUI_TEXT__("diagnostic.ws_stop"), [
              ws.stoppedLatencyMs ?? "—",
              ws.maxStoppedLatencyMs ?? "—",
            ]),
          ]),
    ].join(" · "),
  );
  for (const el of [$("dLaMarzoccoWsTraffic")?.parentElement, $("dLaMarzoccoWsHeap")])
    if (el) el.hidden = !!via;
  set(
    "WsTraffic",
    ["rx", "tx"]
      .map(
        (k) =>
          k.toUpperCase() +
          " " +
          R.sub(__WEBUI_TEXT__("diagnostic.ws_traffic"), [
            ws[k + "BytesPerSecond"] || 0,
            ws[k + "BytesPerMinute"] || 0,
            ws[k + "Bytes"] || 0,
          ]),
      )
      .join("; ") +
      " · " +
      R.plural(__WEBUI_TEXT__("diagnostic.ws_messages"), ws.messages || 0) +
      " · " +
      R.plural(__WEBUI_TEXT__("diagnostic.ws_errors"), ws.errors || 0),
  );
  set("WsPlanned", String(ws.plannedConnections || 0));
  set("WsUnexpected", String(ws.unexpectedConnections || 0));
  set("Cleaning", R.formatLaMarzoccoCleaning(lm));
  set(
    "CleaningHint",
    lm.accountConfigured && lm.observeState && !api && ws.cleaningAvailable
      ? R.sub(__WEBUI_TEXT__("diagnostic.last_reported"), [age(ws.cleaningAtMs)]) +
          " · WebSocket" +
          (!ws.live || (ws.machineConnectedKnown && !ws.machineConnected)
            ? " · " + __WEBUI_TEXT__("diagnostic.stale")
            : "")
      : "",
  );
  set(
    "WsHeap",
    R.sub(__WEBUI_TEXT__("diagnostic.ws_heap"), [
      ws.retainedBytes || 0,
      ...["connect", "stop"].map(
        (k) => (ws[k + "FreeDelta"] ?? unknown) + "/" + (ws[k + "LargestDelta"] ?? unknown),
      ),
      ws.allocationFailures || 0,
    ]),
  );
}
function ensureLaMarzoccoRows() {
  const cloud = $("laMarzoccoCloudDiagnostics");
  const row = (id, title) => {
    if ($(id) || !cloud) return;
    const row = document.createElement("div"),
      label = document.createElement("strong"),
      v = document.createElement("div");
    row.className = "metric laMarzoccoOnly";
    label.textContent = title;
    v.id = id;
    row.append(label, v);
    cloud.append(row);
  };
  const titles = __WEBUI_TEXT__("diagnostic.cloud_titles").split("|");
  [
    "Email",
    "Machine",
    "Time",
    "Api",
    "Result",
    "Duration",
    "WsState",
    "WsTraffic",
    "WsPlanned",
    "WsUnexpected",
  ].forEach((id, i) => row("dLaMarzocco" + (i < 6 ? "Cloud" : "") + id, titles[i]));
  for (const [id, anchor] of [
    ["dLaMarzoccoWsTiming", "dLaMarzoccoWsState"],
    ["dLaMarzoccoWsHeap", "hHeapLargest"],
  ]) {
    if ($(id) || !$(anchor)) continue;
    const hint = document.createElement("small");
    hint.id = id;
    hint.className = "fieldHint laMarzoccoOnly";
    $(anchor).parentElement.append(hint);
  }
}
// Status paints arrive every frame: a table or link row rebuilds only when its
// data changes, so clicks, focus, selection and live-region text survive.
function unchanged(el, data) {
  const key = JSON.stringify(data);
  return el._key === key || ((el._key = key), false);
}
function fillRows(body, rows) {
  if (unchanged(body, rows)) return;
  body.replaceChildren();
  for (const values of rows) {
    const tr = body.insertRow();
    for (const value of values) tr.insertCell().textContent = value;
  }
}
function applyScaleCommands(scale) {
  $("scaleCommandTable").hidden = !scale.supportedCommandsKnown;
  fillRows(
    $("scaleCommandRows"),
    (scale.supportedCommands || []).map((c) => [c.name, c.code]),
  );
  $("scaleCommandHint").textContent = !scale.supportedCommandsKnown
    ? __WEBUI_TEXT__("diagnostic.commands_unknown")
    : scale.model === "bookoo_ultra"
      ? __WEBUI_TEXT__("diagnostic.ultra_charging_note")
      : "";
}
// Every action button stays visible; only the ones the connected scale takes work.
function applyScaleActions(scale) {
  for (const b of $("scaleActionButtons").children)
    b.disabled = !R.webUiOwner || !(scale.actions || []).includes(b.dataset.scaleAction);
  const modes = scale.modes || [];
  $("scaleModeRow").hidden = !modes.length;
  if (!unchanged($("scaleMode"), modes))
    $("scaleMode").replaceChildren(...modes.map((name, index) => new Option(name, index)));
}
function formatWallTime(unixSec, tz) {
  return R.formatWallTimeLocal(unixSec + tz * 60);
}
function formatDiagnosticTimezoneOffset(c) {
  if (c.timezoneOffsetKnown) return R.formatTzLabel(c.appliedTimezoneOffsetMinutes);
  if (c.timezoneResolution === "clock_unavailable") return "—";
  const reason = {
    unconfigured: __WEBUI_TEXT__("runtime.timezone_unconfigured"),
    unknown_zone: __WEBUI_TEXT__("runtime.timezone_unknown_zone"),
    rules_out_of_range: __WEBUI_TEXT__("runtime.timezone_rules_out_of_range"),
  }[c.timezoneResolution];
  return R.formatTzLabel(0) + (reason ? " — " + reason : "");
}
function ntpStateLabel(t) {
  if (!t) return __WEBUI_TEXT__("runtime.not_available");
  return (
    {
      SYNCED: __WEBUI_TEXT__("runtime.synced"),
      STALE: __WEBUI_TEXT__("runtime.stale"),
      SYNCING: __WEBUI_TEXT__("runtime.syncing"),
      FAILED: __WEBUI_TEXT__("runtime.failed"),
      OFF: __WEBUI_TEXT__("runtime.not_synced_2"),
    }[t.state] || __WEBUI_TEXT__("runtime.waiting_for_network")
  );
}
const RR = __WEBUI_TEXT__("diagnostic.reset_reasons").split("|");
function formatUptime(ms) {
  let x = ~~(ms / 1e3),
    p = [],
    d = ~~(x / 86400);
  x %= 86400;
  const h = ~~(x / 3600);
  x %= 3600;
  const m = ~~(x / 60);
  if (d) p.push(R.num(d) + __WEBUI_TEXT__("diagnostic.unit_day"));
  if (d || h) p.push(R.num(h) + __WEBUI_TEXT__("diagnostic.unit_hour"));
  if (d || h || m) p.push(R.num(m) + __WEBUI_TEXT__("runtime.m"));
  p.push(R.num(x % 60) + R.UNIT.s);
  return p.join(" ");
}
function updH(h, s) {
  function b(n, k = false) {
    return !Number.isFinite(n) || n < 0
      ? "—"
      : k
        ? R.withUnit(R.num(n / 1024, 1), __WEBUI_TEXT__("diagnostic.kb"))
        : n >= 1048576
          ? R.num(n / 1048576, 1) + "M"
          : n >= 1024
            ? R.num(Math.round(n / 1024)) + "K"
            : R.num(n) + "b";
  }
  const kb = (n) => b(n, true);
  const t = (i, v) => ($(i).textContent = v || "—");
  const cpu = [
    "hCpu5s",
    "hCpu1m",
    "hCpu5m",
    "hCpuMhz",
    "hTemp",
    "hTPeak",
    "hRamT",
    "hRamU",
    "hRamF",
    // Flash/PSRAM section: hwmon-sourced like the CPU rows above.
    "hFlashMode",
    "hFlashMhz",
    "hPsramMode",
    "hPsramClock",
    "hPsramEcc",
  ];
  if (!h) {
    cpu
      .concat([
        "hHeapMin",
        "hHeapLargest",
        "hPsramT",
        "hPsramF",
        "hPsramL",
        "hUptime",
        "hResetReason",
      ])
      .forEach((i) => t(i, "—"));
    return;
  }
  t("hUptime", typeof h.uptimeMs === "number" && h.uptimeMs >= 0 ? formatUptime(h.uptimeMs) : "—");
  t("hResetReason", s ? RR[s.resetReasonCode] || "?" : "");
  t("hHeapMin", kb(h.minimumFreeHeapBytes));
  t("hHeapLargest", kb(h.largestFreeHeapBlockBytes) + (h.heap ? " · " + h.heap : ""));
  t("hPsramT", b(h.psramSizeBytes));
  t("hPsramF", b(h.psramFreeBytes));
  t("hPsramL", kb(h.psramLargestFreeBlockBytes));
  const w = h.hwmon;
  if (!w) {
    cpu.forEach((i) => t(i, "—"));
    return;
  }
  const load = (v) => (w.cpuLoadValid && typeof v === "number" ? R.num(v, 2) : "");
  const split = (t, a, b) => {
    t = load(t);
    return t && typeof a === "number" && typeof b === "number"
      ? t + " (" + R.num(a, 2) + " + " + R.num(b, 2) + ")"
      : t;
  };
  t("hCpu5s", split(w.cpuLoad5s, w.cpu0Busy, w.cpu1Busy));
  t("hCpu1m", load(w.cpuLoad1m));
  t("hCpu5m", load(w.cpuLoad5m));
  t("hCpuMhz", typeof w.cpuMhz === "number" && w.cpuMhz > 0 ? mhz(w.cpuMhz) : "—");
  t(
    "hFlashMode",
    !w.flashReadMode
      ? "—"
      : w.flashReadMode === w.flashReadModeBuilt || !w.flashReadModeBuilt
        ? w.flashReadMode
        : R.sub(__WEBUI_TEXT__("diagnostic.flash_mode_built"), [
            w.flashReadMode,
            w.flashReadModeBuilt,
          ]),
  );
  t("hFlashMhz", w.flashMhz > 0 ? mhz(w.flashMhz) : "—");
  t("hPsramMode", w.psramMode || "—");
  t("hPsramClock", w.psramMhz > 0 ? mhz(w.psramMhz) : "—");
  t(
    "hPsramEcc",
    typeof w.psramEcc !== "boolean"
      ? "—"
      : !w.psramEcc
        ? __WEBUI_TEXT__("runtime.disabled")
        : __WEBUI_TEXT__("diagnostic.psram_ecc_enabled") +
          (w.psramEccErrors > 0
            ? " · " + R.plural(__WEBUI_TEXT__("diagnostic.psram_ecc_errors"), w.psramEccErrors)
            : ""),
  );
  t("hTemp", w.tempValid ? R.num(w.tempC, 1) + __WEBUI_TEXT__("runtime.c") : "");
  t("hTPeak", w.tempValid ? R.num(w.tempPeakC, 1) + __WEBUI_TEXT__("runtime.c") : "");
  t("hRamT", b(w.ramTotalBytes));
  t("hRamU", b(w.ramUsedBytes));
  t("hRamF", b(w.ramFreeBytes));
}
function formatExtractionGuard(d) {
  return !d.guardEnabled
    ? __WEBUI_TEXT__("runtime.off_2")
    : d.extended
      ? R.sub(__WEBUI_TEXT__("diagnostic.guard_fast_extended"), [
          d.goal ?? "—",
          R.ms(d.minBbwBrewRemainingMs, 1),
        ])
      : d.inShot
        ? __WEBUI_TEXT__("runtime.on_2")
        : __WEBUI_TEXT__("runtime.idle");
}
function formatSlowExtractionGuard(d) {
  return !d.guardEnabled
    ? __WEBUI_TEXT__("runtime.off_2")
    : d.extended
      ? R.sub(__WEBUI_TEXT__("diagnostic.guard_slow_extended"), [d.goal ?? "—"])
      : d.inShot
        ? __WEBUI_TEXT__("runtime.on_2")
        : __WEBUI_TEXT__("runtime.idle");
}
function formatAtmGuard(d) {
  return !d.atmEnabled
    ? __WEBUI_TEXT__("runtime.off_2")
    : d.atmEnforced
      ? R.sub(__WEBUI_TEXT__("diagnostic.guard_scale_lost"), [R.ms(d.atmRemainingMs, 0)])
      : d.atmArmed
        ? __WEBUI_TEXT__("runtime.armed")
        : __WEBUI_TEXT__("runtime.idle");
}
function formatNoScaleGuard(g) {
  if (!g || !g.enabled) return __WEBUI_TEXT__("runtime.off_2");
  if (!g.armed)
    return R.sub(__WEBUI_TEXT__("runtime.temporarily_allowed"), [
      Math.ceil(g.cooldownRemainingMs / 6e4),
    ]);
  return g.mode === "require_scale"
    ? g.scaleUsable
      ? __WEBUI_TEXT__("runtime.ready_2")
      : __WEBUI_TEXT__("runtime.scale_required")
    : __WEBUI_TEXT__("runtime.armed");
}
function formatAccidentalTouch(d) {
  return !d.enabled
    ? __WEBUI_TEXT__("runtime.off_2")
    : d.holding
      ? __WEBUI_TEXT__("runtime.holding")
      : d.inShot
        ? __WEBUI_TEXT__("runtime.active")
        : __WEBUI_TEXT__("runtime.idle");
}
function formatCupProtection(d) {
  return !d.enabled
    ? __WEBUI_TEXT__("runtime.off_2")
    : d.inShot
      ? d.stopIfRemoved
        ? __WEBUI_TEXT__("runtime.armed")
        : __WEBUI_TEXT__("runtime.brew_allowed")
      : d.requireCupToStart && d.scaleUsable && !d.present
        ? __WEBUI_TEXT__("runtime.can_t_brew_no_cup")
        : d.aborted
          ? __WEBUI_TEXT__("runtime.shot_aborted")
          : __WEBUI_TEXT__("runtime.brew_allowed");
}
function renderDiagClock() {
  const t = (i) => (v) => {
    const e = $(i);
    if (e) e.textContent = v || "—";
  };
  const u =
      R.statusUtcAnchorSec > 0
        ? R.statusUtcAnchorSec + Math.floor((performance.now() - R.statusUtcAnchorAt) / 1000)
        : 0,
    utc = u && formatWallTime(u, 0),
    local = u && formatWallTime(u, R.statusTimezoneOffsetMinutes);
  t("ut")(utc && utc.slice(11));
  t("ud")(utc && utc.slice(0, 10));
  t("lt")(local && local.slice(11));
  t("ld")(local && local.slice(0, 10));
  renderLaMarzoccoDiagnostic();
}
let laMarzoccoDiagnosticStatus = null,
  agesUptimeMs = null,
  agesReceivedAtMs = 0,
  companionDiagnosticStatus = null;
// Facts about this browser, not the controller. The firmware serves plain HTTP
// only, so an https: page always came through a reverse proxy, and only there
// can the service worker open the app with the controller off. The companion names itself at
// a same-origin path, with the screens it serves; a direct page never asks the
// controller for it.
function renderScreen() {
  const t = __WEBUI_TEXT__("diagnostic.screen_states").split("|"),
    sw = navigator.serviceWorker,
    c = R.uiState.companionHere,
    screens = Array.isArray(c?.screens) ? c.screens.length : c?.screens;
  $("dUiMode").textContent = R.webUiStandalone() ? t[1] : t[0];
  $("dUiAccess").textContent =
    (location.protocol !== "https:" ? t[2] : c ? R.sub(t[7], [c.name]) : t[3]) +
    (screens > 0 ? " · " + R.sub(__WEBUI_TEXT__("diagnostic.screen_count"), [screens]) : "") +
    " · " +
    location.host;
  $("dUiWorker").textContent = t[sw ? (sw.controller ? 6 : 5) : 4];
  const files = c?.assets,
    states = __WEBUI_TEXT__("diagnostic.screen_files_states").split("|");
  $("dUiFiles").textContent = !files
    ? "—"
    : files.refused > 0
      ? R.sub(states[1], [files.refused, files.lastPath])
      : states[files.legacy ? 2 : 0];
  // What this browser keeps for offline, and why its last update failed.
  const copy = R.offlineCopy();
  $("dUiCopy").textContent =
    (copy?.at
      ? [
          R.plural(__WEBUI_TEXT__("stats.filter_count"), copy.shots),
          R.plural(__WEBUI_TEXT__("diagnostic.screen_offline_copy_activations"), copy.history),
          R.sub(__WEBUI_TEXT__("diagnostic.screen_offline_copy_updated"), [dateTime(copy.at)]),
        ].join(" · ")
      : __WEBUI_TEXT__("diagnostic.screen_offline_copy_none")) +
    (copy?.failed
      ? " · " + R.sub(__WEBUI_TEXT__("diagnostic.screen_offline_copy_failed"), [copy.failed])
      : "");
  logHistoryControls();
}
// Diagnostic → Push: each value says where a notification stopped. Over HTTPS
// only; the companion answers for itself, and the controller's facts come
// with this page's stream.
const pushGroup = () => $("pushGroup");
const pushClock = (seconds) => (seconds > 0 ? dateTime(seconds * 1e3) : "—");
function renderPushController() {
  const c = companionDiagnosticStatus;
  if (!c?.paired) return;
  const words = __WEBUI_TEXT__("diagnostic.push_yes_no").split("|");
  $("dPuWanted").textContent = words[c.pushWanted ? 0 : 1];
  $("dPuEvents").textContent = (c.pushSent ?? "—") + " / " + (c.pushSkipped ?? "—");
  $("dPuLastSent").textContent =
    c.pushLastS >= 0
      ? R.sub(__WEBUI_TEXT__("diagnostic.push_last_sent_value"), [
          c.pushLastId,
          formatUptime(c.pushLastS * 1e3),
        ])
      : "—";
  $("dPuLastSkip").textContent = c.pushSkip || "—";
}
async function renderPushDevice() {
  const words = __WEBUI_TEXT__("diagnostic.push_yes_no").split("|"),
    blocked = R.pushBlocked(),
    subscription = await R.pushSubscription().catch(() => null);
  $("dPuSupport").textContent = blocked ? R.pushProblemText(blocked) : words[0];
  $("dPuPermission").textContent = "Notification" in window ? Notification.permission : "—";
  $("dPuSubscription").textContent = subscription
    ? new URL(subscription.endpoint).hostname +
      " · " +
      __WEBUI_TEXT__("diagnostic.push_key_match").split("|")[R.pushKeyMatches(subscription) ? 0 : 1]
    : words[1];
  const state = await caches?.open("push-state").catch(() => null),
    when = async (name) => {
      const at = (await (await state?.match(name))?.json())?.at;
      return at ? dateTime(at) : "—";
    };
  $("dPuReceived").textContent = await when("/received");
  $("dPuTapped").textContent = await when("/tapped");
  for (const button of pushGroup().querySelectorAll("[data-result]"))
    button.disabled = !subscription;
  return subscription;
}
function pushListRow(text, action) {
  const row = document.createElement("div");
  row.textContent = text;
  if (action) row.append(" ", action);
  return row;
}
async function renderPushCompanion() {
  const status = await (await R.companionLog("/__companion/push/status")).json();
  const n = status.counters,
    last = status.lastEvent;
  $("dPuKey").textContent = status.fingerprint;
  $("dPuCounts").textContent = [
    n.events,
    n.sent,
    n.accepted,
    n.failed,
    n.removed,
    status.pending,
  ].join(" / ");
  $("dPuLastEvent").textContent = last
    ? R.plural(
        __WEBUI_TEXT__("diagnostic.push_last_event_value"),
        last.devices,
        last.key,
        pushClock(last.receivedAt),
        Object.values(last.answers).join(", ") || "—",
        Object.keys(last.receivedOn).length,
      )
    : "—";
  $("dPuLastError").textContent = status.lastError || "—";
  $("dPuDevices").replaceChildren(
    ...status.devices.map((device) => {
      const remove = document.createElement("button");
      remove.type = "button";
      remove.className = "btnGlyph";
      remove.textContent = __WEBUI_TEXT__("diagnostic.push_remove");
      remove.onclick = () =>
        R.companionLog("/__companion/push/remove", { id: device.id })
          .then(renderPushGroup)
          .catch(pushSampleError);
      return pushListRow(
        [device.label || device.id, device.service, pushClock(device.lastOkAt), device.lastError]
          .filter((part) => part && part !== "—")
          .join(" · "),
        remove,
      );
    }),
  );
  $("dPuActivity").replaceChildren(
    ...status.activity.map((entry) =>
      pushListRow(
        [pushClock(entry.at), entry.kind, entry.key, entry.status, entry.detail]
          .filter(Boolean)
          .join(" · "),
      ),
    ),
  );
}
const pushSampleError = (error) => {
  $("dPuSample").textContent = R.sub(__WEBUI_TEXT__("diagnostic.push_failed"), [
    error.error || error.message,
  ]);
};
function renderPushGroup() {
  renderPushController();
  return Promise.all([renderPushDevice(), renderPushCompanion().catch(pushSampleError)]);
}
function initPushGroup() {
  if (location.protocol !== "https:") return;
  const group = pushGroup();
  group.hidden = false;
  group.addEventListener("toggle", () => {
    if (group.open) renderPushGroup();
  });
  for (const button of group.querySelectorAll("[data-result]"))
    button.onclick = async () => {
      const delayS = $("dPuWait").checked ? 30 : 0,
        subscription = await R.pushSubscription(),
        result = button.dataset.result;
      $("dPuSample").textContent = __WEBUI_TEXT__("diagnostic.push_asked");
      try {
        await R.companionLog("/__companion/push/test", {
          endpoint: subscription.endpoint,
          ...(result === "terms" || result === "standby"
            ? {
                topic: result === "terms" ? "la_marzocco_policy" : "la_marzocco_standby",
                d: { v: 1, test: true },
              }
            : {
                topic: "shot_result",
                d: { v: 1, test: true, s: 28.4, r: result, g: 36.2, w: "m" },
              }),
          delayS,
        });
        setTimeout(
          () => {
            if (group.open) renderPushGroup();
          },
          (delayS + 3) * 1e3,
        );
      } catch (error) {
        pushSampleError(error);
      }
    };
}
// The paired companion as the controller sees it.
function renderCompanionDiagnostic(c) {
  const t = (id, v) => ($(id).textContent = (c.paired && v) || "—"),
    pair = (a, b) => (a ?? "—") + " / " + (b ?? "—");
  companionDiagnosticStatus = c;
  if (pushGroup()?.open) renderPushController();
  $("dCoName").textContent = c.paired ? c.name : __WEBUI_TEXT__("diagnostic.companion_not_paired");
  t("dCoAddress", c.address);
  // The protocol is known only while linked, or when this controller refused it.
  t(
    "dCoVersion",
    c.version +
      (c.protocol > 0
        ? " · " + R.sub(__WEBUI_TEXT__("diagnostic.companion_protocol"), [c.protocol])
        : "") +
      (c.peerProtocol > 0
        ? " · " + R.sub(__WEBUI_TEXT__("diagnostic.companion_protocol_refused"), [c.peerProtocol])
        : ""),
  );
  t("dCoLink", c.link + (c.linkAgeS >= 0 ? " · " + formatUptime(c.linkAgeS * 1e3) : ""));
  t("dCoLinkCounts", pair(c.reconnects, c.authFailures));
  const on = (v) => (v ? __WEBUI_TEXT__("runtime.on_2") : __WEBUI_TEXT__("runtime.off_2"));
  // The relay serves the screens; refused relayed requests count separately.
  t(
    "dCoUi",
    on(c.ui !== false) +
      (c.relay ? " · " + c.relay : "") +
      (c.relayRejects > 0
        ? " · " + R.sub(__WEBUI_TEXT__("diagnostic.companion_rejects"), [c.relayRejects])
        : ""),
  );
  // The log stream: the switch, the sent cursor, the last flush and the
  // events this boot reported missing to the companion.
  t(
    "dCoLog",
    on(c.log !== false) +
      (c.logFlushS >= 0
        ? " · " +
          R.sub(__WEBUI_TEXT__("diagnostic.companion_log_flush"), [formatUptime(c.logFlushS * 1e3)])
        : "") +
      (c.logGaps > 0
        ? " · " + R.sub(__WEBUI_TEXT__("diagnostic.companion_log_gaps"), [c.logGaps])
        : ""),
  );
  // The archive: the switch and the last record frame sent to the companion.
  t(
    "dCoArchive",
    on(c.archiveSwitch !== false) +
      (c.archiveSyncS >= 0
        ? " · " +
          R.sub(__WEBUI_TEXT__("diagnostic.companion_log_flush"), [
            formatUptime(c.archiveSyncS * 1e3),
          ])
        : ""),
  );
  logHistoryControls();
  if (!__LA_MARZOCCO__) return;
  t("dCoRoute", c.route + (c.reason ? " · " + c.reason.replace(/_/g, " ") : ""));
  t(
    "dCoLm",
    on(c.lm) +
      " · " +
      __WEBUI_TEXT__("diagnostic.companion_upstream").split("|")[c.upstream ? 0 : 1],
  );
  t("dCoCounts", pair(c.routeSwitches, c.commands));
}
function renderLaMarzoccoDiagnostic() {
  const lm = __LA_MARZOCCO__ && laMarzoccoDiagnosticStatus;
  if (!lm || !$("dLaMarzoccoPowerValue")) return;
  const age = lm.sampleValid
      ? (lm.sampleAgeMs || 0) + Math.max(0, Date.now() - lm.receivedAtMs)
      : 0,
    // The firmware marks an old sample itself; this covers frames that stopped
    // coming, past the 4 s a new sample's age takes to arrive.
    stale =
      lm.freshnessPolicy !== "connection" &&
      lm.quality === "current" &&
      age >= lm.freshnessMs + 4e3,
    power = lm.powerState,
    source = {
      api: "API",
      websocket: "WebSocket",
      api_initial: __WEBUI_TEXT__("diagnostic.api_via_websocket"),
      bluetooth: __WEBUI_TEXT__("runtime.over_bluetooth"),
    }[lm.powerSource],
    busy = ["queued", "authenticating", "listing", "running", "backoff"].includes(lm.phase),
    unavailable = !lm.accountConfigured
      ? __WEBUI_TEXT__("runtime.not_connected")
      : !lm.observeState
        ? __WEBUI_TEXT__("runtime.disabled")
        : "";
  $("dLaMarzoccoPowerValue").textContent = power || "—";
  const brief = $("dLaMarzoccoPowerBrief");
  if (brief) brief.textContent = power || "—";
  $("dLaMarzoccoMode").textContent = (lm.observedMode || "—") + (source ? " (" + source + ")" : "");
  $("dLaMarzoccoQuality").textContent = (stale ? "stale" : lm.quality) || "—";
  $("dLaMarzoccoAge").textContent =
    lm.temperatureState +
    "/" +
    lm.temperatureError +
    " · " +
    (lm.sampleValid
      ? R.sub(__WEBUI_TEXT__("diagnostic.seconds_ago"), [Math.floor(age / 1000)])
      : __WEBUI_TEXT__("runtime.no_sample"));
  const boiler = lm.boiler || {},
    coffee = boiler.coffee || {},
    steam = boiler.steam || {},
    boilerAge = boiler.sampleAgeMs
      ? Math.floor((boiler.sampleAgeMs + Math.max(0, Date.now() - lm.receivedAtMs)) / 1000)
      : 0,
    readinessLabel = __WEBUI_TEXT__("diagnostic.readiness_states").split("|")[
      ["off", "warming_up", "waiting_for_steam", "ready", "needs_water", "unknown"].indexOf(
        lm.readiness,
      )
    ],
    waterLabel =
      __WEBUI_TEXT__("diagnostic.water_states").split("|")[
        [coffee.state, steam.state].includes("no_water")
          ? 1
          : [coffee.state, steam.state].some((x) => x && x !== "unknown" && x !== "unsupported")
            ? 0
            : 2
      ],
    // The absolute readyAt timestamp lets the remaining time tick locally
    // without stream frames; the sample age interpolates the same way.
    boilerRow = (b, qualifier) => {
      if (unavailable) return unavailable;
      const parts = [];
      if (b.state) parts.push(b.state.replace(/_/g, " "));
      if (qualifier) parts.push(qualifier);
      const left = Math.max(0, b.readyAtUtcSec ? b.readyAtUtcSec - R.deviceUtcSec() : 0);
      if ((b.state === "heating_up" || b.state === "eco") && b.readyAtUtcSec)
        parts.push(
          R.sub(__WEBUI_TEXT__("diagnostic.ready_in"), [
            Math.floor(left / 60),
            left % 60,
            utcTime(b.readyAtUtcSec),
          ]),
        );
      if (boilerAge) parts.push(R.sub(__WEBUI_TEXT__("diagnostic.seconds_ago"), [boilerAge]));
      return parts.length ? parts.join(" · ") : "—";
    };
  $("dLaMarzoccoReadiness").textContent = unavailable || readinessLabel || lm.readiness || "—";
  $("dLaMarzoccoBrewBoiler").textContent = boilerRow(
    coffee,
    coffee.targetDeciC
      ? R.withUnit(R.num(coffee.targetDeciC / 10, 1), __WEBUI_TEXT__("runtime.c"))
      : "",
  );
  $("dLaMarzoccoSteamBoiler").textContent = boilerRow(
    steam,
    /^level_/.test(steam.level || "")
      ? R.sub(__WEBUI_TEXT__("diagnostic.steam_level"), [steam.level.slice(6)])
      : "",
  );
  $("dLaMarzoccoWater").textContent = unavailable || waterLabel;
  const refresh = $("laMarzoccoRefreshLink");
  if (refresh) {
    const disabled = !R.controlsMutable || !lm.observeState || !lm.accountConfigured || busy;
    refresh.setAttribute("aria-disabled", String(disabled));
    refresh.tabIndex = disabled ? -1 : 0;
  }
}
// Diagnostic sections are painted only from the owned WebSocket cache.
function applyDiagnosticLive(s) {
  const t = (i, v) => {
      const e = $(i);
      if (e) e.textContent = v || "—";
    },
    sf = s.safety || {},
    sc = s.scale || {},
    cp = s.cupPresence || {};
  t("dMachine", s.machineState);
  const lm = s.laMarzocco;
  if (lm) {
    // The ages come with the sampled telemetry, whose uptime always moves; until
    // the next one this page counts them.
    if (agesUptimeMs !== s.health?.uptimeMs) {
      agesUptimeMs = s.health?.uptimeMs;
      agesReceivedAtMs = Date.now();
    }
    laMarzoccoDiagnosticStatus = { ...lm, receivedAtMs: agesReceivedAtMs };
    renderLaMarzoccoDiagnostic();
  }
  t("dBrew", R.formatBackflushState(s) || s.state);
  t("dCup", cp.state);
  t(
    "dScaleName",
    sc.connectedMac ? sc.connectedFriendlyName || "—" : __WEBUI_TEXT__("runtime.not_connected"),
  );
  R.updateScaleRenameUi(
    "dScaleNameRenameWrap",
    sc.connectedMac || "",
    sc.connectedFriendlyName || "",
  );
  t("dCupWeight", R.formatCupWeight(s));
  t(
    "dActivator",
    s.physicalActivatorOn ? __WEBUI_TEXT__("runtime.on") : __WEBUI_TEXT__("runtime.off"),
  );
  if ($("dReed"))
    t("dReed", s.reedOn ? __WEBUI_TEXT__("runtime.on") : __WEBUI_TEXT__("runtime.off"));
  t("dRelay", s.relayClosed ? __WEBUI_TEXT__("runtime.on") : __WEBUI_TEXT__("runtime.off"));
  t("dSource", s.controlSource);
  t(
    "dSafety",
    sf.state +
      (s.backflush
        ? " · " +
          R.sub(__WEBUI_TEXT__("diagnostic.backflush_limit"), [
            s.backflush.hardLimitMs / 1000,
            Math.ceil(s.backflush.remainingMs / 1000),
          ])
        : ""),
  );
  t("dFault", sf.fault !== "NONE" ? sf.fault : s.backflush?.stopReason || sf.fault);
  t(
    "dWatchdog",
    sf.taskWatchdogReady ? __WEBUI_TEXT__("runtime.ready_3") : __WEBUI_TEXT__("runtime.fault"),
  );
  t(
    "dExternal",
    sf.externalHardware
      ? __WEBUI_TEXT__("runtime.present_2")
      : __WEBUI_TEXT__("runtime.not_configured"),
  );
  t("dStream", sc.streamState);
  t("dControl", sc.controlState);
  t("dScaleRssi", typeof sc.rssi === "number" ? dbm(sc.rssi) : "");
  const battery = R.scaleBatteryText(sc.available ? sc.batteryPct : null);
  t("dScaleBattery", battery);
  if ($("dScaleBatteryRow")) $("dScaleBatteryRow").hidden = !battery;
  t("hRecoveredStales", String(sc.recoveredStaleCount));
  t(
    "hStaleTime",
    typeof sc.recoveredStaleMs === "number"
      ? R.withUnit(R.num(sc.recoveredStaleMs), R.UNIT.ms)
      : "",
  );
  const wi = sc.weightUpdateIntervalMs;
  t(
    "hScaleRate",
    typeof wi === "number" && wi > 0
      ? R.sub(__WEBUI_TEXT__("diagnostic.update_rate"), [R.num(1000 / wi, 1), wi])
      : "",
  );
  t("hScaleGaps", String(sc.packetGaps));
  t("hScaleGapMax", R.withUnit(R.num(sc.maxPacketGapMs), R.UNIT.ms));
  t("hScaleRejected", String(sc.rejectedPackets));
  t("hScaleReconnects", String(sc.reconnects));
  t(
    "hLastDisconnect",
    sc.lastDisconnect?.summary ||
      sc.lastDisconnectReasonName ||
      __WEBUI_TEXT__("diagnostic.none_2"),
  );
  t("hScaleCommandFailure", sc.lastCommandFailure?.summary || __WEBUI_TEXT__("diagnostic.none_3"));
  t("hEventsDropped", String(sc.eventsDropped));
  t("dScaleWeight", R.formatScaleWeight(s));
  t("dScaleTimer", R.formatScaleTimer(s));
}
let lastCmdFailShown = 0;
function applyDiagnosticStatus(s) {
  if (!s) return;
  const u = R.adminUnlockedFor(s);
  R.syncAdminSessionUi(u);
  // Reads stay public; actions follow the firmware gate: Admin or the public
  // page for .diagGate, Admin alone for .adminGate.
  const locked = !u && !s.development;
  for (const e of document.querySelectorAll(".diagGate")) e.inert = locked && !R.diagnosticVisible;
  for (const e of document.querySelectorAll(".adminGate")) e.inert = locked;
  const t = (i, v) => ($(i).textContent = v || "—");
  t("hFirmware", s.firmwareVersion);
  t("hFirmwareBuilt", R.firmwareBuilt(s));
  t("hBoot", typeof s.bootId === "number" && s.bootId ? "#" + s.bootId : "");
  const m = s.maintenance;
  t(
    "maintenance",
    m.active
      ? __WEBUI_TEXT__("runtime.reserved")
      : m.persistFailed
        ? __WEBUI_TEXT__("runtime.save_failed")
        : m.persistPending
          ? __WEBUI_TEXT__("runtime.saving")
          : __WEBUI_TEXT__("runtime.idle"),
  );
  t("hLease", m.active ? String(m.leaseId) : "");
  t("hLoopMax", R.withUnit(R.num(s.health.loopMaxGapMs), R.UNIT.ms));
  updH(s.health, s.safety);
  const nv = s.nvs || {},
    nf = nv.lastFailure;
  t(
    "hNvsLayout",
    nv.layoutExpected ? __WEBUI_TEXT__("runtime.expected") : __WEBUI_TEXT__("runtime.mismatch"),
  );
  t(
    "hNvsSize",
    typeof nv.partitionBytes === "number"
      ? R.withUnit(R.num(Math.round(nv.partitionBytes / 1024)), R.UNIT.kib)
      : "",
  );
  t(
    "hNvsEntries",
    nv.statsValid && typeof nv.usedEntries === "number"
      ? nv.usedEntries + " / " + nv.availableEntries
      : "",
  );
  t(
    "hNvsTotal",
    nv.statsValid && typeof nv.freeEntries === "number"
      ? nv.freeEntries + " / " + nv.totalEntries
      : "",
  );
  t(
    "hNvsNamespaces",
    nv.statsValid && typeof nv.namespaces === "number" ? String(nv.namespaces) : "",
  );
  t("hNvsFailures", typeof nv.failures === "number" ? String(nv.failures) : "");
  t(
    "hNvsLastFailure",
    nf
      ? nf.subsystem + " · " + nf.operation + " · " + nf.errorName
      : __WEBUI_TEXT__("runtime.none_2"),
  );
  t(
    "hNvsLockTimeouts",
    typeof nv.flashIoLockTimeouts === "number" ? String(nv.flashIoLockTimeouts) : "",
  );
  t(
    "lastCommand",
    s.lastCommand && s.lastCommand.requestId
      ? String(s.lastCommand.requestId)
      : __WEBUI_TEXT__("runtime.none"),
  );
  t("lastCommandState", s.lastCommand && s.lastCommand.requestId ? s.lastCommand.state || "" : "");
  if (
    s.lastCommand &&
    (s.lastCommand.state === "FAILED" || s.lastCommand.state === "CANCELED") &&
    s.lastCommand.requestId &&
    s.lastCommand.requestId !== lastCmdFailShown
  ) {
    lastCmdFailShown = s.lastCommand.requestId;
    R.message(
      s.lastCommand.state === "FAILED"
        ? __WEBUI_TEXT__("diagnostic.last_command_failed")
        : __WEBUI_TEXT__("diagnostic.last_command_canceled"),
      "error",
    );
  }
  const time = s.time;
  t("ntpStatus", ntpStateLabel(time));
  t("ntpServer", time && time.activeServer);
  t("zoneName", s.config.timezoneId || __WEBUI_TEXT__("runtime.timezone_pending"));
  t("uo", formatDiagnosticTimezoneOffset(s.config));
  t(
    "lastSync",
    time?.lastSyncUtcSec &&
      s.config.lastSyncOffsetKnown &&
      formatWallTime(time.lastSyncUtcSec, s.config.lastSyncAppliedTimezoneOffsetMinutes),
  );
  renderDiagClock();
  const n = s.network;
  t("hWifiState", n.staState);
  t("hWifiPs", n.wifiPs);
  t("hWifiCoex", n.wifiCoex);
  t("hSsid", n.ssid);
  t(
    "hWifiChannel",
    n.staState === "CONNECTED" && typeof n.channel === "number" && n.channel > 0
      ? String(n.channel)
      : "",
  );
  t("hWifiIp", n.staIp);
  t("hWifiSignal", typeof n.signalQualityPct === "number" ? R.percent(n.signalQualityPct) : "");
  t("hWifiRssi", typeof n.rssi === "number" ? dbm(n.rssi) : "");
  t(
    "hWifiCreds",
    n.wifiConfigured ? __WEBUI_TEXT__("runtime.saved") : __WEBUI_TEXT__("runtime.none_2"),
  );
  t(
    "hWifiIpMode",
    n.ipMode === "static" ? __WEBUI_TEXT__("runtime.static_ip") : __WEBUI_TEXT__("runtime.dhcp"),
  );
  t(
    "hWifiConfirm",
    n.configState === "PENDING"
      ? n.confirmRemainingMs
        ? R.sub(__WEBUI_TEXT__("diagnostic.pending_for"), [Math.ceil(n.confirmRemainingMs / 1000)])
        : __WEBUI_TEXT__("runtime.pending")
      : "",
  );
  t(
    "hApState",
    n.apActive ? __WEBUI_TEXT__("runtime.active_2") : __WEBUI_TEXT__("runtime.inactive"),
  );
  t("hApSsid", n.apSsid || __WEBUI_TEXT__("runtime.ap_ssid"));
  t("hApIp", n.apIp);
  t("hApClients", String(n.apClients));
  const ser = s.serial || {};
  t(
    "dSerialIo4",
    { closed: __WEBUI_TEXT__("runtime.closed"), open: __WEBUI_TEXT__("runtime.open_2") }[ser.io4] ||
      "—",
  );
  t(
    "dSerialState",
    {
      enabled_jtag: __WEBUI_TEXT__("runtime.enabled_compile_flag"),
      enabled_io4: __WEBUI_TEXT__("runtime.enabled_io04"),
      disabled: __WEBUI_TEXT__("runtime.disabled"),
    }[ser.state] || "—",
  );
  const f = s.compileFlags;
  if (!f) return;
  t("dBz", f.buzzer);
  t(
    "dCircuit",
    f.remoteMachineControl
      ? __WEBUI_TEXT__("runtime.enabled")
      : __WEBUI_TEXT__("runtime.disabled_2"),
  );
  // Updates match on the full "<name>-r<revision>"; apart they're easier to read.
  const named = (full = "—") => {
    const [, name, revision] = /^(.*?)(?:-r(\d+))?$/.exec(full);
    return (
      name +
      " · " +
      (revision
        ? R.sub(__WEBUI_TEXT__("diagnostic.revision"), [revision])
        : __WEBUI_TEXT__("diagnostic.no_revision"))
    );
  };
  t("dArch", "ESP32-S3 · " + f.arch);
  t("dBoardProfile", named(f.hardwareProfile));
  t("dMachineProfile", f.machineBrand + " " + f.machineModel + " · " + named(f.machineProfile));
  t(
    "dBuild",
    [
      f.release
        ? __WEBUI_TEXT__("diagnostic.release_build")
        : __WEBUI_TEXT__("diagnostic.own_build"),
      "ESP-IDF " + f.idf,
      f.optimization.replace("-", ""),
    ].join(" · "),
  );
}
let ready = false;
const flags = (o, ...keys) => keys.map((k) => k + "=" + (o[k] ? "1" : "0")).join(" ");
function fmtTaskPct(n) {
  return Number.isFinite(n) ? R.percent(R.num(n, 1)) : "—";
}
function applyTaskProfiler(t) {
  const T = $("hTaskState"),
    E = $("hTaskElapsed"),
    B = $("taskTableBody"),
    H = $("taskTableHint"),
    A = $("taskProfilerStartButton"),
    P = $("taskProfilerStopButton"),
    own = !!R.webUiOwner;
  if (!t || typeof t.state != "string") {
    if (T) T.textContent = "—";
    if (E) E.textContent = "—";
    if (B) fillRows(B, []);
    if (H) H.textContent = "";
    if (A) A.disabled = !own;
    if (P) P.disabled = true;
    return;
  }
  const run = t.state === "running";
  if (T) {
    let s =
      {
        never: __WEBUI_TEXT__("diagnostic.idle"),
        running: __WEBUI_TEXT__("diagnostic.running"),
        stopped: __WEBUI_TEXT__("diagnostic.stopped"),
        failed: __WEBUI_TEXT__("diagnostic.failed"),
      }[t.state] || t.state;
    if (
      t.stopReason &&
      ((t.state === "failed" && t.stopReason !== "none") ||
        (t.state === "stopped" && t.stopReason === "timeout"))
    )
      s += " (" + t.stopReason + ")";
    T.textContent = s;
  }
  if (E)
    E.textContent = ["running", "stopped", "failed"].includes(t.state)
      ? R.num(Math.floor((t.elapsedMs || 0) / 1e3)) + R.UNIT.s
      : "—";
  if (A) A.disabled = run || !own;
  if (P) P.disabled = !run || !own;
  if (B)
    fillRows(
      B,
      (t.rows || [])
        // Phase and section rows publish names before any session records
        // samples; without samples they are placeholders, not measurements.
        .filter(
          (r) =>
            r.sampleCount ||
            !(r.name?.startsWith("loopTask/") || r.name?.startsWith("scaleWorker/")),
        )
        .map((r) => [
          r.name || "—",
          [0, 1].includes(r.core) ? r.core : "—",
          fmtTaskPct(r.currentCpuPct),
          fmtTaskPct(r.averageCpuPct),
          r.stackMinWords < 4294967295 ? (r.stackMinWords ?? "—") : "—",
        ]),
    );
  if (H) {
    // Before any session the published totals are placeholders too; keep the
    // section at the empty hint instead of a "Total now 0.0%" zero line.
    const session = ["running", "stopped", "failed"].includes(t.state);
    const total = __WEBUI_TEXT__("diagnostic.total_now");
    const p = t.truncated ? [__WEBUI_TEXT__("diagnostic.list_truncated")] : [];
    for (const [label, value] of [
      [__WEBUI_TEXT__("diagnostic.other_now"), t.unreportedCurrentCpuPct],
      [__WEBUI_TEXT__("diagnostic.other_avg"), t.unreportedAverageCpuPct],
      [total, t.currentTotalCpuPct],
    ])
      if (Number.isFinite(value) && (label === total ? session : value > 0.05))
        p.push(label + " " + fmtTaskPct(value));
    if (!p.length && !session) p.push(__WEBUI_TEXT__("diagnostic.tasks_empty"));
    H.textContent = p.join(" · ");
  }
}
// The guard switches are Home's config and noScaleShotGuard paths; the stop
// weight and early target are shared by both extraction guards.
function applyDiagnosticGuards(s) {
  const g = s && s.guards;
  if (!g) return;
  const c = s.config || {},
    h = s.noScaleShotGuard || {},
    shared = { targetReachedEarly: g.targetReachedEarly, activeStopWeightG: g.activeStopWeightG },
    live = !!s.machineRunning,
    b = !!c.brewByWeight,
    ns = { ...g.noScale, enabled: h.enabled, armed: h.armed, mode: c.noScaleBbwMode },
    atm = { ...g.atm, enabled: c.autoToManualGuardEnabled },
    slow = { ...g.slowExtraction, enabled: c.slowExtractionGuardEnabled, ...shared },
    fast = { ...g.fastExtraction, enabled: c.fastExtractionGuardEnabled, ...shared },
    touch = { ...g.accidentalTouch, enabled: c.avoidAccidentalTouchEnabled },
    cup = {
      ...g.cupProtection,
      enabled: c.cupProtectionEnabled,
      stopIfRemoved: c.stopIfCupRemoved,
      requireCupToStart: c.requireCupToStart,
      present: s.cupPresence?.present,
    },
    t = (i, v) => {
      const e = $(i);
      if (e) e.textContent = v || "—";
    };
  t(
    "dGuardNoScaleUser",
    formatNoScaleGuard(b ? { ...ns, scaleUsable: !!g.scaleUsable } : { enabled: false }),
  );
  t("dGuardNoScaleRaw", flags(ns, "enabled", "armed", "hold", "scaleWasAvailable"));
  t(
    "dGuardAtmUser",
    formatAtmGuard({
      atmEnabled: b && !!atm.enabled,
      atmEnforced: live && !!atm.enforced,
      atmArmed: live && !!atm.armed,
      atmRemainingMs: atm.remainingMs,
    }),
  );
  t(
    "dGuardAtmRaw",
    flags(atm, "enabled", "armed", "enforced") + " remainingMs=" + (atm.remainingMs || 0),
  );
  t(
    "dGuardSlowUser",
    formatSlowExtractionGuard({
      guardEnabled: b && !!slow.enabled,
      extended: live && !!slow.extended,
      goal: slow.activeStopWeightG,
      inShot: live,
    }),
  );
  t(
    "dGuardSlowRaw",
    flags(slow, "enabled", "extended", "targetReachedEarly") +
      " activeStopWeightG=" +
      (typeof slow.activeStopWeightG === "number" ? slow.activeStopWeightG.toFixed(1) : "0.0"),
  );
  t(
    "dGuardFastUser",
    formatExtractionGuard({
      guardEnabled: b && !!fast.enabled,
      extended: live && !!fast.extended,
      goal: fast.activeStopWeightG,
      minBbwBrewRemainingMs: fast.minBbwBrewTimeRemainingMs,
      inShot: live,
    }),
  );
  t(
    "dGuardFastRaw",
    flags(fast, "enabled", "extended", "targetReachedEarly") +
      " activeStopWeightG=" +
      (typeof fast.activeStopWeightG === "number" ? fast.activeStopWeightG.toFixed(1) : "0.0") +
      " minBbwBrewTimeRemainingMs=" +
      (fast.minBbwBrewTimeRemainingMs || 0),
  );
  t(
    "dGuardTouchUser",
    formatAccidentalTouch({
      enabled: b && !!touch.enabled,
      holding: live && !!touch.holding,
      inShot: live,
    }),
  );
  t(
    "dGuardTouchRaw",
    flags(touch, "enabled", "holding") +
      " phase=" +
      (touch.phase || "STARTUP") +
      " class=" +
      (touch.class || "OK") +
      " pendingCount=" +
      (touch.pendingCount || 0),
  );
  t(
    "dGuardCupUser",
    formatCupProtection({
      enabled: b && !!cup.enabled,
      requireCupToStart: !!cup.requireCupToStart,
      stopIfRemoved: !!cup.stopIfRemoved,
      present: !!cup.present,
      scaleUsable: !!g.scaleUsable,
      inShot: live,
      aborted: !live && !!g.lastShotCupRemoved,
    }),
  );
  t(
    "dGuardCupRaw",
    flags(
      cup,
      "enabled",
      "stopIfRemoved",
      "requireCupToStart",
      "present",
      "startHold",
      "removedPending",
      "bbwProtectionActive",
      "bbwProtectionEnded",
    ),
  );
}
// Asks before saving a file that can hold private data; true to go on.
function askPrivate(text = __WEBUI_TEXT__("diagnostic.private_file")) {
  return R.askConfirm(text, __WEBUI_TEXT__("diagnostic.log_download"));
}
async function exportDebugData() {
  if (!(await askPrivate())) return;
  const btn = $("exportDebugDataButton");
  btn.disabled = true;
  R.message(__WEBUI_TEXT__("diagnostic.exporting"));
  try {
    const data = await R.api("/api/v1/debug/export", { timeoutMs: 3e4 });
    if (!data || typeof data.exportSchemaVersion !== "number")
      throw new Error(__WEBUI_TEXT__("diagnostic.invalid_export"));
    saveFile(
      new Blob([JSON.stringify(data, null, 2)], { type: "application/json" }),
      "debug-boot" +
        (typeof data.bootId === "number" ? data.bootId : R.bootId || 0) +
        "-" +
        new Date().toISOString().replace(/[:.]/g, "-").slice(0, 19) +
        ".json",
    );
    R.message(__WEBUI_TEXT__("diagnostic.ok"), "ok");
    R.noteReachOk();
  } catch (e) {
    R.message(R.formatCommandError(__WEBUI_TEXT__("diagnostic.export_failed"), e), "error");
    R.noteReachFail(e);
  } finally {
    btn.disabled = false;
  }
}
function copyText(text) {
  // execCommand copies from a user gesture in every browser, including the
  // plain-HTTP device UI where the async clipboard API is unavailable.
  const ta = document.createElement("textarea");
  ta.value = text;
  ta.style.cssText = "position:fixed;opacity:0";
  document.body.append(ta);
  ta.select();
  const ok = document.execCommand("copy");
  ta.remove();
  if (ok) R.message(__WEBUI_TEXT__("diagnostic.copied"), "ok");
}
// Cleared data lands with a later device frame: hide it until it changes.
const seen = {},
  stale = {};
function shown(name, value, empty) {
  return (seen[name] = JSON.stringify(value)) === stale[name] ? empty : value;
}
async function hideUntilChanged(name, run) {
  stale[name] = seen[name];
  R.refreshStatus();
  (await run()) || delete stale[name];
}
let heapMapBusy = false;
// Internal-heap block maps of the startup stages plus a fresh view, as CSV.
async function downloadHeapMap() {
  if (heapMapBusy) return;
  heapMapBusy = true;
  await downloadText(
    R.apiBinary("/api/v1/diagnostic/heap-map"),
    "heap-map.csv",
    __WEBUI_TEXT__("diagnostic.heap_map_download_failed"),
  );
  heapMapBusy = false;
}
let auditBusy = false,
  auditHuntOn = false,
  auditItems = [],
  auditPage = 0,
  auditRenderedKey = "";
const AUDIT_PAGE_SIZE = 5;
function auditTime(wallSec) {
  if (!wallSec) return "—";
  const d = new Date(wallSec * 1000),
    now = new Date(),
    sameDay = d.toDateString() === now.toDateString();
  return (sameDay ? "" : R.formatDate(d, DATE) + " ") + R.formatDate(d, CLOCK);
}
function applyAudit(a) {
  const body = $("auditBody");
  if (!body || !a) return;
  const items = shown("audit", a.items || [], []),
    huntUntil = a.verboseUntilUtcSec || 0,
    huntLeft = huntUntil ? huntUntil - Math.floor(Date.now() / 1000) : 0,
    huntOn = (auditHuntOn = huntLeft > 0);
  $("auditSummary").textContent =
    (a.state === "unsupported"
      ? __WEBUI_TEXT__("diagnostic.audit_ram_only")
      : R.sub(__WEBUI_TEXT__("diagnostic.audit_kept"), [a.retained || 0])) +
    (a.dropped || a.rateLimited
      ? " · " +
        R.sub(__WEBUI_TEXT__("diagnostic.audit_dropped"), [a.dropped || 0, a.rateLimited || 0])
      : "") +
    (huntOn
      ? " · " + R.sub(__WEBUI_TEXT__("diagnostic.audit_hunt_left"), [Math.ceil(huntLeft / 60)])
      : "");
  const verbose = $("auditVerboseButton"),
    clear = $("auditClearButton"),
    exportLog = $("auditExportButton");
  if (verbose)
    verbose.textContent = huntOn
      ? __WEBUI_TEXT__("diagnostic.audit_hunt_stop")
      : __WEBUI_TEXT__("diagnostic.audit_hunt_30m");
  if (verbose) verbose.disabled = auditBusy || !R.webUiOwner;
  for (const b of [clear, exportLog])
    if (b) b.disabled = auditBusy || !R.webUiOwner || !items.length;
  // Rebuilding identical rows on every status paint would destroy text
  // selection and any open detail row, so repaint only on real changes.
  const key = JSON.stringify(items);
  if (key === auditRenderedKey) return;
  auditRenderedKey = key;
  auditItems = items.slice().reverse();
  auditPage = Math.min(auditPage, Math.max(0, Math.ceil(auditItems.length / AUDIT_PAGE_SIZE) - 1));
  renderAuditPage();
}
function renderAuditPage() {
  const body = $("auditBody");
  if (!body) return;
  body.replaceChildren();
  const start = auditPage * AUDIT_PAGE_SIZE,
    page = auditItems.slice(start, start + AUDIT_PAGE_SIZE);
  for (const item of page) {
    const row = body.insertRow();
    // Milestones (info, and debug from a hunt) date and explain the faults
    // around them: muted, so warnings and errors stand out.
    row.className = ["info", "debug"].includes(item.level) ? "auditRow auditContext" : "auditRow";
    row.tabIndex = 0;
    row.title = __WEBUI_TEXT__("diagnostic.audit_view");
    const toggle = () => toggleAuditDetail(row, item);
    row.onclick = toggle;
    row.onkeydown = (e) => {
      if (e.key === "Enter" || e.key === " ") {
        e.preventDefault();
        toggle();
      }
    };
    // Loop-gap and boot records carry a long "; "-separated context: the row
    // keeps the headline and the unfolded detail shows all of it.
    const headline = (item.text || "—").split("; ")[0];
    row.append(
      ...[auditTime(item.wallSec), item.level, item.code, headline].map((text) =>
        Object.assign(document.createElement("td"), { textContent: text }),
      ),
    );
  }
  const pages = Math.max(1, Math.ceil(auditItems.length / AUDIT_PAGE_SIZE)),
    pager = $("auditPager");
  if (!pager) return;
  pager.classList.toggle("hidden", auditItems.length <= AUDIT_PAGE_SIZE);
  $("auditPrevButton").disabled = auditPage === 0;
  $("auditNextButton").disabled = auditPage >= pages - 1;
  $("auditPageLabel").textContent = R.sub(__WEBUI_TEXT__("diagnostic.audit_page"), [
    auditItems.length ? start + 1 : 0,
    start + page.length,
    auditItems.length,
  ]);
}
function toggleAuditDetail(row, item) {
  const open = row.nextElementSibling;
  if (open && open.classList.contains("auditDetailRow")) {
    open.remove();
    return;
  }
  const detail = document.createElement("tr");
  detail.className = "auditDetailRow";
  const cell = detail.insertCell();
  cell.colSpan = 4;
  const when = item.wallSec
    ? dateTime(item.wallSec * 1000)
    : __WEBUI_TEXT__("diagnostic.audit_no_clock");
  for (const text of [
    __WEBUI_TEXT__("diagnostic.audit_when") + ": " + when,
    __WEBUI_TEXT__("diagnostic.audit_level") + ": " + item.level + " · " + item.category,
    __WEBUI_TEXT__("diagnostic.audit_event") + ": " + item.code,
    __WEBUI_TEXT__("diagnostic.audit_detail") + ": " + (item.text || "—"),
  ]) {
    const line = document.createElement("div");
    line.textContent = text;
    cell.append(line);
  }
  row.after(detail);
}
const saveFile = (blob, name) => R.saveFile(blob, "openbrewbyweight-" + name);
// Shot storage: read when its section opens, never polled (the firmware
// walks every stored record for it), and refused while a shot runs.
let shotStorageBusy = false;
// Opened during a shot (or its drip), the section reads itself once it ends;
// the wait looks at Home's state only, no request.
function loadShotStorageAfterShot() {
  if (R.shotRunning()) setTimeout(loadShotStorageAfterShot, 1000);
  else loadShotStorage();
}
async function loadShotStorage() {
  if (shotStorageBusy || !$("shotStorage").open) return;
  shotStorageBusy = true;
  try {
    const s = await R.api("/api/v1/diagnostic/shot-storage", { timeoutMs: 15e3 });
    renderShotStorage(s);
    R.setEmptyState(
      "shotStorageState",
      s.ready ? null : __WEBUI_TEXT__("diagnostic.shot_storage_not_ready"),
    );
  } catch (e) {
    renderShotStorage(null);
    if (e.code === "SHOT_STORAGE_BUSY" && R.shotRunning()) loadShotStorageAfterShot();
    R.setEmptyState(
      "shotStorageState",
      e.code !== "SHOT_STORAGE_BUSY"
        ? R.formatCommandError(__WEBUI_TEXT__("diagnostic.shot_storage_failed"), e)
        : R.shotRunning()
          ? __WEBUI_TEXT__("diagnostic.shot_storage_after_shot")
          : __WEBUI_TEXT__("runtime.controller_busy"),
    );
  } finally {
    shotStorageBusy = false;
  }
}
// Without an answer (null) every figure goes back to "—".
function renderShotStorage(s) {
  if (!s) {
    for (const e of $("shotStorage").querySelectorAll(".metric > div")) e.textContent = "—";
    $("ssOrphansRow").hidden = true;
    return;
  }
  const size = (n) =>
      n >= 1048576
        ? R.withUnit(R.num(n / 1048576, 1), __WEBUI_TEXT__("diagnostic.mb"))
        : R.withUnit(R.num(n / 1024, 1), __WEBUI_TEXT__("diagnostic.kb")),
    none = __WEBUI_TEXT__("diagnostic.none"),
    t = (id, text, values) => ($(id).textContent = values ? R.sub(text, values) : text);
  t("ssSpace", __WEBUI_TEXT__("diagnostic.shot_storage_space_value"), [
    size(s.liveBytes),
    size(s.poolBytes),
  ]);
  t("ssShots", __WEBUI_TEXT__("diagnostic.shot_storage_shots_value"), [s.good, s.bad]);
  t(
    "ssSince",
    s.sinceLocalSec
      ? R.formatHumanTime(s.sinceLocalSec)
      : s.sinceShotId
        ? "#" + s.sinceShotId
        : none,
  );
  // The history keeps at most shotCapacity shots, however many would fit.
  const fit = s.meanRecordBytes && Math.floor(s.poolBytes / s.meanRecordBytes);
  t(
    "ssRoom",
    !fit
      ? "—"
      : R.plural(
          fit < s.shotCapacity
            ? __WEBUI_TEXT__("diagnostic.shot_storage_room_value")
            : __WEBUI_TEXT__("diagnostic.shot_storage_room_all"),
          Math.min(fit, s.shotCapacity),
          size(s.meanRecordBytes),
        ),
  );
  t("ssTraces", __WEBUI_TEXT__("diagnostic.shot_storage_traces_value"), [s.traces, s.truncated]);
  t("ssOther", __WEBUI_TEXT__("diagnostic.shot_storage_other_value"), [s.traceOnly, s.interrupted]);
  t("ssReclaimable", size(s.reclaimableBytes));
  t(
    "ssOverhead",
    s.droppedRecords
      ? R.plural(
          __WEBUI_TEXT__("diagnostic.shot_storage_overhead_value"),
          s.droppedRecords,
          size(s.unindexedBytes),
        )
      : size(s.unindexedBytes),
  );
  t("ssUnused", size(s.unusedBytes));
  t(
    "ssWaiting",
    s.pendingCurves || s.pendingTraces
      ? R.plural(__WEBUI_TEXT__("diagnostic.shot_storage_waiting_curves"), s.pendingCurves) +
          " · " +
          R.plural(__WEBUI_TEXT__("diagnostic.shot_storage_waiting_traces"), s.pendingTraces)
      : none,
  );
  t("ssNotSaved", s.tracesDropped ? String(s.tracesDropped) : none);
  t("ssError", s.lastError === "none" ? none : s.lastError);
  // Traces without a shot, newest first; the firmware lists at most 16.
  const more = s.traceOnly + s.interrupted - s.orphanTraces.length;
  $("ssOrphansRow").hidden = !s.orphanTraces.length;
  $("ssOrphans").replaceChildren(
    ...s.orphanTraces.map(({ boot, end }) => {
      const b = document.createElement("button");
      b.type = "button";
      b.className = "inlineAction";
      b.textContent = R.sub(
        end
          ? __WEBUI_TEXT__("diagnostic.shot_storage_orphan_refused")
          : __WEBUI_TEXT__("diagnostic.shot_storage_orphan_interrupted"),
        [boot],
      );
      b.onclick = () => downloadOrphanTrace(boot, end);
      return b;
    }),
    ...(more > 0 ? [R.plural(__WEBUI_TEXT__("diagnostic.shot_storage_orphans_more"), more)] : []),
  );
}
// A trace without a shot is reached by its boot and end time: 0 when a
// restart interrupted it, the shot's end when the history refused the shot.
function downloadOrphanTrace(boot, end) {
  R.fetchShotTrace({ id: 0, bootId: boot, endedAtMs: end }).then(
    (data) =>
      data
        ? saveFile(new Blob([data]), `shot-trace-boot-${boot}${end ? "-" + end : ""}.bin`)
        : R.message(__WEBUI_TEXT__("stats.trace_none")),
    (e) =>
      R.message(
        R.formatCommandError(__WEBUI_TEXT__("diagnostic.shot_storage_download_failed"), e),
        "error",
      ),
  );
}
async function downloadText(load, name, failMsg) {
  R.message(__WEBUI_TEXT__("diagnostic.downloading"));
  try {
    saveFile(new Blob([await load], { type: "text/plain" }), name);
    R.message(__WEBUI_TEXT__("diagnostic.ok"), "ok");
  } catch (e) {
    R.message(R.formatCommandError(failMsg, e), "error");
  }
}
async function exportAudit() {
  if (auditBusy || !auditItems.length || !(await askPrivate())) return;
  auditBusy = true;
  await downloadText(
    R.apiBinary("/api/v1/diagnostic/audit"),
    "audit.txt",
    __WEBUI_TEXT__("diagnostic.audit_export_failed"),
  );
  auditBusy = false;
}
async function toggleAuditHunt() {
  if (auditBusy) return;
  const huntOn = auditHuntOn;
  auditBusy = true;
  try {
    await R.api("/api/v1/diagnostic/audit/verbose", {
      method: "POST",
      body: JSON.stringify({ enabled: !huntOn }),
    });
    R.message(
      huntOn
        ? __WEBUI_TEXT__("diagnostic.audit_hunt_stopped")
        : __WEBUI_TEXT__("diagnostic.audit_hunt_started"),
      "ok",
    );
  } catch (e) {
    R.message(R.formatCommandError(__WEBUI_TEXT__("diagnostic.audit_hunt_failed"), e), "error");
  } finally {
    auditBusy = false;
    await R.refreshStatus();
  }
}
async function emptyAudit() {
  if (!confirm(__WEBUI_TEXT__("diagnostic.audit_empty_confirm"))) return;
  auditBusy = true;
  await hideUntilChanged("audit", () =>
    R.api("/api/v1/diagnostic/audit/empty", {
      method: "POST",
      body: JSON.stringify({ confirm: "EMPTY_AUDIT_LOG" }),
      timeoutMs: 12e4,
    }).then(
      () => (R.message(__WEBUI_TEXT__("diagnostic.audit_cleared"), "ok"), true),
      (e) =>
        R.message(
          R.formatCommandError(__WEBUI_TEXT__("diagnostic.audit_clear_failed"), e),
          "error",
        ),
    ),
  );
  auditBusy = false;
  await R.refreshStatus();
}
const LOG_LEVELS = ["serialLogLevel", "ringRetainLogLevel"];
let diagConfig = null,
  profileAutoOn = false;
// Both save like the Settings sections (R.noteEdit), and keep the pick until
// the diagnostic stream reports it; a failed or unreported save shows the
// device's value again.
const autosave = {
  logLevels: {
    payload: () => Object.fromEntries(LOG_LEVELS.map((id) => [id, $(id).value || "none"])),
    device: () => Object.fromEntries(LOG_LEVELS.map((id) => [id, diagConfig?.[id] || "none"])),
    show: (v) => LOG_LEVELS.forEach((id) => ($(id).value = v[id])),
    send: (patch) => R.command("/api/v1/config", R.withBaseRev(patch)),
  },
  profileAuto: {
    payload: () => ({ enabled: $("scaleProfileAuto").checked }),
    device: () => ({ enabled: profileAutoOn }),
    show: (v) => ($("scaleProfileAuto").checked = v.enabled),
    send: (patch) => R.command("/api/v1/diagnostic/scale-profile", { action: "auto", ...patch }),
  },
};
function followDevice(a) {
  if (R.uiState[a.key + "Dirty"]) return;
  a.show(a.device());
  a.last = a.payload();
}
for (const [key, a] of Object.entries(autosave))
  R.autosaveSection(key, a).save = async (patch) => {
    const missing = () => Object.keys(patch).some((k) => a.device()[k] !== patch[k]);
    if (await a.send(patch))
      for (let i = 0; i < 100 && missing(); i++) await new Promise((r) => setTimeout(r, 100));
    setTimeout(followDevice, 0, a);
    return true;
  };
// The serial log rides the owned socket (runtime.js registerStream): subscribe
// with the rendered tail's cursor; watermark-gated frames push new events
// without REST polling.
const LOG_EVENTS_CAPACITY = 500;
let logStreamWanted = false,
  logBootId = 0,
  lastLog = 0,
  logEntryHold = false;
function startLogStream() {
  if (R.webUiPollingActive()) {
    if (!logStreamWanted) {
      logStreamWanted = true;
      // Every visit opens on the newest page of the log again, dropping what an
      // earlier visit loaded (or the admin cleared): a live ring short of a
      // page is topped up with one stored page, and older pages follow only as
      // the reader scrolls up.
      logEntryHold = false;
      logJumpAt = logJumpBoot = logJumpDay = null;
      logHistoryControls();
      restartLogHistory(R.uiState.logEvents.length < LOG_HISTORY_PAGE);
      R.sendUiOperation({ op: "log", on: true, after: lastLog });
    }
    return true;
  }
  return false;
}
function stopLogStream() {
  R.closeMenuSheet();
  // The view is still on screen here: route teardown runs before it hides.
  // Hold the history paging until the next entry restarts the log, so the
  // hidden view's dropped scroll never reads as a reader at the top.
  if (logStreamWanted) {
    logEntryHold = true;
    R.sendUiOperation({ op: "log", on: false });
  }
  logStreamWanted = false;
}
function logStreamFrame(m) {
  if (
    m.v !== 1 ||
    !Number.isInteger(m.bootId) ||
    !Array.isArray(m.events) ||
    typeof m.hasMore !== "boolean" ||
    typeof m.cursorInvalid !== "boolean" ||
    ["historyOverwritten", "missedEvents", "serialDropped"].some((k) => !Number.isInteger(m[k]))
  )
    throw Error();
  for (const e of m.events)
    if (
      !e ||
      !Number.isInteger(e.sequence) ||
      !Number.isInteger(e.atMs) ||
      !Number.isInteger(e.wallSec) ||
      !Number.isInteger(e.localSec) ||
      typeof e.level !== "string" ||
      typeof e.category !== "string" ||
      typeof e.message !== "string"
    )
      throw Error();
  return m;
}
function applyLogFrame(m) {
  const b = +m.bootId;
  if ((logBootId && b && b !== logBootId) || m.cursorInvalid) {
    R.uiState.logEvents = [];
    lastLog = R.uiState.logMissed = 0;
  }
  logBootId = b;
  R.noteBootId(b);
  R.uiState.logMissed += m.missedEvents || 0;
  for (const e of m.events) {
    if (lastLog && ((e.sequence - lastLog) | 0) <= 0) continue;
    R.uiState.logEvents.push(e);
    lastLog = e.sequence;
  }
  if (R.uiState.logEvents.length > LOG_EVENTS_CAPACITY)
    R.uiState.logEvents.splice(0, R.uiState.logEvents.length - LOG_EVENTS_CAPACITY);
  updateLogHealth(m);
  R.paint(renderLog);
  R.updateFirmwareFooter();
  if (R.activeView === "diagnostic") R.noteReachOk();
}
// The companion's store keeps wall-clock seconds in UTC only: shift each
// stored event by the controller zone's offset at that instant, the same
// per-event shift the live stream's localSec arrives with. A missing zone or
// one the browser rejects falls back to the last clock sync's applied offset.
let logZoneFormatter = null,
  logZoneFormatterId = "";
function logZoneOffsetMinutes(zone, unixSec) {
  if (!zone) return R.statusTimezoneOffsetMinutes;
  try {
    if (logZoneFormatterId !== zone) {
      logZoneFormatter = new Intl.DateTimeFormat("en-US", {
        timeZone: zone,
        hour12: false,
        year: "numeric",
        month: "2-digit",
        day: "2-digit",
        hour: "2-digit",
        minute: "2-digit",
        second: "2-digit",
      });
      logZoneFormatterId = zone;
    }
    const p = {};
    for (const part of logZoneFormatter.formatToParts(new Date(unixSec * 1000)))
      p[part.type] = +part.value;
    return Math.round(
      (Date.UTC(p.year, p.month - 1, p.day, p.hour % 24, p.minute, p.second) - unixSec * 1000) /
        60000,
    );
  } catch {
    return R.statusTimezoneOffsetMinutes;
  }
}
// A stored wall-clock second in the controller's local time, as the log shows it.
function logWallText(w) {
  return R.formatWallTimeLocal(w + logZoneOffsetMinutes(diagConfig?.timezoneId, w) * 60);
}
// Each shown line is its text (what Copy takes, and what tells lines apart)
// and its markup, with the severity as a tag; an event keeps its pair.
// The subsystems as the log's lines name them, and what each covers.
const logKindOptions = () =>
  [
    ["machine", __WEBUI_TEXT__("diagnostic.log_about_machine")],
    ["machine_link", __WEBUI_TEXT__("diagnostic.log_about_machine_link")],
    ["shot", __WEBUI_TEXT__("diagnostic.log_about_shot")],
    ["activator", __WEBUI_TEXT__("diagnostic.log_about_activator")],
    ["relay", __WEBUI_TEXT__("diagnostic.log_about_relay")],
    ["scale", __WEBUI_TEXT__("diagnostic.log_about_scale")],
    ["ble", __WEBUI_TEXT__("diagnostic.log_about_ble")],
    ["network", __WEBUI_TEXT__("diagnostic.log_about_network")],
    ["companion", __WEBUI_TEXT__("diagnostic.log_about_companion")],
    ["integration", __WEBUI_TEXT__("diagnostic.log_about_integration")],
    ["web", __WEBUI_TEXT__("diagnostic.log_about_web")],
    ["config", __WEBUI_TEXT__("diagnostic.log_about_config")],
    ["security", __WEBUI_TEXT__("diagnostic.log_about_security")],
    ["update", __WEBUI_TEXT__("diagnostic.log_about_update")],
    ["boot", __WEBUI_TEXT__("diagnostic.log_about_boot")],
    ["system", __WEBUI_TEXT__("diagnostic.log_about_system")],
  ].map(([kind, hint]) => [kind, kind, null, hint]);
let logShown = [],
  logKinds = [], // The subsystems shown; none picked shows them all.
  logFind = "",
  logUptime = false;
const logKeeps = (category, message) =>
  (!logKinds.length || logKinds.includes(category)) &&
  (!logFind || (category + " " + message).toLowerCase().includes(logFind));
const logTime = (wall, ms) => (wall && !logUptime ? wall : "+" + (ms / 1000).toFixed(3) + "s");
const logLineOf = (at, level, rest) => [
  at + " " + level + " " + rest,
  `<div>${at} <b class="lv${level[0].toLowerCase()}">${R.escHtml(level)}</b> ${R.escHtml(rest)}</div>`,
];
function logAtEnd(el) {
  return el.scrollTop + el.clientHeight >= el.scrollHeight - 8;
}
function renderLog() {
  const m = +$("logLevelFilter").value,
    r = { critical: 0, error: 1, warning: 2, info: 3, debug: 4 },
    hr = { c: 0, e: 1, w: 2, i: 3, d: 4 },
    hn = { c: "CRITICAL", e: "ERROR", w: "WARNING", i: "INFO", d: "DEBUG" },
    t = [],
    h = [],
    add = ([text, html]) => (t.push(text), h.push(html)),
    marker = (text, cls) => (
      markers++,
      add(["· " + text + " ·", `<div class="${cls}">${R.escHtml(text)}</div>`])
    );
  // A new day on the controller's clock starts with a divider; lines on
  // uptime only carry no date.
  let markers = 0,
    day = "";
  const line = (pair) => {
    const d = pair[0][0] === "+" ? day : pair[0].slice(0, 10);
    if (day && d !== day) marker(R.sub(__WEBUI_TEXT__("diagnostic.log_day_marker"), [d]), "logMk");
    day = d;
    add(pair);
  };
  // The companion's stored pages, if any, sit above the live ring; an event
  // both hold renders once (same boot, same sequence). A jump hides the ring,
  // so there the history shows them all.
  const live = new Set(R.uiState.logEvents.map((e) => e.sequence));
  for (const e of logHistory) {
    if (e.g) {
      marker(
        e.g === "boot"
          ? R.sub(__WEBUI_TEXT__("diagnostic.log_boot_marker"), [e.boot])
          : e.g === "gap"
            ? R.plural(__WEBUI_TEXT__("diagnostic.log_gap_marker"), e.count)
            : __WEBUI_TEXT__("diagnostic.log_reset_marker"),
        e.g === "boot" ? "logMk logBoot" : "logMk",
      );
      continue;
    }
    if (!logKeeps(e.c, e.m)) continue;
    if ((hr[e.l] ?? 3) > m) continue;
    if (!logPast() && e.b === logBootId && live.has(e.s)) continue;
    line(
      (e.v ??= logLineOf(
        logTime(e.w && logWallText(e.w), e.ms),
        hn[e.l] || "INFO",
        "[" + e.c + "] " + e.m,
      )),
    );
  }
  // This boot's marks sit after the newest event when each was made; its
  // first event follows a restart marker unless the history already has one.
  const marks = logMarks.filter((k) => k.boot === logBootId);
  if (
    !logPast() &&
    R.uiState.logEvents[0]?.sequence === 1 &&
    !logHistory.some((e) => e.g === "boot" && e.boot === logBootId)
  )
    marker(R.sub(__WEBUI_TEXT__("diagnostic.log_boot_marker"), [logBootId]), "logMk logBoot");
  for (const e of logPast() ? [] : R.uiState.logEvents) {
    while (marks.length && ((e.sequence - marks[0].after) | 0) > 0)
      marker(marks.shift().text, "logMark");
    if (!logKeeps(e.category, e.message)) continue;
    if ((r[e.level] ?? 3) > m) continue;
    line(
      (e.v ??= logLineOf(
        logTime(e.wallSec && R.formatWallTimeLocal(e.localSec), e.atMs),
        e.level.toUpperCase(),
        "[" + e.category + "] " + e.message,
      )),
    );
  }
  if (!logPast()) for (const k of marks) marker(k.text, "logMark");
  // New lines append (and the oldest drop) in place, and an older page
  // prepends, so a selection or a scrolled-back view survives; only a reader
  // already at the end follows new lines.
  const el = $("log"),
    lines = $("logLines"),
    old = logShown,
    top = el.scrollTop,
    sh = el.scrollHeight,
    stick = logAtEnd(el),
    anchor = logAnchor,
    same = (i, j, n) => old.slice(i, i + n).every((x, k) => x === t[j + k]),
    cut = old.indexOf(t[0]);
  let pre;
  logAnchor = null;
  logShown = t;
  if (cut >= 0 && old.length - cut <= t.length && same(cut, 0, old.length - cut)) {
    for (let i = 0; i < cut; i++) lines.firstChild.remove();
    if (cut && !stick) el.scrollTop = top - sh + el.scrollHeight;
    lines.insertAdjacentHTML("beforeend", h.slice(old.length - cut).join(""));
  } else if (
    (pre = t.indexOf(old[0])) >= 0 &&
    pre + old.length <= t.length &&
    same(0, pre, old.length)
  ) {
    lines.insertAdjacentHTML("afterbegin", h.slice(0, pre).join(""));
    lines.insertAdjacentHTML("beforeend", h.slice(pre + old.length).join(""));
  } else lines.innerHTML = h.join("");
  if (anchor?.h) el.scrollTop = anchor.top + el.scrollHeight - anchor.h;
  else if (anchor?.mark) {
    // Measured from the top, where no Boot row is pinned out of its place. A
    // day's row stops below the Boot row pinned over it. Without the row, the
    // top holds the oldest line loaded; a day with no events, the newest before.
    const row = [...lines.querySelectorAll(".logMk")].find((x) => x.textContent === anchor.mark),
      pin = row?.matches(".logBoot") ? 0 : (lines.querySelector(".logBoot")?.offsetHeight ?? 0);
    el.scrollTop = 0;
    if (row) el.scrollTop = row.getBoundingClientRect().top - el.getBoundingClientRect().top - pin;
    else if (!logHistoryDone && !logHistoryFull()) el.scrollTop = el.scrollHeight;
  } else if (stick || anchor) el.scrollTop = el.scrollHeight;
  $("logCount").textContent = R.plural(__WEBUI_TEXT__("diagnostic.log_lines"), t.length - markers);
  R.refreshMenuSheet();
  logScrolled();
}
function updateLogHealth(d) {
  const a = [],
    e = $("logDropped");
  if (d.historyOverwritten)
    a.push(R.sub(__WEBUI_TEXT__("runtime.history_rotated"), [d.historyOverwritten]));
  if (R.uiState.logMissed)
    a.push(R.sub(__WEBUI_TEXT__("runtime.missed_while_disconnected"), [R.uiState.logMissed]));
  if (d.serialDropped) a.push(R.sub(__WEBUI_TEXT__("runtime.serial_dropped"), [d.serialDropped]));
  if (!e) return;
  e.hidden = !a.length;
  e.textContent = a.join(" · ");
}
const logStream = {
  // Log frames carry their own cursor: a pending resync must not drop them.
  cursor: true,
  subscribe: () => (logStreamWanted ? { op: "log", on: true, after: lastLog } : null),
  frame(data) {
    if (logStreamWanted) applyLogFrame(logStreamFrame(data));
  },
  // A rebooted device restarts the log from its first event.
  reboot(boot) {
    if (!logStreamWanted || !logBootId || logBootId === boot) return;
    logBootId = boot;
    R.uiState.logEvents = [];
    lastLog = R.uiState.logMissed = 0;
    R.sendUiOperation({ op: "log", on: true, after: 0 });
  },
};
// The companion's stored history (D16): only a page that came through it can
// read the same-origin store, and the store answers even while the controller
// is off. Pages arrive newest first whenever the reader nears the top of the
// log and prepend with the view held in place, deduplicated against the live
// ring, with boot, gap and cleared-log markers between them. The companion
// applies the level and subsystem filters, so every page adds matching lines.
// A jump starts the history at a moment (`logJumpAt`, wall seconds), a day's
// end (`logJumpDay` too) or a stored boot's end (`logJumpBoot`, from the
// companion's boot index), and hides the live ring until Back to live.
const LOG_HISTORY_PAGE = 500,
  LOG_HISTORY_CAP = 40000;
let logHistory = [],
  logHistoryNext = null,
  logHistoryDone = false,
  logHistoryBusy = false,
  logHistoryRetryAt = 0,
  logHistoryRun = 0,
  logJumpAt = null,
  logJumpBoot = null,
  logJumpDay = null,
  logBoots = null,
  logAnchor = null;
const logPast = () => logJumpAt != null || logJumpBoot != null;
function logHistoryAvailable() {
  return !!R.uiState.companionHere?.paired;
}
const logHistoryFull = () => logHistory.length >= LOG_HISTORY_CAP;
// A datetime-local value read on the controller's clock, as the log shows it.
function logWallSec(value) {
  const at = Date.parse(value + "Z") / 1000;
  if (!Number.isFinite(at)) return null;
  const zone = diagConfig?.timezoneId;
  return Math.round(at - logZoneOffsetMinutes(zone, at - logZoneOffsetMinutes(zone, at) * 60) * 60);
}
function logHistoryQuery() {
  const q = new URLSearchParams({
    limit: LOG_HISTORY_PAGE,
    level: "cewid".slice(0, +$("logLevelFilter").value + 1),
  });
  // The companion filters by one subsystem; several, or a search, are picked here.
  if (logKinds.length === 1) q.set("category", logKinds[0]);
  if (logHistoryNext) {
    q.set("boot", logHistoryNext.boot);
    q.set("before", logHistoryNext.before);
  } else if (logJumpBoot) {
    q.set("boot", logJumpBoot.end.boot);
    q.set("before", logJumpBoot.end.before);
  } else if (logJumpAt != null) q.set("at", logJumpAt);
  return "/__companion/log?" + q;
}
async function loadLogOlder() {
  // The hold covers the walk from a hidden view to the next entry: the hidden
  // view's dropped scroll must not page history in on the way.
  if (
    logEntryHold ||
    logHistoryBusy ||
    logHistoryDone ||
    logHistoryFull() ||
    !logHistoryAvailable()
  )
    return;
  logHistoryBusy = true;
  // The newest stored events are usually still in the live ring, which shows
  // them already: paging goes on until a page brings a line the view lacks.
  // A boot or day step opens on its first line: pages go on until its row comes
  // (a day's needs a line from before it). A restart abandons the run, whose
  // answer belongs to the old view.
  const run = logHistoryRun,
    live = new Set(R.uiState.logEvents.map((e) => e.sequence)),
    shown = (e) =>
      e.g || (logKeeps(e.c, e.m) && (logPast() || !(e.b === logBootId && live.has(e.s)))),
    jumped = logPast() && !logHistory.length,
    boot = jumped && logJumpBoot?.boot,
    day = jumped && logJumpDay,
    dayStart = day && logWallSec(day + "T00:00"),
    reached = boot
      ? (e) => e.g === "boot" && e.boot === boot
      : day
        ? (e) => e.w && e.w < dayStart
        : shown,
    mark = boot
      ? R.sub(__WEBUI_TEXT__("diagnostic.log_boot_marker"), [boot])
      : day && R.sub(__WEBUI_TEXT__("diagnostic.log_day_marker"), [day]);
  try {
    for (
      let pages = 0, added = false;
      !added && !logHistoryDone && !logHistoryFull() && (mark || pages < 8);
      pages++
    ) {
      const page = await (await R.companionLog(logHistoryQuery())).json();
      if (run !== logHistoryRun) return;
      if (!page || !Array.isArray(page.entries)) throw Error();
      // The page is newest first: flip it onto the front of the history.
      logHistory = page.entries.slice().reverse().concat(logHistory);
      logHistoryNext = page.next;
      logHistoryDone = !page.next;
      added = page.entries.some(reached);
    }
    const el = $("log");
    logAnchor = mark ? { mark } : jumped ? "end" : { h: el.scrollHeight, top: el.scrollTop };
    R.paint(renderLog);
  } catch {
    // A page that did not come is asked again a little later.
    if (run === logHistoryRun) logHistoryRetryAt = performance.now() + 10e3;
  } finally {
    if (run === logHistoryRun) {
      logHistoryBusy = false;
      logHistoryControls();
    }
  }
}
// Away from the end, the reader gets a way back; near the top of the log, the
// next older page loads by itself.
function logScrolled() {
  $("logEndButton").hidden = logAtEnd($("log"));
  if (logHistoryAvailable() && $("log").scrollTop < 160 && performance.now() >= logHistoryRetryAt)
    void loadLogOlder();
}
// A jump, Back to live or a filter change starts the history over, its first
// page included. A view entry skips that page when the live ring fills one.
function restartLogHistory(page = true) {
  logHistoryRun++;
  logHistoryBusy = false;
  logHistory = [];
  logHistoryNext = null;
  logHistoryDone = false;
  logHistoryRetryAt = 0;
  logAnchor = "end";
  R.paint(renderLog);
  if (page) void loadLogOlder();
  void loadLogBoots();
}
function jumpLog(at, boot = null, day = null) {
  logJumpAt = at;
  logJumpBoot = boot;
  logJumpDay = day;
  logHistoryControls();
  restartLogHistory();
}
// The companion's boot index, oldest first, lets the view step boot by boot;
// it is read when the view first shows the history and again on each jump.
async function loadLogBoots() {
  if (!logHistoryAvailable()) return;
  logBoots ??= [];
  try {
    const { boots } = await (await R.companionLog("/__companion/log/boots")).json();
    if (Array.isArray(boots)) logBoots = boots;
  } catch {
    // The steps keep the index they had; the next jump asks again.
  }
  logHistoryControls();
}
// The boot the view stands in (live: this boot), as an index into logBoots.
function logBootIndex() {
  const b = logBoots || [];
  if (logJumpBoot) return b.findIndex((x) => x.end.boot === logJumpBoot.end.boot);
  if (logJumpAt == null) return b.findLastIndex((x) => x.boot === logBootId);
  return b.findLastIndex((x) => x.from != null && x.from <= logJumpAt);
}
// A step opens on its first line the day before or after the view's day, on
// the controller's clock, or that boot. Past the newest, the view goes back to
// live.
function logStepTarget(kind, dir) {
  const now = Date.now() / 1e3;
  if (kind === "day") {
    const m = logJumpBoot ? (logJumpBoot.to ?? now) : (logJumpAt ?? now),
      day = (w) => logLocalIso(w).slice(0, 10),
      end = (w) => logWallSec(day(w) + "T23:59:59"),
      t = dir < 0 ? logWallSec(day(m) + "T00:00") - 1 : m < end(m) ? end(m) : end(m + 1);
    return t >= now ? null : t > (logBoots?.[0]?.from ?? 0) ? { at: t, day: day(t) } : undefined;
  }
  // A moment inside a boot steps forward to that boot's end first; a live
  // boot the index does not hold yet comes after its newest.
  const b = logBoots || [];
  let i = logBootIndex();
  if (i < 0 && !logPast()) i = b.length;
  if (!(dir > 0 && logJumpAt != null && !logJumpBoot && b[i]?.to > logJumpAt)) i += dir;
  if (!logBoots || i < 0) return undefined;
  const x = b[i];
  if (!x) return dir > 0 ? null : undefined;
  return i === b.length - 1 && x.boot === logBootId ? null : { at: x.to, boot: x };
}
function stepLog(kind, dir) {
  const t = logStepTarget(kind, dir);
  if (t !== undefined) jumpLog(t?.at ?? null, t?.boot ?? null, t?.day ?? null);
}
// The strip says what the log shows, live or up to a jumped-to moment, and
// what that means: paging, the cap, or where the older history lives.
function logHistoryControls() {
  const here = logHistoryAvailable(),
    past = logPast(),
    empty = past && logHistoryDone && !logHistory.some((e) => !e.g),
    c = companionDiagnosticStatus,
    note = empty
      ? __WEBUI_TEXT__("diagnostic.log_jump_none")
      : logHistoryFull()
        ? __WEBUI_TEXT__("diagnostic.log_cap")
        : past
          ? __WEBUI_TEXT__("diagnostic.log_paused")
          : here
            ? __WEBUI_TEXT__("diagnostic.log_scroll_up")
            : c?.paired && c.log !== false
              ? __WEBUI_TEXT__("diagnostic.log_in_companion")
              : "";
  $("logStrip").className = "logStrip" + (empty ? " warn" : past ? " past" : "");
  $("logStripTitle").textContent = logJumpBoot
    ? R.sub(__WEBUI_TEXT__("diagnostic.log_boot_view"), [logJumpBoot.boot])
    : logJumpDay && !empty
      ? R.sub(__WEBUI_TEXT__("diagnostic.log_day_view"), [logJumpDay])
      : past
        ? R.sub(
            empty
              ? __WEBUI_TEXT__("diagnostic.log_nothing_at")
              : __WEBUI_TEXT__("diagnostic.log_up_to"),
            [logWallText(logJumpAt)],
          )
        : __WEBUI_TEXT__("diagnostic.log_live");
  $("logStripNote").textContent = note;
  $("logStripNote").hidden = !note;
  $("logNav").hidden = !here;
  if (here && !logBoots) void loadLogBoots();
  for (const b of $("logNav").querySelectorAll("button[value]")) {
    const [kind, dir] = b.value.split(":");
    b.disabled = logStepTarget(kind, +dir) === undefined || (+dir > 0 && !past);
  }
  $("logLiveButton").hidden = !past;
  $("logExportButton").hidden = !here;
  $("logMarkButton").hidden = past;
}
// A chip shows its filter's choice; away from the default (its × button's
// value) it is highlighted and its × brings the default back.
function renderLogChips() {
  const show = (chip, text, cls, on) => {
    chip.querySelector(".v").textContent = text;
    chip.className = "logChip" + cls + (on ? " on" : "");
  };
  const s = $("logLevelFilter"),
    chip = s.parentElement,
    o = s.selectedOptions[0],
    b = $("logFilterButton"),
    text = logKinds.join(" · ") || __WEBUI_TEXT__("diagnostic.all");
  show(
    chip,
    o?.dataset.label || o?.text || "",
    " lv" + "cewid"[s.value],
    s.value !== chip.lastElementChild.value,
  );
  show(b.parentElement, text, "", logKinds.length);
  b.setAttribute("aria-label", __WEBUI_TEXT__("diagnostic.subsystem") + ": " + text);
}
// Marks are this screen's own dividers in the live log, each after the
// newest event when it was made, kept with the boot it was made in.
let logMarks = [];
function markLog() {
  const now = Math.floor(Date.now() / 1e3);
  logMarks.push({
    after: lastLog,
    boot: logBootId,
    text: R.sub(__WEBUI_TEXT__("diagnostic.log_mark_line"), [logWallText(now)]),
  });
  logAnchor = "end";
  R.paint(renderLog);
}
// The dialogs' date and time fields read the controller's clock; an empty
// time stands for `fill`.
function logLocalIso(w) {
  return new Date((w + logZoneOffsetMinutes(diagConfig?.timezoneId, w) * 60) * 1e3).toISOString();
}
function logFieldsSec(date, time, fill) {
  return $(date).value ? logWallSec($(date).value + "T" + ($(time).value || fill)) : null;
}
function openLogDialog(d) {
  const zone = diagConfig?.timezoneId || R.formatTzLabel(R.statusTimezoneOffsetMinutes);
  for (const z of d.querySelectorAll(".logZone"))
    z.textContent = R.sub(__WEBUI_TEXT__("diagnostic.log_zone"), [zone]);
  d.returnValue = "";
  checkLogDialog(d);
  R.openModal(d);
}
// The dialogs check as they are filled in: a jump cannot be in the future,
// and a custom export range cannot end before it starts.
function checkLogDialog(d) {
  for (const k of d.querySelectorAll(".clearKey")) k.hidden = !k.previousElementSibling.value;
  if (d.id === "logJumpDialog") {
    const at = logFieldsSec("logJumpDate", "logJumpTime", "23:59:59"),
      future = at > Date.now() / 1e3;
    $("logJumpError").hidden = !future;
    $("logJumpGo").disabled = at == null || future;
    return at;
  }
  const custom = d.querySelector(":checked").value === "custom",
    [a, b] = logExportRange();
  $("logCustom").hidden = !custom;
  $("logRangeError").hidden = !(custom && a != null && b != null && b <= a);
  $("logExportGo").disabled = !$("logRangeError").hidden;
}
function openLogJump() {
  const iso = logLocalIso(logJumpAt ?? Date.now() / 1e3);
  $("logJumpDate").value = iso.slice(0, 10);
  $("logJumpTime").value = iso.slice(11, 16);
  openLogDialog($("logJumpDialog"));
}
// Export defaults to what the view shows: from its oldest line on the clock
// to the jumped-to moment, or now.
let logViewRange = [null, null];
function logRangeText([a, b]) {
  return R.sub(__WEBUI_TEXT__("diagnostic.log_range"), [
    a == null ? __WEBUI_TEXT__("diagnostic.log_range_start") : logWallText(Math.floor(a)),
    b == null ? __WEBUI_TEXT__("diagnostic.log_range_now") : logWallText(b),
  ]);
}
function openLogExport() {
  const oldest =
    logHistory.find((e) => e.w)?.w ??
    (logPast() ? null : R.uiState.logEvents.find((e) => e.wallSec)?.wallSec);
  logViewRange = [oldest ?? null, logJumpBoot ? logJumpBoot.to : logJumpAt];
  $("logRangeView").textContent = logRangeText(logViewRange);
  $("logRangeDay").textContent = logRangeText([Date.now() / 1e3 - 86400, null]);
  $("logExportDialog").querySelector('[value="view"]').checked = true;
  openLogDialog($("logExportDialog"));
}
function logExportRange() {
  const v = $("logExportDialog").querySelector(":checked").value;
  return v === "view"
    ? logViewRange
    : v === "day"
      ? [Date.now() / 1e3 - 86400, null]
      : v === "all"
        ? [null, null]
        : [
            logFieldsSec("logFromDate", "logFromTime", "00:00"),
            logFieldsSec("logToDate", "logToTime", "23:59:59"),
          ];
}
function exportLogHistory([from, to]) {
  const q = new URLSearchParams();
  if (from != null) q.set("from", Math.floor(from));
  if (to != null) q.set("to", Math.ceil(to));
  const range = q.toString();
  downloadText(
    R.companionLog("/__companion/log/export" + (range ? "?" + range : "")).then((reply) =>
      reply.text(),
    ),
    "log-history.json",
    __WEBUI_TEXT__("diagnostic.log_export_failed"),
  );
}
export function applyStatus(s) {
  applyDiagnosticStatus(s);
  diagConfig = s?.config;
  profileAutoOn = !!s?.scaleProfile?.autoStart;
  Object.values(autosave).forEach(followDevice);
  if (!s) return;
  // The account email and machine name ride the Home stream beside the
  // header's cloud indicator; diagnosticStatus() merges every model, so each
  // renderer reads one composed status.
  if (__LA_MARZOCCO__ && s.laMarzocco) {
    renderLaMarzoccoCloudDiagnostic(s.laMarzocco, s.companion?.route === "companion");
    renderLaMarzoccoBluetooth(s.laMarzocco.route, s.laMarzocco.bluetooth);
    renderBleTest(s);
  }
  if (s.companion) renderCompanionDiagnostic(s.companion);
  const sc = s.scale || {};
  applyScaleCommands(sc);
  applyScaleActions(sc);
  applyDiagnosticGuards(s);
  applyTaskProfiler(s.tasks);
  const p = s.scaleProfile;
  applyScaleProfile(shown("scaleProfile", p, p && { ...p, persistence: "invalidating" }));
  applyLoopTiming(s);
  applyAudit(s.audit);
  updateCrashRow({ ...s, crashCount: shown("crashes", s.crashCount, 0) });
  const b = $("hResetHistory");
  if (b)
    fillRows(
      b,
      shown("resetHistory", s.resetHistory || [], []).map((e) => [
        e.reason,
        formatUptime(e.uptimeMs),
      ]),
    );
  // A resume whose first snapshot failed never reached the route's log
  // subscription: the recovered stream restarts it (a no-op once wanted).
  startLogStream();
}
// The route starts the log with the view and stops it on every navigation.
export const start = startLogStream,
  stop = stopLogStream;
export function init() {
  if (ready) return;
  ready = true;
  R.registerViewStatus("diagnostic", applyStatus);
  R.registerViewStatus("diagnosticLive", applyDiagnosticLive);
  R.registerStream("log", logStream);
  setInterval(() => {
    if (!document.hidden && R.activeView === "diagnostic") renderDiagClock();
  }, 1000);
  $("diagnosticControls")?.classList.remove("hidden");
  R.initGroupRows($("diagnosticsPanel"), "dg-");
  renderScreen();
  navigator.serviceWorker?.addEventListener("controllerchange", renderScreen);
  R.companionHere(true).then(renderScreen);
  initPushGroup();
  for (const section of $("diagnosticsPanel").querySelectorAll(".cfgGroup")) {
    const title = section.firstElementChild;
    // Press-and-hold copy: cancel on release, pointer exit, or a browser
    // gesture takeover (touch scroll), so nothing copies accidentally; a
    // completed hold does not also toggle the row.
    let hold = 0,
      copied = false;
    const cancel = () => clearTimeout(hold);
    title.onpointerdown = (e) => {
      cancel();
      copied = false;
      if (e.button === 0)
        hold = setTimeout(() => {
          copied = true;
          // Read an open clone: a closed section only exposes its name, and
          // opening the real row would animate it and fire its toggle.
          const clone = section.cloneNode(true);
          for (const d of [clone, ...clone.querySelectorAll("details")]) d.open = true;
          clone.style.cssText = "position:fixed;opacity:0;pointer-events:none";
          section.after(clone);
          copyText(clone.innerText.trim());
          clone.remove();
        }, 600);
    };
    title.onpointerup = title.onpointerleave = title.onpointercancel = cancel;
    title.onclick = (e) => void (copied && e.preventDefault());
  }
  for (const id of LOG_LEVELS) $(id).onchange = () => R.noteEdit(autosave.logLevels, 300);
  const refilter = ($("logLevelFilter").onchange = () => {
    renderLogChips();
    logHistoryAvailable() ? restartLogHistory() : renderLog();
  });
  $("logLevelFilter").nextElementSibling.onclick = (e) => {
    $("logLevelFilter").value = e.currentTarget.value;
    refilter();
  };
  $("logFilterClear").onclick = R.createFilterMenu(
    "logFilterButton",
    __WEBUI_TEXT__("diagnostic.subsystem"),
    () => [{ key: "kind", options: logKindOptions() }],
    (sel) => {
      logKinds = sel.kind || [];
      refilter();
    },
    () => $("logCount").textContent,
  );
  $("logFind").oninput = (e) => {
    logFind = e.currentTarget.value.trim().toLowerCase();
    logAnchor = "end";
    R.paint(renderLog);
  };
  $("logUptimeButton").onclick = (e) => {
    logUptime = !logUptime;
    e.currentTarget.setAttribute("aria-pressed", logUptime);
    for (const x of logHistory.concat(R.uiState.logEvents)) delete x.v;
    renderLog();
  };
  renderLogChips();
  $("log").onscroll = logScrolled;
  $("logEndButton").onclick = () => {
    const el = $("log");
    el.scrollTop = el.scrollHeight;
    el.focus({ preventScroll: true });
  };
  $("logWrapButton").onclick = (e) => {
    e.currentTarget.setAttribute("aria-pressed", $("log").classList.toggle("wrap"));
    logScrolled();
  };
  $("logJumpButton").onclick = openLogJump;
  $("logNav").onclick = (e) => {
    const [kind, dir] = e.target.closest("button[value]")?.value.split(":") || [];
    if (kind) stepLog(kind, +dir);
  };
  $("logLiveButton").onclick = () => jumpLog(null);
  $("copyLogButton").onclick = () => copyText(logShown.join("\n"));
  $("logExportButton").onclick = openLogExport;
  $("logMarkButton").onclick = markLog;
  for (const d of [$("logJumpDialog"), $("logExportDialog")]) {
    d.oninput = d.onchange = () => checkLogDialog(d);
    d.onclick = (e) => {
      const k = e.target.closest(".clearKey");
      if (!k) return;
      k.previousElementSibling.value = "";
      k.previousElementSibling.focus();
      checkLogDialog(d);
    };
  }
  $("logJumpDialog").querySelector(".logQuick").onclick = (e) => {
    const v = e.target.closest("button")?.value,
      now = Math.floor(Date.now() / 1e3),
      day = (n) => logLocalIso(now - n * 86400).slice(0, 10),
      open = (d) => jumpLog(Math.min(logWallSec(d + "T23:59:59"), now), null, d);
    if (!v) return;
    $("logJumpDialog").close();
    if (v === "today") open(day(0));
    else if (v === "yesterday") open(day(1));
    else jumpLog(now - v);
  };
  $("logJumpDialog").onclose = () =>
    $("logJumpDialog").returnValue === "go" && jumpLog(checkLogDialog($("logJumpDialog")));
  $("logExportDialog").onclose = () =>
    $("logExportDialog").returnValue === "dl" && exportLogHistory(logExportRange());
  $("crashTestDialog").onclose = () =>
    $("crashTestDialog").returnValue === "crash" &&
    runCrashTest($("crashTestDialog").querySelector(":checked").value);
  $("auditVerboseButton").onclick = () => toggleAuditHunt();
  $("auditClearButton").onclick = () => emptyAudit();
  $("auditExportButton").onclick = () => exportAudit();
  for (const [id, step] of [
    ["auditPrevButton", -1],
    ["auditNextButton", 1],
  ])
    $(id).onclick = () => {
      const pages = Math.max(1, Math.ceil(auditItems.length / AUDIT_PAGE_SIZE));
      auditPage = Math.min(pages - 1, Math.max(0, auditPage + step));
      renderAuditPage();
    };
  $("exportDebugDataButton").onclick = () => exportDebugData();
  if ($("laMarzoccoRefreshLink")) {
    $("laMarzoccoRefreshLink").onclick = (e) => {
      e.preventDefault();
      R.laMarzoccoAction("refresh");
    };
    for (const b of $("bleTestButtons").children)
      b.onclick = () =>
        R.command(
          "/api/v1/machine/la-marzocco/ble-test",
          { action: b.dataset.bleTest },
          false,
          "",
          __WEBUI_TEXT__("diagnostic.ble_test_failed"),
        );
  }
  const dScaleNameRename = $("dScaleNameRename");
  if (dScaleNameRename)
    dScaleNameRename.onclick = (e) => {
      e.preventDefault();
      if (dScaleNameRename.getAttribute("aria-disabled") === "true") return;
      R.renameScale();
    };
  $("clearResetHistoryButton").onclick = () =>
    confirm(__WEBUI_TEXT__("diagnostic.clear_resets")) &&
    hideUntilChanged("resetHistory", () =>
      R.command("/api/v1/diagnostic/reset-history", { confirm: "CLEAR_RESET_HISTORY" }),
    );
  for (const [id, path, field] of [
    ["taskProfiler", "profiler", "enabled"],
    ["scaleProfile", "scale-profile", "action"],
  ])
    for (const [suffix, on] of [
      ["Start", true],
      ["Stop", false],
    ])
      $(id + suffix + "Button").onclick = () =>
        R.command("/api/v1/diagnostic/" + path, {
          [field]: field === "enabled" ? on : on ? "start" : "stop",
        });
  $("scaleProfileDeleteButton").onclick = () =>
    confirm(__WEBUI_TEXT__("diagnostic.delete_profile_confirm")) &&
    hideUntilChanged("scaleProfile", () =>
      R.command("/api/v1/diagnostic/scale-profile", { action: "delete" }),
    );
  $("scaleProfileDownloadButton").onclick = () => R.downloadScaleProfile();
  for (const b of $("scaleActionButtons").children)
    b.onclick = () =>
      R.command(
        "/api/v1/diagnostic/scale-action",
        {
          action: b.dataset.scaleAction,
          ...(b.dataset.scaleAction === "set_mode" && { mode: +$("scaleMode").value }),
        },
        false,
        "",
        __WEBUI_TEXT__("diagnostic.scale_action_failed"),
      );
  $("scaleProfileAuto").onchange = () => R.noteEdit(autosave.profileAuto, 300);
  $("heapMapDownload").onclick = () => (downloadHeapMap(), false);
  $("shotStorage").addEventListener("toggle", loadShotStorage);
  for (const [id, path] of [
    ["loopMax", "loop-max"],
    ["scaleGapMax", "scale-gap-max"],
  ])
    $(id + "ResetButton").onclick = () => R.command("/api/v1/diagnostic/" + path + "/reset", {});
}

let crashBusy = false;
function applyLoopTiming(s) {
  const tasks = s.tasks || {},
    rows = (tasks.rows || []).filter((r) => r.name?.startsWith("loopTask/"));
  const out = [];
  const ms = (us) => R.withUnit(R.num(Math.max(0, us) / 1000, 2), R.UNIT.ms);
  const add = (values) => out.push(values);
  const recentReady = rows.length && Number.isFinite(tasks.recentGapMs);
  const peakReady = tasks.peakGapMs === (s.health.loopMaxGapMs || 0);
  $("hLoopGap").textContent = recentReady ? R.withUnit(R.num(tasks.recentGapMs), R.UNIT.ms) : "—";
  let recentTotal = 0,
    peakTotal = 0;
  for (const r of rows) {
    const a = r.recentGapExecutionUs,
      b = r.peakGapExecutionUs;
    recentTotal += a;
    peakTotal += b;
    add([r.name.slice(9), recentReady ? ms(a) : "—", peakReady ? ms(b) : "—"]);
  }
  const tail = (k, total) => {
    const d = tasks[k + "DelayUs"],
      q = tasks[k + "DispatchUs"];
    return [d, q, tasks[k + "GapUs"] - total - d - q];
  };
  const a = tail("recent", recentTotal),
    b = tail("peak", peakTotal);
  [
    __WEBUI_TEXT__("diagnostic.delay_call"),
    __WEBUI_TEXT__("diagnostic.loop_dispatch"),
    __WEBUI_TEXT__("diagnostic.other_timing"),
  ].forEach((label, i) => add([label, recentReady ? ms(a[i]) : "—", peakReady ? ms(b[i]) : "—"]));
  fillRows($("loopTimingBody"), out);
}
function applyScaleProfile(p) {
  const set = (key, value) => {
      $("hProfile" + key).textContent = value;
    },
    valid = p && p.partitionAvailable;
  const error =
    __WEBUI_TEXT__("diagnostic.profile_errors").split("|")[
      [
        "no_partition",
        "allocation",
        "busy",
        "invalidate_failed",
        "save_failed",
        "index_failed",
      ].indexOf(p?.lastError)
    ] || "";
  ["Start", "Stop", "Delete", "Download"].forEach((key) => {
    $("scaleProfile" + key + "Button").disabled = !valid || !p["can" + key] || !R.webUiOwner;
  });
  const auto = $("scaleProfileAuto");
  auto.disabled = !valid || !R.webUiOwner;
  if (!valid) {
    set("State", error || __WEBUI_TEXT__("diagnostic.profile_unavailable"));
    ["Elapsed", "Records", "Capacity", "Window"].forEach((key) => set(key, "—"));
    return;
  }
  const SN = __WEBUI_TEXT__("diagnostic.profile_state_names").split("|"),
    VN = __WEBUI_TEXT__("diagnostic.profile_saved_names").split("|"),
    si = ["empty", "preparing", "recording", "stopped", "saved"].indexOf(p.state),
    vi = ["none", "pending", "saving", "saved", "invalidating", "failed"].indexOf(p.persistence);
  set(
    "State",
    (SN[si] || p.state) +
      (p.stopReason && p.stopReason !== "none" ? " (" + p.stopReason + ")" : "") +
      (VN[vi] ? " · " + VN[vi] : "") +
      (error ? " · " + error : ""),
  );
  set("Elapsed", formatUptime(p.elapsedMs));
  set(
    "Capacity",
    p.recordCapacity
      ? R.percent(Math.floor((100 * p.recordCount) / p.recordCapacity)) +
          (p.overwritten > 0
            ? " · " + R.plural(__WEBUI_TEXT__("diagnostic.profile_overwritten"), p.overwritten)
            : "")
      : "—",
  );
  set("Window", p.windowMs > 0 ? formatUptime(p.windowMs) : "—");
  set(
    "Records",
    R.sub(__WEBUI_TEXT__("diagnostic.profile_records"), [
      p.recordCount,
      p.weightCount,
      p.eventCount,
    ]) +
      (p.lostCount > 0
        ? " · " + R.sub(__WEBUI_TEXT__("diagnostic.profile_incomplete"), [p.lostCount])
        : ""),
  );
}
function updateCrashRow(s) {
  const misc = $("hResetHistory")?.closest(".statusColumn");
  if (!misc) return;
  let row = $("crashArchiveRow");
  if (!row) {
    row = document.createElement("div");
    row.id = "crashArchiveRow";
    row.className = "metric";
    const label = document.createElement("strong");
    label.textContent = __WEBUI_TEXT__("diagnostic.coredump");
    row.append(label);
    const value = document.createElement("div");
    value.id = "crashArchiveValue";
    value.setAttribute("aria-live", "polite");
    row.append(value);
    misc.append(row);
  }
  const value = $("crashArchiveValue");
  const count = s.crashCount || 0,
    supported = s.crashState !== 1,
    // The actions stay listed and dim while the firmware would refuse them.
    allowed = !!R.webUiOwner && (R.adminUnlockedFor(s) || !!s.development) && !crashBusy,
    usable = supported && count > 0,
    // A crash test needs a healthy archive with room: it never evicts a real crash.
    testable = s.crashState === 0 && count < 2;
  if (unchanged(value, [count, supported, allowed, usable, testable, s.crashState > 1])) return;
  value.replaceChildren();
  const n = document.createElement("span");
  n.textContent = supported ? count : __WEBUI_TEXT__("diagnostic.unavailable");
  if (supported && count > 0) n.className = "stateFault";
  value.append(n);
  const actions = usable
    ? [
        [__WEBUI_TEXT__("diagnostic.download"), downloadCrashes],
        [__WEBUI_TEXT__("diagnostic.empty"), emptyCrashes],
      ]
    : [];
  if (testable) actions.push([__WEBUI_TEXT__("diagnostic.crash_test"), openCrashTest]);
  for (const [label, action] of actions) {
    value.append(" - ");
    const l = document.createElement("a");
    l.href = "#";
    l.textContent = label;
    l.inert = !allowed;
    l.onclick = () => {
      if (!crashBusy) action();
      return false;
    };
    value.append(l);
  }
  if (s.crashState > 1)
    value.append(
      document.createTextNode(" (" + __WEBUI_TEXT__("diagnostic.crash_capture_error") + ")"),
    );
}
async function downloadCrashes() {
  if (!(await askPrivate(__WEBUI_TEXT__("diagnostic.private_crash")))) return;
  crashBusy = true;
  await R.refreshStatus();
  R.message(__WEBUI_TEXT__("diagnostic.downloading"));
  try {
    let last = 0;
    const tar = await R.apiBinary("/api/v1/diagnostic/crashes", (bytes) => {
        if (bytes - last >= 65536) {
          last = bytes;
          R.message(
            __WEBUI_TEXT__("diagnostic.downloading") +
              " " +
              R.withUnit(R.num(Math.floor(bytes / 1024)), R.UNIT.kib),
          );
        }
      }),
      gzip = typeof CompressionStream === "function";
    if (gzip) R.message(__WEBUI_TEXT__("diagnostic.compressing"));
    const blob = gzip
      ? await new Response(tar.stream().pipeThrough(new CompressionStream("gzip"))).blob()
      : tar;
    saveFile(blob, "crashes.tar" + (gzip ? ".gz" : ""));
    R.message(__WEBUI_TEXT__("diagnostic.ok"), "ok");
  } catch (e) {
    R.message(R.formatCommandError(__WEBUI_TEXT__("diagnostic.crash_download_failed"), e), "error");
  } finally {
    crashBusy = false;
    await R.refreshStatus();
  }
}
function openCrashTest() {
  const d = $("crashTestDialog");
  d.querySelector('[value="interrupt_watchdog"]').checked = true;
  d.returnValue = "";
  R.openModal(d);
}
async function runCrashTest(mode) {
  crashBusy = true;
  try {
    await R.api("/api/v1/diagnostic/crashes/test", {
      method: "POST",
      body: JSON.stringify({ confirm: "CRASH_TEST", mode }),
    });
    R.message(__WEBUI_TEXT__("diagnostic.crash_test_armed"), "ok");
  } catch (e) {
    R.message(R.formatCommandError(__WEBUI_TEXT__("diagnostic.crash_test_failed"), e), "error");
  } finally {
    crashBusy = false;
    await R.refreshStatus();
  }
}
async function emptyCrashes() {
  if (!confirm(__WEBUI_TEXT__("diagnostic.empty_crashes_confirm"))) return;
  crashBusy = true;
  await hideUntilChanged("crashes", () =>
    R.api("/api/v1/diagnostic/crashes/empty", {
      method: "POST",
      body: JSON.stringify({ confirm: "EMPTY_CRASH_ARCHIVE" }),
      timeoutMs: 12e4,
    }).then(
      () => (R.message(__WEBUI_TEXT__("diagnostic.crashes_emptied"), "ok"), true),
      (e) =>
        R.message(
          R.formatCommandError(__WEBUI_TEXT__("diagnostic.crash_empty_failed"), e),
          "error",
        ),
    ),
  );
  crashBusy = false;
  await R.refreshStatus();
}
