const localeAssert = require('assert').strict;
const localeReference = require('../web/locales/en.json');
const localeTestRoot = path.resolve(sketchDir, '..', 'temp');
let localeTestSequence = 0;

// A folder of catalogs of its own: English, and whatever `configure` adds as
// an object or as the raw bytes of a file.
function makeTestLocales(configure) {
  fs.mkdirSync(localeTestRoot, {recursive: true});
  const dir = path.join(
      localeTestRoot, `webui-localization-${process.pid}-${++localeTestSequence}`);
  fs.mkdirSync(dir);
  const catalogs = {en: structuredClone(localeReference)};
  if (configure) configure(catalogs);
  for (const [name, catalog] of Object.entries(catalogs)) {
    fs.writeFileSync(path.join(dir, `${name}.json`),
        typeof catalog === 'string' || Buffer.isBuffer(catalog) ? catalog : JSON.stringify(catalog));
  }
  return {dir, clean: () => fs.rmSync(dir, {recursive: true, force: true})};
}
const withLocales = (configure, use) => {
  const fixture = makeTestLocales(configure);
  try {
    return use({localesDir: fixture.dir});
  } finally {
    fixture.clean();
  }
};
// A translation's frame; its texts are the caller's.
const localeFixture = (locale, strings = {}, more = {}) =>
  ({schemaVersion: 1, locale, language: `Test ${locale}`, direction: 'ltr', ...more, strings});
const localeKey = 'shell.history';
const localePlural = 'history.day_shots';

// A build's languages: every usable catalog by default, or the ones asked for;
// the first is the text built into the assets, English whenever it is there.
for (const language of ['../en', '/en', 'en/../../x', '', 'en--us', 'e', 'english']) {
  localeAssert.throws(() => webUiLocale.normalizeLanguageCode(language),
      /language code is empty|invalid language code/);
}
withLocales((c) => {
  c.es = localeFixture('es', {[localeKey]: 'Historial'});
  c.ar = localeFixture('ar', {}, {direction: 'rtl'});
  c.fr = '{';
}, (options) => {
  const tags = (selection) => webUiLocale.selectLanguages(selection, options).languages.map((l) => l.locale);
  localeAssert.deepEqual(tags(), ['en', 'ar', 'es']);
  localeAssert.deepEqual(tags('every'), ['en', 'ar', 'es']);
  localeAssert.deepEqual(tags('EN'), ['en']);
  localeAssert.deepEqual(tags('En_us'), ['en'], 'a region without a catalog uses its language');
  localeAssert.deepEqual(tags('es'), ['es'], 'one incomplete language alone is a valid build');
  localeAssert.deepEqual(tags('es_CL, en,es'), ['en', 'es']);
  localeAssert.deepEqual(tags('ar,es'), ['ar', 'es']);
  localeAssert.throws(() => tags('de'), /no catalog for de; there is en, ar, es/);
  localeAssert.throws(() => tags('es,fr'), /fr\.json cannot be used: it is not valid JSON.*locales --detail fr/);
  const {warnings} = webUiLocale.selectLanguages(undefined, options);
  const total = Object.keys(localeReference.strings).length;
  localeAssert.equal(warnings.length, 3);
  localeAssert.match(warnings[0], new RegExp(`^ar: ${total} missing; English fills every gap\\. Details: \\./scripts/dev locales --detail ar$`));
  localeAssert.match(warnings[1], new RegExp(`^es: ${total - 1} missing;`));
  localeAssert.match(warnings[2], /^fr\.json is left out: it is not valid JSON/);
});

