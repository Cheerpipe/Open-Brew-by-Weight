"use strict";
// Shared by the Stats and History views of the records bundle: they import
// these names, and the generator evaluates this file at the bundle's module
// scope ahead of both views, dropping those imports and exports.
import * as R from "./runtime.js?v=__FW_ASSET_TAG__";
const $ = R.$;
const ICON_TRASH = "M4 7h16M10 11v6M14 11v6M6 7l1 13h10l1-13M9 7V4h6v3";
// Arms a list-end sentinel once so its view loads the next page whenever
// the sentinel scrolls close enough to the viewport.
export function armListSentinel(id, onLoad) {
  const el = $(id);
  if (!el || el.dataset.armed) return;
  el.dataset.armed = 1;
  new IntersectionObserver((es) => es.some((e) => e.isIntersecting) && onLoad(), {
    rootMargin: "240px",
  }).observe(el);
}
// A record list's filter menu on the shared popup: checkbox groups under a
// Reset header. An empty group does not restrict and the button carries the
// selected count. The firmware filters the pages, so onChange(selection)
// only re-subscribes; groups() returns
// [{key, label?, options: [[value, text, iconHtml?]]}] and is read on every
// open, so the options follow the data. In the phone sheet, Reset sits beside
// a head that reads matches(), the list's count, refreshed with the list.
// Returns the menu's Reset, which the view also runs when the firmware rejects
// a list subscription.
export function createFilterMenu(buttonId, title, groups, onChange, matches) {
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
    refreshRecordSheet();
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
      for (const [value, text, icon] of g.options) {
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
        item.append(Object.assign(document.createElement("span"), { textContent: text }));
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
// Below 700 px the record menus rise in the runtime's page sheet; wider,
// each anchors to its trigger. sheetMenu is the open sheet's {close, ui}.
let sheetMenu = null;
// A filter sheet's head: how many records the list holds, none before it loads.
export const recordCount = (n, one, many) =>
  typeof n !== "number" ? "" : n === 1 ? one : R.sub(many, [n]);
// The open sheet's head follows its list: the views call this as they render.
export const refreshRecordSheet = () => sheetMenu?.ui.refresh?.();
// Leaving the page closes an open sheet, which would otherwise cover the next.
export const closeRecordSheet = () => sheetMenu?.close();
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
    if (mode === "sheet") return R.closePageSheet(focus);
    if (!mode) return;
    panel.hidden = true;
    done(focus);
  };
  const openSheet = (...args) => {
    const s = R.openPageSheet(label, done),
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
// An action menu on the shared popup: a string starts a group, null draws a
// separator, and [icon path, title, hint, run, danger, disabled, ask] is an
// item (a disabled one says why in its hint). An item with ask is a delete:
// it runs only once confirmed, in the sheet itself on a phone.
export function actionMenu(label, items) {
  const menu = createPopup(label, (p, ui, ...args) => {
    for (const item of items(...args)) {
      if (item === null) {
        p.append(document.createElement("hr"));
        continue;
      }
      if (typeof item === "string") {
        p.append(
          Object.assign(document.createElement("div"), {
            className: "histFilterGroup",
            textContent: item,
          }),
        );
        continue;
      }
      const [icon, title, hint, run, danger, off, ask] = item,
        b = document.createElement("button");
      b.type = "button";
      b.disabled = !!off;
      b.className = "histFilterItem menuAction" + (danger ? " menuDanger" : "");
      b.setAttribute("role", "menuitem");
      b.innerHTML =
        '<span class="histFilterIcon" aria-hidden="true"><svg class="o" viewBox="0 0 24 24"><path d="' +
        icon +
        '"/></svg></span><span class="menuText"><b></b><small></small></span>';
      b.querySelector("b").textContent = title;
      b.querySelector("small").textContent = hint;
      const ok = __WEBUI_TEXT__("records.delete");
      b.onclick = () =>
        !ask
          ? (menu.close(), run())
          : ui.sheet
            ? ui.ask(ask, ok, run)
            : (menu.close(), R.askConfirm(ask, ok, true).then((yes) => yes && run()));
      p.append(b);
    }
  });
  return menu;
}
// A single-choice menu on the shared popup, titled like the filter menu:
// items() lists {text, hint, tag, on, off, pick, stay}, a string starting a
// group and a node shown as it is; picking one closes it unless it stays.
export function choiceMenu(label, items) {
  const menu = createPopup(label, (p, ui) => {
    if (!ui.sheet)
      p.append(
        Object.assign(document.createElement("div"), {
          className: "histFilterHead",
          textContent: label,
        }),
      );
    for (const o of items()) {
      if (typeof o === "string" || o instanceof Node) {
        p.append(
          o instanceof Node
            ? o
            : Object.assign(document.createElement("div"), {
                className: "histFilterGroup",
                textContent: o,
              }),
        );
        continue;
      }
      const item = document.createElement("label"),
        box = document.createElement("input");
      item.className = "histFilterItem";
      item.innerHTML = '<span class="menuText"><b></b><small></small></span>';
      Object.assign(box, { type: "radio", name: "choice", checked: !!o.on, disabled: !!o.off });
      box.setAttribute("role", "menuitemradio");
      box.onchange = () => (o.stay || menu.close(), o.pick());
      item.prepend(box);
      item.querySelector("b").textContent = o.text;
      if (o.tag)
        item.querySelector("b").append(
          Object.assign(document.createElement("span"), {
            className: "menuTag",
            textContent: o.tag,
          }),
        );
      item.querySelector("small").textContent = o.hint || "";
      p.append(item);
    }
  });
  return menu;
}
// CSV for spreadsheets: a BOM marks it UTF-8, fields with quotes, commas or
// line breaks are quoted, and text a spreadsheet would run as a formula
// (=, +, -, @) gets a leading apostrophe; numbers stay as they are.
export function downloadCsv(name, rows) {
  const cell = (v) => {
    let s = String(v);
    if (/^[=+\-@\t\r]/.test(s) && !Number.isFinite(+s)) s = "'" + s;
    return /[",\r\n]/.test(s) ? '"' + s.replace(/"/g, '""') + '"' : s;
  };
  R.saveFile(
    new Blob(["\uFEFF" + rows.map((r) => r.map(cell).join(",")).join("\n")], { type: "text/csv" }),
    name,
  );
}
// Appends a scroll page's rows the list lacks and returns how many. A row only
// the archive holds may repeat a controller row's id: its history tells them apart.
export function appendRows(list, rows) {
  const key = (r) => (r._archive ? r.archiveGeneration : "") + ":" + r.id,
    held = new Set(list.map(key)),
    fresh = rows.filter((r) => !held.has(key(r)));
  list.push(...fresh);
  return fresh.length;
}
// The companion archive (plan 2A). Through the companion with the shot
// archive on, the companion's own pages are one history: the controller's
// rows and the records only the companion keeps (older ones the controller
// let go, and earlier histories from before a factory reset) arrive in one
// list, the latter marked archiveOnly (streamArchive). The companion answers
// only a screen the controller lets in.
// The whole-history Stats header answers once the archive holds a copied
// shot, and always offline, from this browser's copy.
export function archiveStatsReady() {
  const a = R.uiState.companionHere?.archive;
  return R.offlineView || !!(a?.available && a.on && (a.shotsTotal || a.shots) > 0);
}
// After an archive change (a deletion, a rating): the companion's facts load
// again; its pages follow on their own, since the companion sends the open
// lists again once its copy caught up, and so does the offline copy.
export function archiveChanged(store, render) {
  R.companionHere(true).then(() => (syncCopy(), render?.()));
}
// Rows the companion alone keeps, on its pages: each is marked as kept by it
// (archiveMark) and the page names its histories and gaps (`archive`) for the
// lines between them (archiveHeadings). A page of another store epoch means
// the archive changed: the offline copy follows.
export const streamArchives = {};
const streamEpochs = {};
export function streamArchive(store, message, rows) {
  if (!R.offlineView && streamEpochs[store] !== (streamEpochs[store] = message.epoch)) syncCopy();
  if (message.archive)
    streamArchives[store] = {
      gens: message.archive.generations || [],
      holes: message.archive.holes || [],
    };
  for (const r of rows)
    if (r?.archiveOnly && !r._archive)
      Object.defineProperty(r, "_archive", { value: streamArchives[store] || {} });
}
// Offline, the whole-history header comes from the copy.
export async function companionArchive(path, body) {
  if (R.offlineView && path.startsWith("stats?")) return copyStats(path);
  const reply = await fetch("/__companion/archive/" + path, {
    cache: "no-store",
    ...(body && { method: "POST", body: JSON.stringify(body) }),
    headers: R.webUiHeaders(body && { "Content-Type": "application/json" }),
  });
  const data = await reply.json().catch(() => null);
  if (!reply.ok)
    throw Object.assign(Error(data?.message || __WEBUI_TEXT__("records.archive_try_again")), data);
  return data;
}
// The offline copy. Through a paired companion with its shot archive on and an
// active service worker, this browser keeps every shot (with its trace) and
// activation the archive holds, so Shots and History open with nothing in
// reach (R.offlineView) as they do online. Each store follows the archive's
// index: unchanged, one small answer; changed, only the rows whose revision
// or flags moved, a batch at a time. Never while a shot runs, and nothing
// from the controller. IndexedDB holds a store's rows ({k: "g:id", g, id,
// flags, s, body}), the shots' traces by k, and under "meta" each store's
// sum, histories, gaps and the revisions held, the preset names (`view`) and
// the trace vocabulary; runtime.js keeps the marker the overlay reads.
const COPY_DB = "obbw-copy",
  COPY_BATCH = 50;
let copyDbOpen = null;
function copyDb() {
  return (copyDbOpen ||= new Promise((resolve, reject) => {
    const q = indexedDB.open(COPY_DB, 1);
    q.onupgradeneeded = () => {
      for (const s of ["shots", "history"]) q.result.createObjectStore(s, { keyPath: "k" });
      for (const s of ["traces", "meta"]) q.result.createObjectStore(s);
    };
    q.onsuccess = () => {
      // Erasing the copy deletes the database; this connection must not hold it.
      q.result.onversionchange = () => {
        q.result.close();
        copyDbOpen = null;
      };
      resolve(q.result);
    };
    q.onerror = () => {
      copyDbOpen = null;
      reject(q.error);
    };
  }));
}
// One transaction; resolves with the result of the request `work` returns.
function copyTx(stores, mode, work) {
  return copyDb().then(
    (db) =>
      new Promise((resolve, reject) => {
        const tx = db.transaction(stores, mode),
          q = work(tx);
        tx.oncomplete = () => resolve(q?.result);
        tx.onerror = tx.onabort = () => reject(tx.error);
      }),
  );
}
const copyGet = (store, key) =>
  copyTx(store, "readonly", (tx) => tx.objectStore(store).get(key)).catch(() => undefined);
// Through a companion that keeps the copy, for a browser that may: an
// unpaired companion, its archive off or a sign-in this browser does not
// remember erase it; a page not opened through a companion keeps what it has.
async function copyAllowed() {
  const c = await R.companionHere();
  if (!c) return false;
  if (!c.paired || !c.archive?.on || !R.offlineCopyAllowed()) {
    R.noteOfflineCopy(null);
    return false;
  }
  return !!(c.archive.copy && navigator.serviceWorker?.controller && window.indexedDB);
}
const copyIdle = async () => {
  while (R.shotRunning()) await R.sleep(1e3);
};
// One store: every row the index lists whose revision and flags differ from
// the copy's, the rows it no longer lists gone. Each batch is stored with the
// revisions it brings, so an interrupted sync resumes; the sum is adopted
// once every listed row is here. Returns whether the copy changed.
async function syncCopyStore(store) {
  const meta = (await copyGet("meta", store)) || { held: {} },
    index = await companionArchive(`copy/${store}?sum=${meta.sum ?? ""}`);
  if (index.same) return false;
  const want = new Map(
      index.rows.map(([g, id, rev, flags]) => [g + ":" + id, [g, id, rev, flags]]),
    ),
    gone = Object.keys(meta.held).filter((k) => !want.has(k)),
    stale = [...want].filter(([k, [, , rev, flags]]) => meta.held[k] !== rev + ":" + flags);
  for (const k of gone) delete meta.held[k];
  let missing = 0,
    i = 0;
  do {
    await copyIdle();
    const batch = stale.slice(i, i + COPY_BATCH),
      got = batch.length
        ? (await companionArchive(`copy/${store}/rows?keys=${batch.map(([k]) => k).join(",")}`))
            .rows
        : [];
    missing += batch.length - got.length;
    await copyTx([store, "traces", "meta"], "readwrite", (tx) => {
      const rows = tx.objectStore(store),
        traces = tx.objectStore("traces");
      for (const k of gone.splice(0)) {
        rows.delete(k);
        traces.delete(k);
      }
      for (const { g, id, body, trace } of got) {
        const k = g + ":" + id,
          [, , rev, flags] = want.get(k);
        rows.put({ k, g, id, flags, s: rev + ":" + flags, body });
        if (trace) traces.put(Uint8Array.from(atob(trace), (c) => c.charCodeAt(0)).buffer, k);
        else traces.delete(k);
        meta.held[k] = rev + ":" + flags;
      }
      if (!missing && i + COPY_BATCH >= stale.length)
        Object.assign(meta, { sum: index.sum, gens: index.generations, holes: index.holes });
      tx.objectStore("meta").put(meta, store);
    });
  } while ((i += COPY_BATCH) < stale.length);
  return true;
}
let copySyncing = null,
  copyAgain = false;
// A sync asked for while one runs runs once more after it. A failure is noted
// for Diagnostic → Companion → This screen; the copy stays as it was.
export function syncCopy() {
  if (copySyncing) {
    copyAgain = true;
    return copySyncing;
  }
  copySyncing = (async () => {
    do {
      copyAgain = false;
      if (!(await copyAllowed())) return;
      await copyIdle();
      let changed = false;
      for (const store of ["history", "shots"]) changed = (await syncCopyStore(store)) || changed;
      const presets = R.homeStatusCache()?.presets || R.presetState;
      if (presets.items?.length)
        await copyTx("meta", "readwrite", (tx) =>
          tx.objectStore("meta").put(
            {
              activeId: presets.activeId,
              items: presets.items.map(({ id, name }) => ({ id, name })),
            },
            "view",
          ),
        );
      const held = async (store) => Object.keys((await copyGet("meta", store))?.held || {}).length;
      R.noteOfflineCopy({
        at: Date.now(),
        shots: await held("shots"),
        history: await held("history"),
      });
      if (changed && R.offlineView) offlineRefresh();
    } while (copyAgain);
  })()
    .catch((e) =>
      e?.error === "ARCHIVE_OFF"
        ? R.noteOfflineCopy(null)
        : R.noteOfflineCopy({ ...R.offlineCopy(), failed: e?.message || String(e) }),
    )
    .finally(() => (copySyncing = null));
  return copySyncing;
}
// The trace vocabulary this screen read online, for traces viewed offline.
export function copyVocabulary(vocab) {
  if (!vocab) return copyGet("meta", "vocab");
  if (R.offlineCopy())
    copyTx("meta", "readwrite", (tx) => tx.objectStore("meta").put(vocab, "vocab")).catch(() => {});
  return vocab;
}
// A shot's trace from the copy: the row of that shot's identity names it.
export async function copyTrace(r) {
  const hit = (await offlineRows("shots")).find(
    (x) => x.id === r.id && x.body.bootId === r.bootId && x.body.endedAtMs === r.endedAtMs,
  );
  return (hit && (await copyGet("traces", hit.k))) || null;
}
// Offline, runtime.js turns the ui-stream socket into a local one whose ops
// offlineOp answers from the copy as the companion's mux answers them over its
// archive: History and Stats subscriptions (their filters, sort, window or
// days and preset; the next one resets those it leaves out), a window or
// preset change of the standing page, and fetches (scroll and export), each
// page whole in one frame.
const OFFLINE_PAGES = {
  history: { offset: 0, limit: 20, dir: "desc", types: [] },
  stats: { offset: 0, limit: 10, sort: "date", dir: "desc", filter: {}, window: 10, preset: -1 },
};
let copyRows = {},
  offlinePages = {},
  offlineSeq = 0;
function offlineRows(store) {
  return (copyRows[store] ||= copyTx(store, "readonly", (tx) => tx.objectStore(store).getAll())
    .catch(() => [])
    .then((rows) => rows.sort((a, b) => b.g - a.g || b.id - a.id)));
}
// Opens the copy: the preset names it saved stand in until the controller
// sends its own, and a companion in reach brings the copy up to date.
export async function openOfflineCopy() {
  const view = await copyGet("meta", "view");
  if (view && !R.presetState.items.length) Object.assign(R.presetState, view);
  copyRows = {};
  offlinePages = {};
  R.enterOfflineView(offlineOp);
  syncCopy();
}
function offlineOp(op) {
  const kind = op.op,
    page =
      Object.hasOwn(OFFLINE_PAGES, kind) &&
      (offlinePages[kind] ||= { params: { ...OFFLINE_PAGES[kind] } }),
    given = { ...op, ...(op.days && { window: op.days }) };
  if (!page || !op.on) return;
  for (const k of ["op", "on", "fetch", "request", "tag", "days"]) delete given[k];
  if (op.fetch) return offlineAnswer(kind, { ...page.params, ...given }, op.request, false);
  if (kind === "stats" && op.request === undefined) {
    Object.assign(page.params, given);
    if (!page.request) return;
  } else {
    page.params = {
      ...page.params,
      ...(kind === "stats" ? { filter: {}, window: 10, preset: -1 } : { types: [] }),
      ...given,
    };
    page.request = op.request;
  }
  offlineAnswer(kind, page.params, page.request, op.request !== undefined);
}
// The copy changed while it is open: every standing page comes again.
function offlineRefresh() {
  copyRows = {};
  for (const [kind, page] of Object.entries(offlinePages))
    if (page.request) offlineAnswer(kind, page.params, page.request, true);
}
// The mux's page over the copy (companion/archive.py, the controller's own
// filter and order): newest first by history and id; by rating unrated last,
// then the rating in `dir`, then newest first.
function copyOrder(sort, dir) {
  const newest = (a, b) => b.g - a.g || b.id - a.id,
    stars = (r) => r.body.rating || 0;
  if (sort === "rating")
    return (a, b) =>
      !stars(a) - !stars(b) ||
      (dir === "asc" ? stars(a) - stars(b) : stars(b) - stars(a)) ||
      newest(a, b);
  return dir === "asc" ? (a, b) => newest(b, a) : newest;
}
function copyMatches({ body: b }, f) {
  return (
    (f.bad || !b.badReason) &&
    (!f.result?.length || (!!b.arrivalS && f.result.includes(b.verdict))) &&
    (!f.preset?.length || f.preset.includes(b.presetId)) &&
    (!f.scale?.length || f.scale.includes(scaleKey(b.scaleName)))
  );
}
async function offlineAnswer(kind, p, request, snapshot) {
  const shots = kind === "stats",
    store = shots ? "shots" : "history",
    all = await offlineRows(store),
    meta = (await copyGet("meta", store)) || {},
    list = all
      .filter((r) =>
        shots ? copyMatches(r, p.filter) : !p.types.length || p.types.includes(r.body.type),
      )
      .sort(copyOrder(shots ? p.sort : "date", p.dir)),
    offset = Math.min(p.offset, list.length),
    page = list.slice(offset, offset + p.limit),
    rows = page.map((r) => ({
      ...r.body,
      ...(r.flags & 1 && {
        archiveOnly: true,
        archiveGeneration: r.g,
        ...(shots && { archiveTrace: !!(r.flags & 2) }),
      }),
    })),
    frame = {
      v: 1,
      type: kind,
      boot: R.bootId,
      snapshot,
      epoch: meta.sum || 0,
      request,
      tag: 1,
      total: list.length,
      offset,
      limit: p.limit,
      hasMore: offset + page.length < list.length,
      ...(page.some((r) => r.flags & 1) && {
        archive: { generations: meta.gens, holes: meta.holes },
      }),
    };
  if (shots) {
    const days = Array.isArray(p.window) ? p.window : null;
    Object.assign(frame, {
      seq: ++offlineSeq,
      stats: statsHeaderOf(
        all.map((r) => r.body),
        days ? 1000 : p.window,
        p.preset >= 0 ? p.preset : R.presetState.activeId || 0,
        days,
      ),
      cols: "id",
      good: list.filter((r) => !r.body.badReason).length,
      rows: rows.map(({ id, ...rest }) => [id, rest]),
      rowBase: 0,
      more: false,
    });
  } else frame.records = rows;
  R.paint(() => R.deliverUiFrame(frame));
}
// The whole-history header's answer (/__companion/archive/stats) over the copy.
async function copyStats(path) {
  const q = new URLSearchParams(path.slice(6)),
    days = q.get("days")?.split(",").map(Number) || null,
    rows = (await offlineRows("shots")).map((r) => r.body);
  return {
    stats: statsHeaderOf(rows, days ? 1000 : +q.get("window"), +q.get("active"), days),
    good: rows.map(headerRecord).filter(eligible).length,
    epoch: +q.get("epoch"),
  };
}
// A scale's filter key (shotLogScaleKey): CRC-32 from 0xFFFFFFFF over its
// UTF-8 name, without the final xor.
function scaleKey(name) {
  let c = -1;
  for (const b of new TextEncoder().encode(name || "")) {
    c ^= b;
    for (let k = 0; k < 8; k++) c = (c >>> 1) ^ (0xedb88320 & -(c & 1));
  }
  return c >>> 0;
}
// The Stats header over the whole history (S13): the companion's
// companion/stats.py, itself the firmware's formatStatsHeader line for line,
// held to the shared stats-header-v1 vectors. Rows go back to the stored
// record's integers; the density chart runs in float32 (Math.fround);
// printed values round as printf does, half to even on an exact tie.
const f32 = Math.fround,
  roundAway = (v) => (v >= 0 ? Math.floor(v + 0.5) : -Math.floor(-v + 0.5)),
  VERDICTS = new Map([
    ["on_recipe", 0],
    ["fast", 1],
    ["slow", 2],
  ]),
  BBW_STOPS = ["normal_target", "extended_max_weight", "slow_min_weight"],
  GUARD_STOPS = new Map([
    ["extended_max_weight", 1],
    ["extended_min_time", 1],
    ["slow_max_time", 2],
    ["slow_min_weight", 2],
    ["wall_limit", 3],
    ["hard_limit", 3],
  ]),
  HEADER_FACETS = 8;
function printed(v, places) {
  const tie = v * 2 ** (places + 1);
  if (!Number.isInteger(tie) || !(tie % 2)) return +v.toFixed(places);
  const k = Math.floor(v * 10 ** places);
  return (k % 2 ? k + 1 : k) / 10 ** places;
}
function headerRecord(r) {
  const tenths = (v) => (v == null ? null : Math.round(v * 10)),
    hundredths = (v) => (v == null ? null : Math.round(v * 100)),
    arrival = tenths(r.arrivalS),
    duration = tenths(r.durationS) || 0,
    goal = Math.round((r.goalG || 0) * 10),
    slow = tenths(r.slowAfterS) || 0,
    guard = GUARD_STOPS.get(r.stopDetail) || 0,
    // statsTimeLimit, statsResult and statsArrivalDs: an automatic shot a time
    // limit ended before its target is Slow at its duration once it ran past
    // its window's slow edge (and the 0.5 s dead band), unjudged before it.
    timeLimit = guard === 3 && r.shotType === "auto" && goal > 0;
  return {
    duration,
    goal,
    fast: tenths(r.fastBeforeS) || 0,
    slow,
    arrival: timeLimit ? duration : arrival,
    actual: hundredths(r.actualG),
    cut: hundredths(r.cutLineG),
    flow: hundredths(r.avgFlowGS),
    result: timeLimit
      ? duration > slow + 5
        ? 2
        : 3
      : arrival
        ? (VERDICTS.get(r.verdict) ?? 3)
        : 3,
    auto: r.shotType === "auto",
    bbwStop: BBW_STOPS.includes(r.stopDetail),
    timeLimit,
    guard,
    preset: r.presetId || 0,
    presetName: r.presetName || "",
    scale: r.scaleName || "",
    wall: !!r.hasWallTime,
    local: r.endedAtLocalSec || 0,
    number: r.number ?? r.id,
  };
}
// shotLogBadReason: over 12 s with a settled yield over 2 g.
const eligible = (r) => r.duration > 120 && r.actual != null && r.actual > 200;
function bbwTenths(r) {
  const planned = r.cut != null && r.cut > 0 ? r.cut : r.goal * 10;
  return Math.floor((Math.abs(r.actual - planned) * 1000) / (planned > 0 ? planned : 1));
}
// shotLogStatsView: a range of days averages over all its days, back to the
// oldest covered shot's day when it holds more shots than the window.
function headerAggregate(records, window, days) {
  let count = 0,
    flows = 0,
    bbw = 0,
    timed = 0,
    duration = 0,
    actual = 0,
    errors = 0,
    flow = 0,
    newest = -1,
    oldest = -1;
  for (const r of records) {
    if (count >= window && bbw >= window) break;
    if (!eligible(r)) continue;
    if (bbw < window && r.auto && r.goal > 0 && r.bbwStop) {
      bbw++;
      errors += bbwTenths(r);
    }
    if (count >= window) continue;
    count++;
    duration += r.duration;
    actual += r.actual;
    if (r.flow != null) {
      flows++;
      flow += r.flow * 100;
    }
    if (r.wall && r.local) {
      const day = Math.floor(r.local / 86400);
      timed++;
      newest = Math.max(newest, day);
      oldest = oldest < 0 || oldest > day ? day : oldest;
    }
  }
  const span = days
    ? days[1] - (count < window || oldest < 0 ? days[0] : oldest)
    : newest >= 0 && oldest >= 0
      ? newest - oldest
      : 0;
  return {
    shotCount: count,
    avgDurationS: count ? printed(duration / (10 * count), 1) : null,
    avgYieldG: count ? printed(actual / (100 * count), 1) : null,
    avgErrorPct: bbw ? printed(errors / bbw / 10, 1) : null,
    avgFlowGps: flows ? printed(flow / flows / 1e4, 2) : null,
    shotsPerDay: timed ? printed(timed / (span + 1), 1) : null,
  };
}
// appendStatsDensity, operation for operation in float32.
function headerDensity(shots) {
  const counts = [0, 0, 0, 0];
  let shared = true,
    width = 0;
  for (const s of shots) {
    shared = shared && s.fast === shots[0].fast && s.slow === shots[0].slow;
    width = f32(width + f32(f32(s.slow - s.fast) / 10));
    counts[s.result]++;
  }
  const a = shared ? f32(shots[0].fast / 10) : 0,
    b = shared ? f32(shots[0].slow / 10) : f32(roundAway(f32(width / f32(shots.length))));
  let low = f32(a - 5),
    high = f32(b + 5);
  const mapped = shots.map((s) => {
    const t = f32(s.arrival / 10),
      f = f32(s.fast / 10),
      w = f32(s.slow / 10),
      x =
        t < f
          ? f32(f32(a + t) - f)
          : t > w
            ? f32(f32(b + t) - w)
            : w > f
              ? f32(a + f32(f32(f32(t - f) / f32(w - f)) * f32(b - a)))
              : a;
    low = Math.min(low, x);
    high = Math.max(high, x);
    return x;
  });
  const lo = Math.floor(f32(low - 1)),
    hi = Math.ceil(f32(high + 1)),
    span = f32(hi - lo),
    bandwidth = Math.max(f32(0.7), f32(span / 28)),
    heights = [];
  for (let k = 0; k <= 120; k++) {
    const x = f32(lo + f32(f32(span * k) / 120));
    let total = 0;
    for (const point of mapped) {
      const z = f32(f32(x - point) / bandwidth);
      if (Math.abs(z) < 4) total = f32(total + f32(Math.exp(f32(f32(-0.5 * z) * z))));
    }
    heights.push(total);
  }
  const peak = Math.max(...heights);
  return {
    lo,
    hi,
    a: printed(a, 1),
    b: printed(b, 1),
    shared,
    n: [counts[1], counts[0], counts[2]],
    h: heights.map((v) => roundAway(f32(f32(100 * v) / peak))),
  };
}
// formatStatsHeader over `rows` (Stats rows, newest first) for `window`,
// within `days` when given, and the chosen preset (0 All).
function statsHeaderOf(rows, window, active, days) {
  const records = rows.map(headerRecord),
    day = (r) => Math.floor(r.local / 86400),
    scoped = days
      ? records.filter((r) => r.wall && r.local && days[0] <= day(r) && day(r) <= days[1])
      : records,
    timed = [];
  let own = 0,
    found = 0;
  for (const r of scoped) {
    if (found >= window) break;
    if (!eligible(r)) continue;
    found++;
    if (r.result > 2) continue;
    timed.push(r);
    if (active && r.preset === active) own++;
  }
  const oldestFirst = [...timed].reverse(),
    same = (list, k) => list.every((r) => r[k] === list[0][k]),
    cons = {
      t: oldestFirst.map((r) => r.arrival),
      p: same(timed, "preset") ? (timed[0]?.preset ?? 0) : oldestFirst.map((r) => r.preset),
    };
  if (timed.some((r) => r.guard)) cons.g = oldestFirst.map((r) => r.guard);
  // Each shot's own window (f, s) and, unless all on recipe, its verdict.
  for (const k of timed.length ? ["fast", "slow"] : [])
    cons[k[0]] = same(timed, k) ? timed[0][k] : oldestFirst.map((r) => r[k]);
  if (timed.some((r) => r.result)) cons.v = oldestFirst.map((r) => r.result);
  if (timed.length) cons.n = oldestFirst.map((r) => r.number);
  const presets = [],
    scales = [];
  for (const r of records)
    if (presets.length < HEADER_FACETS && eligible(r) && !presets.some(([p]) => p === r.preset))
      presets.push([r.preset, r.presetName]);
  for (const r of records) {
    const key = scaleKey(r.scale);
    if (scales.length < HEADER_FACETS && r.scale && eligible(r) && !scales.some(([k]) => k === key))
      scales.push([key, r.scale]);
  }
  const header = {
      ...headerAggregate(scoped, window, days),
      dens: [
        timed.length ? headerDensity(timed) : null,
        own > 0 && own < timed.length
          ? headerDensity(timed.filter((r) => r.preset === active))
          : own > 0 || null,
      ],
      cons,
      facets: { presets, scales },
      preset: active,
    },
    // The newest `window` weight cuts of the chosen preset, or of every preset
    // with All, with a settled yield, oldest first, each against its own target.
    cuts = scoped
      .filter(
        (r) =>
          (!active || r.preset === active) &&
          eligible(r) &&
          r.auto &&
          r.goal > 0 &&
          (r.bbwStop || r.timeLimit),
      )
      .slice(0, window)
      .reverse();
  if (cuts.length) {
    header.cut = {
      t: same(cuts, "goal") ? cuts[0].goal : cuts.map((r) => r.goal),
      p: same(cuts, "preset") ? cuts[0].preset : cuts.map((r) => r.preset),
      e: cuts.map((r) => r.actual - 10 * r.goal),
    };
    if (cuts.some((r) => r.guard)) header.cut.g = cuts.map((r) => r.guard);
    header.cut.n = cuts.map((r) => r.number);
  }
  return header;
}
// Rows kept only by the companion are marked so, never by colour alone.
export function archiveMark(el, r) {
  if (!r._archive) return;
  // A closed history ended when the next existing one opened (its restartedAt).
  const before = (r._archive.gens || [])
    .filter((g) => g.generation > r.archiveGeneration)
    .sort((a, b) => a.generation - b.generation)[0]?.restartedAt;
  const kept =
    __WEBUI_TEXT__("records.archive_kept") +
    (before ? " · " + R.sub(__WEBUI_TEXT__("records.archive_before"), [archiveDate(before)]) : "");
  el.classList.add("archiveKept");
  el.title = (el.title ? el.title + " · " : "") + kept;
  // Read aloud too: who keeps it, never only its colour.
  el.append(
    Object.assign(document.createElement("span"), {
      className: "srText",
      textContent: ", " + kept,
    }),
  );
}
const archiveDate = (at) => new Date(at * 1e3).toLocaleDateString([], { dateStyle: "medium" });
// Date-ordered lists: a line where an earlier history begins and where the
// companion could not copy records. Returns whether it added one.
export function archiveHeadings(body, list, i, columns, s, byDate) {
  const r = list[i],
    prev = list[i - 1],
    gen = (x) => (x._archive ? x.archiveGeneration : s?.gens?.find((g) => g.current)?.generation),
    head = (text) => {
      const row = body.insertRow();
      row.className = "histDay";
      row.append(
        Object.assign(document.createElement("th"), { colSpan: columns, textContent: text }),
      );
      return true;
    };
  if (!s || !byDate || !prev) return false;
  let added = false;
  if (gen(prev) !== gen(r)) {
    const newer = Math.max(gen(prev), gen(r)),
      at = s.gens?.find((g) => g.generation === newer)?.restartedAt;
    added = head(
      at
        ? R.sub(__WEBUI_TEXT__("records.archive_restarted"), [archiveDate(at)])
        : __WEBUI_TEXT__("records.archive_earlier"),
    );
  }
  for (const h of s.holes || [])
    if (
      Math.min(prev.id, r.id) <= h.below &&
      Math.max(prev.id, r.id) >= h.above &&
      gen(r) === h.generation &&
      gen(prev) === h.generation
    )
      added = head(R.sub(__WEBUI_TEXT__("records.archive_hole"), [h.count]));
  return added;
}
// The archive's switch as this screen sees it: through the companion, its
// own status; opened directly, the controller's Home model.
const archiveHere = () => !!R.uiState.companionHere?.archive?.on;
// Direct as companionHere decides it: the controller serves plain HTTP only.
const archiveDirect = () =>
  location.protocol !== "https:" && !!R.homeStatusCache()?.companion?.archive;
// A record's Delete, offered only while Admin is unlocked for this screen and
// never offline: one action wherever the record is kept, run once the reader
// confirms ask.
export const deleteItem = (label, run, ask) =>
  R.offlineView || !R.adminUnlockedHere() ? [] : [[ICON_TRASH, label, "", run, true, false, ask]];
// Deletes a record, after one confirmation. The controller deletes its own
// records and the companion's copy follows on its next sync; a record only
// the companion keeps (`_archive`) is deleted there. `drop()` removes the row
// from the controller's list, `render()` repaints; a refusal (Admin locked, a
// shot running) throws and leaves the list as it was.
export async function removeRecord(store, r, path, drop, render) {
  if (r._archive)
    await companionArchive("delete", { store, id: r.id, generation: r.archiveGeneration });
  else {
    await R.api(path, { method: "POST", body: R.body({ id: r.id }) });
    drop();
  }
  if (archiveHere()) archiveChanged(store, render);
  render();
}
// Opened directly, the end of the list says the companion keeps a copy (S11).
export const archiveListNote = (id, more) => ($(id).hidden = more || !archiveDirect());
