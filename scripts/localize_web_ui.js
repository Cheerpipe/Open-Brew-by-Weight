#!/usr/bin/env node
'use strict';

const crypto = require('crypto');
const fs = require('fs');
const path = require('path');
const {execFileSync} = require('child_process');

const repoRoot = path.resolve(__dirname, '..');
const defaultLocalesDir = path.join(repoRoot, 'src', 'web', 'locales');
const KEY_RE = /^[a-z0-9_]+(?:\.[a-z0-9_]+)+$/;
const LANGUAGE_RE = /^[a-z]{2,3}(?:-[a-z0-9]{2,8})*$/;
const HTML_MARKER_RE = /\{\{webui:([a-z0-9_.]+)\}\}/g;
const META_MARKER_RE =
    /\{\{webui-meta:(locale|language-attributes|development-class|machine-type-class)\}\}/g;
const MACHINE_ICON_MARKER = '{{webui-meta:machine-icon}}';
// __WEBUI_TEXT__ is plain text; __WEBUI_HTML__ the same text escaped for markup.
const JS_MARKER_RE = /__WEBUI_(TEXT|HTML)__\(\s*"([a-z0-9_.]+)"\s*,?\s*\)/g;
const JS_LOCALE_MARKER = '__WEBUI_LOCALE__';

function fail(message) {
  throw new Error(`Web UI localization: ${message}`);
}

function normalizeLanguageCode(input) {
  if (typeof input !== 'string' || !input.trim()) fail('language code is empty');
  const normalized = input.trim().replace(/_/g, '-').toLowerCase();
  if (!LANGUAGE_RE.test(normalized)) {
    fail(`invalid language code ${JSON.stringify(input)}`);
  }
  return normalized;
}

function readJson(file) {
  try {
    return JSON.parse(fs.readFileSync(file, 'utf8').replace(/^\uFEFF/, ''));
  } catch (error) {
    fail(`cannot read ${file}: ${error.message}`);
  }
}

const isObject = (value) => value !== null && typeof value === 'object' && !Array.isArray(value);

function isLanguageTag(value) {
  try {
    return typeof value === 'string' && Intl.getCanonicalLocales(value).length === 1;
  } catch {
    return false;
  }
}

const boolean = [(value) => typeof value === 'boolean', 'true or false'];
// What a catalog may state about its language beyond its texts, each optional:
// docs/TRANSLATING.md#settings explains their effect and defaults.
const SETTINGS = {
  intl: [isLanguageTag, 'a language tag such as "pt-BR"'],
  numbering: [(value) => Intl.supportedValuesOf('numberingSystem').includes(value),
    'a numbering system that Intl knows, such as "latn"'],
  hourCycle: [(value) => ['h12', 'h23'].includes(value), '"h12" or "h23"'],
  yearPattern: [(value) => typeof value === 'string' && placeholders(value).join() === '0,1' &&
      !brokenText(value), 'a pattern with {0} for the month and day and {1} for the year'],
  unitSpace: [(value) => typeof value === 'string' && /^\s?$/.test(value) && !/[\n\r]/.test(value),
    'one space or nothing'],
  match: [(value) => Array.isArray(value) && value.every(isLanguageTag), 'a list of language tags'],
  letterSpacing: boolean,
  uppercase: boolean,
};

// The placeholders of a text, sorted: {0}, {1}… and the machine's names.
function placeholders(text) {
  return [...new Set([...text.matchAll(/\{([\w-]+)\}/g)].map((match) => match[1]))].sort();
}

// Why a text cannot be shown safely whatever it says, or "". Invisible marks
// that a right-to-left language needs are fine; overrides that can reorder the
// text around them are not.
function brokenText(text) {
  if (!text.isWellFormed() || text.includes('\uFFFD')) return 'has broken characters';
  if (/(?!\n)\p{Cc}/u.test(text)) return 'has control characters';
  if (/[\u202A-\u202E]/.test(text) ||
      (text.match(/[\u2066-\u2068]/g) || []).length !== (text.match(/\u2069/g) || []).length) {
    return 'has characters that override text direction';
  }
  return '';
}