// Mistakes in English are the project's own and always fail.
for (const [change, pattern] of [
  [(en) => { en.schemaVersion = 2; }, /schemaVersion must be 1/],
  [(en) => { en.locale = 'fr'; }, /locale must match the file name, "en"/],
  [(en) => { en.direction = 'down'; }, /direction must be "ltr" or "rtl"/],
  [(en) => { en.settings = {clock: 24}; }, /unknown setting "clock"; the settings are intl, numbering, hourCycle, .*uppercase/],
  [(en) => { en.settings = {hourCycle: 'h24'}; }, /setting hourCycle must be "h12" or "h23"/],
  [(en) => { en.strings[localeKey] = 7; }, /must contain a string or plural forms/],
  [(en) => { en.strings.Bad = 'bad'; }, /invalid string key/],
  [(en) => { en.strings[localeKey] = '· {0} ·'; }, /has no words to translate/],
  [(en) => { en.strings[localeKey] = ' of '; }, /starts or ends with a space; write the whole sentence/],
  [(en) => { en.strings[localePlural] = {one: '{0} shot'}; }, /needs the plural form "other"/],
  [(en) => { en.strings[localePlural] = {few: 'a', other: 'b'}; }, /plural form "few"; English uses one, other/],
  [(en) => { en.strings = {'b.b': 'b', 'a.a': 'a'}; }, /strings keys must be sorted/],
  [(en) => { en.notes = {'no.such': 'note'}; }, /note for the unknown key no\.such/],
]) withLocales((c) => change(c.en), (options) => localeAssert.throws(() => webUiLocale.loadEnglish(options), pattern));

