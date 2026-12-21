// Settings → Presets: the scale-connect default select renders the saved
// value ("Keep the last preset" when off) and saves with the config section; the preset cards mark the chosen recipe with the On connect
// chip, which moves and clears with the setting.
{
  const dpAssert = require('assert').strict;
  const dpSettings = (start, end) => viewJs.settings.slice(viewJs.settings.indexOf(start),
    viewJs.settings.indexOf(end));
  const dpSrc =
    dpSettings('let defaultPresetSig;', 'const LA_MARZOCCO_SWITCHES') +
    ';const R={homeStatusCache:dpHome,presetState:dpItems,' +
    'uiState:dpUi,presetLabel:(name)=>name,get controlsMutable(){return dpMutable();}};' +
    'const __WEBUI_TEXT__=(k)=>dpText[k]||k;const $=(id)=>dpEls[id]||null;' +
    'class Option{constructor(text,value){this.text=text;this.value=value;}}';
  const dpRun = new Function('dpHome', 'dpItems', 'dpMutable', 'dpUi', 'dpText', 'dpEls',
    dpSrc + ';return {renderDefaultPresetSelect};');

  const dpText = {
    'settings.default_preset_off': 'Keep the last preset',
    'runtime.default_preset_chip': 'On connect',
    'runtime.default_preset_chip_title': 'Loads when the scale connects for the first time',
  };
  const dpItems = {items: [
    {id: 1, name: 'Double', brewByWeight: true, fastExtractionGuardEnabled: true},
    {id: 5, name: 'Ristretto', brewByWeight: true, fastExtractionGuardEnabled: false},
  ]};
  const dpSelect = {id: 'defaultPresetSelect', value: '', disabled: false, rebuilds: 0,
    replaceChildren(...kids) { this.options = kids; ++this.rebuilds; }};
  const dpEls = {defaultPresetSelect: dpSelect};

  // Render: off when the Home frame carries no value, otherwise the saved id.
  const dpState = {home: {}, mutable: true};
  const dpUi = {configDirty: false, editedFields: new Set()};
  const dpApi = dpRun(() => dpState.home, dpItems, () => dpState.mutable, dpUi, dpText, dpEls);
  dpApi.renderDefaultPresetSelect();
  dpAssert.equal(dpSelect.value, '0');
  dpAssert.equal(dpSelect.options.length, 3);
  dpAssert.equal(dpSelect.options[0].text, 'Keep the last preset');
  dpAssert.equal(dpSelect.options[0].value, '0');
  dpAssert.equal(dpSelect.options[2].text, 'Ristretto');
  dpState.home = {config: {defaultPresetId: 5}};
  dpApi.renderDefaultPresetSelect();
  dpAssert.equal(dpSelect.value, '5');

  // Save: the pick travels in the config section's patch, and a frame from an
  // earlier pick must not undo one still waiting to be saved.
  dpAssert.ok(codeIncludes(viewJs.settings, 'defaultPresetId: +$("defaultPresetSelect").value,'));
  dpSelect.value = '0';
  Object.assign(dpUi, {configDirty: true, editedFields: new Set(['defaultPresetSelect'])});
  dpState.home = {config: {defaultPresetId: 1}};
  dpApi.renderDefaultPresetSelect();
  dpAssert.equal(dpSelect.value, '0', 'a pending pick stays shown');
  dpUi.configDirty = false;
  dpState.home = {config: {defaultPresetId: 0}};
  dpApi.renderDefaultPresetSelect();
  dpAssert.equal(dpSelect.value, '0');
  dpState.home = {config: {defaultPresetId: 1}};
  dpApi.renderDefaultPresetSelect();
  dpAssert.equal(dpSelect.value, '1', 'a settled select follows the device');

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
    'sub', 'brewRatio', '__WEBUI_TEXT__', 'const presetLabel = (name) => name;' + dpChipSrc);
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
// Home: the row the next scale connection switches to names the preset it
// replaces, only while that change is still ahead.
{
  const assert = require('assert').strict, vm = require('vm');
  const node = () => ({children: [], dataset: {}, style: {setProperty() {}}, classes: new Set(),
    get firstChild() { return this.children[0]; }, get lastChild() { return this.children.at(-1); },
    append(...c) { this.children.push(...c); }, prepend(...c) { this.children.unshift(...c); },
    appendChild(c) { this.children.push(c); }, replaceChildren(...c) { this.children = c; },
    set innerHTML(html) {
      this.html = html;
      // The panel's markup: the folded graph holder and its chevron.
      if (html.startsWith('<div class="presetAccMore">')) {
        const more = node();
        more.append(node());
        this.children = [more, node()];
      }
    },
    get innerHTML() { return this.html; },
    setAttribute() {}, querySelectorAll: () => [], querySelector: () => node(), contains: () => false,
    classList: {toggle: (name, on) => !!on, add() {}, remove() {}, contains: () => false}});
  const acc = node();
  const items = [{id: 1, name: 'Double'}, {id: 2, name: 'Single'}, {id: 5, name: 'A <b> & C'}];
  const text = JSON.parse(fs.readFileSync(path.join(sketchDir, 'web/locales/en.json'), 'utf8')).strings;
  const context = vm.createContext({$: (id) => id === 'homePresetAcc' ? acc : null, home: null,
    document: {createElement: node, activeElement: null}, performance: {now: () => 0},
    homeStatusCache: () => context.home, presetState: {activeId: 5, items, rev: 1},
    appSetting: () => true, renderPresetLock() {}, pressAndHold() {}, presetBadge: () => '',
    presetLabel: (name) => name, buildRuleChartModel: () => ({mode: 'timerOnly'}),
    guardRuleRows: () => [], paceStartNote: () => '',
    sub: (t, vals) => t.replace(/\{(\d)\}/g, (_, i) => vals[i]),
    __WEBUI_TEXT__: (key) => text[key], __WEBUI_HTML__: (key) => text[key]});
  vm.runInContext('let homeAccSig = "", homeAccPendingId = 0, controlsMutable = true, liveRuleModel = null, holdClickGuard = 0;' +
      blockAt(runtimeJs, 'function escHtml(') + blockAt(runtimeJs, 'function renderHomePresetAccordion('), context);
  const lines = (home, activeId = 5) => {
    context.home = home;
    context.presetState.activeId = activeId;
    context.renderHomePresetAccordion();
    return acc.children.map((item) => item.firstChild.children[3].innerHTML);
  };
  const ahead = {defaultPresetPending: true, scale: {available: false}, config: {defaultPresetId: 1}};
  assert.deepEqual(lines(ahead), ['Replaces <b>A &#60;b&#62; &#38; C</b> on scale connect', '', ''],
      'the coming preset names the one it replaces, escaped');
  assert.deepEqual(lines(ahead, 2), ['Replaces <b>Single</b> on scale connect', '', ''],
      'the line follows the active preset');
  for (const [home, active, why] of [
    [ahead, 1, 'the default is already active'],
    [{...ahead, defaultPresetPending: false}, 5, 'this start already applied it'],
    [{...ahead, scale: {available: true}}, 5, 'the scale is connected'],
    [null, 5, 'the stream is not current']]) {
    assert.deepEqual(lines(home, active), ['', '', ''], why);
  }
  assert.ok(network.includes('delta.field("defaultPresetPending"'),
      'only the firmware knows whether this start still owes the change');
}