// The plural categories a language uses; all of them when Intl does not know it.
function pluralCategories(tag) {
  return Intl.PluralRules.supportedLocalesOf(tag).length
    ? new Intl.PluralRules(tag).resolvedOptions().pluralCategories
    : ['zero', 'one', 'two', 'few', 'many', 'other'];
}

// What makes a catalog unusable as a whole, or "": its own description.
function metadataProblem(catalog, tag) {
  if (!isObject(catalog)) return 'the file must hold one JSON object';
  if (catalog.schemaVersion !== 1) return 'schemaVersion must be 1';
  if (!LANGUAGE_RE.test(tag) || !isLanguageTag(tag)) {
    return 'the file name must be a lowercase language tag, such as pt-br.json';
  }
  if (catalog.locale !== tag) return `locale must match the file name, ${JSON.stringify(tag)}`;
  if (typeof catalog.language !== 'string' || !catalog.language.trim() || catalog.language.length > 40 ||
      brokenText(catalog.language)) {
    return "language must be the language's own name, up to 40 characters";
  }
  if (catalog.direction !== 'ltr' && catalog.direction !== 'rtl') return 'direction must be "ltr" or "rtl"';
  if (catalog.settings !== undefined) {
    if (!isObject(catalog.settings)) return 'settings must be an object';
    for (const [name, value] of Object.entries(catalog.settings)) {
      if (!Object.hasOwn(SETTINGS, name)) {
        return `unknown setting ${JSON.stringify(name)}; the settings are ${Object.keys(SETTINGS).join(', ')}`;
      }
      const [valid, expected] = SETTINGS[name];
      if (!valid(value)) return `setting ${name} must be ${expected}`;
    }
  }
  if (!isObject(catalog.strings)) return 'strings must be an object';
  return '';
}

// English is the reference every other catalog is read against: complete,
// tidy, and any mistake in it fails the build.
function loadEnglish({localesDir = defaultLocalesDir} = {}) {
  const file = path.join(localesDir, 'en.json');
  if (!fs.existsSync(file)) fail(`missing reference catalog ${file}`);
  const catalog = readJson(file);
  const problem = metadataProblem(catalog, 'en');
  if (problem) fail(`${file}: ${problem}`);
  const keys = Object.keys(catalog.strings);
  const categories = pluralCategories('en');
  for (const key of keys) {
    const text = catalog.strings[key];
    if (!KEY_RE.test(key)) fail(`${file}: invalid string key ${JSON.stringify(key)}`);
    if (typeof text !== 'string' && !isObject(text)) fail(`${file}: ${key} must contain a string or plural forms`);
    if (isObject(text) && !Object.hasOwn(text, 'other')) fail(`${file}: ${key} needs the plural form "other"`);
    for (const [category, form] of typeof text === 'string' ? [['other', text]] : Object.entries(text)) {
      if (!categories.includes(category)) fail(`${file}: ${key} has the plural form "${category}"; English uses ${categories.join(', ')}`);
      if (typeof form !== 'string') fail(`${file}: ${key} must contain a string`);
      // Glyphs, numbers and punctuation are not translatable: keep them in the source.
      if (!/\p{L}/u.test(form)) fail(`${file}: ${key} has no words to translate`);
      if (form !== form.trim()) {
        fail(`${file}: ${key} starts or ends with a space; write the whole sentence with {0} placeholders`);
      }
      if (brokenText(form)) fail(`${file}: ${key} ${brokenText(form)}`);
    }
  }
  if (keys.join() !== [...keys].sort().join()) fail(`${file}: strings keys must be sorted`);
  for (const key of Object.keys(catalog.notes ?? {})) {
    if (!Object.hasOwn(catalog.strings, key)) fail(`${file}: note for the unknown key ${key}`);
  }
  return catalog;
}