// Any other catalog is untrusted: whatever a file holds, English and the
// languages beside it resolve to the same texts, a bad entry alone falls back
// to English, and a file that cannot be used is left out with its reason.
{
  const good = localeFixture('es', {[localeKey]: 'Historial'});
  const resolve = (files) => withLocales((c) => Object.assign(c, {es: good}, files), (options) => {
    const {others} = webUiLocale.readLocales(options);
    const {languages} = webUiLocale.selectLanguages(undefined, options);
    localeAssert.deepEqual(languages[0].strings, localeReference.strings);
    localeAssert.equal(languages.find((l) => l.locale === 'es').strings[localeKey], 'Historial');
    for (const {strings} of languages) {
      localeAssert.deepEqual(Object.keys(strings), Object.keys(localeReference.strings), 'no gap reaches a build');
    }
    return others;
  });
  const unusable = (name, content, pattern) => {
    const entry = resolve({[name]: content}).find(({tag}) => tag === name);
    localeAssert.match(entry.unusable || 'it was used', pattern, name);
    localeAssert.doesNotMatch(entry.unusable, /\p{Cc}/u, 'a reason is one printable line');
  };
  const frame = (more) => localeFixture('de', {}, more);
  unusable('de', '', /not valid JSON/);
  unusable('de', '{"schemaVersion":1,"strings":{"shell.his', /not valid JSON/);
  unusable('de', Buffer.from([0xff, 0xfe, 0x00, 0x7b]), /not valid JSON/);
  unusable('de', '\u0000\u0007', /not valid JSON/);
  for (const value of ['[]', 'null', '"text"', '7']) unusable('de', value, /one JSON object/);
  unusable('de', frame({schemaVersion: 9}), /schemaVersion must be 1/);
  unusable('de', {...frame(), locale: 'fr'}, /locale must match the file name, "de"/);
  unusable('de', {...frame(), strings: []}, /strings must be an object/);
  unusable('de', '{"schemaVersion":1,"locale":"de","language":"D","direction":"ltr","settings":{"__proto__":1},"strings":{}}',
      /unknown setting "__proto__"/);
  for (const language of ['', 7, 'x'.repeat(41), 'a\u202Eb', '\uD800']) unusable('de', frame({language}), /language must be/);
  unusable('de', frame({direction: 'up'}), /direction must be/);
  for (const [settings, pattern] of [
    [[], /settings must be an object/], [{intl: 'no such tag'}, /setting intl must be a language tag/],
    [{numbering: 'roman'}, /setting numbering must be/], [{hourCycle: 24}, /setting hourCycle must be/],
    [{yearPattern: '{0}'}, /setting yearPattern must be/], [{unitSpace: '--'}, /setting unitSpace must be/],
    [{match: 'de-at'}, /setting match must be/], [{match: ['$&']}, /setting match must be/],
    [{letterSpacing: 'no'}, /setting letterSpacing must be true or false/], [{toString: 1}, /unknown setting "toString"/],
  ]) unusable('de', frame({settings}), pattern);
  for (const name of ['DE', 'de_at', 'x', 'i18n-notes-file-2']) {
    unusable(name, {...frame(), locale: name}, /file name must be a lowercase language tag|locale must match/);
  }
  localeAssert.match(resolve({he: localeFixture('he'), iw: localeFixture('iw')}).find(({tag}) => tag === 'iw').unusable,
      /same language as he\.json/);

  // Entries: [English key, what the file holds, why it is not used].
  const placeholder = 'runtime.day_at', variants = 'diagnostic.push_yes_no';
  localeAssert.equal(localeReference.strings[placeholder], '{0} at {1}');
  for (const [key, text, reason] of [
    [localeKey, 7, /must be a text/], [localeKey, null, /must be a text/], [localeKey, ['a'], /must be a text/],
    [localeKey, {other: 'a'}, /must be a text/], [localePlural, 'disparos', /must hold plural forms/],
    [localePlural, {one: '{0} tiro'}, /needs the plural form "other"/],
    [localePlural, {few: '{0}', other: '{0} tiros'}, /plural form "few"; this language uses one, many, other/],
    [localePlural, {one: 5, other: '{0} tiros'}, /empty or invalid form "one"/],
    [localePlural, {other: 'tiros'}, /must keep the placeholders \{0\}/],
    [placeholder, '{0}', /must keep the placeholders \{0\} \{1\}/], [placeholder, '{0} {1} {2}', /must keep the placeholders/],
    [placeholder, '{0} {__proto__}', /must keep the placeholders/],
    [variants, 'Sí', /must keep its 2 variants/], [variants, 'Sí|No|Tal vez', /must keep its 2 variants/],
    [variants, 'Sí|', /must keep its 2 variants/], [localeKey, 'a|b', /must not contain "\|"/],
    [localeKey, 'a\uD800b', /broken characters/], [localeKey, 'a\u0000b', /control characters/],
    [localeKey, 'a\u202Eb', /override text direction/], [localeKey, 'a\u2067b', /override text direction/],
    [localeKey, 'x'.repeat(5000), /far longer than the English text/],
  ]) {
    const entry = resolve({es: localeFixture('es', {[localeKey]: 'Historial', 'shell.settings': 'Ajustes'}),
      de: localeFixture('de', {'shell.settings': 'Einstellungen', [key]: text},
          {settings: {intl: 'es'}})}).find(({tag}) => tag === 'de');
    localeAssert.deepEqual(entry.rejected.map((item) => item.key), [key], `${key}: ${JSON.stringify(text)}`.slice(0, 80));
    localeAssert.match(entry.rejected[0].reason, reason);
    localeAssert.deepEqual(entry.catalog.strings[key], localeReference.strings[key], 'the bad entry is English');
    localeAssert.equal(entry.catalog.strings['shell.settings'], 'Einstellungen', 'the good ones beside it stay');
  }
  // What a careful translator may write: marks for right-to-left text, balanced
  // isolates, a spelled-out singular, only the forms the language has.
  const fine = resolve({ar: localeFixture('ar', {[localeKey]: '\u200Fالسجل \u2068SCA\u2069',
    [localePlural]: {one: 'طلقة', two: 'طلقتان', other: '{0} طلقة'}}, {direction: 'rtl'})}).find(({tag}) => tag === 'ar');
  localeAssert.deepEqual(fine.rejected, []);
  // A byte order mark, Windows line ends, spaces around a text, duplicate keys
  // (the last one counts) and keys that name object internals are harmless.
  const odd = resolve({de: '\uFEFF' + JSON.stringify(localeFixture('de')).replace('"strings":{}',
      `"strings":{\r\n"__proto__":"x",\r\n"constructor":"y","${localeKey}":"A","${localeKey}":" Verlauf "}`)})
      .find(({tag}) => tag === 'de');
  localeAssert.equal(odd.catalog.strings[localeKey], 'Verlauf');
  localeAssert.deepEqual(odd.obsolete, ['__proto__', 'constructor']);
  localeAssert.equal({}.x, undefined);
  // An empty text is not translated yet; an outdated one is used and reported.
  const english = localeReference.strings[localeKey];
  const stale = resolve({de: localeFixture('de', {[localeKey]: 'Verlauf', 'shell.settings': '', 'gone.key': 'weg'},
      {basis: {[localeKey]: webUiLocale.basisOf('Older English'), 'shell.admin': 7}})}).find(({tag}) => tag === 'de');
  localeAssert.deepEqual([stale.outdated, stale.obsolete, stale.rejected, stale.missing.includes('shell.settings')],
      [[localeKey], ['gone.key'], [], true]);
  localeAssert.equal(stale.catalog.strings[localeKey], 'Verlauf');
  const fresh = resolve({de: localeFixture('de', {[localeKey]: 'Verlauf'},
      {basis: {[localeKey]: webUiLocale.basisOf(english)}})}).find(({tag}) => tag === 'de');
  localeAssert.deepEqual(fresh.outdated, []);
}

