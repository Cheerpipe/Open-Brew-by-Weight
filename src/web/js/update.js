"use strict";
import * as R from "./runtime.js?v=__FW_ASSET_TAG__";
const $ = R.$;
// Online updates, for Home's card and Admin → Firmware update. The controller
// checks, downloads and installs by itself: this module only asks for it and
// shows /api/v1/updates, so closing the page never stops an update.
const PATH = "/api/v1/updates",
  POLL_MS = 2000,
  RELEASES_URL = "https://github.com/Cheerpipe/Open-Brew-by-Weight/releases",
  FILE_ENDING = /(-(?:ota|full)\.bin)/,
  DISCLAIMER_URL = "https://github.com/Cheerpipe/Open-Brew-by-Weight#disclaimer";
let latest = null,
  dialog = null,
  // What the open dialog shows: news, password, progress or another page.
  page = "",
  // The version whose notes are on screen: the only one Update now asks for,
  // whatever the controller finds meanwhile.
  shown = null,
  // The update this page follows until it ends: the one it started, or one
  // another page started while the dialog was open here.
  following = null,
  cancelling = false,
  timer = 0,
  seen = "";

const make = (tag, props, ...children) => {
  const el = Object.assign(document.createElement(tag), props);
  el.append(...children);
  return el;
};
const text = (value, className = "") => make("p", { className, textContent: value });
const link = (href, textContent) =>
  make("a", { href, textContent, target: "_blank", rel: "noopener" });
export function button(textContent, onclick, className = "") {
  const el = make("button", { type: "button", className: "btnGlyph " + className, onclick });
  el.append(make("span", { className: "t", textContent }));
  return el;
}
export const buttons = (...items) => make("div", { className: "btnBar" }, ...items);
// The sentence right above every button that installs.
export const disclaimer = () =>
  make(
    "p",
    { className: "updRisk" },
    __WEBUI_TEXT__("update.no_warranty") + " ",
    link(DISCLAIMER_URL, __WEBUI_TEXT__("update.read_the_disclaimer")),
  );
export const releasesLink = (textContent) => make("p", {}, link(RELEASES_URL, textContent));
export const runningVersion = () => R.firmwareVersion.split("+")[0];
export const closeDialog = () => dialog?.close();

// Notes can be longer than the screen: a fade and an arrow say that they go on,
// until the buttons show. Screen readers and the keyboard reach the rest anyway.
const more = make("div", {
    className: "updMore",
    innerHTML:
      '<button type="button" tabindex="-1"><svg viewBox="0 0 24 24"><path d="M12 5v14M6 13l6 6 6-6" /></svg></button>',
    onclick: () =>
      dialog.scrollBy({
        top: dialog.clientHeight * 0.75,
        behavior: matchMedia("(prefers-reduced-motion: reduce)").matches ? "auto" : "smooth",
      }),
  }),
  paintMore = () =>
    (more.hidden = dialog.scrollHeight - dialog.clientHeight - dialog.scrollTop < 56);
more.setAttribute("aria-hidden", "true");

export function show(name, title, ...content) {
  page = name;
  if (!dialog) {
    dialog = make("dialog", { id: "updateDialog", className: "sheetDialog updDialog" });
    const grab = make("div", { className: "sheetGrab" }, make("i"));
    grab.firstChild.setAttribute("aria-hidden", "true");
    dialog.setAttribute("aria-labelledby", "updateTitle");
    dialog.append(grab, make("div"));
    dialog.addEventListener("close", () => (page = ""));
    dialog.addEventListener("scroll", paintMore, { passive: true });
    new ResizeObserver(paintMore).observe(dialog);
    document.body.append(R.sheetDialog(dialog));
  }
  dialog.lastChild.replaceChildren(make("h2", { id: "updateTitle" }, title), ...content, more);
  if (dialog.open) dialog.focus();
  else R.openModal(dialog);
  paintMore();
}

