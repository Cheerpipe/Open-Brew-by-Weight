// Settings → Presets: the scale-connect default select renders the saved
// value ("Keep the last preset" when off) and saves at once through the
// config flow; the preset cards mark the chosen recipe with the On connect
// chip, which moves and clears with the setting.
{
  const dpAssert = require('assert').strict;
  const dpSettings = (start, end) => viewJs.settings.slice(viewJs.settings.indexOf(start),
    viewJs.settings.indexOf(end));
  const dpSrc =
    dpSettings('async function saveMachineConfig(', 'const LA_MARZOCCO_SWITCHES') +
    ';const R={homeStatusCache:dpHome,presetState:dpItems,' +
    'get controlsMutable(){return dpMutable();},' +
    'command:async(path,patch)=>{dpCommands.push(patch);' +
    'if(!dpCommandResult())throw new Error("save rejected");return true;},' +
    'withBaseRev:(patch)=>patch,formatCommandError:(fail)=>fail,' +
    'message:(m)=>{dpMessage.note=m;}};' +
    'const __WEBUI_TEXT__=(k)=>dpText[k]||k;const $=(id)=>dpEls[id]||null;' +
    'class Option{constructor(text,value){this.text=text;this.value=value;}}';
  const dpRun = new Function('dpHome', 'dpItems', 'dpMutable', 'dpCommands',
    'dpCommandResult', 'dpMessage', 'dpText', 'dpEls',
    dpSrc + ';return {renderDefaultPresetSelect, saveDefaultPreset};');

  const dpText = {
    'settings.default_preset_off': 'Keep the last preset',
    'runtime.default_preset_chip': 'On connect',
    'runtime.default_preset_chip_title': 'Loads when the scale connects for the first time',
  };
  const dpItems = {items: [
    {id: 1, name: 'Double', brewByWeight: true, fastExtractionGuardEnabled: true},
    {id: 5, name: 'Ristretto', brewByWeight: true, fastExtractionGuardEnabled: false},
  ]};
  const dpSelect = {value: '', disabled: false, rebuilds: 0,
    replaceChildren(...kids) { this.options = kids; ++this.rebuilds; }};
  const dpEls = {defaultPresetSelect: dpSelect};

  // Render: off when the Home frame carries no value, otherwise the saved id.
  const dpState = {home: {}, commands: [], result: true, mutable: true};
  const dpMessage = {note: null};
  const dpApi = dpRun(() => dpState.home, dpItems, () => dpState.mutable,
    dpState.commands, () => dpState.result, dpMessage, dpText, dpEls);
  dpApi.renderDefaultPresetSelect();
  dpAssert.equal(dpSelect.value, '0');
  dpAssert.equal(dpSelect.options.length, 3);
  dpAssert.equal(dpSelect.options[0].text, 'Keep the last preset');
  dpAssert.equal(dpSelect.options[0].value, '0');
  dpAssert.equal(dpSelect.options[2].text, 'Ristretto');
  dpState.home = {config: {defaultPresetId: 5}};
  dpApi.renderDefaultPresetSelect();
  dpAssert.equal(dpSelect.value, '5');

  // Save: the change posts the id at once; a mutable gate restores the
  // rendered value, and so does a rejected save.
  dpSelect.value = '1';
  dpState.mutable = false;
  await dpApi.saveDefaultPreset();
  dpAssert.deepEqual(dpState.commands, []);
  dpAssert.equal(dpSelect.value, '5');
  dpState.mutable = true;
  dpSelect.value = '1';
  await dpApi.saveDefaultPreset();
  dpAssert.deepEqual(dpState.commands, [{defaultPresetId: 1}]);
  dpState.result = false;
  dpSelect.value = '5';
  dpState.home = {config: {defaultPresetId: 1}};
  await dpApi.saveDefaultPreset();
  dpAssert.ok(dpMessage.note, 'a rejected save tells the user');
  dpAssert.equal(dpSelect.value, '1');

  // A status repaint rebuilds the select only when the rendered state changed,
  // so a config delta from another screen moves it and an unrelated frame
  // leaves it (and an open list) alone.
  dpSelect.rebuilds = 0;
  dpApi.renderDefaultPresetSelect();
  dpAssert.equal(dpSelect.rebuilds, 0, 'an unchanged render must not rebuild');
  dpState.home = {config: {defaultPresetId: 5}};
  dpApi.renderDefaultPresetSelect();
  dpAssert.equal(dpSelect.rebuilds, 1, 'a config-only change rebuilds the select');
  dpAssert.equal(dpSelect.value, '5');
  // The refresh rides applyStatus, so any Settings paint follows the delta.
  const dpApplyStatus = viewJs.settings.slice(viewJs.settings.indexOf('export function applyStatus('),
    viewJs.settings.indexOf('const QUICK_FIELDS'));
  dpAssert.ok(dpApplyStatus.includes('R.renderAllPresetUi()'),
      'a config-only change must re-render the preset select and the chip');
  dpAssert.ok(network.includes('delta.field("config.defaultPresetId"'),
      'the Home stream config delta must carry the scale-connect default');

  // The chip: the default card carries it left of the shot-type badge, and it
  // moves and clears with the setting because the render signature includes it.
  const dpEl = () => ({className: '', children: [], dataset: {},
    appendChild(c) { this.children.push(c); },
    replaceChildren(...c) { this.children = c; },
    setAttribute() {}, addEventListener() {}, style: {setProperty() {}},
    classList: {toggle() {}, add() {}, remove() {}, contains() { return false; }}});
  const dpCards = dpEl();
  dpCards.querySelector = () => null;
  const dpChipSrc = blockAt(runtimeJs, 'function presetCardDot(') + '\n' +
    blockAt(runtimeJs, 'function presetSummary(') + '\n' +
    blockAt(runtimeJs, 'function presetBadge(') + '\n' +
    blockAt(runtimeJs, 'function renderPresetCards(') +
    ';let presetCardsSig = "";return {renderPresetCards, resetSig() {presetCardsSig = "";}};';
  const dpCardsRun = new Function('document', '$', 'presetState', 'homeStatusCache',
    'sub', 'brewRatio', '__WEBUI_TEXT__', dpChipSrc);
  const dpSub = (t, vals) => {
    let out = t;
    for (const v of vals) out = out.replace('%s', v);
    return out;
  };
  const dpCardsApi = dpCardsRun({createElement: () => dpEl()}, () => dpCards, dpItems,
    () => dpState.home, dpSub,
    (goal, dose) => (goal / dose).toFixed(1), (k) => dpText[k] || k);
  const dpChips = () => dpCards.children.map((card) => {
    const row = card.children.find((c) => c.className === 'presetCardTitleRow');
    return row.children.some((c) => c.className === 'presetDefaultChip');
  });
  dpCardsApi.resetSig();
  dpState.home = {config: {defaultPresetId: 1}};
  dpCardsApi.renderPresetCards('presetCards');
  dpAssert.deepEqual(dpChips(), [true, false], 'the default card carries the chip');
  dpCardsApi.resetSig();
  dpState.home = {config: {defaultPresetId: 5}};
  dpCardsApi.renderPresetCards('presetCards');
  dpAssert.deepEqual(dpChips(), [false, true], 'the chip moves with the setting');
  dpCardsApi.resetSig();
  dpState.home = {};
  dpCardsApi.renderPresetCards('presetCards');
  dpAssert.deepEqual(dpChips(), [false, false], 'off clears the chip');
}