// Each place a text can take in the sources escapes it for that place.
{
  const value = `A & < > " ' café\n\\`;
  const sources = [
    {file: 'text.html', type: 'html', content: `<p>{{webui:${localeKey}}}</p>`},
    {file: 'attr.html', type: 'html', content: `<i title="{{webui:${localeKey}}}"></i>`},
    {file: 'value.js', type: 'js', content: `const translated=[__WEBUI_TEXT__("${localeKey}"),` +
      `__WEBUI_HTML__("${localeKey}"),__WEBUI_LOCALE__]`},
    {file: 'meta.html', type: 'html',
      content: '<html lang="{{webui-meta:locale}}"{{webui-meta:language-attributes}}>'},
    {file: 'm.webmanifest', type: 'json', content: `{"name":"{{webui:${localeKey}}}","lang":"{{webui-meta:locale}}"}`},
  ];
  const options = {allowUnused: true, profile: profiles.micra};
  withLocales((c) => {
    c.en.strings[localeKey] = value;
    c.ar = localeFixture('ar', {[localeKey]: 'السجل'},
        {direction: 'rtl', settings: {letterSpacing: false, uppercase: false}});
  }, ({localesDir}) => {
    const first = webUiLocale.renderSources(sources, {...options, language: 'EN', localesDir});
    localeAssert.deepEqual(first.sources, webUiLocale.renderSources(sources, {...options, language: 'en', localesDir}).sources);
    localeAssert.deepEqual(first.usedKeys, [localeKey]);
    localeAssert.deepEqual(first.sources.map(({content}) => content).filter((content) => /^<[pih]/.test(content)), [
      '<p>A &amp; &lt; &gt; &quot; &#39; café\n\\</p>', '<i title="A &amp; &lt; &gt; &quot; &#39; café\n\\"></i>',
      '<html lang="en">']);
    localeAssert.deepEqual(new Function(`${first.sources[2].content};return translated`)(),
        [value, `A &#38; &#60; &#62; &#34; ' café\n\\`, {locale: 'en', direction: 'ltr', ...localeReference.settings}]);
    localeAssert.equal(JSON.parse(first.sources[4].content[0]).name, value);
    const arabic = webUiLocale.renderSources(sources, {...options, language: 'ar', localesDir}).sources;
    localeAssert.equal(arabic[3].content, '<html lang="ar" dir="rtl" data-tracking="none" data-caps="none">');
    localeAssert.deepEqual(JSON.parse(arabic[4].content[0]), {name: 'السجل', lang: 'ar'});
  });
  const refuse = (source, pattern, more = options) =>
    localeAssert.throws(() => webUiLocale.renderSources([source], {language: 'en', ...more}), pattern);
  refuse({file: 'bad.html', type: 'html', content: `<a href="{{webui:${localeKey}}}">x</a>`},
      /complete allowed quoted HTML attribute value/);
  refuse({file: 'bad.js', type: 'js', content: 'const x=__WEBUI_TEXT__(key)'}, /unresolved or invalid localization marker/);
  refuse({file: 'bad.css', type: 'css', content: 'x{content:"{{webui:shell.history}}"}'}, /invalid localization marker/);
  refuse({file: 'bad.js', type: 'js', content: 'const x=__WEBUI_TEXT__("no.such")'}, /no text for no\.such; add it to .*en\.json/);
  refuse({file: 'bad.html', type: 'html', content: `<p>{{webui:${localePlural}}}</p>`}, /plural forms, which only scripts/);
  refuse({file: 'bad.html', type: 'html', content: '<p>{{webui:runtime.day_at}}</p>'}, /placeholders or variants, which only scripts/);
  refuse({file: 'unused.html', type: 'html', content: `<p>{{webui:${localeKey}}}</p>`}, /en\.json has the unused key/,
      {profile: profiles.micra});
  withLocales((c) => { c.en.strings['zzzz.extra_test'] = 'extra'; }, ({localesDir}) =>
    localeAssert.throws(() => webUiLocale.renderSources(webUiLocale.projectSources(),
        {language: 'en', localesDir, profile: profiles.micra}), /unused key zzzz\.extra_test; delete it/));
}

