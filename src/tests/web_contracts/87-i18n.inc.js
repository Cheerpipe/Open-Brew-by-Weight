// What people type and read works in every script and language.
{
  const assert = require('assert').strict;
  // A preset name is stored in 23 bytes of UTF-8, and every way to rename a
  // preset refuses a longer one with its own reason.
  const tooLong = localeReference.strings['err.preset_name_too_long'];
  const renameError = new Function('presetState', 'errorReasonTexts',
      `${blockAt(runtimeJs, 'function renameError(')};return (name) => renameError({id: 1}, name);`)(
      {items: [{id: 1, name: 'Mine'}, {id: 2, name: '浓缩'}]}, {PRESET_NAME_TOO_LONG: tooLong});
  for (const name of ['一二三四五六七', 'Twenty-three bytes here', '☕☕☕☕☕☕☕ok', ' 一二三四五六七 ', 'Mine'])
    assert.equal(renameError(name), '', `${name} fits`);
  for (const name of ['一二三四五六七八', 'Twenty-four bytes here..', '👩‍🚀👩‍🚀👩‍🚀'])
    assert.equal(renameError(name), tooLong, `${name} does not fit`);
  assert.equal(renameError('浓缩'), 'Name already in use.');
  assert.equal(renameError(' '), 'Name is required.');
  for (const path of ['function commitRenamePreset(', 'function startRenamePreset('])
    assert.ok(codeIncludes(blockAt(runtimeJs, path), 'renameError(p,') ||
        codeIncludes(blockAt(runtimeJs, path), 'commitRenamePreset(p,'));
  // The controller gives an overlong name the same reason instead of calling it missing.
  const rename = network.slice(network.indexOf('strcmp(action, "rename")'),
      network.indexOf('strcmp(action, "restore_factory_values")'));
  assert.match(rename, /sent\[0\] != '\\0'\s*\? validationFailure\("PRESET_NAME_TOO_LONG"\)\s*: validationFailure\("FIELD_REQUIRED", "name"\)/);

  // History groups its rows by day, whatever the wording of a time looks like.
  const NOW = Date.UTC(2026, 11, 18, 15, 0) / 1e3, DAY = 86400;
  const times = (strings) => new Function('deviceLocalSec', 'sub', '__WEBUI_TEXT__',
      blockAt(rawRuntimeJs, 'const HUMAN_WD').split('\n// ')[0] +
      blockAt(rawRuntimeJs, 'const daysSince') +
      blockAt(rawRuntimeJs, 'function formatHumanTime(') +
      ';return {formatHumanDay, formatHumanTime};')(() => NOW,
      (text, values) => text.replace(/\{(\d)\}/g, (_, i) => values[+i]), (key) => strings[key]);
  const english = times(localeReference.strings);
  assert.deepEqual([0, 1, 3, 8, 15, 60, 400].map((d) => english.formatHumanTime(NOW - d * DAY)),
      ['Today at 15:00', 'Yesterday at 15:00', 'Tue at 15:00', '1 week ago', '2 weeks ago',
        'Oct 19', 'Nov 13 2025']);
  assert.equal(english.formatHumanDay(NOW), 'Today');
  const reordered = times({...localeReference.strings, 'runtime.day_at': '{1}，{0}'});
  assert.equal(reordered.formatHumanTime(NOW), '15:00，Today');
  assert.equal(reordered.formatHumanDay(NOW), 'Today');
  assert.ok(codeIncludes(blockAt(viewJs.history, 'function renderHistory('),
      'day !== (day = formatHistoryTime(r, R.formatHumanDay))'));
}
