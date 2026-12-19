"use strict";
// Precaches the whole frontend so it opens instantly, even while the
// controller is unreachable, wherever browsers allow service workers (HTTPS,
// e.g. behind a reverse proxy). Only the shell and the ?v= assets are served
// from the cache; API, ui-stream, and OTA requests are never intercepted.
// The bytes name the firmware release and asset tag, so every update installs
// a new worker that replaces the old cache.
const CACHE = "obbw-__FW_RELEASE__.__FW_ASSET_TAG__";
// Every path rootHandler answers with the same shell (app.js ROUTES).
const SHELL_PATHS = __SHELL_PATHS__;
const ASSETS = __SW_ASSETS__.map((path) => path + "?v=__FW_ASSET_TAG__");
// The languages besides the built-in one. Only the one in use is kept for
// offline, from the install or from the page that asks for it.
const LANGUAGES = __LANGUAGE_CHOICE__ ? __WEBUI_LANGUAGES__.slice(1).map((l) => l.tag) : [];
const languageFiles = (tag) =>
  ["core.js", "views.js", "webmanifest"].map((file) => `/i18n/${tag}.${file}?v=__FW_ASSET_TAG__`);
// The page's language when it has files of its own (runtime.js noteLanguage).
async function pageLanguage() {
  const noted = await (await caches.open(PUSH_STATE)).match("/language"),
    tag = await noted?.json();
  return LANGUAGES.includes(tag) ? tag : null;
}

self.addEventListener("install", (event) => {
  // One request at a time spares the controller's few sockets; the HTTP cache
  // may still hold the previous release's shell, so that one revalidates.
  event.waitUntil(
    caches
      .open(CACHE)
      .then(async (cache) => {
        await cache.add(new Request("/", { cache: "no-cache" }));
        for (const url of ASSETS) await cache.add(url);
        const tag = __LANGUAGE_CHOICE__ && (await pageLanguage());
        if (tag) for (const url of languageFiles(tag)) await cache.add(url);
      })
      .then(() => self.skipWaiting()),
  );
});

self.addEventListener("activate", (event) => {
  event.waitUntil(
    caches
      .keys()
      .then((keys) =>
        Promise.all(
          keys
            .filter((key) => key.startsWith("obbw-") && key !== CACHE)
            .map((key) => caches.delete(key)),
        ),
      )
      .then(() => self.clients.claim()),
  );
});

self.addEventListener("fetch", (event) => {
  const request = event.request;
  const url = new URL(request.url);
  if (request.method !== "GET" || url.origin !== location.origin) return;
  // ?fw= is the page asking the controller for its new shell after an update.
  const shell =
    request.mode === "navigate" &&
    SHELL_PATHS.includes(url.pathname) &&
    !url.searchParams.has("fw");
  const path = url.pathname + url.search,
    language = __LANGUAGE_CHOICE__ && LANGUAGES.some((tag) => languageFiles(tag).includes(path));
  if (!shell && !language && !ASSETS.includes(path)) return;
  event.respondWith(
    caches.match(shell ? "/" : request).then(
      (hit) =>
        hit ||
        fetch(request).then((response) => {
          // Immutable is the controller saying that these are this build's bytes;
          // another build's, or its redirect, must not stay under this name.
          if (
            language &&
            response.ok &&
            response.headers.get("Cache-Control")?.includes("immutable")
          ) {
            const copy = response.clone();
            event.waitUntil(caches.open(CACHE).then((cache) => cache.put(request, copy)));
          }
          return response;
        }),
    ),
  );
});

// Notifications: the companion delivers an event unread, so its wording and its
// tap target are this firmware's. A push always shows something, since Safari
// can revoke the permission of one that shows nothing.
const PUSH_STATE = "push-state"; // Not "obbw-": it outlives a release's cache.
// One-decimal figures as a language writes them, like runtime.js num().
const figuresOf = ({ intl, locale, numbering = "latn" }) =>
  new Intl.NumberFormat(intl || locale, {
    numberingSystem: numbering,
    minimumFractionDigits: 1,
    maximumFractionDigits: 1,
    useGrouping: false,
  });