// Catalog text is data: inside a string that holds markup, a script must ask
// for the escaped form, so no translation can act as HTML.
{
  const acorn = require('acorn');
  const TAG = /<\/?[a-z]/i;
  const children = (node) => Object.values(node).flatMap((value) => Array.isArray(value)
    ? value.filter((item) => item && typeof item.type === 'string')
    : value && typeof value.type === 'string' ? [value] : []);
  const holdsMarkup = (node) => node.type === 'TemplateLiteral'
    ? node.quasis.some((quasi) => TAG.test(quasi.value.cooked))
    : node.type === 'BinaryExpression' && node.operator === '+' && [node.left, node.right].some((side) =>
      holdsMarkup(side) || (side.type === 'Literal' && TAG.test(side.value)));
  const unescaped = (source) => {
    const found = [];
    (function visit(node, inMarkup) {
      const callee = node.type === 'CallExpression' && (node.callee.name || node.callee.property?.name);
      if (callee === 'escHtml' || callee === 'label') return;  // a graph's label() escapes its text
      if (callee === '__WEBUI_TEXT__' && inMarkup) found.push(node.arguments[0].value);
      for (const child of children(node)) visit(child, inMarkup || holdsMarkup(node));
    })(acorn.parse(source, {ecmaVersion: 'latest', sourceType: 'module'}), false);
    return found;
  };
  localeAssert.deepEqual(unescaped('x=`<b>${sub(__WEBUI_TEXT__("a.b"),[1])}</b>`;y="<i>"+(c?__WEBUI_HTML__("a.c"):' +
      'R.escHtml(__WEBUI_TEXT__("a.d")))+"</i>";z=`${__WEBUI_TEXT__("a.e")} < 3`'), ['a.b']);
  for (const {file, type, content} of webUiLocale.projectSources()) {
    if (type === 'js') localeAssert.deepEqual(unescaped(content), [],
        `${file}: inside markup use __WEBUI_HTML__("key"), or escHtml() around the text`);
    if (type === 'js') localeAssert.doesNotMatch(content, /\.replace(?:All)?\(\s*"\{\w+\}",(?!\s*\(\) =>)/,
        `${file}: fill a text with sub(), or a () => value replacement: "$&" in a value is not a pattern`);
  }
}