// Why nothing can be installed right now, empty when it can.
export function blockedReason(s = R.homeStatusCache()) {
  const cleaning = s?.cleaning?.status;
  if (cleaning && cleaning.view !== "idle") return __WEBUI_TEXT__("update.finish_the_cleaning");
  return s?.configMutable === false ? __WEBUI_TEXT__("update.finish_your_shot") : "";
}
// Rewritten by applyStatus, so the button follows a shot that starts or ends.
export function readyNote(readyText, install, locked = () => false) {
  const note = text("");
  note.paintReady = () => {
    const blocked = blockedReason();
    note.textContent = blocked || readyText;
    install.disabled = !!blocked || locked();
  };
  note.id = "updateReady";
  note.paintReady();
  return note;
}

function problemText(error) {
  const have = [runningVersion()];
  return (
    {
      busy: [__WEBUI_TEXT__("update.cancelled_title"), __WEBUI_TEXT__("update.paddle_moved")],
      cancelled: [__WEBUI_TEXT__("update.cancelled_title"), __WEBUI_TEXT__("update.still_running")],
      no_internet: [
        __WEBUI_TEXT__("update.download_failed_title"),
        __WEBUI_TEXT__("update.no_internet"),
      ],
      server: [
        __WEBUI_TEXT__("update.download_failed_title"),
        __WEBUI_TEXT__("update.github_busy"),
      ],
      no_clock: [__WEBUI_TEXT__("update.download_failed_title"), __WEBUI_TEXT__("update.no_clock")],
      bad_file: [__WEBUI_TEXT__("update.unsafe_title"), __WEBUI_TEXT__("update.unsafe_text")],
      changed: [__WEBUI_TEXT__("update.changed_title"), __WEBUI_TEXT__("update.changed_text")],
      no_build: [__WEBUI_TEXT__("update.changed_title"), __WEBUI_TEXT__("update.changed_text")],
      waiting: [__WEBUI_TEXT__("update.waiting_title"), __WEBUI_TEXT__("update.waiting_text")],
    }[error]?.map((value) => R.sub(value, have)) ?? [
      __WEBUI_TEXT__("update.install_failed_title"),
      R.sub(__WEBUI_TEXT__("update.still_running"), have),
    ]
  );
}
function showProblem([title, detail], retry = open) {
  const alert = text(detail);
  alert.setAttribute("role", "alert");
  show(
    "problem",
    title,
    alert,
    buttons(
      button(__WEBUI_TEXT__("update.close"), closeDialog),
      button(__WEBUI_TEXT__("update.try_again"), retry, "btnInvert"),
    ),
  );
}
const showRequestError = (e) =>
  showProblem([
    __WEBUI_TEXT__("update.install_failed_title"),
    R.formatCommandError(__WEBUI_TEXT__("update.request_failed"), e),
  ]);