const builtInLocale = __WEBUI_LOCALE__;
let figures = figuresOf(builtInLocale);
// Notifications speak the page's language; the built-in one is the last resort.
async function loadTexts() {
  const tag = await pageLanguage();
  let file = null;
  if (tag) {
    const [url] = languageFiles(tag),
      response =
        (await caches.match(url)) || (await fetch(url, { signal: AbortSignal.timeout(4000) })),
      body = await response.text(),
      head = 'obbwLanguage("__FW_ASSET_TAG__",';
    if (!body.startsWith(head)) return; // Another build's: its list does not fit.
    file = JSON.parse(body.slice(head.length, -1));
  }
  figures = figuresOf(file?.locale || builtInLocale);
  __WEBUI_USE_TEXTS__(file?.sw);
}
function pushNotification(message) {
  // Home's card says what to do about the machine, so a tap opens Home.
  const terms = message?.topic === "la_marzocco_policy";
  if ((terms || message?.topic === "la_marzocco_standby") && message.d?.v === 1) {
    const title = terms ? __WEBUI_TEXT__("push.terms_title") : __WEBUI_TEXT__("push.standby_title");
    return {
      title: message.d.test ? __WEBUI_TEXT__("push.title_test").replace("{0}", () => title) : title,
      options: {
        body: terms ? __WEBUI_TEXT__("push.terms_body") : __WEBUI_TEXT__("push.standby_body"),
        data: { url: "/" },
        ...(typeof message.key === "string" && { tag: message.key }),
      },
    };
  }
  const shot = message?.topic === "shot_result" && message.d?.v === 1 ? message.d : null;
  if (!Number.isFinite(shot?.s))
    return {
      title: __WEBUI_TEXT__("push.generic_title"),
      options: { body: __WEBUI_TEXT__("push.generic_body") },
    };
  const titles = {
      on_recipe: __WEBUI_TEXT__("push.title_on_recipe"),
      fast: __WEBUI_TEXT__("push.title_fast"),
      slow: __WEBUI_TEXT__("push.title_slow"),
    },
    title = (
      Object.hasOwn(titles, shot.r) ? titles[shot.r] : __WEBUI_TEXT__("push.title_shot")
    ).replace("{0}", () => figures.format(shot.s)),
    grams = Number.isFinite(shot.g) ? figures.format(shot.g) : null,
    body =
      grams === null
        ? __WEBUI_TEXT__("push.no_yield")
        : (shot.w === "e"
            ? __WEBUI_TEXT__("push.estimated_yield")
            : __WEBUI_TEXT__("push.yield")
          ).replace("{0}", () => grams),
    target =
      shot.id > 0 &&
      Number.isInteger(shot.id) &&
      Number.isInteger(shot.b) &&
      Number.isInteger(shot.e)
        ? `/stats?shot=${shot.id}&boot=${shot.b}&end=${shot.e}`
        : "/stats";
  return {
    title: shot.test ? __WEBUI_TEXT__("push.title_test").replace("{0}", () => title) : title,
    options: {
      body,
      data: { url: target },
      ...(typeof message.key === "string" && { tag: message.key }),
      ...(shot.at > 0 && { timestamp: shot.at * 1000 }),
    },
  };
}
const pushRemember = async (name, value) =>
  (await caches.open(PUSH_STATE)).put(name, new Response(JSON.stringify(value)));
// The receipt: posted now, or by the page on its next open away from home.
async function pushReceipt(message) {
  const receipt = { at: Date.now(), key: message?.key, mid: message?.mid };
  await pushRemember("/received", receipt);
  const subscription = await self.registration.pushManager.getSubscription();
  const reply = await fetch("/__companion/push/ack", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ ...receipt, endpoint: subscription?.endpoint }),
  });
  if (reply.ok) await pushRemember("/received", { ...receipt, acked: true });
}
self.addEventListener("push", (event) => {
  let message = null;
  try {
    message = event.data?.json();
  } catch {
    // An unreadable message still shows the generic notification.
  }
  const show = () => {
    const { title, options } = pushNotification(message);
    return self.registration.showNotification(title, options);
  };
  event.waitUntil(
    (__LANGUAGE_CHOICE__
      ? loadTexts()
          .catch(() => {})
          .then(show)
      : show()
    ).then(() => pushReceipt(message).catch(() => {})),
  );
});
self.addEventListener("notificationclick", (event) => {
  event.notification.close();
  const url = event.notification.data?.url || "/stats";
  event.waitUntil(
    (async () => {
      await pushRemember("/tapped", { at: Date.now() }).catch(() => {});
      const [open] = await self.clients.matchAll({ type: "window" });
      try {
        await (await open.focus()).navigate(url);
      } catch {
        await self.clients.openWindow(url);
      }
    })(),
  );
});
// A browser that replaced its subscription: the holder of the old endpoint moves it.
self.addEventListener("pushsubscriptionchange", (event) => {
  const old = event.oldSubscription,
    applicationServerKey = old?.options?.applicationServerKey;
  if (!applicationServerKey) return;
  event.waitUntil(
    (async () => {
      const subscription =
        event.newSubscription ||
        (await self.registration.pushManager.subscribe({
          userVisibleOnly: true,
          applicationServerKey,
        }));
      const saved = await (await caches.open(PUSH_STATE)).match("/topics");
      await fetch("/__companion/push/subscribe", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          subscription,
          topics: (await saved?.json()) ?? ["shot_result"],
          label: "",
          old: old.endpoint,
        }),
      });
    })().catch(() => {}),
  );
});