// The fingerprint of an English text that a translation records as its basis.
const basisOf = (text) =>
  crypto.createHash('sha256').update(JSON.stringify(text)).digest('hex').slice(0, 8);

// The plural forms somebody wrote: an empty one is left for later.
const writtenForms = (text) => Object.fromEntries(Object.entries(text).filter(([, form]) => form !== ''));

// Why a translation cannot stand in for the English text, or "" when it can.
// An empty text is simply not translated yet (undefined).
function translationProblem(text, english, categories) {
  if (typeof english !== typeof text || (text !== null && Array.isArray(text)) || text === null) {
    return typeof english === 'string' ? 'must be a text'
      : 'must hold plural forms, such as {"other": "…"}';
  }
  const forms = typeof text === 'string' ? {other: text} : writtenForms(text);
  const source = typeof english === 'string' ? english : english.other;
  if (!Object.hasOwn(forms, 'other')) return 'needs the plural form "other"';
  for (const [category, form] of Object.entries(forms)) {
    if (typeof text !== 'string' && !categories.includes(category)) {
      return `has the plural form ${JSON.stringify(category)}; this language uses ${categories.join(', ')}`;
    }
    if (typeof form !== 'string' || !form.trim()) return `has an empty or invalid form ${JSON.stringify(category)}`;
    if (brokenText(form)) return brokenText(form);
    // A translation rarely doubles the English length, and a short label can
    // triple; this only stops a text that no screen could hold.
    if (form.length > 200 + 4 * source.length) return 'is far longer than the English text';
    const wanted = placeholders(source), found = placeholders(form);
    // A form for one exact count may spell the number out: "a shot".
    if (found.some((name) => !wanted.includes(name)) ||
        wanted.some((name) => !found.includes(name) && !(name === '0' && category !== 'other'))) {
      return `must keep the placeholders ${wanted.map((name) => `{${name}}`).join(' ') || '(none)'}`;
    }
    const variants = source.split('|');
    const own = form.split('|');
    if (own.length !== variants.length || own.some((variant, i) => !variant.trim() !== !variants[i].trim())) {
      return variants.length === 1 ? 'must not contain "|"'
        : `must keep its ${variants.length} variants separated by "|"`;
    }
  }
  return '';
}

// One catalog read against English, whatever the file holds: every English key
// gets a usable text, and the lists say which ones are still English and why.
// Nothing here throws; a file that cannot be used at all carries its `unusable`
// reason instead.
function resolveCatalog(file, english) {
  const tag = path.basename(file, '.json');
  let catalog;
  try {
    catalog = JSON.parse(fs.readFileSync(file, 'utf8').replace(/^\uFEFF/, ''));
  } catch (error) {
    return {tag, unusable: `it is not valid JSON (${error.message.replace(/\P{L}+/gu, ' ').trim().slice(0, 80)})`};
  }
  const unusable = metadataProblem(catalog, tag);
  if (unusable) return {tag, unusable};
  const categories = pluralCategories(catalog.settings?.intl || tag);
  const basis = isObject(catalog.basis) ? catalog.basis : {};
  const strings = {}, missing = [], outdated = [], rejected = [];
  for (const [key, source] of Object.entries(english.strings)) {
    const text = Object.hasOwn(catalog.strings, key) ? catalog.strings[key] : '';
    strings[key] = source;
    if (text === '' || (isObject(text) && !Object.keys(writtenForms(text)).length)) {
      missing.push(key);
      continue;
    }
    const reason = translationProblem(text, source, categories);
    if (reason) {
      rejected.push({key, reason});
      continue;
    }
    strings[key] = typeof text === 'string' ? text.trim()
      : eachForm(writtenForms(text), (form) => form.trim());
    if (Object.hasOwn(basis, key) && basis[key] !== basisOf(source)) outdated.push(key);
  }
  return {tag, catalog: {...catalog, strings}, missing, outdated, rejected,
    obsolete: Object.keys(catalog.strings).filter((key) => !Object.hasOwn(english.strings, key))};
}

