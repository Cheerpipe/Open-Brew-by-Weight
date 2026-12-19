// The guided cleaning sheet runs against a minimal DOM: a refused action says
// why inside the sheet, and a countdown never replaces a button under a tap.
{
  const assert = require('assert').strict, vm = require('vm');
  const source = runtimeJs.slice(runtimeJs.indexOf('const CLEAN_STAGE = {'),
    runtimeJs.indexOf('function applyHomeStatus('));
  class El {
    constructor() { this.dataset = {}; this.style = {}; this.children = []; this.textContent = ''; this.writes = []; }
    set innerHTML(html) { this.writes.push(html); }
    get innerHTML() { return this.writes.at(-1) ?? ''; }
    get firstChild() { return this.children[0] ??= new El(); }
    get lastChild() { return this.children[1] ??= new El(); }
    append(...nodes) { this.added = nodes; }
    querySelector(selector) { return selector === '.sheetHead' ? (this.headEl ??= new El()) : null; }
    setAttribute() {} getBoundingClientRect() {} addEventListener() {} focus() {}
  }
  const program = {control: 'latch', doseG: 3, stages: [
    {name: 'dissolve', group: 'blind_cleaner', cycles: 1, pumpMs: 15000, restMs: 30000},
    {name: 'wash', group: 'blind_cleaner', cycles: 5, pumpMs: 5000, restMs: 5000}]};
  const at = (view, more = {}) => ({physicalActivatorOn: true, cleaning: {program, leftS: 20, rinseNeeded: false,
    status: {view, end: 'none', stage: 0, cycle: 0, rest: view === 'rest', confirmed: true, armedOff: true, ...more}}});
  let status = at('rest'), settle;
  const sent = [], messages = [];
  const context = {
    document: {createElement: () => new El(), body: new El(), addEventListener() {}, hidden: false}, navigator: {},
    homeStatusCache: () => status, activeView: 'home', viewStatusHandlers: {}, showSheet() {}, sheetGrip() {},
    requestAnimationFrame() {}, cancelAnimationFrame() {}, localeTag: 'en', escHtml: formatting.escHtml, sub: (text, values) => text + values.join(),
    message: text => messages.push(text), formatCommandError: (fail, e) => fail + ' ' + e.message,
    command: (path, body, soft) => new Promise((resolve, reject) => {
      assert.equal(soft, true, 'the sheet handles its own failures');
      sent.push(body.action);
      settle = error => (error ? reject(Error(error)) : resolve(true));
    }),
  };
  vm.runInNewContext(source + ';this.ui = {act: cleanAction, frame: applyCleaning, open: cleanOpen, get box() { return cleanBox; }};', context);
  const {ui} = context, answered = () => new Promise(resolve => setImmediate(resolve));
  (async () => {
    ui.frame(status);
    const {acts, error, page} = ui.box, buttons = acts.writes.length, pages = page.writes.length;
    status = at('rest');
    status.cleaning.leftS = 19;
    ui.frame(status);
    assert(page.writes.length > pages && acts.writes.length === buttons, 'a countdown leaves the buttons in place');

    ui.act('ask');
    ui.act('stop');
    assert(acts.innerHTML.includes('disabled') && acts.innerHTML.includes('Stopping'), 'a sent Stop shows it is waiting');
    ui.act('stop');
    assert.deepEqual(sent, ['stop'], 'a second tap sends nothing');
    settle('locked');
    await answered();
    assert(error.hidden === false && error.textContent.includes('locked'), 'the sheet says why Stop failed');
    assert(acts.innerHTML.includes('data-act="stop"') && !acts.innerHTML.includes('disabled'), 'Stop can be tried again');
    assert.deepEqual(messages, [], 'nothing is reported behind the sheet');
    ui.frame(status = at('pump', {stage: 1}));
    assert.equal(error.hidden, false, 'the stop question keeps its error across cycles');

    ui.act('stop');
    assert.equal(error.hidden, true, 'a new try clears the old error');
    settle();
    ui.frame(status = at('idle', {end: 'stopped'}));
    await answered();
    assert(page.innerHTML.includes('Cleaning stopped') || page.innerHTML.includes('no more water'), 'the end replaces the question');
    assert.equal(error.hidden, true);

    ui.open(false);
    ui.act('rinse');
    settle('busy');
    await answered();
    assert.equal(messages.length, 1, 'a closed sheet reports on the page');
  })().catch(error => { console.error(error); process.exitCode = 1; });
}