// The version's entry in the changelog, published in English: each line is an item, a
// heading or a paragraph, and anything else is shown as it was written. The first note
// ends by saying that there's more, and `more` takes the place of that line.
function entry({ notes, more }) {
  const lines = notes[0]?.body?.split("\n") ?? [],
    shown = [];
  if (more) lines.splice(-1, 1, ...more.split("\n"));
  for (const line of lines) {
    const [, mark, words] = /^(- |#+ )?(.*)$/.exec(line),
      runs = words.split("**").map((run, i) => (i % 2 ? make("b", { textContent: run }) : run));
    if (mark !== "- ") shown.push(make("p", {}, ...(mark ? [make("b", {}, ...runs)] : runs)));
    else {
      if (shown.at(-1)?.className !== "updNotes") shown.push(make("ul", { className: "updNotes" }));
      shown.at(-1).append(make("li", {}, ...runs));
    }
  }
  return shown;
}
function showNews() {
  const offer = (shown = latest.offer),
    install = button(__WEBUI_TEXT__("update.update_now"), begin, "btnInvert"),
    title = make("span", {}, R.sub(__WEBUI_TEXT__("update.version"), [offer.version]));
  if (offer.beta)
    title.append(make("span", { className: "updTag", textContent: __WEBUI_TEXT__("update.beta") }));
  show(
    "news",
    title,
    text(
      R.sub(__WEBUI_TEXT__("update.released"), [
        R.formatDate(Date.parse(offer.released), { dateStyle: "long", timeZone: "UTC" }),
        runningVersion(),
      ]),
      "updMeta",
    ),
    ...entry(offer),
    releasesLink(__WEBUI_TEXT__("update.all_changes")),
    ...[
      offer.rolledBack && __WEBUI_TEXT__("update.rolled_back"),
      offer.untested && __WEBUI_TEXT__("update.untested"),
      offer.beta && __WEBUI_TEXT__("update.beta_note"),
    ]
      .filter(Boolean)
      .map((value) => text(value)),
    readyNote(__WEBUI_TEXT__("update.what_happens"), install),
    disclaimer(),
    buttons(button(__WEBUI_TEXT__("update.not_now"), closeDialog), install),
  );
}

function begin() {
  const s = R.homeStatusCache();
  return R.developmentMode || (s && R.adminUnlockedFor(s)) ? install() : showPassword();
}
function showPassword() {
  const input = make("input", {
      type: "password",
      maxLength: 63,
      autocomplete: "current-password",
    }),
    user = make("input", { type: "text", autocomplete: "username", hidden: true }),
    wrong = make("p", { className: "fieldError", hidden: true }),
    submit = button(__WEBUI_TEXT__("update.unlock_and_update"), null, "btnInvert"),
    form = make(
      "form",
      { noValidate: true },
      user,
      make("label", {}, __WEBUI_TEXT__("update.controller_password") + " ", input),
      wrong,
      buttons(button(__WEBUI_TEXT__("update.back"), showOffer), submit),
    );
  submit.type = "submit";
  wrong.setAttribute("role", "alert");
  form.onsubmit = async (e) => {
    e.preventDefault();
    submit.disabled = true;
    try {
      await R.api("/api/v1/admin/unlock", {
        method: "POST",
        body: R.body({ password: input.value }),
      });
      R.refreshStatus();
      return await install();
    } catch (error) {
      wrong.textContent =
        error.status === 401 ? __WEBUI_TEXT__("update.wrong_password") : error.message;
      wrong.hidden = false;
      input.select();
    } finally {
      submit.disabled = false;
    }
  };
  show("password", __WEBUI_TEXT__("update.unlock_title"), form);
  input.focus();
}

async function install() {
  const { version, build, image } = shown;
  following = { version, build, bootId: R.bootId, mine: true };
  cancelling = false;
  // The result card names this version after the restart, whoever is looking.
  R.noteFirmwareFlash({ version: build, imageSha256: image, bootId: R.bootId });
  try {
    await ask({ action: "install", version });
  } catch (e) {
    following = null;
    R.noteFirmwareFlash(null);
    if (e.status === 401) return showPassword();
    showRequestError(e);
  }
}
async function cancel() {
  cancelling = true;
  paint();
  try {
    await ask({ action: "cancel" });
  } catch (e) {
    cancelling = false;
    R.message(R.formatCommandError(__WEBUI_TEXT__("update.cancel_failed"), e), "error");
    paint();
  }
}

// Install from a file: Admin's own upload and install (`ota`), asked for here.
const picker = (label, ota, className) => {
  const input = make("input", { type: "file", accept: ".bin" });
  input.onchange = () => input.files.length && checkFile(input.files, ota);
  return make("label", { className }, input, make("span", { className: "t", textContent: label }));
};
// What to do about a file, with the ending of its name in one piece: a line break
// after its hyphen reads as another name.
function fileNote(detail) {
  const note = text(""),
    [before, ending, after] = detail.split(FILE_ENDING);
  note.append(before);
  if (ending) note.append(make("b", { textContent: ending }), after);
  return note;
}
export function openFile(ota, problem) {
  const [title, detail] = problem ?? [
      __WEBUI_TEXT__("admin.install_from_a_file"),
      __WEBUI_TEXT__("update.file_which"),
    ],
    note = fileNote(detail);
  if (problem) note.setAttribute("role", "alert");
  show(
    "file",
    title,
    note,
    releasesLink(__WEBUI_TEXT__("update.file_find")),
    buttons(
      button(__WEBUI_TEXT__("update.file_cancel"), closeDialog),
      picker(
        problem
          ? __WEBUI_TEXT__("update.file_choose_another")
          : __WEBUI_TEXT__("update.file_choose"),
        ota,
        "btnGlyph btnInvert updPick",
      ),
    ),
  );
}
// The controller checks all of this again: here it only saves a wasted upload.
export async function checkFile(files, ota) {
  show("reading", __WEBUI_TEXT__("update.file_reading"));
  let file;
  try {
    file = await ota.read(files[0]);
  } catch (e) {
    return openFile(
      ota,
      e.tooLarge
        ? [__WEBUI_TEXT__("update.file_too_large"), e.tooLarge]
        : [e.message.replace(/\.$/, ""), __WEBUI_TEXT__("update.file_which")],
    );
  }
  if (page !== "reading") return;
  const { running } = ota.status(),
    problem = running && ota.problem(file, running);
  if (problem?.accepts) showReasons(files, file, problem, ota);
  else confirmFile(files, file, ota);
}
// What each difference says in the list, what to do instead, and its name when
// someone installs the file anyway.
const reasonTexts = (key) =>
  ({
    board: [__WEBUI_TEXT__("update.why_board"), __WEBUI_TEXT__("update.file_which_board")],
    boardRevision: [
      __WEBUI_TEXT__("update.why_board_revision"),
      __WEBUI_TEXT__("update.file_needs_usb_text"),
    ],
    machine: [
      __WEBUI_TEXT__("update.why_machine"),
      __WEBUI_TEXT__("update.file_which_machine"),
      __WEBUI_TEXT__("update.other_machine"),
    ],
    machineRevision: [
      __WEBUI_TEXT__("update.why_machine_revision"),
      __WEBUI_TEXT__("update.file_safe_usb"),
      __WEBUI_TEXT__("update.other_machine_revision"),
    ],
    full: [
      __WEBUI_TEXT__("update.why_full"),
      __WEBUI_TEXT__("update.file_which_machine"),
      __WEBUI_TEXT__("update.full_file"),
    ],
    older: [
      __WEBUI_TEXT__("update.why_older"),
      R.sub(__WEBUI_TEXT__("update.file_older_text"), [runningVersion()]),
      __WEBUI_TEXT__("update.older_version"),
    ],
  })[key];
// The file doesn't match: every reason, what to do instead, and one quiet way on.
// Another board has none, because its pins and its flash may be different.
function showReasons(files, file, { reasons, accepts }, ota) {
  const texts = reasons.map(({ key }) => reasonTexts(key)),
    why = make(
      "div",
      {},
      make(
        "ul",
        { className: "updWhy" },
        ...texts.map(([textContent]) => make("li", { textContent })),
      ),
      fileNote(texts[0][1]),
    ),
    accept = () =>
      showRisk(file, reasons, files[0].name, () => installFile(files, file, ota, accept, accepts)),
    [before, after] = __WEBUI_TEXT__("update.anyway").split("{0}"),
    anyway = make("button", {
      type: "button",
      textContent: __WEBUI_TEXT__("update.anyway_action"),
      onclick: accept,
    });
  why.setAttribute("role", "alert");
  show(
    "file",
    __WEBUI_TEXT__("update.file_mismatch"),
    why,
    ...(texts.every(([, , name]) => name)
      ? [make("p", { className: "updQuiet" }, before, anyway, after)]
      : []),
    buttons(
      button(__WEBUI_TEXT__("update.file_cancel"), closeDialog),
      picker(__WEBUI_TEXT__("update.file_choose_another"), ota, "btnGlyph btnInvert updPick"),
    ),
  );
}
// This exact image already ran here and the controller went back.
const failedBefore = (file) => {
  const image = R.homeStatusCache()?.rolledBackImage;
  return image && file.imageSha256.startsWith(image)
    ? [text(__WEBUI_TEXT__("update.rolled_back"))]
    : [];
};
const facts = (...pairs) =>
  make(
    "dl",
    { className: "updFacts" },
    ...pairs.flatMap(([name, ...value]) => [
      make("dt", { textContent: name }),
      make("dd", {}, ...value),
    ]),
  );
// High risk: each difference, and a box that starts empty every time. Admin also
// opens it for an image that was left waiting.
export function showRisk(file, reasons, name, install) {
  const has = (...keys) => reasons.some(({ key }) => keys.includes(key)),
    agree = make("input", { type: "checkbox" }),
    go = button(__WEBUI_TEXT__("update.file_install"), install, "btnDanger"),
    ready = readyNote(__WEBUI_TEXT__("update.risk_restart"), go, () => !agree.checked),
    value = (key, part) =>
      key === "machine"
        ? part.replace(/(^|-)(.)/g, (_, dash, letter) => (dash && " ") + letter.toUpperCase())
        : key === "older"
          ? part.split("+")[0]
          : part
            ? R.sub(__WEBUI_TEXT__("update.revision"), [part])
            : __WEBUI_TEXT__("update.no_revision");
  agree.onchange = ready.paintReady;
  show(
    "risk",
    __WEBUI_TEXT__("update.risk_title"),
    make(
      "div",
      { className: "updDanger" },
      make("b", { textContent: __WEBUI_TEXT__("update.risk_high") }),
      make(
        "ul",
        {},
        ...[
          has("machine", "machineRevision") && __WEBUI_TEXT__("update.risk_water"),
          has("older") && __WEBUI_TEXT__("update.risk_settings"),
          __WEBUI_TEXT__("update.risk_worst"),
        ]
          .filter(Boolean)
          .map((textContent) => make("li", { textContent })),
      ),
    ),
    make("h3", { textContent: __WEBUI_TEXT__("update.risk_differences") }),
    ...reasons.map((reason) =>
      make(
        "div",
        { className: "updDiff" },
        make("b", { textContent: reasonTexts(reason.key)[2] }),
        reason.key === "full"
          ? text(__WEBUI_TEXT__("update.full_file_text"))
          : facts(
              [__WEBUI_TEXT__("update.this_file"), value(reason.key, reason.file)],
              [__WEBUI_TEXT__("update.installed"), value(reason.key, reason.installed)],
            ),
      ),
    ),
    ...(name ? [text(name, "updMeta")] : []),
    ...failedBefore(file),
    ready,
    make(
      "p",
      {},
      __WEBUI_TEXT__("update.risk_no_warranty") + " ",
      link(DISCLAIMER_URL, __WEBUI_TEXT__("update.read_the_disclaimer")),
    ),
    make(
      "label",
      { className: "updAgree" },
      agree,
      make("span", { textContent: __WEBUI_TEXT__("update.risk_accept") }),
    ),
    buttons(button(__WEBUI_TEXT__("update.file_cancel"), closeDialog), go),
  );
}
const plainVersion = (file) => file.version.split("+")[0];
function confirmFile(files, file, ota) {
  const again = () => confirmFile(files, file, ota),
    go = button(
      __WEBUI_TEXT__("update.file_install"),
      () => installFile(files, file, ota, again),
      "btnInvert",
    );
  show(
    "confirm",
    R.sub(__WEBUI_TEXT__("update.file_question"), [plainVersion(file)]),
    facts(
      [
        __WEBUI_TEXT__("update.file_name"),
        files[0].name + " ",
        picker(__WEBUI_TEXT__("update.file_change"), ota, "updChange"),
      ],
      [__WEBUI_TEXT__("update.file_made_for"), __WEBUI_TEXT__("update.file_machine")],
      [
        __WEBUI_TEXT__("update.file_you_have"),
        R.sub(__WEBUI_TEXT__("update.version"), [runningVersion()]),
      ],
    ),
    ...failedBefore(file),
    text(__WEBUI_TEXT__("update.file_trust")),
    readyNote(__WEBUI_TEXT__("update.file_what_happens"), go),
    disclaimer(),
    buttons(button(__WEBUI_TEXT__("update.file_cancel"), closeDialog), go),
  );
}
// `again` is the step that asked, and `accepted` what someone took on there.
async function installFile(files, file, ota, again, accepted) {
  let problem = "";
  const stop = button(__WEBUI_TEXT__("update.cancel"), () => {
      flow.cancelled = stop.disabled = true;
      step.textContent = __WEBUI_TEXT__("update.cancelling");
    }),
    flow = {
      accepted,
      cancelled: false,
      say: (words, kind) => {
        if (kind === "error" || kind === "warn") problem = words;
      },
      progress: (percent) => (bar.value = percent),
      installing: () => {
        stop.disabled = true;
        step.textContent = __WEBUI_TEXT__("update.almost_done");
      },
    },
    [step, bar] = showProgress(
      R.sub(__WEBUI_TEXT__("update.file_installing"), [plainVersion(file)]),
      __WEBUI_TEXT__("update.file_keep_open"),
      stop,
    );
  step.textContent = __WEBUI_TEXT__("update.file_sending");
  await ota.install(files, flow);
  const open = dialog.open && page === "progress";
  // The controller isn't running what it was when they chose the file.
  if (flow.mismatch && open) return checkFile(files, ota);
  if (flow.cancelled && ota.status().state !== "staged") problem = "";
  else if (problem && open)
    return showProblem([__WEBUI_TEXT__("update.install_failed_title"), problem], again);
  // Once installed, the restart takes over whatever is open.
  if (open || !(problem || flow.cancelled)) closeDialog();
  if (problem) R.message(problem, "error");
  else if (flow.cancelled) R.message(__WEBUI_TEXT__("update.cancelled"), "ok");
}

function showProgress(title, note, stop) {
  const status = make("p", { id: "updateStep" }),
    bar = make("progress", { className: "otaProgress", max: 100, value: 0 });
  status.setAttribute("role", "status");
  bar.setAttribute("aria-label", __WEBUI_TEXT__("update.progress"));
  show("progress", title, status, bar, text(note), buttons(stop));
  return [status, bar];
}
function paintProgress() {
  const done = latest.expectedBytes > 0 && latest.receivedBytes >= latest.expectedBytes,
    step =
      latest.job === "restarting"
        ? __WEBUI_TEXT__("update.almost_done")
        : cancelling
          ? __WEBUI_TEXT__("update.cancelling")
          : done
            ? __WEBUI_TEXT__("update.checking_file")
            : __WEBUI_TEXT__("update.downloading");
  if (page !== "progress")
    showProgress(
      R.sub(__WEBUI_TEXT__("update.updating_to"), [following?.version || latest.offer?.version]),
      __WEBUI_TEXT__("update.leave_the_paddle"),
      button(__WEBUI_TEXT__("update.cancel"), cancel),
    );
  if ($("updateStep").textContent !== step) $("updateStep").textContent = step;
  dialog.querySelector("progress").value = latest.expectedBytes
    ? (100 * latest.receivedBytes) / latest.expectedBytes
    : 0;
  dialog.querySelector(".btnBar button").disabled = cancelling || latest.job === "restarting";
}

const installing = () => latest?.job === "downloading" || latest?.job === "restarting";
// The controller answers a request with its state, so one paint serves all.
function paint() {
  if (dialog?.open) {
    if (installing()) paintProgress();
    else if (page === "checking" && latest.job === "idle") showOffer();
    $("updateReady")?.paintReady();
  }
  paintAdmin();
}
function showOffer() {
  if (latest.offer && !latest.restartNeeded) return showNews();
  show(
    "current",
    adminState(),
    text(R.sub(__WEBUI_TEXT__("update.you_have"), [runningVersion()])),
    buttons(button(__WEBUI_TEXT__("update.close"), closeDialog)),
  );
}

async function ask(action) {
  clearTimeout(timer);
  take(await R.api(PATH, action && { method: "POST", body: R.body(action) }));
}
function take(next) {
  latest = next;
  clearTimeout(timer);
  if (installing()) following ??= { ...latest.offer, bootId: R.bootId };
  if (latest.job === "restarting") return restart();
  if (following && latest.job === "idle") finish();
  if (latest.job !== "idle") timer = setTimeout(poll, POLL_MS);
  paint();
}
async function poll() {
  const last = latest;
  try {
    await ask();
  } catch {
    // The controller restarts right after its last answer: a silence once the
    // whole image arrived is the restart. Any other one is asked again.
    if (following && last.expectedBytes > 0 && last.receivedBytes >= last.expectedBytes)
      return restart();
    timer = setTimeout(poll, POLL_MS);
  }
}
function restart() {
  const { bootId, build } = following;
  following = null;
  closeDialog();
  R.beginFirmwareRestartWait(bootId, build);
}
// The update ended without a restart.
function finish() {
  const { mine } = following,
    error = latest.installError;
  // Every ending has an error or needs the restart: neither means that the
  // controller restarted between two polls and is the new boot already.
  if (!error && !latest.restartNeeded) return restart();
  following = null;
  if (mine) R.noteFirmwareFlash(null);
  if (cancelling && error === "cancelled") {
    closeDialog();
    R.message(__WEBUI_TEXT__("update.cancelled"), "ok");
  } else {
    const problem = latest.restartNeeded
      ? [__WEBUI_TEXT__("update.restart_title"), __WEBUI_TEXT__("update.restart_text")]
      : problemText(error);
    // With the dialog closed someone may be pulling a shot: one line, no window.
    if (dialog?.open) showProblem(problem);
    else if (mine) R.message(problem[1], "error");
  }
  cancelling = false;
}

// Home's card, Admin's button and Try again.
export async function open() {
  show("checking", __WEBUI_TEXT__("update.checking"));
  try {
    await ask();
  } catch (e) {
    showRequestError(e);
  }
}
export async function check() {
  try {
    await ask({ action: "check" });
  } catch (e) {
    R.message(R.formatCommandError(__WEBUI_TEXT__("update.check_failed"), e), "error");
  }
}
// Admin → Firmware update, each time its section opens.
export const refresh = () => ask().catch(() => {});

function adminState() {
  const have = [runningVersion()];
  if (installing()) return R.sub(__WEBUI_TEXT__("update.updating_to"), [latest.offer?.version]);
  if (latest.job === "checking") return __WEBUI_TEXT__("update.checking");
  if (latest.restartNeeded) return __WEBUI_TEXT__("update.restart_text");
  if (!latest.supported) return R.sub(__WEBUI_TEXT__("update.you_have"), have);
  const problem = {
    no_internet: __WEBUI_TEXT__("update.check_no_internet"),
    server: __WEBUI_TEXT__("update.check_github_busy"),
    no_clock: __WEBUI_TEXT__("update.check_no_clock"),
    no_build: __WEBUI_TEXT__("update.no_build"),
    busy: "",
    "": "",
  }[latest.checkError];
  if (problem !== "") return problem ?? __WEBUI_TEXT__("update.check_failed_later");
  if (latest.offer) return R.sub(__WEBUI_TEXT__("update.available"), [latest.offer.version]);
  if (!latest.checkedAtUtcSec) return R.sub(__WEBUI_TEXT__("update.you_have"), have);
  return latest.runningBeta && !latest.includeBeta
    ? __WEBUI_TEXT__("update.on_a_beta")
    : __WEBUI_TEXT__("update.up_to_date");
}
function checkedText() {
  if (!latest.supported) return __WEBUI_TEXT__("err.online_update_unavailable");
  if (!latest.checkedAtUtcSec) return __WEBUI_TEXT__("update.not_checked");
  const at = new Date(latest.checkedAtUtcSec * 1e3),
    time = { hour: "numeric", minute: "2-digit" };
  return at.toDateString() === new Date().toDateString()
    ? R.sub(__WEBUI_TEXT__("update.checked_today"), [runningVersion(), R.formatDate(at, time)])
    : R.sub(__WEBUI_TEXT__("update.checked_on"), [
        runningVersion(),
        R.formatDate(at, { ...time, day: "numeric", month: "long" }),
      ]);
}
export function paintAdmin() {
  const box = $("updateState");
  if (!box || !latest) return;
  const checking = latest.job === "checking",
    offered = !!latest.offer && !checking && !latest.restartNeeded,
    blocked = blockedReason() && __WEBUI_TEXT__("update.check_after_the_shot");
  box.textContent = adminState();
  $("updateWhen").textContent =
    latest.supported && !installing() && blocked ? blocked : checkedText();
  $("updateOpen").hidden = !(offered || installing());
  $("updateOpen").firstElementChild.textContent = installing()
    ? __WEBUI_TEXT__("update.see_progress")
    : __WEBUI_TEXT__("update.see_whats_new");
  $("updateCheck").hidden = !latest.supported || offered || installing();
  $("updateCheck").disabled = checking || !!blocked || !R.controlsMutable;
}

// Every Home frame, whichever page is open.
export function applyStatus(s) {
  const key = [s.update?.version, s.update?.running, s.update?.beta].join();
  $("updateReady")?.paintReady();
  paintAdmin();
  if (key === seen) return;
  seen = key;
  if (latest?.job === "idle" && (dialog?.open || $("otaPanel")?.open)) refresh();
}