// Every catalog in the folder: English, then the others read against it.
function readLocales(options = {}) {
  const localesDir = options.localesDir || defaultLocalesDir;
  const english = loadEnglish({localesDir});
  const canonical = new Map([['en', 'en.json']]);
  const others = fs.readdirSync(localesDir).filter((name) => name.endsWith('.json') && name !== 'en.json').sort()
      .map((name) => {
        const entry = resolveCatalog(path.join(localesDir, name), english);
        if (entry.unusable) return entry;
        const [same] = Intl.getCanonicalLocales(entry.tag);
        if (canonical.has(same)) return {tag: entry.tag, unusable: `it is the same language as ${canonical.get(same)}`};
        canonical.set(same, name);
        return entry;
      });
  return {english, others};
}

const EVERY_LANGUAGE = 'every';
const LOCALES_COMMAND = './scripts/dev locales --detail';

// The languages of one build. Without a selection, or with "every", that is
// English and every usable catalog; a selection names them, and English is then
// left out unless it is named. The first one is the text built into the assets, English when it
// is there. Warnings are one line per language.
function selectLanguages(selection, options = {}) {
  const {english, others} = readLocales(options);
  const usable = new Map([['en', english],
    ...others.filter((entry) => !entry.unusable).map((entry) => [entry.tag, entry.catalog])]);
  const requested = !selection || selection === EVERY_LANGUAGE ? []
    : String(selection).split(',').map((code) => {
        const wanted = normalizeLanguageCode(code);
        const tag = usable.has(wanted) || others.some((entry) => entry.tag === wanted) ? wanted : wanted.split('-')[0];
        const broken = others.find((entry) => entry.tag === tag && entry.unusable);
        if (broken) fail(`${tag}.json cannot be used: ${broken.unusable}; see ${LOCALES_COMMAND} ${tag}`);
        if (!usable.has(tag)) {
          fail(`no catalog for ${wanted}; there is ${[...usable.keys()].join(', ')}`);
        }
        return tag;
      });
  const tags = requested.length ? [...new Set(requested)] : [...usable.keys()];
  if (tags.includes('en')) tags.sort((a, b) => (b === 'en') - (a === 'en'));
  const warnings = others.flatMap((entry) => {
    if (entry.unusable) return requested.length ? [] : [`${entry.tag}.json is left out: ${entry.unusable}`];
    const counts = ['missing', 'outdated', 'rejected', 'obsolete'].filter((list) => entry[list].length)
        .map((list) => `${entry[list].length} ${list}`);
    return tags.includes(entry.tag) && counts.length
      ? [`${entry.tag}: ${counts.join(', ')}; English fills every gap. Details: ${LOCALES_COMMAND} ${entry.tag}`] : [];
  });
  return {languages: tags.map((tag) => usable.get(tag)), warnings, english};
}

// Every render is for one build: the resolved hardware and machine profiles
// that scripts/resolve_build_profiles.py writes to build-profile.json.
function requireProfile(profile) {
  if (!profile || typeof profile.machine_type !== 'string' || !profile.machine ||
      !Array.isArray(profile.machine.machine_icon)) {
    fail('a resolved build profile (scripts/resolve_build_profiles.py) is required');
  }
  return profile;
}

// Web UI tooling renders real pairs: the resolver's --print output, once per
// pair and process.
const resolvedProfiles = new Map();
function resolvedProfile(hardware, machine) {
  if (!hardware || !machine) fail('resolvedProfile needs a hardware and a machine profile');
  const key = `${hardware}--${machine}`;
  if (!resolvedProfiles.has(key)) {
    resolvedProfiles.set(key, JSON.parse(execFileSync('python3', [
      path.join(repoRoot, 'scripts', 'resolve_build_profiles.py'), '--print',
      '--hardware', hardware, '--machine', machine], {encoding: 'utf8'})));
  }
  return resolvedProfiles.get(key);
}

