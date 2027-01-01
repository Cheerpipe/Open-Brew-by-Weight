"use strict";

const viewStatusHandlers = {};
function registerViewStatus(name, fn) {
  viewStatusHandlers[name] = fn;
}
let ensureViewHook = async () => {};
function setEnsureViewHook(fn) {
  ensureViewHook = fn;
}
// Stats installs its renderers on init; until then there is no Stats DOM to paint.
let renderShots = () => {},
  renderStatsDurChart = () => {},
  relayoutCharts = () => {};
function setStatsRenderers(r) {
  ({ renderShots, renderStatsDurChart, relayoutCharts } = r);
}
// Settings installs its drip chart and group summaries on init, and the brew
// form's validation and preset review that Home's saves reach through it;
// until then there is no Settings DOM.
let renderSettings = () => {},
  settingsForm = { validateBrewClient: () => [], renderPresetReview() {} };
function setSettingsRenderer(fn) {
  renderSettings = fn;
}
function setSettingsForm(form) {
  settingsForm = form;
}
// View-owned stream subscriptions ride the one socket. A view registers its
// frame type once on init: socket.onopen sends every subscribe() op, onmessage
// hands the type's frames to frame(), and the socket's close, a resync, a
// device reboot, a rejected op (close 4003) and leaving the active view reach
// reset(), resync(), reboot(boot), rejected() and leave(). `cursor` marks
// frames that carry their own cursor, which a pending resync never drops;
// `refresh` is the view's manual refresh.
const streamHandlers = {};
function registerStream(type, handler) {
  streamHandlers[type] = handler;
}
function eachStream(hook, ...args) {
  for (const h of Object.values(streamHandlers)) h[hook]?.(...args);
}
// Group rows: keyed top-level groups get an icon from the view's sprite (p),
// and every keyed group a summary that the view's table fills in.
function initGroupRows(root, p = "g-") {
  root.querySelectorAll("details[data-g]").forEach((d) => {
    if (!d.parentElement.closest(".cfgGroup"))
      d.firstElementChild.insertAdjacentHTML(
        "afterbegin",
        `<svg class="cfgIcon" aria-hidden="true"><use href="#${p}${d.dataset.g}"/></svg>`,
      );
    d.firstElementChild.insertAdjacentHTML("beforeend", '<span class="cfgSum"></span>');
  });
}
// Without interpolate-size (Safari) a group or Home equipment row cannot
// transition its height to auto, so open and close run here: both heights are
// measured once and the browser animates between them on the CSS curve.
if (!CSS.supports("interpolate-size", "allow-keywords"))
  document.addEventListener("click", (e) => {
    const d = e.target.closest(":is(.cfgGroup, .lampRow) > summary")?.parentElement;
    if (!d || matchMedia("(prefers-reduced-motion: reduce)").matches) return;
    e.preventDefault();
    const from = d.offsetHeight,
      shut = d.anim ? !d.anim.shut : d.open;
    d.anim?.cancel();
    d.open = !shut;
    const to = d.offsetHeight;
    d.open = true;
    d.style.overflow = "clip";
    const a = (d.anim = d.animate(
      { height: [from + "px", to + "px"] },
      { duration: 250, easing: "cubic-bezier(0.2, 0, 0, 1)" },
    ));
    a.shut = shut;
    a.onfinish = () => {
      d.open = !shut;
      d.style.overflow = "";
      d.anim = null;
    };
  });
function renderGroupRows(root, summaries) {
  root.querySelectorAll(".cfgSum").forEach((el) => {
    el.textContent = summaries[el.closest("details").dataset.g]?.() || "";
  });
}
async function ensureSettingsDom() {
  await ensureViewHook("settings");
}
let activeView = "",
  viewReady = Promise.resolve(),
  viewSeq = 0;
let statusTimer = 0;
function setActiveView(name, ready = Promise.resolve()) {
  // A cold record entry abandoned by navigation must not keep holding the
  // serialized poll gate until its page lands; the view settles it. The
  // subscriptions themselves stay standing.
  if (activeView !== name) eachStream("leave");
  activeView = name || "";
  viewReady = ready;
  viewSeq++;
  relayoutCharts();
  refreshWebUiHold();
}
let stopExtraPollsHook = () => {};
let startViewHook = () => {};
let routeRendererHook = () => {};
function setViewPollHooks(hooks) {
  stopExtraPollsHook = (hooks && hooks.stop) || (() => {});
  startViewHook = (hooks && hooks.start) || (() => {});
  routeRendererHook = (hooks && hooks.route) || (() => {});
}
function stopViewPolls() {
  clearCupWeights();
  clearTimeout(uiState.scanTimer);
  uiState.scanTimer = 0;
  clearInterval(statusTimer);
  statusTimer = 0;
  stopExtraPollsHook();
}
function startView(name) {
  startViewHook(name);
}
function renderRoute(pathname) {
  routeRendererHook(pathname);
}
let diagnosticVisible = false;
// Navigation visibility is Home-stream state now: applied from home deltas on
// every view (see the socket handler) instead of the removed status probe.
function applyDiagnosticNavigation(s) {
  if (s && typeof s.diagnosticPageVisible === "boolean")
    diagnosticVisible = s.diagnosticPageVisible;
  const link = document.querySelector('[data-route="/diagnostic"]');
  if (link) link.classList.toggle("hidden", !diagnosticVisible || compatMode);
}
function applyCompatibilityChrome() {
  document.body.classList.toggle("compatMode", compatMode);
  document.querySelectorAll(".pageNav a[data-route]").forEach((a) => {
    const r = a.getAttribute("data-route");
    if (r && r !== "/admin") a.classList.toggle("hidden", compatMode);
  });
  applyDiagnosticNavigation();
  if (compatMode && activeView && !["admin", "diagnostic", "setup"].includes(activeView))
    renderRoute("/admin");
}
function compatibilityModeOn() {
  return compatMode;
}

const DEVICE_MAX_INFLIGHT = 1;
const WEB_UI_CLIENT_HEADER = "X-WebUI-Client",
  WEB_UI_SESSION_HEADER = "X-WebUI-Session",
  SESSION_KEY = "obbwSession";
// Optional login: a remembered session lives in localStorage, a browser-only
// one in sessionStorage. Blocked storage keeps it for this page only.
let sessionMemory = "";
function sessionToken() {
  try {
    return (
      localStorage.getItem(SESSION_KEY) || sessionStorage.getItem(SESSION_KEY) || sessionMemory
    );
  } catch {
    return sessionMemory;
  }
}
function storeSession(token, remember) {
  sessionMemory = token || "";
  try {
    localStorage.removeItem(SESSION_KEY);
    sessionStorage.removeItem(SESSION_KEY);
    if (token) (remember ? localStorage : sessionStorage).setItem(SESSION_KEY, token);
  } catch {
    // Storage blocked or full: the session lives in memory for this page only.
  }
}
// A short name for Admin → Access, e.g. "iPhone · Safari"; display only.
function deviceLabel() {
  const ua = navigator.userAgent,
    device =
      /iPad/.test(ua) || (/Macintosh/.test(ua) && navigator.maxTouchPoints > 1)
        ? "iPad"
        : /iPhone/.test(ua)
          ? "iPhone"
          : /Android/.test(ua)
            ? "Android"
            : /Mac OS X/.test(ua)
              ? "Mac"
              : /Windows/.test(ua)
                ? "Windows"
                : /CrOS/.test(ua)
                  ? "Chromebook"
                  : /Linux/.test(ua)
                    ? "Linux"
                    : "Browser",
    browser = /Edg\//.test(ua)
      ? "Edge"
      : /SamsungBrowser/.test(ua)
        ? "Samsung"
        : /Firefox|FxiOS/.test(ua)
          ? "Firefox"
          : /Chrome|CriOS/.test(ua)
            ? "Chrome"
            : /Safari/.test(ua)
              ? "Safari"
              : "";
  return browser ? device + " · " + browser : device;
}
function webUiHeaders(extra) {
  const token = sessionToken();
  return Object.assign(
    { [WEB_UI_CLIENT_HEADER]: webUiClientId },
    token ? { [WEB_UI_SESSION_HEADER]: token } : {},
    extra || {},
  );
}
let webUiPowerUntil = 0;
function noteWebUiPowerActivity() {
  if (webUiOwner && !document.hidden) webUiPowerUntil = performance.now() + 180e3;
}
function webUiPowerSeconds() {
  return document.hidden
    ? 0
    : Math.max(0, Math.min(30, Math.floor((webUiPowerUntil - performance.now()) / 1000)));
}
const WEB_UI_INACTIVITY_MS = 15 * 60 * 1000;
const NETWORK_RECONNECT_WAIT_MS = 180000;
// A new image that never serves HTTP is rolled back 180 s into its boot, and the
// previous one still has to start and rejoin Wi-Fi.
const FIRMWARE_RESTART_WAIT_MS = 240000;
const ASSET_TAG = "__FW_ASSET_TAG__";
const SHELL_FW_VERSION = document.documentElement.dataset.fw || "dev";
function randomHex(bytes) {
  const b = new Uint8Array(bytes);
  crypto.getRandomValues(b);
  return [...b].map((v) => v.toString(16).padStart(2, "0")).join("");
}
const webUiClientId = randomHex(12);
// Through the companion every screen shares one controller session: Home names
// the screen holding the Admin unlock or the override by the 8-hex FNV-1a of
// its client id.
const webUiScreen = [...webUiClientId]
  .reduce((h, c) => Math.imul(h ^ c.charCodeAt(0), 16777619) >>> 0, 2166136261)
  .toString(16)
  .padStart(8, "0");
const heldHere = (s, key) => !!s.relay?.[key] && s.relay[key] === webUiScreen;
function adminUnlockedFor(s) {
  return !!s.adminUnlocked || heldHere(s, "adminScreen");
}
const adminUnlockedHere = () => adminHereState || developmentMode;
function webUiOverrideFor(s) {
  return !!s.webUiOverrideActive || heldHere(s, "overrideScreen");
}
let webUiOwner = false,
  setupSession = false,
  webUiClaiming = false,
  webUiInactivityTimer = 0,
  webUiActiveUntil = 0,
  inactiveOverlayTimer = 0,
  networkReconnectWait = false,
  firmwareRestart = null,
  networkReconnectDeadline = 0,
  networkReconnectTimer = 0,
  networkReconnectPollTimer = 0,
  compatMode = false;
// Shared UI state that view modules update in place (an imported binding
// cannot be reassigned by its importer).
const uiState = {
  logEvents: [],
  logMissed: 0,
  shotSortDir: "desc",
  shotSort: "date",
  historyData: { bootId: 0, total: 0, hasMore: false, records: [] },
  historyExportWindow: null,
  historyNextRequest: 0,
  historyDir: "desc",
  // Firmware-side list filters (empty = everything), which outlive no page;
  // the Stats window, its date span instead (null none, a number of days
  // up to today, or a [from, to] pair of ISO dates), band and the preset the
  // Stats charts follow (0 All, null the active one), which Stats restores
  // from this browser.
  historyTypes: [],
  shotFilter: {},
  statsWindow: 10,
  statsSpan: null,
  statsBand: "range",
  statsPreset: null,
  scanTimer: 0,
  configDirty: false,
  dateTimeDirty: false,
  bleDirty: false,
  powerDirty: false,
  frontendDirty: false,
  brewDirty: false,
  brewWarnSig: "",
  brewWarnSeq: 0,
  formBaseline: null,
  // Settings fields edited since their section last settled.
  editedFields: new Set(),
  laMarzoccoDirty: false,
  quickDirty: false,
  logLevelsDirty: false,
  profileAutoDirty: false,
  laMarzoccoSignInState: null,
  dateTimeBaseline: null,
  scanBusy: false,
  networkAddressLoaded: false,
  savedStaSsid: "",
  savedStaOpen: false,
  savedStaWifiSleep: false,
  savedDeviceName: "",
  savedStaAddr: "",
  networkBaseline: null,
  statsFetchMark: null,
  statsExportRequest: 0,
  statsNextRequest: 0,
  statsExportResolve: null,
  savedTimezoneId: "",
  bbwReadback: null,
  bleBaseline: null,
  powerBaseline: null,
  frontendBaseline: null,
  timezonePreviewSync: 0,
  otaLastStatus: null,
  otaBusy: false,
  shotHistory: { bootId: 0, total: 0, hasMore: false, shots: [] },
  shotStats: {},
  // The companion this page came through: its own status, or null.
  companionHere: null,
};
let bootId = 0,
  configRevision = 0,
  lastCommandStatus = null,
  formRev = 0,
  configLoaded = false,
  messageTimer = 0,
  controlsMutable = false,
  statusTimezoneOffsetMinutes = 0,
  statusUtcAnchorSec = 0,
  statusUtcAnchorAt = 0,
  firmwareVersion = "",
  reachFails = 0,
  pollChain = Promise.resolve(),
  commandChain = Promise.resolve(),
  commandBusy = false,
  lastStatusAt = 0,
  deviceInFlight = 0,
  deviceWaiters = [],
  diagnosticUnlocked = false,
  adminHereState = false,
  developmentMode = false,
  outOfReachOverlay = false;

const $ = (id) => document.getElementById(id);
function updateHeaderSignals(s = {}) {
  // Home names the scale link once, as scale.available.
  const c = s.snapshotStale ? {} : { bluetoothConnected: s.scale?.available, ...s.connections },
    levels = [
      __WEBUI_TEXT__("runtime.disconnected"),
      __WEBUI_TEXT__("runtime.signal_weak"),
      __WEBUI_TEXT__("runtime.signal_medium"),
      __WEBUI_TEXT__("runtime.signal_strong"),
    ],
    unavailable = __WEBUI_TEXT__("runtime.signal_unavailable");
  for (const [kind, name] of [
    ["wifi", __WEBUI_TEXT__("shell.wifi")],
    ["bluetooth", __WEBUI_TEXT__("shell.scale_signal")],
  ]) {
    const button = $(kind + "Signal");
    if (!button) continue;
    const connected = c[kind + "Connected"],
      signal = c[kind + "Level"],
      valid = Number.isInteger(signal) && signal >= 1 && signal <= 3;
    const level = connected === false ? 0 : connected === true && valid ? signal : "unknown";
    const label =
      level === "unknown"
        ? unavailable
        : level === 0
          ? kind === "bluetooth"
            ? __WEBUI_TEXT__("runtime.scale_disconnected")
            : levels[0]
          : levels[level];
    button.dataset.level = String(level);
    button.title =
      kind === "wifi" || level > 0
        ? name + ": " + label
        : level === 0
          ? label
          : __WEBUI_TEXT__("shell.scale_signal_unavailable");
    button.setAttribute("aria-label", button.title);
    const identity = $(kind + "Name"),
      detail = $(kind + "Detail");
    if (identity)
      identity.textContent =
        connected === true
          ? c[kind + "Name"] || "—"
          : connected === false
            ? __WEBUI_TEXT__("runtime.none")
            : "—";
    // The phone sheet colours each status by the same level (shell.css).
    if (detail) {
      detail.textContent = label;
      detail.dataset.tone = level;
    }
  }
  // The scale battery joins the scale indicator: a cell after the bars
  // whose fill follows the percent, coloured only once it needs attention.
  // The number lives in the popover and the label, and beside the cell when
  // this device opts in (.showBattPct). An envelope
  // without a scale model (the Admin poll) keeps the last Home frame's.
  if (c.bluetoothConnected !== true || s.scale)
    headerBatteryPct = c.bluetoothConnected === true ? s.scale.batteryPct : null;
  const bt = $("bluetoothSignal"),
    pct = headerBatteryPct,
    batt = scaleBatteryLevel(pct),
    fill = $("bluetoothBatteryFill"),
    line = $("bluetoothBatteryLine");
  if (bt) {
    if (batt) bt.dataset.batt = batt;
    else delete bt.dataset.batt;
    bt.querySelector?.("svg")?.setAttribute("viewBox", batt ? "0 0 51.2 24" : "0 0 34.5 24");
    if (batt) {
      bt.title += " · " + sub(__WEBUI_TEXT__("runtime.scale_battery"), [scaleBatteryText(pct)]);
      bt.setAttribute("aria-label", bt.title);
    }
  }
  if (fill && batt) {
    const h = Math.max(1.4, (9.8 * pct) / 100);
    fill.setAttribute("height", h.toFixed(2));
    fill.setAttribute("y", (16.9 - h).toFixed(2));
  }
  if (line) line.hidden = !batt;
  const battery = $("bluetoothBattery");
  if (batt && battery) {
    battery.textContent = scaleBatteryText(pct);
    battery.dataset.tone = batt;
    battery.style.setProperty("--pct", pct + "%");
  }
  if (batt && $("bluetoothBatteryPct")) $("bluetoothBatteryPct").textContent = percent(pct);
  // The paired companion: an open link lights both racks, a closed link
  // grays them, and a page the companion itself serves keeps one rack lit
  // (its Web UI relay works without the link). A stale snapshot reads as
  // unknown like the radios. Without a paired companion the header shows
  // nothing at all.
  const companion = $("companionSignal");
  if (companion && s.companion) {
    const stale = !!s.snapshotStale,
      paired = stale ? !companion.hidden : s.companion.paired === true,
      open = paired && !stale && s.companion.link === "open",
      through = paired && !stale && uiState.companionHere?.paired === true;
    companion.hidden = !paired;
    companion.dataset.level = open ? "on" : through ? "partial" : "off";
    const label = open
      ? __WEBUI_TEXT__("admin.companion_link_open")
      : paired && !stale
        ? __WEBUI_TEXT__("admin.companion_link_down") +
          (s.companion.peerProtocol > 0 ? " · " + __WEBUI_TEXT__("admin.companion_protocol") : "")
        : unavailable;
    const relay =
      !paired || stale
        ? unavailable
        : through
          ? __WEBUI_TEXT__("shell.companion_relay_serving")
          : __WEBUI_TEXT__("shell.companion_relay_idle");
    companion.title =
      __WEBUI_TEXT__("shell.companion") +
      ": " +
      (paired && !stale
        ? sub(__WEBUI_TEXT__("shell.companion_link_state"), [label]) +
          " · " +
          sub(__WEBUI_TEXT__("shell.companion_relay_state"), [relay])
        : label);
    companion.setAttribute("aria-label", companion.title);
    const identity = $("companionName"),
      detail = $("companionDetail"),
      relayRow = $("companionRelay");
    if (identity) identity.textContent = paired ? s.companion.name || "—" : "—";
    if (detail) {
      detail.textContent = label;
      detail.dataset.tone = companion.dataset.level;
    }
    if (relayRow) relayRow.textContent = relay;
  }
  // The La Marzocco cloud link, in builds that ship it: the feed's observation
  // quality decides — live (current, or a command the cloud has yet to
  // confirm) keeps the icon inked, anything else grays it. A paired companion
  // draws two clouds instead of one: both lit while the data runs through it,
  // the back one dimmed while it runs direct (pending still does). Envelopes
  // without a laMarzocco model (the Admin poll) leave the icon on its last
  // Home frame, and other builds fold this branch away entirely. While the
  // state comes over Bluetooth the machine itself stands in for the clouds.
  const micra = $("laMarzoccoSignal");
  if (micra && __LA_MARZOCCO__ && s.machineIntegration === "la_marzocco_cloud" && s.laMarzocco) {
    const lm = s.laMarzocco,
      stale = !!s.snapshotStale,
      quality = lm.quality,
      live = !stale && (quality === "current" || quality === "optimistic"),
      local = live && lm.route === "bluetooth",
      title = local
        ? __WEBUI_TEXT__("diagnostic.marzocco_bluetooth")
        : __WEBUI_TEXT__("diagnostic.marzocco_cloud");
    document.documentElement.classList.toggle("laMarzoccoNoCloud", laMarzoccoNoCloud(lm));
    micra.hidden = false;
    micra.dataset.local = String(local);
    if (!stale && s.companion) micra.dataset.paired = String(s.companion.paired === true);
    if (s.companion?.route) micra.dataset.route = s.companion.route;
    const paired = micra.dataset.paired === "true",
      via = micra.dataset.route,
      routeName = local
        ? __WEBUI_TEXT__("shell.la_marzocco_route_bluetooth")
        : __WEBUI_TEXT__("admin.companion_routes").split("|")[
            via === "companion" ? 0 : via === "pending" ? 1 : 2
          ];
    micra.dataset.level = !live
      ? "off"
      : paired && via !== "companion" && !local
        ? "partial"
        : "on";
    const label = live
      ? __WEBUI_TEXT__("admin.companion_link_open")
      : stale
        ? unavailable
        : lm.route === "released"
          ? __WEBUI_TEXT__("shell.la_marzocco_released")
          : lm.accountProblem
            ? accountProblemLabel(lm.accountProblem)
            : quality === "unconfigured"
              ? __WEBUI_TEXT__("runtime.not_connected")
              : quality === "disabled"
                ? __WEBUI_TEXT__("runtime.disabled")
                : lm.route === "waiting"
                  ? __WEBUI_TEXT__("shell.la_marzocco_reconnecting")
                  : __WEBUI_TEXT__("shell.la_marzocco_link_trouble");
    micra.title = title + ": " + label + (live && paired && !local ? " · " + routeName : "");
    micra.setAttribute("aria-label", micra.title);
    const account = $("laMarzoccoName"),
      machine = $("laMarzoccoSelected"),
      detail = $("laMarzoccoDetail"),
      route = $("laMarzoccoRoute");
    if (account) account.textContent = lm.email || __WEBUI_TEXT__("diagnostic.cloud_no_account");
    if (machine)
      machine.textContent = lm.selectedName || __WEBUI_TEXT__("diagnostic.cloud_no_machine");
    if (detail) {
      detail.textContent = label;
      detail.dataset.tone = live ? "on" : "off";
    }
    // The route row uses Admin's wording; a frame without a companion model
    // keeps the last route (pending still carries the data direct).
    if (route) route.textContent = local || via ? routeName : "—";
    const heading = $("laMarzoccoDetailsTitle"),
      actions = $("laMarzoccoLocal");
    if (heading) heading.textContent = title;
    if (actions) {
      actions.hidden = !local;
      $("laMarzoccoRelease").disabled = !controlsMutable;
    }
  }
  updateBrandFit();
}
let headerBatteryPct = null;
// The header's first row is the brand beside the signal icons. Once the full
// lockup would wrap, the drawing alone stands in for it; the text returns as
// soon as it fits again. Measured with the text restored, so the decision
// never feeds on its own collapsed state. The same pass publishes the bar's
// height: the message banner sticks right under the header, clear of the
// menu's lower half.
// The sticky toolbars follow that height too: each re-arms its shadow trigger.
const stickyArms = [];
function updateBrandFit() {
  const bar = document.querySelector(".topBar"),
    brand = bar?.querySelector(".brand"),
    signals = bar?.querySelector(".headerSignals");
  if (!bar || !brand || !signals) return;
  const root = document.documentElement.style,
    barH = bar.offsetHeight + "px";
  if (root.getPropertyValue("--barH") !== barH) {
    root.setProperty("--barH", barH);
    stickyArms.forEach((rearm) => rearm());
  }
  delete document.documentElement.dataset.brandCompact;
  const box = getComputedStyle(bar),
    available = bar.clientWidth - parseFloat(box.paddingLeft) - parseFloat(box.paddingRight),
    gap = parseFloat(box.columnGap) || 0;
  // Fractional widths: the row wraps the moment the need passes the space,
  // so the slop stays under a sub-pixel.
  if (
    brand.getBoundingClientRect().width + gap + signals.getBoundingClientRect().width >
    available + 0.5
  )
    document.documentElement.dataset.brandCompact = "1";
}
// Autosave: after a pause a section sends only the keys its edits changed (a
// patch); one request in flight per section, SAVE_GAP_MS apart, later edits
// follow as one trailing patch. A section supplies payload(), save(patch) and
// optionally valid(), and owns uiState[key + "Dirty"]: pending or in flight.
const SAVE_GAP_MS = 1000;
function autosaveSection(key, a) {
  return Object.assign(a, { key, last: null, base: {}, at: 0 });
}
// A key keeps the value its first edit replaced: edited back, it is not sent.
function noteEdit(a, waitMs) {
  const now = a.payload();
  for (const k in now)
    if (a.last && !(k in a.base) && !Object.is(now[k], a.last[k])) a.base[k] = a.last[k];
  a.last = now;
  uiState[a.key + "Dirty"] = true;
  clearTimeout(a.timer);
  a.timer = setTimeout(() => flushEdits(a), waitMs);
}
// True once nothing is left to save; `force` skips the gap and drains edits.
async function flushEdits(a, force) {
  while (a.busy) await a.busy;
  clearTimeout(a.timer);
  const now = a.payload(),
    patch = {};
  for (const k in a.base) if (!Object.is(now[k], a.base[k])) patch[k] = now[k];
  // Nothing changed, or the page dropped the edit (preset switch, disconnect).
  if (!uiState[a.key + "Dirty"] || !Object.keys(patch).length) {
    a.base = {};
    uiState[a.key + "Dirty"] = false;
    return true;
  }
  const gap = a.at + SAVE_GAP_MS - Date.now();
  if (!force && gap > 0) {
    a.timer = setTimeout(() => flushEdits(a), gap);
    return false;
  }
  if (a.valid && !a.valid()) return false;
  const sent = a.base;
  a.base = {};
  a.at = Date.now();
  const ok = await (a.busy = a.save(patch));
  a.busy = null;
  if (ok) return flushEdits(a, force);
  // A failed patch stays pending with its error shown; the next edit retries.
  Object.assign(a.base, sent);
  return false;
}
// Home Quick Settings in the header mirror the Integration API (and Home
// Assistant): every change is a session-only override on the controller,
// autosaved like Settings so a burst of taps travels as one patch.
const QUICK_GUARDS = [
  "slowExtractionGuardEnabled",
  "fastExtractionGuardEnabled",
  "noScaleBbwMode",
  "autoToManualGuardEnabled",
  "avoidAccidentalTouchEnabled",
  "cupProtectionEnabled",
];
const QUICK_ICONS = {
  weight: "g-bbw",
  hand: "g-manual",
  shield: "g-guards",
  fastExtractionGuardEnabled: "g-fast",
  slowExtractionGuardEnabled: "g-slow",
  noScaleBbwMode: "g-noScale",
  autoToManualGuardEnabled: "g-finish",
  avoidAccidentalTouchEnabled: "g-touch",
  cupProtectionEnabled: "g-protect",
};
const quickIcon = (k, cls = "") =>
  `<svg class="qsI ${cls}" aria-hidden="true"><use href="#${QUICK_ICONS[k]}"/></svg>`;
function buildQuickSettings() {
  const names = {
      fastExtractionGuardEnabled: __WEBUI_TEXT__("settings.fast_protection"),
      slowExtractionGuardEnabled: __WEBUI_TEXT__("settings.slow_protection"),
      noScaleBbwMode: __WEBUI_TEXT__("settings.no_scale_bbw"),
      autoToManualGuardEnabled: __WEBUI_TEXT__("settings.scale_loss_backup"),
      avoidAccidentalTouchEnabled: __WEBUI_TEXT__("settings.avoid_accidental_touch"),
      cupProtectionEnabled: __WEBUI_TEXT__("settings.cup_protection"),
    },
    modes = quickIcon("weight", "qsW") + quickIcon("hand", "qsM"),
    mode = (value, icon, name, hint) =>
      `<button type="button" role="radio" data-quick="brewByWeight" data-value="${value}">${quickIcon(icon)}<b>${name}</b><small>${hint}</small></button>`;
  $("modeSignal").innerHTML = modes;
  $("guardSignal").innerHTML =
    quickIcon("shield", "qsShield") +
    `<span class="qsStack">${QUICK_GUARDS.map((k) => `<i data-quick="${k}">${quickIcon(k)}</i>`).join("")}</span>`;
  const panel = document.createElement("section");
  panel.id = "quickPanel";
  panel.className = "signalDetails quickPanel";
  panel.hidden = true;
  panel.setAttribute("aria-labelledby", "quickTitle");
  panel.innerHTML =
    `<header><span class="qsIc">${modes}</span><span><strong id="quickTitle"><span class="qsW">${__WEBUI_HTML__("runtime.quick_shots_stop_by_weight")}</span><span class="qsM">${__WEBUI_HTML__("runtime.quick_shots_stop_manually")}</span></strong><small id="quickStatus"></small></span></header>` +
    `<div class="qsModes" role="radiogroup" aria-label="${escHtml($("modeSignal").dataset.label)}">${mode(true, "weight", __WEBUI_HTML__("runtime.quick_by_weight_mode"), __WEBUI_HTML__("runtime.quick_by_weight_mode_hint"))}${mode(false, "hand", __WEBUI_HTML__("runtime.quick_manual_mode"), __WEBUI_HTML__("runtime.quick_manual_mode_hint"))}</div>` +
    `<p class="qsSub">${escHtml($("guardSignal").dataset.label)}</p><div class="qsGuards">` +
    QUICK_GUARDS.map(
      (k) =>
        `<button type="button" class="qsRow" role="switch" data-quick="${k}"><span class="qsGi">${quickIcon(k)}</span><span>${escHtml(names[k])}</span><i class="qsSw" aria-hidden="true"></i></button>`,
    ).join("") +
    `</div><p class="qsSub">${__WEBUI_HTML__("runtime.quick_duration")}</p>` +
    `<div class="qsRev" role="radiogroup" aria-label="${escHtml(__WEBUI_TEXT__("runtime.quick_duration"))}">` +
    QUICK_REVERT.map(
      (k, i) =>
        `<button type="button" role="radio" data-revert="${k}">${__WEBUI_HTML__("runtime.quick_duration_options").split("|")[i]}</button>`,
    ).join("") +
    `</div><p class="qsNote"><span id="quickRevertNote"></span> <button type="button" class="qsReset" id="quickRevertNow" hidden>${__WEBUI_HTML__("runtime.quick_reset_now")}</button></p>`;
  $("headerSignals").append(panel);
  panel.addEventListener("click", (e) => {
    const button = e.target.closest("button");
    if (!button || button.disabled) return;
    if (button.dataset.quick) setQuickSetting(button);
    else if (button.dataset.revert) editQuickSetting("revertAfter", button.dataset.revert);
    else if (button.id === "quickRevertNow") revertQuickSettingsNow();
  });
}
const QUICK_REVERT = ["next_shot", "15m", "30m", "60m", "keep"];
function quickRevertNote(r, i) {
  return r.overrides && i && i < 4
    ? sub(__WEBUI_TEXT__("runtime.quick_revert_in"), [
        Math.max(1, Math.ceil((r.remainingS || 0) / 60)),
      ])
    : (r.overrides
        ? __WEBUI_TEXT__("runtime.quick_revert_pending")
        : __WEBUI_TEXT__("runtime.quick_revert_hint")
      ).split("|")[i];
}
let quickNoScaleMode = "warn_once",
  quickStatus = {},
  quickDraft = {};
const quickOn = (c, k) => (k === "noScaleBbwMode" ? !!c[k] && c[k] !== "off" : !!c[k]);
// The shown values: the controller's, with this page's pending choices on top.
const quickAutosave = autosaveSection("quick", {
  payload: () => {
    const c = { ...quickStatus.config, revertAfter: quickStatus.quickRevert?.after, ...quickDraft };
    return Object.fromEntries(
      ["brewByWeight", "revertAfter", ...QUICK_GUARDS].map((k) => [k, c[k]]),
    );
  },
  save: saveQuickSettings,
});
function updateQuickSettings(s = quickStatus) {
  const root = $("headerSignals");
  if (!root || typeof s.config?.brewByWeight !== "boolean") return;
  quickStatus = s;
  // A preset change or a cycle drops pending choices: the controller would
  // restore or refuse them. Settled, the shown values base the next edit.
  const a = quickAutosave;
  if (!a.busy && (!uiState.quickDirty || s.cycle?.active || presetState.activeId !== a.presetId)) {
    clearTimeout(a.timer);
    uiState.quickDirty = false;
    quickDraft = {};
    a.base = {};
    a.last = a.payload();
  }
  const c = { ...s.config, ...quickDraft };
  if (quickOn(c, "noScaleBbwMode")) quickNoScaleMode = c.noScaleBbwMode;
  const manual = !c.brewByWeight,
    on = QUICK_GUARDS.filter((k) => quickOn(c, k)).length,
    locked = !controlsMutable || !!s.cycle?.active,
    status = manual
      ? __WEBUI_TEXT__("runtime.quick_manual_status")
      : on === QUICK_GUARDS.length
        ? __WEBUI_TEXT__("runtime.quick_all_guards_on")
        : on
          ? sub(__WEBUI_TEXT__("runtime.quick_some_guards_on"), [on])
          : __WEBUI_TEXT__("runtime.quick_no_guards_on");
  root.dataset.mode = manual ? "manual" : "weight";
  $("quickSignal").hidden = false;
  $("guardSignal").dataset.level = on === QUICK_GUARDS.length ? "all" : on ? "some" : "none";
  $("quickSignal").title = $("quickStatus").textContent = status;
  if (pageSheet?.body.contains($("quickPanel")))
    pageSheet.head.replaceChildren(...signalSheetHead($("quickPanel")));
  root.querySelectorAll("[data-quick]").forEach((el) => {
    const k = el.dataset.quick,
      v = k === "brewByWeight" ? String(c.brewByWeight) === el.dataset.value : quickOn(c, k);
    el.classList.toggle("off", !v);
    if (el.tagName !== "BUTTON") return;
    el.setAttribute("aria-checked", String(v));
    el.disabled = locked || (manual && k !== "brewByWeight");
  });
  const r = s.quickRevert || {},
    after = quickDraft.revertAfter ?? r.after,
    i = QUICK_REVERT.includes(after) ? QUICK_REVERT.indexOf(after) : 4;
  root.querySelectorAll("[data-revert]").forEach((el) => {
    el.setAttribute("aria-checked", String(el.dataset.revert === QUICK_REVERT[i]));
    el.disabled = locked;
  });
  $("quickRevertNote").textContent = quickRevertNote(r, i);
  $("quickRevertNow").hidden = !r.overrides;
  $("quickRevertNow").disabled = locked;
}
function setQuickSetting(button) {
  const k = button.dataset.quick,
    on = button.getAttribute("aria-checked") === "true",
    value =
      k === "brewByWeight"
        ? button.dataset.value === "true"
        : k === "noScaleBbwMode"
          ? on
            ? "off"
            : quickNoScaleMode
          : !on;
  if (k === "brewByWeight" && on) return;
  editQuickSetting(k, value);
}
function editQuickSetting(k, value) {
  if (!uiState.quickDirty) quickAutosave.presetId = presetState.activeId;
  quickDraft[k] = value;
  noteEdit(quickAutosave, 300);
  updateQuickSettings();
}
// The settings go as one patch; revertAfter and revertNow go alone. A failed
// change drops the pending choices, so the panel shows what is live.
async function saveQuickSettings(patch) {
  const { revertAfter, ...fields } = patch;
  for (const change of [fields, { revertAfter }]) {
    if (Object.values(change).every((v) => v === undefined)) continue;
    for (let retry = true; ; retry = false)
      try {
        await command(
          "/api/v1/integration/quick-settings",
          { baseRevision: configRevision, ...change },
          1,
          "",
        );
        break;
      } catch (e) {
        // The patch holds only this page's choices: resend it once on a newer revision.
        if (retry && e.code === "STALE_REVISION") {
          await refreshStatus();
          continue;
        }
        quickDraft = {};
        uiState.quickDirty = false;
        message(e.message, "error");
        updateQuickSettings();
        return false;
      }
  }
  return true;
}
// Reset now drops the pending choices and goes out after any save in flight.
async function revertQuickSettingsNow() {
  const a = quickAutosave;
  clearTimeout(a.timer);
  quickDraft = {};
  uiState.quickDirty = false;
  updateQuickSettings();
  while (a.busy) await a.busy;
  await (a.busy = saveQuickSettings({ revertNow: true }));
  a.busy = null;
}
// One rule for every scale battery surface: null hides the value, then
// ok, low (15 % or less), critical (10 % or less) and empty (5 % or less).
function scaleBatteryLevel(pct) {
  return !Number.isInteger(pct) || pct < 0 || pct > 100
    ? null
    : pct <= 5
      ? "empty"
      : pct <= 10
        ? "critical"
        : pct <= 15
          ? "low"
          : "ok";
}
// "62%", or "12% · very low" once the level needs attention; "" when hidden.
function scaleBatteryText(pct) {
  const level = scaleBatteryLevel(pct),
    words = {
      low: __WEBUI_TEXT__("runtime.battery_low"),
      critical: __WEBUI_TEXT__("runtime.battery_critical"),
      empty: __WEBUI_TEXT__("runtime.battery_empty"),
    };
  return level ? percent(pct) + (words[level] ? " · " + words[level] : "") : "";
}
// The page sheet's head for a header panel: Quick settings name the stop mode
// in a pill and the guards' status; the others their title and first value.
function signalSheetHead(panel) {
  if (panel.id === "quickPanel") {
    const manual = $("headerSignals").dataset.mode === "manual",
      tag = document.createElement("span");
    tag.className = manual ? "sheetTag muted" : "sheetTag";
    tag.textContent = manual
      ? __WEBUI_TEXT__("runtime.quick_manual_mode")
      : __WEBUI_TEXT__("runtime.quick_by_weight_mode");
    return [tag, " ", $("quickStatus").textContent];
  }
  const value = panel.querySelector("p b")?.textContent;
  return [
    panel.querySelector("strong").textContent + (value && value !== "—" ? " · " + value : ""),
  ];
}
function initHeaderSignals() {
  if ($("modeSignal")) buildQuickSettings();
  const buttons = [...document.querySelectorAll(".signalIndicator[aria-controls]")];
  let sheetHome = null; // where the panel shown in the page sheet belongs
  function close(focus) {
    if (uiState.quickDirty) flushEdits(quickAutosave, true);
    if (sheetHome) closePageSheet(focus);
    for (const button of buttons) {
      $(button.getAttribute("aria-controls")).hidden = true;
      button.setAttribute("aria-expanded", "false");
    }
  }
  // On a phone the panel moves into the page sheet and back on close; its
  // renderers keep updating it by id wherever it is.
  function openSheet(button, panel) {
    const label =
      panel.id === "quickPanel"
        ? $("modeSignal").dataset.label
        : $(panel.getAttribute("aria-labelledby")).textContent;
    const s = openPageSheet(label, (focus) => {
      sheetHome[0].insertBefore(panel, sheetHome[1]);
      sheetHome = null;
      close();
      if (focus) button.focus();
    });
    sheetHome = [panel.parentNode, panel.nextSibling];
    s.head.replaceChildren(...signalSheetHead(panel));
    s.body.append(panel);
  }
  for (const button of buttons)
    button.addEventListener("click", () => {
      const panel = $(button.getAttribute("aria-controls")),
        open = panel.hidden;
      close();
      panel.hidden = !open;
      button.setAttribute("aria-expanded", String(open));
      if (open && narrowSheet()) openSheet(button, panel);
    });
  document.addEventListener("click", (e) => {
    if (!e.target.closest(".headerSignals, .pageSheet")) close();
  });
  document.addEventListener("keydown", (e) => {
    if (e.key === "Escape") {
      const button = buttons.find((b) => b.getAttribute("aria-expanded") === "true");
      close();
      if (button) {
        e.preventDefault(); // Closing a popover is all it does, also in the live view.
        button.focus();
      }
    }
  });
  window.addEventListener("popstate", close);
  const release = $("laMarzoccoRelease");
  if (release) release.onclick = () => laMarzoccoAction("releaseBluetooth");
}
// The short label for a La Marzocco account refusal (Home's accountProblem).
function accountProblemLabel(problem) {
  return problem === "policy"
    ? __WEBUI_TEXT__("runtime.la_marzocco_policy_required")
    : __WEBUI_TEXT__("runtime.la_marzocco_pill_account");
}
let homeBootDone = false,
  fwReloading = false,
  bootSeq = 0,
  bootTimer = 0;
const THEME_KEY = "obbwTh",
  THEME_MODES = ["auto", "light", "dark"];
function themeMode() {
  try {
    const v = localStorage.getItem(THEME_KEY);
    return THEME_MODES.includes(v) ? v : "auto";
  } catch {
    return "auto";
  }
}
function paintTheme(m) {
  const h = document.documentElement,
    c = m === "auto" ? "light dark" : m;
  h.classList.toggle("themeDark", m === "dark");
  h.classList.toggle("themeLight", m === "light");
  h.style.colorScheme = c;
  const e = document.querySelector('meta[name="color-scheme"]');
  if (e) e.content = c;
  const b = document.getElementById("themeSignal");
  if (b) {
    b.dataset.mode = m;
    b.setAttribute(
      "aria-label",
      {
        auto: __WEBUI_TEXT__("shell.theme_auto"),
        light: __WEBUI_TEXT__("shell.theme_light"),
        dark: __WEBUI_TEXT__("shell.theme_dark"),
      }[m] || b.getAttribute("aria-label"),
    );
  }
}
function setTheme(m) {
  if (!THEME_MODES.includes(m)) m = "auto";
  try {
    localStorage.setItem(THEME_KEY, m);
  } catch {
    // Storage blocked or full: the theme applies to this page only.
  }
  paintTheme(m);
}
function cycleTheme() {
  setTheme(THEME_MODES[(THEME_MODES.indexOf(themeMode()) + 1) % 3]);
}
// A running shot keeps the UI session alive (the Web UI doubles as a shot
// timer); every signal is read from the live WebSocket state so a frozen
// status copy cannot extend the session on non-polling views.
// Takeover by another client still deactivates immediately elsewhere.
function sessionShotLive() {
  const s = homeFrame && homeFrame.status;
  return !!(
    (shotFrame && shotFrame.card.valid && shotFrame.card.live && !shotStale) ||
    (!homeStale && s && (s.liveShot || s.machineRunning))
  );
}
// A shot from cycle start to the end of its drip delay (the firmware's open
// trace capture): it reads no stored trace or old curve and exports nothing
// meanwhile.
function shotRunning() {
  if (offlineView) return false; // The last frames before going offline say nothing now.
  const s = homeFrame?.status;
  return sessionShotLive() || !!(s?.cycle?.active || s?.cycle?.capturing);
}
// A shot trace's record bytes ({id, bootId, endedAtMs}; id 0 and end 0 for an
// interrupted one), or null when there is none; a record still being saved
// right after its shot, or a controller briefly busy with no shot running,
// is asked for again a few times.
async function fetchShotTrace(r) {
  for (let tries = 0; ; tries++) {
    try {
      const url =
        (r._archive ? "/__companion/archive/trace" : "/api/v1/diagnostic/shot-trace") +
        `?id=${r.id}&boot=${r.bootId}&end=${r.endedAtMs}`;
      return await (await apiBinary(url, null, "default")).arrayBuffer();
    } catch (e) {
      if (e.status === 404) return null;
      const busy = e.code === "SHOT_TRACE_BUSY" && !shotRunning();
      if ((e.code !== "SHOT_TRACE_SAVING" && !busy) || tries === 4) throw e;
      await sleep(1500);
    }
  }
}
// /setup (captive portal) needs no ownership: its endpoints are authorized by
// the SoftAP link, so it skips the claim, the UI stream and the inactivity
// lock, and another window (CNA sheet, browser, second phone) cannot
// deactivate it mid-setup.
function startSetupSession() {
  setupSession = webUiOwner = true;
  webUiActiveUntil = Infinity;
}
// An installed-app page over the companion holds its claim instead of arming
// the idle lock; any other device can still take the claim at any moment.
// The Admin view keeps today's lock, bounding its unlock slide.
function webUiHoldClaim() {
  return webUiPwaClass() && activeView !== "admin";
}
// Re-evaluates the hold at every class or view transition, both directions.
function refreshWebUiHold() {
  if (!webUiOwner || setupSession) return;
  if (webUiHoldClaim()) {
    webUiActiveUntil = Infinity;
    clearTimeout(webUiInactivityTimer);
    webUiInactivityTimer = 0;
  } else if (webUiActiveUntil === Infinity) resetWebUiInactivity();
}
function resetWebUiInactivity() {
  if (!webUiOwner || setupSession) return;
  if (webUiHoldClaim()) {
    webUiActiveUntil = Infinity;
    clearTimeout(webUiInactivityTimer);
    webUiInactivityTimer = 0;
    return;
  }
  webUiActiveUntil = Date.now() + WEB_UI_INACTIVITY_MS;
  clearTimeout(webUiInactivityTimer);
  webUiInactivityTimer = setTimeout(() => {
    if (webUiOwner && Date.now() >= webUiActiveUntil)
      sessionShotLive() ? resetWebUiInactivity() : deactivateWebUi("inactivity");
  }, WEB_UI_INACTIVITY_MS);
}
function webUiPollingActive() {
  if (!webUiOwner) return false;
  if (Date.now() < webUiActiveUntil) return true;
  if (sessionShotLive()) {
    resetWebUiInactivity();
    return true;
  }
  deactivateWebUi("inactivity");
  return false;
}
function noteWebUiInteraction(event) {
  if (!webUiOwner || !event.isTrusted) return;
  noteWebUiPowerActivity();
  const target = event.target;
  if (
    !target ||
    !target.closest ||
    !target.closest(
      'button,a,input,select,textarea,label,summary,[role="button"],[role="switch"],.presetCard',
    )
  )
    return;
  resetWebUiInactivity();
}
function withPollGate(fn) {
  const run = pollChain.then(fn, fn);
  pollChain = run.catch(console.warn);
  return run;
}
function withCommandGate(fn) {
  const run = commandChain.then(fn, fn);
  commandChain = run.catch(console.warn);
  return run;
}
function drainDeviceSlots() {
  while (deviceWaiters.length && deviceInFlight < DEVICE_MAX_INFLIGHT) {
    deviceInFlight++;
    deviceWaiters.shift()();
  }
}
function acquireDeviceSlot() {
  return new Promise((resolve) => {
    deviceWaiters.push(resolve);
    drainDeviceSlots();
  });
}
function releaseDeviceSlot() {
  deviceInFlight--;
  drainDeviceSlots();
}
function statusPollDue() {
  return !commandBusy && !uiState.otaBusy && Date.now() - lastStatusAt >= 900;
}
// Admin only; every other view rides the owned UI stream (ARCHITECTURE.md).
function armStatusTimer() {
  clearInterval(statusTimer);
  if (!webUiPollingActive() || activeView !== "admin") return;
  statusTimer = setInterval(() => {
    if (webUiPollingActive() && statusPollDue()) refreshStatus();
  }, 1e4);
}
function pad2(n) {
  return String(n).padStart(2, "0");
}
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
function formatTzLabel(min) {
  const sign = min >= 0 ? "+" : "-";
  const abs = Math.abs(min);
  return __WEBUI_TEXT__("runtime.utc") + sign + pad2(Math.floor(abs / 60)) + ":" + pad2(abs % 60);
}
function formatWallTimeLocal(unixLocalSec) {
  const d = new Date(0);
  d.setUTCSeconds(unixLocalSec);
  return (
    d.getUTCFullYear() +
    "-" +
    pad2(d.getUTCMonth() + 1) +
    "-" +
    pad2(d.getUTCDate()) +
    " " +
    pad2(d.getUTCHours()) +
    ":" +
    pad2(d.getUTCMinutes()) +
    ":" +
    pad2(d.getUTCSeconds())
  );
}
// The controller's UTC now, from its last status (the phone's clock may be
// wrong); the phone's clock only until a status arrives.
function deviceUtcSec() {
  return statusUtcAnchorSec
    ? statusUtcAnchorSec + Math.floor((performance.now() - statusUtcAnchorAt) / 1000)
    : Math.floor(Date.now() / 1000);
}
// The controller's local now, in its own zone; 0 until a status arrives.
const deviceLocalSec = () =>
  statusUtcAnchorSec ? deviceUtcSec() + statusTimezoneOffsetMinutes * 60 : 0;
// Whole local days from l to the controller's now.
const daysSince = (l) => Math.floor(deviceLocalSec() / 86400) - Math.floor(l / 86400);
// The day alone, as History's headings name it.
function formatHumanDay(l) {
  const now = deviceLocalSec(),
    d = daysSince(l),
    part = (options) => formatDate(l * 1e3, { ...options, timeZone: "UTC" });
  if (now && d >= 0 && d < 7)
    return d === 0
      ? __WEBUI_TEXT__("runtime.today")
      : d === 1
        ? __WEBUI_TEXT__("runtime.yesterday")
        : part({ weekday: "short" });
  if (now && d >= 7 && d < 28) return plural(__WEBUI_TEXT__("runtime.weeks_ago"), (d / 7) | 0);
  const monthDay = { month: "short", day: "numeric" },
    year = (sec) => new Date(sec * 1e3).getUTCFullYear();
  return now && year(l) === year(now)
    ? part(monthDay)
    : locale.yearPattern
      ? sub(locale.yearPattern, [part(monthDay), year(l)])
      : part({ ...monthDay, year: "numeric" });
}
// The last week also says the time.
function formatHumanTime(l) {
  const day = formatHumanDay(l),
    d = daysSince(l);
  return deviceLocalSec() && d >= 0 && d < 7
    ? sub(__WEBUI_TEXT__("runtime.day_at"), [
        day,
        formatDate(l * 1e3, {
          hour: "2-digit",
          minute: "2-digit",
          hourCycle: locale.hourCycle,
          timeZone: "UTC",
        }),
      ])
    : day;
}
function wrapTimeEl(td, r) {
  if (!(r.hasWallTime && r.endedAtLocalSec)) return;
  const t = document.createElement("time"),
    offset =
      typeof r.timezoneOffsetMinutesAtCommit === "number"
        ? r.timezoneOffsetMinutesAtCommit
        : Math.round((r.endedAtLocalSec - r.endedAtUnixSec) / 60);
  t.dateTime = new Date(r.endedAtUnixSec * 1e3).toISOString();
  t.textContent = td.textContent;
  td.title = formatWallTimeLocal(r.endedAtLocalSec) + " (" + formatTzLabel(offset) + ")";
  td.replaceChildren(t);
}
function verdictLabel(v) {
  return (
    { fast: __WEBUI_TEXT__("runtime.verdict_fast"), slow: __WEBUI_TEXT__("runtime.verdict_slow") }[
      v
    ] || __WEBUI_TEXT__("runtime.verdict_on_recipe")
  );
}
// Why a shot ended, as a key of formatShotEnded's labels; undefined when unknown.
function shotEndedKind(d, verdict) {
  const k = String(d || "")
    .toLowerCase()
    .replace(/_(failure|timeout)$/, "");
  if (/^(ext|fast_|slow_)/.test(k)) return k[0] === "s" ? "slow" : "fast";
  if (/^(normal_target|scale_threshold)$/.test(k))
    return ["fast", "slow"].includes(verdict) ? verdict : "on_recipe";
  return {
    paddle: "manual",
    activator: "manual",
    physical_override: "manual",
    auto_to_manual: "scale_lost",
    cup_removed: "cup_removed",
    web_stop: "web_stop",
    web_heartbeat: "web_heartbeat",
    hard_limit: "hard_limit",
    global_limit: "hard_limit",
    wall_limit: "max_time",
    configured_wall_limit: "max_time",
    relay_safety: "relay_safety",
    weight_anomaly: "weight_anomaly",
    touch_weight_fallback: "sustained_weight",
    // The log keeps this one as "other", the detail every receiver knows.
    stop_unconfirmed: "stop_unconfirmed",
    other: "stop_unconfirmed",
  }[k];
}
function formatShotEnded(d, verdict) {
  const kind = shotEndedKind(d, verdict);
  return (
    {
      fast: verdictLabel("fast"),
      slow: verdictLabel("slow"),
      on_recipe: verdictLabel(),
      manual: __WEBUI_TEXT__("runtime.manual"),
      scale_lost: __WEBUI_TEXT__("settings.scale_loss_backup"),
      cup_removed: __WEBUI_TEXT__("runtime.cup_removed"),
      web_stop: __WEBUI_TEXT__("runtime.web_stop"),
      web_heartbeat: __WEBUI_TEXT__("runtime.web_connection_lost"),
      hard_limit: __WEBUI_TEXT__("runtime.hard_limit"),
      max_time: __WEBUI_TEXT__("runtime.max_time"),
      relay_safety: __WEBUI_TEXT__("runtime.relay_safety"),
      weight_anomaly: __WEBUI_TEXT__("runtime.weight_anomaly"),
      sustained_weight: __WEBUI_TEXT__("runtime.sustained_weight"),
      stop_unconfirmed: __WEBUI_TEXT__("runtime.stop_unconfirmed"),
    }[kind] || "—"
  );
}
function axisLabel(v, u) {
  v = Math.round(+v * 10) / 10;
  return isFinite(v) ? withUnit(num(v), u) : "—";
}
// Derive one estimate per distinct accepted endpoint, without resampling weights.
// Held readings (a hand on the cup) are what the scale showed, not coffee: they
// sit beside the weight line and no flow window may touch them.
function buildShotSparkModel(shot) {
  if (!shot) return null;
  const w = Array.isArray(shot.wCg) ? shot.wCg : [],
    at = shot.wAtMs,
    markers = shot.wBreakBefore ?? [],
    heldIndex = shot.wHeld ?? [],
    indices = (list) =>
      !Array.isArray(list) ||
      list.some(
        (v, i) => !Number.isInteger(v) || v < 0 || v >= w.length || (i && v <= list[i - 1]),
      );
  if (
    !Array.isArray(at) ||
    at.length !== w.length ||
    w.length > 1201 ||
    indices(markers) ||
    indices(heldIndex) ||
    at.some((t, i) => !Number.isInteger(t) || t < 0 || t > 60000 || (i && t < at[i - 1]))
  )
    return null;
  const breaks = new Set(markers),
    held = new Set(heldIndex),
    colors = { bbw: "var(--ok)", fast: "var(--gFast)", slow: "var(--gSlow)", atm: "var(--mu)" },
    num = (v) => (v == null || !Number.isFinite(+v) ? null : +v);
  const end = num(shot.endS),
    duration = num(shot.durationS),
    drop = num(shot.dropS) ?? num(shot.firstDropS),
    tare = num(shot.tareS),
    ext = num(shot.extendedS),
    atm = num(shot.atmS),
    clear = num(shot.atmClearedS),
    limit = Math.round((end ?? duration ?? Infinity) * 1000);
  // Weight stays on-recipe until a guard fires at extendedS; only then does it
  // take that guard's color. The flow line is always drawn on-recipe blue.
  const guard = shot.extractionExtended
      ? "fast"
      : shot.slowExtractionExtended
        ? "slow"
        : { fast: "fast", slow: "slow" }[shot.verdict] || "bbw",
    kind = (t) =>
      atm != null && t >= atm && (clear == null || t < clear)
        ? "atm"
        : ext != null && t >= ext
          ? guard
          : "bbw";
  const transitions = [ext, atm, clear].filter((t) => t != null).sort((a, b) => a - b),
    segs = [],
    dripSegs = [],
    pts = [],
    flowSegs = [],
    dripFlowSegs = [],
    flowCurve = Array(w.length).fill(null),
    observations = [],
    heldPts = [],
    // A contact's leading edge may pass as weight one sample early.
    touched = [];
  let maxFlow = null,
    plotMaxFlow = 0,
    segment = 0,
    weightPrevious = null;
  // Color splits interpolate only the drawn line; they are never measured rates.
  const append = (segments, p, previous, flow) => {
    const add = (q) => {
      const k = kind(q.t),
        s = segments.at(-1);
      if (!s || !previous || s.kind !== k)
        segments.push({ kind: k, color: flow ? "var(--gFlow)" : colors[k], pts: [q] });
      else s.pts.push(q);
      previous = q;
    };
    if (previous)
      for (const t of transitions)
        if (t > previous.t && t <= p.t && kind(t) !== kind(previous.t)) {
          const q = {
              t,
              cg: previous.cg + ((p.cg - previous.cg) * (t - previous.t)) / (p.t - previous.t),
            },
            s = segments.at(-1);
          s.pts.push(q);
          previous = q;
          add(q);
        }
    add(p);
  };
  for (let i = 0; i < w.length; i++) {
    if (breaks.has(i)) segment++;
    const drip = at[i] > limit;
    if (drip && end == null) continue;
    if (!Number.isFinite(w[i])) {
      segment++;
      weightPrevious = null;
      continue;
    }
    const p = { t: at[i] / 1000, cg: w[i] };
    if (held.has(i)) {
      if (breaks.has(i)) weightPrevious = null;
      if (touched.at(-1)?.[1] >= at[i] - 500) touched.at(-1)[1] = at[i];
      else touched.push([at[i] - 500, at[i]]);
      heldPts.push(p);
      continue;
    }
    if (breaks.has(i)) weightPrevious = null;
    if (drip && !dripSegs.length && weightPrevious) append(dripSegs, weightPrevious, null, false);
    append(drip ? dripSegs : segs, p, weightPrevious, false);
    weightPrevious = p;
    pts.push(p);
    const last = observations.at(-1),
      gray = atm != null && p.t >= atm && (clear == null || p.t < clear);
    if (gray) {
      segment++;
      continue;
    }
    if (last && atm != null && last.t < Math.round(atm * 1000) && at[i] >= Math.round(atm * 1000))
      segment++;
    if (
      last &&
      clear != null &&
      last.t < Math.round(clear * 1000) &&
      at[i] >= Math.round(clear * 1000)
    )
      segment++;
    const observation = { t: at[i], cg: w[i], index: i, segment };
    if (last && last.segment === segment && last.t === at[i])
      observations[observations.length - 1] = observation;
    else observations.push(observation);
  }
  let boundary = 0,
    previousFlow = null,
    flowStart = null;
  const dropSegment = observations.findLast((p) => p.t <= Math.round(drop * 1000))?.segment;
  for (let i = 0; i < observations.length; i++) {
    const p = observations[i],
      previous = observations[i - 1];
    if (!previous || p.segment !== previous.segment) {
      boundary = i;
      previousFlow = null;
      continue;
    }
    const span = Math.max(1000, p.t - previous.t),
      start = p.t - span;
    while (boundary + 1 < i && observations[boundary + 1].t <= start) boundary++;
    const a = observations[boundary],
      b = observations[boundary + 1];
    if (
      a.segment !== p.segment ||
      a.t > start ||
      (drop != null && a.t < Math.round(drop * 1000)) ||
      touched.some(([from, to]) => start <= to && p.t >= from)
    ) {
      previousFlow = null;
      continue;
    }
    const startCg = a.t === start ? a.cg : a.cg + ((b.cg - a.cg) * (start - a.t)) / (b.t - a.t);
    const rate = Math.max(0, ((p.cg - startCg) * 10) / span),
      point = { t: (p.t - span / 2) / 1000, cg: rate * 100 };
    const drip = p.t > limit,
      cutoff = limit / 1000;
    flowCurve[p.index] = rate;
    plotMaxFlow = Math.max(plotMaxFlow, rate);
    if (!drip) maxFlow = Math.max(maxFlow ?? 0, rate);
    if (!drip && !flowSegs.length && drop > 0 && p.segment === dropSegment) flowStart = point;
    if (drip && point.t < cutoff) {
      previousFlow = point;
      continue;
    }
    if (drip && !dripFlowSegs.length && previousFlow) {
      const q = {
        t: cutoff,
        cg:
          previousFlow.cg +
          ((point.cg - previousFlow.cg) * (cutoff - previousFlow.t)) / (point.t - previousFlow.t),
      };
      if (flowSegs.length) append(flowSegs, q, previousFlow, true);
      append(dripFlowSegs, q, null, true);
      previousFlow = q;
    }
    append(drip ? dripFlowSegs : flowSegs, point, previousFlow, true);
    previousFlow = point;
  }
  // Exact event annotations cannot supply estimator support.
  for (const [t, cg] of [
    [drop, num(shot.dropCg)],
    [ext, num(shot.extCg)],
    [atm, num(shot.atmCg)],
  ]) {
    if (t == null || t < 0 || Math.round(t * 1000) > limit || cg == null) continue;
    const p = { t, cg },
      k = kind(t);
    pts.push(p);
    segs.push({ kind: k, color: colors[k], pts: [p] });
  }
  const dur = Math.max(duration || 0, end || 0, ...pts.map((p) => p.t), 0);
  if (!pts.length || dur <= 0) return null;
  const rawMaxW = Math.max(shot.goalG || 0, ...pts.map((p) => p.cg / 100), 0);
  const lastDrip = dripSegs.at(-1)?.pts.at(-1),
    finalPoint = !shot.wTruncated && lastDrip?.cg === num(shot.endCg) ? lastDrip : null;
  return {
    observed: true,
    truncated: !!shot.wTruncated,
    dur,
    timeMax: Math.max(10, Math.ceil(dur / 10) * 10),
    firstDropS: drop > 0 ? drop : null,
    tareS: tare > 0 ? tare : null,
    segs,
    dripSegs,
    finalPoint,
    pts,
    held: heldPts,
    rawMaxW,
    maxW: Math.max(10, Math.ceil(rawMaxW / 10) * 10),
    flowSegs,
    dripFlowSegs,
    flowStart,
    flowCurve,
    maxFlow,
    flowMax: Math.max(0.5, Math.ceil(plotMaxFlow / 0.5) * 0.5),
  };
}
async function populateTimezoneOptions() {
  const select = $("timezoneId");
  if (!timezoneCatalogPromise)
    timezoneCatalogPromise = api("/api/v1/time/zones")
      .then((ids) => {
        if (!Array.isArray(ids) || !ids.includes("Etc/UTC")) throw Error();
        timezoneCatalog = ids;
        return ids;
      })
      .catch((error) => {
        timezoneCatalogPromise = null;
        throw error;
      });
  const ids = await timezoneCatalogPromise;
  if (!select || !select.isConnected || select.options.length > 1) return;
  const draft = uiState.dateTimeDirty ? select.value : uiState.savedTimezoneId;
  const fragment = document.createDocumentFragment();
  fragment.appendChild(new Option(__WEBUI_TEXT__("runtime.select_timezone"), ""));
  for (const id of ids) fragment.appendChild(new Option(id.replaceAll("_", " "), id));
  select.replaceChildren(fragment);
  if (ids.includes(draft)) select.value = draft;
  refreshTimezonePreview();
}

let timezoneCatalog = null,
  timezoneCatalogPromise = null;
let timezonePreviewSeq = 0,
  timezonePreviewAnchor = null,
  timezonePreviewPending = false,
  timezonePreviewLoad = null,
  autoInitPending = false,
  autoInitRetryAt = 0;
function browserTimezone() {
  try {
    return Intl.DateTimeFormat().resolvedOptions().timeZone || "";
  } catch {
    return "";
  }
}

function renderTimezonePreview() {
  const preview = $("timezonePreview"),
    a = timezonePreviewAnchor;
  if (!preview || !a || document.hidden || activeView !== "admin" || !diagnosticUnlocked) return;
  const elapsed = Math.max(0, Math.floor((performance.now() - a.at) / 1000));
  if (
    a.timezoneId !== $("timezoneId")?.value ||
    elapsed >= 30 ||
    (a.nextTransitionUtcSec && a.utcSec + elapsed >= a.nextTransitionUtcSec)
  ) {
    refreshTimezonePreview();
    return;
  }
  preview.textContent = sub(
    a.clockSource === "browser"
      ? __WEBUI_TEXT__("runtime.timezone_preview_browser")
      : __WEBUI_TEXT__("runtime.timezone_preview"),
    [formatWallTimeLocal(a.localSec + elapsed), formatTzLabel(a.offsetMinutes)],
  );
}

async function refreshTimezonePreview() {
  const select = $("timezoneId"),
    preview = $("timezonePreview");
  if (!select || !preview) return;
  const id = select.value,
    seq = ++timezonePreviewSeq;
  timezonePreviewAnchor = null;
  timezonePreviewPending = false;
  if (!id) {
    preview.textContent = __WEBUI_TEXT__("runtime.select_timezone");
    return;
  }
  preview.textContent = __WEBUI_TEXT__("runtime.timezone_preview_loading");
  if (!diagnosticUnlocked || document.hidden || activeView !== "admin") return;
  timezonePreviewPending = true;
  try {
    const result = await (timezonePreviewLoad = api("/api/v1/time/preview", {
      method: "POST",
      body: body({ timezoneId: id, browserUtcSec: Math.floor(Date.now() / 1000) }),
    }));
    if (
      seq !== timezonePreviewSeq ||
      select.value !== id ||
      !select.isConnected ||
      !diagnosticUnlocked
    )
      return;
    if (result.clockAvailable) {
      timezonePreviewAnchor = { ...result, at: performance.now() };
      renderTimezonePreview();
    } else preview.textContent = __WEBUI_TEXT__("runtime.timezone_preview_no_clock");
  } catch (error) {
    if (seq === timezonePreviewSeq)
      preview.textContent = formatCommandError(
        __WEBUI_TEXT__("runtime.timezone_preview_failed"),
        error,
      );
  } finally {
    if (seq === timezonePreviewSeq) timezonePreviewPending = false;
  }
}

function updateTimezoneControls() {
  const select = $("timezoneId");
  if (select) select.disabled = !controlsMutable || !!$("timezoneAutomatic")?.checked;
}
async function syncTimezone(c) {
  if (
    compatMode ||
    !c ||
    c.timezoneInitialized == null ||
    autoInitPending ||
    Date.now() < autoInitRetryAt ||
    !controlsMutable ||
    commandBusy ||
    (c.timezoneInitialized && (!c.timezoneAutomatic || uiState.dateTimeDirty))
  )
    return;
  const id = browserTimezone();
  if (!id || c.timezoneId === id) return;
  autoInitPending = true;
  try {
    await populateTimezoneOptions();
    if (
      !timezoneCatalog?.includes(id) ||
      !controlsMutable ||
      (c.timezoneInitialized && uiState.dateTimeDirty)
    )
      return;
    await command(
      "/api/v1/config",
      withBaseRev({
        timezoneId: id,
        [c.timezoneInitialized ? "timezoneDetected" : "timezoneAutoInit"]: true,
      }),
      1,
      "",
      "",
    );
  } catch {
    // A rejected zone waits a minute instead of retrying on every frame.
    autoInitRetryAt = Date.now() + 6e4;
  } finally {
    autoInitPending = false;
  }
}
// A shot's own preset graph, from its stored snapshot (never the live preset).
// Timer-only shots draw every cut segment off.
function shotRuleModel(r) {
  const timer = (r.shotType || "").toLowerCase() === "timer_only";
  return buildRuleChartModel({
    goalWeightG: r.goalG,
    fastBeforeS: r.fastBeforeS,
    slowAfterS: r.slowAfterS,
    bbwProtectionMs: r.delayS * 1e3,
    operationalWallMs: r.wallS * 1e3,
    fastRampS: r.fastRampS,
    slowRampS: r.slowRampS,
    fastCurve: r.fastCurve,
    slowCurve: r.slowCurve,
    fastCurveHardness: r.fastCurveHardness,
    slowCurveHardness: r.slowCurveHardness,
    fastExtractionGuardEnabled: !timer && r.extractionGuardEnabled,
    slowExtractionGuardEnabled: !timer && r.slowExtractionGuardEnabled,
    fastMarginG: r.fastMarginG,
    slowMarginG: r.slowMarginG,
    firstDropS: r.firstDropS,
    brewByWeight: !timer,
  });
}
let shotPresetObserver = null;
// One shared observer re-lays out preset graphs once they get a width; detached hosts drop out.
// A host that also draws to its height (the live view) records it in _h: iOS
// can settle a rotation in two steps, the width first and the height after it.
function observePresetHost(host) {
  shotPresetObserver ??= new ResizeObserver((entries) => {
    for (const e of entries) {
      if (!e.target.isConnected) shotPresetObserver.unobserve(e.target);
      else if (
        e.target.clientWidth !== e.target._w ||
        (e.target._h ?? e.target.clientHeight) !== e.target.clientHeight
      )
        // One host without a draw (a colourful hero spark, say) must not throw
        // here and skip every other host queued in the same batch.
        e.target._draw?.();
    }
  });
  shotPresetObserver.observe(host);
}
// Every filled chart fades vertically: its color at the top of the shape, gone at the base.
function fadeFill(id, color, top, base = 0) {
  return `<linearGradient id="${id}" x1="0" y1="0" x2="0" y2="1"><stop stop-color="${color}" stop-opacity="${top}"/><stop offset="1" stop-color="${color}" stop-opacity="${base}"/></linearGradient>`;
}
function setEmptyState(id, text) {
  const el = $(id);
  if (!el) return;
  el.textContent = text || "";
  el.hidden = !text;
}
function updateFirmwareFooter() {
  const fw = firmwareVersion || "—";
  const boot =
    bootId || uiState.shotHistory.bootId ? "#" + (bootId || uiState.shotHistory.bootId) : "—";
  const text = sub(__WEBUI_TEXT__("runtime.firmware_boot"), [fw, boot]);
  const el = $("firmwareFooter");
  if (el) el.textContent = text;
  const inactive = $("inactiveFirmware");
  if (inactive) inactive.textContent = text;
}
function resetNetworkAddressLoaded() {
  uiState.networkAddressLoaded = false;
}
// Record pages and the log name the device boot their frames came from.
function noteBootId(b) {
  bootId = b;
}
// A pointer drag on node: handlers.start(event) returns the gesture's
// context, move(event, ctx) and end(event, ctx) receive it.
function pointerDrag(node, handlers) {
  node.addEventListener("pointerdown", (event) => {
    if (event.pointerType === "mouse" && event.button !== 0) return;
    // Pointer capture would retarget the click of interactive children
    // (a sheet's header buttons) onto the drag node, swallowing it.
    if (event.target?.closest("button,a,input")) return;
    event.preventDefault();
    try {
      node.setPointerCapture(event.pointerId);
    } catch {
      /* synthetic pointers cannot be captured */
    }
    const ctx = handlers.start ? handlers.start(event) : {};
    const move = (ev) => handlers.move && handlers.move(ev, ctx);
    const end = (ev) => {
      node.removeEventListener("pointermove", move);
      node.removeEventListener("pointerup", end);
      node.removeEventListener("pointercancel", end);
      handlers.end && handlers.end(ev, ctx);
    };
    node.addEventListener("pointermove", move);
    node.addEventListener("pointerup", end);
    node.addEventListener("pointercancel", end);
  });
}
// Shows or hides a bottom sheet (components/sheet.css) and its backdrop. The
// page is pinned at its scroll offset while one is open, so an iOS drag inside
// the sheet cannot move it; closing restores the offset.
let sheetScroll = 0;
function showSheet(sheet, backdrop, on) {
  const body = document.body,
    wasOpen = body.classList.contains("sheetOpen");
  if (on && !wasOpen) {
    sheetScroll = globalThis.scrollY || 0;
    body.style.top = -sheetScroll + "px";
  }
  sheet.inert = backdrop.inert = !on;
  sheet.classList.toggle("open", on);
  backdrop.classList.toggle("show", on);
  body.classList.toggle("sheetOpen", on);
  if (!on && wasOpen) {
    body.style.top = "";
    globalThis.scrollTo?.(0, sheetScroll);
  }
}
// Dragging a sheet's grips down follows the finger; past 90 px the sheet
// slides away and dismiss() runs, short of it the sheet springs back.
function sheetGrip(sheet, grips, dismiss) {
  const handlers = {
    start: (e) => {
      sheet.classList.add("nodrag");
      return { y: e.clientY, dy: 0 };
    },
    move: (e, ctx) => {
      ctx.dy = Math.max(0, e.clientY - ctx.y);
      sheet.style.transform = "translateY(" + ctx.dy + "px)";
    },
    end: (e, ctx) => {
      sheet.classList.remove("nodrag");
      if (ctx.dy > 90) {
        sheet.style.transition = "transform .3s ease-in";
        sheet.style.transform = "translateY(105%)";
        setTimeout(() => {
          sheet.style.transition = "";
          sheet.style.transform = "";
          dismiss();
        }, 290);
      } else sheet.style.transform = "";
    },
  };
  for (const grip of grips) pointerDrag(grip, handlers);
}
// Below 700 px menus, details and dialogs rise from the screen's bottom edge.
const narrowSheet = () => matchMedia("(width < 700px)").matches;
// The page's one bottom sheet for menus and details on phones, built on first
// use. openPageSheet() closes the previous owner and hands the new one an
// empty head and body; every way of closing runs that owner's done(focus).
let pageSheet = null,
  pageSheetDone = null;
function openPageSheet(label, done) {
  if (!pageSheet) {
    const backdrop = document.createElement("div"),
      box = document.createElement("section");
    backdrop.className = "sheetBackdrop";
    box.className = "sheet pageSheet";
    box.setAttribute("role", "dialog");
    box.setAttribute("aria-modal", "true");
    box.tabIndex = -1;
    box.innerHTML =
      '<div class="sheetGrab"><i aria-hidden="true"></i><p class="sheetHead"></p></div><div class="sheetBody"></div>';
    backdrop.inert = box.inert = true;
    document.body.append(backdrop, box);
    box.getBoundingClientRect(); // laid out closed, so the first open slides in
    pageSheet = {
      box,
      backdrop,
      grab: box.firstChild,
      head: box.querySelector(".sheetHead"),
      body: box.lastChild,
    };
    sheetGrip(box, [pageSheet.grab], () => closePageSheet(true));
    backdrop.onclick = () => closePageSheet(true);
    box.addEventListener("keydown", (e) => {
      if (e.key !== "Escape") return;
      e.preventDefault();
      closePageSheet(true);
    });
    // Modal: focus that leaves the open sheet returns to it.
    box.addEventListener("focusout", (e) => {
      if (pageSheetDone && e.relatedTarget && !box.contains(e.relatedTarget)) box.focus();
    });
  }
  closePageSheet();
  const s = pageSheet;
  s.grab.querySelector(":scope > button")?.remove();
  s.head.replaceChildren();
  // A new body each time: a handler the last owner set on its own must not
  // read this one's inputs (a window size taken for a list filter).
  const body = Object.assign(document.createElement("div"), { className: "sheetBody" });
  s.body.replaceWith(body);
  s.body = body;
  s.box.setAttribute("aria-label", label);
  pageSheetDone = done;
  showSheet(s.box, s.backdrop, true);
  s.box.focus();
  return s;
}
function closePageSheet(focus) {
  const done = pageSheetDone;
  if (!done) return;
  pageSheetDone = null;
  showSheet(pageSheet.box, pageSheet.backdrop, false);
  done(focus);
}
// A list's filter menu on the shared popup: checkbox groups under a
// Reset header. An empty group does not restrict and the button carries the
// selected count. onChange(selection) re-filters the list (Shots and History
// re-subscribe, the log filters the lines it holds); groups() returns
// [{key, label?, options: [[value, text, iconHtml?, hint?]]}] and is read on every
// open, so the options follow the data. In the phone sheet, Reset sits beside
// a head that reads matches(), the list's count, refreshed with the list.
// Returns the menu's Reset, which the view also runs when the firmware rejects
// a list subscription.
function createFilterMenu(buttonId, title, groups, onChange, matches) {
  const sel = {};
  let panel = null;
  const count = () => Object.values(sel).reduce((n, s) => n + s.size, 0);
  const sync = () => {
    const b = $(buttonId),
      n = count(),
      chip = b?.querySelector(".histFilterCount");
    if (!b) return;
    b.setAttribute("aria-pressed", !!n);
    b.classList.toggle("btnFilterOn", !!n);
    if (chip) Object.assign(chip, { textContent: n, hidden: !n });
  };
  const changed = () => {
    if (panel)
      for (const box of panel.querySelectorAll("input"))
        box.checked = !!sel[box.name]?.has(box.value);
    sync();
    refreshMenuSheet();
    onChange(Object.fromEntries(Object.entries(sel).map(([k, s]) => [k, [...s]])));
  };
  const clear = () => {
    for (const k in sel) sel[k].clear();
    changed();
  };
  const popup = createPopup(title, (p, ui) => {
    const reset = document.createElement("button");
    panel = p;
    reset.type = "button";
    reset.className = "histFilterReset";
    reset.textContent = __WEBUI_TEXT__("history.filter_reset");
    reset.onclick = clear;
    if (ui.sheet) {
      ui.aside(reset);
      ui.refresh = () => {
        ui.head(matches());
        reset.disabled = !count();
      };
    } else {
      const head = document.createElement("div");
      head.className = "histFilterHead";
      head.append(Object.assign(document.createElement("span"), { textContent: title }), reset);
      p.append(head);
    }
    for (const g of groups()) {
      if (g.label)
        p.append(
          Object.assign(document.createElement("div"), {
            className: "histFilterGroup",
            textContent: g.label,
          }),
        );
      for (const [value, text, icon, hint] of g.options) {
        const item = document.createElement("label"),
          box = document.createElement("input");
        item.className = "histFilterItem";
        box.type = "checkbox";
        box.name = g.key;
        box.value = value;
        box.checked = !!sel[g.key]?.has(box.value);
        box.setAttribute("role", "menuitemcheckbox");
        item.append(box);
        if (icon != null) {
          const i = document.createElement("span");
          i.className = "histFilterIcon";
          i.setAttribute("aria-hidden", "true");
          i.innerHTML = icon;
          item.append(i);
        }
        const name = Object.assign(document.createElement("span"), { textContent: text });
        if (hint) {
          name.className = "menuText";
          name.innerHTML = "<b></b><small></small>";
          name.firstChild.textContent = text;
          name.lastChild.textContent = hint;
        }
        item.append(name);
        p.append(item);
      }
    }
    // Picks are the shown boxes, so a stale one never filters unseen.
    const pick = () => {
      for (const k in sel) sel[k].clear();
      for (const b of p.querySelectorAll(":checked")) (sel[b.name] ??= new Set()).add(b.value);
    };
    p.onchange = () => (pick(), changed());
    const n = count();
    pick();
    ui.refresh?.();
    count() < n && changed();
  });
  $(buttonId).onclick = () => popup.open($(buttonId));
  sync();
  return clear;
}
// Below 700 px these menus rise in the runtime's page sheet; wider,
// each anchors to its trigger. sheetMenu is the open sheet's {close, ui}.
let sheetMenu = null;
// The open sheet's head follows its list: the views call this as they render.
const refreshMenuSheet = () => sheetMenu?.ui.refresh?.();
// Leaving the page closes an open sheet, which would otherwise cover the next.
const closeMenuSheet = () => sheetMenu?.close();
// The popup shared by the filter and action menus, built by fill(host, ui,
// ...args) on every open. In the sheet, ui.sheet is set, ui.head() and
// ui.aside() fill its head, and ui.ask() swaps in a confirmation; the head
// starts as the trigger's data-sheet-head after a data-sheet-tag pill. The
// panel sits below its trigger (above when that fits better). Either closes
// by Escape or crossing the breakpoint; the panel also by a second click on
// the trigger, a click elsewhere or its trigger leaving the page, the sheet
// by a drag down or a tap outside.
function createPopup(label, fill) {
  const narrow = matchMedia("(width < 700px)");
  let panel = null,
    anchor = null,
    mode = "";
  const place = () => {
    const r = anchor.getBoundingClientRect(),
      below = innerHeight - r.bottom;
    panel.style.top =
      Math.max(
        8,
        Math.min(
          below >= panel.offsetHeight || below >= r.top
            ? r.bottom + 8
            : r.top - panel.offsetHeight - 8,
          innerHeight - panel.offsetHeight - 8,
        ),
      ) + "px";
    panel.style.left =
      Math.min(
        Math.max(8, r.left + r.width / 2 - panel.offsetWidth / 2),
        innerWidth - panel.offsetWidth - 8,
      ) + "px";
  };
  const done = (focus) => {
    mode = "";
    sheetMenu = null;
    anchor.setAttribute("aria-expanded", "false");
    if (focus) anchor.focus();
  };
  const close = (focus) => {
    if (mode === "sheet") return closePageSheet(focus);
    if (!mode) return;
    panel.hidden = true;
    done(focus);
  };
  const openSheet = (...args) => {
    const s = openPageSheet(label, done),
      d = anchor.dataset,
      ui = {
        sheet: true,
        head: (...nodes) => s.head.replaceChildren(...nodes),
        aside: (node) => s.grab.append(node),
        ask: (text, ok, run) => {
          const step = document.createElement("div"),
            yes = document.createElement("button"),
            no = document.createElement("button");
          step.className = "sheetAsk";
          step.append(Object.assign(document.createElement("p"), { textContent: text }), yes, no);
          yes.type = no.type = "button";
          yes.className = "sheetYes";
          yes.textContent = ok;
          no.textContent = __WEBUI_TEXT__("shell.cancel");
          yes.onclick = () => (close(), run());
          no.onclick = () => close(true);
          s.body.removeAttribute("role");
          s.body.replaceChildren(step);
          no.focus();
        },
      };
    const tag = d.sheetTag && document.createElement("span");
    if (tag) Object.assign(tag, { className: "sheetTag", textContent: d.sheetTag });
    tag?.classList.toggle("muted", !!d.sheetTagMuted);
    ui.head(...(tag ? [tag, " "] : []), d.sheetHead || "");
    s.body.setAttribute("role", "menu");
    s.body.setAttribute("aria-label", label);
    fill(s.body, ui, ...args);
    mode = "sheet";
    sheetMenu = { close, ui };
  };
  const open = (trigger, ...args) => {
    const again = mode && anchor === trigger;
    close();
    if (again) return;
    anchor = trigger;
    anchor.setAttribute("aria-expanded", "true");
    if (narrow.matches) return openSheet(...args);
    panel?.remove();
    panel = document.createElement("div");
    panel.className = "histFilterPanel";
    panel.setAttribute("role", "menu");
    panel.setAttribute("aria-label", label);
    fill(panel, {}, ...args);
    document.body.append(panel);
    mode = "panel";
    place();
    // Focus the panel host, not an item: an item focused by script matches
    // :focus-visible after any keyboard use, ringing a pointer-opened menu.
    panel.tabIndex = -1;
    panel.focus();
  };
  document.addEventListener("click", (e) => {
    if (mode === "panel" && !panel.contains(e.target) && !anchor.contains(e.target)) close();
  });
  document.addEventListener("keydown", (e) => e.key === "Escape" && close(true));
  const reposition = () => mode === "panel" && (anchor.isConnected ? place() : close());
  window.addEventListener("scroll", reposition, { passive: true });
  window.addEventListener("resize", reposition, { passive: true });
  narrow.addEventListener("change", () => close());
  return { open, close };
}
// A modal <dialog> that rises as a bottom sheet on phones, set up on its first
// opening: its grab handle drags it closed, a tap outside closes it unless it
// must be answered (keep), and it rides on the on-screen keyboard.
function sheetDialog(d, keep = false) {
  if (d.dataset.sheet) return d;
  d.dataset.sheet = 1;
  sheetGrip(d, [d.querySelector(".sheetGrab")], () => d.close());
  if (!keep)
    d.addEventListener("click", (e) => {
      const r = d.getBoundingClientRect();
      if (e.target === d && narrowSheet() && e.clientY < r.top) d.close();
    });
  const vv = window.visualViewport;
  vv?.addEventListener("resize", () => {
    d.style.bottom =
      d.open && narrowSheet() ? Math.max(0, innerHeight - vv.height - vv.offsetTop) + "px" : "";
  });
  return d;
}
// Opens a modal focused on itself: showModal would focus its first control,
// and the browser draws the keyboard focus ring on it the moment it opens.
// Tab still reaches every control, with its ring.
function openModal(d) {
  d.tabIndex = -1;
  d.showModal();
  d.focus();
}
// Arms a bar-top sentinel so the sticky toolbar after it carries the popup
// shadow only while detached from its in-flow slot. Re-armed when the
// --hdr breakpoint flips or the header's height changes, so the trigger keeps
// matching the sticky offset.
function armStickyBar(id) {
  const s = $(id),
    bar = s && s.nextElementSibling;
  if (!bar || s.dataset.armed) return;
  s.dataset.armed = 1;
  let io;
  const arm = () => {
    io?.disconnect();
    // The bar's own offset, resolved to px: IO rootMargin accepts only px/%.
    const top = parseFloat(getComputedStyle(bar).top) || 0;
    io = new IntersectionObserver(
      (es) => es.forEach((e) => bar.classList.toggle("isStuck", !e.isIntersecting)),
      // Bare unitless zeros are rejected here too; every value needs a unit.
      { rootMargin: "-" + top + "px 0px 0px 0px" },
    );
    io.observe(s);
  };
  arm();
  stickyArms.push(arm);
  window.matchMedia("(min-width: 700px)").addEventListener("change", arm);
}
// One save path for every download: the anchor joins the document for the
// click, and the object URL outlives it so a slow browser finishes reading.
function saveFile(blob, name) {
  const a = document.createElement("a"),
    url = URL.createObjectURL(blob);
  a.href = url;
  a.download = name;
  document.body.append(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 6e4);
}
// Diagnostic and Home's recording card: a running recording downloads too.
let scaleProfileBusy = false;
async function downloadScaleProfile() {
  if (scaleProfileBusy) return false;
  scaleProfileBusy = true;
  message(__WEBUI_TEXT__("runtime.scale_profile_downloading"));
  let ok = false;
  try {
    const text = await apiBinary("/api/v1/diagnostic/scale-profile/download");
    saveFile(new Blob([text], { type: "text/plain" }), "openbrewbyweight-scale-profile.txt");
    message(__WEBUI_TEXT__("diagnostic.ok"), "ok");
    ok = true;
  } catch (e) {
    message(formatCommandError(__WEBUI_TEXT__("diagnostic.profile_download_failed"), e), "error");
  }
  scaleProfileBusy = false;
  return ok;
}
function scaleDisplayName(sc) {
  const fr = (sc && sc.preferredFriendlyName && String(sc.preferredFriendlyName).trim()) || "";
  if (fr) return fr;
  return (sc && sc.preferredName && String(sc.preferredName).trim()) || "";
}
let scaleRename = { mac: "", current: "" };
function updateScaleRenameUi(wrapId, mac, current) {
  const w = $(wrapId);
  if (!w) return;
  scaleRename = { mac, current };
  w.classList.toggle("hidden", !mac);
  const a = w.querySelector("a");
  if (a) {
    const dis = !mac || !controlsMutable;
    a.classList.toggle("fieldOff", dis);
    a.setAttribute("aria-disabled", dis ? "true" : "false");
  }
}
function validScaleFriendlyNameClient(v) {
  const t = String(v || "").trim();
  if (!t || t.length > 30) return false;
  if (t[0] === "-" || t[t.length - 1] === "-") return false;
  return /^[A-Za-z0-9 -]+$/.test(t);
}
async function renameScale() {
  if (!scaleRename.mac) return;
  const raw = prompt(__WEBUI_TEXT__("runtime.scale_rename_prompt"), scaleRename.current);
  if (raw === null) return;
  const name = String(raw).trim();
  if (name && !validScaleFriendlyNameClient(name)) {
    message(__WEBUI_TEXT__("runtime.scale_rename_invalid"), "error");
    return;
  }
  return command(
    "/api/v1/scale/friendly-name",
    { mac: scaleRename.mac, name },
    false,
    __WEBUI_TEXT__("runtime.scale_rename_saved"),
    __WEBUI_TEXT__("runtime.scale_rename_failed"),
  );
}
function formatPreferredScale(s) {
  const pauseMs = (s.scale && s.scale.macCachePauseRemainingMs) || 0;
  if (pauseMs > 0)
    return sub(__WEBUI_TEXT__("runtime.waiting_to_look_for_a_scale"), [Math.ceil(pauseMs / 1000)]);
  const name = scaleDisplayName(s.scale);
  if (name) return name;
  if (s.scale?.preferredMac) return __WEBUI_TEXT__("runtime.unknown_2");
  const mode = s.config && s.config.scaleMacCacheMode;
  return mode === "only" || mode === "prefer"
    ? __WEBUI_TEXT__("runtime.first_detected")
    : __WEBUI_TEXT__("runtime.none");
}
function formatScaleWeight(s) {
  if (!s.scale) return "—";
  const w =
    typeof s.scale.observedWeightG === "number"
      ? s.scale.observedWeightG
      : typeof s.scale.currentWeightG === "number"
        ? s.scale.currentWeightG
        : null;
  return w === null ? "—" : withUnit(fixed(w), UNIT.g);
}
function formatScaleStatus(s) {
  const sc = s.scale || {};
  return sc.available
    ? {
        STALE: __WEBUI_TEXT__("runtime.scale_not_updating"),
        NO_SAMPLE: __WEBUI_TEXT__("runtime.scale_no_reading"),
        OVERLOAD: __WEBUI_TEXT__("runtime.overload"),
        ANOMALOUS: __WEBUI_TEXT__("runtime.anomalous"),
      }[sc.streamState] || __WEBUI_TEXT__("runtime.connected")
    : __WEBUI_TEXT__("runtime.disconnected");
}
function formatMachineState(s) {
  return (
    {
      IDLE: __WEBUI_TEXT__("runtime.idle"),
      RUNNING_UNCONFIRMED: __WEBUI_TEXT__("runtime.group_starting"),
      RUNNING: __WEBUI_TEXT__("runtime.group_running"),
      IDLE_UNCONFIRMED: __WEBUI_TEXT__("runtime.group_stopping"),
      UNKNOWN: __WEBUI_TEXT__("runtime.unknown_4"),
    }[s.machineState] || __WEBUI_TEXT__("runtime.unknown_4")
  );
}
function clearCupWeights() {
  ["cupWeight", "dCupWeight", "idleTareStatus", "cupAccessory"].forEach((id) => {
    const el = $(id);
    if (el) el.textContent = "—";
  });
}
function formatCupWeight(s) {
  const c = s.cupPresence || {},
    sc = s.scale || {};
  return !sc.available || sc.streamState !== "FRESH"
    ? "—"
    : c.present === false
      ? __WEBUI_TEXT__("runtime.absent")
      : c.present && c.weightValid === true && Number.isFinite(c.weightG)
        ? "≈ " + withUnit(fixed(c.weightG), UNIT.g)
        : "—";
}
function formatCupAccessory(s) {
  const c = s.cupPresence || {};
  return s.scale?.available && s.scale.streamState === "FRESH"
    ? c.accessory === "present" && typeof c.accessoryG === "number"
      ? withUnit(fixed(c.accessoryG), UNIT.g)
      : {
          off: __WEBUI_TEXT__("runtime.off_2"),
          absent: __WEBUI_TEXT__("runtime.none"),
          settling: __WEBUI_TEXT__("runtime.accessory_settling"),
          not_tracked: __WEBUI_TEXT__("runtime.accessory_not_tracked"),
        }[c.accessory] || __WEBUI_TEXT__("runtime.unknown_4")
    : __WEBUI_TEXT__("runtime.unknown_4");
}
function formatCupState(s) {
  if (!s.scale?.available) return __WEBUI_TEXT__("runtime.unknown_4");
  const c = s.cupPresence || {},
    k = s.config || {},
    required = k.cupProtectionEnabled && k.requireCupToStart && k.brewByWeight !== false;
  return c.state === "PRESENT" || c.present
    ? __WEBUI_TEXT__("runtime.present")
    : required
      ? __WEBUI_TEXT__("runtime.absent_cup_required")
      : __WEBUI_TEXT__("runtime.absent");
}
function formatIdleTare(s) {
  const t = (s.cupPresence || {}).idleTare,
    d = (s.cupPresence || {}).anchorDeltaG,
    w = (s.cupPresence || {}).anchorWaitS,
    sc = s.scale || {};
  if (!t) return "—";
  if (t === "disabled") return __WEBUI_TEXT__("runtime.off_2");
  if (!sc.available || sc.streamState !== "FRESH") return formatScaleStatus(s);
  if (t === "empty" && typeof d === "number" && Math.abs(d) >= 0.5)
    return sub(
      w >= 1
        ? d > 0
          ? __WEBUI_TEXT__("runtime.idle_tare_empty_above_for")
          : __WEBUI_TEXT__("runtime.idle_tare_empty_below_for")
        : d > 0
          ? __WEBUI_TEXT__("runtime.idle_tare_empty_above")
          : __WEBUI_TEXT__("runtime.idle_tare_empty_below"),
      [fixed(Math.abs(d)), w],
    );
  return (
    {
      pending: __WEBUI_TEXT__("runtime.idle_tare_pending"),
      machine_not_off: __WEBUI_TEXT__("runtime.idle_tare_machine_off"),
      uncertain: __WEBUI_TEXT__("runtime.idle_tare_reference"),
      retry: __WEBUI_TEXT__("runtime.idle_tare_retry"),
      tared: __WEBUI_TEXT__("runtime.idle_tare_tared"),
      remove: __WEBUI_TEXT__("runtime.idle_tare_remove"),
      ready: __WEBUI_TEXT__("runtime.idle_tare_ready"),
      empty: __WEBUI_TEXT__("runtime.idle_tare_empty"),
    }[t] || __WEBUI_TEXT__("runtime.idle_tare_unavailable")
  );
}
// A present cup the idle tare left untared: lifting and replacing it tares it.
function cupNeedsRetare(s) {
  const t = s.cupPresence?.idleTare;
  return (
    !!s.scale?.available && s.scale.streamState === "FRESH" && (t === "remove" || t === "retry")
  );
}
function formatScaleTimer(s) {
  if (!s.scale || typeof s.scale.timerMs !== "number") return "—";
  const totalTenths = Math.floor(Math.max(0, s.scale.timerMs) / 100);
  return (
    Math.floor(totalTenths / 600) +
    ":" +
    pad2(Math.floor(totalTenths / 10) % 60) +
    "." +
    (totalTenths % 10)
  );
}
function clearFieldErrors() {
  // Only the generated messages go: Setup's static error lines share the class.
  document.querySelectorAll("small.fieldError").forEach((e) => e.remove());
  document.querySelectorAll(".invalid").forEach((e) => {
    e.classList.remove("invalid");
    // Red marks can share the input with live yellow warnings; keep their
    // aria pairing instead of wiping it with the red one.
    refreshFieldAria(e);
  });
}
function markFieldError(el, msg) {
  el.classList.add("invalid");
  el.setAttribute("aria-invalid", "true");
  const s = document.createElement("small");
  s.className = "fieldError";
  s.id = "fieldErr" + ++fieldErrSeq;
  s.textContent = msg;
  (el.closest("label") || el.parentElement).appendChild(s);
  const prev = el.getAttribute("aria-describedby");
  el.setAttribute("aria-describedby", (prev ? prev + " " : "") + s.id);
  let d = el.closest("details");
  while (d) {
    d.open = true;
    d = d.parentElement && d.parentElement.closest("details");
  }
}
let fieldErrSeq = 0;
function focusField(el) {
  try {
    el.focus({ preventScroll: true });
  } catch {
    // Browsers without focus options still scroll the field into view below.
  }
  el.scrollIntoView({ block: "center" });
}
function showFieldError(id, msg) {
  clearFieldErrors();
  const el = $(id);
  if (el) {
    markFieldError(el, msg);
    focusField(el);
  }
  message(msg, "error");
}
// Multi-field brew validation report: every offending field is marked with its
// own messages and the first one gets focus. Away from the Settings view (the
// Home quick-weight sheet saves through the same validator) the settings DOM
// is not visible, so the messages surface through the error banner instead.
function showFieldErrors(list) {
  clearFieldErrors();
  const text = list.map((e) => e.msg).join(" ");
  if (activeView !== "settings") {
    message(text, "error");
    return;
  }
  let focused = false;
  for (const { id, msg } of list) {
    const el = $(id);
    if (!el) continue;
    markFieldError(el, msg);
    if (!focused) {
      focusField(el);
      focused = true;
    }
  }
  message(text, "error");
}
// Top messages open or close their measured box while they fade, on one shared
// duration. The space leads on entry and trails on exit so the fade stays visible.
const REVEAL_BOX = [
  "height",
  "minHeight",
  "paddingTop",
  "paddingBottom",
  "borderTopWidth",
  "borderBottomWidth",
  "marginTop",
  "marginBottom",
];
function reveal(el, show, done) {
  if (!el) return;
  const run = el.getAnimations().find((a) => a.id.startsWith("reveal"));
  if ((run ? run.id === "reveal-in" : !el.hidden) === show) return run || done?.();
  if (window.matchMedia?.("(prefers-reduced-motion: reduce)")?.matches) {
    el.hidden = !show;
    return done?.();
  }
  const box = (c) => Object.fromEntries(REVEAL_BOX.map((k) => [k, c ? c[k] : "0px"])),
    cs = getComputedStyle(el),
    from = el.hidden ? box() : box(cs),
    fade = [{ opacity: el.hidden ? 0 : cs.opacity }, { opacity: +show }];
  el.getAnimations().forEach((a) => a.id.startsWith("reveal") && a.cancel());
  el.hidden = false;
  el.style.overflow = "hidden";
  const t = show
      ? [250, "cubic-bezier(.2,0,0,1)", "cubic-bezier(.7,0,.3,1)"]
      : [250, "cubic-bezier(.4,0,1,1)", "cubic-bezier(0,0,.2,1)"],
    id = show ? "reveal-in" : "reveal-out";
  el.animate(fade, { duration: t[0], easing: t[2], id });
  el.animate([from, show ? box(getComputedStyle(el)) : box()], {
    duration: t[0],
    easing: t[1],
    id,
  }).onfinish = () => {
    el.style.overflow = "";
    el.hidden = !show;
    done?.();
  };
}
function clearMessage() {
  clearTimeout(messageTimer);
  messageTimer = 0;
  const e = $("message");
  reveal(e, false, () => {
    const t = $("messageText");
    if (t) t.textContent = "";
    e.className = "";
  });
}
function message(text, kind = "") {
  if (kind === "error") hideHomeBoot();
  if (!text) return clearMessage();
  clearTimeout(messageTimer);
  messageTimer = 0;
  const e = $("message");
  if (!e) return;
  // The live region takes its politeness before the text changes, so screen
  // readers announce the new message with it.
  e.setAttribute("role", kind === "error" ? "alert" : "status");
  e.setAttribute("aria-live", kind === "error" ? "assertive" : "polite");
  const t = $("messageText");
  if (t) t.textContent = text;
  else e.textContent = text;
  e.className = kind;
  reveal(e, true);
  if (kind === "error") e.scrollIntoView({ block: "nearest" });
  const ms =
    kind === "ok"
      ? 5e3
      : kind === "warn" && !e.querySelector("button:not(#messageClose)")
        ? 15e3
        : 0;
  if (ms) messageTimer = setTimeout(clearMessage, ms);
}
// One locale key per stable API error-reason code (docs/INTEGRATION_API.md):
// the code the controller reports, the sentence it owns. Unknown codes fall
// through errorText() to the server's own message prose.
const errorReasonTexts = {
  ACCESS_PAIRING_BUSY: __WEBUI_TEXT__("err.access_pairing_busy"),
  ACTION_FIELD_INVALID: __WEBUI_TEXT__("err.action_field_invalid"),
  ACTIVATION_HISTORY_CLEAR_FAILED: __WEBUI_TEXT__("err.activation_history_clear_failed"),
  ACTIVATION_HISTORY_CLEAR_NOT_CONFIRMED: __WEBUI_TEXT__(
    "err.activation_history_clear_not_confirmed",
  ),
  ACTIVATION_HISTORY_CLEAR_REQUIRES_IDLE: __WEBUI_TEXT__(
    "err.activation_history_clear_requires_idle",
  ),
  ADMIN_LOCKED: __WEBUI_TEXT__("err.admin_locked"),
  ADMIN_UNLOCK_COOLDOWN: __WEBUI_TEXT__("err.admin_unlock_cooldown"),
  ALREADY_PAIRED: __WEBUI_TEXT__("err.already_paired"),
  ARCH_MISMATCH: __WEBUI_TEXT__("err.arch_mismatch"),
  AUDIT_ERASE_FAILED: __WEBUI_TEXT__("err.audit_erase_failed"),
  AUDIT_EXPORT_UNAVAILABLE: __WEBUI_TEXT__("err.audit_export_unavailable"),
  AUDIT_LOG_CLEAR_REQUIRES_READY: __WEBUI_TEXT__("err.audit_log_clear_requires_ready"),
  AUDIT_LOG_DELETE_NOT_CONFIRMED: __WEBUI_TEXT__("err.audit_log_delete_not_confirmed"),
  AUDIT_VERBOSE_UNAVAILABLE: __WEBUI_TEXT__("err.audit_verbose_unavailable"),
  AUTH_COOLDOWN: __WEBUI_TEXT__("err.auth_cooldown"),
  AUTH_FIELDS_INVALID: __WEBUI_TEXT__("err.auth_fields_invalid"),
  AUTH_NOT_REQUIRED: __WEBUI_TEXT__("err.auth_not_required"),
  AUTH_REQUIRED: __WEBUI_TEXT__("err.auth_required"),
  BAD_IMAGE: __WEBUI_TEXT__("err.bad_image"),
  BAD_LENGTH: __WEBUI_TEXT__("err.bad_length"),
  BBW_ALGORITHM_INVALID: __WEBUI_TEXT__("err.bbw_algorithm_invalid"),
  BBW_ALPHA_BASELINE_INVALID: __WEBUI_TEXT__("err.bbw_alpha_baseline_invalid"),
  BBW_LEARNING_READ_ONLY: __WEBUI_TEXT__("err.bbw_learning_read_only"),
  BOUNDED_JSON_REQUIRED: __WEBUI_TEXT__("err.bounded_json_required"),
  BULLSEYE_MELODY_TUNE_REQUIRED: __WEBUI_TEXT__("err.bullseye_melody_tune_required"),
  BULLSEYE_RTTTL_INVALID: __WEBUI_TEXT__("err.bullseye_rtttl_invalid"),
  BULLSEYE_STAGE_BUSY: __WEBUI_TEXT__("err.bullseye_stage_busy"),
  BULLSEYE_TEST_BUSY: __WEBUI_TEXT__("err.bullseye_test_busy"),
  BULLSEYE_TEST_REQUEST_REQUIRED: __WEBUI_TEXT__("err.bullseye_test_request_required"),
  BULLSEYE_TEST_REQUIRES_READY: __WEBUI_TEXT__("err.bullseye_test_requires_ready"),
  BUSY: __WEBUI_TEXT__("err.busy"),
  CALIBRATION_LOCKED_ACTIVE_CYCLE: __WEBUI_TEXT__("err.calibration_locked_active_cycle"),
  CALIBRATION_RESET_BUSY: __WEBUI_TEXT__("err.calibration_reset_busy"),
  CLOCK_SYNC_REQUIRES_IDLE: __WEBUI_TEXT__("err.clock_sync_requires_idle"),
  COMMIT_FAILED: __WEBUI_TEXT__("err.commit_failed"),
  COMPANION_AUTH: __WEBUI_TEXT__("err.companion_auth"),
  COMPANION_BUSY: __WEBUI_TEXT__("err.companion_busy"),
  COMPANION_CODE: __WEBUI_TEXT__("err.companion_code"),
  COMPANION_CODE_DENIED: __WEBUI_TEXT__("err.companion_code_denied"),
  COMPANION_CODE_MISMATCH: __WEBUI_TEXT__("err.companion_code_mismatch"),
  COMPANION_FORGOTTEN: __WEBUI_TEXT__("err.companion_forgotten"),
  COMPANION_ID_INVALID: __WEBUI_TEXT__("err.companion_id_invalid"),
  COMPANION_IGNORED: __WEBUI_TEXT__("err.companion_ignored"),
  COMPANION_MEMORY: __WEBUI_TEXT__("err.companion_memory"),
  COMPANION_NOT_PAIRED: __WEBUI_TEXT__("err.companion_not_paired"),
  COMPANION_NOT_PAIRED_WITH_PEER: __WEBUI_TEXT__("err.companion_not_paired_with_peer"),
  COMPANION_PEER: __WEBUI_TEXT__("err.companion_peer"),
  CONFIG_BBW_RETARE_RELATION: __WEBUI_TEXT__("err.config_bbw_retare_relation"),
  CONFIG_BOOKOO_VOLUME_RANGE: __WEBUI_TEXT__("err.config_bookoo_volume_range"),
  CONFIG_COMBINED_TARE_REQUIRES_AUTOTARE: __WEBUI_TEXT__(
    "err.config_combined_tare_requires_autotare",
  ),
  CONFIG_FAST_BEFORE_RULES: __WEBUI_TEXT__("err.config_fast_before_rules"),
  CONFIG_FAST_MARGIN_RULES: __WEBUI_TEXT__("err.config_fast_margin_rules"),
  CONFIG_FAST_RAMP_STEPS: __WEBUI_TEXT__("err.config_fast_ramp_steps"),
  CONFIG_FIELDS_INVALID: __WEBUI_TEXT__("err.config_fields_invalid"),
  CONFIG_INVALID: __WEBUI_TEXT__("err.config_invalid"),
  CONFIG_LOCKED_DURING_ACTIVE_CYCLE: __WEBUI_TEXT__("err.config_locked_during_active_cycle"),
  CONFIG_NTP_CUSTOM_INVALID: __WEBUI_TEXT__("err.config_ntp_custom_invalid"),
  CONFIG_PADDLE_REMINDER_RELATION: __WEBUI_TEXT__("err.config_paddle_reminder_relation"),
  CONFIG_PATCH_EMPTY: __WEBUI_TEXT__("err.config_patch_empty"),
  CONFIG_RETARE_STABILITY_RELATION: __WEBUI_TEXT__("err.config_retare_stability_relation"),
  CONFIG_REVISION_STALE: __WEBUI_TEXT__("err.config_revision_stale"),
  CONFIG_DRIP_WAIT_RELATION: __WEBUI_TEXT__("err.config_drip_wait_relation"),
  CONFIG_SCALE_LOSS_WINDOW: __WEBUI_TEXT__("err.config_scale_loss_window"),
  CONFIG_SHOT_REACT_TIMEOUT_RANGE: __WEBUI_TEXT__("err.config_shot_react_timeout_range"),
  CONFIG_SLOW_AFTER_RULES: __WEBUI_TEXT__("err.config_slow_after_rules"),
  CONFIG_SLOW_MARGIN_RULES: __WEBUI_TEXT__("err.config_slow_margin_rules"),
  CONFIG_SLOW_RAMP_STEPS: __WEBUI_TEXT__("err.config_slow_ramp_steps"),
  CONFIG_TIMING_RELATION: __WEBUI_TEXT__("err.config_timing_relation"),
  CONFIG_WEIGHT_OFFSET_INTERNAL: __WEBUI_TEXT__("err.config_weight_offset_internal"),
  CONFIRMATION_REQUIRED: __WEBUI_TEXT__("err.confirmation_required"),
  CONTROLLER_AUTH_NOT_REQUIRED: __WEBUI_TEXT__("err.controller_auth_not_required"),
  CONTROL_QUEUE_FULL: __WEBUI_TEXT__("err.control_queue_full"),
  CONTROL_STATE_CONFLICT: __WEBUI_TEXT__("err.control_state_conflict"),
  CORRELATION_ID_INVALID: __WEBUI_TEXT__("err.correlation_id_invalid"),
  CRASH_CLEAR_REQUIRES_READY: __WEBUI_TEXT__("err.crash_clear_requires_ready"),
  CRASH_DELETE_NOT_CONFIRMED: __WEBUI_TEXT__("err.crash_delete_not_confirmed"),
  CRASH_ERASE_FAILED: __WEBUI_TEXT__("err.crash_erase_failed"),
  CRASH_TEST_ARCHIVE_UNAVAILABLE: __WEBUI_TEXT__("err.crash_test_archive_unavailable"),
  CRASH_TEST_NOT_CONFIRMED: __WEBUI_TEXT__("err.crash_test_not_confirmed"),
  CRASH_TEST_PENDING: __WEBUI_TEXT__("err.crash_test_pending"),
  CRASH_TEST_REQUIRES_IDLE: __WEBUI_TEXT__("err.crash_test_requires_idle"),
  DATE_TIME_DISABLED: __WEBUI_TEXT__("err.date_time_disabled"),
  DEVICE_PASSWORD_INVALID: __WEBUI_TEXT__("err.device_password_invalid"),
  DEVICE_PASSWORD_OR_UNLOCK_REQUIRED: __WEBUI_TEXT__("err.device_password_or_unlock_required"),
  DEVICE_PASSWORD_REQUIRED: __WEBUI_TEXT__("err.device_password_required"),
  DOWNGRADE: __WEBUI_TEXT__("err.downgrade"),
  EMPTY_BOUNDED_JSON_REQUIRED: __WEBUI_TEXT__("err.empty_bounded_json_required"),
  EMPTY_JSON_REQUIRED: __WEBUI_TEXT__("err.empty_json_required"),
  FACTORY_PASSWORD: __WEBUI_TEXT__("err.factory_password"),
  FACTORY_RESET_BUSY: __WEBUI_TEXT__("err.factory_reset_busy"),
  FACTORY_RESET_CONFIRMATION_REQUIRED: __WEBUI_TEXT__("err.factory_reset_confirmation_required"),
  FACTORY_RESET_NOT_CONFIRMED: __WEBUI_TEXT__("err.factory_reset_not_confirmed"),
  FACTORY_RESET_REQUIRES_IDLE: __WEBUI_TEXT__("err.factory_reset_requires_idle"),
  FIELD_BOOLEAN: __WEBUI_TEXT__("err.field_boolean"),
  FIELD_ENABLED_MUST_BE_BOOLEAN: __WEBUI_TEXT__("err.field_enabled_must_be_boolean"),
  FIELD_ENUM: __WEBUI_TEXT__("err.field_enum"),
  FIELD_GRAMS: __WEBUI_TEXT__("err.field_grams"),
  FIELD_INTEGER: __WEBUI_TEXT__("err.field_integer"),
  FIELD_INTEGER_MS: __WEBUI_TEXT__("err.field_integer_ms"),
  FIELD_NONZERO_INTEGER: __WEBUI_TEXT__("err.field_nonzero_integer"),
  FIELD_NUMBER: __WEBUI_TEXT__("err.field_number"),
  FIELD_ON_MUST_BE_BOOLEAN: __WEBUI_TEXT__("err.field_on_must_be_boolean"),
  FIELD_RANGE: __WEBUI_TEXT__("err.field_range"),
  FIELD_RANGE_INT: __WEBUI_TEXT__("err.field_range_int"),
  FIELD_RANGE_NUMBER: __WEBUI_TEXT__("err.field_range_number"),
  FIELD_REQUIRED: __WEBUI_TEXT__("err.field_required"),
  FIELD_SECONDS: __WEBUI_TEXT__("err.field_seconds"),
  FIELD_STRING_MAX: __WEBUI_TEXT__("err.field_string_max"),
  FIRMWARE_MODE_REQUIRES_IDLE: __WEBUI_TEXT__("err.firmware_mode_requires_idle"),
  FIRMWARE_MODE_SAVE_FAILED: __WEBUI_TEXT__("err.firmware_mode_save_failed"),
  FORCED_PULSE_REQUIRES_EMPTY_OBJECT: __WEBUI_TEXT__("err.forced_pulse_requires_empty_object"),
  GUARD_SAMPLES_LOCKED_ACTIVE_CYCLE: __WEBUI_TEXT__("err.guard_samples_locked_active_cycle"),
  GUARD_SAMPLES_RESET_BUSY: __WEBUI_TEXT__("err.guard_samples_reset_busy"),
  GUARD_SAMPLES_RESET_REQUIRES_EMPTY_OBJECT: __WEBUI_TEXT__(
    "err.guard_samples_reset_requires_empty_object",
  ),
  HISTORY_DELETE_REQUIRES_IDLE: __WEBUI_TEXT__("err.history_delete_requires_idle"),
  HISTORY_RECORD_ID_REQUIRED: __WEBUI_TEXT__("err.history_record_id_required"),
  HISTORY_RECORD_NOT_FOUND: __WEBUI_TEXT__("err.history_record_not_found"),
  HOST_NOT_ALLOWED: __WEBUI_TEXT__("err.host_not_allowed"),
  INTEGRATION_AUTH_REQUIRED: __WEBUI_TEXT__("err.integration_auth_required"),
  INTEGRATION_REQUEST_EXPIRED: __WEBUI_TEXT__("err.integration_request_expired"),
  INTEGRATION_SNAPSHOT_OVERFLOW: __WEBUI_TEXT__("err.integration_snapshot_overflow"),
  INTERNAL: __WEBUI_TEXT__("err.internal"),
  INVALID_LA_MARZOCCO_CONFIG: __WEBUI_TEXT__("err.invalid_la_marzocco_config"),
  INVALID_WEBHOOK: __WEBUI_TEXT__("err.invalid_webhook"),
  JSON_BODY_REQUIRED: __WEBUI_TEXT__("err.json_body_required"),
  JSON_TOO_LARGE: __WEBUI_TEXT__("err.json_too_large"),
  LAST_SHOT_NOT_FOUND: __WEBUI_TEXT__("err.last_shot_not_found"),
  LAST_SHOT_OVERFLOW: __WEBUI_TEXT__("err.last_shot_overflow"),
  LA_MARZOCCO_PRESET_STEAM_INVALID: __WEBUI_TEXT__("err.la_marzocco_preset_steam_invalid"),
  LA_MARZOCCO_PRESET_TARGET_RANGE: __WEBUI_TEXT__("err.la_marzocco_preset_target_range"),
  LA_MARZOCCO_PRESET_TARGET_UNSUPPORTED: __WEBUI_TEXT__(
    "err.la_marzocco_preset_target_unsupported",
  ),
  LOGIN_PASSWORD_MISSING: __WEBUI_TEXT__("err.login_password_missing"),
  LOOP_TIMING_UNAVAILABLE: __WEBUI_TEXT__("err.loop_timing_unavailable"),
  MACHINE_POWER_DISABLED: __WEBUI_TEXT__("err.machine_power_disabled"),
  MACHINE_POWER_REQUIRES_READY: __WEBUI_TEXT__("err.machine_power_requires_ready"),
  MACHINE_TYPE_UNSUPPORTED: __WEBUI_TEXT__("err.machine_type_unsupported"),
  MAHLKONIG_ACTION_INVALID: __WEBUI_TEXT__("err.mahlkonig_action_invalid"),
  MAHLKONIG_BODY_TOO_LARGE: __WEBUI_TEXT__("err.mahlkonig_body_too_large"),
  MAHLKONIG_HOST_INVALID: __WEBUI_TEXT__("err.mahlkonig_host_invalid"),
  MAHLKONIG_NOT_READY: __WEBUI_TEXT__("err.mahlkonig_not_ready"),
  MAHLKONIG_OFF: __WEBUI_TEXT__("err.mahlkonig_off"),
  MAHLKONIG_PAIRING_ID_INVALID: __WEBUI_TEXT__("err.mahlkonig_pairing_id_invalid"),
  MAHLKONIG_PEER: __WEBUI_TEXT__("err.mahlkonig_peer"),
  LA_MARZOCCO_ACTION_FIELDS_INVALID: __WEBUI_TEXT__("err.la_marzocco_action_fields_invalid"),
  LA_MARZOCCO_ACTION_UNKNOWN: __WEBUI_TEXT__("err.la_marzocco_action_unknown"),
  LA_MARZOCCO_BOUNDED_JSON_REQUIRED: __WEBUI_TEXT__("err.la_marzocco_bounded_json_required"),
  LA_MARZOCCO_BUSY: __WEBUI_TEXT__("err.la_marzocco_busy"),
  LA_MARZOCCO_CHANGE_PENDING: __WEBUI_TEXT__("err.la_marzocco_change_pending"),
  LA_MARZOCCO_CONNECT_FIELDS_ONLY: __WEBUI_TEXT__("err.la_marzocco_connect_fields_only"),
  LA_MARZOCCO_NOT_READY: __WEBUI_TEXT__("err.la_marzocco_not_ready"),
  LA_MARZOCCO_POWER_FIELDS_REQUIRED: __WEBUI_TEXT__("err.la_marzocco_power_fields_required"),
  LA_MARZOCCO_READONLY_ACTIONS: __WEBUI_TEXT__("err.la_marzocco_readonly_actions"),
  LA_MARZOCCO_REQUIRES_READY: __WEBUI_TEXT__("err.la_marzocco_requires_ready"),
  LA_MARZOCCO_SAVE_BUSY: __WEBUI_TEXT__("err.la_marzocco_save_busy"),
  LA_MARZOCCO_SAVE_FIELDS_REQUIRED: __WEBUI_TEXT__("err.la_marzocco_save_fields_required"),
  LA_MARZOCCO_SELECT_FIELDS_REQUIRED: __WEBUI_TEXT__("err.la_marzocco_select_fields_required"),
  LA_MARZOCCO_SELECT_MACHINE_UNKNOWN: __WEBUI_TEXT__("err.la_marzocco_select_machine_unknown"),
  LA_MARZOCCO_STA_REQUIRED: __WEBUI_TEXT__("err.la_marzocco_sta_required"),
  NETWORK_SETTINGS_CHANGED_RETRY: __WEBUI_TEXT__("err.network_settings_changed_retry"),
  NETWORK_SETTINGS_LOCKED_ACTIVE_CYCLE: __WEBUI_TEXT__("err.network_settings_locked_active_cycle"),
  NETWORK_SSID_PASSWORD_INVALID: __WEBUI_TEXT__("err.network_ssid_password_invalid"),
  NEW_PASSWORD_LENGTH_INVALID: __WEBUI_TEXT__("err.new_password_length_invalid"),
  NEW_PASSWORD_NOT_FACTORY_DEFAULT: __WEBUI_TEXT__("err.new_password_not_factory_default"),
  NEW_PASSWORD_REQUIRED: __WEBUI_TEXT__("err.new_password_required"),
  NOTHING_SAVED: __WEBUI_TEXT__("err.nothing_saved"),
  NOTHING_STAGED: __WEBUI_TEXT__("err.nothing_staged"),
  NOT_FOUND: __WEBUI_TEXT__("err.not_found"),
  NO_ACTIVE_SHOT: __WEBUI_TEXT__("err.no_active_shot"),
  NO_CRASHES: __WEBUI_TEXT__("err.no_crashes"),
  NO_IDENTITY: __WEBUI_TEXT__("err.no_identity"),
  NO_MEMORY: __WEBUI_TEXT__("err.no_memory"),
  NO_SCALE_PROFILE: __WEBUI_TEXT__("err.no_scale_profile"),
  NO_SHOT_TRACE: __WEBUI_TEXT__("err.no_shot_trace"),
  NO_TAG: __WEBUI_TEXT__("err.no_tag"),
  OK: __WEBUI_TEXT__("err.ok"),
  ONLINE_UPDATE_ACTION_INVALID: __WEBUI_TEXT__("err.online_update_action_invalid"),
  ONLINE_UPDATE_RUNNING: __WEBUI_TEXT__("err.online_update_running"),
  ONLINE_UPDATE_UNAVAILABLE: __WEBUI_TEXT__("err.online_update_unavailable"),
  OTA_ACTION_INVALID: __WEBUI_TEXT__("err.ota_action_invalid"),
  OTA_ALREADY_FLASHED: __WEBUI_TEXT__("err.ota_already_flashed"),
  OTA_FLASHED_WAITING_RESTART: __WEBUI_TEXT__("err.ota_flashed_waiting_restart"),
  OTA_FLASH_REQUIRES_READY: __WEBUI_TEXT__("err.ota_flash_requires_ready"),
  OTA_IMAGE_FLASHED_RESTART: __WEBUI_TEXT__("err.ota_image_flashed_restart"),
  OTA_IMAGE_IDENTITY_FIELDS_INVALID: __WEBUI_TEXT__("err.ota_image_identity_fields_invalid"),
  OTA_INVALID_RANGE: __WEBUI_TEXT__("err.ota_invalid_range"),
  OTA_JOURNAL_FAILED: __WEBUI_TEXT__("err.ota_journal_failed"),
  OTA_JSON_REQUEST_REQUIRED: __WEBUI_TEXT__("err.ota_json_request_required"),
  OTA_OFFSET_MISMATCH: __WEBUI_TEXT__("err.ota_offset_mismatch"),
  OTA_PATCH_RANGE_MISMATCH: __WEBUI_TEXT__("err.ota_patch_range_mismatch"),
  OTA_RANGE_NOT_IN_SESSION: __WEBUI_TEXT__("err.ota_range_not_in_session"),
  OTA_RESTART_PENDING: __WEBUI_TEXT__("err.ota_restart_pending"),
  OTA_SERVER_STOPPING: __WEBUI_TEXT__("err.ota_server_stopping"),
  OTA_SESSION_CONFLICT: __WEBUI_TEXT__("err.ota_session_conflict"),
  OTA_SESSION_CREATE_FIRST: __WEBUI_TEXT__("err.ota_session_create_first"),
  OTA_SESSION_EXPIRED: __WEBUI_TEXT__("err.ota_session_expired"),
  OTA_SESSION_IDENTITY_MISMATCH: __WEBUI_TEXT__("err.ota_session_identity_mismatch"),
  OTA_SESSION_IDENTITY_REQUIRED: __WEBUI_TEXT__("err.ota_session_identity_required"),
  OTA_SHA256_MISMATCH: __WEBUI_TEXT__("err.ota_sha256_mismatch"),
  OTA_UPDATE_REQUIRES_READY: __WEBUI_TEXT__("err.ota_update_requires_ready"),
  PAIRING_BUSY: __WEBUI_TEXT__("err.pairing_busy"),
  PAIRING_FIELDS_INVALID: __WEBUI_TEXT__("err.pairing_fields_invalid"),
  PAIRING_KEY_MISMATCH: __WEBUI_TEXT__("err.pairing_key_mismatch"),
  PAIRING_LOCAL_NETWORK_ONLY: __WEBUI_TEXT__("err.pairing_local_network_only"),
  PAIRING_NOT_PENDING: __WEBUI_TEXT__("err.pairing_not_pending"),
  PAIRING_NOT_READY: __WEBUI_TEXT__("err.pairing_not_ready"),
  PAIRING_RATE_LIMITED: __WEBUI_TEXT__("err.pairing_rate_limited"),
  PASSWORD_LOCKED_ACTIVE_CYCLE: __WEBUI_TEXT__("err.password_locked_active_cycle"),
  PENDING_VERIFY: __WEBUI_TEXT__("err.pending_verify"),
  PREFERRED_SCALE_CLEAR_BUSY: __WEBUI_TEXT__("err.preferred_scale_clear_busy"),
  PREFERRED_SCALE_LOCKED_ACTIVE_CYCLE: __WEBUI_TEXT__("err.preferred_scale_locked_active_cycle"),
  PREFERRED_SCALE_MAC_INVALID: __WEBUI_TEXT__("err.preferred_scale_mac_invalid"),
  PREFERRED_SCALE_MAC_STRING: __WEBUI_TEXT__("err.preferred_scale_mac_string"),
  PREFERRED_SCALE_NAME_INVALID: __WEBUI_TEXT__("err.preferred_scale_name_invalid"),
  PRESETS_LOCKED_ACTIVE_CYCLE: __WEBUI_TEXT__("err.presets_locked_active_cycle"),
  PRESET_ACTION_UNKNOWN: __WEBUI_TEXT__("err.preset_action_unknown"),
  PRESET_CHANGE_BUSY: __WEBUI_TEXT__("err.preset_change_busy"),
  PRESET_ID_INVALID: __WEBUI_TEXT__("err.preset_id_invalid"),
  PRESET_NOT_FOUND: __WEBUI_TEXT__("err.preset_not_found"),
  PRESET_NAME_TOO_LONG: __WEBUI_TEXT__("err.preset_name_too_long"),
  PRESET_SAVE_FIELDS_REQUIRED: __WEBUI_TEXT__("err.preset_save_fields_required"),
  PRESET_SAVE_FIELD_INVALID: __WEBUI_TEXT__("err.preset_save_field_invalid"),
  PRESET_SNAPSHOT_OVERFLOW: __WEBUI_TEXT__("err.preset_snapshot_overflow"),
  PRESET_UPDATE_PENDING: __WEBUI_TEXT__("err.preset_update_pending"),
  QUICK_SETTINGS_BOUNDED_JSON_REQUIRED: __WEBUI_TEXT__("err.quick_settings_bounded_json_required"),
  QUICK_SETTINGS_BUSY: __WEBUI_TEXT__("err.quick_settings_busy"),
  QUICK_SETTINGS_CHANGED_RETRY: __WEBUI_TEXT__("err.quick_settings_changed_retry"),
  QUICK_SETTINGS_FIELDS_INVALID: __WEBUI_TEXT__("err.quick_settings_fields_invalid"),
  QUICK_SETTINGS_LOCKED_ACTIVE_CYCLE: __WEBUI_TEXT__("err.quick_settings_locked_active_cycle"),
  RECEIVE_FAILED: __WEBUI_TEXT__("err.receive_failed"),
  RELAY_CONTENT_TYPE_REQUIRED: __WEBUI_TEXT__("err.relay_content_type_required"),
  RELAY_FIELDS_INVALID: __WEBUI_TEXT__("err.relay_fields_invalid"),
  RELAY_INVALID: __WEBUI_TEXT__("err.relay_invalid"),
  RELAY_LOCAL_NETWORK_ONLY: __WEBUI_TEXT__("err.relay_local_network_only"),
  REMOTE_CONTROL_DISABLED: __WEBUI_TEXT__("err.remote_control_disabled"),
  RESET_HISTORY_CLEAR_BUSY: __WEBUI_TEXT__("err.reset_history_clear_busy"),
  RESET_HISTORY_CONFIRMATION_REQUIRED: __WEBUI_TEXT__("err.reset_history_confirmation_required"),
  RESET_HISTORY_NOT_CONFIRMED: __WEBUI_TEXT__("err.reset_history_not_confirmed"),
  RESTART_QUEUE_BUSY: __WEBUI_TEXT__("err.restart_queue_busy"),
  RESTART_REQUIRES_EMPTY_OBJECT: __WEBUI_TEXT__("err.restart_requires_empty_object"),
  RINSE_REQUIRES_READY: __WEBUI_TEXT__("err.rinse_requires_ready"),
  REVISION_MISMATCH: __WEBUI_TEXT__("err.revision_mismatch"),
  SAFETY_LOST: __WEBUI_TEXT__("err.safety_lost"),
  SAVE_BUSY: __WEBUI_TEXT__("err.save_busy"),
  SCALE_ACTION_INVALID: __WEBUI_TEXT__("err.scale_action_invalid"),
  SCALE_ACTION_REQUIRES_READY: __WEBUI_TEXT__("err.scale_action_requires_ready"),
  SCALE_FORGET_LOCKED_ACTIVE_CYCLE: __WEBUI_TEXT__("err.scale_forget_locked_active_cycle"),
  SCALE_JSON_BODY_REQUIRED: __WEBUI_TEXT__("err.scale_json_body_required"),
  SCALE_MAC_EMPTY_OR_BLE: __WEBUI_TEXT__("err.scale_mac_empty_or_ble"),
  SCALE_MAC_INVALID: __WEBUI_TEXT__("err.scale_mac_invalid"),
  SCALE_MAC_STRING_REQUIRED: __WEBUI_TEXT__("err.scale_mac_string_required"),
  SCALE_NAME_LOCKED_ACTIVE_CYCLE: __WEBUI_TEXT__("err.scale_name_locked_active_cycle"),
  SCALE_NAME_RANGE: __WEBUI_TEXT__("err.scale_name_range"),
  SCALE_NAME_SAVE_BUSY: __WEBUI_TEXT__("err.scale_name_save_busy"),
  SCALE_PROFILE_BUSY: __WEBUI_TEXT__("err.scale_profile_busy"),
  SCALE_PROFILE_CORRUPT: __WEBUI_TEXT__("err.scale_profile_corrupt"),
  SCALE_PROFILE_UNCHANGED: __WEBUI_TEXT__("err.scale_profile_unchanged"),
  SCALE_SELECT_BUSY: __WEBUI_TEXT__("err.scale_select_busy"),
  SCALE_TIMING_UNAVAILABLE: __WEBUI_TEXT__("err.scale_timing_unavailable"),
  SCAN_FIELDS_INVALID: __WEBUI_TEXT__("err.scan_fields_invalid"),
  SCAN_INTENSITY_UNCHANGED: __WEBUI_TEXT__("err.scan_intensity_unchanged"),
  SESSION_NOT_FOUND: __WEBUI_TEXT__("err.session_not_found"),
  SESSION_REQUIRED: __WEBUI_TEXT__("err.session_required"),
  SETTINGS_UPDATE_PENDING: __WEBUI_TEXT__("err.settings_update_pending"),
  SETUP_ACTION_CONFIRM_ONLY: __WEBUI_TEXT__("err.setup_action_confirm_only"),
  SETUP_ACTION_DISCARD_ONLY: __WEBUI_TEXT__("err.setup_action_discard_only"),
  SETUP_ACTION_FINISH_ONLY: __WEBUI_TEXT__("err.setup_action_finish_only"),
  SETUP_ACTION_FORGET_ONLY: __WEBUI_TEXT__("err.setup_action_forget_only"),
  SETUP_ACTION_INVALID: __WEBUI_TEXT__("err.setup_action_invalid"),
  SETUP_ACTION_SKIP_ONLY: __WEBUI_TEXT__("err.setup_action_skip_only"),
  SETUP_APPLY_LIVE_ONLY: __WEBUI_TEXT__("err.setup_apply_live_only"),
  SETUP_APPLY_LIVE_SETUP_ONLY: __WEBUI_TEXT__("err.setup_apply_live_setup_only"),
  SETUP_BREW_FIELDS_INVALID: __WEBUI_TEXT__("err.setup_brew_fields_invalid"),
  SETUP_BREW_FIELDS_ONLY: __WEBUI_TEXT__("err.setup_brew_fields_only"),
  SETUP_BREW_SAVE_FAILED: __WEBUI_TEXT__("err.setup_brew_save_failed"),
  SETUP_BREW_SETUP_ONLY: __WEBUI_TEXT__("err.setup_brew_setup_only"),
  SETUP_DHCP_NO_STATIC_FIELDS: __WEBUI_TEXT__("err.setup_dhcp_no_static_fields"),
  SETUP_NAME_INVALID: __WEBUI_TEXT__("err.setup_name_invalid"),
  SETUP_NAME_LENGTH: __WEBUI_TEXT__("err.setup_name_length"),
  SETUP_NO_NETWORK_BREW: __WEBUI_TEXT__("err.setup_no_network_brew"),
  SETUP_NO_NETWORK_DISCARD: __WEBUI_TEXT__("err.setup_no_network_discard"),
  SETUP_NO_NETWORK_FINISH: __WEBUI_TEXT__("err.setup_no_network_finish"),
  SETUP_NO_NETWORK_SKIP: __WEBUI_TEXT__("err.setup_no_network_skip"),
  SETUP_NO_PENDING_CONFIG: __WEBUI_TEXT__("err.setup_no_pending_config"),
  SETUP_PASSWORD_OPEN_EMPTY: __WEBUI_TEXT__("err.setup_password_open_empty"),
  SETUP_PASSWORD_REQUIRED: __WEBUI_TEXT__("err.setup_password_required"),
  SETUP_PASSWORD_SAVED_OR_EMPTY: __WEBUI_TEXT__("err.setup_password_saved_or_empty"),
  SETUP_PASSWORD_SECURED: __WEBUI_TEXT__("err.setup_password_secured"),
  SETUP_SAVE_FIELDS_REQUIRED: __WEBUI_TEXT__("err.setup_save_fields_required"),
  SETUP_SSID_LENGTH: __WEBUI_TEXT__("err.setup_ssid_length"),
  SETUP_STATIC_FIELDS_INVALID: __WEBUI_TEXT__("err.setup_static_fields_invalid"),
  SETUP_STATIC_SUBNET_INVALID: __WEBUI_TEXT__("err.setup_static_subnet_invalid"),
  SHOT_CURVE_BUSY: __WEBUI_TEXT__("err.shot_curve_busy"),
  SHOT_DELETE_REQUIRES_IDLE: __WEBUI_TEXT__("err.shot_delete_requires_idle"),
  SHOT_HAS_NO_TRACE: __WEBUI_TEXT__("err.shot_has_no_trace"),
  SHOT_HISTORY_CLEAR_FAILED: __WEBUI_TEXT__("err.shot_history_clear_failed"),
  SHOT_HISTORY_CLEAR_NOT_CONFIRMED: __WEBUI_TEXT__("err.shot_history_clear_not_confirmed"),
  SHOT_HISTORY_CLEAR_REQUIRES_IDLE: __WEBUI_TEXT__("err.shot_history_clear_requires_idle"),
  SHOT_ID_REQUIRED: __WEBUI_TEXT__("err.shot_id_required"),
  SHOT_NAME_FIELDS_INVALID: __WEBUI_TEXT__("err.shot_name_fields_invalid"),
  SHOT_NOT_FOUND: __WEBUI_TEXT__("err.shot_not_found"),
  SHOT_RATING_FIELDS_REQUIRED: __WEBUI_TEXT__("err.shot_rating_fields_required"),
  SHOT_RATING_REQUIRES_IDLE: __WEBUI_TEXT__("err.shot_rating_requires_idle"),
  SHOT_REACT_TIMEOUT_FIELD_INVALID: __WEBUI_TEXT__("err.shot_react_timeout_field_invalid"),
  SHOT_STORAGE_BUSY: __WEBUI_TEXT__("err.shot_storage_busy"),
  SHOT_STORAGE_UNAVAILABLE: __WEBUI_TEXT__("err.shot_storage_unavailable"),
  SHOT_TRACE_SAVING: __WEBUI_TEXT__("err.shot_trace_saving"),
  SHOT_TRACE_UNAVAILABLE: __WEBUI_TEXT__("err.shot_trace_unavailable"),
  STATE_FIELD_INVALID: __WEBUI_TEXT__("err.state_field_invalid"),
  STATE_OVERRIDE_SWITCH_ONLY: __WEBUI_TEXT__("err.state_override_switch_only"),
  STATS_HEADER_OVERFLOW: __WEBUI_TEXT__("err.stats_header_overflow"),
  STATS_QUERY_INVALID: __WEBUI_TEXT__("err.stats_query_invalid"),
  STATUS_BUSY: __WEBUI_TEXT__("err.status_busy"),
  STATUS_PAGE_UNKNOWN: __WEBUI_TEXT__("err.status_page_unknown"),
  STATUS_TOO_LARGE: __WEBUI_TEXT__("err.status_too_large"),
  STOP_PREDICTION_FIELDS_INVALID: __WEBUI_TEXT__("err.stop_prediction_fields_invalid"),
  TASK_PROFILER_UNCHANGED: __WEBUI_TEXT__("err.task_profiler_unchanged"),
  TIMEZONE_ALREADY_SET: __WEBUI_TEXT__("err.timezone_already_set"),
  TIMEZONE_ID_CHOOSE: __WEBUI_TEXT__("err.timezone_id_choose"),
  TIMEZONE_ID_INVALID: __WEBUI_TEXT__("err.timezone_id_invalid"),
  TIME_SYNC_DISABLED: __WEBUI_TEXT__("err.time_sync_disabled"),
  TOO_LARGE: __WEBUI_TEXT__("err.too_large"),
  UI_CLAIM_REQUIRED: __WEBUI_TEXT__("err.ui_claim_required"),
  UI_CLIENT_INVALID: __WEBUI_TEXT__("err.ui_client_invalid"),
  UI_TAKEN_OVER: __WEBUI_TEXT__("err.ui_taken_over"),
  UNAVAILABLE: __WEBUI_TEXT__("err.unavailable"),
  UNKNOWN: __WEBUI_TEXT__("err.unknown"),
  UNKNOWN_ACCESS_ACTION: __WEBUI_TEXT__("err.unknown_access_action"),
  UNKNOWN_COMPANION_ACTION: __WEBUI_TEXT__("err.unknown_companion_action"),
  UNKNOWN_INTEGRATION_ROUTE: __WEBUI_TEXT__("err.unknown_integration_route"),
  UNKNOWN_ROUTE: __WEBUI_TEXT__("err.unknown_route"),
  UNKNOWN_SCALE: __WEBUI_TEXT__("err.unknown_scale"),
  UNLOCK_NOT_CONFIRMED: __WEBUI_TEXT__("err.unlock_not_confirmed"),
  UNSUPPORTED_MACHINE: __WEBUI_TEXT__("err.unsupported_machine"),
  UNSUPPORTED_MEDIA_TYPE: __WEBUI_TEXT__("err.unsupported_media_type"),
  VERIFY_FAILED: __WEBUI_TEXT__("err.verify_failed"),
  WEBHOOK_BOUNDED_JSON_REQUIRED: __WEBUI_TEXT__("err.webhook_bounded_json_required"),
  WEBHOOK_CONFIG_INVALID: __WEBUI_TEXT__("err.webhook_config_invalid"),
  WEBHOOK_CONFIG_SAVE_PENDING: __WEBUI_TEXT__("err.webhook_config_save_pending"),
  WEBHOOK_REQUIRES_READY: __WEBUI_TEXT__("err.webhook_requires_ready"),
  WEBHOOK_SAVE_BUSY: __WEBUI_TEXT__("err.webhook_save_busy"),
  WEBHOOK_SETTINGS_CHANGED_RETRY: __WEBUI_TEXT__("err.webhook_settings_changed_retry"),
  WEBHOOK_SETTINGS_LOCKED_ACTIVE_CYCLE: __WEBUI_TEXT__("err.webhook_settings_locked_active_cycle"),
  WEBHOOK_STATUS_OVERFLOW: __WEBUI_TEXT__("err.webhook_status_overflow"),
  WEBHOOK_TEST_NOT_QUEUED: __WEBUI_TEXT__("err.webhook_test_not_queued"),
  WEBHOOK_UNAVAILABLE: __WEBUI_TEXT__("err.webhook_unavailable"),
  WEBHOOK_UPDATE_PENDING: __WEBUI_TEXT__("err.webhook_update_pending"),
  WIFI_SCAN_BUSY: __WEBUI_TEXT__("err.wifi_scan_busy"),
  WIFI_SCAN_REQUIRES_READY: __WEBUI_TEXT__("err.wifi_scan_requires_ready"),
  WRITE_FAILED: __WEBUI_TEXT__("err.write_failed"),
  ZONE_DETECTION_REQUIRES_TIMEZONE_ID: __WEBUI_TEXT__("err.zone_detection_requires_timezone_id"),
};
// The setting names that a rule's params carry in English, as validationFailure
// sends them; generate_error_reason_texts.js keeps this list complete.
const errorParamLabels = {
  "Alert output channel": __WEBUI_TEXT__("runtime.param_alert_output_channel"),
  "Auto-stop pulse": __WEBUI_TEXT__("runtime.auto_stop_pulse"),
  "Cup-removed threshold": __WEBUI_TEXT__("runtime.param_cup_removed_threshold"),
  "Drip settle time": __WEBUI_TEXT__("runtime.param_drip_settle_time"),
  "Earliest weight stop": __WEBUI_TEXT__("runtime.bbw_protection"),
  "Fast transition curve": __WEBUI_TEXT__("runtime.param_fast_transition_curve"),
  "Fast-shot pulse": __WEBUI_TEXT__("runtime.param_fast_shot_pulse"),
  "Last shot cooldown": __WEBUI_TEXT__("runtime.last_shot_cooldown"),
  "Max shot time": __WEBUI_TEXT__("runtime.max_bbw_time"),
  "Minimum cup weight": __WEBUI_TEXT__("runtime.param_minimum_cup_weight"),
  "Minimum drip wait": __WEBUI_TEXT__("runtime.drip_delay"),
  "NTP server preset": __WEBUI_TEXT__("runtime.param_ntp_server_preset"),
  "No-scale BBW mode": __WEBUI_TEXT__("runtime.param_no_scale_bbw_mode"),
  "Offset baseline": __WEBUI_TEXT__("runtime.param_offset_baseline"),
  "Paddle mode": __WEBUI_TEXT__("settings.paddle_mode"),
  "Paddle reminder interval": __WEBUI_TEXT__("runtime.param_paddle_reminder_interval"),
  "Post-tare grace": __WEBUI_TEXT__("runtime.post_tare_grace"),
  "Reed confirm timeout": __WEBUI_TEXT__("runtime.param_reed_confirm_timeout"),
  "Retare min stable time": __WEBUI_TEXT__("runtime.retare_min_stable_time"),
  "Retare sample gap": __WEBUI_TEXT__("runtime.retare_sample_gap"),
  "Retare stability tolerance": __WEBUI_TEXT__("runtime.param_retare_stability_tolerance"),
  "Retare stable samples": __WEBUI_TEXT__("runtime.param_retare_stable_samples"),
  "Retare window": __WEBUI_TEXT__("runtime.param_retare_window"),
  "Ring log level": __WEBUI_TEXT__("runtime.param_ring_log_level"),
  "Rinse duration": __WEBUI_TEXT__("runtime.rinse_duration"),
  "Rinse gesture": __WEBUI_TEXT__("runtime.rinse_gesture"),
  "Scale preference": __WEBUI_TEXT__("runtime.param_scale_preference"),
  "Scale timer stop extra delay": __WEBUI_TEXT__("runtime.param_scale_timer_stop_extra_delay"),
  "Scheduled restart time": __WEBUI_TEXT__("runtime.param_scheduled_restart_time"),
  "Serial log level": __WEBUI_TEXT__("runtime.param_serial_log_level"),
  "Single-press limit": __WEBUI_TEXT__("runtime.param_single_press_limit"),
  "Slow transition curve": __WEBUI_TEXT__("runtime.param_slow_transition_curve"),
  "Slow-shot pulse": __WEBUI_TEXT__("runtime.param_slow_shot_pulse"),
  Target: __WEBUI_TEXT__("runtime.param_target"),
};
// A param in the page's language: a setting's name, or a limit such as "60 s".
// Field identifiers and accepted values stay as sent.
function errorParam(param) {
  const limit = /^(-?\d+(?:\.\d+)?)(?: (g|s|ms|min))?$/.exec(param);
  return limit
    ? limit[2]
      ? withUnit(num(limit[1]), UNIT[limit[2]])
      : num(limit[1])
    : (errorParamLabels[param] ?? param);
}
// API error render chain: the locale text for the reason code (with the
// wire params substituted into its {0}.. placeholders), else the one for the
// legacy error code, else the server message, else the fallback.
function errorText(data, fallback = "") {
  if (!data) return fallback;
  const reasonText = data.reason && errorReasonTexts[data.reason];
  if (reasonText) return data.params ? sub(reasonText, data.params.map(errorParam)) : reasonText;
  return (
    ((data.error || data.code) && errorReasonTexts[data.error || data.code]) ||
    data.message ||
    data.error ||
    data.code ||
    fallback
  );
}
function formatCommandError(fail, e) {
  const detail = errorText(e);
  if (!fail) return detail || __WEBUI_TEXT__("runtime.request_failed");
  // The cause says what to do next; without one, trying again is the next step.
  if (detail && fail.indexOf(detail) >= 0) return fail;
  return fail + " " + (detail || __WEBUI_TEXT__("runtime.try_again"));
}
function commandOkMessage(path, v) {
  return commandMessages(path, v)[0];
}
function commandFailMessage(path, v) {
  return commandMessages(path, v)[1];
}
function commandMessages(path, v) {
  v = v || {};
  const hit = {
    "control/rinse": [
      __WEBUI_TEXT__("runtime.rinse_started"),
      __WEBUI_TEXT__("runtime.could_not_start_rinse"),
    ],
    "control/stop": [
      __WEBUI_TEXT__("runtime.shot_stopped"),
      __WEBUI_TEXT__("runtime.could_not_stop_shot"),
    ],
    "control/paddle": [
      __WEBUI_TEXT__("runtime.shot_started"),
      __WEBUI_TEXT__("runtime.could_not_start_shot"),
    ],
    "control/force-pulse": [
      __WEBUI_TEXT__("runtime.switch_pulse_sent"),
      __WEBUI_TEXT__("runtime.could_not_send_switch_pulse"),
    ],
    "control/restart": [
      __WEBUI_TEXT__("runtime.restart_after_the_shot"),
      __WEBUI_TEXT__("runtime.could_not_restart_the_controller"),
    ],
    "time/sync": [
      __WEBUI_TEXT__("runtime.time_sync_started"),
      __WEBUI_TEXT__("runtime.could_not_sync_time"),
    ],
    "scale/preferred/clear": [
      __WEBUI_TEXT__("runtime.preferred_scale_cleared"),
      __WEBUI_TEXT__("runtime.could_not_clear_preferred_scale"),
    ],
    "calibration/reset": [
      __WEBUI_TEXT__("runtime.learned_stop_offset_reset"),
      __WEBUI_TEXT__("runtime.could_not_reset_learned_stop_offset"),
    ],
    "diagnostic/reset-history": [
      __WEBUI_TEXT__("runtime.reset_history_cleared"),
      __WEBUI_TEXT__("runtime.could_not_clear_reset_history"),
    ],
    "factory-reset": [
      __WEBUI_TEXT__("runtime.factory_reset_started"),
      __WEBUI_TEXT__("runtime.could_not_restore_factory_settings_check_diagnostic"),
    ],
    "device/password": [
      __WEBUI_TEXT__("runtime.device_password_changed"),
      __WEBUI_TEXT__("runtime.could_not_change_device_password"),
    ],
  }[path.slice(8)];
  if (path.slice(8) === "control/state-override")
    return v.state === "on"
      ? [
          __WEBUI_TEXT__("runtime.inferred_brewing"),
          __WEBUI_TEXT__("runtime.could_not_set_brewing"),
        ]
      : [__WEBUI_TEXT__("runtime.inferred_idle"), __WEBUI_TEXT__("runtime.could_not_set_idle")];
  if (hit) return hit;
  if (path.endsWith("/diagnostic/profiler"))
    return v.enabled
      ? [
          __WEBUI_TEXT__("runtime.task_profiler_started"),
          __WEBUI_TEXT__("runtime.could_not_start_the_task_profiler"),
        ]
      : [
          __WEBUI_TEXT__("runtime.task_profiler_stopped"),
          __WEBUI_TEXT__("runtime.could_not_stop_the_task_profiler"),
        ];
  if (path.endsWith("/diagnostic/scale-profile")) {
    const m = {
      start: [
        __WEBUI_TEXT__("runtime.scale_profile_started"),
        __WEBUI_TEXT__("runtime.could_not_start_the_scale_profile"),
      ],
      stop: [
        __WEBUI_TEXT__("runtime.scale_profile_stopped"),
        __WEBUI_TEXT__("runtime.could_not_stop_the_scale_profile"),
      ],
      delete: [
        __WEBUI_TEXT__("runtime.scale_profile_deleted"),
        __WEBUI_TEXT__("runtime.could_not_delete_the_scale_profile"),
      ],
    };
    const x = m[v.action];
    if (x) return x;
  }
  if (path.endsWith("/network"))
    return v.action === "forget"
      ? [
          __WEBUI_TEXT__("runtime.wi_fi_forgotten_restarting"),
          __WEBUI_TEXT__("runtime.could_not_forget_wi_fi"),
        ]
      : [
          __WEBUI_TEXT__("runtime.wi_fi_settings_saved_restarting"),
          __WEBUI_TEXT__("runtime.could_not_save_wi_fi_settings"),
        ];
  if (path.endsWith("/presets")) {
    const x = {
      save: [
        __WEBUI_TEXT__("runtime.preset_saved"),
        __WEBUI_TEXT__("runtime.could_not_save_preset"),
      ],
      apply: [
        __WEBUI_TEXT__("runtime.preset_applied"),
        __WEBUI_TEXT__("runtime.could_not_apply_preset"),
      ],
      new: [
        __WEBUI_TEXT__("runtime.preset_created"),
        __WEBUI_TEXT__("runtime.could_not_create_preset"),
      ],
      duplicate: [
        __WEBUI_TEXT__("runtime.preset_duplicated"),
        __WEBUI_TEXT__("runtime.could_not_duplicate_preset"),
      ],
      rename: [
        __WEBUI_TEXT__("runtime.preset_renamed"),
        __WEBUI_TEXT__("runtime.could_not_rename_preset"),
      ],
      delete: [
        __WEBUI_TEXT__("runtime.preset_deleted"),
        __WEBUI_TEXT__("runtime.could_not_delete_preset"),
      ],
      restore_factory_recipe: [
        __WEBUI_TEXT__("runtime.factory_recipe_restored"),
        __WEBUI_TEXT__("runtime.could_not_restore_factory_recipe"),
      ],
      restore_factory_values: [
        __WEBUI_TEXT__("runtime.factory_values_restored"),
        __WEBUI_TEXT__("runtime.could_not_restore_factory_values"),
      ],
      new_coffee: [
        __WEBUI_TEXT__("runtime.shot_stats_restarted"),
        __WEBUI_TEXT__("runtime.could_not_restart_shot_stats"),
      ],
    }[v.action];
    if (x) return x;
  }
  if (path.endsWith("/config")) {
    const keys = Object.keys(v).filter((k) => k !== "baseRevision");
    const level = {
      ringRetainLogLevel: [
        __WEBUI_TEXT__("runtime.log_retain_level_saved"),
        __WEBUI_TEXT__("runtime.could_not_save_log_retain_level"),
      ],
      serialLogLevel: [
        __WEBUI_TEXT__("runtime.serial_log_level_saved"),
        __WEBUI_TEXT__("runtime.could_not_save_serial_log_level"),
      ],
    }[keys.length === 1 && keys[0]];
    if (level) return level;
    return [
      __WEBUI_TEXT__("runtime.shared_settings_saved"),
      __WEBUI_TEXT__("runtime.could_not_save_shared_settings"),
    ];
  }
  return [__WEBUI_TEXT__("runtime.done"), __WEBUI_TEXT__("runtime.could_not_complete_the_request")];
}
{
  const b = $("messageClose");
  if (b) b.onclick = clearMessage;
}
{
  const r = $("webUiReload"),
    o = $("webUiOffline");
  if (r) r.onclick = () => claimWebUiOwnership();
  if (o) o.onclick = openOfflineView;
}
function setInactiveError(text) {
  const el = $("inactiveError");
  if (!el) return;
  el.textContent = text || "";
  el.hidden = !text;
}
// The overlay's own text comes back when it closes.
function setInactiveHint(text) {
  const h = $("inactiveHint");
  if (!h) return;
  h.dataset.d ||= h.textContent;
  h.textContent = text;
}
function setOverlayReconnectMode(on) {
  if (on && !$("reconnectWait")) {
    const b = $("webUiReload");
    if (b) {
      const w = document.createElement("div");
      w.id = "reconnectWait";
      w.className = "reconnectRing";
      w.hidden = true;
      w.innerHTML = '<span id="reconnectSeconds">' + "180" + "</span>";
      b.after(w);
    }
  }
  const el = $("webUiInactive");
  if (el) {
    el.classList.toggle("isReconnectWait", !!on);
    el.setAttribute("aria-labelledby", on ? "reconnectSeconds" : "webUiReload");
  }
  const w = $("reconnectWait");
  if (w) w.hidden = !on;
  const b = $("webUiReload");
  if (b) b.hidden = !!on;
  const h = $("inactiveHint");
  if (h) {
    if (!h.dataset.d) h.dataset.d = h.textContent;
    if (!on) h.textContent = h.dataset.d;
  }
}
function updateReconnectCountdown() {
  const wait = firmwareRestart ? FIRMWARE_RESTART_WAIT_MS : NETWORK_RECONNECT_WAIT_MS,
    n = Math.max(0, Math.ceil((networkReconnectDeadline - Date.now()) / 1e3));
  const s = $("reconnectSeconds");
  if (s) s.textContent = n;
  const w = $("reconnectWait");
  if (w) w.style.setProperty("--p", String(Math.round((n * 1e5) / wait)));
  const h = $("inactiveHint");
  if (h)
    h.textContent = firmwareRestart?.shot
      ? __WEBUI_TEXT__("runtime.firmware_restart_after_shot")
      : firmwareRestart
        ? n
          ? __WEBUI_TEXT__("runtime.firmware_restarting")
          : __WEBUI_TEXT__("runtime.firmware_restart_slow")
        : n
          ? __WEBUI_TEXT__("runtime.waiting_for_the_controller_on_this_address")
          : __WEBUI_TEXT__("runtime.still_waiting_if_the_new_wi_fi");
}
function endNetworkReconnectWait() {
  networkReconnectWait = false;
  networkReconnectDeadline = 0;
  clearInterval(networkReconnectTimer);
  clearTimeout(networkReconnectPollTimer);
  networkReconnectTimer = networkReconnectPollTimer = 0;
  const el = $("webUiInactive");
  if (!el || !el.classList.contains("isVisible")) setOverlayReconnectMode(false);
}
function pollNetworkReconnect() {
  if (!networkReconnectWait) return;
  Promise.resolve(claimWebUiOwnership()).finally(() => {
    if (networkReconnectWait) networkReconnectPollTimer = setTimeout(pollNetworkReconnect, 2e3);
  });
}
// Only the firmware's own status with another boot ends this wait: the old boot
// keeps answering until it restarts, and a companion answers for a controller
// that is down (an API error, or the last copy of a page).
async function firmwareRestartStatus() {
  // A companion serves one read at a time and takes seconds to give up on a
  // controller that is down.
  const read = () =>
      fetchJson("/api/v1/status/admin", { headers: webUiHeaders(), cache: "no-store" }, 12e3),
    answer = await read();
  if (answer[1]?.error !== "UI_TAKEN_OVER") return answer;
  // A claim lives in RAM, so a restarted controller asks for one. Only then: a
  // claim also ends the Admin unlock that says whether a restart is coming.
  await fetchJson(
    "/api/v1/ui/claim",
    {
      method: "POST",
      headers: webUiHeaders({ "Content-Type": "application/json" }),
      body: "{}",
    },
    12e3,
  );
  return read();
}
function pollFirmwareRestart() {
  if (!firmwareRestart) return;
  let next = 2e3;
  firmwareRestartStatus()
    .then(async ([response, s]) => {
      if (s?.error === "AUTH_REQUIRED") await landAfterFirmwareRestart(firmwareRestart.version);
      else if (!response.ok || !Number.isInteger(s?.bootId)) return;
      else if (s.bootId !== firmwareRestart.bootId)
        await landAfterFirmwareRestart(s.firmwareVersion);
      else next = firmwareStillOnOldBoot(s);
    })
    .catch(() => {})
    .finally(() => {
      if (firmwareRestart) networkReconnectPollTimer = setTimeout(pollFirmwareRestart, next);
    });
}
// The old boot's answer: the next poll's delay. With Admin still unlocked it
// says when no restart is coming; without, the wait simply runs on. The lock
// "maintenance" is the restart's own.
function firmwareStillOnOldBoot(s) {
  if (s.ota && !s.ota.restartPending) {
    const flashed = s.ota.state === "committed";
    if (!flashed) noteFirmwareFlash(null);
    firmwareRestart = null;
    endNetworkReconnectWait();
    claimWebUiOwnership();
    message(
      flashed
        ? __WEBUI_TEXT__("runtime.firmware_restart_never_came")
        : __WEBUI_TEXT__("runtime.firmware_was_not_installed"),
      "warn",
    );
    return 0;
  }
  firmwareRestart.shot = s.configMutable === false && s.configLockReason !== "maintenance";
  if (!firmwareRestart.shot) return 2e3;
  // The restart waits for the pour; so does the count, and the radio stays quiet.
  networkReconnectDeadline = Date.now() + FIRMWARE_RESTART_WAIT_MS;
  return 1e4;
}
// The new page's own address, which the service worker and any cache leave to
// the firmware. Asked first, so a list a companion is still fetching never ends
// on its error page: another poll simply tries again.
async function landAfterFirmwareRestart(version) {
  const url = "/?fw=" + version;
  if (!(await fetch(url)).ok) return;
  firmwareRestart = null;
  fwReloading = true;
  location.replace(url);
}
function beginFirmwareRestartWait(bootId, version) {
  firmwareRestart = { bootId, version, shot: false };
  beginNetworkReconnectWait();
}
// When this firmware was built, in this browser's own time.
const firmwareBuilt = (s) =>
  s.firmwareBuiltAt > 0
    ? formatDate(s.firmwareBuiltAt * 1e3, { dateStyle: "medium", timeStyle: "short" })
    : "";
const FW_RESULT_KEY = "obbwFwResult";
// What this browser flashed, for the result card; null when nothing was. It
// also brings back a dismissed card here: a reinstall of the same image, or
// the same image failing again.
function noteFirmwareFlash(flash) {
  try {
    if (!flash) return localStorage.removeItem(FW_RESULT_KEY);
    localStorage.setItem(FW_RESULT_KEY, JSON.stringify(flash));
  } catch {
    // Storage blocked or full: no card reports this update.
  }
}
// Home cards closed in this browser only, under "obbwCard:<card>": the
// occurrence a close hid (an image prefix, a Wi-Fi result, a recording, the
// ignored advice) or "1" for a note closed for good; "obbwCard:never:<kind>"
// turns off a kind of card that comes back. Admin's restore forgets them all
// but the firmware acknowledgements, so an old update never returns as news.
function cardDismissed(key) {
  try {
    return localStorage.getItem(key) || "";
  } catch {
    return "";
  }
}
function dismissCard(key, value = "1") {
  try {
    if (value) localStorage.setItem(key, value);
    else localStorage.removeItem(key);
  } catch {
    // Storage blocked or full: the dismissal is not remembered.
  }
  renderHomeCards();
}
// Closing a card hides it and stores its dismissal at once; an Undo strip
// stands in its place until its line runs out (6 s in bars.css, paused under
// the mouse or keyboard focus), and its Undo runs the caller's revert, which
// brings the card back. A card that comes back on its own also offers Don't
// show again: never = [kind, text] turns that kind off in this browser and
// swaps in a fresh strip saying so, whose Undo takes both back. Each card
// keeps its own strip, in the card's accent.
function closeCard(card, text, commit, revert, never) {
  const strip = document.createElement("div"),
    msg = document.createElement("span"),
    acts = document.createElement("span"),
    act = (label, run) => {
      const b = document.createElement("button");
      b.type = "button";
      b.textContent = label;
      b.onclick = run;
      acts.append(b);
      return b;
    };
  strip.className = "cardUndo";
  strip.setAttribute("role", "status");
  strip.style.setProperty("--cardAc", getComputedStyle(card).borderLeftColor);
  msg.textContent = text;
  if (never)
    act(__WEBUI_TEXT__("runtime.dont_show_again"), () => {
      const key = "obbwCard:never:" + never[0];
      closeCard(
        card,
        never[1],
        () => dismissCard(key),
        () => {
          dismissCard(key, "");
          revert();
        },
      );
      strip.remove();
    });
  const undo = act(__WEBUI_TEXT__("runtime.undo"), () => {
    strip.remove();
    card.hidden = false;
    revert();
    card.querySelector(".cardClose")?.focus();
  });
  strip.append(msg, acts);
  // The strip goes when its line ends or stops: leaving the view (display:
  // none) or a page change's boot freeze ends the offer, so the line never
  // replays later with an Undo that would restore a stale dismissal.
  for (const type of ["animationend", "animationcancel"])
    strip.addEventListener(type, (e) => {
      if (e.animationName === "undoTime") strip.remove();
    });
  // Hidden first, so a renderer that animates (reveal) has nothing to fold.
  // Only a keyboard close, from the card or its Don't show again, hands focus
  // to Undo; a pointer close would leave it focus-visible on some browsers,
  // which pauses the line.
  const focus = document.activeElement,
    keyboard =
      focus?.matches(":focus-visible") &&
      (card.contains(focus) || card.nextElementSibling?.contains(focus.closest(".cardUndo")));
  card.hidden = true;
  commit();
  card.after(strip);
  if (keyboard) undo.focus({ preventScroll: true });
}
// The firmware result card. This browser acknowledges the running image and
// the rolled back one it reported; on its first visit it takes what already
// runs as known, unless it flashed that version itself.
function firmwareResult(s) {
  let flash = null;
  try {
    flash = JSON.parse(localStorage.getItem(FW_RESULT_KEY));
  } catch {
    // Storage blocked: only the firmware's own rollback record is left.
  }
  if (!Number.isInteger(s.bootId)) return null;
  const image = s.rolledBackImage,
    version = s.firmwareVersion,
    running = s.runningImage,
    flashed = flash?.version === version,
    acked = (card) => cardDismissed("obbwCard:" + card);
  if (running && !flashed && !acked("image")) {
    dismissCard("obbwCard:image", running);
    if (image) dismissCard("obbwCard:rollback", image);
  }
  // Until the restart only the line above matters: what runs now is known here.
  if (flash?.bootId === s.bootId) return null;
  // Closing either card takes the running image as known: after a rollback it
  // is the earlier version, not an update.
  const close = (failed) => {
    const before = [acked("image"), acked("rollback")];
    return {
      failed,
      closed: __WEBUI_TEXT__("runtime.closed_until_update"),
      dismiss: () => {
        noteFirmwareFlash(null);
        dismissCard("obbwCard:image", running);
        if (failed) dismissCard("obbwCard:rollback", image);
      },
      // Undo also brings back what this browser had flashed, so the card
      // still names its version after the next boot.
      undo: () => {
        noteFirmwareFlash(flash);
        dismissCard("obbwCard:image", before[0]);
        dismissCard("obbwCard:rollback", before[1]);
      },
    };
  };
  const named = image && flash?.imageSha256?.startsWith(image);
  if (image && (named || acked("rollback") !== image))
    return {
      ...close(true),
      title: __WEBUI_TEXT__("shell.firmware_rollback_title"),
      text: named
        ? sub(__WEBUI_TEXT__("shell.firmware_rollback_named"), [flash.version, s.firmwareVersion])
        : sub(__WEBUI_TEXT__("shell.firmware_rollback_text"), [s.firmwareVersion]),
    };
  // Another version than this browser flashed: this flash is over. Any other
  // image than the one acknowledged, from the Web UI or the command line, even
  // a build with the same version, is news here until dismissed, unless this
  // browser turned update notices off.
  if (flash && !flashed) noteFirmwareFlash(null);
  return !running || acked("never:image") || (acked("image") === running && !flashed)
    ? null
    : {
        ...close(false),
        never: ["image", __WEBUI_TEXT__("runtime.never_image")],
        title: __WEBUI_TEXT__("shell.firmware_updated_title"),
        text:
          sub(__WEBUI_TEXT__("shell.firmware_updated_text"), [version]) +
          (firmwareBuilt(s)
            ? " " + sub(__WEBUI_TEXT__("shell.firmware_built_text"), [firmwareBuilt(s)])
            : ""),
      };
}
// The firmware says how the last network change ended and which network it
// tried, empty until it has; a name alone can't tell a wrong password on the
// same network. A close hides that report in this browser.
function wifiResult(s) {
  if (!s.wifiChangeResult) return null;
  const failed = s.wifiChangeResult !== "CONFIRMED",
    key = [s.bootId, s.wifiChangeResult, s.wifiChangeSsid].join(":"),
    before = cardDismissed("obbwCard:wifi");
  if (before === key || (!failed && cardDismissed("obbwCard:never:wifi"))) return null;
  return {
    failed,
    closed: __WEBUI_TEXT__("runtime.closed_until_wifi"),
    never: failed ? null : ["wifi", __WEBUI_TEXT__("runtime.never_wifi")],
    dismiss: () => dismissCard("obbwCard:wifi", key),
    undo: () => dismissCard("obbwCard:wifi", before),
    title: failed
      ? __WEBUI_TEXT__("shell.wifi_failed_title")
      : __WEBUI_TEXT__("shell.wifi_connected_title"),
    text: sub(
      failed
        ? __WEBUI_TEXT__("shell.wifi_failed_text")
        : __WEBUI_TEXT__("shell.wifi_connected_text"),
      [s.wifiChangeSsid],
    ),
  };
}
// Each card is moved to the view showing it: on Home with the other cards, and
// on Admin, the only page compatibility mode has, above the unlock form.
function renderResultCards(s) {
  const host = $(activeView === "admin" ? "adminLockPanel" : "grindHintCard"),
    shown = activeView === "admin" || activeView === "home";
  for (const [id, result] of [
    ["fwResult", firmwareResult],
    ["wifiResult", wifiResult],
  ]) {
    const card = $(id + "Card"),
      view = card && host && shown && result(s);
    if (!card) continue;
    card.hidden = !view;
    if (!view) continue;
    if (card.parentElement !== host.parentElement) host.before(card);
    card.classList.toggle("resultFailed", view.failed);
    $(id + "Title").textContent = view.title;
    $(id + "Text").textContent = view.text;
    const open = $(id + "Open");
    open.hidden = !view.failed || open.pathname === location.pathname;
    open.onclick = (e) => {
      e.preventDefault();
      history.pushState(null, "", open.pathname);
      renderRoute(open.pathname);
    };
    $(id + "Dismiss").onclick = () =>
      closeCard(
        card,
        view.closed,
        () => {
          view.dismiss();
          renderResultCards(s);
        },
        () => {
          view.undo();
          renderResultCards(s);
        },
        view.never,
      );
  }
}
function beginNetworkReconnectWait() {
  clearInterval(networkReconnectTimer);
  clearTimeout(networkReconnectPollTimer);
  networkReconnectWait = true;
  networkReconnectDeadline =
    Date.now() + (firmwareRestart ? FIRMWARE_RESTART_WAIT_MS : NETWORK_RECONNECT_WAIT_MS);
  setOverlayReconnectMode(true);
  if (webUiOwner) deactivateWebUi("reconnect");
  else showInactiveOverlay();
  offerOfflineView(!firmwareRestart);
  updateReconnectCountdown();
  networkReconnectTimer = setInterval(updateReconnectCountdown, 1e3);
  networkReconnectPollTimer = setTimeout(
    firmwareRestart ? pollFirmwareRestart : pollNetworkReconnect,
    2e3,
  );
}
function showInactiveOverlay() {
  const el = $("webUiInactive");
  if (!el) return;
  hideHomeBoot();
  clearTimeout(inactiveOverlayTimer);
  inactiveOverlayTimer = 0;
  setInactiveError("");
  document.body.classList.add("webUiInactive");
  // Modal: the page behind is inert.
  for (const n of el.parentElement.children) n.inert = n !== el;
  if (!el.classList.contains("isVisible")) {
    void el.offsetWidth;
    el.classList.add("isVisible");
  }
  if (networkReconnectWait) return;
  const btn = $("webUiReload");
  if (btn) {
    try {
      btn.focus({ preventScroll: true });
    } catch {
      btn.focus();
    }
  }
}
function hideInactiveOverlay() {
  const el = $("webUiInactive");
  if (!el || !el.classList.contains("isVisible")) return;
  el.classList.remove("isVisible");
  document.body.classList.remove("webUiInactive");
  offerOfflineView(false);
  // The page comes back; the fading overlay is out of focus and reach.
  for (const n of el.parentElement.children) n.inert = n === el;
  clearTimeout(inactiveOverlayTimer);
  inactiveOverlayTimer = setTimeout(() => {
    inactiveOverlayTimer = 0;
    setOverlayReconnectMode(false);
  }, 500);
}
function showPageBoot() {
  const seq = ++bootSeq;
  homeBootDone = false;
  clearTimeout(bootTimer);
  document.body.classList.add("pageLoading");
  const el = $("homeBoot");
  if (el) {
    el.style.zIndex = seq > 1 ? "20" : "39";
    el.classList.remove("hidden", "isDone");
    el.setAttribute("aria-hidden", "false");
  }
  return seq;
}
function hideHomeBoot(seq = bootSeq) {
  if (seq !== bootSeq || homeBootDone || fwReloading) return;
  const el = $("homeBoot");
  if (!el) return;
  homeBootDone = true;
  // js/launch.js holds its intro until the page is ready, then reveals it.
  document.dispatchEvent(new Event("obbwpageready"));
  void el.offsetWidth;
  el.classList.add("isDone");
  bootTimer = setTimeout(() => {
    if (seq === bootSeq) {
      el.classList.add("hidden");
      el.setAttribute("aria-hidden", "true");
      document.body.classList.remove("pageLoading");
    }
  }, 250);
}
function setOverlayOutOfReach() {
  if (networkReconnectWait) return;
  outOfReachOverlay = true;
  setInactiveHint(__WEBUI_TEXT__("shell.out_of_reach_hint"));
  showInactiveOverlay();
  offerOfflineView(true);
}
// A binary download through the device slot. Errors carry the HTTP status
// and the firmware's error code; `cache` lets immutable records (shot
// traces) come from the browser cache.
async function apiBinary(path, onProgress, cache = "no-store") {
  if (!webUiPollingActive())
    throw new Error(__WEBUI_TEXT__("runtime.this_window_is_inactive_reload_to_continue"));
  await acquireDeviceSlot();
  const ac = new AbortController(),
    timer = setTimeout(() => ac.abort(), 12e4);
  try {
    const response = await fetch(path, {
      headers: webUiHeaders(),
      signal: ac.signal,
      cache,
    });
    if (!response.ok) {
      let data = {};
      try {
        data = await response.json();
      } catch {
        // A non-JSON error body still reports the HTTP status below.
      }
      throw Object.assign(new Error(errorText(data, "HTTP " + response.status)), {
        status: response.status,
        code: data.error,
        reason: data.reason || "",
        params: data.params || null,
      });
    }
    if (!onProgress || !response.body) return await response.blob();
    const reader = response.body.getReader(),
      chunks = [];
    let loaded = 0;
    for (;;) {
      const { done, value } = await reader.read();
      if (done) break;
      chunks.push(value);
      loaded += value.byteLength;
      onProgress(loaded);
    }
    return new Blob(chunks, {
      type: response.headers.get("Content-Type") || "application/octet-stream",
    });
  } finally {
    clearTimeout(timer);
    releaseDeviceSlot();
  }
}
// Opened from a companion's page: its secure address, for Admin's link back to it.
const companionOrigin = (() => {
  try {
    const asked = new URLSearchParams(location.search).get("companion");
    if (asked === null) return "";
    history.replaceState(null, "", location.pathname + location.hash);
    const url = new URL(asked);
    return url.protocol === "https:" ? url.origin : "";
  } catch {
    return "";
  }
})();
// A companion that is not paired relays nothing, so this page cannot work through
// it; its own page says what to do. The controller's Admin routes answer with the
// same code, directly too, so only the companion's own word moves the window, and
// an older companion, which keeps proxying, never gives it.
function openCompanionPairing() {
  companionHere(true).then(
    (c) => c?.pairingRequired === true && location.replace("/__companion/?pair=1"),
  );
}
async function api(path, options = {}) {
  if (!webUiPollingActive())
    throw new Error(__WEBUI_TEXT__("runtime.this_window_is_inactive_reload_to_continue"));
  await acquireDeviceSlot();
  if (!webUiPollingActive()) {
    releaseDeviceSlot();
    throw new Error(__WEBUI_TEXT__("runtime.this_window_is_inactive_reload_to_continue"));
  }
  options.headers = webUiHeaders(options.headers);
  const powerSeconds = webUiPowerSeconds();
  if (powerSeconds) options.headers["X-WebUI-Activity"] = String(powerSeconds);
  noteUiSent(powerSeconds > 0);
  if (options.body) options.headers["Content-Type"] ??= "application/json";
  const ac = new AbortController(),
    to = setTimeout(() => ac.abort(), options.timeoutMs || 8e3);
  let response, txt;
  try {
    response = await fetch(path, Object.assign({}, options, { signal: ac.signal }));
    txt = await response.text();
  } catch (err) {
    const e = new Error(
      err && err.name === "AbortError"
        ? __WEBUI_TEXT__("runtime.device_timeout")
        : __WEBUI_TEXT__("runtime.device_unreachable"),
    );
    e.network = true;
    throw e;
  } finally {
    clearTimeout(to);
    releaseDeviceSlot();
  }
  let data;
  try {
    data = JSON.parse(txt);
  } catch {
    throw Object.assign(new Error(__WEBUI_TEXT__("runtime.invalid_response")), {
      status: response.status,
    });
  }
  if (!response.ok) {
    if (data.error === "UI_TAKEN_OVER") deactivateWebUi("takeover");
    if (data.error === "AUTH_REQUIRED") showSignIn(true);
    if (data.error === "COMPANION_NOT_PAIRED") openCompanionPairing();
    const err = new Error(errorText(data, "HTTP " + response.status));
    err.code = data.error || "";
    err.reason = data.reason || "";
    err.params = data.params || null;
    err.status = response.status;
    throw err;
  }
  return data;
}
// Offline, pages from the copy say nothing about reaching the controller.
function noteReachOk() {
  if (offlineView) return;
  if (reachFails) clearMessage();
  reachFails = 0;
  if (outOfReachOverlay) {
    outOfReachOverlay = false;
    hideInactiveOverlay();
  }
}
function noteReachFail(err) {
  clearCupWeights();
  updateHeaderSignals();
  reachFails++;
  if (reachFails >= 5) {
    if (err && err.network && !networkReconnectWait) setOverlayOutOfReach();
    else
      message(
        err && err.message ? err.message : __WEBUI_TEXT__("runtime.device_unreachable"),
        "error",
      );
  }
}
function syncAdminSessionUi(unlocked, remoteEnabled = false) {
  const on = !!unlocked || developmentMode;
  updateHomeAdminActions(on, remoteEnabled);
  document.body.classList.toggle("devBuild", developmentMode);
  const lock = $("adminLockPanel"),
    controls = $("adminControls");
  if (lock) lock.classList.toggle("hidden", on);
  if (controls) controls.classList.toggle("hidden", !on);
  diagnosticUnlocked = on;
}
function lockAdminUi() {
  if (!developmentMode) syncAdminSessionUi(false);
  const hint = $("adminConfirmHint");
  if (hint) hint.classList.add("hidden");
  [
    "adminUnlockPassword",
    "diagnosticUnlockPassword",
    "newDevicePassword",
    "confirmDevicePassword",
    "loginNewPassword",
    "loginRepeatPassword",
    "loginCurrentPassword",
    "staPassword",
  ].forEach((id) => {
    const el = $(id);
    if (el) el.value = "";
  });
  resetNetworkAddressLoaded();
}
// "direct": the companion stepped its screens aside for a direct page. The
// firmware's takeover close carries no reason text, so an empty reason
// defaults to "takeover". An installed-app page holds its overlay while
// hidden for a reclaimable loss — its return re-claims first — and while a
// visible takeover's epoch re-claim runs; every visible loss, "direct" and
// Admin keep today's explanation.
function deactivateWebUi(reason) {
  const heldOverlay = webUiEpochClaimPending;
  webUiEpochClaimPending = false;
  if (!webUiOwner || setupSession) return;
  reason ||= "takeover";
  webUiOwner = false;
  webUiInactiveReason = reason;
  stopUiStream();
  webUiActiveUntil = 0;
  clearTimeout(webUiInactivityTimer);
  webUiInactivityTimer = 0;
  stopViewPolls();
  lockAdminUi();
  setMutable(false);
  if (!(
    heldOverlay ||
    (document.hidden && webUiHoldClaim() && (reason === "inactivity" || reason === "takeover"))
  )) {
    if (reason === "direct") setInactiveHint(__WEBUI_TEXT__("runtime.opened_directly"));
    showInactiveOverlay();
  }
}
// Bounded like api(); null data means a non-JSON body.
async function fetchJson(path, options, ms = 8e3) {
  const ac = new AbortController(),
    to = setTimeout(() => ac.abort(), ms);
  try {
    const response = await fetch(path, { ...options, signal: ac.signal }),
      txt = await response.text();
    try {
      return [response, txt ? JSON.parse(txt) : {}];
    } catch {
      return [response, null];
    }
  } finally {
    clearTimeout(to);
  }
}
// The firmware serves plain HTTP, so only an https: page may have come through
// the companion; its status answers at a same-origin path.
// The companion's diagnostic log answers only a browser the controller lets open the Web UI,
// so its requests go out with this screen's session.
async function companionLog(path, body) {
  const reply = await fetch(path, {
    cache: "no-store",
    ...(body && { method: "POST", body: JSON.stringify(body) }),
    headers: webUiHeaders(body && { "Content-Type": "application/json" }),
  });
  if (!reply.ok)
    throw Object.assign(Error(String(reply.status)), await reply.json().catch(() => null));
  return reply;
}
// Notifications through the companion (docs/features/notifications.md), for this
// browser: what it chose, why that may not work, and the subscription behind it.
function pushBlocked() {
  const here = uiState.companionHere;
  if (location.protocol !== "https:" || !here) return "address";
  if (!here.paired) return "pair";
  if (!here.push?.publicKey) return "update";
  if (!("serviceWorker" in navigator && "PushManager" in window && "Notification" in window))
    return "unsupported";
  return Notification.permission === "denied" ? "denied" : "";
}
const pushAllowed = () => !pushBlocked() && Notification.permission === "granted";
let pushFailure = "";
// Why what this device chose may not be happening, in the order worth fixing.
const pushProblem = () =>
  pushBlocked() || (Notification.permission === "granted" ? pushFailure : "ask");
const pushProblemText = (problem) =>
  __WEBUI_TEXT__("settings.app_push_blocked").split("|")[
    ["address", "pair", "update", "unsupported", "denied", "ask", "controller", "failed"].indexOf(
      problem,
    )
  ];
async function pushSubscription() {
  const registration = await navigator.serviceWorker?.getRegistration();
  return (await registration?.pushManager?.getSubscription()) ?? null;
}
const pushKeyBytes = (text) =>
  Uint8Array.from(atob(text.replace(/-/g, "+").replace(/_/g, "/")), (c) => c.charCodeAt(0));
function pushKeyMatches(subscription) {
  const here = subscription?.options?.applicationServerKey,
    key = uiState.companionHere?.push?.publicKey;
  if (!here || !key) return false;
  const a = new Uint8Array(here),
    b = pushKeyBytes(key);
  return a.length === b.length && a.every((v, i) => v === b[i]);
}
function pushDeviceLabel() {
  const ua = navigator.userAgent,
    device =
      ua.match(/iPhone|iPad|Android|Macintosh|Windows|Linux/)?.[0].replace("Macintosh", "Mac") ??
      "",
    browser = ua.match(/Edg|Firefox|Chrome|Safari/)?.[0].replace("Edg", "Edge") ?? "";
  return [device, browser].filter(Boolean).join(" · ");
}
// What this device chose, kept apart from the subscription so it holds while
// notifications cannot work, on any address. The worker cannot read this store,
// so pushEnable also leaves what it registered in "push-state". A device
// subscribed before the choice was kept here wanted what that holds, or else
// the only topic there was.
const PUSH_TOPICS_KEY = "obbwPushTopics";
function pushChoose(topics) {
  try {
    localStorage.setItem(PUSH_TOPICS_KEY, JSON.stringify(topics));
  } catch {
    // Storage blocked or full: the choice applies to this page only.
  }
}
async function pushTopics() {
  try {
    const chosen = localStorage.getItem(PUSH_TOPICS_KEY);
    if (chosen) return JSON.parse(chosen);
  } catch {
    // Unreadable: what the subscription says below.
  }
  if (!(await pushSubscription())) return [];
  const state = await caches.open("push-state");
  return (await (await state.match("/topics"))?.json()) ?? ["shot_result"];
}
const pushRegister = (subscription, topics) =>
  companionLog("/__companion/push/subscribe", {
    subscription,
    topics,
    label: pushDeviceLabel(),
  });
async function pushEnable(topics) {
  const registration = await navigator.serviceWorker.ready;
  let subscription = await registration.pushManager.getSubscription();
  if (subscription && !pushKeyMatches(subscription)) {
    await subscription.unsubscribe();
    subscription = null;
  }
  const fresh = !subscription;
  subscription ??= await registration.pushManager.subscribe({
    userVisibleOnly: true,
    applicationServerKey: pushKeyBytes(uiState.companionHere.push.publicKey),
  });
  try {
    await pushRegister(subscription, topics);
  } catch (error) {
    if (fresh) await subscription.unsubscribe().catch(() => {});
    throw error;
  }
  await (await caches.open("push-state")).put("/topics", new Response(JSON.stringify(topics)));
}
async function pushDisable() {
  pushChoose([]);
  const subscription = await pushSubscription();
  if (!subscription) return;
  const { endpoint } = subscription;
  await subscription.unsubscribe();
  await companionLog("/__companion/push/unsubscribe", { endpoint });
}
// Brings this device in line with its choice; the last topic off ends the
// subscription. Without `all`, a device that looks right sends nothing.
async function pushApply(all) {
  try {
    const topics = await pushTopics();
    if (!topics.length) await pushDisable();
    else if (pushAllowed() && (all || pushFailure || !pushKeyMatches(await pushSubscription())))
      await pushEnable(topics);
    pushFailure = "";
  } catch (error) {
    pushFailure = ["AUTH_REQUIRED", "CONTROLLER_UNREACHABLE"].includes(error.error)
      ? "controller"
      : "failed";
  }
}
// One setting's change, in the tap. The choice stands whatever comes of it, and
// the tap asks for the permission even if something else is missing, since
// nothing but a tap can. Only once: Safari spends the tap on a request and
// answers any other "denied".
async function pushSetTopic(topic, wanted) {
  if (wanted && !["address", "unsupported"].includes(pushBlocked()))
    await Notification.requestPermission();
  const topics = (await pushTopics()).filter((name) => name !== topic);
  if (wanted) topics.push(topic);
  pushChoose(topics);
  await pushApply(true);
}
// Once per open of an installed app: the companion, and only it, hears that
// this device is still here, under the key it has now, and gets a receipt the
// worker could not post away from home.
async function pushReconcile() {
  await pushApply(true);
  const subscription = await pushSubscription();
  if (pushBlocked() || !subscription) return;
  const state = await caches.open("push-state"),
    receipt = await (await state.match("/received"))?.json();
  if (receipt && !receipt.acked) {
    await companionLog("/__companion/push/ack", { ...receipt, endpoint: subscription.endpoint });
    await state.put("/received", new Response(JSON.stringify({ ...receipt, acked: true })));
  }
}
let companionHereLoad = null;
function companionHere(fresh) {
  if (location.protocol !== "https:") return Promise.resolve(null);
  if (fresh || !companionHereLoad)
    companionHereLoad = fetchJson("/__companion/status", { cache: "no-store" }, 4e3)
      // A reply that did not come keeps the last good answer (I12): the
      // archive rows and a 500/1000 selection never vanish for one failure.
      // An unpaired companion or its archive off erases the offline copy.
      .then(([r, j]) => {
        const fresh = r.ok && typeof j?.paired === "boolean";
        if (fresh && (!j.paired || !j.archive?.on)) noteOfflineCopy(null);
        return (uiState.companionHere = fresh ? j : uiState.companionHere);
      })
      .catch(() => uiState.companionHere);
  return companionHereLoad;
}
// It may ask to pair unless it is paired, already asking, paired with another
// controller, or ignored here.
function companionPairable() {
  const c = uiState.companionHere;
  return (
    !!c &&
    !c.paired &&
    !["requesting", "pending", "already_paired", "ignored"].includes(c.pairing?.state)
  );
}
// The companion asks the controller; Admin approves with the code it shows.
async function pairCompanionHere() {
  const [r] = await fetchJson("/__companion/pair", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: "{}",
  }).catch(() => [{}]);
  if (!r.ok) throw new Error(__WEBUI_TEXT__("runtime.companion_pair_failed"));
  for (let i = 0; i < 10; i++) {
    await sleep(1e3);
    const p = (await companionHere(true))?.pairing;
    if (p?.state !== "requesting" && (p?.state !== "pending" || p.code)) return;
  }
}
// `claimed` is a sign-in response, which already claimed this window.
async function claimWebUiOwnership(claimed, quiet) {
  initShotFullScreen();
  // The controller keeps answering until it restarts: no claim ends that wait.
  if (firmwareRestart) return;
  if (webUiClaiming) return;
  webUiClaiming = true;
  const rec = networkReconnectWait;
  const btn = $("webUiReload");
  if (btn && !rec) btn.disabled = true;
  try {
    let data = claimed || {};
    if (!claimed) {
      const [response, json] = await fetchJson(
        "/api/v1/ui/claim",
        {
          method: "POST",
          headers: webUiHeaders({ "Content-Type": "application/json" }),
          body: "{}",
        },
        rec ? 4e3 : 8e3,
      );
      data = json;
      if (!data) throw new Error(__WEBUI_TEXT__("runtime.invalid_ownership_response"));
      if (data.error === "AUTH_REQUIRED") {
        endNetworkReconnectWait();
        showSignIn(!!sessionToken());
        return;
      }
      if (data.error === "COMPANION_NOT_PAIRED") {
        openCompanionPairing();
        return;
      }
      if (!response.ok)
        throw new Error(errorText(data, __WEBUI_TEXT__("runtime.unable_to_reload")));
    }
    endNetworkReconnectWait();
    webUiOwner = true;
    webUiInactiveReason = "";
    leaveOfflineView();
    resetWebUiInactivity();
    startUiStream();
    noteWebUiPowerActivity();
    stopViewPolls();
    hideInactiveOverlay();
    if (typeof data.compatibilityMode === "boolean" && data.compatibilityMode !== compatMode) {
      compatMode = data.compatibilityMode;
      applyCompatibilityChrome();
    }
    if (activeView) startView(activeView);
    else renderRoute(location.pathname);
  } catch (e) {
    // Offline, a quiet try out of reach leaves the copy on screen.
    if (rec || quiet) return;
    webUiOwner = false;
    webUiActiveUntil = 0;
    clearTimeout(webUiInactivityTimer);
    webUiInactivityTimer = 0;
    stopViewPolls();
    setMutable(false);
    showInactiveOverlay();
    if (e && (e.network || e.name === "AbortError" || e instanceof TypeError))
      setOverlayOutOfReach();
    else setInactiveError(e && e.message ? e.message : __WEBUI_TEXT__("runtime.unable_to_reload"));
  } finally {
    webUiClaiming = false;
    if (btn) btn.disabled = false;
  }
}
function setSignInError(text) {
  const el = $("loginError");
  if (!el) return;
  el.textContent = text || "";
  el.hidden = !text;
}
// The sign-in form lives in the inactive overlay: same brand, footer and
// focus handling, with the Reload controls hidden.
async function showSignIn(signedOut) {
  const overlay = $("webUiInactive");
  if (!overlay || !$("webUiLogin")) return;
  if (signedOut) storeSession("", false);
  // A sign-in prompt erases the offline copy: it is kept only for a remembered sign-in.
  noteOfflineCopy(null);
  // Several requests can fail at once; one sign-in form is enough.
  if (overlay.classList.contains("isLogin") && overlay.classList.contains("isVisible")) return;
  if (webUiOwner) {
    webUiOwner = false;
    stopUiStream();
    stopViewPolls();
    lockAdminUi();
    setMutable(false);
  }
  overlay.classList.add("isLogin");
  showInactiveOverlay();
  setSignInError("");
  $("loginIntro").textContent = signedOut
    ? __WEBUI_TEXT__("runtime.signed_out_hint")
    : __WEBUI_TEXT__("shell.sign_in_intro");
  $("loginPassword").focus({ preventScroll: true });
  try {
    const [, data] = await fetchJson("/api/v1/auth", { headers: webUiHeaders() });
    $("loginDevice").textContent = $("loginUser").value = data.deviceName || "";
    // The login was turned off meanwhile, or this is the setup network.
    if (!data.loginRequired) {
      overlay.classList.remove("isLogin");
      claimWebUiOwnership();
    }
  } catch {
    // The sign-in form stays usable without the device name.
  }
}
{
  const form = $("webUiLogin");
  if (form) {
    form.onsubmit = async (e) => {
      e.preventDefault();
      const password = $("loginPassword").value,
        submit = $("loginSubmit");
      if (!password) {
        setSignInError(__WEBUI_TEXT__("admin.device_password_is_required"));
        return;
      }
      submit.disabled = true;
      setSignInError("");
      try {
        const [response, json] = await fetchJson("/api/v1/auth/login", {
            method: "POST",
            headers: { [WEB_UI_CLIENT_HEADER]: webUiClientId, "Content-Type": "application/json" },
            body: body({ password, remember: $("loginRemember").checked, device: deviceLabel() }),
          }),
          data = json || {};
        if (data.error === "AUTH_NOT_REQUIRED") {
          $("webUiInactive").classList.remove("isLogin");
          return claimWebUiOwnership();
        }
        if (!response.ok) {
          setSignInError(
            data.error === "AUTH_COOLDOWN"
              ? __WEBUI_TEXT__("runtime.too_many_sign_in_attempts")
              : data.error === "DEVICE_PASSWORD_INVALID"
                ? __WEBUI_TEXT__("runtime.wrong_device_password")
                : errorText(data, __WEBUI_TEXT__("runtime.unable_to_reload")),
          );
          return;
        }
        storeSession(data.token, !!data.remember);
        $("loginPassword").value = "";
        $("webUiInactive").classList.remove("isLogin");
        await claimWebUiOwnership(data.active ? data : undefined);
      } catch {
        setSignInError(__WEBUI_TEXT__("runtime.device_unreachable"));
      } finally {
        submit.disabled = false;
      }
    };
    $("loginShow").onclick = () => {
      const input = $("loginPassword"),
        reveal = input.type === "password";
      input.type = reveal ? "text" : "password";
      $("loginShow").textContent = reveal
        ? __WEBUI_TEXT__("shell.hide")
        : __WEBUI_TEXT__("shell.show");
      $("loginShow").setAttribute("aria-pressed", String(reveal));
    };
    $("loginForgot").onclick = () => {
      const help = $("loginHelp");
      help.hidden = !help.hidden;
      $("loginForgot").setAttribute("aria-expanded", String(!help.hidden));
    };
  }
}
// A pending Home Assistant pairing request, shown on every view while this
// window holds control; the code matches the one Home Assistant shows.
let pairShownId = 0,
  pairUntil = 0,
  pairTimer = 0;
function paintPairExpiry() {
  const left = Math.max(0, Math.ceil((pairUntil - Date.now()) / 1000));
  $("pairExpires").textContent = sub(__WEBUI_TEXT__("runtime.pairing_expires_in"), [
    Math.floor(left / 60) + ":" + pad2(left % 60),
  ]);
}
function applyPairingPrompt(access) {
  const dialog = $("pairDialog");
  if (!dialog) return;
  const id = webUiOwner && access && access.login ? access.pairId || 0 : 0;
  if (!id) {
    if (dialog.open) dialog.close();
    clearInterval(pairTimer);
    pairShownId = 0;
    return;
  }
  if (id === pairShownId) return;
  pairShownId = id;
  pairUntil = Date.now() + (access.pairRemainingS || 0) * 1000;
  $("pairCode").replaceChildren(
    ...String(access.pairCode || "")
      .split("")
      .map((digit) => {
        const cell = document.createElement("span");
        cell.textContent = digit;
        return cell;
      }),
  );
  paintPairExpiry();
  clearInterval(pairTimer);
  pairTimer = setInterval(paintPairExpiry, 1000);
  // A tap outside never dismisses the request: once hidden it cannot come back.
  if (!dialog.open) openModal(sheetDialog(dialog, true));
}
async function decidePairing(allow) {
  const id = pairShownId;
  $("pairDialog").close();
  clearInterval(pairTimer);
  try {
    await api("/api/v1/auth/pairing", { method: "POST", body: body({ id, allow }) });
    message(
      allow
        ? __WEBUI_TEXT__("runtime.home_assistant_connected")
        : __WEBUI_TEXT__("runtime.home_assistant_denied"),
      "ok",
    );
  } catch (e) {
    message(
      formatCommandError(__WEBUI_TEXT__("runtime.could_not_answer_home_assistant"), e),
      "error",
    );
  }
}
// The device forgets this session; the reload then shows the sign-in page.
{
  const out = $("footerSignOut");
  if (out)
    out.onclick = async () => {
      if (
        !(await askConfirm(
          __WEBUI_TEXT__("runtime.sign_out_confirm"),
          __WEBUI_TEXT__("shell.sign_out"),
        ))
      )
        return;
      await pushDisable().catch(() => {});
      await api("/api/v1/auth/logout", { method: "POST", body: "{}" }).catch(() => {});
      storeSession("", false);
      location.reload();
    };
}
{
  const allow = $("pairAllow"),
    deny = $("pairDeny");
  if (allow) allow.onclick = () => decidePairing(true);
  if (deny) deny.onclick = () => decidePairing(false);
  // Escape only hides this request; the countdown stops with it.
  if (allow) $("pairDialog").oncancel = () => clearInterval(pairTimer);
}
function body(values) {
  return JSON.stringify(values);
}
function number(id) {
  return Number($(id).value);
}
function sToMs(id) {
  return Math.round(number(id) * 1000);
}
// Home frames call this several times a second: the control sweep runs only
// when mutability or ownership changed, or when a newly mounted view asks.
// Applies the lock state to every control under root: the full sweep when
// mutability or ownership changes, and the controls a view rebuilds later
// (device rows, record rows, chart filters) as soon as they exist.
function lockControls(root) {
  root.querySelectorAll("input,select,button").forEach((e) => {
    if (e.closest("#message")) return;
    if (e.classList.contains("textLock")) {
      e.disabled = !webUiOwner;
      return;
    }
    if (e.id === "liveShotClose" || e.id === "liveShotOpen") return;
    if (
      e.classList.contains("taskProfilerCtl") ||
      e.classList.contains("scaleProfileCtl") ||
      e.classList.contains("bleTestCtl") ||
      e.closest("#auditPanel>.btnBar")
    ) {
      // Data-painted controls: the diagnostic stream recomputes their
      // enabled state (ownership plus data preconditions such as a
      // non-empty audit log), so a mutability sweep may only disable them.
      if (!webUiOwner) e.disabled = true;
      return;
    }
    if (e.classList.contains("diagCtl")) {
      e.disabled = !webUiOwner;
      return;
    }
    if (e.closest("#adminLockPanel,#uiOverridePanel")) {
      e.disabled = !webUiOwner;
      return;
    }
    if (e.dataset.dirty != null) {
      e.disabled = !controlsMutable || e.dataset.dirty != 1;
      return;
    }
  });
}
let sweptMutable = null;
function setMutable(enabled, mounted) {
  const canEdit = !!enabled && webUiOwner;
  const was = controlsMutable;
  controlsMutable = canEdit;
  if (!mounted && sweptMutable === canEdit + "/" + webUiOwner) return;
  sweptMutable = canEdit + "/" + webUiOwner;
  if (was !== canEdit) renderHomePresetAccordion();
  lockControls($("app"));
  [
    "workflowPanel",
    "dateTimePanel",
    "frontendPanel",
    "networkPanel",
    "accessPanel",
    "firmwareModePanel",
    "blePanel",
    "powerPanel",
  ].forEach((id) => {
    const el = $(id);
    if (el) el.classList.toggle("locked", !canEdit);
  });
  if ($("staPassword")) updateNetworkPasswordState();
  if ($("staIpMode")) updateStaticIpFieldsState();
  if ($("autoTare")) updateConfigGroups();
  updatePresetActionButtons();
  updateWifiSleepState();
  updateTimezoneControls();
  if (was !== canEdit && activeView === "stats" && $("shotRows")) renderShots();
}
const BREW_CONTROL_IDS = [
  "brewByWeight",
  "doseG",
  "goalWeightG",
  "ratioLinked",
  "recipeRatio",
  "operationalWallS",
  "bbwProtectionS",
  "fastExtractionGuardEnabled",
  "fastBeforeS",
  "fastMarginG",
  "slowExtractionGuardEnabled",
  "slowAfterS",
  "slowMarginG",
  "fastRampS",
  "fastCurve",
  "fastCurveHardness",
  "fastCurveHardnessRange",
  "slowRampS",
  "slowCurve",
  "slowCurveHardness",
  "slowCurveHardnessRange",
  "grindHintsEnabled",
  "scaleLossFixedS",
  "laMarzoccoBrewTargetC",
  "laMarzoccoSteamEnabled",
  "laMarzoccoSteamLevel",
];
function settingsSectionOf(id) {
  if (BREW_CONTROL_IDS.includes(id)) return "brew";
  return id.startsWith("laMarzocco") ? "laMarzocco" : "config";
}
// The browser-local "This device" group (data-g=app) and the Mahlkönig
// grinder's own forms (.gbsLocal: their actions post on their own) sit inside
// #workflowPanel but never join a controller section sweep.
function settingsSectionEls(section) {
  return [
    ...document.querySelectorAll(
      "#workflowPanel input,#workflowPanel select,#workflowPanel textarea",
    ),
  ].filter(
    (el) => el.id && !el.closest("[data-g=app],.gbsLocal") && settingsSectionOf(el.id) === section,
  );
}
function snapshotControls(els) {
  const s = {};
  els.forEach((el) => {
    if (el.id) s[el.id] = el.type === "checkbox" ? el.checked : el.value;
  });
  return s;
}
function restoreSnapshot(s) {
  if (!s) return;
  for (const id in s) {
    const el = $(id);
    if (!el) continue;
    if (el.type === "checkbox") el.checked = s[id];
    else el.value = s[id];
  }
}
function updateScalePreferenceOptions() {
  const sel = $("scalePreference");
  if (!sel) return;
  [...sel.options].forEach((o) => {
    o.disabled = !controlsMutable;
  });
  sel.disabled = !controlsMutable;
  const bootstrap = sel.value === "prefer" || sel.value === "only",
    preferred = $("preferredScaleSelect"),
    empty = preferred && [...preferred.options].find((o) => o.value === ""),
    hint = $("preferredScaleBootstrapHint");
  if (empty)
    empty.textContent = bootstrap
      ? __WEBUI_TEXT__("runtime.first_detected")
      : __WEBUI_TEXT__("runtime.no_preferred");
  if (hint)
    hint.textContent = bootstrap
      ? __WEBUI_TEXT__("runtime.first_detected_is_shown_until_a_compatible")
      : __WEBUI_TEXT__("runtime.first_available_does_not_save_a_preferred");
}
function clearBrewDirty() {
  uiState.brewDirty = false;
}
// Live brew warnings: the save validator's verdict, rendered in yellow while
// editing instead of red after Save. Same rules, same edited-field
// attribution — only the presentation differs, so the preview can never
// drift from what Save would reject.

// Re-point an input's aria pairing at whichever message smalls remain in its
// label — yellow survivors after a red clear, red survivors after a yellow
// clear, or nothing (attributes removed).
function refreshFieldAria(el) {
  const warnIds = [
    ...(el.closest("label") || el.parentElement).querySelectorAll(
      "small.fieldWarning,small.fieldError",
    ),
  ].map((s) => s.id);
  if (warnIds.length) {
    el.setAttribute("aria-invalid", "true");
    el.setAttribute("aria-describedby", warnIds.join(" "));
  } else {
    el.removeAttribute("aria-invalid");
    el.removeAttribute("aria-describedby");
  }
}
function clearBrewWarningsDom() {
  // Only the ones refreshBrewWarnings added: other notes share the look.
  document.querySelectorAll('#workflowPanel [id^="brewWarn"]').forEach((e) => e.remove());
  document.querySelectorAll("#workflowPanel .fieldWarn").forEach((e) => {
    e.classList.remove("fieldWarn");
    refreshFieldAria(e);
  });
  $("brewConflictChip")?.classList.add("hidden");
}
function clearBrewWarnings() {
  uiState.brewWarnSig = "";
  clearBrewWarningsDom();
}
function invalidateSettingsHydration() {
  configLoaded = false;
  formRev = 0;
}
let bbwFormPresetId = 0,
  dripFieldsPresetId = 0;
function updateBbwControls() {
  if (!$("brewByWeight")) return;
  const on = !!$("brewByWeight").checked;
  document.querySelectorAll(".bbwLearning").forEach((el) => {
    const hidden = !on;
    el.classList.toggle("hidden", hidden);
    el.querySelectorAll("input,button,select").forEach(
      (input) => (input.disabled = hidden || !controlsMutable),
    );
  });
  const c =
    uiState.bbwReadback && uiState.bbwReadback.bbwPresetId === bbwFormPresetId
      ? uiState.bbwReadback
      : null;
  const use = c && c.bbwEwmaOffsetG;
  $("learnedOffsetG").textContent = typeof use === "number" ? num(use, 2) : "—";
  renderSettings(c);
  if (c && c.bbwPresetId !== dripFieldsPresetId) {
    dripFieldsPresetId = c.bbwPresetId;
    for (const id of ["dripSetG", "alphaSet"]) delete $(id).dataset.edited;
  }
  // The set fields follow the values in use until the owner edits them;
  // an edit typed back to the value in use leaves nothing to apply.
  for (const [id, v] of [
    ["dripSetG", use],
    ["alphaSet", c && c.bbwAlpha],
  ]) {
    if (typeof v !== "number") continue;
    if ($(id).dataset.edited && parseFloat($(id).value) === v) delete $(id).dataset.edited;
    if (document.activeElement !== $(id) && !$(id).dataset.edited) $(id).value = v.toFixed(2);
  }
  const blocked = !on || !controlsMutable || uiState.brewDirty || !c;
  for (const [id, button, undo] of [
    ["dripSetG", "dripSetButton", "dripUndoButton"],
    ["alphaSet", "alphaSetButton", "alphaUndoButton"],
  ]) {
    $(button).disabled = blocked || $(id).value.trim() === "" || !$(id).validity.valid;
    // Discarding an edit is the recovery action: it stays available for an
    // empty or invalid field.
    $(undo).disabled = blocked;
  }
  $("dripQuickStartButton").disabled = blocked;
}
function soundAlertsAreOn() {
  return !!$("soundAlertsEnabled")?.checked;
}
function updateBuzzerAlertVisibility(s) {
  document.querySelectorAll(".buzzerOpt").forEach((e) => {
    e.classList.toggle("hidden", !s);
    e.querySelectorAll("input,button,select").forEach((i) => {
      i.disabled = !s || !controlsMutable || !soundAlertsAreOn();
    });
  });
  updateScaleIncapableAlertControls(s);
}
function updateScaleIncapableAlertControls(buzzerOn) {
  const el = $("alertOutputChannel");
  const scaleOnly = !!buzzerOn && el && el.value === "scale_only";
  document.querySelectorAll(".scaleIncapableOpt").forEach((e) => {
    // A sub-option (data-parent) also follows its parent alert switch.
    const off =
      scaleOnly ||
      (!!e.dataset.parent && !$(e.dataset.parent).checked) ||
      ("cloud" in e.dataset && document.documentElement.classList.contains("laMarzoccoNoCloud"));
    e.classList.toggle("fieldOff", off);
    e.querySelectorAll("input,select").forEach((i) => {
      i.disabled = !buzzerOn || off || !controlsMutable || !soundAlertsAreOn();
    });
  });
}
function updateBullseyeControls() {
  const wrap = document.querySelector(".bullseyeOpt"),
    check = $("bullseyeMelodyEnabled"),
    tune = $("bullseyeRtttl"),
    tuneWrap = $("bullseyeTuneWrap");
  if (!wrap || !check || !tune) return;
  const buzzerVisible = !wrap.classList.contains("hidden"),
    available =
      buzzerVisible &&
      controlsMutable &&
      soundAlertsAreOn() &&
      $("alertOutputChannel").value === "buzzer_only";
  wrap.classList.toggle("fieldOff", !available);
  check.disabled = !available;
  tune.readOnly = !available || !check.checked;
  if (tuneWrap) tuneWrap.classList.toggle("fieldOff", tune.readOnly);
}
function updateConfigGroups() {
  if (!$("autoTare")) return;
  updateScalePreferenceOptions();
  const alertBox = document.querySelector(".soundAlertOpt"),
    alertsOff = !soundAlertsAreOn();
  if (alertBox) {
    alertBox.classList.toggle("fieldOff", alertsOff);
    alertBox.querySelectorAll("input,select").forEach((i) => {
      i.disabled = !controlsMutable || alertsOff;
    });
  }
  const wrap = $("alertOutputChannel") && $("alertOutputChannel").closest(".buzzerOpt");
  const buzzerVisible = !!wrap && !wrap.classList.contains("hidden");
  updateScaleIncapableAlertControls(buzzerVisible);
  const apply = (cls, off) => {
    document.querySelectorAll("." + cls).forEach((e) => {
      e.classList.toggle("fieldOff", off);
      e.querySelectorAll("input,select").forEach((i) => {
        if (controlsMutable) i.disabled = off || (alertsOff && !!e.closest(".soundAlertOpt"));
      });
    });
  };
  apply("retareOpt", !$("autoRetare").checked);
  apply("tareOpt", !$("autoTare").checked);
  apply("paddleOpt", $("paddleReturnReminder")?.value === "0");
  apply("fastGuardOpt", !$("fastExtractionGuardEnabled").checked);
  apply("laMarzoccoSteamLevelOpt", !$("laMarzoccoSteamEnabled")?.checked);
  apply("touchStopOpt", !$("brewByWeight").checked || !$("avoidAccidentalTouchEnabled").checked);
  apply("slowGuardOpt", !$("slowExtractionGuardEnabled").checked);
  apply("rinseFlickOpt", !$("rinseEnabled").checked);
  apply("noScaleGuardOpt", $("noScaleBbwMode").value === "off");
  apply("cupProtectOpt", !$("cupProtectionEnabled") || !$("cupProtectionEnabled").checked);
  $("scaleLossOffNote").hidden = $("autoToManualGuardEnabled").checked;
  updateBullseyeControls();
  updateBbwControls();
}
function extRate(v) {
  return ["disabled", "slow", "medium", "fast", "rapid"].includes(v) ? v : "fast";
}
function formNumber(id) {
  const el = $(id);
  if (!el) return NaN;
  const v = Number(el.value);
  return Number.isFinite(v) ? v : NaN;
}
// Figures, dates and plurals in the page's language: docs/LOCALIZATION.md.
// Exports, form values, SVG and CSS keep plain toFixed and ISO dates.
// Two tags for one written language: es-MX and es, but not zh-TW and zh-Hans.
function sameLanguage(...tags) {
  try {
    const [a, b] = tags.map((tag) => new Intl.Locale(tag).maximize());
    return a.language === b.language && a.script === b.script;
  } catch {
    return false; // A browser may list tags that Intl does not accept.
  }
}
const locale = __WEBUI_LOCALE__,
  localeTag = locale.intl || locale.locale,
  // The reader's own regional variant of the language orders dates their way.
  dateTag = navigator.languages?.find((tag) => sameLanguage(tag, localeTag)) || localeTag,
  numberingSystem = locale.numbering || "latn",
  numberFormat = (options) =>
    new Intl.NumberFormat(localeTag, { numberingSystem, useGrouping: false, ...options }),
  // What each character of a plain figure is written as: digits, then "." and "-",
  // which a right-to-left language needs marked to stay before its number.
  figures = Array.from({ length: 10 }, (_, i) => numberFormat().format(i)).concat(
    numberFormat()
      .formatToParts(0.5)
      .find((p) => p.type === "decimal").value,
    numberFormat().format(-1).replace(numberFormat().format(1), ""),
  ),
  percentText = numberFormat({ style: "percent" }).format(0).replace(figures[0], "{0}"),
  pluralRules = new Intl.PluralRules(localeTag),
  dateFormats = {},
  UNIT = {
    g: __WEBUI_TEXT__("runtime.g"),
    s: __WEBUI_TEXT__("runtime.s"),
    gPerS: __WEBUI_TEXT__("runtime.g_per_s"),
    ms: __WEBUI_TEXT__("runtime.ms"),
    min: __WEBUI_TEXT__("runtime.min"),
    kib: __WEBUI_TEXT__("runtime.kib"),
  };
// Rounds exactly as toFixed, so a figure reads the same in every language.
const num = (v, places) =>
  (places === undefined ? String(v) : v.toFixed(places)).replace(
    /[\d.-]/g,
    (c) => figures["0123456789.-".indexOf(c)],
  );
// Fills a text's {0}, {1}… from a list, or its {name}s from an object; numbers
// are written as figures.
const sub = (t, vals) =>
  t.replace(/\{(\w+)\}/g, (_, i) => (typeof vals[i] === "number" ? num(vals[i]) : vals[i]));
// The form of a counted text for n, which is its {0}; later values follow.
const plural = (forms, n, ...vals) =>
  sub(forms[pluralRules.select(n)] || forms.other, [n, ...vals]);
const percent = (v) => sub(percentText, [v]);
const unitSpace = locale.unitSpace ?? " ";
const withUnit = (v, unit) => v + unitSpace + unit;
// The same as HTML, with the unit set small.
const smallUnit = (v, unit) => `${v}<small>${escHtml(unitSpace + unit)}</small>`;
function formatDate(at, options) {
  const key = JSON.stringify(options);
  dateFormats[key] ??= new Intl.DateTimeFormat(dateTag, { numberingSystem, ...options });
  return dateFormats[key].format(at);
}
// Rounds as the decimal reads: 36.05 g is the double 36.0499…, which toFixed(1)
// and Math.round(v * 10) push down to 36.0 while the firmware rounds it up.
// The nudge absorbs only that representation error.
function roundTo(v, places = 1) {
  const p = 10 ** places;
  return (Math.sign(v) * Math.round(Math.abs(v) * p + 1e-7)) / p;
}
function fixed(v, places = 1) {
  return num(roundTo(v, places), places);
}
// The page takes on the language it speaks. The worker cannot read this page's
// storage, so it finds the language in "push-state"; a file that failed to load
// is asked for once more, and only then does the page load again.
function applyLanguage() {
  const root = document.documentElement;
  root.lang = locale.locale;
  root.dir = locale.direction;
  if (locale.letterSpacing === false) root.dataset.tracking = "none";
  if (locale.uppercase === false) root.dataset.caps = "none";
  const { tag } = globalThis.obbwLanguages || {};
  try {
    // Set only while a second load follows, so a page never reloads twice.
    const again = sessionStorage.getItem("obbwLanguageRetry");
    sessionStorage.removeItem("obbwLanguageRetry");
    if (tag && tag !== locale.locale && !again)
      fetchLanguage(tag, ["core"], "reload").then((ok) => {
        if (!ok || hasUnsavedEdits()) return;
        sessionStorage.setItem("obbwLanguageRetry", "1");
        location.reload();
      });
  } catch {
    // Storage blocked: the page stays in the built-in language.
  }
}
async function noteLanguage() {
  const state = await caches.open("push-state"),
    noted = await (await state.match("/language"))?.json();
  if (noted !== locale.locale)
    await state.put("/language", new Response(JSON.stringify(locale.locale)));
}
function languageUrl(tag, part) {
  return `/i18n/${tag}.${part}.js?v=${ASSET_TAG}`;
}
// Whether a language's files are in this browser's cache, loading the missing
// ones; a cut or failed answer counts as missing.
async function fetchLanguage(tag, files = ["core", "views"], cache = "default") {
  const whole = async (part) => {
    const response = await fetch(languageUrl(tag, part), { cache });
    return response.ok && (await response.text()).endsWith("})");
  };
  return Promise.all(files.map(whole)).then(
    (parts) => parts.every(Boolean),
    () => false,
  );
}
// The texts of every view but Home, once, before the first of them loads. After
// two failures those views are the built-in language's.
let viewTexts = null;
function loadViewTexts(again = true) {
  if (!globalThis.obbwTexts) return Promise.resolve();
  return (viewTexts ??= new Promise((done) => {
    const script = document.createElement("script");
    script.src = languageUrl(locale.locale, "views") + (again ? "" : "&again");
    script.onload = done;
    script.onerror = () => {
      script.remove();
      viewTexts = null;
      done(again ? loadViewTexts(false) : undefined);
    };
    document.head.append(script);
  }));
}
// A language other than the built-in one: its texts are here before this module
// runs (js/launch.js), so the shell changes while the loading screen covers it.
// The list follows gen_web_ui.js moveShellTexts: one entry per attribute that
// holds a text and per text node with more than spaces, 0 to leave one alone.
function localizeShell(texts) {
  const places = [],
    walker = document.createTreeWalker(document, NodeFilter.SHOW_ELEMENT | NodeFilter.SHOW_TEXT);
  for (let node; (node = walker.nextNode());)
    if (node.nodeType === Node.ELEMENT_NODE)
      for (const a of node.attributes) {
        if (/^(?:title|placeholder|aria-label|alt|data-label)$/.test(a.name)) places.push(a);
      }
    else if (/\S/.test(node.data)) places.push(node);
  if (places.length === texts.length)
    places.forEach((place, i) => texts[i] && (place.nodeValue = texts[i]));
}
// The ratio a linked recipe holds, read from its 0.1 g fields: the simplest,
// to three decimals, that explains them in either direction (35.9 g from
// 18.0 g is 1:2, as 17.95 g reads 18.0 g), so a reload never drifts it.
function linkedRatio(dose, goal) {
  for (const places of [1, 2, 3]) {
    const r = roundTo(goal / dose, places);
    if (r > 0 && (roundTo(dose * r) === goal || roundTo(goal / r) === dose)) return r;
  }
  return goal / dose;
}
function updateStaticIpFieldsState() {
  if (!$("staIpMode")) return;
  const on = $("staIpMode").value === "static";
  document.querySelectorAll(".staticIpOpt").forEach((e) => {
    e.classList.toggle("fieldOff", !on);
    e.querySelectorAll("input").forEach((i) => {
      i.disabled = !controlsMutable || !on;
    });
  });
}
function updateStateTone(s) {
  const sr = $("scaleRow");
  if (sr) sr.classList.toggle("lampBad", !(s.scale && s.scale.available));
  const cr = $("cupRow");
  if (cr) {
    // Mirrors cupStartGuardWouldBlock(): red only when the firmware refuses
    // the shot, amber when a shot can start without a confirmed cup or the
    // cup on the scale was not zeroed.
    const cp = s.cupPresence || {},
      k = s.config || {},
      scale = !!(s.scale && s.scale.available),
      present = scale && (cp.state === "PRESENT" || !!cp.present),
      blocks =
        scale &&
        !present &&
        !!k.cupProtectionEnabled &&
        !!k.requireCupToStart &&
        k.brewByWeight !== false;
    cr.classList.toggle("lampBad", blocks);
    cr.classList.toggle("lampWarn", (!present && !blocks) || cupNeedsRetare(s));
  }
}
function updateNetworkPasswordState() {
  if (!$("staPassword")) return;
  $("staPassword").disabled = !controlsMutable || $("staOpen").checked;
}
function updateWifiSleepState() {
  const el = $("staWifiSleep");
  if (el) el.disabled = !controlsMutable || !uiState.savedStaSsid;
}

// rev counts real preset changes, so renderers compare a number instead of
// re-serializing every preset on each stream frame.
let presetState = { activeId: 0, items: [], selectedId: 0, rev: 0 },
  presetsLoaded = false,
  presetsSeen = null,
  presetsJson = "",
  presetCardsSig = "";
// A factory preset still under its factory name reads in the page's language;
// what is stored, sent and exported keeps the name fillFactoryShotPreset wrote.
const FACTORY_PRESETS = new Map([
  ["Double · Adaptive", __WEBUI_TEXT__("runtime.preset_double_adaptive")],
  ["Double · Fixed", __WEBUI_TEXT__("runtime.preset_double_fixed")],
  ["Single · Adaptive", __WEBUI_TEXT__("runtime.preset_single_adaptive")],
  ["Single · Fixed", __WEBUI_TEXT__("runtime.preset_single_fixed")],
  ["Ristretto", __WEBUI_TEXT__("runtime.preset_ristretto")],
  ["Manual", __WEBUI_TEXT__("runtime.preset_manual")],
]);
const presetLabel = (name) => FACTORY_PRESETS.get(name) ?? name ?? "";
function presetSummary(p) {
  const n = (v) => (Number.isFinite(+v) ? +(+v).toFixed(1) : "?");
  return sub(__WEBUI_TEXT__("runtime.preset_meta"), [
    n(p.doseG),
    n(p.goalWeightG),
    brewRatio(p.goalWeightG, p.doseG),
    n(p.fastBeforeS),
    n(p.slowAfterS),
  ]);
}
// Yield over dose, "2.0" for 36 g from 18 g; "?" while either is unknown.
function brewRatio(yieldG, doseG) {
  return yieldG > 0 && doseG > 0 ? fixed(yieldG / doseG) : "?";
}
function presetBadge(p) {
  if (!p.brewByWeight) return __WEBUI_TEXT__("runtime.manual");
  return p.fastExtractionGuardEnabled || p.slowExtractionGuardEnabled
    ? __WEBUI_TEXT__("runtime.badge_adaptive")
    : __WEBUI_TEXT__("runtime.badge_fixed");
}
function presetCardDot() {
  const dot = document.createElement("span");
  dot.className = "presetCardDot";
  dot.setAttribute("aria-hidden", "true");
  return dot;
}
function renderPresetCards(targetId) {
  const el = $(targetId);
  const defaultPresetId = homeStatusCache()?.config?.defaultPresetId || 0,
    sig = [presetState.rev, presetState.activeId, presetState.selectedId, defaultPresetId].join();
  // An inline rename in progress owns its card until it finishes.
  if (!el || el.querySelector(".presetRenameInline") || sig === presetCardsSig) return;
  presetCardsSig = sig;
  el.replaceChildren();
  for (const p of presetState.items) {
    const card = document.createElement("article");
    card.className =
      "presetCard" +
      (p.id === presetState.activeId ? " active" : "") +
      (p.id === presetState.selectedId ? " selected" : "");
    card.dataset.id = String(p.id);
    card.appendChild(presetCardDot());
    const titleRow = document.createElement("div");
    titleRow.className = "presetCardTitleRow";
    const title = document.createElement("button");
    title.type = "button";
    title.className = "presetCardTitle";
    title.textContent = presetLabel(p.name);
    title.title = __WEBUI_TEXT__("runtime.rename");
    title.onclick = (e) => {
      e.stopPropagation();
      startRenamePreset(p, title);
    };
    const badge = document.createElement("span");
    badge.className = "presetCardBadge";
    badge.textContent = presetBadge(p);
    titleRow.appendChild(title);
    // The scale-connect default: a chip left of the shot-type badge.
    if (p.id === defaultPresetId) {
      const chip = document.createElement("span");
      chip.className = "presetDefaultChip";
      chip.title = __WEBUI_TEXT__("runtime.default_preset_chip_title");
      chip.textContent = __WEBUI_TEXT__("runtime.default_preset_chip");
      titleRow.appendChild(chip);
    }
    titleRow.appendChild(badge);
    const meta = document.createElement("div");
    meta.className = "presetCardMeta";
    meta.textContent = presetSummary(p);
    card.appendChild(titleRow);
    card.appendChild(meta);
    card.onclick = () => applyPreset(p.id);
    // Keyboard users load a card like a click; the title keeps its own rename.
    card.tabIndex = 0;
    card.onkeydown = (e) => {
      if (e.target === card && (e.key === "Enter" || e.key === " ")) {
        e.preventDefault();
        applyPreset(p.id);
      }
    };
    el.appendChild(card);
  }
}
// One row per distinct cut weight, so nothing reads "off": a side that is off
// cuts at the target, so its time joins the target row. Fixed has one weight
// and Manual (timer only) none.
function guardRuleRows(m) {
  if (!m || m.mode === "empty") return [];
  const g = (v) => (Number.isFinite(v) ? axisLabel(v, UNIT.g) : "—"),
    b = (v) => `<b>${escHtml(g(v))}</b>`,
    also = (text) => `<span class="guardAlso">${text}</span>`,
    row = (c, icon, n, r) => {
      const el = document.createElement("div"),
        name = document.createElement("span"),
        rule = document.createElement("span");
      el.className = "guardRow " + c;
      name.className = "guardName";
      if (icon) {
        const ico = document.createElement("i");
        ico.setAttribute("aria-hidden", "true");
        ico.innerHTML = `<svg><use href="#${icon}"/></svg>`;
        name.append(ico);
      }
      name.append(n);
      rule.className = "guardRule";
      rule.innerHTML = r;
      el.append(name, rule);
      return el;
    };
  if (m.mode === "timerOnly")
    return [
      row(
        "guardManual",
        "g-manual",
        __WEBUI_TEXT__("home.rule_manual"),
        homeFrame?.status.machineType === "momentary"
          ? __WEBUI_HTML__("home.rule_manual_switch_hint")
          : __WEBUI_HTML__("home.rule_manual_hint"),
      ),
    ];
  if (!m.fast && !m.slow)
    return [
      row(
        "guardBbw guardFixed",
        "",
        g(m.goal),
        sub(__WEBUI_HTML__("home.rule_every_shot"), [escHtml(g(m.goal))]),
      ),
    ];
  const both = m.fast && m.slow;
  return [
    m.fast &&
      row(
        "guardFast",
        "g-fast",
        sub(__WEBUI_TEXT__("home.rule_before"), [m.t1]),
        sub(__WEBUI_HTML__("home.rule_fast"), [b(m.ceil)]),
      ),
    row(
      "guardBbw",
      "g-recipe",
      both
        ? sub(__WEBUI_TEXT__("home.rule_between"), [m.t1, m.t2])
        : m.slow
          ? sub(__WEBUI_TEXT__("home.rule_until"), [m.t2])
          : sub(__WEBUI_TEXT__("home.rule_from"), [m.t1]),
      sub(__WEBUI_HTML__("home.rule_stops_at"), [b(m.goal)]) +
        (both
          ? ""
          : m.slow
            ? also(sub(__WEBUI_HTML__("home.rule_also_fast"), [m.t1]))
            : also(sub(__WEBUI_HTML__("home.rule_also_slow"), [m.t2]))),
    ),
    m.slow &&
      row(
        "guardSlow",
        "g-slow",
        sub(__WEBUI_TEXT__("home.rule_after"), [m.t2]),
        sub(__WEBUI_HTML__("home.rule_slow"), [b(m.floor)]),
      ),
  ].filter(Boolean);
}
function renderHomePresetAccordion() {
  const el = $("homePresetAcc");
  if (!el) return;
  const canSelect = controlsMutable,
    locked = !appSetting("presetUnlocked"),
    openId = homeAccPendingId || presetState.activeId,
    home = homeStatusCache(),
    // The preset the next scale connection will switch to, once per start.
    nextId = home?.defaultPresetPending && !home.scale?.available ? home.config.defaultPresetId : 0,
    sig = JSON.stringify([openId, canSelect, locked, liveRuleModel, presetState.rev, nextId]);
  if (sig === homeAccSig) return;
  homeAccSig = sig;
  renderPresetLock(locked);
  const focusIdx = [...el.querySelectorAll(".presetAccHead")].indexOf(document.activeElement),
    have = new Map([...el.children].map((n) => [n.dataset.id, n])),
    nodes = [];
  for (const p of presetState.items) {
    const active = p.id === openId,
      key = String(p.id);
    let item = have.get(key);
    if (!item) {
      item = document.createElement("div");
      item.className = "presetAccItem";
      item.dataset.id = key;
      const head = document.createElement("button");
      head.type = "button";
      head.className = "presetAccHead";
      const dot = document.createElement("span");
      dot.className = "presetAccDot";
      dot.setAttribute("aria-hidden", "true");
      const name = document.createElement("span");
      name.className = "presetAccName";
      const badge = document.createElement("span");
      badge.className = "presetAccBadge";
      badge.setAttribute("aria-live", "polite");
      const next = document.createElement("small");
      next.className = "presetAccNext";
      head.append(dot, name, badge, next);
      // Locked, holding an inactive preset is how you switch to it: the row
      // fills like a progress bar, and a finished hold lands without a fade.
      pressAndHold(
        head,
        () => !appSetting("presetUnlocked") && !item.classList.contains("open") && !head.disabled,
        (v) => {
          item.style.setProperty("--hold", v);
          item.classList.toggle("holding", v > 0);
        },
        () => {
          item.classList.add("held");
          applyPreset(p.id);
        },
      );
      const panel = document.createElement("div");
      panel.className = "presetAccPanel";
      const panelIn = document.createElement("div");
      panelIn.className = "presetAccPanelIn";
      const rows = document.createElement("div");
      rows.className = "presetAccRows";
      rows.setAttribute("aria-live", "polite");
      const graph = document.createElement("div");
      graph.className = "presetAccGraph";
      graph.id = "presetAccGraph" + key;
      const readout = document.createElement("p");
      readout.className = "presetAccReadout";
      const start = document.createElement("p");
      start.className = "presetAccStart";
      // The graph, its readout and pace note stay folded under a chevron.
      const t = escHtml(__WEBUI_TEXT__("runtime.preset_graph"));
      panelIn.innerHTML = `<div class="presetAccMore"><div></div></div><button type="button" class="presetAccToggle" title="${t}" aria-label="${t}"><svg viewBox="0 0 24 24" aria-hidden="true"><path d="m6 9 6 6 6-6"/></svg></button>`;
      panelIn.firstChild.firstChild.append(graph, readout, start);
      panelIn.prepend(rows);
      panelIn.lastChild.onclick = (e) =>
        (e.currentTarget.ariaExpanded = item.classList.toggle("full")) && graph._draw();
      panel.appendChild(panelIn);
      item.append(head, panel);
      el.appendChild(item);
    }
    const head = item.firstChild;
    item.classList.toggle("open", active);
    if (!active) item.classList.remove("full", "held");
    item.querySelector(".presetAccToggle").ariaExpanded = item.classList.contains("full");
    head.setAttribute("aria-expanded", active);
    head.disabled = !active && !canSelect;
    head.classList.toggle("locked", head.disabled);
    head.children[1].textContent = presetLabel(p.name);
    head.children[2].textContent = presetBadge(p);
    head.children[3].innerHTML =
      p.id === nextId && !active
        ? sub(__WEBUI_HTML__("runtime.default_preset_replaces"), [
            `<b>${escHtml(presetLabel(presetState.items.find((x) => x.id === openId)?.name))}</b>`,
          ])
        : "";
    head.onclick = () => {
      if (p.id === openId || performance.now() < holdClickGuard) return;
      if (locked) presetLockHint(item);
      else applyPreset(p.id);
    };
    const saved = buildRuleChartModel(p),
      m =
        p.id === presetState.activeId && liveRuleModel && liveRuleModel.mode !== "empty"
          ? liveRuleModel
          : saved,
      // Past arrivals, as in Settings, while the target is the saved one they were judged against.
      arrivals = m.goal === saved.goal ? p.arrivalsS || [] : [];
    const rows = guardRuleRows(m);
    // Manual has no cut line to chart, so it shows no graph toggle.
    if (item.classList.toggle("noGraph", m.mode !== "active")) item.classList.remove("full");
    // The active preset's target opens the quick-weight sheet.
    if (p.id === presetState.activeId && m.mode === "active") {
      const pen = document.createElement("button");
      pen.type = "button";
      pen.className = "qeditPen presetAccEdit";
      pen.title = __WEBUI_TEXT__("runtime.change_target_yield");
      pen.setAttribute("aria-label", pen.title);
      pen.innerHTML =
        '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M4 20h4L19 9l-4-4L4 16v4zM13.5 6.5l4 4"/></svg>';
      const at = rows.find((r) => r.classList.contains("guardBbw")),
        w = at.querySelector(".guardRule b");
      w ? w.after(pen) : at.firstChild.append(pen);
    }
    item.lastChild.firstChild.firstChild.replaceChildren(...rows);
    const graph = item.querySelector(".presetAccGraph");
    graph._m = m;
    item.querySelector(".presetAccStart").textContent = m.mode === "empty" ? "" : paceStartNote(m);
    graph._draw = () => {
      if (graph._m.mode === "empty") graph.replaceChildren();
      else
        drawPresetGraph(
          graph,
          graph._m,
          { arrivals },
          item.querySelector(".presetAccReadout"),
          key,
        );
    };
    // Only an unfolded graph is drawn: every status poll re-renders the list,
    // and drawing hidden graphs stalled the open and close animations.
    if (item.classList.contains("full")) graph._draw();
    nodes.push(item);
  }
  if (![...el.children].every((n, i) => n === nodes[i])) el.replaceChildren(...nodes);
  if (focusIdx >= 0 && !el.contains(document.activeElement)) {
    const heads = el.querySelectorAll(".presetAccHead");
    if (heads[focusIdx]) heads[focusIdx].focus();
  }
}
function renderAllPresetUi() {
  renderPresetCards("presetCards");
  settingsForm.renderPresetReview();
  settingsForm.renderDefaultPresetSelect?.();
  renderHomePresetAccordion();
  updatePresetActionButtons();
}
// Home writes reuse the Settings brew form: its pending autosave goes first,
// and a form that cannot be saved drops the Home change.
async function cleanBrewForm() {
  if (uiState.brewDirty && !(await uiState.flushSettings())) return false;
  await ensureSettingsHydrated();
  return true;
}
// The Home quick-weight sheet saves through the streamed Settings form.
async function ensureSettingsHydrated() {
  if (configLoaded) return;
  await ensureSettingsDom();
  const s = await loadSettingsStatus();
  if (!s) throw new Error(__WEBUI_TEXT__("runtime.invalid_status"));
  loadSettingsConfig(s);
}
function withBaseRev(p) {
  if (configRevision) p.baseRevision = configRevision;
  return p;
}
function recipeBrewByWeight() {
  const active = presetState.items.find((x) => x.id === presetState.activeId);
  return active ? !!active.brewByWeight : true;
}
function selectedPreset() {
  return presetState.items.find((x) => x.id === (presetState.selectedId || presetState.activeId));
}
function updatePresetActionButtons() {
  const p = selectedPreset(),
    factory = !!p?.isFactory,
    locked = !controlsMutable || !presetsLoaded;
  document.querySelectorAll(".presetActions button").forEach((el) => {
    el.disabled =
      locked ||
      (el.id === "presetDeleteBtn" && (!p || factory)) ||
      (el.id === "presetResetBtn" && !factory) ||
      (el.id === "presetNewCoffeeBtn" && !p?.shotStats?.total);
  });
  $("presetResetBtn")?.classList.toggle("hidden", !factory);
  $("presetDeleteBtn")?.classList.toggle("hidden", factory);
}
async function applyPreset(id) {
  id = +id;
  if (!id) return;
  // An apply still in flight has not moved activeId yet, so a click on the
  // card the device still shows is a revert of that apply, not a no-op
  // reselect: fall through and queue the real apply behind it.
  if (id === presetState.activeId && (!homeAccPendingId || homeAccPendingId === id)) {
    presetState.selectedId = id;
    renderAllPresetUi();
    return;
  }
  const seq = ++homeAccApplySeq;
  homeAccPendingId = id;
  if (uiState.brewDirty && !(await uiState.flushSettings())) {
    presetState.selectedId = presetState.activeId;
    if (seq === homeAccApplySeq) homeAccPendingId = 0;
    renderAllPresetUi();
    return;
  }
  presetState.selectedId = id;
  configLoaded = false;
  formRev = 0;
  renderAllPresetUi();
  await command("/api/v1/presets", { action: "apply", id });
  if (seq === homeAccApplySeq) {
    homeAccPendingId = 0;
    renderHomePresetAccordion();
  }
}
// Saves a patch (only the changed recipe fields) onto the form's preset.
async function saveBrewPreset(patch, okMsg, failMsg) {
  const ok = okMsg ?? __WEBUI_TEXT__("runtime.preset_saved"),
    fail = failMsg || __WEBUI_TEXT__("runtime.could_not_save_preset");
  try {
    await ensureSettingsHydrated();
  } catch (e) {
    message(formatCommandError(fail, e), "error");
    return false;
  }
  // A note that only informs (advice) never holds a save back.
  const errs = settingsForm.validateBrewClient().filter((e) => !e.advice);
  if (errs.length) {
    // The red report replaces the yellow preview (same sentences): drop the
    // amber marks so each verdict reads exactly once until the next edit.
    clearBrewWarnings();
    showFieldErrors(errs);
    return false;
  }
  // A new window or a target moved by more than 1 g restarts the preset's
  // statistics: the notice follows the save.
  const saved = presetState.items.find((x) => x.id === bbwFormPresetId),
    restarts =
      saved &&
      (("fastBeforeS" in patch && patch.fastBeforeS !== saved.fastBeforeS) ||
        ("slowAfterS" in patch && patch.slowAfterS !== saved.slowAfterS) ||
        ("goalWeightG" in patch && Math.abs(patch.goalWeightG - saved.goalWeightG) > 1));
  clearFieldErrors();
  try {
    await command(
      "/api/v1/presets",
      { action: "save", id: bbwFormPresetId, ...patch },
      1,
      ok,
      fail,
    );
    if (restarts) message(__WEBUI_TEXT__("runtime.stats_reset_confirm"), "ok");
    clearBrewWarnings();
    return true;
  } catch (e) {
    message(formatCommandError(fail, e), "error");
    await refreshStatus();
    return false;
  }
}
// Why a preset name cannot be saved, or "" when it can. The controller stores
// it in 23 bytes of UTF-8, which is fewer characters outside plain Latin.
// An accented letter typed as two characters is one letter: names are stored,
// counted and compared composed.
const typedName = (name) => (name || "").trim().normalize();
function renameError(p, name) {
  const t = typedName(name);
  return !t
    ? __WEBUI_TEXT__("runtime.name_is_required")
    : new TextEncoder().encode(t).length > 23
      ? errorReasonTexts.PRESET_NAME_TOO_LONG
      : presetState.items.some(
            (x) => x.id !== p.id && [x.name.normalize(), presetLabel(x.name)].includes(t),
          )
        ? __WEBUI_TEXT__("runtime.name_already_in_use")
        : "";
}
function commitRenamePreset(p, name) {
  // Left as shown, a factory name is not replaced by its translation.
  if (typedName(name) === presetLabel(p.name)) return;
  const why = renameError(p, name);
  if (why) return message(why, "error");
  command("/api/v1/presets", { action: "rename", id: p.id, name: typedName(name) });
}
// On a phone the name is edited in a sheet that keeps a refused name open
// with its reason; wider screens edit it in place on the card.
function startRenamePreset(p, titleEl) {
  const d = $("presetRenameDialog");
  if (d && narrowSheet()) {
    const input = $("presetRenameInput"),
      error = $("presetRenameError");
    $("presetRenameHead").textContent = input.value = presetLabel(p.name);
    error.hidden = true;
    $("presetRenameForm").onsubmit = (ev) => {
      ev.preventDefault();
      error.textContent = renameError(p, input.value);
      error.hidden = !error.textContent;
      if (!error.hidden) return input.focus();
      d.close();
      commitRenamePreset(p, input.value);
    };
    openModal(sheetDialog(d));
    return;
  }
  if (!titleEl) {
    const name = prompt(__WEBUI_TEXT__("runtime.rename_preset_2"), presetLabel(p.name));
    if (name === null) return;
    commitRenamePreset(p, name);
    return;
  }
  const input = document.createElement("input");
  input.type = "text";
  input.className = "presetRenameInline";
  input.setAttribute("aria-label", __WEBUI_TEXT__("runtime.preset_name"));
  input.maxLength = 23;
  input.value = presetLabel(p.name);
  // Removing the input blurs it, so Enter or Escape must not also commit on blur.
  let done = false;
  const finish = async (ok) => {
    if (done) return;
    done = true;
    const v = input.value;
    if (input.parentNode) input.replaceWith(titleEl);
    if (ok) commitRenamePreset(p, v);
    else renderAllPresetUi();
  };
  titleEl.replaceWith(input);
  input.focus();
  input.select();
  input.onkeydown = (e) => {
    if (e.key === "Enter") {
      e.preventDefault();
      finish(true);
    }
    if (e.key === "Escape") {
      e.preventDefault();
      finish(false);
    }
  };
  input.onblur = () => finish(true);
}
function ingestPresets(s) {
  if (!s.presets) return;
  presetsLoaded = true;
  if (s.presets !== presetsSeen) {
    presetsSeen = s.presets;
    const json = JSON.stringify(s.presets);
    if (json !== presetsJson) {
      presetsJson = json;
      presetState.rev++;
    }
  }
  const prev = presetState.activeId;
  presetState.activeId = s.presets.activeId || 0;
  presetState.items = s.presets.items || [];
  if (
    !presetState.activeId ||
    !presetState.items.some((x) => x.id === presetState.selectedId) ||
    (prev && prev !== presetState.activeId)
  )
    presetState.selectedId = presetState.activeId;
  if (prev && prev !== presetState.activeId) {
    configLoaded = false;
    formRev = 0;
    clearBrewDirty();
    liveRuleModel = null;
  }
  renderAllPresetUi();
  if ($("brewByWeight") && !uiState.brewDirty) $("brewByWeight").checked = recipeBrewByWeight();
  const active = presetState.items.find((x) => x.id === presetState.activeId);
  if (
    $("laMarzoccoBrewTargetC") &&
    !uiState.brewDirty &&
    active &&
    typeof active.laMarzoccoBrewTargetC === "number"
  )
    $("laMarzoccoBrewTargetC").value = active.laMarzoccoBrewTargetC.toFixed(1);
  if ($("laMarzoccoSteamEnabled") && !uiState.brewDirty && active) {
    $("laMarzoccoSteamEnabled").checked = active.laMarzoccoSteamEnabled !== false;
    $("laMarzoccoSteamLevel").value = String(active.laMarzoccoSteamLevel || 3);
    updateConfigGroups(); // Steam power follows the switch just loaded.
  }
}

// Cut line f(t), non-increasing: the ceiling holds until the Fast transition
// starts, eases to the target at the window start, holds through the window,
// then eases to the floor over the Slow transition. A side that is off is the
// target.
function buildRuleChartModel(c) {
  if (!c) return { mode: "empty" };
  const N = (v) => (Number.isFinite(+v) ? +v : NaN),
    goal = N(c.goalWeightG),
    t1 = N(c.fastBeforeS),
    t2 = N(c.slowAfterS),
    prot = N(c.bbwProtectionMs) / 1e3,
    wall = N(c.operationalWallMs) / 1e3,
    dFast = N(c.fastRampS),
    dSlow = N(c.slowRampS),
    curveFast = rampCurveIndex(c.fastCurve, c.fastCurveHardness),
    curveSlow = rampCurveIndex(c.slowCurve, c.slowCurveHardness),
    fast = !!c.fastExtractionGuardEnabled,
    slow = !!c.slowExtractionGuardEnabled,
    fastMargin = N(c.fastMarginG),
    slowMargin = N(c.slowMarginG),
    ceil = fast ? goal + fastMargin : goal,
    floor = slow ? goal - slowMargin : goal,
    // Paces start at the usual first drop, kept 0.5 s before the window.
    start = Math.max(0, Math.min(N(c.firstDropS) || 0, t1 - 0.5));
  if (
    ![goal, t1, t2, prot, wall, dFast, dSlow, curveFast, curveSlow, ceil, floor].every(
      Number.isFinite,
    ) ||
    !(prot < t1 && t1 < t2 && t2 < wall)
  )
    return { mode: "empty" };
  return {
    mode: c.brewByWeight === false ? "timerOnly" : "active",
    fast,
    slow,
    fastMargin,
    slowMargin,
    goal,
    ceil,
    floor,
    t1,
    t2,
    prot,
    wall,
    dFast,
    dSlow,
    curveFast,
    curveSlow,
    firstDrop: start,
    firstDropN: N(c.firstDropN) || 0,
    scrubMin: Math.max(prot, start + 0.5),
    pts: [
      [prot, ceil],
      [Math.max(prot, t1 - dFast), ceil],
      [t1, goal],
      [t2, goal],
      [Math.min(wall, t2 + dSlow), floor],
      [wall, floor],
    ],
  };
}
// Index of a side's transition curve in RAMP_CURVES: type * 3 + hardness; NaN
// if unknown. Hardness is the wire percent 0..100 (one decimal) or a legacy
// level name; a fractional index means continuous hardness between the two
// adjacent integer curves.
function rampCurveIndex(type, hardness) {
  const t = ["even", "early", "late"].indexOf(type);
  if (t < 0) return NaN;
  const pct = +hardness;
  if (Number.isFinite(pct)) return t * 3 + Math.min(2, Math.max(0, pct / 50));
  const h = ["soft", "medium", "hard"].indexOf(hardness);
  return h < 0 ? NaN : t * 3 + h;
}
// Transition curves e(u) = I(u; a, b), the regularized incomplete beta, as the
// firmware's corridor::RAMP_CURVES; index 0 (even, soft) is smoothstep. Every
// one is monotone and flat at both ends.
const RAMP_CURVES = [
  [2, 2],
  [3, 3],
  [4, 4],
  [2, 3],
  [2, 4],
  [2, 6],
  [3, 2],
  [4, 2],
  [6, 2],
];
// e(u) for drawing (Number); the cut weights come from rampDg. A fractional
// curve index blends the two adjacent integer curves of the same type, so
// integers keep the plain path and the endpoints stay bit-identical.
function rampEase(curve, u) {
  const lo = Math.floor(curve),
    f = curve - lo;
  if (f > 0) {
    const e = rampEase(lo, u);
    return e + (rampEase(lo + 1, u) - e) * f;
  }
  const [a, b] = RAMP_CURVES[curve],
    n = a + b - 1;
  let e = 0,
    choose = 1;
  for (let j = 0; j <= n; j++) {
    if (j >= a) e += choose * u ** j * (1 - u) ** (n - j);
    choose = (choose * (n - j)) / (j + 1);
  }
  return e;
}
// The firmware's corridor::rampDg, exactly: floor(margin * e(n / d)) when
// `reached`, else floor(margin * (1 - e)), from the Bernstein sum over d^N.
// The products reach 2^100, hence BigInt. A fractional curve index takes the
// firmware's rampDgBlend: both integer terms, one fixed-point rounding.
function rampDg(margin, n, d, curve, reached) {
  const lo = Math.floor(curve),
    f = Math.round((curve - lo) * 100);
  if (f > 0) {
    const a = rampDg(margin, n, d, lo, reached),
      b = rampDg(margin, n, d, lo + 1, reached);
    return Math.floor((a * (100 - f) + b * f + 50) / 100);
  }
  const [a, b] = RAMP_CURVES[curve],
    deg = a + b - 1,
    big = BigInt;
  let sum = big(0),
    choose = big(1);
  for (let j = 0; j <= deg; j++) {
    if (j >= a === reached) sum += choose * big(n) ** big(j) * big(d - n) ** big(deg - j);
    choose = (choose * big(deg - j)) / big(j + 1);
  }
  return Number((big(margin) * sum) / big(d) ** big(deg));
}
// Cut weight (g) at time t (s), in the firmware's integer units (dg, ms):
// each transition follows its side's curve between the held ceiling or floor
// and the target, which stays a straight line through the window. A Slow
// step (0 s) is already at the floor at the window end, as in the firmware.
function cutLine(t, m) {
  const ms = (v) => Math.round(v * 1000),
    dg = (v) => Math.round(v * 10),
    now = ms(Math.max(m.prot, Math.min(m.wall, t))),
    goal = dg(m.goal),
    a = ms(Math.max(m.prot, m.t1 - m.dFast)),
    t1 = ms(m.t1),
    t2 = ms(m.t2),
    b = ms(Math.min(m.wall, m.t2 + m.dSlow));
  if (now < t1) {
    const up = m.fast ? dg(m.fastMargin) : 0;
    return (goal + (now < a ? up : rampDg(up, now - a, t1 - a, m.curveFast, false))) / 10;
  }
  if (now > t2 || (now === t2 && b === t2)) {
    const down = m.slow ? dg(m.slowMargin) : 0;
    return (goal - (now >= b ? down : rampDg(down, now - t2, b - t2, m.curveSlow, true))) / 10;
  }
  return goal / 10;
}
// Where the paces start: this preset's first drops, else the others', else 0 s.
function paceStartNote(m) {
  return sub(
    m.firstDropN > 0
      ? __WEBUI_TEXT__("runtime.graph_start_preset")
      : m.firstDrop > 0
        ? __WEBUI_TEXT__("runtime.graph_start_others")
        : __WEBUI_TEXT__("runtime.graph_start_none"),
    [num(m.firstDrop, 1)],
  );
}
// Reference pace (illustrative shape): a shot that reaches the target at tArr
// with a soft start. It is the corridor design's quadratic Bézier (control
// point at PACE_SOFT of the target), so it draws exactly as one "Q" segment.
const PACE_SOFT = 0.18;
function referencePace(t, goal, tArr, t0 = 0) {
  const u = Math.max(0, t - t0) / (tArr - t0);
  return goal * (2 * PACE_SOFT * u + (1 - 2 * PACE_SOFT) * u * u);
}
// One preset graph for Settings (review, with scrubber), for a Stats shot
// (compact, no scrubber, no no-cut hatch; Stats adds 10 s ticks), for the
// live view (a given w × h, flow in the lower third, forecast cut) and for
// the Technical hero (compact, tight, no-cut hatch kept). Laid out in CSS
// pixels from the measured width; null while the host is hidden.
function presetGraph(host, m, x = {}) {
  const {
      ghost,
      arrivals = [],
      last = [],
      drip = [],
      held = [],
      maxG = 0,
      maxT = 0,
      compact,
      hatch,
      tens,
      tight,
      live,
      flow = [],
      now,
      fc,
      stop,
    } = x,
    W = x.w || host.clientWidth;
  if (!W) return null;
  const u = host.id,
    H =
      x.h ||
      Math.round(
        compact ? Math.min(180, Math.max(140, W * 0.48)) : Math.min(220, Math.max(180, W * 0.56)),
      ),
    // tight is the hero frame: the labels' insets shrink so the plot rides
    // the card's content edges (shot cards keep the roomier frame).
    L = tight ? 28 : 34,
    R = tight ? W : W - 10,
    T = tight ? 10 : 14,
    B = H - (tight ? 16 : 18),
    top = Math.ceil(Math.max(m.ceil, ghost ? ghost.ceil : 0, maxG) + 2),
    step = top > 30 ? 10 : 5,
    tMax = Math.max(m.wall, ghost ? ghost.wall : 0, maxT),
    X = (t) => L + ((R - L) * t) / tMax,
    Y = (g) => B - ((B - T) * g) / top,
    n = (v) => +(+v).toFixed(1),
    f = (v) => v.toFixed(1),
    // Unrounded pixel coordinates: the curves are drawn exactly, never from
    // decigram-rounded samples (the displayed numbers keep the integer law).
    P = (t, g) => X(t).toFixed(2) + " " + Y(g).toFixed(2),
    label = (x, y, s, cls = "", anchor = "middle") =>
      `<text class="rvLbl ${cls}" x="${f(x)}" y="${f(y)}" text-anchor="${anchor}">${escHtml(s)}</text>`,
    a = Math.max(m.prot, m.t1 - m.dFast),
    b = Math.min(m.wall, m.t2 + m.dSlow),
    // Holds and the window are straight. Smoothstep is one cubic Bézier with
    // control points (x0 + Δx/3, y0) and (x0 + 2Δx/3, y1), exactly; any other
    // curve is sampled finely enough to draw as exact.
    ramp = (t0, y0, t1, y1, curve) => {
      if (!curve)
        return `C${P(t0 + (t1 - t0) / 3, y0)} ${P(t0 + (2 * (t1 - t0)) / 3, y1)} ${P(t1, y1)}`;
      let d = "";
      for (let i = 1; i <= 48; i++)
        d += `L${P(t0 + ((t1 - t0) * i) / 48, y0 + (y1 - y0) * rampEase(curve, i / 48))}`;
      return d;
    },
    edges = (x) => {
      const xa = Math.max(x.prot, x.t1 - x.dFast),
        xb = Math.min(x.wall, x.t2 + x.dSlow);
      return [
        `L${P(xa, x.ceil)}` + ramp(xa, x.ceil, x.t1, x.goal, x.curveFast),
        `L${P(x.t2, x.goal)}`,
        ramp(x.t2, x.goal, xb, x.floor, x.curveSlow) + `L${P(x.wall, x.floor)}`,
      ];
    },
    [fastEdge, windowEdge, slowEdge] = edges(m),
    // Reference paces as exact quadratic Béziers on [0, end], ending where
    // they leave the plot (or at the right edge).
    t0 = m.firstDrop,
    paceEnd = (ta) => {
      const c = PACE_SOFT,
        k = (top + 1) / m.goal;
      return Math.min(
        tMax,
        t0 + ((ta - t0) * (Math.sqrt(4 * c * c + 4 * (1 - 2 * c) * k) - 2 * c)) / (2 * (1 - 2 * c)),
      );
    },
    ctrl = (ta, end) => P(t0 + (end - t0) / 2, (m.goal * PACE_SOFT * (end - t0)) / (ta - t0)),
    endOf = (ta, end = paceEnd(ta)) => P(end, referencePace(end, m.goal, ta, t0)),
    paceTo = (ta, end = paceEnd(ta)) => `Q${ctrl(ta, end)} ${endOf(ta, end)}`,
    paceBack = (ta, end = paceEnd(ta)) => `Q${ctrl(ta, end)} ${P(t0, 0)}`,
    // Areas run along the baseline to the first drop; strokes start there.
    O = `M${P(0, 0)}L${P(t0, 0)}`,
    S = `M${P(t0, 0)}`,
    corner = `L${P(tMax, top + 1)}`,
    tA = Math.max(t0 + 0.5, m.t1 - m.dFast),
    tB = m.t2 + m.dSlow,
    band = (cls, d, on) =>
      `<path class="${on ? cls : "rvBandOff"}" d="${d}" fill="url(#${u + cls})"/>`,
    curves = (lines, cls) =>
      lines
        .map(
          (pl) =>
            `<path class="${cls}" d="${pl
              .filter(([t]) => t <= tMax)
              .map(([t, g], i) => (i ? "L" : "M") + P(t, g))
              .join("")}"/>`,
        )
        .join(""),
    shown = arrivals.filter((t) => t <= tMax),
    // Nothing stops these shots by weight or at Max shot time.
    manual = m.mode === "timerOnly",
    targetAbove = compact || Y(m.goal) - 4 - T >= 16;
  let marks = "",
    grid = "",
    lastR = -99;
  for (let v = 0; v <= top; v += step) {
    grid += `<path class="rvGrid" d="M${L} ${f(Y(v))}H${R}"/>`;
    marks += label(L - 4, Y(v) + 3, withUnit(num(v), UNIT.g), "", "end");
  }
  (tens
    ? Array.from({ length: Math.floor(tMax / 10) + 1 }, (_, i) => i * 10)
    : [0, m.prot, m.t1, m.t2, m.wall]
  ).forEach((t, i, ts) => {
    // Every tick carries its unit. The zero tick starts at the y axis (clear
    // of "0 g"), like the shot charts; a tick that would spill past the SVG
    // ends at its edge; a tick that would overlap the previous one is dropped
    // (never the last). Widths are estimated at ~6.5 px per 11 px glyph.
    const s = withUnit(num(n(t)), UNIT.s),
      w = s.length * 6.5,
      edge = X(t) + w / 2 > W - 1,
      x0 = edge ? W - 1 - w : i ? X(t) - w / 2 : X(t);
    if (x0 < lastR + 4 && i < ts.length - 1) return;
    lastR = x0 + w;
    if (tens) grid += `<path class="rvGrid" d="M${f(X(t))} ${T}V${B}"/>`;
    marks += label(edge ? W - 1 : X(t), B + 13, s, "", edge ? "end" : i ? "middle" : "start");
  });
  host.innerHTML =
    `<svg viewBox="0 0 ${W} ${H}" width="${W}" height="${H}">` +
    // Each band fades with the weight/flow chart's stops: the window at the
    // flow area's strength, full zones at the weight area's, part zones half.
    `<defs>${[
      ["rvFastFull", "gFast", 0.36, 0],
      ["rvFastPart", "gFast", 0.18, 0],
      ["rvWindow", "ok", 0.42, 0.02],
      ["rvSlowPart", "gSlow", 0.18, 0],
      ["rvSlowFull", "gSlow", 0.36, 0],
    ]
      .map(([c, k, top, base]) => fadeFill(u + c, `var(--${k})`, top, base))
      .join(
        "",
      )}<pattern id="${u}Hatch" width="6" height="6" patternUnits="userSpaceOnUse" patternTransform="rotate(45)"><path class="rvHatchLine" d="M0 0V6"/></pattern>` +
    `<clipPath id="${u}Under"><path d="M${P(0, 0)}L${P(0, m.ceil)}L${P(m.prot, m.ceil)}${fastEdge}${windowEdge}${slowEdge}L${P(m.wall, 0)}Z"/></clipPath></defs>` +
    `<g role="img" aria-label="${escHtml(manual ? __WEBUI_TEXT__("runtime.graph_summary_manual") : sub(__WEBUI_TEXT__("runtime.graph_summary"), [n(m.prot), n(m.ceil), n(a), n(m.goal), n(m.t1), n(m.t2), n(m.floor), n(b), n(m.wall)]) + " " + __WEBUI_TEXT__("runtime.graph_pace_note") + (compact ? "" : " " + paceStartNote(m)))}">` +
    grid +
    `<g clip-path="url(#${u}Under)">` +
    band("rvFastFull", O + paceTo(tA) + `L${P(paceEnd(tA), top + 1)}L${P(0, top + 1)}Z`, m.fast) +
    band("rvFastPart", O + paceTo(m.t1) + corner + `L${endOf(tA)}` + paceBack(tA) + "Z", m.fast) +
    band(
      "rvWindow",
      O + paceTo(m.t1, m.t1) + `L${P(m.t2, m.goal)}` + paceBack(m.t2, m.t2) + "Z",
      true,
    ) +
    band("rvSlowPart", O + paceTo(m.t2) + corner + `L${endOf(tB)}` + paceBack(tB) + "Z", m.slow) +
    band("rvSlowFull", O + paceTo(tB) + corner + `L${P(tMax, 0)}Z`, m.slow) +
    `<path class="rvPace" d="${[tA, m.t1, m.t2, tB].map((ta) => S + paceTo(ta)).join("")}"><title>${__WEBUI_HTML__("runtime.graph_pace_title")}</title></path>` +
    "</g>" +
    marks +
    (compact && !hatch
      ? ""
      : `<rect x="${L}" y="${T}" width="${f(X(m.prot) - L)}" height="${B - T}" fill="url(#${u}Hatch)"/>`) +
    `<path class="rvTarget" d="M${L} ${f(Y(m.goal))}H${R}"/>` +
    (manual ? "" : `<path class="rvMax" d="M${f(X(m.wall))} ${T}V${B}"/>`) +
    // The On recipe window: dotted verticals at its start and end.
    `<path class="rvWin" d="M${f(X(m.t1))} ${T}V${B}M${f(X(m.t2))} ${T}V${B}"/>` +
    (ghost
      ? `<path class="rvGhost" d="M${P(ghost.prot, ghost.ceil)}${edges(ghost).join("")}"/>`
      : "") +
    // One cut line from the weight-cut delay to Max, drawn under the shot data it frames.
    `<path class="rvCut${manual ? " off" : ""}" d="M${P(m.prot, m.ceil)}${fastEdge}${windowEdge}${slowEdge}"/>` +
    curves(last, "rvLast") +
    curves(drip, "rvLast rvLastDrip") +
    (flow.length ? flowLayer(flow, X, L, R, B - (B - T) * 0.36, B) : "") +
    (fc ? `<circle class="rvFcDot" cx="${f(X(fc[0]))}" cy="${f(Y(fc[1]))}" r="6"/>` : "") +
    (now ? `<circle class="rvNow" cx="${f(X(now[0]))}" cy="${f(Y(now[1]))}" r="4"/>` : "") +
    (stop ? `<circle class="shotStop" cx="${f(X(stop[0]))}" cy="${f(Y(stop[1]))}" r="3"/>` : "") +
    held
      .map(
        ([t, g]) => `<circle cx="${f(X(t))}" cy="${f(Y(g))}" r="2" fill="var(--mu)" opacity=".6"/>`,
      )
      .join("") +
    // Past shots were cut on the line, so each sits where it ended, not on the target.
    shown
      .map((t) => `<circle class="rvArrival" cx="${f(X(t))}" cy="${f(Y(cutLine(t, m)))}" r="3"/>`)
      .join("") +
    // The hatch keeps its inline name only where it fits; the legend names it too.
    (!compact && X(m.prot) - L >= 96
      ? label(
          (L + X(m.prot)) / 2,
          (T + B) / 2,
          __WEBUI_TEXT__("runtime.graph_legend_no_cut"),
          "rvHalo",
        )
      : "") +
    // Below the line when it would run into "Max" at the top (Settings only).
    label(
      R - 2,
      Y(m.goal) + (targetAbove ? -4 : 13),
      sub(__WEBUI_TEXT__("runtime.graph_target"), [n(m.goal)]),
      "rvHalo strong",
      "end",
    ) +
    // The upper and lower holds are named where the cut line holds them.
    (m.mode === "active" && m.ceil > m.goal
      ? label(
          X(m.prot) + 6,
          Y(m.ceil) - 6,
          sub(__WEBUI_TEXT__("runtime.graph_up_to"), [n(m.ceil)]),
          "rvHalo rvHold",
          "start",
        )
      : "") +
    (m.mode === "active" && m.floor < m.goal
      ? label(
          X(m.wall) - 4,
          Y(m.floor) + 15,
          sub(__WEBUI_TEXT__("runtime.graph_down_to"), [n(m.floor)]),
          "rvHalo rvHold",
          "end",
        )
      : "") +
    (compact
      ? "</g></svg>"
      : (manual
          ? ""
          : label(
              X(m.wall),
              T - 4,
              sub(__WEBUI_TEXT__("runtime.graph_max"), [n(m.wall)]),
              "",
              "end",
            )) +
        (live
          ? "</g></svg>"
          : `</g><g class="rvScrub" role="slider" tabindex="0" aria-label="${escHtml(__WEBUI_TEXT__("runtime.graph_scrub"))}" aria-valuemin="${m.scrubMin}" aria-valuemax="${m.wall}"><path class="rvGuide"/><path class="rvShot"/><circle class="rvHandle" r="5"/>${PILL}</g></svg>`));
  return {
    m,
    X,
    Y,
    T,
    B,
    L,
    R,
    pace: (ta, end) => S + paceTo(ta, end),
    tAt: (px) => ((px - L) * tMax) / (R - L),
    arrivals: shown.length,
  };
}
// Live flow (g/s) between y = top and bottom on its own scale from 0 to at
// least 4 g/s: a soft area under its line and two labelled grid lines.
function flowLayer(flow, X, L, R, top, bottom) {
  const max = Math.max(4, Math.ceil(Math.max(0, ...flow.flat().map((q) => q[1])))),
    Y = (r) => (bottom - ((bottom - top) * Math.max(0, r)) / max).toFixed(2),
    d = (p) =>
      p
        .filter((q) => X(q[0]) <= R + 0.5)
        .map((q, i) => (i ? "L" : "M") + X(q[0]).toFixed(2) + " " + Y(q[1]))
        .join("");
  return (
    flow
      .map(
        (p) =>
          `<path class="rvFlowA" d="${d(p)}V${bottom}H${X(p[0][0]).toFixed(2)}Z"/><path class="rvFlow" d="${d(p)}"/>`,
      )
      .join("") +
    [max / 2, max]
      .map(
        (v) =>
          `<path class="rvGrid rvFlowGrid" d="M${L} ${Y(v)}H${R}"/><text class="rvLbl rvHalo" x="${R - 2}" y="${Y(v) - 3}" text-anchor="end">${escHtml(withUnit(num(v), UNIT.gPerS))}</text>`,
      )
      .join("")
  );
}
// While held, a pill left of the handle (clear of a right thumb) shows its point.
const PILL =
  '<g class="rvPill"><rect y="-9" rx="9" height="18"/><text class="rvLbl strong" x="8" y="4"/></g>';
// User text bound for innerHTML.
function escHtml(text) {
  return String(text).replace(/[&<>"]/g, (c) => "&#" + c.charCodeAt(0) + ";");
}
// Near the left edge it flips to the right of the handle instead of covering
// it. Too wide for either side of a narrow chart, it moves its last two parts
// (the reading) to a second line, and if still too wide it sits above or
// below the handle, on the roomier side, kept within the chart's width (in
// the units of the chart's own coordinates). The text is escaped markup.
function placePill(pill, text, x, y) {
  const [rect, label] = pill.children,
    svg = pill.ownerSVGElement,
    box = svg?.viewBox.baseVal,
    W = box?.width || svg?.clientWidth,
    parts = text.split(" · "),
    beside = () => !W || label.getBBox().width + 28 <= Math.max(x, W - x);
  let h = 9;
  label.innerHTML = text;
  if (!beside() && parts.length > 1) {
    const k = Math.max(1, parts.length - 2);
    label.innerHTML = [parts.slice(0, k), parts.slice(k)]
      .map((p, i) => `<tspan x="8" dy="${i ? 16 : -9}">${p.join(" · ")}</tspan>`)
      .join("");
    h = 17;
  }
  const pw = label.getBBox().width + 16,
    [px, py] = beside()
      ? [x - 11 - pw < 1 ? x + 11 : x - 11 - pw, y]
      : [
          Math.max(1, Math.min(x - pw / 2, W - pw - 1)),
          y < (box?.height || svg.clientHeight) / 2 ? y + h + 12 : y - h - 12,
        ];
  rect.setAttribute("width", pw);
  rect.setAttribute("y", -h);
  rect.setAttribute("height", 2 * h);
  pill.setAttribute("transform", `translate(${px} ${py})`);
}
// Every chart cursor scrubs alike: any pointer grabs it at once and drags it
// anywhere on the chart, and arrow keys step it once focused. A vertical swipe
// still scrolls the page (touch-action: pan-y) and the browser cancels the
// pointer. The node is the slider unless a selector names one inside it. With
// a handle selector, touch scrubs only from within 22 px of a handle (a 44 px
// target) and every other gesture on the chart scrolls or swipes as usual;
// the mouse still grabs anywhere.
function bindScrub(node, tAt, seek, now, slider, grab) {
  const move = (e) => seek(tAt(e.clientX)),
    onHandle = (p) =>
      [...node.querySelectorAll(grab)].some((h) => {
        const b = h.getBoundingClientRect();
        return Math.hypot(p.clientX - b.x - b.width / 2, p.clientY - b.y - b.height / 2) < 22;
      });
  node.addEventListener("pointerdown", (e) => {
    if (tAt(e.clientX) == null || (grab && e.pointerType !== "mouse" && !onHandle(e))) return;
    e.preventDefault();
    node.setPointerCapture(e.pointerId);
    (slider ? node.querySelector(slider) : node)?.focus({ preventScroll: true });
    node.classList.add("rvHeld");
    move(e);
  });
  node.addEventListener("pointermove", (e) => node.hasPointerCapture(e.pointerId) && move(e));
  node.addEventListener("lostpointercapture", () => node.classList.remove("rvHeld"));
  // The page pans from anywhere else; a touch on a handle cancels its pan.
  if (grab)
    node.addEventListener(
      "touchstart",
      (e) => onHandle(e.changedTouches[0]) && e.preventDefault(),
      {
        passive: false,
      },
    );
  node.addEventListener("keydown", (e) => {
    const step = {
      ArrowRight: 0.5,
      ArrowUp: 0.5,
      ArrowLeft: -0.5,
      ArrowDown: -0.5,
      PageUp: 5,
      PageDown: -5,
    }[e.key];
    if (!step) return;
    e.preventDefault();
    seek(now() + step);
  });
  if (slider) return;
  node.tabIndex = 0;
  node.setAttribute("role", "slider");
  node.setAttribute("aria-label", __WEBUI_TEXT__("runtime.shot_cursor_label"));
}
// One preset graph with its scrubber, used by the Settings review and by each
// Home preset panel: same drawing, axis, and scrub behavior. The scrub state
// lives on the host, so every graph scrubs on its own.
function drawPresetGraph(host, m, x, readout, key) {
  host._w = host.clientWidth;
  const view = presetGraph(host, m, x);
  if (!view) return null;
  if (host._key !== key || !(host._s >= m.scrubMin && host._s <= m.wall))
    host._s = Math.max(m.scrubMin, Math.round((m.t1 + m.t2) * 5) / 10);
  host._key = key;
  host._view = view;
  host._readout = readout;
  if (!host.dataset.bound) {
    host.dataset.bound = "1";
    observePresetHost(host);
    const scrub = (s) => {
      host._s = Math.max(
        host._view.m.scrubMin,
        Math.min(host._view.m.wall, Math.round(s * 10) / 10),
      );
      positionPresetScrub(host);
    };
    bindScrub(
      host,
      (x) => host._view.tAt(x - host.firstChild.getBoundingClientRect().left),
      scrub,
      () => host._s,
      ".rvScrub",
      ".rvScrub .rvHandle",
    );
  }
  positionPresetScrub(host);
  return view;
}
// The scrubber rides the cut line: it picks when a shot is cut, and so the
// weight it stops at. The reference pace through that point (inverting
// referencePace) gives when the shot would have reached the target.
function positionPresetScrub(host) {
  const v = host._view,
    g = host.querySelector(".rvScrub");
  if (!v || !g) return;
  const m = v.m,
    stop = host._s,
    w = cutLine(stop, m),
    c = PACE_SOFT,
    u = (Math.sqrt(4 * c * c + (4 * (1 - 2 * c) * w) / m.goal) - 2 * c) / (2 * (1 - 2 * c)),
    tArr = m.firstDrop + (stop - m.firstDrop) / u,
    verdict =
      stop >= m.wall
        ? __WEBUI_TEXT__("runtime.max_time")
        : verdictLabel(tArr < m.t1 - 0.5 ? "fast" : tArr > m.t2 + 0.5 ? "slow" : "on_recipe"),
    values = [+m.goal.toFixed(1), num(tArr, 1), verdict, num(w, 1), num(stop, 1)],
    text = sub(
      Math.abs(w - m.goal) < 0.05
        ? __WEBUI_TEXT__("runtime.graph_readout_target")
        : __WEBUI_TEXT__("runtime.graph_readout"),
      values,
    ),
    [guide, shot, handle, pill] = g.children,
    hx = v.X(stop);
  guide.setAttribute("d", `M${hx.toFixed(1)} ${v.T}V${v.B}`);
  shot.setAttribute("d", v.pace(tArr, stop));
  handle.setAttribute("cx", hx.toFixed(2));
  handle.setAttribute("cy", v.Y(w).toFixed(2));
  placePill(pill, escHtml(sub(__WEBUI_TEXT__("runtime.graph_cut_pill"), values)), hx, v.Y(w));
  g.setAttribute("aria-valuenow", stop.toFixed(1));
  g.setAttribute("aria-valuetext", text);
  if (host._readout) host._readout.textContent = text;
}
// Home's preset lock, kept per device: locked, a tap on another preset only
// says how to switch, and holding it (or holding the legend's lock to unlock
// the list) does. The click that ends a hold is swallowed by holdClickGuard.
const HOLD_MS = 700;
let holdClickGuard = 0,
  presetHintTimer = 0;
function pressAndHold(el, ready, progress, done) {
  let t0 = 0,
    raf = 0,
    timer = 0,
    x = 0,
    y = 0;
  const key = (e) => e.key === " " || e.key === "Enter",
    stop = () => {
      if (!t0) return false;
      t0 = 0;
      cancelAnimationFrame(raf);
      clearTimeout(timer);
      progress(0);
      return true;
    },
    start = () => {
      t0 = performance.now();
      const paint = (now) => {
        if (!t0) return;
        progress(Math.min(1, (now - t0) / HOLD_MS));
        raf = requestAnimationFrame(paint);
      };
      raf = requestAnimationFrame(paint);
      timer = setTimeout(() => {
        stop();
        holdClickGuard = performance.now() + 600;
        done();
      }, HOLD_MS);
    };
  el.addEventListener("pointerdown", (e) => {
    if (e.button || !ready()) return;
    [x, y] = [e.clientX, e.clientY];
    start();
  });
  el.addEventListener("pointermove", (e) => {
    if (t0 && Math.hypot(e.clientX - x, e.clientY - y) > 10) stop();
  });
  for (const t of ["pointerup", "pointerleave", "pointercancel"]) el.addEventListener(t, stop);
  el.addEventListener("contextmenu", (e) => ready() && e.preventDefault());
  // Space or Enter held is the keyboard's hold; released early, a normal click.
  el.addEventListener("keydown", (e) => {
    if (!key(e) || e.repeat || !ready()) return;
    e.preventDefault();
    start();
  });
  el.addEventListener("keyup", (e) => key(e) && stop() && el.click());
}
function renderPresetLock(locked) {
  const btn = $("presetLockButton");
  if (!btn) return;
  if (!btn.dataset.hold) {
    btn.dataset.hold = "1";
    pressAndHold(
      btn,
      () => true,
      (v) => btn.style.setProperty("--hold", v),
      () => {
        setAppSetting("presetUnlocked", !appSetting("presetUnlocked"));
        presetLockHint();
        renderHomePresetAccordion();
      },
    );
  }
  btn.classList.toggle("open", !locked);
  btn.lastElementChild.textContent = locked
    ? __WEBUI_TEXT__("runtime.preset_locked")
    : __WEBUI_TEXT__("runtime.preset_unlocked");
  btn.title = locked
    ? __WEBUI_TEXT__("runtime.preset_hold_to_unlock")
    : __WEBUI_TEXT__("runtime.preset_hold_to_lock");
}
// One hint at a time: it shows on the tapped row and leaves every other one.
function presetLockHint(target) {
  clearTimeout(presetHintTimer);
  for (const item of $("homePresetAcc")?.children || []) {
    const badge = item.querySelector(".presetAccBadge"),
      p = presetState.items.find((x) => String(x.id) === item.dataset.id);
    badge.classList.toggle("lockSay", item === target);
    if (item !== target) badge.textContent = p ? presetBadge(p) : "";
  }
  if (!target) return;
  target
    .querySelector(".presetAccBadge")
    .replaceChildren(
      $("presetLockButton").querySelector("svg").cloneNode(true),
      __WEBUI_TEXT__("runtime.preset_locked_hold_to_switch"),
    );
  target.classList.remove("lockNudge");
  void target.offsetWidth;
  target.classList.add("lockNudge");
  presetHintTimer = setTimeout(presetLockHint, 2200);
}
let liveRuleModel = null,
  homeAccSig = "",
  homeAccPendingId = 0,
  homeAccApplySeq = 0;
function updateRuleChartFromStatus(s) {
  liveRuleModel = buildRuleChartModel(
    s &&
      s.config && { ...presetState.items.find((p) => p.id === presetState.activeId), ...s.config },
  );
  renderHomePresetAccordion();
}

function ms(m, n) {
  return m != null ? num(m / 1000, n) : "—";
}
let homeFrame = null,
  homeStale = true,
  homeReady,
  homeResolve = () => {};
// js/update.js once loadUpdates() brought it.
let updates = null;
// `kept` is the status a reconnect replaces: a Home snapshot that omits the
// presets the page already holds (same presetsTag) keeps that copy.
function statusStreamFrame(previous, message, kept) {
  // An increment carries only its type and changes; the snapshot's identity continues.
  const snapshot = message.snapshot === true,
    boot = snapshot ? message.boot : previous?.boot;
  if ((snapshot && message.v !== 1) || !Number.isInteger(boot) || !message.changes) throw Error();
  const status = snapshot ? {} : previous.status;
  const keep = kept?.presets && kept.presetsTag === message.changes.presetsTag;
  if (snapshot && keep && !("presets" in message.changes)) status.presets = kept.presets;
  for (const [path, value] of Object.entries(message.changes)) {
    if (
      !/^[a-zA-Z][a-zA-Z0-9]*(\.[a-zA-Z][a-zA-Z0-9]*){0,3}$/.test(path) ||
      /(^|\.)(constructor|prototype)(\.|$)/.test(path) ||
      (typeof value === "number" && !Number.isFinite(value))
    )
      throw Error();
    const parts = path.split(".");
    let target = status;
    for (const key of parts.slice(0, -1)) target = target[key] || (target[key] = {});
    target[parts.at(-1)] = value;
  }
  if (
    message.type === "diagnostic"
      ? snapshot && !diagSnapshotOk(status)
      : message.type === "settings"
        ? snapshot && !settingsSnapshotOk(status)
        : !statusPageOk("home", status) || status.bootId !== boot
  )
    throw Error();
  return { boot, status };
}
function renderHomeStream() {
  if (homeStale || !homeFrame) return;
  const status = homeFrame.status;
  lastStatusAt = Date.now();
  applyCommonStatus(status);
  // Only the Home stream carries the pairing request; Admin's status has its
  // own access summary.
  applyPairingPrompt(status.access);
  const session = $("footerSession");
  if (session) session.hidden = !status.access?.login;
  if (status.snapshotStale) setMutable(false);
  // Frames on any view prove reachability, so the out-of-reach overlay
  // clears even off Home.
  noteReachOk();
  if (activeView !== "home") return;
  viewStatusHandlers.home?.(status);
  hideHomeBoot();
}
function invalidateHomeStream() {
  homeStale = true;
  cleanPaint();
  homeResolve(false);
  setMutable(false);
  updateHeaderSignals();
  if (activeView !== "home") return;
  clearCupWeights();
  for (const id of [
    "scaleWeight",
    "scaleTimer",
    "scaleBattery",
    "machineState",
    "state",
    "homeLaMarzoccoPower",
    "homeLaMarzoccoBrewBoiler",
    "homeLaMarzoccoSteamBoiler",
    "homeLaMarzoccoCleaning",
    "machineRowState",
    "scale",
    "machineRowValue",
    "scaleRowValue",
    "cupRowValue",
  ])
    setHomeSub(id, "—");
  setHomeSub("machineRowHint", "");
  updateHomeAdminActions(false, false);
}
async function loadHomeStatus() {
  startUiStream();
  return homeStale && !(await homeReady) ? null : homeFrame?.status;
}
// Synchronous view for local tickers: null while the stream is invalidated,
// so painters stop repainting stale values over the reset placeholders.
// Whether the controller holds a last shot; null until the shot stream answers.
function shotRecorded() {
  return shotFrame ? !!shotFrame.card.valid : null;
}
// The last cycle the controller started, new with every shot.
function shotCycle() {
  return shotFrame ? shotFrame.boot + "/" + shotFrame.cycle : "";
}
function homeStatusCache() {
  return homeStale ? null : homeFrame?.status || null;
}
function formatLaMarzoccoCleaning(lm) {
  const ws = lm?.websocket || {},
    label = __WEBUI_TEXT__("diagnostic.cleaning_states").split("|")[
      ["inactive", "waiting_for_paddle", "cleaning"].indexOf(ws.cleaning)
    ];
  return !lm?.accountConfigured
    ? __WEBUI_TEXT__("runtime.not_connected")
    : !lm.observeState
      ? __WEBUI_TEXT__("runtime.disabled")
      : lm.connectionType === "api"
        ? __WEBUI_TEXT__("diagnostic.cleaning_api")
        : laMarzoccoNoCloud(lm)
          ? __WEBUI_TEXT__("diagnostic.cleaning_no_cloud")
          : !ws.cleaningAvailable
            ? __WEBUI_TEXT__("diagnostic.cleaning_no_update")
            : label ||
              __WEBUI_TEXT__("runtime.unknown_4") +
                (ws.cleaningLabel ? " · " + ws.cleaningLabel : "");
}
// No La Marzocco cloud: the state comes over Bluetooth, or from nowhere.
// "waiting" is a cloud just lost, usually back within seconds.
function laMarzoccoNoCloud(lm) {
  return (
    !!lm?.accountConfigured &&
    !!lm.observeState &&
    (["bluetooth", "released"].includes(lm.route) ||
      (lm.route === "none" && !["current", "optimistic"].includes(lm.quality)))
  );
}
// Bluetooth says only on or off, so a warm-up is the cloud's last estimate:
// it counts until its time passes.
function laMarzoccoReadiness(lm) {
  return lm?.route === "bluetooth" &&
    ["warming_up", "waiting_for_steam"].includes(lm.readiness) &&
    Math.max(lm.boiler?.coffee?.readyAtUtcSec || 0, lm.boiler?.steam?.readyAtUtcSec || 0) <=
      deviceUtcSec()
    ? "unknown"
    : lm?.readiness;
}
let shotWs = null,
  shotRetry = 0,
  shotTry = 0,
  shotFrame = null,
  shotSeen = null,
  autoLiveCycle = null,
  shotResync = !1,
  shotResyncStrikes = 0,
  shotStale = !0,
  shotPaint = 0,
  shotSetup = 0,
  shotAlive = 0,
  shotDeadline = 0,
  shotGotHome = !1,
  shotGotShot = !1;
function resetUiStream() {
  // A closed socket ends every subscription generation: nothing stays synced
  // until socket.onopen replays the wanted subscriptions. With no frames
  // coming, nothing guarantees a shot-finish frame either, so the keep-awake
  // hold drops to its grace minute; a resumed live shot re-arms it at once.
  eachStream("reset");
  keepShotAwake(false);
  shotStale = true;
  shotResync = false;
  invalidateHomeStream();
}
function stopUiStream() {
  (clearTimeout(shotRetry),
    (shotRetry = 0),
    clearTimeout(shotSetup),
    clearTimeout(shotAlive),
    clearTimeout(shotDeadline));
  const e = shotWs;
  ((shotWs = null), resetUiStream(), e && e.close(), paintUiStream());
}
function paintUiStream() {
  if (shotStale) cancelShotClockFinish();
  scheduleShotClock();
  $("liveShotOpen")?.classList.toggle("on", !!shotFrame?.card.valid && !!shotFrame.card.live);
  if ("home" !== activeView && !shotFsActive) return;
  const e = $("shotHero");
  if (e) {
    if ((e.setAttribute("aria-busy", String(shotStale)), !shotFrame))
      return (
        (e.hidden = !1),
        setHomeSub("shotHeroState", __WEBUI_TEXT__("home.hero_loading")),
        setHomeSub("shotHeroWeight", "—"),
        ($("shotHeroFlow").hidden = !0),
        void setHomeSub("shotHeroElapsed", "—")
      );
    if (!shotFrame.card.valid)
      return (
        clearShotHero(),
        void (shotFsActive
          ? renderLiveShot()
          : shotStale &&
            ((e.hidden = !1), setHomeSub("shotHeroState", __WEBUI_TEXT__("home.hero_stale"))))
      );
    if (shotFrame.card.live) heroLive.cycle = shotFrame.boot + "/" + shotFrame.cycle;
    (renderShotHero({
      ...shotFrame.card,
      ...shotFrame.curve,
      clockMs: shotClock || shotClockFinish ? shotClockElapsed() : shotFrame.card.elapsedMs,
      // The finalize window of the cycle this page watched live carries no
      // verdict, rule, or average yet: hold what the shot ended with.
      holdLive: !shotFrame.card.live && heroLive.cycle === shotFrame.boot + "/" + shotFrame.cycle,
    }),
      eachStream("hero", shotFrame),
      shotStale
        ? setHomeSub("shotHeroState", __WEBUI_TEXT__("home.hero_stale"))
        : "pending" === shotFrame.phase &&
          setHomeSub("shotHeroState", __WEBUI_TEXT__("home.hero_pending")));
  }
}
function scheduleShotPaint() {
  shotPaint ||
    (shotPaint = requestAnimationFrame(() => {
      ((shotPaint = 0), paintUiStream());
    }));
}
function uiStreamFrame(e, t) {
  const o = (e, t = 4294967295, s = 0) => Number.isInteger(e) && e >= s && e <= t;
  // An increment carries its sequence, cursor and changes only: identity,
  // staleness and phase continue from the last frame, and its points from
  // the last cursor.
  if (t && !t.snapshot) {
    if (!e) throw Error();
    t = {
      ...t,
      v: e.v,
      boot: e.boot,
      cycle: e.cycle,
      stale: t.stale ?? e.stale,
      phase: t.phase ?? e.phase,
      snapshot: false,
      curveBase: e.cursor,
    };
  } else if (t) t = { ...t, curveBase: 0 };
  const n = t?.snapshot ? t.card : e && t?.card && { ...e.card, ...t.card };
  if (!(
    t &&
    1 === t.v &&
    o(t.boot) &&
    o(t.seq) &&
    o(t.cycle) &&
    o(t.cursor, 1201) &&
    o(t.curveBase, 1201) &&
    "boolean" == typeof t.snapshot &&
    ["idle", "active", "pending", "transient"].includes(t.phase) &&
    n &&
    "boolean" == typeof n.valid &&
    "boolean" == typeof n.live &&
    o(n.elapsedMs) &&
    (null === n.weight || Number.isFinite(n.weight)) &&
    (null === n.averageFlowGps || Number.isFinite(n.averageFlowGps)) &&
    (void 0 === n.scaleAvailable || "boolean" == typeof n.scaleAvailable) &&
    [n.firstDropMs, n.tareMs].every((e) => null === e || o(e, 6e4))
  ))
    throw Error();
  if (e && t.boot === e.boot && t.seq <= e.seq) return e;
  // A fragment leaves out an index list it has nothing to add to.
  const { wD, wRef, wBreakBefore = [], wHeld = [], ...c } = t.curve || {},
    s = (wRef === undefined ||
      (Array.isArray(wRef) && wRef.length === 2 && wRef.every(Number.isInteger))) && {
      ...c,
      wBreakBefore,
      wHeld,
      ...decodeCurveDeltas(wD, wRef),
    };
  if (
    !s ||
    !Array.isArray(s.wCg) ||
    !Array.isArray(s.wAtMs) ||
    !Array.isArray(s.wBreakBefore) ||
    s.wCg.length !== s.wAtMs.length ||
    s.wCg.length !== t.cursor - t.curveBase ||
    s.wCg.some((e) => !o(e, 32767, -32767)) ||
    s.wAtMs.some((e, t) => !o(e, 6e4) || (t && e < s.wAtMs[t - 1])) ||
    s.wBreakBefore.some((e) => !o(e, 1200) || 0 === e || e < t.curveBase || e >= t.cursor) ||
    !Array.isArray(s.wHeld) ||
    s.wHeld.some((e) => !o(e, 1200) || e < t.curveBase || e >= t.cursor)
  )
    throw Error();
  if (t.snapshot) {
    if (wRef) throw Error();
    return { ...t, curve: s };
  }
  // A fragment names the point it continues: it must be the last one held.
  if (
    t.seq !== e.seq + 1 ||
    (s.wCg.length && e.cursor
      ? !wRef || wRef[0] !== e.curve.wAtMs.at(-1) || wRef[1] !== e.curve.wCg.at(-1)
      : wRef)
  )
    throw Error();
  return {
    ...t,
    card: n,
    curve: {
      ...e.curve,
      ...s,
      wCg: [...e.curve.wCg, ...s.wCg],
      wAtMs: [...e.curve.wAtMs, ...s.wAtMs],
      wBreakBefore: [...e.curve.wBreakBefore, ...s.wBreakBefore],
      wHeld: [...e.curve.wHeld, ...s.wHeld],
    },
  };
}
// Curve fragment: base64 delta stream from ref [atMs, cg] (0/0 if none), one
// byte per step or a marker (0xFF time, 0x80 weight) plus the LE absolute.
function decodeCurveDeltas(text, ref) {
  let b;
  try {
    b = atob(text);
  } catch {
    return null;
  }
  const wAtMs = [],
    wCg = [],
    u = (i) => (i + 2 > b.length ? NaN : b.charCodeAt(i) | (b.charCodeAt(i + 1) << 8));
  let [t, w] = ref || [0, 0];
  for (let i = 0, x; i < b.length;) {
    x = b.charCodeAt(i++);
    t = x === 255 ? u((i += 2) - 2) : t + x;
    x = b.charCodeAt(i++);
    w = x === 128 ? (u((i += 2) - 2) << 16) >> 16 : w + ((x << 24) >> 24);
    if (!(t >= 0) || i > b.length || Number.isNaN(x)) return null;
    wAtMs.push(t);
    wCg.push(w);
  }
  return typeof text === "string" && { wAtMs, wCg };
}
// A page bug while drawing a valid frame must not read as a corrupt frame:
// that would resync, close and reconnect into the same error forever.
function paint(render) {
  try {
    render();
  } catch (e) {
    console.error(e);
  }
}
function startUiStream() {
  if (!webUiPollingActive() || shotWs) return;
  clearTimeout(shotRetry);
  shotRetry = 0;
  shotResyncStrikes = 0;
  shotStale = true;
  paintUiStream();
  const socket = new WebSocket(
    (location.protocol === "https:" ? "wss://" : "ws://") + location.host + "/api/v1/ui/ui-stream",
  );
  shotWs = socket;
  shotGotShot = false;
  shotGotHome = false;
  homeReady = new Promise((resolve) => (homeResolve = resolve));
  shotSetup = setTimeout(() => {
    if (shotWs && (!shotGotShot || !shotGotHome)) shotWs.close();
  }, 8e3);
  socket.onopen = () => {
    if (shotWs !== socket || !webUiPollingActive()) {
      socket.close();
      return;
    }
    const known = homeFrame?.status?.presets && homeFrame.status.presetsTag;
    // The bind carries the subscriptions that fit the firmware's 640-byte
    // request buffer (kUiStreamRequestBytes); the rest follow as their own ops.
    const bind = {
        op: "bind",
        client: webUiClientId,
        ...(shotSeen || {}),
        ...(known ? { presetsTag: known } : {}),
        ops: [],
      },
      rest = [];
    for (const h of Object.values(streamHandlers)) {
      const op = h.subscribe();
      if (!op) continue;
      bind.ops.push(op);
      if (JSON.stringify(bind).length > 640) rest.push(bind.ops.pop());
    }
    if (!bind.ops.length) delete bind.ops;
    socket.send(JSON.stringify(bind));
    for (const op of rest) sendUiOperation(op);
    shotActivity();
  };
  socket.onmessage = (event) => {
    if (shotWs !== socket || !webUiPollingActive()) return;
    try {
      if (typeof event.data !== "string" || event.data.length > 28672) throw Error();
      const data = JSON.parse(event.data);
      uiFrameAt = Date.now();
      clearTimeout(shotDeadline);
      if (data.type === "alive") return;
      if (deliverUiFrame(data)) return;
      if (shotResync && !data.snapshot) return;
      if (data.type === "home") {
        const paddleOff =
          homeFrame?.status.physicalActivatorOn === true &&
          data.changes?.physicalActivatorOn === false;
        const boot = homeFrame?.boot;
        homeFrame = statusStreamFrame(shotGotHome ? homeFrame : null, data, homeFrame?.status);
        // A rebooted device invalidates the models that name their boot.
        if (boot !== homeFrame.boot) eachStream("reboot", homeFrame.boot);
        if ("timeUtcSec" in data.changes) {
          statusUtcAnchorSec = homeFrame.status.timeUtcSec;
          statusUtcAnchorAt = performance.now();
        }
        delete homeFrame.status.timeUtcSec;
        // One preset model for every view.
        if ("presets" in data.changes) ingestPresets(homeFrame.status);
        shotGotHome = true;
        homeStale = false;
        // Navigation visibility is a Home-stream field; applying it here keeps
        // the Diagnostic menu entry live on every view without a REST probe.
        if ("diagnosticPageVisible" in data.changes) applyDiagnosticNavigation(homeFrame.status);
        // The duration chart bands follow the active preset's window.
        if ("presets" in data.changes && activeView === "stats") paint(renderStatsDurChart);
        if (
          shotClock &&
          homeFrame.boot === shotClock.boot &&
          (homeFrame.status.cycle?.active === false ||
            (homeFrame.status.machineType === "paddle" && paddleOff))
        )
          finishShotClock();
        paint(renderHomeStream);
        if (
          Object.keys(data.changes).some(
            (k) => k.startsWith("cleaning.") || k === "physicalActivatorOn",
          )
        )
          paint(() => applyCleaning(homeFrame.status));
        if (
          updates &&
          Object.keys(data.changes).some((k) => /^(update|cleaning)\.|^configMutable$/.test(k))
        )
          paint(() => updates.applyStatus(homeFrame.status));
        if (activeView === "diagnostic") scheduleDiagPaint();
        // Live weight only moves the Settings cup hint.
        if (activeView === "settings")
          Object.keys(data.changes).some((k) => !SETTINGS_LIVE_PATHS.test(k))
            ? scheduleSettingsPaint()
            : paint(() => viewStatusHandlers.settingsLive?.(homeFrame.status));
        homeResolve(true);
      } else {
        if (!shotGotShot && !data.snapshot) throw Error();
        const next = uiStreamFrame(shotGotShot ? shotFrame : null, data);
        if (next === shotFrame) return;
        syncShotClock(next);
        // Home's recipe hint waits for the first answer and the first shot.
        const hintsStale =
          activeView === "home" && (!shotFrame || !shotFrame.card.valid !== !next.card.valid);
        shotFrame = next;
        if (hintsStale) viewStatusHandlers.homeHints?.(homeStatusCache());
        shotGotShot = true;
        shotResync = false;
        shotStale = !!next.stale;
        revealShotClockFinish();
        if (["active", "pending"].includes(next.phase))
          shotSeen = { cycle: next.cycle, boot: next.boot };
        else if (shotSeen && shotSeen.boot !== next.boot) shotSeen = null;
        // The installed app can raise the live view by itself at shot start.
        // The boot pairs with the cycle so a rebooted controller's restarted
        // cycle count still counts as a new shot.
        if (next.card.valid && next.card.live) {
          const liveKey = next.boot + "/" + next.cycle;
          if (liveKey !== autoLiveCycle) {
            autoLiveCycle = liveKey;
            if (appSetting("live") && !shotFsActive && activeView === "home" && !document.hidden)
              enterShotFullScreen();
          }
        } else autoLiveCycle = null;
        scheduleShotPaint();
      }
      if (shotGotHome && shotGotShot) clearTimeout(shotSetup);
    } catch {
      invalidateHomeStream();
      shotStale = true;
      scheduleShotPaint();
      // A frame the server keeps producing invalid must not ping-pong resync
      // forever: three bad frames on one connection degrade to the normal
      // close-and-retry error path instead of a silent churn loop. Strikes
      // reset only on a fresh connection, so recurring failures still count.
      if (shotResync || socket.readyState !== WebSocket.OPEN || ++shotResyncStrikes > 3)
        socket.close();
      else requestShotResync();
    }
  };
  socket.onclose = (event) => {
    if (shotWs !== socket) return;
    clearTimeout(shotSetup);
    clearTimeout(shotAlive);
    clearTimeout(shotDeadline);
    shotWs = null;
    resetUiStream();
    scheduleShotPaint();
    if (event?.code === 4001) {
      // The companion was just paired: this window keeps control, through it.
      if (event.reason === "paired") {
        claimWebUiOwnership();
        return;
      }
      const held = webUiTakeoverVisible();
      deactivateWebUi(event.reason);
      if (held) claimWebUiOwnership();
      return;
    }
    // 4002: the firmware closed a page it stopped hearing from; reconnect
    // quietly once visible (the visibility return covers a hidden page).
    if (event?.code === 4002) {
      if (!document.hidden && webUiPollingActive()) startUiStream();
      return;
    }
    // 4003: the firmware rejected an op. Clearing the free-form list views
    // makes the replayed subscriptions valid; the device is reachable.
    if (event?.code === 4003) eachStream("rejected");
    // Any other close is evidence, not a verdict: transient first failures
    // recover through the retry loop; only the five-failure budget paints.
    else if (webUiPollingActive()) noteReachFail({ network: true });
    // A refused upgrade names no reason: a pairing that ended leaves only this.
    if (event?.code !== 4003 && webUiPollingActive() && location.protocol === "https:")
      openCompanionPairing();
    if (webUiPollingActive())
      shotRetry = setTimeout(
        startUiStream,
        Math.min(1e4, 500 * 2 ** Math.min(shotTry++, 5)) * (0.8 + 0.4 * Math.random()),
      );
  };
}
// Module-scoped keepalive and resync: a tab back from the background re-arms them after frozen page timers.
// Frames prove the socket and ops or API calls the page: the ping only renews
// an active user's power window, probes a quiet live shot, and stays inside
// the firmware's silence limit. `hidden` holds a hidden page's idle frames.
function shotActivity() {
  if (!shotWs || shotWs.readyState !== 1 || !webUiPollingActive()) return;
  clearTimeout(shotAlive);
  clearTimeout(shotDeadline);
  sendUiOperation({
    op: "activity",
    seconds: webUiPowerSeconds(),
    hidden: document.hidden && !setupSession,
  });
  shotDeadline = setTimeout(() => shotWs && shotWs.close(), 1e4);
  shotAlive = setTimeout(shotKeepalive, 2e4);
}
function shotKeepalive() {
  shotTry = 0;
  const now = Date.now();
  if (
    sessionShotLive()
      ? now - uiFrameAt >= 2e4
      : (webUiPowerSeconds() && now - uiPowerAt >= 19e3) || now - uiSentAt >= 12e4
  )
    shotActivity();
  else shotAlive = setTimeout(shotKeepalive, 2e4);
}
function requestShotResync() {
  if (!shotWs || shotWs.readyState !== 1) return;
  shotResync = true;
  shotGotHome = shotGotShot = false;
  eachStream("resync");
  homeResolve(false);
  homeReady = new Promise((r) => (homeResolve = r));
  clearTimeout(shotSetup);
  shotSetup = setTimeout(() => shotWs && shotWs.close(), 8e3);
  shotWs.send('{"op":"resync"}');
}
// Firmware shot time, run locally between frames. Delay only makes a frame
// late, so the earliest arrival is the best estimate; the clock slews to it.
let shotClock = null,
  shotClockPaint = 0,
  shotClockFinish = null;
const shotClockSilenceMs = 1500;
function syncShotClock(frame) {
  const card = frame.card,
    now = performance.now(),
    c = shotClock;
  if (
    shotClockFinish &&
    (frame.boot !== shotClockFinish.boot || frame.cycle !== shotClockFinish.cycle || !card.valid)
  )
    cancelShotClockFinish();
  if (!card.valid || !card.live) {
    if (card.valid) finishShotClock();
    else {
      // An invalid card is an interrupted shot (reboot, takeover): no finish
      // frame will come, so the keep-awake hold drops to its grace minute.
      shotClock = null;
      keepShotAwake(false);
      if (shotClockPaint) cancelAnimationFrame(shotClockPaint);
      shotClockPaint = 0;
    }
    return;
  }
  if (shotClockFinish) return;
  const id = card.scaleAvailable === false ? "Weight" : "Elapsed";
  if (
    !c ||
    c.boot !== frame.boot ||
    c.cycle !== frame.cycle ||
    shotStale ||
    now - c.seen >= shotClockSilenceMs
  ) {
    const offset = card.elapsedMs - now;
    shotClock = {
      boot: frame.boot,
      cycle: frame.cycle,
      id,
      offset,
      target: offset,
      at: now,
      seen: now,
      shown: card.elapsedMs,
    };
    keepShotAwake(true);
  } else {
    c.id = id;
    c.target = Math.max(c.target, card.elapsedMs - now);
    c.seen = now;
  }
}
function shotClockElapsed() {
  const c = shotClock;
  if (!c)
    return shotClockFinish && !shotClockFinish.revealed
      ? shotClockFinish.elapsed
      : shotFrame.card.elapsedMs;
  if (!shotStale) {
    const now = Math.min(performance.now(), c.seen + shotClockSilenceMs),
      step = (now - c.at) * 0.1;
    c.offset += Math.max(-step, Math.min(step, c.target - c.offset));
    c.at = now;
    c.shown = now + c.offset;
  }
  return c.shown;
}
// A stop signal freezes the clock until the final firmware frame.
function finishShotClock() {
  const c = shotClock;
  if (!c) return;
  const elapsed = shotClockElapsed();
  shotClock = null;
  if (shotClockPaint) cancelAnimationFrame(shotClockPaint);
  shotClockPaint = 0;
  keepShotAwake(false);
  if (appSetting("vibrate")) navigator.vibrate?.(120);
  if (
    activeView === "home" &&
    !document.hidden &&
    $("shotHero" + c.id)?.animate &&
    !window.matchMedia?.("(prefers-reduced-motion: reduce)")?.matches
  )
    shotClockFinish = { boot: c.boot, cycle: c.cycle, id: c.id, elapsed };
}
function cancelShotClockFinish() {
  shotClockFinish?.animation?.cancel();
  shotClockFinish = null;
}
// The final duration swaps in place within one shown tenth; a larger
// correction fades out, swaps at zero opacity, and fades back in.
function revealShotClockFinish() {
  const f = shotClockFinish,
    e = f && $("shotHero" + f.id);
  if (!f || f.revealed || shotFrame?.card.live) return;
  if (activeView !== "home" || document.hidden || shotStale || !e) return cancelShotClockFinish();
  const fade = (from, done) => {
    f.animation = e.animate([{ opacity: from }, { opacity: 1 - from }], {
      duration: 120,
      fill: "forwards",
      easing: "ease-in-out",
    });
    f.animation.finished.then(
      () => shotClockFinish === f && done(),
      () => {},
    );
  };
  if (!f.animation)
    return Math.abs(f.elapsed - shotFrame.card.elapsedMs) < 150
      ? void (shotClockFinish = null)
      : fade(1, revealShotClockFinish);
  if (f.animation.playState !== "finished") return;
  f.revealed = true;
  f.animation.cancel();
  fade(0, () => (shotClockFinish.animation.cancel(), (shotClockFinish = null)));
  paintUiStream();
}
function scheduleShotClock() {
  if (
    shotClockPaint ||
    !shotClock ||
    shotStale ||
    (activeView !== "home" && !shotFsActive) ||
    document.hidden ||
    !webUiPollingActive()
  )
    return;
  shotClockPaint = requestAnimationFrame(() => {
    shotClockPaint = 0;
    if (
      !shotClock ||
      shotStale ||
      (activeView !== "home" && !shotFsActive) ||
      document.hidden ||
      !webUiPollingActive()
    )
      return;
    const elapsed = shotClockElapsed();
    if (performance.now() - shotClock.seen >= shotClockSilenceMs) {
      shotStale = true;
      paintUiStream();
      return;
    }
    heroNum(shotClock.id, ms(elapsed, 1), UNIT.s);
    if (shotFsActive) liveShotNums(true);
    scheduleShotClock();
  });
}
// The live view pushes a history entry so Back closes it. Route changes
// leave that entry intact; consuming it would undo the user's navigation.
let shotFsActive = false,
  shotFsPushed = false,
  shotFsConsumed = false,
  shotFsTimer = 0,
  shotFsExitEnd = null,
  shotFsLock = null,
  shotFsVideo = null,
  shotFsReturn = null,
  shotFsSignalsHome = null;
// Keeps the phone screen on while the live view is open. Plain HTTP has no
// Wake Lock API, so a looping video covering the card stands in.
function keepShotFsAwake(on) {
  if (!on) {
    if (shotFsLock) shotFsLock.release().catch(() => {});
    shotFsLock = null;
    if (shotFsVideo) shotFsVideo.pause();
    return;
  }
  if (navigator.wakeLock)
    return void navigator.wakeLock.request("screen").then(
      // Overlapping requests resolve in turn; each grant replaces the last.
      (l) => {
        if (!screenAwakeWanted()) return l.release();
        shotFsLock?.release().catch(() => {});
        shotFsLock = l;
      },
      () => {},
    );
  if (!shotFsVideo) {
    shotFsVideo = document.createElement("video");
    shotFsVideo.className = "heroAwake";
    // iOS WebKit keeps the display awake only during audible playback, so
    // the silent track plays unmuted there and muted everywhere else.
    shotFsVideo.muted = !(
      /iPhone|iPad|iPod/.test(navigator.userAgent) ||
      (navigator.maxTouchPoints > 1 && /Macintosh/.test(navigator.userAgent))
    );
    shotFsVideo.loop = shotFsVideo.playsInline = true;
    shotFsVideo.setAttribute("aria-hidden", "true");
    shotFsVideo.src =
      "data:video/mp4;base64,AAAAIGZ0eXBpc29tAAACAGlzb21pc28yYXZjMW1wNDEAAAMsbW9vdgAAAGxtdmhkAAAAAAAAAAAAAAAAAAAD6AAAB9AAAQAAAQAAAAAAAAAAAAAAAAEAAAAAAAAAAAAAAAAAAAABAAAAAAAAAAAAAAAAAABAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAgAAAld0cmFrAAAAXHRraGQAAAADAAAAAAAAAAAAAAABAAAAAAAAB9AAAAAAAAAAAAAAAAAAAAAAAAEAAAAAAAAAAAAAAAAAAAABAAAAAAAAAAAAAAAAAABAAAAAABAAAAAQAAAAAAAkZWR0cwAAABxlbHN0AAAAAAAAAAEAAAfQAAAAAAABAAAAAAHPbWRpYQAAACBtZGhkAAAAAAAAAAAAAAAAAABAAAAAgABVxAAAAAAALWhkbHIAAAAAAAAAAHZpZGUAAAAAAAAAAAAAAABWaWRlb0hhbmRsZXIAAAABem1pbmYAAAAUdm1oZAAAAAEAAAAAAAAAAAAAACRkaW5mAAAAHGRyZWYAAAAAAAAAAQAAAAx1cmwgAAAAAQAAATpzdGJsAAAAunN0c2QAAAAAAAAAAQAAAKphdmMxAAAAAAAAAAEAAAAAAAAAAAAAAAAAAAAAABAAEABIAAAASAAAAAAAAAABFUxhdmM2MS4xOS4xMDEgbGlieDI2NAAAAAAAAAAAAAAAGP//AAAAMGF2Y0MBQsAK/+EAF2dCwAqmEXsBEAAAAwAQAAADACDxImEYAQAGaMhCDxMgAAAAEHBhc3AAAAABAAAAAQAAABRidHJ0AAAAAAAAAHgAAAAAAAAAGHN0dHMAAAAAAAAAAQAAAAIAAEAAAAAAFHN0c3MAAAAAAAAAAQAAAAEAAAAcc3RzYwAAAAAAAAABAAAAAQAAAAIAAAABAAAAHHN0c3oAAAAAAAAAAAAAAAIAAAATAAAACwAAABRzdGNvAAAAAAAAAAEAAANcAAAAYXVkdGEAAABZbWV0YQAAAAAAAAAhaGRscgAAAAAAAAAAbWRpcmFwcGwAAAAAAAAAAAAAAAAsaWxzdAAAACSpdG9vAAAAHGRhdGEAAAABAAAAAExhdmY2MS43LjEwMwAAAAhmcmVlAAAAJm1kYXQAAAAPZYiCAvnP//+HooAAq8/AAAAAB0GaHAXznUA=";
    $("liveShot").append(shotFsVideo);
  }
  shotFsVideo.play().catch(() => {});
}
// Each browser's or installed app's own settings — the "This device" group in
// Settings. Plain browser-local switches the controller never sees; blocked
// storage reads as off and writes are best-effort.
const APP_SETTING_KEYS = {
  awake: "obbwAppAwake",
  live: "obbwAppLive",
  vibrate: "obbwAppVibrate",
  // js/launch.js reads it directly, before runtime.js loads.
  splash: "obbwAppSplash",
  batteryPct: "obbwAppBatteryPct",
  liveLandscape: "obbwAppLiveLandscape",
  // Stored as an opt-in so Home's preset list starts locked.
  presetUnlocked: "obbwAppPresetUnlocked",
};
// The saved language, or "" to follow the browser; false when it was not saved.
function saveLanguage(tag) {
  try {
    if (tag) localStorage.setItem("obbwLanguage", tag);
    else localStorage.removeItem("obbwLanguage");
    return true;
  } catch {
    return false;
  }
}
function appSetting(k) {
  try {
    return localStorage.getItem(APP_SETTING_KEYS[k]) === "1";
  } catch {
    return false;
  }
}
function setAppSetting(k, v) {
  try {
    if (v) localStorage.setItem(APP_SETTING_KEYS[k], "1");
    else localStorage.removeItem(APP_SETTING_KEYS[k]);
  } catch {
    // Storage blocked or full: the setting applies to this page only.
  }
  if (k === "batteryPct") document.documentElement.classList.toggle("showBattPct", v);
  if (k === "liveLandscape") document.documentElement.classList.toggle("liveLandscape", v);
  if (k !== "awake") return;
  if (v && sessionShotLive()) keepShotAwake(true);
  else if (!v && shotAwakeUntil) {
    clearTimeout(shotAwakeTail);
    shotAwakeUntil = 0;
    if (!shotFsActive) keepShotFsAwake(false);
  }
}
// The keep-awake setting holds the screen from shot start to a minute past
// the shot's end, independent of the live view (which holds it while open).
// One lock, two reasons: the live view, or the shot hold's grace minute.
let shotAwakeUntil = 0,
  shotAwakeTail = 0;
function screenAwakeWanted() {
  return shotFsActive || Date.now() < shotAwakeUntil;
}
function keepShotAwake(on) {
  on = on && appSetting("awake");
  if (on) {
    clearTimeout(shotAwakeTail);
    if (shotAwakeUntil !== Infinity) {
      shotAwakeUntil = Infinity;
      if (!shotFsActive) keepShotFsAwake(true);
    }
    return;
  }
  if (shotAwakeUntil !== Infinity) return;
  // The shot is over: hold the screen one more minute for the result. The
  // check re-arms while the live view holds the lock, so leaving it after the
  // grace minute still releases; it never releases the view's own hold.
  const tail = () => {
    if (Date.now() < shotAwakeUntil || shotFsActive)
      return void (shotAwakeTail = setTimeout(tail, 1e3));
    shotAwakeUntil = 0;
    keepShotFsAwake(false);
  };
  shotAwakeUntil = Date.now() + 6e4;
  clearTimeout(shotAwakeTail);
  shotAwakeTail = setTimeout(tail, 6e4 + 50);
}
// The live view carries the header's own signals node, so one renderer and
// its popovers serve both; it goes back to the header when the view closes.
function moveHeaderSignals(live) {
  const signals = $("headerSignals"),
    top = signals && $("liveShot").querySelector(".lsTop");
  if (!signals || !top) return;
  if (live) {
    shotFsSignalsHome ??= [signals.parentNode, signals.nextSibling];
    top.insertBefore(signals, $("liveShotClose"));
  } else if (shotFsSignalsHome) {
    shotFsSignalsHome[0].insertBefore(signals, shotFsSignalsHome[1]);
    shotFsSignalsHome = null;
  }
}
function enterShotFullScreen() {
  const view = $("liveShot");
  if (!view || shotFsActive) return;
  clearTimeout(shotFsTimer);
  if (shotFsExitEnd) {
    view.removeEventListener("animationend", shotFsExitEnd);
    shotFsExitEnd = null;
  }
  shotFsActive = true;
  shotFsReturn = document.activeElement;
  view.classList.remove("fsOut");
  view.hidden = false;
  moveHeaderSignals(true);
  document.body.classList.add("shotFs");
  keepShotFsAwake(true);
  // Script focus on the close button would paint the keyboard ring.
  view.focus({ preventScroll: true });
  // Open on the active preset, then the stream's latest frame if there is one.
  renderLiveShot();
  paintUiStream();
  shotFsPushed = false;
  try {
    history.pushState({ obbwShotFs: 1 }, "", location.href);
    shotFsPushed = true;
  } catch {
    // History blocked: shotFsPushed stays false, so Back is not intercepted.
  }
}
function exitShotFullScreen() {
  const view = $("liveShot");
  if (!view || !shotFsActive) return;
  shotFsActive = false;
  // Leaving full screen other than by Back also drops its history entry, so
  // Back is never a dead press; a route change has already moved past it.
  if (shotFsPushed && history.state?.obbwShotFs) {
    shotFsConsumed = true;
    history.back();
  }
  shotFsPushed = false;
  keepShotAwake(false);
  keepShotFsAwake(screenAwakeWanted() && !document.hidden);
  clearTimeout(shotFsTimer);
  const finish = () => {
    clearTimeout(shotFsTimer);
    if (shotFsExitEnd) {
      view.removeEventListener("animationend", shotFsExitEnd);
      shotFsExitEnd = null;
    }
    view.classList.remove("fsOut");
    view.hidden = true;
    moveHeaderSignals(false);
    document.body.classList.remove("shotFs");
    shotFsReturn?.focus?.();
  };
  if (
    !view.animate ||
    document.hidden ||
    (window.matchMedia && matchMedia("(prefers-reduced-motion: reduce)").matches)
  ) {
    finish();
    return;
  }
  view.classList.add("fsOut");
  shotFsExitEnd = function onEnd(e) {
    if (e.animationName !== "liveShotOut") return;
    view.removeEventListener("animationend", shotFsExitEnd);
    shotFsExitEnd = null;
    finish();
  };
  view.addEventListener("animationend", shotFsExitEnd);
  shotFsTimer = setTimeout(() => {
    if (!view.hidden) finish();
  }, 400);
}
// Returns true when a popstate only closed (or had already closed) the
// live view, so the router must not re-render the current view.
function exitFullScreenOnPop() {
  if (shotFsActive) {
    shotFsPushed = false;
    exitShotFullScreen();
    shotFsConsumed = false;
    return true;
  }
  if (shotFsConsumed) {
    shotFsConsumed = false;
    return true;
  }
  shotFsPushed = false;
  return false;
}
function initShotFullScreen() {
  const view = $("liveShot"),
    hero = $("shotHero"),
    close = $("liveShotClose");
  if (!view || view.dataset.fsBound) return;
  view.dataset.fsBound = "1";
  // No frame yet paints nothing, but the view still shows the active preset.
  $("liveShotGraph")._draw = () => (shotFrame ? paintUiStream() : shotFsActive && renderLiveShot());
  observePresetHost($("liveShotGraph"));
  let tap = 0;
  // A double tap or double click on the shot card opens the live view and on
  // the view closes it; the header pill and Enter on the card open it too.
  const onTap = (e) => {
    if (e.target.closest("a,button")) return;
    if (e.timeStamp - tap > 350) {
      // iOS resumes unmuted playback only from a gesture: a tap in the live
      // view restarts the keep-awake video if iOS paused it in the background.
      if (shotFsActive && shotFsVideo?.paused) keepShotFsAwake(true);
      return void (tap = e.timeStamp);
    }
    tap = 0;
    shotFsActive ? close.onclick() : enterShotFullScreen();
  };
  hero?.addEventListener("pointerup", onTap);
  view.addEventListener("pointerup", onTap);
  $("liveShotOpen")?.addEventListener("click", () => enterShotFullScreen());
  // Escape leaves the live view unless a header popover, sheet or dialog takes it first.
  document.addEventListener("keydown", (e) => {
    if (e.key === "Enter" && e.target === hero) enterShotFullScreen();
    if (
      e.key === "Escape" &&
      shotFsActive &&
      !e.defaultPrevented &&
      !e.target.closest("dialog,[role=dialog]:not(#liveShot)")
    )
      close?.onclick();
  });
  if (close) close.onclick = exitShotFullScreen;
}
// The diagnostic stream rides the owned shot socket as a view-scoped
// subscription: subscribe when the Diagnostic page appears, unsubscribe on
// every navigation so the device stops sending diagnostic frames.
let diagFrame = null,
  diagStreamWanted = false,
  diagPaint = 0,
  diagReady = Promise.resolve(false),
  diagResolve = null,
  diagSetup = 0;
function armDiagnosticReady() {
  clearTimeout(diagSetup);
  diagResolve?.(false);
  diagReady = new Promise((r) => (diagResolve = r));
  diagSetup = setTimeout(() => {
    if (diagStreamWanted && !diagnosticReady()) shotWs?.close();
  }, 8e3);
}
function diagnosticReady() {
  const s = diagFrame?.status;
  return !!(s?.health?.hwmon && s.nvs && s.tasks && s.scaleProfile);
}
function resolveDiagFrame() {
  if (diagnosticReady() && diagResolve) {
    const r = diagResolve;
    diagResolve = null;
    clearTimeout(diagSetup);
    r(true);
  }
}
function scheduleDiagPaint() {
  diagPaint ||
    (diagPaint = requestAnimationFrame(() => {
      diagPaint = 0;
      paintDiagnosticStream();
    }));
}
// Diagnostic reads the paths it does not own from the Home and Settings models.
function diagnosticStatus() {
  return mergeStatus(homeFrame?.status, diagFrame.status, settingsFrame?.status);
}
function paintDiagnosticStream() {
  if (activeView !== "diagnostic" || !diagFrame || homeStale) return;
  const s = diagnosticStatus();
  viewStatusHandlers.diagnosticLive?.(s);
  const apply = viewStatusHandlers["diagnostic"];
  if (apply && diagnosticReady()) apply(s);
}
async function loadDiagnosticStatus() {
  startUiStream();
  startDiagnosticStream();
  return (diagnosticReady() || (await diagReady)) && (await loadHomeStatus()) && diagnosticStatus();
}
function startDiagnosticStream() {
  if (!webUiPollingActive() || diagStreamWanted) return;
  diagStreamWanted = true;
  armDiagnosticReady();
  if (shotWs && shotWs.readyState === 1) shotWs.send('{"op":"diagnostic","on":true}');
}
// Every route change stops both streams: only a live subscription sends "off".
function stopDiagnosticStream() {
  clearTimeout(diagSetup);
  if (diagStreamWanted && shotWs && shotWs.readyState === 1)
    shotWs.send('{"op":"diagnostic","on":false}');
  diagStreamWanted = false;
  diagFrame = null;
  diagResolve && diagResolve(false);
  diagResolve = null;
}
registerStream("diagnostic", {
  subscribe() {
    if (!diagStreamWanted) return null;
    if (!diagResolve) armDiagnosticReady();
    return { op: "diagnostic", on: true };
  },
  frame(data) {
    if (!diagStreamWanted) return;
    const next = statusStreamFrame(diagFrame, data);
    if (next !== diagFrame) {
      diagFrame = next;
      scheduleDiagPaint();
    }
    resolveDiagFrame();
  },
  reset() {
    clearTimeout(diagSetup);
    diagFrame = null;
    diagResolve?.(false);
    diagResolve = null;
  },
});
// Standing Settings subscription (not in compatibility mode): its model holds
// the paths Home lacks and survives reconnects, named by its tag.
let settingsFrame = null,
  settingsStreamWanted = false,
  settingsPaint = 0,
  settingsReady = null,
  settingsResolve = null;
// Home paths the Settings form does not show.
const SETTINGS_LIVE_PATHS =
  /^(scale\.(observedWeightG|timerMs)$|timeUtcSec$|quickRevert\.remainingS$|cupPresence\.|connections\.)/;
const settingsSubscribeOp = () => ({
  op: "settings",
  on: true,
  ...(settingsFrame && { tag: settingsFrame.tag }),
});
function settingsSendSubscribe() {
  sendUiOperation(settingsSubscribeOp());
}
registerStream("settings", {
  subscribe: () => (settingsStreamWanted ? settingsSubscribeOp() : null),
  frame(data) {
    if (!settingsStreamWanted) return;
    if (!Number.isInteger(data.tag)) throw Error();
    settingsFrame = { ...statusStreamFrame(settingsFrame, data), tag: data.tag };
    settingsResolve?.(true);
    settingsResolve = settingsReady = null;
    scheduleSettingsPaint();
    // Diagnostic reads the Micra account paths from this model.
    if (activeView === "diagnostic") scheduleDiagPaint();
  },
  // The Settings model outlives the socket, but not the device boot.
  reset() {
    settingsResolve?.(false);
    settingsResolve = settingsReady = null;
  },
  reboot(boot) {
    if (settingsFrame && settingsFrame.boot !== boot) settingsFrame = null;
  },
});
// The Technical hero's deck: the hero card is the latest shot and two cards
// show the shots before it, as Stats rows. A new cycle shifts the deck at once;
// each stored hero then refetches them in one rows-only Stats fetch, since a
// cycle the log never keeps (a rinse) or a cycle this page never painted
// leaves the shift wrong. Until rows arrive the deck is the hero card alone.
const heroDeck = { older: null, last: null, key: "", request: 0, sentAt: 0, rows: [], shown: null },
  HERO_DECK_NONE = [];
// A stored hero card as a Stats row, so every deck card draws from one shape.
function heroDeckRow({ card: c, curve }) {
  return {
    ...c.rule,
    ...curve,
    ...c,
    goalG: c.goal,
    actualG: c.weight,
    avgFlowGS: c.averageFlowGps,
    durationS: c.elapsedMs / 1e3,
    firstDropS: c.firstDropMs != null ? c.firstDropMs / 1e3 : null,
    tareS: c.tareMs != null ? c.tareMs / 1e3 : null,
    stopDetail: c.endReason,
    cutLineG: c.cutG,
  };
}
// Each paint: a new shot pushes the stored card it replaces onto the deck.
function syncHeroDeck(f) {
  const key = f.boot + "/" + f.cycle;
  if (key !== heroDeck.key) {
    if (heroDeck.last && heroDeck.older)
      heroDeck.older = [heroDeckRow(heroDeck.last), ...heroDeck.older].slice(0, 2);
    // The shift is a guess: the next stored hero refetches, even one seen before.
    Object.assign(heroDeck, { key, last: null, fetched: "" });
  }
  if (f.phase === "idle" && !f.card.live) {
    heroDeck.last = f;
    heroDeckFetch();
  }
  renderHeroDeck();
}
function resetHeroDeck() {
  Object.assign(heroDeck, { older: null, last: null, key: "", request: 0, fetched: "" });
  renderHeroDeck();
}
registerStream("heroDeck", {
  subscribe: () => null,
  claim: (d) => d.type === "stats" && heroDeck.request > 0 && d.request === heroDeck.request,
  frame: heroDeckFrame,
  reset: () => (heroDeck.request = 0),
  reboot: resetHeroDeck,
  hero: syncHeroDeck,
});
// The send time outlives a close: a refused fetch retries every five seconds.
function heroDeckFetch() {
  const wait = heroDeck.sentAt + 5e3 - Date.now();
  clearTimeout(heroDeck.retry);
  if (heroDeck.fetched === heroDeck.key || !heroDeck.last || shotWs?.readyState !== 1) return;
  if (wait > 0) return void (heroDeck.retry = setTimeout(heroDeckFetch, wait));
  Object.assign(heroDeck, {
    request: ++uiState.statsNextRequest,
    sentAt: Date.now(),
    rows: [],
    at: heroDeck.key,
  });
  sendUiOperation({
    op: "stats",
    on: true,
    fetch: true,
    request: heroDeck.request,
    offset: 1,
    limit: 2,
    sort: "date",
    dir: "desc",
    filter: {},
  });
}
// Rows as Stats sends them: values in its column order, then the curve.
function heroDeckFrame(m) {
  try {
    if (!m.rowBase) heroDeck.cols = m.cols.split(",");
    for (const a of m.rows) {
      const r = { ...Object.fromEntries(heroDeck.cols.map((k, i) => [k, a[i]])), ...a.at(-1) };
      heroDeck.rows.push(r.wD === undefined ? r : Object.assign(r, decodeCurveDeltas(r.wD)));
    }
  } catch {
    return void (heroDeck.request = 0);
  }
  if (m.more) return;
  heroDeck.request = 0;
  // A shot that started meanwhile moved the deck: the next move refetches.
  if (heroDeck.at === heroDeck.key)
    Object.assign(heroDeck, { older: heroDeck.rows, fetched: heroDeck.at });
  renderHeroDeck();
}
function heroSlide(r, mode) {
  const s = document.createElement("section"),
    kind = /wall_limit$/.test(r.stopDetail) ? "max_time" : r.verdict || "",
    cut = r.channeling
      ? __WEBUI_TEXT__("runtime.cut_channeling")
      : r.cutLineG > r.goalG
        ? __WEBUI_TEXT__("runtime.cut_extended")
        : r.cutLineG > 0 && r.cutLineG < r.goalG
          ? __WEBUI_TEXT__("runtime.cut_stopped_early")
          : "",
    figure = (v, u, c = "") =>
      Number.isFinite(v) ? `<b class="${c}">${smallUnit(fixed(Math.max(0, v)), u)}</b>` : "";
  s.className = "shotHero heroSlide";
  // The deck's cards take the hero's own look and colour rules.
  s.dataset.hero = mode;
  s.dataset.tint = heroTint(
    r,
    null,
    kind,
    0,
    false,
    mode === "technical" ? "forecast" : heroTintMode(),
  );
  s.setAttribute("role", "group");
  s.setAttribute("aria-roledescription", __WEBUI_TEXT__("home.deck_slide"));
  s.innerHTML = `<div class="heroBody"><p class="heroLabel"><span class="heroDot" aria-hidden="true"></span><span>${
    kind === "max_time"
      ? __WEBUI_HTML__("runtime.max_time")
      : kind
        ? escHtml(verdictLabel(kind))
        : __WEBUI_HTML__("home.hero_last_shot")
  }</span><span>${r.presetName ? " · " + escHtml(presetLabel(r.presetName)) : ""}</span>${
    cut ? `<span class="heroPills"><span class="heroPill">${escHtml(cut)}</span></span>` : ""
  }</p><div class="heroNums">${figure(r.durationS, UNIT.s, "heroTime")}${figure(r.avgFlowGS, UNIT.gPerS, "heroFlow")}<p class="heroNum">${figure(r.actualG, UNIT.g)}</p></div><div class="heroChart${mode === "technical" ? " shotPresetChart" : ""}" role="img"></div></div>`;
  return s;
}
function renderHeroDeck() {
  const deck = $("heroDeck"),
    hero = $("shotHero"),
    track = $("heroDeckTrack");
  if (!deck || !hero) return;
  const rows = heroDeck.older || HERO_DECK_NONE,
    mode = hero.dataset.hero,
    look = mode + heroTintMode(),
    dots = $("heroDeckDots");
  deck.classList.toggle("multi", rows.length > 0);
  deck.classList.toggle("pinned", hero.classList.contains("live"));
  if (!track.dataset.bound) {
    track.dataset.bound = "1";
    track.addEventListener("scroll", () => {
      const s = track.children,
        i = s[1] ? Math.round(track.scrollLeft / (s[1].offsetLeft - s[0].offsetLeft)) : 0;
      if (heroDeck.to != null) heroDeck.to = i === heroDeck.to ? null : heroDeck.to;
      else if (i !== heroDeck.i) markHeroDeck(i);
    });
    // A pill-driven scroll already marked its target; drags and the scroll's end hand control back.
    ["scrollend", "pointerdown"].forEach((t) =>
      track.addEventListener(t, () => (heroDeck.to = null)),
    );
  }
  if (heroDeck.shown !== rows || heroDeck.look !== look) {
    heroDeck.shown = rows;
    heroDeck.look = look;
    track.querySelectorAll(".heroSlide").forEach((e) => e.remove());
    dots.replaceChildren();
    [hero, ...rows].forEach((r, i) => {
      const s = r === hero ? hero : track.appendChild(heroSlide(r, mode)),
        b = dots.appendChild(document.createElement("button"));
      b.type = "button";
      b.setAttribute("role", "tab");
      // Each pill names its shot by time; heroNum keeps the hero's ticking.
      b.textContent = s.querySelector(".heroTime")?.textContent || "";
      b.onclick = () => deck.classList.contains("pinned") || scrollHeroDeck(i, true);
      const host = r !== hero && s.querySelector(".heroChart");
      if (!host) return;
      const m = shotRuleModel(r),
        model = buildShotSparkModel(r),
        rule = r.actualG != null && m.mode === "active" ? m : null,
        d = { live: false, shotId: r.id, verdict: r.verdict, shotType: r.shotType };
      if (mode !== "technical")
        return renderHeroChart(
          host,
          model,
          rule,
          r.goalG,
          host.previousSibling.lastChild.textContent,
          d,
        );
      // Drawn once the deck has a width; the shared observer redraws it.
      host._draw = () => renderHeroTechnicalChart(host, d, model, rule);
      observePresetHost(host);
    });
    if (heroDeck.i > rows.length) scrollHeroDeck(0);
  }
  [hero, ...track.querySelectorAll(".heroSlide")].forEach(
    (s, i) => dots.children[i] && (dots.children[i].dataset.tint = s.dataset.tint),
  );
  if (deck.classList.contains("pinned") && heroDeck.i) scrollHeroDeck(0);
  markHeroDeck(heroDeck.i || 0);
}
function scrollHeroDeck(i, smooth) {
  const s = $("heroDeckTrack").children;
  heroDeck.to = smooth && i !== heroDeck.i ? i : null;
  $("heroDeckTrack").scrollTo({
    left: s[i].offsetLeft - s[0].offsetLeft,
    behavior: smooth ? "smooth" : "instant",
  });
  markHeroDeck(i);
}
// Header, pills and slide labels follow the shown card.
function markHeroDeck(i) {
  const slides = $("heroDeckTrack").children,
    n = slides.length;
  heroDeck.i = i = Math.min(i, n - 1);
  const at = (i ? heroDeck.shown?.[i - 1] : heroDeck.last?.card)?.endedAtLocalSec;
  $("heroDeckWhich").textContent = [
    __WEBUI_TEXT__("home.deck_latest"),
    __WEBUI_TEXT__("home.deck_previous"),
    __WEBUI_TEXT__("home.deck_earlier"),
  ][i];
  $("heroDeckAge").textContent = at ? "· " + formatHumanTime(at) : "";
  $("heroDeckCount").textContent = sub(__WEBUI_TEXT__("home.deck_count"), [i + 1, n]);
  [...$("heroDeckDots").children].forEach((b, k) => {
    b.setAttribute("aria-selected", k === i);
    slides[k]?.setAttribute("aria-label", sub(__WEBUI_TEXT__("home.deck_count"), [k + 1, n]));
  });
}
function ensureSettingsStream() {
  if (settingsStreamWanted || compatMode) return;
  settingsStreamWanted = true;
  settingsSendSubscribe();
}
function settingsSnapshotOk(s) {
  return typeof s.config?.dripDelayMs === "number" && Array.isArray(s.scale?.history);
}
// One owner per path: objects several models hold merge key by key.
function mergeStatus(...models) {
  const out = {},
    plain = (v) => v?.constructor === Object;
  for (const model of models)
    for (const [k, v] of Object.entries(model || {}))
      out[k] = plain(out[k]) && plain(v) ? mergeStatus(out[k], v) : v;
  return out;
}
function settingsStatus() {
  return homeFrame && settingsFrame ? mergeStatus(homeFrame.status, settingsFrame.status) : null;
}
// A warm entry paints the cached model with no op.
async function loadSettingsStatus() {
  startUiStream();
  ensureSettingsStream();
  if (!settingsFrame) await (settingsReady ||= new Promise((r) => (settingsResolve = r)));
  return settingsFrame && (await loadHomeStatus()) && settingsStatus();
}
function scheduleSettingsPaint() {
  settingsPaint ||= requestAnimationFrame(() => {
    settingsPaint = 0;
    const s = !homeStale && settingsStatus();
    if (s && activeView === "settings") paint(() => viewStatusHandlers.settings?.(s));
  });
}
let uiSentAt = 0,
  uiPowerAt = 0,
  uiFrameAt = 0;
function noteUiSent(power) {
  uiSentAt = Date.now();
  if (power) uiPowerAt = uiSentAt;
}
// A subscribed type's frames go to its handler (or to one that claims a
// request of its own, as the hero deck's Stats fetch); a pending resync drops
// all but snapshots and cursor-carrying frames (the log) until then. Returns
// whether a handler owns the frame; the offline copy delivers its pages here.
function deliverUiFrame(data) {
  const stream =
    Object.values(streamHandlers).find((h) => h.claim?.(data)) || streamHandlers[data.type];
  if (stream && (stream.cursor || !shotResync || data.snapshot)) stream.frame(data);
  return !!stream;
}
function sendUiOperation(op) {
  if (shotWs?.readyState !== 1) return;
  shotWs.send(JSON.stringify(op));
  noteUiSent(op.seconds > 0);
}
function diagSnapshotOk(s) {
  return (
    typeof s.relayClosed === "boolean" &&
    typeof s.controlSource === "string" &&
    typeof s.safety?.fault === "string" &&
    typeof s.scale?.controlState === "string"
  );
}
// Offline: with nothing in reach, Shots and History read this browser's copy
// of the companion's archive (records.js), kept only through a paired
// companion with its shot archive on and, with a Web UI password, only for a
// remembered sign-in. The ui-stream socket becomes a local one the copy
// answers, so both pages run as they do online; any other page tries to
// reconnect first. The marker ({at, shots, history, auth, failed}) says what
// the copy holds, for the overlay and Diagnostic, without opening it.
let offlineView = false;
const OFFLINE_KEY = "obbwCopy";
// Removes the record copy that older versions kept in this browser.
try {
  localStorage.removeItem("obbwOfflineCopy");
  indexedDB.deleteDatabase("obbw-records");
} catch {
  // Storage blocked or full: there is no legacy copy to clear.
}
function offlineCopy() {
  try {
    const c = JSON.parse(localStorage.getItem(OFFLINE_KEY) || "null");
    return c && (!c.auth || localStorage.getItem(SESSION_KEY)) ? c : null;
  } catch {
    return null;
  }
}
function offlineCopyAllowed() {
  try {
    return !sessionToken() || !!localStorage.getItem(SESSION_KEY);
  } catch {
    return false;
  }
}
// null erases the copy; the first one asks the browser to keep it under storage pressure.
function noteOfflineCopy(facts) {
  try {
    if (!facts) {
      if (localStorage.getItem(OFFLINE_KEY) === null) return;
      localStorage.removeItem(OFFLINE_KEY);
      indexedDB.deleteDatabase("obbw-copy");
      return;
    }
    if (!localStorage.getItem(OFFLINE_KEY)) navigator.storage?.persist?.().catch(() => {});
    localStorage.setItem(OFFLINE_KEY, JSON.stringify({ ...facts, auth: !!sessionToken() }));
  } catch {
    // Storage blocked or full: this browser keeps no copy.
  }
}
// The out-of-reach overlay offers the copy once it holds records, or once the
// companion answers now that its archive holds records the copy can take (the
// last good answer that stands in for a failed request does not count); `on`
// false withdraws the offer.
function offerOfflineView(on) {
  const b = $("webUiOffline"),
    held = offlineCopy(),
    last = uiState.companionHere;
  if (!b) return;
  b.hidden = !on || !(held?.shots > 0 || held?.history > 0);
  if (on && b.hidden && offlineCopyAllowed() && navigator.serviceWorker?.controller)
    companionHere(true).then((c) => {
      const a = c !== last && c?.paired && c.archive;
      b.hidden =
        !document.body.classList.contains("webUiInactive") ||
        !(a?.on && a.copy && a.available && (a.shotsTotal > 0 || a.historyTotal > 0));
    });
}
async function openOfflineView() {
  try {
    await (await ensureViewHook("stats")).openOffline();
  } catch {
    message(__WEBUI_TEXT__("shell.unable_to_load_view"), "error");
  }
}
// The copy's answer(op) serves every op this page sends while offline.
function enterOfflineView(answer) {
  stopUiStream();
  offlineView = true;
  document.body.classList.add("offlineView");
  shotWs = { readyState: 1, send: (text) => answer(JSON.parse(text)), close() {} };
  retryOnline(false);
  hideInactiveOverlay();
  routeRendererHook(/^\/(stats|history)$/.test(location.pathname) ? location.pathname : "/stats");
}
// A reconnect closes the local socket: the pages subscribe again on the real one.
function leaveOfflineView() {
  if (!offlineView) return;
  offlineView = false;
  clearTimeout(offlineRetry);
  document.body.classList.remove("offlineView");
  clearMessage();
  stopUiStream();
}
// Offline, the page leaves the copy on its own once back in reach: a quiet
// Reload when it shows again or the network returns, and every 30 s while shown.
let offlineRetry = 0;
function retryOnline(now) {
  clearTimeout(offlineRetry);
  if (!offlineView || document.hidden) return;
  if (now) claimWebUiOwnership(null, true);
  offlineRetry = setTimeout(retryOnline, 3e4, true);
}
// Offline, any other page tries Reload first: in reach, it opens live; out of
// reach, the overlay stays with its offer.
function closeOfflinePage() {
  showInactiveOverlay();
  offerOfflineView(true);
  claimWebUiOwnership();
}
function offlineViewNote() {
  const at = offlineCopy()?.at;
  message(
    sub(__WEBUI_TEXT__("runtime.offline_view_note"), [
      at ? formatDate(at, { dateStyle: "medium", timeStyle: "short" }) : "—",
    ]),
  );
}
// The record pages run while this window owns the controller, and offline.
const recordsActive = () => offlineView || webUiPollingActive();
// After the first view paints, subscribe the standing Settings stream in the
// background; compat mode has no Settings view. Stats and History subscribe
// on their first visit (their module owns the subscription) and then stay
// standing for the session.
function ensureBackgroundStreams() {
  if (!webUiPollingActive() || compatMode) return;
  ensureSettingsStream();
}
// The installed-app class: an https page served by the paired companion.
// Only such a page holds its claim across idle time; plain http, a browser
// tab and an unresolved companion status keep the standard 15-minute lock.
let webUiInactiveReason = "",
  webUiEpochClaimUsed = false,
  webUiEpochClaimPending = false;
function webUiStandalone() {
  return matchMedia("(display-mode: standalone)").matches || !!navigator.standalone;
}
function webUiPwaClass() {
  return (
    location.protocol === "https:" && webUiStandalone() && uiState.companionHere?.paired === true
  );
}
// Claim-first: an installed-app page returning with its stream down
// re-establishes ownership before anything else — the claim attaches while
// this screen still holds it and takes the slot back after a reboot or a
// takeover took it while hidden, so no return can end on a locked, silent
// page. A socket still alive (a quick look, or one just connecting) sends
// nothing: the stream machinery owns recovery until the socket is gone.
function webUiClaimFirst() {
  if (setupSession || !webUiPwaClass() || activeView === "admin") return false;
  if (shotWs) return false;
  if (!webUiPollingActive() && webUiInactiveReason !== "takeover") return false;
  claimWebUiOwnership();
  return true;
}
// One silent re-claim per visibility epoch for a takeover close an
// installed-app page actually sees: deactivateWebUi holds the overlay while
// the claim runs, so winning the UI back never flashes; the overlay paints
// only when the claim fails. A hidden page spends nothing — its return
// re-claims instead. The bound keeps two installed pages from steal-flapping.
function webUiTakeoverVisible() {
  if (document.hidden || webUiEpochClaimUsed || !webUiPwaClass() || activeView === "admin")
    return false;
  webUiEpochClaimUsed = true;
  webUiEpochClaimPending = true;
  return true;
}
// A page hidden for 5 minutes drops its stream (a live shot rechecks every
// 30 s); phones freeze hidden timers, so the return also closes after such an
// absence. An open socket delivered every frame in order: coming back needs
// only the liveness ping. Setup sessions and the 15-minute inactivity
// deactivation are untouched.
const HIDDEN_CLOSE_MS = 3e5;
let hiddenAt = 0,
  hiddenPerf = 0,
  hiddenClose = 0;
function closeHiddenStream() {
  if (!document.hidden || setupSession) hiddenClose = 0;
  else if (sessionShotLive()) hiddenClose = setTimeout(closeHiddenStream, 3e4);
  else {
    hiddenClose = 0;
    stopUiStream();
  }
}
function onPageVisibility() {
  clearTimeout(hiddenClose);
  hiddenClose = 0;
  // Offline, the local socket stays open; a return tries to come back online.
  if (offlineView) return retryOnline(true);
  if (document.hidden) {
    hiddenAt = Date.now();
    hiddenPerf = performance.now();
    if (!setupSession) {
      hiddenClose = setTimeout(closeHiddenStream, HIDDEN_CLOSE_MS);
      shotActivity();
    }
    return;
  }
  const away = hiddenAt ? Date.now() - hiddenAt : 0,
    // A suspended page's monotonic clock may stand still: the wall-clock
    // anchor moves by the sleep it missed.
    missed = away - (performance.now() - hiddenPerf);
  if (hiddenAt && statusUtcAnchorAt && missed > 1e3) statusUtcAnchorAt -= missed;
  hiddenAt = 0;
  webUiEpochClaimUsed = false;
  if (shotFsActive) keepShotFsAwake(true);
  else if (Date.now() < shotAwakeUntil && appSetting("awake")) keepShotFsAwake(true);
  if (webUiClaimFirst()) return;
  if (!webUiPollingActive() || setupSession) return;
  if (away >= HIDDEN_CLOSE_MS && !sessionShotLive()) stopUiStream();
  shotWs && shotWs.readyState === 1 ? shotActivity() : startUiStream();
}
// The splash, keep-awake and auto live view settings belong to the installed
// app; the class gates them (and anything else pwaOnly) from first paint.
document.documentElement?.classList?.toggle("pwaApp", webUiStandalone());
document.documentElement?.classList?.toggle("showBattPct", appSetting("batteryPct"));
document.documentElement?.classList?.toggle(
  "liveLandscape",
  webUiStandalone() && appSetting("liveLandscape"),
);
document.addEventListener("visibilitychange", onPageVisibility);
window.addEventListener("online", () => retryOnline(true));
if (document.hidden) onPageVisibility();
// Every https page knows its companion from load on, whatever view it opens
// on (the manifest shortcuts included); resolving it re-evaluates the hold.
if (location.protocol === "https:") companionHere().then(refreshWebUiHold);
window.addEventListener("pagehide", stopUiStream);
// Unloading the page drops every unsaved Save/Revert section (setSaveDirty
// marks them) and an autosave still pending or in flight.
// Unsaved edits anywhere: a dirty Save button or any autosave or draft flag.
function hasUnsavedEdits() {
  return !!(
    document.querySelector('[data-dirty="1"]') ||
    [
      "config",
      "brew",
      "dateTime",
      "ble",
      "power",
      "frontend",
      "laMarzocco",
      "quick",
      "logLevels",
      "profileAuto",
    ].some((k) => uiState[k + "Dirty"])
  );
}
window.addEventListener("beforeunload", (e) => {
  if (!fwReloading && hasUnsavedEdits()) e.preventDefault();
});
window.addEventListener("pageshow", () => {
  // A restored page starts fresh here; its visibility return must not redo it.
  hiddenAt = 0;
  if (webUiClaimFirst()) return;
  if (webUiPollingActive() && !setupSession) startUiStream();
});
function setHomeSub(id, v) {
  const e = $(id);
  if (e && e.textContent !== v) e.textContent = v;
}
// What the hero held while the current cycle brewed live — cycle key, tint,
// last flow text — kept so the finalize window after the shot ends shows the
// shot that just finished, not an empty card.
let heroLive = { cycle: null, tint: null, flow: null };
function renderShotHero(d) {
  const hero = $("shotHero");
  if (!hero) return;
  const t = (id, v) => ($("shotHero" + id).textContent = v),
    wt = typeof d.weight === "number" ? d.weight : null,
    goal = d.goal,
    // Scale-loss backup: a finished shot shows its estimated yield, a live
    // one its clock against the backup's stop time.
    sl = d.scaleLoss,
    est = !d.live && sl && sl.estimatedG != null ? Math.round(sl.estimatedG) : null,
    el = d.elapsedMs,
    drop = d.firstDropMs,
    model = buildShotSparkModel({
      wCg: d.wCg,
      wAtMs: d.wAtMs,
      wBreakBefore: d.wBreakBefore,
      wHeld: d.wHeld,
      wTruncated: d.wTruncated,
      durationS: typeof el === "number" ? el / 1000 : null,
      firstDropS: drop != null ? drop / 1000 : null,
      tareS: d.tareMs != null ? d.tareMs / 1000 : null,
      dropS: d.dropS,
      dropCg: d.dropCg,
      extendedS: d.extendedS,
      extCg: d.extCg,
      atmS: d.atmS,
      atmCg: d.atmCg,
      atmClearedS: d.atmClearedS,
      endS: d.endS,
      endCg: d.endCg,
      extractionExtended: d.extractionExtended,
      slowExtractionExtended: d.slowExtractionExtended,
      goalG: goal,
    });
  hero.hidden = false;
  hero.classList.toggle("live", !!d.live);
  t("Preset", d.presetName && d.presetName !== "—" ? " · " + presetLabel(d.presetName) : "");
  const noScale = d.scaleAvailable === false;
  const label = heroNum(
    "Weight",
    ...(est !== null
      ? ["~" + num(est), UNIT.g]
      : sl && sl.state === "finished"
        ? [__WEBUI_TEXT__("runtime.weight_unknown")]
        : noScale
          ? [ms(d.clockMs, 1), UNIT.s]
          : wt === null
            ? ["—"]
            : [fixed(wt), UNIT.g]),
  );
  const chip = (id, v) => {
    const e = $("shotHero" + id);
    e.hidden = !v;
    e.textContent = v || "";
  };
  heroNum("Elapsed", (!noScale || est !== null) && ms(d.clockMs, 1), UNIT.s);
  // Live flow: the chart's latest point; none during a touch hold or once
  // stale. A finished shot shows its average.
  const fi = model ? model.flowCurve.findLastIndex(Number.isFinite) : -1,
    flow =
      noScale || drop == null || (d.live && (wt === null || d.touchHold))
        ? null
        : !d.live
          ? d.averageFlowGps
          : fi >= 0 && d.wAtMs.at(-1) - d.wAtMs[fi] <= 1000
            ? model.flowCurve[fi]
            : null;
  // A finished card fades the live flow into its average; the finalize window,
  // with no average yet, keeps the last live flow on the card.
  const fe = $("shotHeroFlow"),
    ft = Number.isFinite(flow) && num(Math.max(0, flow), 1);
  if (d.live && ft) heroLive.flow = ft;
  const ftHold = ft || (d.holdLive && heroLive.flow) || "";
  heroFadeSwap(
    fe,
    () => heroNum("Flow", ftHold, UNIT.gPerS),
    !d.live && (ftHold && withUnit(ftHold, UNIT.gPerS)) !== (!fe.hidden && fe.textContent),
  );
  chip("Touch", !noScale && d.live && d.touchHold && __WEBUI_TEXT__("home.hero_touch_hold"));
  // Pills say how the cut line ended the shot when not at the target.
  const kind = d.live ? "" : /wall_limit$/.test(d.endReason) ? "max_time" : d.verdict || "",
    cut =
      sl && sl.state !== "recovered"
        ? __WEBUI_TEXT__("home.hero_no_scale")
        : d.live
          ? ""
          : d.channeling
            ? __WEBUI_TEXT__("runtime.cut_channeling")
            : d.cutG > d.goal
              ? __WEBUI_TEXT__("runtime.cut_extended")
              : d.cutG > 0 && d.cutG < d.goal
                ? __WEBUI_TEXT__("runtime.cut_stopped_early")
                : "";
  chip("Cut", cut);
  const mode =
    d.live && sl && sl.state === "recovered"
      ? __WEBUI_TEXT__("runtime.scale_back")
      : noScale
        ? __WEBUI_TEXT__("home.hero_no_scale")
        : d.live
          ? {
              timer_only: __WEBUI_TEXT__("runtime.timer_only"),
              manual: __WEBUI_TEXT__("runtime.manual"),
              rinse: __WEBUI_TEXT__("runtime.rinse"),
            }[(d.shotType || "").toLowerCase()] || ""
          : formatShotEnded(d.endReason, d.verdict);
  chip("Mode", !kind && !cut && mode !== "—" && mode);
  $("shotHeroPills").hidden = ["Cut", "Touch", "Mode"].every((id) => $("shotHero" + id).hidden);
  const m = d.live
      ? liveRuleModel
      : // The finalize window carries no stored rule: the live corridor of
        // the same cycle keeps the chart until the record lands.
        (d.rule &&
          shotRuleModel({
            ...d.rule,
            goalG: d.goal,
            shotType: d.shotType,
            firstDropS: d.firstDropMs / 1e3,
          })) ||
        (d.holdLive && liveRuleModel),
    technical = heroCardMode() === "technical",
    // The Technical hero always speaks forecast: its zone glow and accent
    // follow the SAP whatever tint mode the colourful card would use.
    tintMode = technical ? "forecast" : heroTintMode();
  let tint = heroTint(d, m, kind, el, noScale, tintMode);
  // The finalize window has no verdict yet: keep the colour the shot ended in;
  // the stored verdict retints the card when it lands.
  if (d.live) heroLive.tint = tint;
  else if (tint === "neutral" && d.holdLive && heroLive.tint) tint = heroLive.tint;
  hero.dataset.tint = tint;
  hero.dataset.hero = technical ? "technical" : "colorful";
  // Live forecast fades brand brown into the predicted colour; the firmware
  // owns the blend percent, the browser just renders it.
  hero.style.setProperty(
    "--tp",
    (d.live && tintMode === "forecast" && d.tintClass
      ? Math.max(0, Math.min(100, +d.tintPct || 0))
      : 100) + "%",
  );
  t(
    "State",
    d.live
      ? heroStateText(d, tint, m, el, tintMode) ||
          (tint === "fast"
            ? __WEBUI_TEXT__("home.hero_running_fast")
            : tint === "on_recipe"
              ? // The technical hero keeps the calm label: its lit window zone
                // already says "in the window".
                technical
                ? __WEBUI_TEXT__("home.hero_brewing")
                : __WEBUI_TEXT__("home.hero_in_window")
              : tint === "slow"
                ? __WEBUI_TEXT__("home.hero_past_window")
                : __WEBUI_TEXT__("home.hero_brewing"))
      : kind === "max_time"
        ? __WEBUI_TEXT__("runtime.max_time")
        : kind
          ? verdictLabel(kind)
          : __WEBUI_TEXT__("home.hero_last_shot"),
  );
  const spark = $("shotHeroSpark"),
    rule = !noScale && m && m.mode === "active" ? m : null;
  spark.classList.toggle("shotPresetChart", technical);
  if (technical) renderHeroTechnicalChart(spark, d, model, rule);
  else {
    // Back on the colourful card the spark has no slider semantics.
    if (spark.dataset.bound) {
      spark.dataset.bound = "";
      spark._draw = null;
      spark.setAttribute("role", "img");
      spark.removeAttribute("tabindex");
    }
    renderHeroChart(spark, model, rule, goal, label, d);
  }
  if (shotFsActive) renderLiveShot(d, model, noScale ? null : m, tint);
}
// Hero numbers swap with a quick fade; a value arriving mid-fade replaces the pending one.
// Numbers keep their full text; a unit is set smaller. Unchanged values (the
// per-frame clock) leave the DOM alone.
function heroNum(id, v, unit) {
  const e = $("shotHero" + id),
    text = v ? (unit ? withUnit(v, unit) : v) : "";
  e.hidden = !v;
  if (e.textContent === text) return text;
  const pill = id === "Elapsed" && $("heroDeckDots")?.firstChild;
  if (pill) pill.textContent = text;
  e.replaceChildren(v || "");
  if (v && unit)
    e.append(Object.assign(document.createElement("small"), { textContent: unitSpace + unit }));
  return text;
}
function heroFadeSwap(e, set, fade) {
  if (e.fade) return void (e.fade.set = set);
  if (!fade || !e.animate || window.matchMedia?.("(prefers-reduced-motion: reduce)")?.matches)
    return set();
  const out = e.animate([{ opacity: 1 }, { opacity: 0 }], { duration: 100, fill: "forwards" });
  e.fade = { set };
  out.finished.then(
    () => {
      e.fade.set();
      e.fade = null;
      e.animate([{ opacity: 0 }, { opacity: 1 }], { duration: 100 });
      out.cancel();
    },
    () => (e.fade = null),
  );
}
// Hero colour. In forecast mode the firmware's shot predictor owns the live
// colour class and blend percent (tintClass/tintPct on the card); window and
// brand modes keep their local rules.
const HERO_TINT_KEY = "obbwHeroTint",
  HERO_TINT_MODES = ["forecast", "window", "brand"];
let heroWindowRed = { el: 0, since: -1, on: false };
function heroTintMode() {
  try {
    const v = localStorage.getItem(HERO_TINT_KEY);
    return HERO_TINT_MODES.includes(v) ? v : "forecast";
  } catch {
    return "forecast";
  }
}
function setHeroTintMode(v) {
  try {
    localStorage.setItem(HERO_TINT_KEY, HERO_TINT_MODES.includes(v) ? v : "forecast");
  } catch {
    // Storage blocked or full: the tint applies to this page only.
  }
  scheduleShotPaint();
}
// Hero card style: the machine default comes from the config snapshot; a browser
// or PWA install may override it for itself (Settings > This device). Colorful is
// the fallback for a missing value, Technical for a future one.
const HERO_CARD_KEY = "obbwHeroCard";
// The machine default last seen in a config snapshot, kept for paints that
// run while the Home stream is invalidated (a resumed PWA before its stream
// reconnects): they must keep the machine's card, not flash Technical.
const HERO_CARD_DEFAULT_KEY = "obbwHeroCardDefault";
let heroCardDefault = null;
try {
  const v = localStorage.getItem(HERO_CARD_DEFAULT_KEY);
  if (v === "technical" || v === "colorful") heroCardDefault = v;
} catch {
  // Storage blocked or full: keep the built-in default.
}
function heroCardOverride() {
  try {
    const v = localStorage.getItem(HERO_CARD_KEY);
    return v === "technical" || v === "colorful" ? v : null;
  } catch {
    return null;
  }
}
function heroCardMode() {
  const v = heroCardOverride() || homeStatusCache()?.config?.heroCardMode || heroCardDefault;
  if (v === "technical" || v === "colorful") return v;
  return v == null ? "colorful" : "technical";
}
function setHeroCardOverride(v) {
  try {
    if (v === "technical" || v === "colorful") localStorage.setItem(HERO_CARD_KEY, v);
    else localStorage.removeItem(HERO_CARD_KEY);
  } catch {
    // Storage blocked or full: the choice applies to this page only.
  }
  scheduleShotPaint();
}
function heroTint(d, m, kind, el, noScale, mode) {
  const v = ["fast", "on_recipe", "slow"].find((x) => x === kind || x === d.verdict);
  if (mode === "brand") return "brand";
  if (!d.live) return v || "neutral";
  if (mode === "forecast")
    return ["neutral", "fast", "on_recipe", "slow"].includes(d.tintClass) ? d.tintClass : "neutral";
  if (noScale || !m || m.mode !== "active" || (d.shotType || "").toLowerCase() !== "auto")
    return "neutral";
  if (el < heroWindowRed.el) heroWindowRed = { el: 0, since: -1, on: false };
  heroWindowRed.el = el;
  // Window mode keeps its local fast alert: the forecast held before the
  // window for 1.5 s turns the card red.
  const early =
    d.extractionExtended || (d.expectedEndMs > 0 && d.expectedEndMs < (m.t1 - 0.5) * 1000);
  if (!early) heroWindowRed.since = -1;
  else if (heroWindowRed.since < 0) heroWindowRed.since = el;
  heroWindowRed.on ||= !!d.extractionExtended || (early && el - heroWindowRed.since >= 1500);
  if (heroWindowRed.on) return "fast";
  const at = el / 1000;
  return at > m.t2 ? "slow" : mode === "window" && at >= m.t1 ? "on_recipe" : "neutral";
}
// Live state copy: names the predicted class; on slow adds the barista
// advisory (projected weight at the window end, or tracking-to for stalls).
function heroStateText(d, tint, m, el, mode) {
  const note = { recovered: __WEBUI_TEXT__("runtime.flow_rose") }[d.tintNote] || "";
  const suffix = note ? " · " + note : "";
  if (tint !== "slow") {
    if (tint === "on_recipe" && mode === "forecast" && d.tintPct >= 50 && d.fcEndMs > 0)
      return "~" + withUnit(ms(d.fcEndMs, 0), UNIT.s) + suffix;
    return null; // caller falls back to the stock labels
  }
  const q = d.averageFlowGps,
    at = el / 1000;
  if (mode === "forecast" && q > 0 && m && typeof d.weight === "number") {
    const stalled = d.tintNote === "stalled",
      until = stalled ? m.wall : m.t2,
      x = Math.round(d.weight + q * Math.max(0, until - at));
    return stalled
      ? sub(__WEBUI_TEXT__("runtime.stalled_tracking"), [x]) + suffix
      : sub(__WEBUI_TEXT__("runtime.slow_about_xg"), [x, m.t2]) + suffix;
  }
  return null;
}
// The landing dot's end-of-shot morph: the marker animates out of the white
// landing dot's exact state — position as a translate (animated everywhere),
// size and colours as explicit from/to keyframes — so the dot itself becomes
// the card's end marker. Reduced motion lands it instantly.
const fcMorph = (el, from, to) =>
  el &&
  !window.matchMedia?.("(prefers-reduced-motion: reduce)")?.matches &&
  el.animate([from, to], { duration: 460, easing: "cubic-bezier(.4,0,.2,1)" });
// The chart variant: an SVG marker (stop dot or scrub handle, resting radius
// r) morphs from the recorded landing position fc towards (x, y).
const fcMorphDot = (el, fc, x, y, r) =>
  fcMorph(
    el,
    {
      transform: `translate(${(fc.x - x).toFixed(1)}px, ${(fc.y - y).toFixed(1)}px)`,
      r: "6px",
      fill: "var(--sf)",
      stroke: "var(--mu)",
      strokeWidth: "1.8px",
    },
    {
      transform: "translate(0,0)",
      r: r + "px",
      fill: "var(--gLast)",
      stroke: "var(--sf)",
      strokeWidth: "1.5px",
    },
  );
// The Technical hero chart: the shot cards' preset-weight graph in the hero's
// tight 132 px frame. An ended shot keeps its verdict zone lit and a cursor
// that rides its curve; a live shot glows the SAP-predicted zone at the
// firmware's blend percent and marks the forecast's landing on the cut line
// with the white dot, which becomes the parked handle when the shot ends.
// Without a corridor (no scale, no preset snapshot) the hero keeps its
// numbers only.
const HERO_ZONE_BANDS = {
  fast: ["rvFastFull", "rvFastPart"],
  on_recipe: ["rvWindow"],
  slow: ["rvSlowFull", "rvSlowPart"],
};
function renderHeroTechnicalChart(host, d, model, m) {
  const segs = model ? model.segs.filter((s) => s.pts.length > 1) : [];
  if (!host) return;
  // The shared observer redraws a resized host with this same frame, so the
  // redraw stays callable even when this pass paints nothing (no data yet, or
  // a hidden view's zero width): a null here would throw in the observer and
  // leave every other host queued with it undrawn.
  host._draw = () => renderHeroTechnicalChart(host, d, model, m);
  if (!m || !segs.length) return void host.replaceChildren();
  const last = segs.map((s) => s.pts.map((q) => [q.t, q.cg / 100])),
    // The forecast lands on the cut line at the SAP's arrival: the landing
    // dot's position, the same construction as the full-screen live view.
    end = d.live ? last.at(-1)?.at(-1) : null,
    at = d.live && d.fcEndMs ? d.fcEndMs / 1e3 : 0,
    fc = at && end ? [at, cutLine(at, m)] : null,
    // The shot cards' small stop dot: with a drip tail past the real stop, it
    // marks where the machine actually cut the shot (the curve's junction).
    stop = !d.live ? model.dripSegs[0]?.pts[0] : null,
    view = presetGraph(host, m, {
      compact: true,
      hatch: true,
      tens: true,
      tight: true,
      h: 132,
      last,
      drip: model.dripSegs
        .filter((s) => s.pts.length > 1)
        .map((s) => s.pts.map((q) => [q.t, q.cg / 100])),
      held: model.held.map((p) => [p.t, p.cg / 100]),
      maxG: model.rawMaxW,
      maxT: Math.max(m.wall, model.timeMax),
      now: end,
      fc,
      stop: stop && [stop.t, stop.cg / 100],
    });
  if (!view) return;
  host._view = view;
  if (d.live && fc) host._fc = { key: d.shotId ?? d.elapsedMs, x: view.X(fc[0]), y: view.Y(fc[1]) };
  // Zones: an ended shot lights the corridor it ended in (shot-card parity);
  // live, the SAP glows its predicted zone at the streamed blend percent.
  host.dataset.zone = d.live
    ? "live"
    : (d.shotType || "").toLowerCase() === "timer_only"
      ? "none"
      : d.verdict === "fast" || d.verdict === "slow"
        ? d.verdict
        : "on_recipe";
  const curve = model.pts.slice().sort((a, b) => a.t - b.t);
  if (d.live) {
    const pct = Math.max(0, Math.min(100, +d.tintPct || 0)) / 100;
    for (const [cls, bands] of Object.entries(HERO_ZONE_BANDS)) {
      const v = cls === d.tintClass ? pct : 0;
      for (const b of bands)
        host.querySelectorAll("." + b).forEach((e) => (e.style.fillOpacity = v));
    }
  } else {
    // A new shot parks the cursor at its curve's end, drip tail included;
    // while that tail still grows the cursor keeps riding the end. Once
    // scrubbed it stays put: the ended shot scrubs like a shot card.
    const key = d.shotId ?? d.elapsedMs;
    if (host._shotKey !== key || host._cursorT === host._curve?.at(-1)?.t) {
      host._shotKey = key;
      host._cursorT = curve.at(-1).t;
    }
    if (!host.dataset.bound) {
      host.dataset.bound = "1";
      bindScrub(
        host,
        (x) => host._view?.tAt(x - host.firstChild.getBoundingClientRect().left),
        (t) => {
          const curve = host._curve;
          host._cursorT = Math.round(Math.max(curve[0].t, Math.min(curve.at(-1).t, t)) * 10) / 10;
          placeHeroCursor(host);
        },
        () => host._cursorT,
        null,
        ".shotCursor .rvHandle",
      );
    }
  }
  host._curve = curve;
  if (!d.live) {
    host
      .querySelector("svg")
      .insertAdjacentHTML(
        "beforeend",
        `<g class="shotCursor"><path class="rvGuide"/><circle class="rvHandle" r="5"/>${PILL}</g>`,
      );
    placeHeroCursor(host);
    // The landing dot becomes the cursor's handle: one morph from its last
    // live position and shape into the parked handle.
    const h = host.querySelector(".rvHandle");
    if (host._fc) {
      if (host._fc.key === (d.shotId ?? d.elapsedMs) && h)
        fcMorphDot(h, host._fc, +h.getAttribute("cx"), +h.getAttribute("cy"), 5);
      host._fc = null;
    }
  }
  observePresetHost(host);
}
// The scrub cursor on an ended Technical hero: guide, handle and pill at the
// held time, reading the shot's own weight curve.
function placeHeroCursor(host) {
  const v = host._view,
    g = host.querySelector(".shotCursor"),
    c = host._curve;
  if (!v || !g || !c) return;
  let i = 0;
  const t = host._cursorT;
  while (i < c.length - 2 && c[i + 1].t < t) i++;
  const a = c[i],
    b = c[i + 1] ?? a,
    k = b.t > a.t ? Math.min(1, Math.max(0, (t - a.t) / (b.t - a.t))) : 0,
    w = (a.cg + (b.cg - a.cg) * k) / 100;
  g.children[0].setAttribute("d", `M${v.X(t).toFixed(1)} ${v.T}V${v.B}`);
  g.children[1].setAttribute("cx", v.X(t).toFixed(2));
  g.children[1].setAttribute("cy", v.Y(w).toFixed(2));
  placePill(
    g.children[2],
    sub(__WEBUI_HTML__("runtime.shot_cursor_pill"), [num(t, 1), num(w, 1)]),
    v.X(t),
    v.Y(w),
  );
  host.setAttribute("aria-valuenow", t.toFixed(1));
}
// Curve, cut line and window; overlays use CSSOM (the CSP blocks inline styles).
function renderHeroChart(host, model, m, goal, label, d) {
  if (!host) return;
  host.setAttribute("aria-label", label);
  const segs = model && model.segs.filter((s) => s.pts.length > 1);
  if (!segs || !segs.length) return void host.replaceChildren();
  // After the cut, the drip tail runs dashed to the last weight on the scale.
  const cut = segs.at(-1).pts.at(-1),
    drip = model.dripSegs,
    end = drip.at(-1)?.pts.at(-1) || cut,
    xMax = Math.max(model.timeMax, m ? Math.min(m.wall, m.t2 + m.dSlow + 4) : 0),
    yMax = 1.15 * Math.max(model.maxW, m ? m.ceil : 0, goal > 0 ? goal : 0),
    X = (v) => (100 * Math.min(v, xMax)) / xMax,
    Y = (g) => 100 - (100 * Math.max(0, g)) / yMax,
    path = (pts, y = Y) =>
      pts.map((q, i) => (i ? "L" : "M") + X(q[0]).toFixed(2) + " " + y(q[1]).toFixed(2)).join(""),
    xy = (s) => s.pts.map((q) => [q.t, q.cg / 100]),
    curve = (s) => path(xy(s)),
    flows = [model.flowSegs, model.dripFlowSegs].map((a) =>
      a.filter((s) => s.pts.length > 1).map(xy),
    ),
    // Flow keeps to the lower 32 % on its own scale.
    flowTop = Math.max(2.5, ...flows.flat(2).map((q) => 1.15 * q[1])),
    flowY = (r) => 100 - (32 * r) / flowTop,
    stroke = 'stroke="var(--on)" vector-effect="non-scaling-stroke"',
    put = (cls, text, x, y) => {
      const e = Object.assign(document.createElement("span"), {
        className: cls,
        textContent: text,
      });
      e.style.left = x.toFixed(2) + "%";
      if (y != null) e.style.top = y.toFixed(2) + "%";
      return e;
    };
  let svg =
    '<svg viewBox="0 0 100 100" preserveAspectRatio="none" aria-hidden="true"><defs>' +
    fadeFill("heroFade", "var(--on)", 0.38) +
    fadeFill("heroWin", "var(--on)", 0.3, 0.02) +
    fadeFill("heroFlow", "var(--on)", 0.26, 0.03) +
    // Nothing is drawn below the x axis.
    '</defs><clipPath id="heroPlot"><rect x="-10" y="-50" width="120" height="150"/></clipPath><g clip-path="url(#heroPlot)">' +
    // A soft flow area; its drip tail is fainter.
    flows
      .map((a, drip) =>
        a
          .map(
            (p) =>
              `<path d="${path(p, flowY)}V100H${X(p[0][0]).toFixed(2)}Z" fill=${drip ? '"var(--on)" fill-opacity=".06"' : '"url(#heroFlow)"'}/>`,
          )
          .join(""),
      )
      .join("");
  const over = [],
    hatch = m && put("noCut", "", 0);
  if (m) {
    // The preset chart's corridor paces under the cut line; On recipe filled.
    const t0 = m.firstDrop,
      ts = (a, n) => Array.from({ length: n + 1 }, (_, i) => a + ((xMax - a) * i) / n),
      pace = (ta) => ts(t0, 48).map((v) => [v, referencePace(v, m.goal, ta, t0)]),
      line = ts(0, 96).map((v) => [v, cutLine(v, m)]);
    svg +=
      `<clipPath id="heroUnder"><path d="${path([[0, 0], ...line, [xMax, 0]])}Z"/></clipPath>` +
      `<path d="M${X(m.t1).toFixed(2)} 0V100M${X(m.t2).toFixed(2)} 0V100" ${stroke} stroke-opacity=".35" stroke-dasharray="1.5 3" stroke-linecap="round"/>` +
      `<g clip-path="url(#heroUnder)"><path d="${path([...pace(m.t1), ...pace(m.t2).reverse()])}Z" fill="url(#heroWin)"/>` +
      [m.t1, m.t2]
        .map((ta) => `<path d="${path(pace(ta))}" fill="none" ${stroke} stroke-opacity=".4"/>`)
        .join("") +
      `</g><path d="${path(line)}" fill="none" ${stroke} stroke-opacity=".7" stroke-width="1.5" stroke-dasharray="4 3"/>`;
    // A faint hatch over the no-cut delay.
    hatch.style.width = X(m.prot).toFixed(2) + "%";
    over.push(put("xl", num(m.t1), X(m.t1)), put("xl", withUnit(num(m.t2), UNIT.s), X(m.t2)));
    // The upper and lower holds are named where the cut line holds them.
    if (m.mode === "active" && m.ceil > m.goal)
      over.push(
        put(
          "hold",
          sub(__WEBUI_TEXT__("runtime.graph_up_to"), [+m.ceil.toFixed(1)]),
          X(m.prot),
          Y(m.ceil),
        ),
      );
    if (m.mode === "active" && m.floor < m.goal)
      over.push(
        put(
          "hold down",
          sub(__WEBUI_TEXT__("runtime.graph_down_to"), [+m.floor.toFixed(1)]),
          100,
          Y(m.floor),
        ),
      );
    // The on-recipe stretch of the cut line carries the target, centered
    // over that window and sitting just above the line.
    over.push(
      put(
        "hold mid",
        sub(__WEBUI_TEXT__("runtime.graph_target"), [+m.goal.toFixed(1)]),
        X((m.t1 + m.t2) / 2),
        Y(m.goal),
      ),
    );
  }
  host.innerHTML =
    svg +
    segs
      .map((s) => {
        const p = curve(s);
        return (
          `<path d="${p}V100H${X(s.pts[0].t).toFixed(2)}Z" fill="url(#heroFade)"/>` +
          `<path d="${p}" fill="none" ${stroke} stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round"/>`
        );
      })
      .join("") +
    drip
      .map(
        (s) =>
          `<path d="${curve(s)}" fill="none" ${stroke} stroke-width="2.4" stroke-dasharray="3 3"/>`,
      )
      .join("") +
    (drip.length
      ? `<path d="${path([[cut.t, cut.cg / 100]])}h0" ${stroke} stroke-width="6" stroke-linecap="round"/>`
      : "") +
    `</g><line x1="0" y1="99.6" x2="100" y2="99.6" ${stroke} stroke-opacity=".3"/></svg>`;
  // The live marker: the white landing dot on the cut line while a forecast
  // exists (replacing the tip dot — the curve's tip already marks now); the
  // accent end dot otherwise, morphed out of the landing dot at the shot's end.
  const at = m && d?.live && d.fcEndMs ? d.fcEndMs / 1e3 : 0,
    key = d?.shotId ?? d?.elapsedMs;
  host.append(
    ...over,
    at ? put("fcDot", "", X(at), Y(cutLine(at, m))) : put("end", "", X(end.t), Y(end.cg / 100)),
  );
  if (at)
    host._fc = {
      key,
      left: X(at).toFixed(2) + "%",
      top: Y(cutLine(at, m)).toFixed(2) + "%",
    };
  else if (host._fc && !d?.live) {
    const e = host.lastChild;
    if (host._fc.key === key)
      fcMorph(
        e,
        {
          left: host._fc.left,
          top: host._fc.top,
          width: "1rem",
          height: "1rem",
          margin: "-0.5rem 0 0 -0.5rem",
          background: "var(--sf)",
          boxShadow: "0 0 0 1.5px var(--mu)",
        },
        {
          left: X(end.t).toFixed(2) + "%",
          top: Y(end.cg / 100).toFixed(2) + "%",
          width: "0.65rem",
          height: "0.65rem",
          margin: "-0.325rem 0 0 -0.325rem",
          background: "var(--on)",
          boxShadow: "0 0 0 3px color-mix(in srgb, var(--on) 30%, transparent)",
        },
      );
    host._fc = null;
  }
  if (hatch) host.prepend(hatch);
}
// Live view: the shot card's numbers, state and colour over the preset graph,
// with the shot, its flow and the forecast's landing dot drawn in; an ended
// shot keeps a stop dot at its real end, morphed out of the landing dot.
// Without a shot it shows the active preset, ready for the next one.
function renderLiveShot(d, model, m = liveRuleModel, tint = "neutral") {
  const host = $("liveShotGraph"),
    name = presetLabel(
      (d && d.presetName !== "—" && d.presetName) ||
        presetState.items.find((p) => p.id === presetState.activeId)?.name,
    );
  $("liveShot").dataset.tint = tint;
  $("liveShot").classList.toggle("live", !!d?.live);
  liveShotNums(!!d);
  liveShotDash(d, model, m);
  $("liveShotState").textContent = d
    ? $("shotHeroState").textContent
    : __WEBUI_TEXT__("runtime.ready_2");
  $("liveShotPreset").textContent = name;
  const lane = $("liveShotLane");
  host._w = host.clientWidth;
  host._h = host.clientHeight;
  lane.replaceChildren();
  if (!m || m.mode === "empty") return void host.replaceChildren();
  // Labels and strokes grow with the screen: the graph is laid out up to
  // 2.4 times smaller than its box and scaled up to fill it.
  const k = Math.max(1, Math.min(host.clientWidth / 560, host.clientHeight / 300, 2.4)),
    pts = (segs) =>
      segs.filter((s) => s.pts.length > 1).map((s) => s.pts.map((q) => [q.t, q.cg / 100])),
    last = model ? pts(model.segs) : [],
    // The curve's last point: the live tip while brewing, the real end after.
    end = last.at(-1)?.at(-1) || null,
    // The same computed flow Shots draws for the shot, unsmoothed.
    flow = model ? pts(model.flowSegs.concat(model.dripFlowSegs)) : [],
    // The forecast lands on the cut line at the SAP's acceleration-aware
    // arrival (the UI ships inside the firmware, so fcEndMs is always native).
    at = d?.live && m.mode === "active" && d.fcEndMs ? d.fcEndMs / 1000 : 0,
    fc = at && end ? [at, cutLine(at, m)] : null,
    // Tablets give the flow its own lane under the graph; phones overlay it
    // on the graph's lower third.
    w = host.clientWidth / k,
    h = lane.clientHeight / k,
    view = presetGraph(host, m, {
      w,
      h: host.clientHeight / k,
      live: true,
      last,
      drip: model ? pts(model.dripSegs) : [],
      maxG: model ? model.maxW : 0,
      maxT: model ? model.timeMax : 0,
      flow: h ? [] : flow,
      now: d?.live ? end : null,
      fc,
      stop: d && !d.live ? end : null,
    });
  if (view && d?.live && fc)
    host._fc = { key: d.shotId ?? d.elapsedMs, x: view.X(fc[0]), y: view.Y(fc[1]) };
  else if (view && host._fc) {
    // The landing dot settles onto the shot's real end as the stop dot.
    const s = host.querySelector(".shotStop");
    if (host._fc.key === (d?.shotId ?? d?.elapsedMs) && s && end)
      fcMorphDot(s, host._fc, view.X(end[0]), view.Y(end[1]), 3);
    host._fc = null;
  }
  if (view && h)
    lane.innerHTML =
      `<svg viewBox="0 0 ${w} ${h}" aria-hidden="true"><path class="rvWin" d="M${view.X(m.t1).toFixed(1)} 0V${h}M${view.X(m.t2).toFixed(1)} 0V${h}"/>` +
      flowLayer(flow, view.X, view.L, view.R, 14, h - 2) +
      "</svg>";
}
// The live view repeats the shot card's numbers, units included.
const heroCopy = (on, from) => {
  const src = $("shotHero" + from);
  return on && !src.hidden && src.textContent ? src.innerHTML : "—";
};
function liveShotNums(on) {
  $("liveShotWeight").innerHTML = heroCopy(on, "Weight");
  $("liveShotTime").innerHTML = heroCopy(on, "Elapsed");
}
// The rest of the dashboard comes from what Home already holds: progress and
// ratio from the preset's dose, the forecast landing on the window bar, the
// chart's flows, and the previous shots of the hero deck. A finished shot
// lists its facts in place of the tiles.
function liveShotDash(d, model, m) {
  const figure = (v, u) => (Number.isFinite(v) ? smallUnit(fixed(v), u) : "—"),
    strong = (v, signed) => `<strong>${(signed && v >= 0 ? "+" : "") + fixed(v)}</strong>`,
    tile = (label, v, s = "") =>
      `<p class="lsCard"><small>${escHtml(label)}</small><b>${v}</b><span>${s}</span></p>`,
    p = presetState.items.find((x) => x.id === presetState.activeId),
    goal = (d && d.goal) || m?.goal,
    w = typeof d?.weight === "number" ? d.weight : null,
    ratio = w !== null && p?.doseG > 0 ? "1:" + fixed(w / p.doseG, 2) : "",
    prev = heroDeck.older?.[0],
    done = !!d && !d.live,
    end = d?.live ? d.fcEndMs / 1e3 : d && d.elapsedMs / 1e3,
    peak = model?.maxFlow,
    cutCg = model?.segs.at(-1)?.pts.at(-1)?.cg,
    drop = d?.firstDropMs != null ? d.firstDropMs / 1e3 : NaN,
    dot = $("liveShotLanding"),
    tiles = $("liveShotTiles");
  $("liveShotRecipe").textContent = p ? presetSummary(p) : "";
  $("liveShotWeightLabel").textContent = done
    ? __WEBUI_TEXT__("runtime.yield")
    : __WEBUI_TEXT__("home.weight");
  $("liveShotProgress").style.width = Math.min(100, (100 * w) / goal || 0) + "%";
  $("liveShotToGo").innerHTML = !goal
    ? ""
    : d?.live && w !== null
      ? sub(__WEBUI_HTML__("shell.live_to_go"), [strong(Math.max(0, goal - w))])
      : sub(__WEBUI_HTML__("runtime.graph_target"), [num(goal, 1)]) +
        (done && w !== null ? " " + strong(w - goal, true) : "");
  $("liveShotRatioNow").textContent = ratio;
  $("liveShotEnds").innerHTML =
    d?.live && end
      ? sub(__WEBUI_HTML__("shell.live_ends"), [`<strong>${Math.round(end)}</strong>`])
      : !prev
        ? ""
        : done
          ? sub(__WEBUI_HTML__("shell.live_vs_last"), [strong(end - prev.durationS, true)])
          : sub(__WEBUI_HTML__("shell.live_last"), [strong(prev.durationS)]);
  // The bar spans 6 s on each side of the window: 12% / 76% / 12%.
  dot.hidden = !end || !m?.t1;
  if (!dot.hidden)
    dot.style.left =
      Math.max(
        2,
        Math.min(
          98,
          end < m.t1
            ? 12 - (m.t1 - end) * 2
            : end > m.t2
              ? 88 + (end - m.t2) * 2
              : 12 + (76 * (end - m.t1)) / (m.t2 - m.t1),
        ),
      ) + "%";
  $("liveShotWindow").innerHTML = m?.t1
    ? [
        withUnit(num(m.t1), UNIT.s),
        __WEBUI_TEXT__("shell.live_window"),
        withUnit(num(m.t2), UNIT.s),
      ]
        .map((text) => `<span>${escHtml(text)}</span>`)
        .join("")
    : "";
  tiles.classList.toggle("done", done);
  tiles.innerHTML = done
    ? tile(__WEBUI_TEXT__("runtime.avg_flow"), figure(d.averageFlowGps, UNIT.gPerS)) +
      tile(__WEBUI_TEXT__("runtime.max_flow"), figure(peak, UNIT.gPerS)) +
      tile(__WEBUI_TEXT__("runtime.ratio"), ratio || "—") +
      tile(__WEBUI_TEXT__("runtime.drip"), figure(w === null ? NaN : w - cutCg / 100, UNIT.g)) +
      tile(__WEBUI_TEXT__("admin.first_drop"), figure(drop, UNIT.s)) +
      tile(
        __WEBUI_TEXT__("shell.live_last_shots"),
        heroDeck.older?.map((r) => Math.round(r.durationS)).join(" · ") || "—",
      )
    : tile(__WEBUI_TEXT__("shell.flow"), heroCopy(!!d, "Flow")) +
      tile(
        __WEBUI_TEXT__("runtime.max_flow"),
        figure(peak, UNIT.gPerS),
        peak
          ? sub(__WEBUI_HTML__("shell.live_at"), [
              strong(d.wAtMs[model.flowCurve.indexOf(peak)] / 1e3 - 0.5),
            ])
          : "",
      ) +
      tile(
        __WEBUI_TEXT__("runtime.ratio"),
        Number.isFinite(drop) && ratio ? ratio : "—",
        p?.doseG > 0 && goal
          ? sub(__WEBUI_HTML__("shell.live_target_ratio"), [fixed(goal / p.doseG)])
          : "",
      ) +
      tile(
        __WEBUI_TEXT__("admin.first_drop"),
        figure(drop, UNIT.s),
        prev?.firstDropS ? sub(__WEBUI_HTML__("shell.live_last"), [strong(prev.firstDropS)]) : "",
      );
}
// Grind hint card: the firmware decides (state, direction, tier, size,
// level, band); this only words it and places it on the window bar.
function grindHintView(p) {
  const h = p && p.grindHintsEnabled && p.grindHint;
  if (!h) return null;
  const t1 = +p.fastBeforeS,
    t2 = +p.slowAfterS,
    c = (t1 + t2) / 2,
    level = c + +h.offsetS,
    n = (v) => +(+v).toFixed(1),
    at = (s) => Math.min(99, Math.max(1, 12 + (76 * (s - t1)) / (t2 - t1 || 1))),
    fine = h.direction === "finer",
    v = {
      // Ignore holds for this advice: preset, grind setting, direction, tier.
      key: [p.id, h.segmentStartId, h.direction || h.state, h.tier || ""].join(":"),
      cls: { checking: "isCheck", vary: "isSpread" }[h.state] || (fine ? "isFast" : "isSlow"),
      level: at(level),
      band: [at(c - h.bandS), 100 - at(c + h.bandS)],
      axis: [withUnit(num(n(t1)), UNIT.s), num(n(c)), withUnit(num(n(t2)), UNIT.s)],
      shots: plural(__WEBUI_TEXT__("runtime.grind_shots"), h.shots),
      relearn: h.state !== "checking",
    };
  if (h.state === "vary")
    return Object.assign(v, {
      tag: __WEBUI_TEXT__("runtime.grind_tag_vary"),
      conf: "",
      dir: __WEBUI_TEXT__("runtime.grind_vary"),
      mag: "",
      text: sub(__WEBUI_TEXT__("runtime.grind_vary_sub"), [n(t1), n(t2)]),
    });
  if (h.state === "checking")
    return Object.assign(v, {
      tag: __WEBUI_TEXT__("runtime.grind_tag_checking"),
      conf: __WEBUI_TEXT__("runtime.grind_next_shot"),
      shots: "",
      dir: __WEBUI_TEXT__("runtime.grind_checking"),
      mag: sub(__WEBUI_TEXT__("runtime.grind_now"), [n(level)]),
      text: __WEBUI_TEXT__("runtime.grind_checking_sub"),
    });
  const secs = [Math.max(1, Math.round(Math.abs(h.offsetS)))];
  return Object.assign(v, {
    tag:
      h.state === "dial_in"
        ? __WEBUI_TEXT__("runtime.grind_tag_dial_in")
        : __WEBUI_TEXT__("runtime.grind_tag_hint"),
    conf: {
      tentative: __WEBUI_TEXT__("runtime.grind_tier_tentative"),
      likely: __WEBUI_TEXT__("runtime.grind_tier_likely"),
      confident: __WEBUI_TEXT__("runtime.grind_tier_confident"),
    }[h.tier],
    dir: (fine
      ? {
          small: __WEBUI_TEXT__("runtime.grind_finer_small"),
          medium: __WEBUI_TEXT__("runtime.grind_finer_medium"),
          large: __WEBUI_TEXT__("runtime.grind_finer_large"),
        }
      : {
          small: __WEBUI_TEXT__("runtime.grind_coarser_small"),
          medium: __WEBUI_TEXT__("runtime.grind_coarser_medium"),
          large: __WEBUI_TEXT__("runtime.grind_coarser_large"),
        })[h.bin],
    mag: fine
      ? sub(
          h.atLeast
            ? __WEBUI_TEXT__("runtime.grind_fast_at_least")
            : __WEBUI_TEXT__("runtime.grind_fast"),
          secs,
        )
      : sub(
          h.atLeast
            ? __WEBUI_TEXT__("runtime.grind_slow_at_least")
            : __WEBUI_TEXT__("runtime.grind_slow"),
          secs,
        ),
    text:
      h.shots === 1
        ? sub(__WEBUI_TEXT__("runtime.grind_text_one"), [n(p.goalWeightG), n(level), n(t1), n(t2)])
        : plural(__WEBUI_TEXT__("runtime.grind_text"), h.shots, n(level), n(t1), n(t2), n(c)),
  });
}
function renderHomeCards() {
  const v = grindHintView(presetState.items.find((x) => x.id === presetState.activeId)),
    card = $("grindHintCard"),
    // D9: while a Mahlkönig grinder corrects the grind from the active
    // preset's shots, one line stands in for the advice; a spread stays.
    paused = !!v && v.cls !== "isSpread" && homeStatusCache()?.gbs?.adjusts === true,
    // Grind advice turned off here hides the paused line too.
    off = !!cardDismissed("obbwCard:never:grind");
  reveal($("grindHintGbs"), paused && !off);
  if (card) {
    reveal(
      card,
      !!v && !paused && !off && !cardDismissed("obbwCard:grind").split(" ").includes(v.key),
    );
    if (v) {
      card.dataset.key = v.key;
      card.className = "homeCard ghCard " + v.cls;
      $("ghTag").textContent = v.tag;
      const b = document.createElement("b");
      b.textContent = v.shots;
      $("ghConf").replaceChildren(v.conf && v.shots ? v.conf + " · " : v.conf, b);
      $("ghDir").textContent = v.dir;
      $("ghMag").textContent = v.mag && "· " + v.mag;
      $("ghText").textContent = v.text;
      $("ghBand").style.left = v.band[0] + "%";
      $("ghBand").style.right = v.band[1] + "%";
      $("ghLevel").style.left = v.level + "%";
      $("ghAxis").replaceChildren(
        ...v.axis.map((t) => Object.assign(document.createElement("span"), { textContent: t })),
      );
      // Checking is advice in wait, not advice: Ignore stays, Relearn waits.
      $("grindHintNewBeans").hidden = !v.relearn;
    }
  }
}
// Relearn (a new bag, dose, basket or grinder): starts the preset's statistics over.
async function startNewCoffee(id = presetState.activeId) {
  const p = presetState.items.find((x) => x.id === id),
    text =
      p &&
      plural(
        __WEBUI_TEXT__("settings.new_coffee_confirm"),
        p.shotStats?.total || 0,
        presetLabel(p.name),
      );
  if (p && (await askConfirm(text, __WEBUI_TEXT__("settings.new_coffee"))))
    command("/api/v1/presets", { action: "new_coffee", id });
}
// [Cancel][<alt>][<ok>] confirmation in the shell dialog; resolves true on
// <ok>, "alt" on the optional, lighter <alt> answer, false otherwise.
function askConfirm(text, ok, danger = false, alt = "") {
  const d = sheetDialog($("confirmDialog")),
    b = $("confirmOk");
  $("confirmText").textContent = text;
  b.firstChild.textContent = ok;
  $("confirmAlt").hidden = !alt;
  $("confirmAlt").firstElementChild.textContent = alt;
  b.classList.toggle("btnInvert", !danger);
  b.classList.toggle("btnDanger", danger);
  d.returnValue = "";
  openModal(d);
  return new Promise((done) =>
    d.addEventListener(
      "close",
      () => done(d.returnValue === "ok" || (d.returnValue === "alt" && "alt")),
      { once: true },
    ),
  );
}
// "Last 10 shots: 28–33 s, median 30.4 s": arrival times since the preset's
// statistics last started over. Empty until the first shot.
function shotStatsLine(p) {
  const st = p && p.shotStats,
    n = (v) => +(+v).toFixed(1);
  return st && st.n >= 3
    ? plural(__WEBUI_TEXT__("runtime.shot_stats_line"), st.n, n(st.minS), n(st.maxS), n(st.medianS))
    : "";
}
function clearShotHero() {
  const hero = $("shotHero");
  if (hero) hero.hidden = true;
}
let fwShellRefreshed = false;
function checkFirmwareReload(version) {
  // Reload only when nothing unsaved would be lost; the next status retries.
  if (!version || SHELL_FW_VERSION === "dev" || hasUnsavedEdits()) return;
  if (version === SHELL_FW_VERSION) {
    try {
      sessionStorage.removeItem("obbwFwReload");
    } catch {
      // Storage blocked or full: there is no reload flag to clear.
    }
    // The ?fw= landing cached the new shell under its own key; refresh the
    // plain paths' cached copies too, so the next open loads it directly.
    if (!fwShellRefreshed && /[?&]fw=/.test(location.search)) {
      fwShellRefreshed = true;
      for (const p of new Set(["/", location.pathname]))
        fetch(p, { cache: "reload" })
          .then((r) => r.arrayBuffer())
          .catch(() => {});
    }
    return;
  }
  let reloaded = true;
  try {
    reloaded = !!sessionStorage.getItem("obbwFwReload");
    if (!reloaded) sessionStorage.setItem("obbwFwReload", "1");
  } catch {
    // Storage blocked or full: reloaded stays true, so no reload loop can start.
  }
  if (!reloaded) {
    fwReloading = true; // A fresh-cached navigation may be reopened without revalidating (WebKit
    // home-screen apps), so reload() can land on the stale copy again; a
    // changed URL is a new cache key and forces a request to the device.
    location.replace(location.pathname + "?fw=" + version);
  }
}
function applyCommonStatus(s) {
  if (s.connections || s.snapshotStale) updateHeaderSignals(s);
  applyDiagnosticNavigation(s);
  if ("development" in s) developmentMode = !!s.development;
  // Record rows offer Delete only while Admin is unlocked for this screen.
  if (typeof s.adminUnlocked === "boolean" && adminUnlockedFor(s) !== adminHereState) {
    adminHereState = adminUnlockedFor(s);
    eachStream("admin");
  }
  if ("compatibilityMode" in s && !!s.compatibilityMode !== compatMode) {
    compatMode = !!s.compatibilityMode;
    applyCompatibilityChrome();
  }
  setMutable(!!s.configMutable || webUiOverrideFor(s));
  if (s.firmwareVersion) {
    firmwareVersion = s.firmwareVersion;
    checkFirmwareReload(s.firmwareVersion);
  }
  if (typeof s.bootId === "number") bootId = s.bootId;
  updateFirmwareFooter();
  renderResultCards(s);
  const c = s.config || {};
  if (
    (c.heroCardMode === "colorful" || c.heroCardMode === "technical") &&
    c.heroCardMode !== heroCardDefault
  ) {
    heroCardDefault = c.heroCardMode;
    try {
      localStorage.setItem(HERO_CARD_DEFAULT_KEY, heroCardDefault);
    } catch {
      // Storage blocked or full: the default applies to this page only.
    }
  }
  syncTimezone(c);
  lastCommandStatus = s.lastCommand || null;
  if (typeof c.revision === "number") configRevision = c.revision;
  updateQuickSettings(s);
  if (typeof s.timeUtcSec === "number") {
    statusUtcAnchorSec = s.timeUtcSec;
    statusUtcAnchorAt = performance.now();
  }
  if (typeof c.appliedTimezoneOffsetMinutes === "number")
    statusTimezoneOffsetMinutes = c.appliedTimezoneOffsetMinutes;
  if (!uiState.dateTimeDirty) {
    if (c.ntpServerPreset != null && $("ntpServerPreset"))
      $("ntpServerPreset").value = c.ntpServerPreset || "pool";
    if (c.ntpServerCustom != null && $("ntpServerCustom"))
      $("ntpServerCustom").value = c.ntpServerCustom || "";
  }
  applyMachineTypeUi(s);
}
function applyMachineTypeUi(s) {
  const t = s.machineType;
  document.documentElement.classList.toggle("momentaryMachine", t !== "paddle");
  document.documentElement.classList.toggle("reedMachine", t === "momentary_reed");
  document.documentElement.classList.toggle(
    "laMarzoccoIntegration",
    s.machineIntegration === "la_marzocco_cloud",
  );
  if ($("dMt")) $("dMt").textContent = t;
}
// Each field follows the device unless it differs from the baseline (an edit).
// A Quick Settings override shows the saved value it hides; Home keeps the live one.
function loadSettingsConfig({ config: c, quickRevert }) {
  if (!c || typeof c.goalWeightG !== "number" || !$("goalWeightG")) return;
  const els = [...settingsSectionEls("config"), ...settingsSectionEls("brew")],
    base = uiState.formBaseline || {},
    edited = configLoaded ? snapshotControls(els) : {},
    active = presetState.items.find((x) => x.id === presetState.activeId) || {},
    focused = document.activeElement,
    // "38" and "38.0" are one value: the form writes canonical text.
    same = (a, b) => a === b || (a !== "" && b !== "" && +a === +b);
  // Never rewrite the field being typed in; catch up when it loses focus.
  if (configLoaded && els.includes(focused) && focused.type !== "checkbox")
    return focused.addEventListener("blur", scheduleSettingsPaint, { once: true });
  // Edited back to the baseline while a save is out, a field is still an edit:
  // the frame that confirms the earlier value must not undo it.
  for (const id of uiState.editedFields)
    if (!uiState[settingsSectionOf(id) + "Dirty"]) uiState.editedFields.delete(id);
  for (const id in edited)
    if (same(edited[id], base[id]) && !uiState.editedFields.has(id)) delete edited[id];
  c = {
    ...c,
    ...quickRevert?.saved,
    doseG: active.doseG,
    grindHintsEnabled: active.grindHintsEnabled,
    ratioLinked: active.ratioLinked,
  };
  bbwFormPresetId = c.bbwPresetId || 0;
  $("goalWeightG").value = c.goalWeightG.toFixed(1);
  [
    "rinseGesture",
    "rinseDuration",
    "operationalWall",
    "retareWindow",
    "postTareBaselineGrace",
    "bbwProtection",
    "retareStabilityMaxGap",
    "retareStabilityMinDuration",
  ].forEach((k) => ($(k + "S").value = String(c[k + "Ms"] / 1000)));
  const paddleReturnReminderLimit = $("paddleReturnReminderMaxDurationMin");
  if (paddleReturnReminderLimit)
    paddleReturnReminderLimit.value = String(c.paddleReturnReminderMaxDurationMs / 60000);
  $("lastShotCooldownMin").value = String((c.lastShotCooldownMs ?? 18e5) / 60000);
  [
    ["minimumCupWeightG", 10],
    ["cupRemovedWeightG", -3],
    ["retareStabilitySamples", 3],
    ["retareStabilityToleranceG", 2],
    ["scaleTimerStopExtraDelayMs", 0],
  ].forEach(([k, d]) => ($(k).value = String(c[k] ?? d)));
  $("dripDelayS").value = String((c.dripDelayMs ?? 3000) / 1000);
  $("dripSettleS").value = String((c.dripSettleMs ?? 3000) / 1000);
  $("dripMaxWaitS").value = String((c.dripMaxWaitMs ?? 20000) / 1000);
  [
    "autoTare",
    "autoTareOutsideBrew",
    "retareAccessoryOutsideBrew",
    "brewByWeight",
    "soundAlertsEnabled",
    "canTareStartTimer",
    "bookooKeepAwakeWhileMachineOn",
    "manageScaleMode",
    "firstDropBeep",
    "scaleConnectedLed",
    "buzzerScaleLostBeep",
    "buzzerAutoToManualGuardEndBeep",
    "buzzerManualNoScaleBeep",
    "buzzerBackflushReadyBeep",
    "buzzerScaleConnectedBeep",
    "buzzerScaleLostStockTone",
    "buzzerScaleConnectedStockTone",
    "autoRetare",
    "fastExtractionGuardEnabled",
    "avoidAccidentalTouchEnabled",
    "touchStopFallbackEnabled",
    "slowExtractionGuardEnabled",
    "grindHintsEnabled",
    "ratioLinked",
    "autoToManualGuardEnabled",
    "cupProtectionEnabled",
    "stopIfCupRemoved",
    "requireCupToStart",
    "rinseByMachine",
    "rinseDoubleFlickStandby",
    "rinseEnabled",
    "noScaleAllowRinseWhileArmed",
  ].forEach((k) => {
    const el = $(k);
    if (el) el.checked = !!c[k];
  });
  $("noScaleBbwMode").value = c.noScaleBbwMode;
  if ($("beanconquerorEndpoint"))
    $("beanconquerorEndpoint").value = c.beanconquerorEndpoint || "off";
  if ($("mahlkonigPushCadenceS"))
    $("mahlkonigPushCadenceS").value = String(c.mahlkonigPushCadenceS || 20);
  if ($("mahlkonigModel")) $("mahlkonigModel").value = c.mahlkonigModel || "none";
  $("buzzerExtendedPulseRate").value = extRate(c.buzzerExtendedPulseRate);
  $("buzzerSlowExtendedPulseRate").value = extRate(c.buzzerSlowExtendedPulseRate);
  $("alertOutputChannel").value = ["scale_only", "buzzer_only", "scale_priority"].includes(
    c.alertOutputChannel,
  )
    ? c.alertOutputChannel
    : "scale_priority";
  $("bookooVolume").value = String(
    [255, 0, 1, 2, 3, 4, 5].includes(+c.bookooVolume) ? +c.bookooVolume : 3,
  );
  if ($("scalePreference")) {
    $("scalePreference").value = c.scaleMacCacheMode;
    updateScalePreferenceOptions();
  }
  if ($("paddleMode"))
    $("paddleMode").value = ["auto", "natural", "original"].includes(c.paddleMode)
      ? c.paddleMode
      : "natural";
  if ($("stopPulseMs")) $("stopPulseMs").value = String(c.stopPulseMs ?? 300);
  if ($("maxSinglePressMs")) $("maxSinglePressMs").value = String(c.maxSinglePressMs ?? 1000);
  if ($("momentaryStartEdge"))
    $("momentaryStartEdge").value = ["press", "release"].includes(c.momentaryStartEdge)
      ? c.momentaryStartEdge
      : "press";
  if ($("reedConfirmTimeoutS"))
    $("reedConfirmTimeoutS").value = String((c.reedConfirmTimeoutMs ?? 1000) / 1000);
  if ($("assumeIdleWhenScaleConnects"))
    $("assumeIdleWhenScaleConnects").checked = c.assumeIdleWhenScaleConnects !== false;
  if ($("shotReactTimeoutS")) $("shotReactTimeoutS").value = String(c.shotReactTimeoutS ?? 12);
  for (const k of ["doseG", "fastBeforeS", "slowAfterS", "fastMarginG", "slowMarginG"])
    $(k).value = (+c[k]).toFixed(1);
  for (const side of ["fast", "slow"]) {
    $(side + "RampS").value = (+(c[side + "RampS"] ?? 5)).toFixed(1);
    $(side + "Curve").value = c[side + "Curve"] || "even";
    // Wire hardness is a percent number; the hidden field holds the 0.5 grid.
    $(side + "CurveHardness").value = String(Math.round((+c[side + "CurveHardness"] || 0) * 2) / 2);
  }
  $("scaleLossFixedS").value = c.scaleLossFixedS > 0 ? String(c.scaleLossFixedS) : "";
  // The baseline is the device; an edit the device now holds is settled.
  uiState.formBaseline = snapshotControls(els);
  for (const id in edited) if (same(edited[id], uiState.formBaseline[id])) delete edited[id];
  restoreSnapshot(edited);
  formRev = c.revision;
  configRevision = c.revision;
  configLoaded = true;
  updateConfigGroups();
}
function updateHomeAdminActions(unlocked, remoteEnabled) {
  const panel = __REMOTE_CONTROL__ && $("actionsPanel");
  if (!panel) return;
  const show = !!unlocked && !!remoteEnabled;
  panel.classList.toggle("hidden", !show);
  document.body.classList.toggle("homeAdminActions", show);
}
// StopperState API codes rendered from the locale catalog: the same codes as
// the firmware's kStopperStateLabels, in the page's own words. The API keeps
// serving its own stateLabel to other clients.
const stopperStateTexts = {
  REQUIRES_OFF: __WEBUI_TEXT__("runtime.state_requires_off"),
  READY: __WEBUI_TEXT__("runtime.state_ready"),
  BREW: __WEBUI_TEXT__("runtime.state_brew"),
  RINSE: __WEBUI_TEXT__("runtime.state_rinse"),
  MANUAL_NO_SCALE: __WEBUI_TEXT__("runtime.state_manual_no_scale"),
  BACKFLUSH_CANDIDATE: __WEBUI_TEXT__("runtime.backflush_checking"),
  BACKFLUSH_RUNNING: __WEBUI_TEXT__("runtime.state_backflush_running"),
  CLEANING: __WEBUI_TEXT__("runtime.state_cleaning"),
  UNKNOWN: __WEBUI_TEXT__("runtime.state_unknown"),
};
function formatBackflushState(s) {
  const b = s.backflush;
  if (!b) return "";
  if (s.state === "BACKFLUSH_CANDIDATE") return __WEBUI_TEXT__("runtime.backflush_checking");
  if (s.state === "BACKFLUSH_RUNNING") return __WEBUI_TEXT__("runtime.backflush_running");
  if (s.state === "REQUIRES_OFF" && b.stopReason !== "none")
    return b.stopReason === "unconfirmed_end"
      ? __WEBUI_TEXT__("runtime.backflush_other")
      : b.stopReason === "mode_ended"
        ? __WEBUI_TEXT__("runtime.backflush_return_off")
        : __WEBUI_TEXT__("runtime.backflush_interrupted");
  if (b.waiting && b.ready) return __WEBUI_TEXT__("runtime.backflush_waiting");
  return (b.waiting || b.unresolved) && !s.cycle?.active
    ? __WEBUI_TEXT__("runtime.backflush_restart")
    : "";
}
// Guided cleaning: one bottom sheet on every page while the firmware runs the
// program. It opens on its own when the program needs the barista; closed,
// a peek button keeps it one tap away. Admin → Maintenance starts it.
const CLEAN_STAGE = {
  dissolve: [
    __WEBUI_TEXT__("runtime.clean_dissolve"),
    __WEBUI_TEXT__("runtime.clean_dissolve_title"),
  ],
  wash: [__WEBUI_TEXT__("runtime.clean_wash"), __WEBUI_TEXT__("runtime.clean_wash_title")],
  flush: [__WEBUI_TEXT__("runtime.clean_flush"), __WEBUI_TEXT__("runtime.clean_flush_title")],
  rinse: [__WEBUI_TEXT__("runtime.clean_rinse"), __WEBUI_TEXT__("runtime.clean_rinse_title")],
};
// What the group holds while water runs ([name, detail]), and the instruction
// and its result when the barista changes it ([instruction, detail]).
const CLEAN_GROUP = {
  blind_cleaner: [
    __WEBUI_HTML__("runtime.clean_group_cleaner"),
    __WEBUI_HTML__("runtime.clean_group_cleaner_sub"),
    __WEBUI_HTML__("runtime.clean_arm_cleaner"),
    __WEBUI_HTML__("runtime.clean_arm_cleaner_lead"),
    __WEBUI_HTML__("runtime.clean_arm_cleaner_item"),
    __WEBUI_HTML__("runtime.clean_locked_in"),
  ],
  none: [
    __WEBUI_HTML__("runtime.clean_group_none"),
    __WEBUI_HTML__("runtime.clean_group_none_sub"),
    __WEBUI_HTML__("runtime.clean_arm_none"),
    __WEBUI_HTML__("runtime.clean_arm_none_lead"),
    __WEBUI_HTML__("runtime.clean_arm_none_item"),
    __WEBUI_HTML__("runtime.clean_portafilter_out"),
  ],
  blind_clean: [
    __WEBUI_HTML__("runtime.clean_group_clean"),
    __WEBUI_HTML__("runtime.clean_group_clean_sub"),
    __WEBUI_HTML__("runtime.clean_arm_clean"),
    __WEBUI_HTML__("runtime.clean_arm_clean_lead"),
    __WEBUI_HTML__("runtime.clean_arm_clean_item"),
    __WEBUI_HTML__("runtime.clean_locked_in"),
  ],
  regular: [
    null,
    null,
    __WEBUI_HTML__("runtime.clean_arm_regular"),
    __WEBUI_HTML__("runtime.clean_arm_regular_lead"),
  ],
};
let cleanBox = null,
  cleanSeen = "",
  cleanWasActive = false,
  // Client pages: intro (from Admin), ask (stop?), ended (done or stopped).
  cleanPage = "",
  // The action waiting for its answer, and why the last one failed.
  cleanBusy = "",
  cleanError = "";
// Countdowns run on the client's clock between frames: leftS is a ceiling of
// whole seconds, so each frame narrows the end to (now + leftS - 1, now + leftS].
let cleanClock = { key: "", end: 0 },
  cleanRaf = 0,
  cleanLock = null;
// Stroke and fill come from CSS classes: markup attributes cannot use var().
function cleanGroupSvg(kind) {
  let g = '<rect class="ln" x="12" y="6" width="40" height="10" rx="3"/>';
  if (kind === "none")
    g +=
      '<g class="dot"><circle cx="26" cy="24" r="2"/><circle cx="32" cy="31" r="2"/><circle cx="38" cy="25" r="2"/><circle cx="29" cy="40" r="2"/><circle cx="36" cy="44" r="2"/></g>';
  else {
    g += '<path class="ln" d="M17 19h30l-3 12H20z"/><path class="hd" d="M46 24l15 7"/>';
    if (kind === "blind_cleaner")
      g +=
        '<g class="dot"><circle cx="25" cy="24" r="1.9"/><circle cx="31" cy="26.5" r="1.9"/><circle cx="37" cy="24" r="1.9"/><circle cx="34" cy="21.6" r="1.4"/></g>';
    if (kind === "regular")
      g +=
        '<path class="ln" d="M32 31v5"/><g class="cf"><circle cx="32" cy="41" r="1.8"/><circle cx="32" cy="47" r="1.5"/></g><path class="cfl" d="M24 23h16"/>';
    if (kind === "blind_clean") g += '<path class="dash" d="M24 25h16"/>';
  }
  return `<svg viewBox="0 0 64 54" aria-hidden="true">${g}</svg>`;
}
const cleanSecs = (s) => sub(__WEBUI_HTML__("runtime.clean_secs"), [s]);
function cleanAgo(utc) {
  if (!utc) return "";
  const days = Math.floor((Date.now() / 1000 - utc) / 86400);
  return days < 1
    ? __WEBUI_HTML__("runtime.clean_today")
    : days < 2
      ? __WEBUI_HTML__("runtime.clean_yesterday")
      : plural(__WEBUI_HTML__("runtime.clean_days_ago"), days);
}
// One frame of the sheet: head and body for the firmware's status, or for a
// client page (intro, stop question, end).
function cleanRender(c, paddleOn) {
  const P = c.program,
    st = c.status,
    stages = P.stages,
    latch = P.control === "latch",
    reed = P.control === "reed",
    S = stages[st.stage] || stages[0],
    leftMs =
      cleanClock.key === [st.view, st.stage, st.cycle].join()
        ? Math.max(0, cleanClock.end - Date.now())
        : c.leftS * 1e3,
    leftS = Math.ceil(leftMs / 1e3),
    stageText = (x) => CLEAN_STAGE[x.name].map(escHtml),
    [name, title] = stageText(S),
    multi = S.cycles > 1,
    cyc = multi ? `${st.cycle + 1}<i> / ${S.cycles}</i>` : "",
    idle = latch ? st.armedOff : !st.water,
    heading = (b) => `${__WEBUI_HTML__("runtime.clean_head")} · <b>${b}</b>`,
    head = heading(sub(__WEBUI_HTML__("runtime.clean_step_of"), [st.stage + 1, stages.length]));
  const steps = (done) =>
    '<ol class="cleanSteps">' +
    stages
      .map(
        (x, i) =>
          `<li class="${done || i < st.stage ? "done" : i === st.stage ? "now" : ""}">${i + 1} · ${stageText(x)[0]}</li>`,
      )
      .join("") +
    "</ol>";
  // A change reads as the instruction and its result; otherwise what is in.
  const group = (kind, change) => {
    const G = CLEAN_GROUP[kind];
    return `<div class="cleanGroup${change ? " change" : ""}">${cleanGroupSvg(kind)}<div>${
      change ? "" : `<small>${__WEBUI_HTML__("runtime.clean_in_group")}</small>`
    }<strong>${G[change ? 2 : 0]}</strong><span>${sub(G[change ? 3 : 1], [P.doseG])}</span></div></div>`;
  };
  const ctrl = (text, wait) => {
    const [on, label] = latch
      ? [
          paddleOn,
          paddleOn ? __WEBUI_HTML__("runtime.clean_on") : __WEBUI_HTML__("runtime.clean_off"),
        ]
      : reed
        ? [
            st.water,
            st.water ? __WEBUI_HTML__("runtime.clean_water") : __WEBUI_HTML__("runtime.clean_idle"),
          ]
        : [false, __WEBUI_HTML__("runtime.clean_button")];
    return `<div class="cleanPaddle${wait ? " wait" : ""}" role="status"><span class="pdl${on ? " on" : ""}">${label}</span><span>${text}</span></div>`;
  };
  const list = (items) =>
    '<ul class="cleanList">' +
    items.map(([ok, t]) => `<li class="${ok ? "ok" : ""}">${t}</li>`).join("") +
    "</ul>";
  const acts = (btns) =>
    '<div class="cleanActs">' +
    btns
      .map(
        ([cls, act, t]) =>
          `<button type="button" class="${cls}" data-act="${act}"${cleanBusy ? " disabled" : ""}>${t}</button>`,
      )
      .join("") +
    "</div>";
  const stop = acts([["stop", "ask", __WEBUI_HTML__("runtime.clean_stop")]]);
  const count = (big, right, bar, rest, total) =>
    `<div class="cleanCount"><b>${big}</b>${right}</div><div class="cleanBar${rest ? " rest" : ""}" data-w="${bar}"${
      total ? ` data-total="${total}" data-s="${leftS}"` : ""
    }><i></i></div>` +
    (multi
      ? '<ol class="cleanDots" aria-hidden="true">' +
        Array.from(
          { length: S.cycles },
          (_, i) => `<li class="${i < st.cycle ? "done" : i === st.cycle ? "now" : ""}"></li>`,
        ).join("") +
        "</ol>"
      : "");
  const cycleText = multi
    ? sub(__WEBUI_HTML__("runtime.clean_cycle_of"), [st.cycle + 1, S.cycles])
    : name.toLocaleLowerCase(localeTag);
  const titled = (t) => `<h2 class="cleanTitle">${t}</h2>`;
  if (cleanPage === "intro") {
    const total = stages.reduce((n, x) => n + x.cycles * (x.pumpMs + x.restMs), 0) / 1000,
      presses = stages.reduce((n, x) => n + x.cycles, 0);
    return [
      __WEBUI_HTML__("runtime.clean_head"),
      titled(__WEBUI_HTML__("runtime.clean_intro_title")) +
        `<p class="cleanLead">${plural(
          latch
            ? __WEBUI_HTML__("runtime.clean_intro_latch")
            : reed
              ? __WEBUI_HTML__("runtime.clean_intro_reed")
              : __WEBUI_HTML__("runtime.clean_intro_guide"),
          Math.ceil(total / 60) + 1,
          presses,
        )}</p>` +
        '<ol class="cleanPlan">' +
        stages
          .map((x, i) => {
            const t =
              x.cycles > 1
                ? sub(__WEBUI_HTML__("runtime.clean_plan_cycles"), [x.cycles, x.pumpMs / 1000])
                : x.group === "none"
                  ? sub(__WEBUI_HTML__("runtime.clean_plan_no_pf"), [x.pumpMs / 1000])
                  : x.restMs
                    ? sub(__WEBUI_HTML__("runtime.clean_plan_soak"), [
                        x.pumpMs / 1000,
                        x.restMs / 1000,
                      ])
                    : cleanSecs(x.pumpMs / 1000);
            return `<li><b>${i + 1}</b>${stageText(x)[0]}<span>${t}</span></li>`;
          })
          .join("") +
        "</ol>" +
        `<p class="cleanNote">${sub(__WEBUI_HTML__("runtime.clean_intro_need"), [P.doseG])}</p>` +
        (c.lastUtc
          ? `<p class="cleanNote">${sub(__WEBUI_HTML__("runtime.clean_last"), [cleanAgo(c.lastUtc)])}</p>`
          : "") +
        acts([
          ["pri", "start", __WEBUI_HTML__("runtime.clean_start")],
          ["", "close", __WEBUI_HTML__("runtime.clean_not_now")],
        ]),
    ];
  }
  if (cleanPage === "ask") {
    const cleaner = S.group === "blind_cleaner";
    const can = cleaner && ["arm", "press", "paused"].includes(st.view);
    return [
      head,
      '<div class="cleanCenter">' +
        titled(__WEBUI_HTML__("runtime.clean_stop_q")) +
        `<p class="cleanLead">${
          cleaner
            ? __WEBUI_HTML__("runtime.clean_stop_cleaner")
            : __WEBUI_HTML__("runtime.clean_stop_rinse")
        }</p></div>` +
        acts([
          [
            "yes",
            "stop",
            cleanBusy === "stop"
              ? __WEBUI_HTML__("runtime.clean_stopping")
              : __WEBUI_HTML__("runtime.clean_stop"),
          ],
          ...(can ? [["", "rinse", __WEBUI_HTML__("runtime.clean_skip_rinse")]] : []),
          ["", "keep", __WEBUI_HTML__("runtime.clean_keep")],
        ]),
    ];
  }
  if (cleanPage === "ended") {
    if (st.end === "done")
      return [
        heading(__WEBUI_HTML__("runtime.clean_head_done")),
        steps(true) +
          '<div class="cleanDone" aria-hidden="true">✓</div><div class="cleanCenter">' +
          titled(__WEBUI_HTML__("runtime.clean_done_title")) +
          "</div>" +
          group("regular", true) +
          list([
            ...(latch ? [[!paddleOn, __WEBUI_HTML__("runtime.clean_paddle_off")]] : []),
            [false, __WEBUI_HTML__("runtime.clean_done_shot")],
          ]) +
          acts([["pri", "close", __WEBUI_HTML__("runtime.clean_finish")]]),
      ];
    return [
      __WEBUI_HTML__("runtime.clean_head"),
      '<div class="cleanCenter">' +
        titled(__WEBUI_HTML__("runtime.clean_stopped_title")) +
        `<p class="cleanLead">${
          st.end === "stop_unconfirmed"
            ? __WEBUI_HTML__("runtime.clean_end_unconfirmed")
            : st.end === "timeout"
              ? __WEBUI_HTML__("runtime.clean_end_timeout")
              : st.end === "safety" || st.end === "unexpected_water"
                ? __WEBUI_HTML__("runtime.clean_end_safety")
                : __WEBUI_HTML__("runtime.clean_end_stopped")
        }</p></div>` +
        (latch && paddleOn ? ctrl(__WEBUI_HTML__("runtime.clean_move_off"), true) : "") +
        (c.rinseNeeded
          ? `<p class="cleanNote warn"><b>${__WEBUI_HTML__("runtime.clean_rinse_first")}</b> ${__WEBUI_HTML__("runtime.clean_rinse_why")}</p>`
          : "") +
        acts([
          ...(c.rinseNeeded ? [["pri", "rinse", __WEBUI_HTML__("runtime.clean_rinse_now")]] : []),
          ["", "close", __WEBUI_HTML__("runtime.clean_close")],
        ]),
    ];
  }
  const press = latch
    ? ""
    : reed
      ? __WEBUI_HTML__("runtime.clean_reed_stops")
      : __WEBUI_HTML__("runtime.clean_guide_press_again");
  switch (st.view) {
    case "arm": {
      const G = CLEAN_GROUP[S.group];
      const text = latch
        ? !st.armedOff
          ? __WEBUI_HTML__("runtime.clean_arm_off_first")
          : !st.confirmed
            ? __WEBUI_HTML__("runtime.clean_arm_leave_off")
            : sub(__WEBUI_HTML__("runtime.clean_arm_go_latch"), [S.pumpMs / 1000])
        : st.water
          ? __WEBUI_HTML__("runtime.clean_arm_water")
          : !st.confirmed
            ? __WEBUI_HTML__("runtime.clean_arm_no_press")
            : reed
              ? sub(__WEBUI_HTML__("runtime.clean_arm_go_reed"), [S.pumpMs / 1000])
              : __WEBUI_HTML__("runtime.clean_arm_go_guide");
      return [
        head,
        steps() +
          group(S.group, true) +
          list([
            ...(P.control === "guide"
              ? []
              : [
                  [
                    idle,
                    latch
                      ? __WEBUI_HTML__("runtime.clean_paddle_off")
                      : __WEBUI_HTML__("runtime.clean_group_idle"),
                  ],
                ]),
            [st.confirmed, G[4]],
          ]) +
          ctrl(text, (st.confirmed && idle) || !idle) +
          acts([
            ...(st.confirmed ? [] : [["pri", "confirm", G[5]]]),
            ["stop", "ask", __WEBUI_HTML__("runtime.clean_stop")],
          ]),
      ];
    }
    case "starting":
    case "pump":
    case "rest":
    case "paused": {
      const paused = st.view === "paused",
        pump = st.view === "pump" || st.view === "starting",
        total = (st.rest ? S.restMs : S.pumpMs) || 1e3,
        timed = !paused && st.view !== "starting",
        label = paused
          ? __WEBUI_HTML__("runtime.clean_paused")
          : st.view === "starting"
            ? __WEBUI_HTML__("runtime.clean_starting")
            : pump
              ? __WEBUI_HTML__("runtime.clean_pump_on")
              : S.name === "dissolve"
                ? __WEBUI_HTML__("runtime.clean_soaking")
                : __WEBUI_HTML__("runtime.clean_pause");
      const text = paused
        ? latch
          ? st.armedOff
            ? sub(__WEBUI_HTML__("runtime.clean_resume_latch"), [cycleText])
            : __WEBUI_HTML__("runtime.clean_resume_latch_off")
          : sub(__WEBUI_HTML__("runtime.clean_resume_press"), [cycleText, cleanSecs(leftS)])
        : latch
          ? __WEBUI_HTML__("runtime.clean_keep_on")
          : !pump
            ? __WEBUI_HTML__("runtime.clean_wait_call")
            : reed
              ? __WEBUI_HTML__("runtime.clean_leave_button")
              : __WEBUI_HTML__("runtime.clean_press_at_zero");
      return [
        head,
        steps() +
          group(S.group) +
          titled(title) +
          count(
            multi ? cyc : cleanSecs(leftS),
            `<span class="cleanPhase${pump && !paused ? " pump" : ""}">${label}${
              multi && !paused ? " · " + cleanSecs(leftS) : ""
            }</span>`,
            timed ? 100 - (leftMs / total) * 100 : 0,
            !pump,
            timed && total,
          ) +
          ctrl(text, paused) +
          stop,
      ];
    }
    case "press":
      return [
        head,
        steps() +
          group(S.group) +
          titled(title) +
          count(
            cyc,
            `<span class="cleanPhase">${__WEBUI_HTML__("runtime.clean_your_turn")}</span>`,
            0,
            true,
          ) +
          ctrl(sub(__WEBUI_HTML__("runtime.clean_press_start"), [cycleText]), true) +
          (press ? `<p class="cleanNote">${sub(press, [S.pumpMs / 1000])}</p>` : "") +
          stop,
      ];
    case "press_stop":
    case "stopping":
      return [
        head,
        steps() +
          group(S.group) +
          titled(title) +
          count(
            multi ? cyc : cleanSecs(0),
            `<span class="cleanPhase pump">${
              reed
                ? __WEBUI_HTML__("runtime.clean_stopping")
                : __WEBUI_HTML__("runtime.clean_press_now")
            }</span>`,
            100,
          ) +
          ctrl(
            reed
              ? __WEBUI_HTML__("runtime.clean_stopping_wait")
              : __WEBUI_HTML__("runtime.clean_press_stop"),
            !reed,
          ) +
          stop,
      ];
    default:
      return [
        head,
        steps() +
          group(S.group) +
          titled(__WEBUI_HTML__("runtime.clean_stuck_title")) +
          `<p class="cleanNote warn"><b>${__WEBUI_HTML__("runtime.clean_press_stop")}</b> ${__WEBUI_HTML__("runtime.clean_stuck_why")}</p>` +
          ctrl(__WEBUI_HTML__("runtime.clean_press_stop"), true),
      ];
  }
}
function cleanSheet() {
  if (cleanBox) return cleanBox;
  const backdrop = document.createElement("div"),
    box = document.createElement("section"),
    peek = document.createElement("button");
  backdrop.className = "sheetBackdrop";
  box.className = "sheet pageSheet cleanSheet";
  box.setAttribute("role", "dialog");
  box.setAttribute("aria-label", __WEBUI_TEXT__("runtime.clean_head"));
  box.tabIndex = -1;
  box.innerHTML =
    '<div class="sheetGrab"><i aria-hidden="true"></i><p class="sheetHead"></p></div><div class="sheetBody"></div>';
  peek.type = "button";
  peek.className = "cleanPeek";
  peek.hidden = true;
  document.body.append(backdrop, box, peek);
  // A hidden page loses its wake lock; showing it again asks anew.
  document.addEventListener("visibilitychange", cleanPaint);
  box.getBoundingClientRect();
  cleanBox = {
    box,
    backdrop,
    peek,
    head: box.querySelector(".sheetHead"),
    // Countdowns redraw the page every second; the error and the buttons stay
    // in place, so a tap in progress still lands.
    page: document.createElement("div"),
    error: document.createElement("p"),
    acts: document.createElement("div"),
    actsHtml: "",
    open: false,
  };
  cleanBox.error.className = "cleanNote warn";
  cleanBox.error.setAttribute("role", "alert");
  box.lastChild.append(cleanBox.page, cleanBox.error, cleanBox.acts);
  const shut = () => cleanOpen(false);
  sheetGrip(box, [box.firstChild], shut);
  backdrop.onclick = shut;
  box.addEventListener("keydown", (e) => e.key === "Escape" && shut());
  peek.onclick = () => cleanOpen(true);
  box.addEventListener("click", (e) => {
    const act = e.target.closest("button")?.dataset.act;
    if (act) cleanAction(act);
  });
  return cleanBox;
}
function cleanOpen(on) {
  const b = cleanSheet();
  b.open = on;
  if (!on) cleanPage = cleanError = "";
  showSheet(b.box, b.backdrop, on);
  if (on) b.box.focus();
  cleanPaint();
}
// The sheet covers the page's own message, so it shows its errors itself.
async function cleanAction(act) {
  if (act === "close") return cleanOpen(false);
  if (cleanBusy) return;
  cleanError = "";
  if (act === "ask" || act === "keep") {
    cleanPage = act === "ask" ? "ask" : "";
    return cleanPaint();
  }
  const fail = {
    start: __WEBUI_TEXT__("runtime.clean_fail_start"),
    rinse: __WEBUI_TEXT__("runtime.clean_fail_start"),
    confirm: __WEBUI_TEXT__("runtime.clean_fail_confirm"),
    stop: __WEBUI_TEXT__("runtime.clean_fail_stop"),
  }[act];
  cleanBusy = act;
  cleanPaint();
  let error = "";
  try {
    await command("/api/v1/control/cleaning", { action: act }, true, "");
    if (cleanPage === "ask") cleanPage = "";
  } catch (e) {
    // A run that ended meanwhile left nothing to stop.
    if (act !== "stop" || homeStatusCache()?.cleaning?.status?.view !== "idle")
      error = formatCommandError(fail, e);
  }
  cleanBusy = "";
  if (cleanBox?.open) cleanError = error;
  else if (error) message(error, "error");
  cleanPaint();
}
// Admin → Maintenance: the intro page, or the rinse when cleaner was left.
function openCleaning(rinse) {
  if (rinse) return cleanAction("rinse");
  // A run in progress shows its step.
  cleanPage = homeStatusCache()?.cleaning?.status?.view === "idle" ? "intro" : "";
  cleanOpen(true);
}
function cleanPaint() {
  const c = homeStatusCache()?.cleaning,
    b = cleanBox,
    active = !!c?.status && c.status.view !== "idle";
  // The screen stays on while the open sheet follows a live run (HTTPS only);
  // a refused request is asked again on the next paint.
  if (active && b?.open && !document.hidden) {
    if (!cleanLock && navigator.wakeLock) {
      const p = navigator.wakeLock.request("screen").catch(() => {
        if (cleanLock === p) cleanLock = null;
      });
      cleanLock = p;
    }
  } else if (cleanLock) {
    cleanLock.then((l) => l?.release());
    cleanLock = null;
  }
  if (!b || !c?.program || !c.status) return;
  const S = c.program.stages[c.status.stage];
  b.peek.hidden = !active || b.open;
  b.peek.textContent = sub(__WEBUI_TEXT__("runtime.clean_peek"), [
    CLEAN_STAGE[S?.name || "dissolve"][0],
  ]);
  if (!b.open) return;
  if (!active && !cleanPage) return cleanOpen(false);
  const [head, body] = cleanRender(c, !!homeStatusCache().physicalActivatorOn);
  b.head.innerHTML = head;
  // The buttons always close the page.
  const cut = body.lastIndexOf('<div class="cleanActs">'),
    acts = cut < 0 ? "" : body.slice(cut);
  b.page.innerHTML = cut < 0 ? body : body.slice(0, cut);
  if (acts !== b.actsHtml) b.acts.innerHTML = b.actsHtml = acts;
  b.error.hidden = !cleanError;
  if (b.error.textContent !== cleanError) b.error.textContent = cleanError;
  // CSP drops style attributes in markup; the CSSOM sets the bar.
  const bar = b.page.querySelector(".cleanBar");
  if (bar) bar.firstChild.style.width = bar.dataset.w + "%";
  cancelAnimationFrame(cleanRaf);
  cleanTick();
}
// A timed bar moves every frame; the sheet redraws when the seconds change.
function cleanTick() {
  const bar = cleanBox?.open && cleanBox.page.querySelector(".cleanBar[data-total]");
  if (!bar) return;
  const left = Math.max(0, cleanClock.end - Date.now());
  if (Math.ceil(left / 1e3) !== +bar.dataset.s) return cleanPaint();
  bar.firstChild.style.width = 100 - (left / bar.dataset.total) * 100 + "%";
  if (left) cleanRaf = requestAnimationFrame(cleanTick);
}
// Every Home frame: the sheet follows the program on whichever page is open.
// A view that waits for the barista brings it up, as does a page opened while
// cleaning runs; the end shows how it finished.
function applyCleaning(s) {
  if (activeView === "admin") viewStatusHandlers.adminCleaning?.(s);
  const c = s.cleaning;
  if (!c?.program || !c.status) return;
  const st = c.status,
    active = st.view !== "idle",
    key = [st.view, st.stage, st.cycle].join();
  if (st.view === "pump" || st.view === "rest") {
    const hi = Date.now() + c.leftS * 1e3;
    cleanClock.end = cleanClock.key === key ? Math.min(Math.max(cleanClock.end, hi - 1e3), hi) : hi;
    cleanClock.key = key;
  } else cleanClock.key = "";
  // An error belongs to its step; the stop question keeps it across cycles.
  if (key !== cleanSeen && (!active || cleanPage !== "ask")) cleanError = "";
  if (active) {
    if (cleanPage === "intro" || cleanPage === "ended") cleanPage = "";
    if (
      key !== cleanSeen &&
      (!cleanWasActive || ["arm", "press", "press_stop", "paused", "stuck"].includes(st.view))
    ) {
      cleanSeen = key;
      cleanWasActive = true;
      return cleanOpen(true);
    }
  } else if (cleanWasActive) {
    cleanWasActive = false;
    cleanSeen = "";
    if (st.end !== "none") {
      cleanPage = "ended";
      return cleanOpen(true);
    }
  }
  cleanSeen = key;
  cleanPaint();
}
function applyHomeStatus(s) {
  const admin = adminUnlockedFor(s),
    canControl = controlsMutable,
    remoteReady = !!s.remoteControlEnabled,
    relayStartReady = s.safety.state !== "LOCKOUT",
    live = !!s.machineRunning,
    shot = $("stopButton"),
    force = $("forcePulseButton"),
    g = shot && shot.querySelector(".g"),
    t = shot && shot.querySelector(".t"),
    switchOnly = s.machineType === "momentary";
  syncAdminSessionUi(admin, remoteReady);
  // Stream frames repeat most values: unchanged text is not rewritten.
  setHomeSub("machineState", formatMachineState(s));
  setHomeSub("state", formatBackflushState(s) || stopperStateTexts[s.state] || "—");
  updateStateTone(s);
  setHomeSub("cupState", formatCupState(s));
  setHomeSub("cupWeight", formatCupWeight(s));
  setHomeSub("cupAccessory", formatCupAccessory(s));
  setHomeSub("idleTareStatus", formatIdleTare(s));
  setHomeSub("scale", formatScaleStatus(s));
  setHomeSub("preferredScale", formatPreferredScale(s));
  updateScaleRenameUi(
    "preferredScaleRenameWrap",
    s.scale?.preferredMac || "",
    scaleDisplayName(s.scale),
  );
  setHomeSub("scaleWeight", formatScaleWeight(s));
  setHomeSub("scaleTimer", formatScaleTimer(s));
  const battery = scaleBatteryText(s.scale?.available ? s.scale.batteryPct : null);
  setHomeSub("scaleBattery", battery || "—");
  if ($("scaleBatteryRow")) $("scaleBatteryRow").hidden = !battery;
  // Painted on the next frame, once this status has set the new cut model.
  scheduleShotPaint();
  const rinseButton = $("rinseButton");
  if (rinseButton)
    rinseButton.disabled = !(
      admin &&
      remoteReady &&
      relayStartReady &&
      canControl &&
      s.config.rinseEnabled === true
    );
  if (shot) {
    // A Stop tap landing just after the shot ends must not start one.
    if (shot.dataset.mode === "stop" && !live) shot.dataset.stoppedAt = Date.now();
    shot.dataset.mode = live ? "stop" : "start";
    shot.title = live
      ? __WEBUI_TEXT__("runtime.stop_shot_2")
      : __WEBUI_TEXT__("runtime.start_shot_2");
    shot.setAttribute("aria-label", shot.title);
    shot.classList.toggle("btnDanger", live);
    if (g) g.textContent = live ? "■" : "▶";
    if (t) t.textContent = shot.title;
    shot.disabled = !admin || (!live && !(remoteReady && relayStartReady && canControl));
    if (force) force.disabled = !(admin && remoteReady && relayStartReady && webUiOwner);
    ["overrideIdleLink", "overrideBrewingLink"].forEach((i) => {
      const a = $(i);
      if (!a) return;
      const off = !canControl && !switchOnly;
      a.classList.toggle("fieldOff", off);
      a.setAttribute("aria-disabled", off ? "true" : "false");
    });
  }
  ingestPresets(s);
  updateRuleChartFromStatus(s);
  renderHomeCards();
  renderHomePresetAccordion();
}
function laMarzoccoAction(action) {
  return command(
    "/api/v1/machine/la-marzocco",
    { action },
    false,
    "",
    __WEBUI_TEXT__("runtime.la_marzocco_action_failed"),
  );
}
function statusPageOk(v, s) {
  const c = s && s.config;
  if (!c || typeof s.configMutable !== "boolean") return !1;
  return v === "home"
    ? !!(
        typeof s.adminUnlocked === "boolean" &&
        typeof c.soundAlertsEnabled === "boolean" &&
        s.safety &&
        s.scale &&
        s.presets &&
        s.cycle &&
        s.noScaleShotGuard &&
        typeof s.machineState === "string" &&
        s.cupPresence
      )
    : v === "admin"
      ? !!(
          typeof s.adminUnlocked === "boolean" &&
          s.network &&
          (adminUnlockedFor(s)
            ? s.bleScan &&
              typeof s.bleScan.scanIntensity === "string" &&
              typeof c.timezoneId === "string" &&
              c.ntpServerPreset != null &&
              s.ota &&
              typeof s.ota.available === "boolean" &&
              s.webhooks &&
              typeof s.webhooks.enabled === "boolean" &&
              s.lastCommand &&
              typeof s.lastCommand.requestId === "number"
            : typeof s.network.configState === "string")
        )
      : !1;
}
async function loadStatus() {
  if (document.hidden || !webUiPollingActive()) return;
  const seq = viewSeq;
  try {
    const v = activeView,
      s =
        v === "home"
          ? await loadHomeStatus()
          : v === "diagnostic"
            ? await loadDiagnosticStatus()
            : v === "settings"
              ? await loadSettingsStatus()
              : await api("/api/v1/status/admin");
    await viewReady;
    if (seq !== viewSeq || !webUiPollingActive()) return false;
    if (!s || (v !== "diagnostic" && v !== "settings" && !statusPageOk(v, s)))
      throw new Error(__WEBUI_TEXT__("runtime.invalid_status"));
    lastStatusAt = Date.now();
    if (v !== "diagnostic") applyCommonStatus(s);
    if (s.snapshotStale) setMutable(false);
    const apply = viewStatusHandlers[v];
    if (apply) apply(s);
    // Presets reach Settings only with a Home frame that changes them, so a
    // view mounted after that frame applies the model it already holds.
    if (v === "settings") ingestPresets(s);
    if (v === "admin" && adminUnlockedFor(s)) {
      await timezoneCatalogPromise;
      await timezonePreviewLoad?.catch(() => {});
    }
    noteReachOk();
    armStatusTimer();
    return true;
  } catch (e) {
    if (seq === viewSeq) noteReachFail(e);
    return false;
  }
}
// A record page names its stream after the view and refreshes through it.
function refreshStatus() {
  if (activeView === "settings") return scheduleSettingsPaint();
  return withPollGate(streamHandlers[activeView]?.refresh || loadStatus);
}

async function command(path, value = {}, soft, okMsg, failMsg, busyId) {
  return withCommandGate(async () => {
    commandBusy = true;
    const sb = busyId ? $(busyId) : null;
    if (sb) sb.classList.add("busy");
    try {
      const noReconnect =
          path.endsWith("/network") && value.action === "save" && value._noReconnectWait,
        firmwareModeSave = path.endsWith("/firmware-mode"),
        cleanOp = path.endsWith("/control/cleaning"),
        // Stored by the device after it answers, like a config save.
        machineOp =
          path.endsWith("/la-marzocco") && ["save", "select", "disconnect"].includes(value.action),
        presetOp = path.endsWith("/presets"),
        quickOp = path.endsWith("/quick-settings"),
        waitForRevision = presetOp || quickOp || path.endsWith("/config") || cleanOp || machineOp,
        previousRevision = configRevision;
      const payload = value;
      delete payload._noReconnectWait;
      const accepted = await api(path, { method: quickOp ? "PUT" : "POST", body: body(payload) });
      clearFieldErrors();
      noteReachOk();
      if (noReconnect) uiState.savedStaWifiSleep = !!$("staWifiSleep").checked;
      if (path.endsWith("/network") && value.action === "save" && !noReconnect) {
        beginNetworkReconnectWait();
        return true;
      }
      if (firmwareModeSave) {
        beginNetworkReconnectWait();
        return true;
      }
      if (waitForRevision) {
        // Home frames refresh lastCommandStatus and configRevision; REST
        // backs off (250 ms to 1 s) only while the stream is stale.
        let applied = false,
          polled = false;
        for (let i = 0, next = 0, gap = 2.5; i < 40 && !applied; i++) {
          if (i) await sleep(100);
          if ((polled = homeStale && i >= next)) {
            await refreshStatus();
            next = i + gap;
            gap = Math.min(10, gap * 2);
          }
          const result = lastCommandStatus;
          if (result?.requestId !== accepted.requestId) continue;
          if (result.state === "FAILED" || result.state === "CANCELED")
            throw new Error(__WEBUI_TEXT__("runtime.device_did_not_apply_the_change"));
          // The device rejects a preset operation until the previous one is saved.
          // A duration or an unchanged Quick Setting keeps the revision.
          applied =
            (result.state === "PERSISTED" || (!presetOp && result.state === "APPLIED")) &&
            (quickOp || cleanOp || machineOp || configRevision !== previousRevision);
        }
        if (!applied) throw new Error(__WEBUI_TEXT__("runtime.device_did_not_apply_the_change"));
        // Repaint the REST-backed Admin form once; other views follow streams.
        if (!polled && !quickOp) await refreshStatus();
      } else await refreshStatus();
      if (okMsg !== "")
        message(
          okMsg ||
            (noReconnect
              ? __WEBUI_TEXT__("runtime.network_preferences_saved")
              : commandOkMessage(path, value)),
          "ok",
        );
      return true;
    } catch (e) {
      if (soft) throw e;
      if (failMsg !== "")
        message(formatCommandError(failMsg || commandFailMessage(path, value), e), "error");
      await refreshStatus();
      return false;
    } finally {
      commandBusy = false;
      if (sb) sb.classList.remove("busy");
    }
  });
}
// js/update.js, loaded the first time Home or Admin needs it. A failed import
// stays failed for its URL, so a retry asks for a fresh one.
let updateFails = 0;
async function loadUpdates() {
  if (__LANGUAGE_CHOICE__) await loadViewTexts();
  try {
    updates ??= await import(
      "/js/update.js?v=__FW_ASSET_TAG__" + (updateFails ? "&retry=" + updateFails : "")
    );
  } catch (e) {
    updateFails++;
    throw e;
  }
  return updates;
}
// What app.js and Settings do with the language; an image with one has none.
const languages = __LANGUAGE_CHOICE__
  ? { fetch: fetchLanguage, loadViews: loadViewTexts, note: noteLanguage, save: saveLanguage }
  : null;
if (__LANGUAGE_CHOICE__) {
  applyLanguage();
  if (globalThis.obbwTexts) localizeShell(globalThis.obbwTexts.shell);
  document.documentElement.classList.remove("languageLoading");
}
export {
  SHELL_FW_VERSION,
  openCleaning,
  loadUpdates,
  commandFailMessage,
  offlineView,
  offlineViewNote,
  offlineCopy,
  offlineCopyAllowed,
  noteOfflineCopy,
  enterOfflineView,
  closeOfflinePage,
  recordsActive,
  deliverUiFrame,
  pad2,
  roundTo,
  fixed,
  linkedRatio,
  randomHex,
  sleep,
  diagnosticVisible,
  saveFile,
  downloadScaleProfile,
  webUiHeaders,
  resetWebUiInactivity,
  activeView,
  compatibilityModeOn,
  noteWebUiPowerActivity,
  initHeaderSignals,
  updateBrandFit,
  homeStatusCache,
  shotRecorded,
  cupNeedsRetare,
  formatLaMarzoccoCleaning,
  accountProblemLabel,
  laMarzoccoNoCloud,
  laMarzoccoReadiness,
  $,
  webUiOwner,
  webUiPollingActive,
  noteWebUiInteraction,
  exitFullScreenOnPop,
  claimWebUiOwnership,
  startSetupSession,
  setMutable,
  lockControls,
  controlsMutable,
  showPageBoot,
  hideHomeBoot,
  withPollGate,
  body,
  number,
  message,
  reveal,
  scaleBatteryLevel,
  scaleBatteryText,
  formatCommandError,
  showFieldError,
  clearFieldErrors,
  api,
  apiBinary,
  fetchShotTrace,
  shotRunning,
  command,
  withCommandGate,
  withBaseRev,
  autosaveSection,
  noteEdit,
  flushEdits,
  registerViewStatus,
  setEnsureViewHook,
  setActiveView,
  setViewPollHooks,
  renderRoute,
  stopViewPolls,
  refreshStatus,
  loadStatus,
  armStatusTimer,
  stopDiagnosticStream,
  ensureBackgroundStreams,
  armStickyBar,
  pointerDrag,
  showSheet,
  sheetGrip,
  createFilterMenu,
  createPopup,
  refreshMenuSheet,
  closeMenuSheet,
  sheetDialog,
  setStatsRenderers,
  registerStream,
  setSettingsForm,
  renderAllPresetUi,
  paint,
  viewReady,
  shotResync,
  decodeCurveDeltas,
  resetHeroDeck,
  updateFirmwareFooter,
  noteBootId,
  buildRuleChartModel,
  heroCardOverride,
  heroCardMode,
  setHeroCardOverride,
  shotStatsLine,
  drawPresetGraph,
  paceStartNote,
  bbwFormPresetId,
  setSettingsRenderer,
  settingsStatus,
  initGroupRows,
  renderGroupRows,
  formatHumanDay,
  formatHumanTime,
  presetLabel,
  formatDate,
  languages,
  num,
  percent,
  plural,
  withUnit,
  UNIT,
  deviceLocalSec,
  deviceUtcSec,
  resetNetworkAddressLoaded,
  formatWallTimeLocal,
  applyHomeStatus,
  updateConfigGroups,
  updateScalePreferenceOptions,
  saveBrewPreset,
  cleanBrewForm,
  settingsSectionOf,
  snapshotControls,
  restoreSnapshot,
  laMarzoccoAction,
  updateNetworkPasswordState,
  updateStaticIpFieldsState,
  renameScale,
  themeMode,
  paintTheme,
  heroTintMode,
  setHeroTintMode,
  appSetting,
  setAppSetting,
  cycleTheme,
  populateTimezoneOptions,
  cardDismissed,
  closeCard,
  dismissCard,
  shotCycle,
  startNewCoffee,
  invalidateSettingsHydration,
  clearBrewDirty,
  presetState,
  selectedPreset,
  askConfirm,
  openModal,
  sub,
  brewRatio,
  bootId,
  formRev,
  noteReachOk,
  noteReachFail,
  uiState,
  buildShotSparkModel,
  sendUiOperation,
  firmwareVersion,
  shotRuleModel,
  cutLine,
  rampEase,
  rampCurveIndex,
  placePill,
  escHtml,
  PILL,
  bindScrub,
  presetGraph,
  observePresetHost,
  fadeFill,
  axisLabel,
  formatShotEnded,
  shotEndedKind,
  wrapTimeEl,
  verdictLabel,
  setEmptyState,
  shotWs,
  storeSession,
  deviceLabel,
  formatTzLabel,
  ms,
  statusUtcAnchorSec,
  statusUtcAnchorAt,
  statusTimezoneOffsetMinutes,
  formatBackflushState,
  formatCupWeight,
  formatScaleWeight,
  formatScaleTimer,
  syncAdminSessionUi,
  adminUnlockedFor,
  adminUnlockedHere,
  beginFirmwareRestartWait,
  firmwareBuilt,
  noteFirmwareFlash,
  webUiOverrideFor,
  companionHere,
  companionLog,
  companionPairable,
  companionOrigin,
  pushBlocked,
  pushProblem,
  pushProblemText,
  pushApply,
  pushSubscription,
  pushKeyMatches,
  pushTopics,
  pushSetTopic,
  pushReconcile,
  webUiStandalone,
  pairCompanionHere,
  refreshTimezonePreview,
  updateTimezoneControls,
  browserTimezone,
  timezoneCatalog,
  developmentMode,
  lockAdminUi,
  updateWifiSleepState,
  timezonePreviewAnchor,
  timezonePreviewPending,
  renderTimezonePreview,
  updateScaleRenameUi,
  clearBrewWarningsDom,
  settingsSectionEls,
  refreshFieldAria,
  formNumber,
  sToMs,
  extRate,
  updateBullseyeControls,
  updateBuzzerAlertVisibility,
  loadSettingsConfig,
  updateBbwControls,
  configLoaded,
};
