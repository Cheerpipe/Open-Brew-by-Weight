// Grind hint card (grind hints v2): one fixture per firmware state, the bar
// geometry on a 27-36 s window, and the Ignore key of decision D6.
{
  const assert = require('assert');
  const view = new Function(
      `const sub=(t,v)=>t.replace(/\\{(\\d)\\}/g,(_,i)=>v[+i]);${
        blockAt(runtimeJs, 'function grindHintView(')};return grindHintView;`)();
  const preset = (grindHint, extra = {}) => Object.assign(
      {id: 3, grindHintsEnabled: true, fastBeforeS: 27, slowAfterS: 36, goalWeightG: 36, grindHint}, extra);
  const hint = (extra) => Object.assign({state: 'maintenance', direction: 'coarser', tier: 'likely',
    bin: 'small', shots: 4, offsetS: 3, bandS: 2.25, atLeast: false, segmentStartId: 41}, extra);

  assert.equal(view(undefined), null);
  assert.equal(view(preset(null)), null);
  assert.equal(view(preset(hint(), {grindHintsEnabled: false})), null);

  const maintenance = view(preset(hint()));
  assert.deepEqual([maintenance.cls, maintenance.tag, maintenance.conf, maintenance.shots,
    maintenance.dir, maintenance.mag, maintenance.relearn],
  ['isSlow', 'Grind hint', 'Likely', '4 shots', 'Grind a touch coarser', 'about 3 s slow', true]);
  assert.equal(maintenance.text,
      'Your last 4 shots on this setting average 34.5 s; the middle of your 27–36 s window is 31.5 s.');
  // Window at 12-88 %: the 31.5 +- 2.25 s band sits at 31 % from each edge.
  assert.deepEqual(maintenance.band.map(Math.round), [31, 31]);
  assert.equal(Math.round(maintenance.level), 75);
  assert.deepEqual(maintenance.axis, ['27 s', 31.5, '36 s']);

  const dialIn = view(preset(hint({state: 'dial_in', direction: 'finer', tier: 'tentative',
    bin: 'large', shots: 1, offsetS: -9.5, atLeast: true})));
  assert.deepEqual([dialIn.cls, dialIn.tag, dialIn.conf, dialIn.shots, dialIn.dir, dialIn.mag],
      ['isFast', 'Dialling in', 'Early read', '1 shot', 'Grind a lot finer', 'at least 10 s fast']);
  assert.equal(dialIn.text, 'Your first shot on this setting reached 36 g at 22 s; your window is 27–36 s.');
  assert.equal(dialIn.level, 1);

  const checking = view(preset(hint({state: 'checking', offsetS: 1})));
  assert.deepEqual([checking.cls, checking.tag, checking.conf, checking.shots, checking.dir,
    checking.mag, checking.relearn],
  ['isCheck', 'Checking your change', 'Next shot tells', '', 'Moving the right way', 'now 32.5 s', false]);

  const vary = view(preset(hint({state: 'vary', direction: null, tier: null, bin: null, shots: 6,
    offsetS: 0}), {fastBeforeS: 30, slowAfterS: 32}));
  assert.deepEqual([vary.cls, vary.tag, vary.conf, vary.shots, vary.dir, vary.mag],
      ['isSpread', 'Shots vary', '', '6 shots', 'Shots vary more than this window allows', '']);
  assert(vary.text.includes('30–32 s window'));

  // Ignore holds until the advice changes: same preset, grind setting,
  // direction and tier keep it; a tier escalation or a new segment clears it.
  const key = (extra) => view(preset(hint(extra))).key;
  assert.equal(key({offsetS: 3.4, shots: 5, bin: 'medium'}), key({}));
  assert.notEqual(key({tier: 'confident'}), key({}));
  assert.notEqual(key({segmentStartId: 42}), key({}));
  assert.notEqual(key({direction: 'finer'}), key({}));
  assert.notEqual(view(preset(hint(), {id: 4})).key, key({}));
  assert.equal(key({state: 'vary', direction: null, tier: null}), '3:41:vary:');

  // Its close ignores the advice it showed at once, in this browser: one
  // advice per preset, newest first, eight at most. Its Undo puts the list
  // back, and the strip's Don't show again turns grind advice off here.
  if (!codeIncludes(viewJs.home, '$("grindHintNewBeans").onclick = () => R.startNewCoffee()') ||
      !codeIncludes(partialHtml.home, '<button id="grindHintDismiss" class="cardClose" type="button" aria-label="Hide for now">×</button>') ||
      !partialHtml.home.includes('<span class="t">Relearn</span>') ||
      !codeIncludes(runtimeJs, '$("grindHintNewBeans").hidden = !v.relearn'))
    throw new Error('Grind hint card must offer Relearn and a close (D6)');
  const ignoreAt = viewJs.home.indexOf('$("grindHintDismiss").onclick');
  const ignoreSrc = viewJs.home.slice(ignoreAt, viewJs.home.indexOf('\n    };', ignoreAt) + 7);
  const stored = new Map(), closes = [], cardNodes = {grindHintCard: {dataset: {}}, grindHintDismiss: {}};
  new Function('$', 'R', 'cardKey', ignoreSrc)((id) => cardNodes[id], {
    cardDismissed: (k) => stored.get(k) || '',
    dismissCard: (k, v = '1') => (v ? stored.set(k, v) : stored.delete(k)),
    closeCard: (card, text, commit, undo, never) => closes.push({card, text, commit, undo, never}),
  }, (id) => 'obbwCard:' + id.replace(/Hint$/, ''));
  const ignore = (advice) => {
    cardNodes.grindHintCard.dataset.key = advice;
    cardNodes.grindHintDismiss.onclick();
    closes.at(-1).commit();
    return closes.at(-1);
  };
  ignore('3:41:vary:');
  ignore('4:7:finer:likely');
  const newer = ignore('3:42:coarser:tentative');
  assert.equal(stored.get('obbwCard:grind'), '3:42:coarser:tentative 4:7:finer:likely',
      'a preset\'s newer advice replaces its older one at the front');
  assert.deepEqual([newer.card, newer.text, newer.never],
      [cardNodes.grindHintCard, 'Hidden until the advice changes.', ['grind', 'Grind advice is off in this browser.']]);
  newer.undo();
  assert.equal(stored.get('obbwCard:grind'), '4:7:finer:likely 3:41:vary:', 'Undo puts the list back');
  for (let id = 10; id < 20; id++) ignore(id + ':1:vary:');
  assert.deepEqual(stored.get('obbwCard:grind').split(' '),
      ['19:1:vary:', '18:1:vary:', '17:1:vary:', '16:1:vary:', '15:1:vary:', '14:1:vary:', '13:1:vary:', '12:1:vary:'],
      'the oldest entries age out');

  // D9: while the Mahlkönig grinder corrects the active preset's grind (its
  // last shot reached the grinder), one line stands in for Grind hint,
  // Dialling in and Checking your change; Shots vary stays; the advice comes
  // back as soon as the controller stops saying so.
  const shown = {};
  const el = (id) => ({id, dataset: {}, style: {}, set className(v) {}, replaceChildren() {}});
  const render = (adjusts, state) => {
    const fn = new Function('$', 'reveal', 'homeStatusCache', 'presetState', 'cardDismissed', 'grindHintView',
        'document', `${blockAt(runtimeJs, 'function renderHomeCards(')};return renderHomeCards;`)(
        el, (node, on) => (shown[node.id] = on), () => ({gbs: {adjusts}}),
        {activeId: 3, items: [preset(hint(state ? {state, direction: null, tier: null} : {}))]},
        (k) => stored.get(k) || '', view, {createElement: () => ({})});
    fn();
    return [shown.grindHintCard, shown.grindHintGbs];
  };
  stored.clear();
  assert.deepEqual(render(true), [false, true], 'a delivered shot pauses Grind hint');
  assert.deepEqual(render(true, 'checking'), [false, true], 'and Checking your change');
  assert.deepEqual(render(true, 'vary'), [true, false], 'Shots vary stays');
  assert.deepEqual(render(false), [true, false], 'the advice resumes once a shot is not delivered');
  stored.set('obbwCard:grind', '7:1:vary: ' + view(preset(hint())).key);
  assert.deepEqual(render(false), [false, false], 'ignored advice stays hidden here');
  stored.clear();
  stored.set('obbwCard:never:grind', '1');
  assert.deepEqual(render(false), [false, false], 'grind advice turned off here');
  assert.deepEqual(render(true), [false, false], 'takes the paused line with it');
  if (!partialHtml.home.includes('id="grindHintGbs"') ||
      !partialHtml.home.includes('Your Mahlkönig adjusts the grind'))
    throw new Error('Home must carry the line that replaces paused grind advice (D9)');
}
// Inline preset rename: the 4 s Settings poll leaves a card being renamed alone,
// and Enter or Escape settle it once even though removing the input blurs it.
{
  const assert = require('assert').strict;
  const node = () => ({parentNode: {}, focus() {}, select() {}, setAttribute() {},
    replaceWith(next) { this.parentNode = null; next.parentNode = {}; this.onblur?.(); }});
  const run = (key) => {
    const commits = [], renders = [], input = node(), title = node();
    new Function('window', '$', 'document', 'commitRenamePreset', 'renderAllPresetUi',
        `${blockAt(runtimeJs, 'function startRenamePreset(')};return startRenamePreset;`)(
        {matchMedia: () => ({matches: false})}, () => null, {createElement: () => input},
        (p, v) => commits.push(v), () => renders.push(1))({id: 2, name: 'Old'}, title);
    input.value = 'New';
    input.onkeydown({key, preventDefault() {}});
    return {commits, renders};
  };
  assert.deepEqual(run('Enter'), {commits: ['New'], renders: []}, 'Enter commits once');
  assert.deepEqual(run('Escape'), {commits: [], renders: [1]}, 'Escape cancels without committing');
  const cards = {querySelector: () => ({}), replaceChildren() { throw new Error('rebuilt'); }};
  new Function('$', 'presetState', 'homeStatusCache',
      `let presetCardsSig = "";${blockAt(runtimeJs, 'function renderPresetCards(')}` +
      ';return renderPresetCards;')(() => cards, {rev: 1, activeId: 1, selectedId: 1, items: []},
      () => null)('presetCards');
}