// Every buildable pair: each machine profile with each hardware it lists.
function compatiblePairs() {
  const dir = path.join(repoRoot, 'config', 'machines');
  return fs.readdirSync(dir).filter((name) => name.endsWith('.json')).sort().flatMap((name) =>
    readJson(path.join(dir, name)).hardware.map((hardware) => [hardware, path.basename(name, '.json')]));
}

// Copy names the machine a build is for: {machine} is the machine profile's
// model, {machine-short} its everyday name (the model when it gives none) and
// {machine-brand} its maker.
function nameMachine(text, {machine}) {
  return text.replaceAll('{machine}', machine.model)
      .replaceAll('{machine-short}', machine.short_model || machine.model)
      .replaceAll('{machine-brand}', machine.brand);
}

function htmlEscape(value) {
  return value.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;').replace(/'/g, '&#39;');
}

function jsLiteral(value) {
  return JSON.stringify(value).replace(/\u2028/g, '\\u2028').replace(/\u2029/g, '\\u2029');
}

function assertHtmlContext(source, marker, offset, meta) {
  const inTag = source.lastIndexOf('<', offset) > source.lastIndexOf('>', offset);
  if (!inTag) {
    if (meta) fail('metadata marker is only valid in a quoted HTML attribute');
    return;
  }
  const start = source.lastIndexOf('<', offset);
  const end = source.indexOf('>', offset);
  const tag = source.slice(start, end < 0 ? source.length : end + 1);
  const escaped = marker.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
  const attrs = meta ? '(?:lang|dir)' : '(?:title|placeholder|aria-label|alt|data-label)';
  if (!new RegExp(`\\b${attrs}=(['"])${escaped}\\1`).test(tag)) {
    fail(`marker ${marker} is not a complete allowed quoted HTML attribute value`);
  }
}

// The machine profile's glyph: flat SVG shape elements, one single-key object
// each, that the resolver validated. Escaping keeps even a hand-built profile
// from injecting markup.
function machineGlyph({machine}) {
  return machine.machine_icon.map((element) => Object.entries(element).map(([tag, attributes]) =>
    `<${htmlEscape(tag)}${Object.entries(attributes).map(([name, value]) =>
      ` ${htmlEscape(name)}="${htmlEscape(String(value))}"`).join('')}/>`).join('')).join('');
}

function renderHtml(source, file, state) {
  // The machine profile's own glyph bakes in before marker rendering, into
  // every place that shows it (Home's machine heading and Equipment row,
  // Diagnostics' machine group, Settings' preset Machine group).
  let rendered = source.split(MACHINE_ICON_MARKER).join(state.machineGlyph);
  rendered = rendered.replace(HTML_MARKER_RE, (marker, key, offset) => {
    assertHtmlContext(rendered, marker, offset, false);
    return putText(file, key, htmlEscape, state, (slot) => `%T${slot}%`, (text) => text);
  });
  rendered = rendered.replace(META_MARKER_RE, (marker, name, offset) => {
    if (name === 'language-attributes') {
      const inTag = rendered.lastIndexOf('<', offset) > rendered.lastIndexOf('>', offset);
      if (!inTag) fail(`${file}: ${marker} must be inside the html start tag`);
      // The attributes that runtime.js applyLanguage() sets for a chosen language.
      const {direction, settings} = state.languages[0];
      return (direction === 'rtl' ? ' dir="rtl"' : '') +
          (settings?.letterSpacing === false ? ' data-tracking="none"' : '') +
          (settings?.uppercase === false ? ' data-caps="none"' : '');
    }
    // Static build-mode marker, resolved from the render options rather than
    // the locale catalog: a development Web UI only ships in a build whose
    // generator ran with developmentMode enabled.
    if (name === 'development-class') {
      const inTag = rendered.lastIndexOf('<', offset) > rendered.lastIndexOf('>', offset);
      if (!inTag) fail(`${file}: ${marker} must be inside the html start tag`);
      return state.options.developmentMode === true ? 'devBuild' : '';
    }
    // Static build-mode marker for the compiled machine type; lets CSS and
    // contracts select on the type without any runtime status round-trip.
    if (name === 'machine-type-class') {
      const inTag = rendered.lastIndexOf('<', offset) > rendered.lastIndexOf('>', offset);
      if (!inTag) fail(`${file}: ${marker} must be inside the html start tag`);
      const classByType = {paddle: 'paddleBuild', momentary: 'momentaryBuild',
        momentary_reed: 'momentaryBuild reedBuild'};
      return classByType[state.profile.machine_type];
    }
    assertHtmlContext(rendered, marker, offset, true);
    return state.languages[0].locale;
  });
  return rendered;
}

