{
  // Languages beside the built-in one, through the real generator with catalogs
  // made here: everything a new file in src/web/locales must reach, and what a
  // bad one must not touch.
  const assert = require("assert").strict;
  const vm = require("vm");
  const acorn = require("acorn");
  const webUiLocales = require("../../scripts/web_ui_locales.js");
  const build = async (configure, options = {}) => {
    const fixture = makeTestLocales(configure);
    try {
      return await webUi.generate({ webUiLanguage: "", localesDir: fixture.dir, profile: profiles.micra,
        write: false, ...options });
    } finally {
      fixture.clean();
    }
  };
  const textsOf = (file) => {
    const context = vm.createContext({});
    vm.runInContext("obbwLanguage = (build, texts) => (loaded = { build, texts })", context);
    vm.runInContext(file, context);
    return JSON.parse(JSON.stringify(context.loaded));
  };
  const bodies = (built) => built.assets.filter(({ path: at }) => !at.startsWith("/i18n/"))
    .map(({ path: at, raw }) => [at, raw.toString("latin1").replaceAll(built.assetTag, "TAG")]);

  await (async () => {
    // One added file: named by its tag, with its own settings, texts for part of
    // the page and nothing else edited anywhere.
    const own = (text) => (c) => (c["sr-latn"] = localeFixture("sr-latn",
      { [localeKey]: text, "settings.app_language": "Jezik", "push.generic_title": "Šot gotov" },
      { language: "Srpski", settings: { hourCycle: "h12", unitSpace: "", match: ["hr", "bs"], uppercase: false } }));
    const history = "Istorija";
    const english = await build();
    const built = await build(own(history));
    assert.deepEqual(built.assets.slice(webUi.ASSET_PATHS.length).map((a) => [a.path, a.contentType, a.gzip]), [
      ["/i18n/sr-latn.core.js", "application/javascript; charset=utf-8", true],
      ["/i18n/sr-latn.views.js", "application/javascript; charset=utf-8", true],
      ["/i18n/sr-latn.webmanifest", "application/manifest+json", true]]);
    assert.equal(english.assets.length, webUi.ASSET_PATHS.length, "English alone ships no language file");
    const controls = (b) => [/id="appLanguage"/.test(b.partials.settings), /appLanguage/.test(b.modules.settings)];
    assert.deepEqual([controls(english), controls(built)], [[false, false], [true, true]],
      "the language control exists only where there is a choice");
    for (const [file, texts] of Object.entries({ "the launch gate": built.launchJs, "the worker": built.swJs })) {
      assert(texts.includes("sr-latn"), `${file} must know the new language`);
    }
    assert(!/__WEBUI_|\$T\d+_|\$LOCALE_|%T\d+%/.test(
      [built.html, ...built.assets.map(({ raw }) => raw.toString("utf8"))].join("\n")), "no marker may ship");
    const [, file] = built.languageFiles;
    const core = textsOf(file.core), views = textsOf(file.views);
    assert.equal(core.build, built.assetTag);
    assert.deepEqual(core.texts.locale, { locale: "sr-latn", direction: "ltr", hourCycle: "h12", unitSpace: "",
      match: ["hr", "bs"], uppercase: false });
    assert(core.texts.shell.includes(history) && core.texts.sw.includes("Šot gotov") &&
      views.texts.settings.includes("Jezik"), "a text reaches the shell, a view and the notifications");
    assert(core.texts.runtime.includes(localeReference.strings["runtime.connected"]), "a gap is English");
    const manifest = JSON.parse(file.manifest), base = JSON.parse(built.manifest);
    assert.deepEqual([manifest.lang, manifest.id, manifest.start_url], ["sr-latn", base.id, base.start_url],
      "an installed app stays one app in every language");
    assert(manifest.shortcuts.some(({ name }) => name === history));
    for (const attribute of ["dir=rtl", "data-tracking=none", "data-caps=none"]) {
      assert(built.css.includes(`[${attribute}]`), `a catalog's ${attribute} must change the layout`);
    }
    // The same code runs in every language: its lists line up with English ones.
    for (const part of ["core", "views"]) {
      const [a, b] = built.languageFiles.map((language) => textsOf(language[part]).texts);
      assert.deepEqual(Object.keys(a), Object.keys(b));
      for (const name of Object.keys(a)) if (name !== "locale") assert.equal(a[name].length, b[name].length, name);
    }
    // Cached by the asset tag, which changes with any text of any language.
    const changed = await build(own("Arhiva"));
    assert.notEqual(changed.assetTag, built.assetTag);
    assert.deepEqual(bodies(changed), bodies(built), "a translation changes no file but its own");

    // A file beside it that cannot be used, or that holds nothing yet, leaves
    // every other byte alone.
    const beside = (extra) => build((c) => (own(history)(c), extra(c)));
    const broken = await beside((c) => (c.de = '{"schemaVersion":1,'));
    assert.deepEqual(broken.assets.map(({ raw }) => raw), built.assets.map(({ raw }) => raw));
    assert.match(broken.warnings.join("\n"), /de\.json is left out: it is not valid JSON/);
    const empty = await beside((c) => (c.de = localeFixture("de")));
    assert.deepEqual(textsOf(empty.languageFiles[1].core).texts, { ...textsOf(empty.languageFiles[0].core).texts,
      locale: { locale: "de", direction: "ltr" } }, "an empty catalog is English throughout");
    assert.deepEqual(textsOf(empty.languageFiles[2].core).texts, core.texts);

    // One incomplete language asked for alone is built in, with English gaps.
    const alone = await build(own(history), { webUiLanguage: "sr_Latn" });
    assert.equal(alone.assets.length, webUi.ASSET_PATHS.length);
    assert.match(alone.html, /<html [^>]*lang="sr-latn" data-caps="none"/);
    assert(alone.html.includes(history) && alone.html.includes("Presets"));
    assert(!/obbwTexts|\/i18n\//.test(alone.launchJs + alone.swJs + alone.runtimeJs + alone.js));
    await assert.rejects(build((c) => (c.de = "{"), { webUiLanguage: "en,de" }), /de\.json cannot be used/);

    // Text that looks like markup, code, a pattern or one of the generator's
    // own marks stays text in every file that carries it.
    const hostile = `<img src=x onerror=alert(1)> "q" 'a' & &amp; $& $1 \`x\` \${ y } \\ $T1_ </script> \u2028 %T1% $T[0] ¤ {}`;
    const named = await build((c) => (c.de = localeFixture("de", Object.fromEntries(
      Object.entries(localeReference.strings).filter(([, text]) => typeof text === "string" && !/[{|]/.test(text))
        .map(([key]) => [key, hostile.slice(0, 190)]))))).then((b) => [b, b.languageFiles[1]]);
    const [hostileBuild, hostileFile] = named;
    assert.deepEqual(hostileBuild.warnings.filter((line) => /rejected/.test(line)), []);
    const loaded = { ...textsOf(hostileFile.core).texts, ...textsOf(hostileFile.views).texts };
    assert(loaded.shell.includes(hostile) && loaded.runtime.includes(hostile) && loaded.settings.includes(hostile));
    assert.deepEqual(bodies(hostileBuild).map(([at]) => at), bodies(built).map(([at]) => at));
    const markup = ({ code, list }) => {
      const fill = code.match(/const \$M=.*?;(?=import|export|const|let|function)/)[0];
      return new Function("$T", `${fill}return ${code.match(/const markup=(\$M\(.*,\d+\))/)[1]}`)(list);
    };
    const settings = markup({ code: hostileBuild.modules.settings, list: loaded.settings });
    assert(!settings.includes("<img src=x"), "a view's markup holds escaped text");
    assert(settings.includes("&lt;img src=x onerror=alert(1)&gt; &quot;q&quot; &#39;a&#39; &amp; &amp;amp; $&amp; $1"));
    const hostileAlone = await build((c) => (c.de = localeFixture("de", { [localeKey]: hostile })),
      { webUiLanguage: "de" });
    assert(!hostileAlone.html.includes("<img src=x"));
    assert(JSON.parse(hostileAlone.manifest).shortcuts.some(({ name }) => name === hostile));
    // So does the rest of the file: a language's name and its settings.
    const marks = "$LOCALE_ $MARKUP_home_ $T0_ $&";
    const odd = (c) => (c.de = localeFixture("de", {}, { language: marks, settings: { yearPattern: `{0}${marks}{1}` } }));
    for (const oddBuild of [await build(odd), await build(odd, { webUiLanguage: "de" })]) {
      for (const code of [oddBuild.launchJs, oddBuild.swJs, oddBuild.runtimeJs]) acorn.parse(code, { ecmaVersion: "latest", sourceType: "module" });
      assert(oddBuild.languageFiles.length === 1 ? oddBuild.runtimeJs.includes(`{0}${marks}{1}`) : oddBuild.launchJs.includes(marks));
    }

    // Every text on a page comes from the catalog: built in the stand-in
    // language, all words outside its marks are names, addresses or code.
    const fixture = makeTestLocales((c) => (c["en-xa"] = webUiLocales.pseudoCatalog("en-xa")));
    const stray = [];
    const NAMES = /^(?:Open Brew by Weight|E\d\d[A-Z]*(?: WS)?|time\.(?:google|cloudflare)\.com|http:\/\/192\.168\.1\.10:8123\/path)$/;
    const note = (where, text) => {
      const rest = text.replace(/⟦[^⟧]*⟧/g, "").replace(/&[#\w]+;/g, "").trim();
      if (/\p{L}/u.test(rest) && !NAMES.test(rest)) stray.push(`${where}: ${rest}`);
    };
    // What a script may say in English: what other programs read (exports and
    // their notes), messages for the browser's console, selectors and columns.
    const ENGLISH = new Set(["On recipe", "Cup removed", "Stopped in Web UI", "Web UI disconnected", "Auto-stop at 60 s", "Max time",
      "Safety stop", "Unusual weight", "Scale touched", "Stop not confirmed", "Open Brew by Weight", "Channeling detected",
      "Yield vs target: {0} ({1} %)", "Yield estimated: {0}", "Scale lost, stop by {0}", "First drop: {0} s",
      "Cut at {0} · {1} s", "Brew by weight: {0} v{1}, offset {2}", "Shortened by the slow-shot guard",
      "Extended by the fast-shot guard", "Curve truncated", "Exported from Open Brew by Weight {0}",
      "No section for view", "No module for view", "Panel input"]);
    const noteScript = (where, code) => {
      const visit = (node, key) => {
        if (!node || typeof node !== "object") return;
        if (Array.isArray(node)) return node.forEach((item) => visit(item));
        const text = node.type === "TemplateElement" ? node.value.cooked : node.type === "Literal" ? node.value : "";
        if (typeof text === "string" && !key && !text.includes("⟦") && !/\w_\w|[a-z][A-Z]\w* \w*[a-z][A-Z]/.test(text)) {
          const words = text.replace(/<[^>]*>?/g, " ").trim();
          if (/(?:^|[\s(>])[A-Z][a-z]+ [a-zA-Z][a-z]+|[a-z]{2,} [a-z]{2,} [a-z]{2,}/.test(words) && !ENGLISH.has(words)) {
            stray.push(`${where}: ${words}`);
          }
        }
        for (const name in node) if (name !== "type") visit(node[name], node.type === "Property" && name === "key");
      };
      visit(acorn.parse(code, { ecmaVersion: "latest", sourceType: "module" }));
    };
    for (const profile of [profiles.micra, profiles.silvia]) {
      const pseudo = await webUi.generate({ webUiLanguage: "en-xa", localesDir: fixture.dir, profile, write: false });
      for (const [name, code] of Object.entries({ app: pseudo.js, runtime: pseudo.runtimeJs, launch: pseudo.launchJs,
        "ota-image": pseudo.otaImageJs, update: pseudo.updateJs, sw: pseudo.swJs, ...pseudo.modules })) noteScript(`${name}.js`, code);
      for (const [name, html] of Object.entries({ shell: pseudo.html, ...pseudo.partials })) {
        for (const [token] of html.matchAll(/<(?:[^>"]|"[^"]*")*>|[^<]+/g)) {
          if (token[0] !== "<") note(`${name}.html`, token);
          else for (const [, text] of token.matchAll(/\s(?:title|placeholder|aria-label|aria-description|alt|data-label|label)="([^"]*)"/g)) {
            note(`${name}.html`, text);
          }
        }
      }
    }
    fixture.clean();
    assert.deepEqual(stray, [], "a text on the page is missing from en.json: add a key and use {{webui:key}} in HTML or " +
      "__WEBUI_TEXT__(\"key\") in a script (docs/LOCALIZATION.md)");

    // The choice: a saved language, then the browser's in order, by exact tag,
    // then by language and script, then the built-in one.
    const several = await build((c) => {
      own(history)(c);
      c.es = localeFixture("es");
      // Named before Spanish in the list, and claiming it, yet not chosen for it.
      c.ca = localeFixture("ca", {}, { settings: { match: ["es"] } });
      c["pt-br"] = localeFixture("pt-br");
      c["zh-hans"] = localeFixture("zh-hans");
      c.ar = localeFixture("ar", {}, { direction: "rtl" });
      c.no = localeFixture("no", {}, { settings: { match: ["nb", "nn"] } });
    });
    const open = (saved, languages, storage = true) => {
      const written = [], classes = [], link = { href: "/manifest.webmanifest" };
      const context = vm.createContext({ Intl, navigator: { languages }, matchMedia: () => ({ matches: false }),
        sessionStorage: { getItem: () => "1", setItem() {} }, addEventListener() {}, setTimeout() {},
        localStorage: { getItem: (key) => {
          if (!storage) throw new Error("blocked");
          return key === "obbwLanguage" ? saved : null;
        } },
        document: { documentElement: { classList: { add: (name) => classes.push(name), remove() {} }, dataset: {}, style: {} },
          addEventListener() {}, querySelector: () => link, write: (html) => written.push(html) } });
      vm.runInContext(several.launchJs, context);
      assert.equal(written.length, context.obbwLanguages.tag === "en" ? 0 : 1, "English asks for no file");
      return { tag: context.obbwLanguages.tag, written, link, classes, context };
    };
    for (const [saved, languages, tag] of [
      [null, ["en-US"], "en"], [null, ["es-CL", "en"], "es"], [null, ["fr-CA", "es", "en"], "es"],
      [null, ["en", "es"], "en"], [null, ["fr", "de"], "en"], [null, [], "en"], [null, undefined, "en"],
      [null, ["zh-CN"], "zh-hans"], [null, ["zh-TW", "es"], "es"], [null, ["zh-Hant-HK"], "en"],
      [null, ["pt-PT"], "pt-br"], [null, ["sr-Cyrl", "es"], "es"], [null, ["sr-Latn-RS"], "sr-latn"],
      [null, ["hr"], "sr-latn"], [null, ["nn-NO"], "no"], [null, ["es-MX"], "es"], [null, ["not a tag", "ar-EG"], "ar"],
      ["es", ["en"], "es"], ["en", ["es"], "en"], ["", ["es"], "es"],
      // A language saved under another firmware, and storage holding nonsense.
      ["fr", ["es"], "es"], ["fr", ["it"], "en"], ["<script>", ["es"], "es"], ["__proto__", ["en"], "en"],
    ]) assert.equal(open(saved, languages).tag, tag, JSON.stringify([saved, languages]));
    assert.equal(open(null, ["es"], false).tag, "es", "blocked storage follows the browser");
    const spanish = open("es", ["en"]);
    assert.deepEqual(spanish.written,
      [`<script defer src="/i18n/es.core.js?v=${several.assetTag}"></script>`]);
    assert.equal(spanish.link.href, `/i18n/es.webmanifest?v=${several.assetTag}`);
    const { context } = spanish;
    vm.runInContext(several.languageFiles.find(({ tag }) => tag === "es").core.replace(several.assetTag, "otherone"), context);
    assert.equal(context.obbwTexts, undefined, "a file from another build is dropped");
    for (const part of ["core", "views"]) {
      vm.runInContext(several.languageFiles.find(({ tag }) => tag === "es")[part], context);
    }
    assert(context.obbwTexts.runtime && context.obbwTexts.settings, "the two files add up");

    // A language that does not arrive is asked for once more. The page loads
    // again only when it then arrived, and never twice in a row.
    {
      const source = rawRuntimeJs.slice(rawRuntimeJs.indexOf("function applyLanguage("),
        rawRuntimeJs.indexOf("// The texts of every view but Home")).replaceAll("export ", "");
      const load = async ({ arrives, unsaved = false, kept = {} }) => {
        let reloads = 0;
        const asked = [], root = { dataset: {} };
        new Function("document", "locale", "sessionStorage", "fetch", "hasUnsavedEdits", "location", "ASSET_TAG",
          "caches", `globalThis.obbwLanguages = {tag: "es"};${source};applyLanguage();delete globalThis.obbwLanguages;`)(
          { documentElement: root }, { locale: "en", direction: "ltr" },
          { getItem: (key) => kept[key] ?? null, setItem: (key, value) => (kept[key] = value), removeItem: (key) => delete kept[key] },
          async (url, { cache }) => {
            asked.push(`${cache} ${url}`);
            return { ok: arrives !== "error", text: async () => (arrives === "cut" ? 'obbwLanguage("t",{"a' : 'obbwLanguage("t",{})') };
          }, () => unsaved, { reload: () => reloads++ }, "t");
        await new Promise((done) => setTimeout(done, 5));
        return { reloads, asked, kept, root };
      };
      for (const arrives of ["error", "cut"]) {
        const page = await load({ arrives });
        assert.deepEqual([page.reloads, page.asked, page.kept], [0, ["reload /i18n/es.core.js?v=t"], {}]);
      }
      assert.equal((await load({ arrives: "whole", unsaved: true })).reloads, 0, "a retry never drops an edit");
      const first = await load({ arrives: "whole" });
      assert.deepEqual([first.reloads, first.root.lang, first.root.dir], [1, "en", "ltr"]);
      const second = await load({ arrives: "whole", kept: first.kept });
      assert.deepEqual([second.reloads, second.asked, second.kept], [0, [], {}], "no reload loop");
    }

    // The worker keeps the page's language and no other; a notification speaks
    // it, and the built-in one whenever its file cannot be had.
    const worker = async ({ language, reach = true, immutable = true }) => {
      const handlers = {}, shown = [], asked = [], stores = { "push-state": new Map() };
      if (language) stores["push-state"].set("/language", JSON.stringify(language));
      const files = new Map(built.assets.map(({ path: at, raw }) => [`${at}?v=${built.assetTag}`, raw.toString("utf8")]));
      const reply = (text) => ({ ok: true, text: async () => text, json: async () => JSON.parse(text),
        clone: () => reply(text), headers: { get: () => (immutable ? "public, immutable" : "no-store") } });
      const fetch = async (request) => {
        const url = request.url ? request.url.replace("https://brew", "") : request;
        asked.push(url);
        if (!reach || !files.has(url)) throw new TypeError("offline");
        return reply(files.get(url));
      };
      const keyOf = (request) => (request.url || request).replace("https://brew", "");
      const open = (name) => {
        const store = (stores[name] ??= new Map());
        return { match: async (key) => (store.has(keyOf(key)) ? reply(store.get(keyOf(key))) : undefined),
          put: async (key, response) => void store.set(keyOf(key), await response.text()),
          add: async (key) => void store.set(keyOf(key),
            keyOf(key) === "/" ? "shell" : await (await fetch(key)).text()) };
      };
      const context = vm.createContext({ URL, JSON, Number, Object, Date, Math, Intl, Response, AbortSignal,
        Request: class { constructor(url) { this.url = url; } },
        location: { origin: "https://brew" }, fetch,
        caches: { open: async (name) => open(name), keys: async () => Object.keys(stores),
          delete: async (name) => delete stores[name],
          match: async (key) => {
            for (const name of Object.keys(stores)) {
              const hit = await open(name).match(key);
              if (hit) return hit;
            }
            return undefined;
          } },
        self: { addEventListener: (type, handler) => (handlers[type] = handler), skipWaiting: async () => {},
          clients: { claim: async () => {} },
          registration: { showNotification: async (title, options) => shown.push({ title, ...options }),
            pushManager: { getSubscription: async () => null } } } });
      vm.runInContext(built.swJs, context);
      const run = async (type, event) => {
        const waits = [];
        let answer;
        handlers[type]({ waitUntil: (work) => waits.push(work), respondWith: (work) => (answer = work), ...event });
        await answer?.catch(() => {});
        await Promise.all(waits);
        return answer;
      };
      return { run, shown, asked, stores,
        kept: () => Object.entries(stores).filter(([name]) => name !== "push-state").flatMap(([, store]) => [...store.keys()])
          .filter((key) => key.startsWith("/i18n/")) };
    };
    const paths = Object.values(webUi.languagePaths("sr-latn")).map((at) => `${at}?v=${built.assetTag}`);
    const request = (at) => ({ request: { method: "GET", mode: "no-cors", url: `https://brew${at}` } });
    const push = { data: { json: () => ({ topic: "shot_result", event: "shot", bootId: 1, id: 1, data: {} }) } };
    {
      const page = await worker({ language: "en" });
      await page.run("install");
      assert.deepEqual(page.kept(), [], "an English page downloads no other language");
      await page.run("fetch", request(paths[0]));
      assert.deepEqual(page.kept(), [paths[0]], "a language the page asks for stays for offline use");
      const asked = page.asked.length;
      await page.run("fetch", request(paths[0]));
      assert.equal(page.asked.length, asked, "and is asked for once");
      await page.run("push", push);
      assert.notEqual(page.shown[0].title, "Šot gotov");
    }
    {
      const page = await worker({ language: "sr-latn" });
      await page.run("install");
      assert.deepEqual(page.kept(), paths);
      await page.run("push", push);
      assert.equal(page.shown[0].title, "Šot gotov");
    }
    const other = await worker({ language: "sr-latn", immutable: false });
    await other.run("fetch", request(paths[0]));
    assert.deepEqual(other.kept(), [], "only an answer the controller names as this build's is kept");
    for (const language of ["sr-latn", "xx", "__proto__", { a: 1 }]) {
      const page = await worker({ language, reach: false });
      await page.run("push", push);
      assert.equal(page.shown[0].title, localeReference.strings["push.generic_title"],
        "a notification is always shown, in the built-in language at worst");
    }
  })();

  // The command's report, and how it brings a file up to date.
  withLocales((c) => {
    c.es = localeFixture("es", { [localeKey]: "Historial", "gone.key": "x", "shell.settings": "a|b" },
      { basis: { [localeKey]: "00000000" } });
    c.fr = "nope";
  }, ({ localesDir }) => {
    const read = () => webUiLocale.readLocales({ localesDir });
    const total = Object.keys(localeReference.strings).length;
    assert.deepEqual(webUiLocales.summary(read()).map((line) => line.replace(/: it is.*/, "")), [
      `en: ${total} texts, the reference`,
      `es (Test es): 1 of ${total} translated; ${total - 2} missing, 1 outdated, 1 rejected, 1 obsolete`,
      "fr: cannot be used, left out of builds"]);
    const details = webUiLocales.detail(read(), "es").join("\n");
    assert.match(details, /1 outdated .*\n {2}shell\n {4}shell\.history: "History"/);
    assert.match(details, /shell\.settings: "Settings" {2}-> must not contain "\|"/);
    assert.match(details, /1 obsolete .*\n {2}gone\n {4}gone\.key$/);
    assert.throws(() => webUiLocales.detail(read(), "de"), /there is no de\.json; create it with --sync de/);
    const file = webUiLocales.sync("es", { localesDir });
    const synced = JSON.parse(fs.readFileSync(file, "utf8"));
    assert.deepEqual(Object.keys(synced.strings), Object.keys(localeReference.strings));
    assert.equal(synced.strings["shell.settings"], "a|b", "a text that needs fixing is not thrown away");
    assert.deepEqual(synced.strings[localePlural], { one: "", many: "", other: "" }, "the forms of the language");
    assert.equal(synced.basis[localeKey], "00000000", "an outdated text stays outdated until it is reviewed");
    webUiLocales.sync("es", { localesDir, reviewed: true });
    assert.deepEqual(read().others[0].outdated, []);
    const bytes = fs.readFileSync(file, "utf8");
    webUiLocales.sync("es", { localesDir });
    assert.equal(fs.readFileSync(file, "utf8"), bytes, "syncing again changes nothing");
    webUiLocales.sync("he", { localesDir });
    assert.equal(JSON.parse(fs.readFileSync(path.join(localesDir, "he.json"), "utf8")).direction, "rtl");
    assert.deepEqual(read().others.find(({ tag }) => tag === "he").rejected, []);
  });
  for (const tag of Object.keys(webUiLocales.PSEUDO)) withLocales((c) => (c[tag] = webUiLocales.pseudoCatalog(tag)), (options) => {
    const [entry] = webUiLocale.readLocales(options).others;
    assert.deepEqual([entry.unusable, entry.missing, entry.rejected], [undefined, [], []], "the stand-in languages are valid");
  });
}
