// Recipe ratio link: linked dose and target yield follow each other at a
// held ratio without drift, the slider sets the yield, the keys stop at the
// linked limits, and every change reaches the shared autosave as one patch.
{
  const assert = require('assert').strict;
  const classes = () => {
    const set = new Set();
    return {add: (c) => set.add(c), remove: (c) => set.delete(c), contains: (c) => set.has(c),
      toggle: (c, on) => (on ? set.add(c) : set.delete(c))};
  };
  const field = (min, max) => {
    const keys = [{disabled: false}, {disabled: false}];
    return {value: '', min: String(min), max: String(max),
      parentElement: {classList: classes(), offsetWidth: 0, querySelectorAll: () => keys}, keys};
  };
  const els = {
    doseG: field(5, 30), goalWeightG: field(10, 200), ratioLinked: {checked: true},
    recipeRatio: {value: '2', style: {setProperty() {}}, setAttribute() {}},
    recipeRatioOut: {}, recipeRatioMax: {classList: classes()}, recipeRatioZone: {}, ratioLinkHint: {},
  };
  const zones = [0, 1, 2].map(() => ({style: {}, classList: classes()}));
  const uiState = {editedFields: new Set()};
  const {roundTo, fixed, linkedRatio} = rounding;
  // Hundredths ending in 5 are doubles just below the tie; they round up as
  // the firmware's lroundf does, sign-symmetric, with no "-0.0".
  assert.deepEqual([36.05, 3605 / 100, 36.05 - 36, -0.05, -0.04, 36.9 / 18, 327.65].map((v) => fixed(v)),
      ['36.1', '36.1', '0.1', '-0.1', '0.0', '2.1', '327.7']);
  assert.equal(fixed(36.09 / 18, 2), '2.01');
  for (let cg = -32768; cg < 32768; cg++) {
    const m = Math.abs(cg), d = Math.floor(m / 10) + (m % 10 >= 5 ? 1 : 0);
    assert.equal(fixed(cg / 100), (cg < 0 && d ? '-' : '') + (d / 10).toFixed(1), `${cg} cg`);
  }
  // The held ratio is the simplest that explains the 0.1 g fields.
  assert.deepEqual([[18, 35.9], [18, 36.9], [17, 36], [18, 35], [7, 29.3]].map(([d, g]) => linkedRatio(d, g)),
      [2, 2.05, 2.12, 1.94, 4.2]);
  const R = {uiState, roundTo, fixed, linkedRatio, formNumber: (id) => Number(els[id].value),
    sub: (t, v) => t.replace(/\{(\d)\}/g, (_, i) => v[+i])};
  const engine = viewJs.settings.slice(viewJs.settings.indexOf('let linkRatio = 0;'),
      viewJs.settings.indexOf('// The page header shrinks while scrolling'));
  const {linkRecipe, paintRecipeRatio, ratio} = new Function('$', 'R', 'document',
      `${engine};return {linkRecipe, paintRecipeRatio, ratio: () => linkRatio};`)(
      (id) => els[id], R, {querySelectorAll: () => zones});
  const {doseG: dose, goalWeightG: goal, ratioLinked: linked, recipeRatio: range} = els;
  const show = (d, g, dirty = false) => {
    dose.value = d; goal.value = g; uiState.brewDirty = dirty; paintRecipeRatio();
  };

  show('18.0', '36.9');
  assert.equal(els.recipeRatioOut.textContent, '1:2.1 · 36.9 g', '36.9 / 18 is 2.05, shown as 1:2.1');
  show('18.0', '36.0');
  assert.equal(els.recipeRatioOut.textContent, '1:2.0 · 36.0 g');
  assert.equal(els.recipeRatioZone.textContent, 'Around an espresso.');
  assert.equal(els.ratioLinkHint.textContent,
      'Linked at 1:2.0: change one and the other follows. The shot stops on the target yield.');
  assert(zones[1].classList.contains('near') && !zones[0].classList.contains('near'));
  uiState.brewDirty = true;
  dose.value = '18.5'; linkRecipe('doseG');
  assert.equal(goal.value, '37.0');
  assert(goal.parentElement.classList.contains('ratioFlash'), 'The field that moved alone flashes');
  goal.value = '45'; linkRecipe('goalWeightG');
  assert.equal(dose.value, '22.5');
  goal.value = '4'; linkRecipe('goalWeightG');
  assert.equal(dose.value, '22.5', 'A value still being typed outside its range moves nothing');
  assert.equal(ratio(), 2, 'A pending edit keeps the linked ratio');

  // A yield whose dose falls between tenths, saved after each step, keeps
  // the ratio: 36.0 → 35.8 → 36.0 in 0.1 g steps at 1:2 comes back to 18.0.
  show('18.0', '36.0');
  for (const g of ['35.9', '35.8', '35.9', '36.0']) {
    uiState.brewDirty = true; goal.value = g; linkRecipe('goalWeightG'); show(dose.value, g);
  }
  assert.deepEqual([dose.value, ratio()], ['18.0', 2]);
  show('18.0', '35.9');
  assert.equal(ratio(), 2, 'A reload of 18.0 g → 35.9 g reads the ratio as 1:2');
  uiState.brewDirty = true; goal.value = '36.0'; linkRecipe('goalWeightG');
  assert.equal(dose.value, '18.0', 'and stepping back to 36.0 g gives 18.0 g');

  // The held ratio, not the rounded grams, drives each step: no drift.
  show('17.0', '36.0');
  uiState.brewDirty = true;
  for (const step of [0.1, -0.1]) for (let i = 0; i < 40; i++) {
    dose.value = (+dose.value + step).toFixed(1); linkRecipe('doseG');
  }
  assert.deepEqual([dose.value, goal.value], ['17.0', '36.0']);

  range.value = '2.5'; linkRecipe('recipeRatio');
  assert.deepEqual([goal.value, ratio()], ['42.5', 2.5]);
  show('9.0', '18.0');
  assert.equal(ratio(), 2, 'A preset switch re-reads the ratio once nothing is pending');

  linked.checked = false;
  show('20.0', '40.0', true);
  dose.value = '21.0'; linkRecipe('doseG');
  assert.equal(goal.value, '40.0', 'Unlinked fields stay independent');
  assert.equal(els.recipeRatioOut.textContent, '1:1.9 · 40.0 g');

  // − and + stop where a step would leave a range, linked the other's too.
  show('10.0', '10.0');
  assert.deepEqual([dose.keys[0].disabled, goal.keys[0].disabled], [false, true]);
  linked.checked = true;
  show('10.0', '10.0');
  assert.deepEqual([dose.keys[0].disabled, dose.keys[1].disabled], [true, false]);
  show('10.0', '50.0');
  assert.deepEqual([els.recipeRatioMax.textContent, range.value], ['1:4+', '4']);
  assert(els.recipeRatioMax.classList.contains('ratioOver'));

  // The field listener runs the link before the autosave reads the form, and
  // a slider drag waits like typing until it is released.
  if (!codeIncludes(viewJs.settings,
      'const typed = el.tagName === "TEXTAREA" || ["text", "number", "range"].includes(el.type);') ||
      !codeIncludes(viewJs.settings, 'const fn = (e) => { linkRecipe(el.id); const sec') ||
      !codeIncludes(runtimeJs, '"goalWeightG", "ratioLinked", "recipeRatio",') ||
      !codeIncludes(viewJs.settings, '"grindHintsEnabled", "ratioLinked", ].map((k) => [k, $(k).checked])')) {
    throw new Error('Recipe link edits must travel through the shared brew autosave');
  }
  const autosaveJs = runtimeJs.slice(runtimeJs.indexOf('const SAVE_GAP_MS'),
      runtimeJs.indexOf('const QUICK_GUARDS'));
  const {autosaveSection, noteEdit, flushEdits} = new Function('uiState',
      `${autosaveJs};return {autosaveSection, noteEdit, flushEdits};`)(uiState);
  const sent = [];
  const brew = autosaveSection('brew', {
    payload: () => ({doseG: +dose.value, goalWeightG: +goal.value, ratioLinked: linked.checked}),
    save: async (patch) => (sent.push(patch), true)});
  show('18.0', '36.0');
  brew.last = brew.payload();
  dose.value = '18.2'; linkRecipe('doseG'); noteEdit(brew, 1200);
  assert.equal(await flushEdits(brew, true), true);
  linked.checked = false; linkRecipe('ratioLinked'); noteEdit(brew, 300);
  assert.equal(await flushEdits(brew, true), true);
  assert.deepEqual(sent, [{doseG: 18.2, goalWeightG: 36.4}, {ratioLinked: false}],
      'A linked edit saves both grams in one patch; the link saves alone');
}
