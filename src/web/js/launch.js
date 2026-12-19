// The language this page speaks, decided before anything else loads: the one
// saved in Settings → This device, else the first of the browser's languages
// that this image carries, else the one built into the assets. A language other
// than that one adds its texts as a deferred script, which browsers run ahead of
// the app's modules; when it fails to load, the page is simply the built-in one.
if (__LANGUAGE_CHOICE__) {
  const all = __WEBUI_LANGUAGES__,
    find = (tag) => {
      try {
        const { language, script } = new Intl.Locale(tag).maximize();
        return (
          all.find((l) => l.match.includes(tag.toLowerCase())) ||
          all.find((l) => l.match.includes(language + "-" + script))
        );
      } catch {
        return null;
      }
    },
    choose = (saved) =>
      [saved, ...(navigator.languages || [])].reduce((found, tag) => found || find(tag), null) ||
      all[0];
  let saved = "";
  try {
    saved = localStorage.getItem("obbwLanguage") || "";
  } catch {
    // Storage blocked: the browser's languages decide.
  }
  const { tag } = choose(saved);
  // Each language file calls this; one from another build is dropped.
  globalThis.obbwLanguage = (build, texts) => {
    if (build === "__FW_ASSET_TAG__")
      globalThis.obbwTexts = Object.assign(globalThis.obbwTexts || {}, texts);
  };
  globalThis.obbwLanguages = { all, saved, choose, tag };
  if (tag !== all[0].tag) {
    document.documentElement.classList.add("languageLoading");
    document.querySelector('link[rel="manifest"]').href =
      `/i18n/${tag}.webmanifest?v=__FW_ASSET_TAG__`;
    document.write(`<script defer src="/i18n/${tag}.core.js?v=__FW_ASSET_TAG__"></` + "script>");
  }
}
// Launch intro gate. Loaded blocking in <head> (precached by sw.js) so the
// decision lands before the first paint: the installed app plays the intro
// once per fresh launch when Settings → This device turns it on. Browser tabs,
// reloads, back/forward and reduced motion keep the plain loading screen.
// It also stops pinch zoom on phones and tablets, where iOS ignores the
// viewport's user-scalable=no; desktops (fine pointers) keep their zoom.
if (matchMedia("(pointer: coarse)").matches)
  for (const type of ["gesturestart", "gesturechange"])
    document.addEventListener(type, (e) => e.preventDefault());
(() => {
  const root = document.documentElement;
  try {
    const first = !sessionStorage.getItem("obbwLaunched");
    sessionStorage.setItem("obbwLaunched", "1");
    if (
      !first ||
      !(matchMedia("(display-mode: standalone)").matches || navigator.standalone) ||
      matchMedia("(prefers-reduced-motion: reduce)").matches ||
      performance.getEntriesByType("navigation")[0]?.type !== "navigate" ||
      localStorage.getItem("obbwAppSplash") !== "1"
    )
      return;
  } catch {
    return;
  }
  root.classList.add("launchIntro");
  // The exit waits for the page and for the third droplet, whose landing
  // (3.504 s into the intro, read off its endless droplet loop) becomes the
  // start of the rush, so the rise never pauses. A tap skips at once, and the
  // cap keeps an unreachable controller from hiding behind the splash.
  const MIN_MS = 3504,
    CAP_MS = 8000;
  let gone = false;
  const go = () => {
    if (gone) return;
    gone = true;
    root.classList.add("introGo");
    setTimeout(() => root.classList.remove("launchIntro", "introGo"), 450);
  };
  document.addEventListener(
    "obbwpageready",
    () => {
      const at = document.querySelector(".launchBead.hold")?.getAnimations()[0]?.currentTime;
      setTimeout(go, Math.max(0, MIN_MS - (at ?? MIN_MS)));
    },
    { once: true },
  );
  setTimeout(go, CAP_MS);
  addEventListener(
    "pointerdown",
    (e) => {
      if (gone || !e.target.closest?.("#launchIntro")) return;
      e.preventDefault();
      e.stopPropagation();
      go();
    },
    true,
  );
})();