// The escapes of runtime.js's escHtml, for text that a script puts in markup.
const markupEscape = (text) => text.replace(/[&<>"]/g, (char) => `&#${char.charCodeAt(0)};`);
const eachForm = (text, change) => typeof text === 'string' ? change(text)
  : Object.fromEntries(Object.entries(text).map(([category, form]) => [category, change(form)]));

// The text of `key` at one place of a source: written there (`put`), or as a
// numbered slot that gen_web_ui.js fills from the language the page loaded.
function putText(file, key, escape, state, slot, put) {
  if (!Object.hasOwn(state.english.strings, key)) {
    fail(`${file}: no text for ${key}; add it to src/web/locales/en.json`);
  }
  state.used.add(key);
  const values = state.languages.map(({strings}) =>
    eachForm(strings[key], (form) => escape(nameMachine(form, state.profile))));
  if (!file.endsWith('.js')) {
    const text = state.english.strings[key];
    if (typeof text !== 'string') fail(`${file}: ${key} has plural forms, which only scripts can choose`);
    if (/\{\d\}|\|/.test(text)) fail(`${file}: ${key} has placeholders or variants, which only scripts can fill`);
  }
  return state.slots ? slot(state.slots.push(values) - 1) : put(values[0]);
}

// What a script needs to know about a language besides its texts.
const localeFacts = ({locale, direction, settings}) => ({locale, direction, ...settings});

function renderJavaScript(source, file, state) {
  return source.replace(JS_MARKER_RE, (_marker, kind, key) =>
    putText(file, key, kind === 'TEXT' ? (text) => text : markupEscape, state, (slot) => `$T${slot}_`, jsLiteral))
      .replace(JS_LOCALE_MARKER, () => state.slots ? '$LOCALE_' : jsLiteral(localeFacts(state.languages[0])));
}

// The manifest, once per language: nothing in it is chosen in the browser.
function renderJson(source, file, state) {
  return state.languages.map((language) => source
      .replace(HTML_MARKER_RE, (_marker, key) =>
        jsLiteral(putText(file, key, (text) => text, {...state, languages: [language], slots: null}, null,
            (text) => text)).slice(1, -1))
      .replace('{{webui-meta:locale}}', language.locale)
      .replace('{{webui-meta:direction}}', language.direction));
}

function assertNoMarkers(source, file) {
  if (/\{\{webui(?:-meta)?:|__WEBUI_(?:TEXT|HTML|LOCALE)__/.test(source)) {
    fail(`${file}: unresolved or invalid localization marker`);
  }
}

// Renders sources in one language, the first that `language` selects, or with
// `slots` in every one of them: each text becomes a numbered slot that holds
// its values in the order of the returned languages.
function renderSources(sources, options = {}) {
  const profile = requireProfile(options.profile);
  const {languages, warnings, english} = selectLanguages(options.language, options);
  const state = {languages, english, used: new Set(), options, profile,
    slots: options.slots ? [] : null, machineGlyph: machineGlyph(profile)};
  const rendered = sources.map((source) => {
    let content;
    if (source.type === 'html') content = renderHtml(source.content, source.file, state);
    else if (source.type === 'js') content = renderJavaScript(source.content, source.file, state);
    else if (source.type === 'css') content = source.content;
    else if (source.type === 'json') content = renderJson(source.content, source.file, state);
    else fail(`${source.file}: unknown source type ${source.type}`);
    assertNoMarkers(String(content), source.file);
    return {...source, content};
  });
  if (!options.allowUnused) {
    for (const key of Object.keys(english.strings)) {
      if (!state.used.has(key)) fail(`en.json has the unused key ${key}; delete it`);
    }
  }
  return {languages, warnings, sources: rendered, slots: state.slots, usedKeys: [...state.used].sort()};
}

// The ordered CSS layer list is the cascade contract for the assembled
// /app.css: tokens, shell, shared components, views, global. gen_web_ui.js
// concatenates these in order and fails when src/web/css holds more or
// fewer files, and src/web/AGENTS.md records the placement rules.
const CSS_SOURCES = [
  'tokens.css', 'shell.css',
  'components/fields.css',
  'views/settings.css', 'views/home.css', 'views/admin.css', 'views/live.css',
  'views/diagnostic.css', 'views/stats.css',
  'components/bars.css', 'components/toolbars.css', 'components/sheet.css', 'components/update.css',
  'views/history.css', 'components/menus.css', 'views/trace.css', 'views/preset.css',
  'global.css', 'views/setup.css',
];

function projectSources() {
  const webDir = path.join(repoRoot, 'src', 'web');
  const files = [
    ['html/shell.html', 'html'], ['html/home.html', 'html'],
    ['html/stats.html', 'html'], ['html/history.html', 'html'],
    ['html/diagnostic.html', 'html'],
    ['html/settings.html', 'html'], ['html/admin.html', 'html'],
    ['html/setup.html', 'html'],
    ...CSS_SOURCES.map((name) => [`css/${name}`, 'css']),
    ['app.js', 'js'], ['sw.js', 'js'], ['js/runtime.js', 'js'],
    ['js/ota-image.js', 'js'], ['js/update.js', 'js'], ['js/home.js', 'js'], ['js/stats.js', 'js'],
    ['js/history.js', 'js'], ['js/records.js', 'js'],
    ['js/diagnostic.js', 'js'], ['js/settings.js', 'js'], ['js/admin.js', 'js'],
    ['js/setup.js', 'js'], ['manifest.webmanifest', 'json'],
  ];
  return files.map(([name, type]) => ({file: `src/web/${name}`, type,
    content: fs.readFileSync(path.join(webDir, name), 'utf8')}));
}

function parseCli(argv) {
  let language;
  let profile;
  let check = false;
  for (let i = 0; i < argv.length; i++) {
    const arg = argv[i];
    if (arg === '--check') check = true;
    else if (arg === '--webui-language' || arg === '--build-profile') {
      if (++i >= argv.length) fail(`${arg} requires a value`);
      if (arg === '--build-profile') profile = readJson(argv[i]);
      else language = argv[i];
    } else if (arg.startsWith('--webui-language=')) language = arg.slice(17);
    else fail(`unknown argument ${JSON.stringify(arg)}`);
  }
  if (!check) fail('only --check mode is supported');
  return {profile, language: language || process.env.OPENBREWBYWEIGHT_WEBUI_LANGUAGE};
}

module.exports = {SETTINGS, normalizeLanguageCode, loadEnglish, readLocales, selectLanguages, basisOf, pluralCategories,
  localeFacts, jsLiteral, renderSources, projectSources, resolvedProfile, compatiblePairs, readJson,
  defaultLocalesDir, CSS_SOURCES};

if (require.main === module) {
  try {
    const options = parseCli(process.argv.slice(2));
    const result = renderSources(projectSources(), options);
    for (const warning of result.warnings) console.error(`warning: ${warning}`);
    console.log(`Web UI languages ${result.languages.map(({locale}) => locale).join(', ')}; ` +
      `${result.usedKeys.length} strings checked.`);
  } catch (error) {
    console.error(error.message);
    process.exitCode = 1;
  }
}
