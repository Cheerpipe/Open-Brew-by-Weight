// What people type and read works in every script and language.
{
  const assert = require('assert').strict;
  // The runtime's own code in another language: its texts and its settings.
  const inLanguage = (locale, strings, markers, names, scope = {}) => new Function(
      ...Object.keys(scope), '__WEBUI_TEXT__', '__WEBUI_LOCALE__',
      formattingIn(rawRuntimeJs) + markers.map((marker) => blockAt(rawRuntimeJs, marker)).join('\n') +
      `;return {${names}};`)(...Object.values(scope),
      (key) => strings[key] ?? localeReference.strings[key], locale);
  const english = {locale: 'en', ...localeReference.settings};

  // Figures, units, percentages, plurals and dates follow the language; a
  // figure rounds the same in all of them.
  const figuresIn = (locale, strings = {}) => inLanguage(locale, strings, [], formattingNames);
  {
    const en = figuresIn(english), es = figuresIn({locale: 'es'}), ru = figuresIn({locale: 'ru'}),
      ar = figuresIn({locale: 'ar', numbering: 'arab', unitSpace: '\u00a0'}), fr = figuresIn({locale: 'fr'});
    assert.deepEqual([en, es, ar].map((l) => l.num(36.25, 1)), ['36.3', '36,3', '٣٦٫٣']);
    assert.equal(es.num(0.15, 1), (0.15).toFixed(1).replace('.', ','));
    assert.equal(es.num(-1234.5), '-1234,5', 'no thousands separator');
    assert.equal(figuresIn({locale: 'he'}).num(-0.2, 1), '\u200e-0.2', 'the minus stays before a right-to-left figure');
    assert.equal(en.withUnit('36.0', en.UNIT.g), '36.0 g');
    assert.equal(ar.withUnit('1', 'g'), '1\u00a0g');
    assert.equal(en.smallUnit('36.0', 'g'), '36.0<small> g</small>');
    assert.deepEqual([en.percent(62), fr.percent(62).replace(/\s/, ' ')], ['62%', '62 %']);
    const shots = {one: '{0} выстрел', few: '{0} выстрела', many: '{0} выстрелов', other: '{0} выстрела'};
    assert.deepEqual([1, 2, 5, 21].map((n) => ru.plural(shots, n)),
        ['1 выстрел', '2 выстрела', '5 выстрелов', '21 выстрел']);
    assert.equal(ru.plural({other: '{0} из {1}'}, 2, 'A'), '2 из A', 'a missing form uses "other"');
    assert.equal(en.sub('{x} and $& {1}', {x: '$&', 1: 2.5}), '$& and $& 2.5');
    const at = Date.UTC(2026, 11, 18), day = {day: 'numeric', month: 'long', timeZone: 'UTC'};
    assert.deepEqual([en, es].map((l) => l.formatDate(at, day)), ['December 18', '18 de diciembre']);
    // A factory preset reads in the page's language until it is renamed.
    const es2 = figuresIn({locale: 'es'}, {'runtime.preset_double_fixed': 'Doble · Fijo'});
    assert.deepEqual(['Double · Fixed', 'My double', 'constructor', undefined].map(es2.presetLabel),
        ['Doble · Fijo', 'My double', 'constructor', '']);
    const presetsHeader = readSources(['OpenBrewByWeightPresets.h']);
    const factory = presetsHeader.slice(presetsHeader.indexOf('void fillFactoryShotPreset('));
    const stored = [...factory.slice(0, factory.indexOf('if (single) {')).matchAll(/"([^"]+)"/g)]
        .map((m) => m[1].replace('\\xC2\\xB7', '·'));
    const known = rawRuntimeJs.slice(rawRuntimeJs.indexOf('const FACTORY_PRESETS = '));
    assert.equal(stored.length, 6);
    for (const name of stored) assert.ok(known.slice(0, known.indexOf(']);')).includes(`["${name}", `),
        `FACTORY_PRESETS in runtime.js must translate the factory name "${name}"`);
  }

  // A rule's setting name and limits read in the page's language; identifiers
  // and accepted values stay as sent.
  {
    const errorText = inLanguage({locale: 'es'}, {
      'err.field_range': '{0} debe estar entre {1} y {2}.', 'err.field_enum': '{0}: {1}.',
      'runtime.rinse_gesture': 'Gesto de enjuague', 'runtime.s': 'seg',
    }, ['const errorReasonTexts = {', 'const errorParamLabels = {', 'function errorParam(', 'function errorText(data'],
    ['errorText']).errorText;
    assert.equal(errorText({reason: 'FIELD_RANGE', params: ['Rinse gesture', '0.1', '5 s']}),
        'Gesto de enjuague debe estar entre 0,1 y 5 seg.');
    assert.equal(errorText({reason: 'FIELD_ENUM', params: ['bleScanMode', 'off or warn_once']}),
        'bleScanMode: off or warn_once.');
    assert.equal(errorText({reason: 'FIELD_RANGE', params: ['Scheduled restart time', '00:00', '23:59']}),
        'Scheduled restart time debe estar entre 00:00 y 23:59.');
    assert.equal(errorText({reason: 'FIELD_ENUM', params: ['ntpServer', '192.168.1.10']}),
        'ntpServer: 192.168.1.10.', 'an address is not a figure');
  }

  // A preset name is stored in 23 bytes of UTF-8, and every way to rename a
  // preset refuses a longer one with its own reason.
  const tooLong = localeReference.strings['err.preset_name_too_long'];
  const sent = [], said = [];
  const names = inLanguage({locale: 'es'}, {'runtime.preset_manual': 'Manual (a mano)'},
      ['const typedName = ', 'function renameError(', 'function commitRenamePreset('],
      ['renameError', 'commitRenamePreset'], {
        presetState: {items: [{id: 1, name: 'Mine'}, {id: 2, name: '浓缩'}, {id: 3, name: 'Café'}, {id: 4, name: 'Manual'}]},
        errorReasonTexts: {PRESET_NAME_TOO_LONG: tooLong},
        command: (path, value) => sent.push(value.name), message: (text) => said.push(text)});
  const renameError = (name) => names.renameError({id: 1}, name);
  for (const name of ['一二三四五六七', 'Twenty-three bytes here', '☕☕☕☕☕☕☕ok', ' 一二三四五六七 ', 'Mine',
    'эспрессо дв', 'Ristretto mañanero 18g'])
    assert.equal(renameError(name), '', `${name} fits`);
  for (const name of ['一二三四五六七八', 'Twenty-four bytes here..', '👩‍🚀👩‍🚀👩‍🚀', 'эспрессо двойной'])
    assert.equal(renameError(name), tooLong, `${name} does not fit`);
  assert.equal(renameError('浓缩'), 'Name already in use.');
  assert.equal(renameError('Cafe\u0301'), 'Name already in use.', 'a decomposed accent is the same letter');
  assert.equal(renameError(' '), 'Name is required.');
  names.commitRenamePreset({id: 1, name: 'Mine'}, ' Mañ\u0061na\u0301 ');
  names.commitRenamePreset({id: 4, name: 'Manual'}, 'Manual (a mano)');
  assert.deepEqual([sent, said], [['Mañaná'], []],
      'names are sent composed, and an untouched factory name is not stored translated');
  for (const path of ['function commitRenamePreset(', 'function startRenamePreset('])
    assert.ok(codeIncludes(blockAt(runtimeJs, path), 'renameError(p,') ||
        codeIncludes(blockAt(runtimeJs, path), 'commitRenamePreset(p,'));
  // The controller gives an overlong name the same reason instead of calling it missing.
  const rename = network.slice(network.indexOf('strcmp(action, "rename")'),
      network.indexOf('strcmp(action, "restore_factory_values")'));
  assert.match(rename, /sent\[0\] != '\\0'\s*\? validationFailure\("PRESET_NAME_TOO_LONG"\)\s*: validationFailure\("FIELD_REQUIRED", "name"\)/);

  // History groups its rows by day, whatever the wording of a time looks like.
  const NOW = Date.UTC(2026, 11, 18, 15, 0) / 1e3, DAY = 86400;
  const times = (strings, locale = english) => inLanguage(locale, strings,
      ['const daysSince', 'function formatHumanTime('], ['formatHumanDay', 'formatHumanTime'],
      {deviceLocalSec: () => NOW});
  const inEnglish = times({});
  assert.deepEqual([0, 1, 3, 8, 15, 60, 400].map((d) => inEnglish.formatHumanTime(NOW - d * DAY)),
      ['Today at 15:00', 'Yesterday at 15:00', 'Tue at 15:00', '1 week ago', '2 weeks ago',
        'Oct 19', 'Nov 13 2025']);
  assert.equal(inEnglish.formatHumanDay(NOW), 'Today');
  const reordered = times({'runtime.day_at': '{1}，{0}'});
  assert.equal(reordered.formatHumanTime(NOW), '15:00，Today');
  assert.equal(reordered.formatHumanDay(NOW), 'Today');
  // A language says how it writes the clock and a date with its year.
  const own = (settings) => times({}, {locale: 'es', ...settings});
  assert.match(own({hourCycle: 'h12'}).formatHumanTime(NOW), /^Today at 0?3:00.*m/);
  assert.equal(own({}).formatHumanTime(NOW - 400 * DAY), '13 nov 2025');
  assert.equal(own({yearPattern: '{1}年{0}'}).formatHumanTime(NOW - 400 * DAY), '2025年13 nov');
  assert.ok(codeIncludes(blockAt(viewJs.history, 'function renderHistory('),
      'day !== (day = formatHistoryTime(r, R.formatHumanDay))'));
}
