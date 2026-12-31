// The online update dialog (js/update.js) runs against a minimal DOM and a fake
// controller: what it shows, when it may ask to install, and how it ends.
{
  const assert = require('assert').strict, vm = require('vm');
  class El {
    constructor(tag) {
      Object.assign(this, {tag, children: [], attributes: {}, className: '', hidden: false, disabled: false});
      this.classList = {contains: (name) => this.className.split(' ').includes(name)};
      this.listeners = {};
    }
    append(...nodes) { this.children.push(...nodes); }
    replaceChildren(...nodes) { this.children = nodes; }
    set textContent(value) { this.children = [value]; }
    get textContent() { return this.children.map((child) => typeof child === 'string' ? child : child.textContent).join(''); }
    get firstChild() { return this.children[0]; }
    get firstElementChild() { return this.children[0]; }
    get lastChild() { return this.children.at(-1); }
    setAttribute(name, value) { this.attributes[name] = value; }
    addEventListener(type, run) { this.listeners[type] = run; }
    find(match) {
      for (const child of this.children) {
        if (typeof child === 'string') continue;
        const hit = match(child) ? child : child.find(match);
        if (hit) return hit;
      }
      return null;
    }
    querySelector(selector) {
      if (selector === 'progress') return this.find((el) => el.tag === 'progress');
      assert.equal(selector, '.btnBar button');
      return this.find((el) => el.className === 'btnBar').children[0];
    }
    focus() {} select() {}
    scrollBy({top}) { this.scrollTop = Math.min(this.scrollTop + top, this.scrollHeight - this.clientHeight); this.listeners.scroll(); }
    close() { this.open = false; this.listeners.close?.(); }
  }
  const body = new El('body'), byId = (id) => body.find((el) => el.id === id);
  const setup = () => {
    body.children = [];
    const timers = [], asked = [], toasts = [], flashes = [], restarts = [], resized = [];
    const machine = {configMutable: true, adminUnlocked: true, update: {}};
    const offer = {version: '2.10.0', build: '2.10.0+abcdef01', beta: false, untested: false, size: 1000,
      released: '2027-01-12', image: 'ab'.repeat(8), rolledBack: false, notes: [{title: 'Old', text: 'Old.', body: '- **Better stops.** Shots stop <b>closer</b>.'}]};
    const controller = {supported: true, job: 'idle', receivedBytes: 0, expectedBytes: 0, checkedAtUtcSec: 1700000000,
      checkError: '', installError: '', runningBeta: false, includeBeta: false, restartNeeded: false, offer};
    let answer = () => {};
    const R = {
      $: byId, bootId: 7, firmwareVersion: '2.9.0+11223344', developmentMode: false, controlsMutable: true,
      sub: formatting.sub, formatDate: formatting.formatDate, body: JSON.stringify,
      homeStatusCache: () => machine, adminUnlockedFor: (s) => s.adminUnlocked,
      sheetDialog: (d) => d, openModal: (d) => { d.open = true; },
      message: (text, kind) => toasts.push([text, kind]), formatCommandError: (fail, e) => fail + ' ' + e.message,
      refreshStatus() {}, noteFirmwareFlash: (flash) => flashes.push(flash && {...flash}),
      beginFirmwareRestartWait: (...args) => restarts.push(args),
      api: async (path, options) => {
        const sent = options?.body ? JSON.parse(options.body) : null;
        asked.push(sent ? {path, ...sent} : {path});
        await answer(path, sent);
        return structuredClone(controller);
      },
    };
    const context = {R, document: {createElement: (tag) => new El(tag), body}, structuredClone, Date, console,
      matchMedia: () => ({matches: true}), ResizeObserver: class { constructor(run) { resized.push(run); } observe() {} },
      setTimeout: (run) => timers.push(run), clearTimeout: () => { timers.length = 0; }};
    vm.runInNewContext(updateJs.replace(/^['"]use strict['"];\s*/m, '').replace(/import[^;]*;/, '')
        .replace(/export /g, '') + ';this.ui = {open, openFile, showRisk, check, refresh, applyStatus, paintAdmin};', context);
    const dialog = () => byId('updateDialog');
    return {ui: context.ui, machine, controller, offer, asked, toasts, flashes, restarts, dialog, resized,
      answers: (run) => { answer = run; },
      press: async (label) => {
        const button = dialog().find((el) => el.tag === 'button' && el.textContent === label);
        assert(button, `the dialog offers ${label}: ${dialog().textContent}`);
        assert(!button.disabled, `${label} can be pressed`);
        await button.onclick();
      },
      tick: async () => { await timers.pop()?.(); await new Promise(setImmediate); }};
  };
  const installs = (asked) => asked.filter(({action}) => action === 'install');
  const refuse = (status, message) => { throw Object.assign(new Error(message), {status}); };

  await (async () => {
    // What's new: the notes are plain text, and the warning is above the button.
    let t = setup();
    await t.ui.open();
    const text = t.dialog().textContent;
    assert(text.includes('Version 2.10.0') && text.includes('You have version 2.9.0.') && text.includes('January 12, 2027'), text);
    assert(text.includes('Better stops. Shots stop <b>closer</b>.'), 'a note from the network is never markup');
    assert(text.indexOf('no warranty') > 0 && text.indexOf('no warranty') < text.indexOf('Update now'),
        'the warning comes before the button that installs');
    assert(!/Beta|test version|Nobody has confirmed/.test(text), 'a finished, tested version carries no notes');
    assert.equal(installs(t.asked).length, 0, 'looking installs nothing');

    // While the text goes on below, an arrow scrolls it. It leaves once the buttons show.
    const more = t.dialog().find((el) => el.className === 'updMore');
    Object.assign(t.dialog(), {clientHeight: 600, scrollHeight: 1300, scrollTop: 0});
    t.resized[0]();
    assert(!more.hidden && more.attributes['aria-hidden'] === 'true');
    more.onclick();
    assert(t.dialog().scrollTop === 450 && !more.hidden);
    more.onclick();
    assert(t.dialog().scrollTop === 700 && more.hidden);
    Object.assign(t.dialog(), {scrollHeight: 600, scrollTop: 0});

    // The whole entry shows as it was written, and what isn't known shows as text.
    t.controller.offer = {...t.offer, notes: [{title: 'Old', text: 'Old.', body: ['Hello.', '- **A.** News.', '- B',
      '## Also', '1. One', '- C', '> Bye **now**.'].join('\n')}]};
    await t.ui.open();
    assert.deepEqual([...t.dialog().lastChild.children].slice(2, 8).map((el) => el.tag + ' ' + el.textContent),
        ['p Hello.', 'ul A. News.B', 'p Also', 'p 1. One', 'ul C', 'p > Bye now.']);
    // A long one goes on in another field, in place of the line that says there's more.
    t.controller.offer = {...t.offer, notes: [{title: 'Old', text: 'Old.', body: 'Hello.\n- A\nMore on GitHub.'}], more: '- B\nBye.'};
    await t.ui.open();
    assert.deepEqual([...t.dialog().lastChild.children].slice(2, 5).map((el) => el.tag + ' ' + el.textContent),
        ['p Hello.', 'ul AB', 'p Bye.']);
    t.controller.offer = {...t.offer, notes: [], more: ''};
    await t.ui.open();
    assert(t.dialog().lastChild.children[2].textContent.includes('GitHub'), 'without notes, the link to them');
    assert(t.dialog().textContent.includes('Update now'), 'a version without notes can be installed');
    assert(more.hidden && t.dialog().lastChild.children.at(-1) === more, 'text that fits has no arrow');
    t.controller.offer = t.offer;
    await t.ui.open();

    // A shot blocks the button as it starts, and its end gives it back.
    t.machine.configMutable = false;
    t.ui.applyStatus(t.machine);
    const now = t.dialog().find((el) => el.tag === 'button' && el.textContent === 'Update now');
    assert(now.disabled && t.dialog().textContent.includes('Finish your shot before you update.'));
    t.machine.cleaning = {status: {view: 'pump'}};
    t.ui.applyStatus(t.machine);
    assert(now.disabled && t.dialog().textContent.includes('Finish the cleaning before you update.'));
    t.machine.configMutable = true;
    t.machine.cleaning.status.view = 'idle';
    t.ui.applyStatus(t.machine);
    assert(!now.disabled);

    // The accepted version travels with the request; the page follows it to the end.
    t.controller.job = 'downloading'; t.controller.expectedBytes = 1000; t.controller.offer = {...t.offer, notes: []};
    await t.press('Update now');
    assert.deepEqual(installs(t.asked), [{path: '/api/v1/updates', action: 'install', version: '2.10.0'}]);
    assert.deepEqual(t.flashes, [{version: '2.10.0+abcdef01', imageSha256: 'ab'.repeat(8), bootId: 7}]);
    t.controller.receivedBytes = 250;
    await t.tick();
    assert.equal(t.dialog().querySelector('progress').value, 25);
    assert(t.dialog().textContent.includes('Downloading…') && t.dialog().textContent.includes('You can close this page.'));
    t.controller.receivedBytes = 1000;
    await t.tick();
    assert(t.dialog().textContent.includes('Checking it…'));
    // The controller restarts before it can answer again.
    t.answers(() => refuse(0, 'unreachable'));
    await t.tick();
    assert.deepEqual(t.restarts, [[7, '2.10.0+abcdef01']]);
    assert(!t.dialog().open);

    // A lost answer in the middle isn't the end of the update.
    t = setup();
    await t.ui.open();
    Object.assign(t.controller, {job: 'downloading', expectedBytes: 1000, receivedBytes: 300});
    await t.press('Update now');
    t.answers(() => refuse(0, 'unreachable'));
    await t.tick();
    assert.deepEqual(t.restarts, []);
    t.answers(() => {});
    t.controller.job = 'restarting';
    await t.tick();
    assert.deepEqual(t.restarts, [[7, '2.10.0+abcdef01']]);

    // Locked: nothing is asked before the password, and a wrong one says so.
    t = setup();
    t.machine.adminUnlocked = false;
    await t.ui.open();
    await t.press('Update now');
    assert.equal(installs(t.asked).length, 0);
    t.answers((path) => path.endsWith('/unlock') && refuse(401, 'no'));
    const form = t.dialog().find((el) => el.tag === 'form'), submit = () => form.onsubmit({preventDefault() {}});
    await submit();
    assert(t.dialog().textContent.includes("That password isn't right. Try again."));
    assert.equal(installs(t.asked).length, 0);
    t.answers(() => {});
    t.controller.job = 'downloading';
    await submit();
    assert.equal(installs(t.asked).length, 1);

    // Cancel waits for the controller to say it stopped.
    await t.press('Cancel update');
    assert(t.dialog().open && t.dialog().textContent.includes('Cancelling…'));
    Object.assign(t.controller, {job: 'idle', installError: 'cancelled'});
    await t.tick();
    assert(!t.dialog().open);
    assert.deepEqual(t.toasts, [['Update cancelled.', 'ok']]);
    assert.equal(t.flashes.at(-1), null, 'nothing was installed, so no result is expected');

    // Every failure names the version that stays and offers another try.
    for (const error of ['busy', 'no_internet', 'server', 'no_clock', 'bad_file', 'no_build', 'changed', 'failed', 'new_reason']) {
      t = setup();
      await t.ui.open();
      t.controller.job = 'downloading';
      await t.press('Update now');
      Object.assign(t.controller, {job: 'idle', installError: error});
      await t.tick();
      assert(/2\.9\.0/.test(t.dialog().textContent), `${error}: ${t.dialog().textContent}`);
      await t.press('Try again');
      assert(t.dialog().textContent.includes('no warranty'), 'another try passes by the warning again');
      assert.equal(installs(t.asked).length, 1, 'and needs another tap');
    }

    // With the dialog closed the result is one line: someone may be brewing.
    t = setup();
    await t.ui.open();
    t.controller.job = 'downloading';
    await t.press('Update now');
    t.dialog().close();
    Object.assign(t.controller, {job: 'idle', installError: 'busy'});
    await t.tick();
    assert(!t.dialog().open && t.toasts.length === 1 && t.toasts[0][1] === 'error');

    // A beta, an untested build and one that already failed here each say so.
    t = setup();
    Object.assign(t.offer, {beta: true, untested: true, rolledBack: true});
    await t.ui.open();
    for (const words of ['Beta', 'test version', 'Nobody has confirmed', "didn't start properly"])
      assert(t.dialog().textContent.includes(words), words);

    // Home's card may be older than the controller's answer.
    t = setup();
    t.controller.offer = null;
    await t.ui.open();
    assert(t.dialog().textContent.includes("You're up to date.") && !t.dialog().textContent.includes('Update now'));

    // Another version comes out while someone reads the notes: the button still
    // asks for the one they read, and the controller decides.
    for (const next of ['2.11.0', null]) {
      t = setup();
      await t.ui.open();
      t.controller.offer = next && {...t.offer, version: next, build: next + '+99999999'};
      t.ui.applyStatus({...t.machine, update: {version: next}});
      await new Promise(setImmediate);
      await t.press('Update now');
      assert.deepEqual(installs(t.asked).map(({version}) => version), ['2.10.0']);
      assert.equal(t.flashes[0].version, '2.10.0+abcdef01');
    }
    // Back from the password, with nothing on offer any more.
    t = setup();
    t.machine.adminUnlocked = false;
    await t.ui.open();
    await t.press('Update now');
    t.controller.offer = null;
    t.ui.applyStatus({...t.machine, update: {version: ''}});
    await new Promise(setImmediate);
    await t.press('Back');
    assert(t.dialog().textContent.includes("You're up to date."));

    // The controller had no memory to start: its first answer already says so.
    t = setup();
    await t.ui.open();
    t.controller.installError = 'failed';
    await t.press('Update now');
    assert(t.dialog().textContent.includes("Couldn't install the update"));

    // It restarted between two polls: an idle controller without an error is the
    // new boot, never a failed update.
    t = setup();
    await t.ui.open();
    Object.assign(t.controller, {job: 'downloading', expectedBytes: 1000, receivedBytes: 900});
    await t.press('Update now');
    t.answers(() => refuse(0, 'unreachable'));
    await t.tick();
    t.answers(() => {});
    Object.assign(t.controller, {job: 'idle', installError: '', receivedBytes: 0, expectedBytes: 0, offer: null});
    await t.tick();
    assert.deepEqual(t.restarts, [[7, '2.10.0+abcdef01']]);
    assert(!t.dialog().open && t.toasts.length === 0 && t.flashes.at(-1) !== null);

    // Installed, and the restart never came: it isn't offered again.
    t = setup();
    t.controller.restartNeeded = true;
    await t.ui.open();
    assert(t.dialog().textContent.includes('Restart the controller to use it.') && !t.dialog().textContent.includes('Update now'));

    // Admin: every state has its sentence.
    const admin = async (change, machineChange = {}) => {
      const page = setup();
      for (const id of ['updateState', 'updateWhen', 'updateOpen', 'updateCheck']) {
        const el = new El('p');
        el.id = id;
        el.append(new El('span'));
        body.append(el);
      }
      Object.assign(page.controller, change);
      Object.assign(page.machine, machineChange);
      await page.ui.refresh();
      return ['updateState', 'updateWhen'].map((id) => byId(id).textContent)
          .concat(!byId('updateOpen').hidden, !byId('updateCheck').hidden && !byId('updateCheck').disabled);
    };
    const none = {offer: null}, seen = 'You have version 2.9.0 · Checked on ';
    const states = [
      [{}, ['Version 2.10.0 is available.', seen, true, false]],
      [none, ["You're up to date.", seen, false, true]],
      [{...none, checkedAtUtcSec: 0}, ['You have version 2.9.0.', 'Not checked yet.', false, true]],
      [{...none, runningBeta: true}, ['You have a beta version', seen, false, true]],
      [{...none, runningBeta: true, includeBeta: true}, ["You're up to date.", seen, false, true]],
      [{...none, checkError: 'no_internet'}, ["Couldn't check for updates. Make sure", seen, false, true]],
      [{...none, checkError: 'server'}, ["because GitHub isn't answering", seen, false, true]],
      [{...none, checkError: 'no_clock'}, ["doesn't know the time yet", seen, false, true]],
      [{...none, checkError: 'no_build'}, ["doesn't include a file for your machine", seen, false, true]],
      [{...none, checkError: 'bad_file'}, ["Couldn't check for updates. Try again later.", seen, false, true]],
      [{...none, job: 'checking'}, ['Checking…', seen, false, false]],
      [{job: 'downloading'}, ['Updating to version 2.10.0', seen, true, false]],
      [{restartNeeded: true}, ['Restart the controller to use it.', seen, false, true]],
      [{...none, restartNeeded: true}, ['Restart the controller to use it.', seen, false, true]],
      [{...none, supported: false, checkedAtUtcSec: 0}, ['You have version 2.9.0.', 'install updates from a file', false, false]],
    ];
    for (const [change, [stateText, when, open, canCheck]] of states) {
      const got = await admin(change);
      assert(got[0].includes(stateText) && got[1].includes(when), `${JSON.stringify(change)}: ${got}`);
      assert.deepEqual(got.slice(2), [open, canCheck], JSON.stringify(change));
    }
    // Install from a file: a wrong file never reaches the controller, and the
    // right one passes by its facts and the warning before anything is sent.
    const running = {arch: 'n16r8', hardware: 'relay-r1', machine: 'acme-micra-r1', version: '2.9.0+11223344', packed: 20900};
    const problem = new Function(viewJs.admin.match(/function otaFileProblem[\s\S]*?\n}\n/)[0] +
        ';return otaFileProblem;')();
    const file = (change = {}) => {
      const page = setup(), sent = [];
      let identity = {...running, version: '2.10.0+abcdef01', packed: 21000, imageSha256: 'cd'.repeat(32), ...change};
      const ota = {state: 'idle', status: () => ({state: ota.state, running}), sent, problem, run: async () => {},
        read: async () => { if (identity.error) throw Object.assign(new Error(identity.error), identity); return identity; },
        install: async (files, flow) => { sent.push(files[0].name); await ota.run(flow); }};
      const pick = async (chosen = {name: 'mine-ota.bin', size: 50}) => {
        const input = page.dialog().find((el) => el.tag === 'input' && el.type === 'file');
        input.files = [chosen];
        await input.onchange();
      };
      page.ui.openFile(ota);
      return {...page, ota, sent, pick, use: (next) => { identity = {...identity, error: '', ...next}; },
        says: (words) => assert(page.dialog().textContent.includes(words), `${words}: ${page.dialog().textContent}`)};
    };
    const button = (words) => t.dialog().find((el) => el.tag === 'button' && el.textContent === words);
    const anyway = 'install it at your own risk', box = () => t.dialog().find((el) => el.type === 'checkbox');
    const older = {packed: 20800, version: '2.8.0+99999999'};
    // Every reason is listed, worst first. Another board has no way on.
    for (const [change, reasons, detail, risky] of [
      [{machine: 'other'}, ["It's for another machine"], 'You have the firmware for the', true],
      [{machine: 'acme-micra-r2'}, ["It's for another revision of your machine"], 'over USB once', true],
      [{full: true}, ["It's the file for USB"], 'ends in -ota.bin', true],
      [older, ["It's older than your version"], 'You have version 2.9.0.', true],
      [{...older, full: true, machine: 'other'},
        ["It's for another machine", "It's the file for USB", "It's older than your version"], 'You have the firmware for the', true],
      [{hardware: 'other'}, ["It's for another controller board"], 'Choose the file for your board', false],
      [{arch: 'n8r2'}, ["It's for another controller board"], 'Choose the file for your board', false],
      [{hardware: 'relay-r2'}, ["It's for another revision of your board"], 'over USB once', false],
      [{...older, hardware: 'other', machine: 'other'},
        ["It's for another controller board", "It's for another machine", "It's older than your version"],
        'Choose the file for your board', false],
    ]) {
      t = file(change);
      t.says('Choose a file');
      await t.pick();
      const name = JSON.stringify(change);
      t.says("This file doesn't match your controller"); t.says(detail);
      assert.deepEqual(t.dialog().find((el) => el.className === 'updWhy').children.map((el) => el.textContent), reasons, name);
      assert(!button('Install and restart'), name);
      assert.equal(!!button(anyway), risky, name);
      if (risky) {
        await t.press(anyway);
        t.says('High risk'); t.says('recover it over USB'); t.says('no warranty');
        assert.equal(t.dialog().textContent.includes('hot water can keep running'), 'machine' in change, name);
        assert.equal(t.dialog().textContent.includes('can damage your settings'), 'packed' in change, name);
        assert.equal(t.dialog().textContent.includes('Over Wi-Fi only the firmware'), !!change.full, name);
        assert(button('Install and restart').disabled, name);
        t.ui.openFile(t.ota);
      }
      assert.equal(t.sent.length, 0);
      t.use({...running, version: '2.10.0+abcdef01', packed: 21000, full: false});
      await t.pick();
      t.says('Install version 2.10.0?');
    }
    // What can't be read says why, and the right file still follows.
    for (const [change, title, detail] of [
      [{error: 'This file only works over USB.'}, 'This file only works over USB', 'ends in -ota.bin'],
      [{error: 'x', tooLarge: 'That file is too big.'}, 'This file is too large', 'That file is too big.'],
    ]) {
      t = file(change);
      await t.pick();
      t.says(title); t.says(detail);
      assert(!button(anyway) && !button('Install and restart'), title);
    }

    // At their own risk: nothing is sent before the box is ticked, and never during a shot.
    t = file({machine: 'acme-mini-r'});
    t.machine.rolledBackImage = 'cd'.repeat(8);
    await t.pick();
    await t.press(anyway);
    t.says('This fileAcme Mini R'); t.says('InstalledAcme Micra');
    t.says("didn't start properly on your controller before");
    const tick = (checked) => { box().checked = checked; box().onchange(); return button('Install and restart').disabled; };
    assert.deepEqual([tick(true), tick(false), tick(true)], [false, true, false]);
    for (const [idle, locked] of [[false, true], [true, false]]) {
      t.machine.configMutable = idle;
      t.ui.applyStatus(t.machine);
      assert.equal(button('Install and restart').disabled, locked);
    }
    // They accepted this image with these differences, and nothing else.
    const accepted = [];
    t.ota.run = async (flow) => { accepted.push(flow.accepted); flow.say('The upload stopped.', 'error'); };
    await t.press('Install and restart');
    assert.deepEqual(JSON.parse(accepted[0]), ['cd'.repeat(32), [{key: 'machine', file: 'acme-mini-r', installed: 'acme-micra'}]]);
    await t.press('Try again');
    assert(!box().checked && button('Install and restart').disabled, 'each try is accepted again');
    // The controller changed meanwhile: back to the reasons, not to a plain error.
    tick(true);
    t.ota.run = async (flow) => { flow.mismatch = true; flow.say('It changed.', 'error'); };
    await t.press('Install and restart');
    t.says("This file doesn't match your controller");
    // An image left waiting has no file name.
    let installed = 0;
    t.ui.showRisk({version: '2.8.0', imageSha256: 'ee'}, [{key: 'machineRevision', file: undefined, installed: '1'}], '',
        () => installed++);
    t.says('No revision'); t.says('Revision 1');
    tick(true);
    await t.press('Install and restart');
    assert.equal(installed, 1);

    t = file({packed: 20900, version: '2.9.0+99999999'});
    await t.pick();
    t.says('Install version 2.9.0?');
    t.says('mine-ota.bin');
    assert(!box(), 'a file that matches asks for nothing else');
    const facts = t.dialog().textContent;
    assert(facts.indexOf('no warranty') > 0 && facts.indexOf('no warranty') < facts.indexOf('Install and restart'));
    t.machine.configMutable = false;
    t.ui.applyStatus(t.machine);
    assert(t.dialog().find((el) => el.tag === 'button' && el.textContent === 'Install and restart').disabled);
    t.machine.configMutable = true;
    t.ui.applyStatus(t.machine);
    assert.equal(t.sent.length, 0);
    // A failure stays in the dialog, and another try passes by the warning again.
    t.ota.run = async (flow) => {
      assert.equal(flow.accepted, undefined);
      flow.progress(40);
      assert.equal(t.dialog().querySelector('progress').value, 40);
      t.says('Sending it to your controller…');
      flow.say('The upload stopped.', 'error');
    };
    await t.press('Install and restart');
    t.says("Couldn't install the update"); t.says('The upload stopped.');
    await t.press('Try again');
    t.says('no warranty');
    assert.equal(t.sent.length, 1);
    // Cancelled: the controller is told, and the page says so in one line.
    t.ota.run = async (flow) => {
      await t.press('Cancel update');
      assert(flow.cancelled);
      t.says('Cancelling…');
    };
    await t.press('Install and restart');
    assert(!t.dialog().open);
    assert.deepEqual(t.toasts, [['Update cancelled.', 'ok']]);
    // Someone closed the dialog and looked at something else meanwhile.
    t.ui.openFile(t.ota);
    await t.pick();
    t.ota.run = async (flow) => {
      t.dialog().close();
      await t.ui.open();
      flow.progress(70);
      flow.installing();
    };
    await t.press('Install and restart');
    assert(!t.dialog().open && t.toasts.length === 1, 'the restart takes over the page');
    // Installed: the restart takes over the page.
    t.ui.openFile(t.ota);
    await t.pick();
    t.ota.run = async (flow) => { flow.installing(); t.says('Almost done…'); };
    await t.press('Install and restart');
    assert(!t.dialog().open && t.toasts.length === 1);

    const busy = await admin(none, {configMutable: false});
    assert(busy[1].includes('when your machine is idle') && !busy[3]);
  })();

  // The daily check stays out of the way of the machine, the radio and recovery.
  const firmware = fs.readFileSync(path.join(sketchDir, 'network/OpenBrewByWeightOnlineUpdate.inc'), 'utf8');
  const method = (name) => {
    const start = firmware.indexOf('OpenBrewByWeightNetwork::' + name + '(');
    assert(start > 0, name);
    return firmware.slice(start, firmware.indexOf('\n}\n', start));
  };
  const daily = method('serviceOnlineUpdate'), start = daily.indexOf('startOnlineUpdate("", true)');
  for (const guard of ['firmwareCompatibilityMode()', 'currentSafetyResetIsUnsafe()', '!online', 'updateCheckEnabled',
    'outboundScaleInhibited()', 'scaleConnecting_', '!onlineUpdateAllowed()', '!ota.confirmed', 'ota.busy', 'ota.imagePending'])
    assert(daily.includes(guard) && daily.indexOf(guard) < start, `the daily check waits for ${guard}`);
  assert(daily.indexOf('schedule.due(now)') < daily.lastIndexOf('updateCheckEnabled'),
      'the schedule sees every tick, also with the setting off');
  // No connection starts while a scale is being found, not even after waiting.
  const link = firmware.slice(firmware.indexOf('class OnlineUpdateHttp'), firmware.indexOf('OpenBrewByWeightNetwork::stationOnline('));
  assert(/while \(!mayConnect\(\)\) \{\s*if \(!waiting\(waitingAtMs, ONLINE_UPDATE_CONNECT_MS\)\) return 0;/.test(link) &&
      /mayConnect\(\) const \{ return network_\.stationOnline\(\) && !outboundScaleInhibited\(\); \}/.test(link));
  // A kept connection is only a shortcut: its last answer is read to the end first, and
  // when it doesn't answer, a new one asks again and waits its turn like the first.
  assert(/for \(bool reuse = true;; reuse = false\) \{[\s\S]*!mayConnect\(\)[\s\S]*reuse && finishAnswer\(\) &&\s*esp_http_client_set_url/.test(link) &&
      link.includes('if (status != 0 || !reused || stop() != OnlineUpdateError::NONE) return status;') &&
      link.includes('esp_http_client_delete_header(client, "Range")'));
  // Every wait of an install asks stop(), which keeps the machine's Bluetooth quiet.
  assert(/stop\(\) override \{\s*if \(install_\) outboundFirmwareUpdateAtMs\.store\(millis\(\)/.test(link));
  // Too little memory is its own failure, never "another one is running".
  const begin = method('startOnlineUpdate');
  assert.equal(begin.split('return false;').length, 2);
  assert(begin.includes('exchange(true)) return false;') && begin.includes('OnlineUpdateError::FAILED'));
  // Verifying GitHub's certificates must leave core 0's idle task its turns, and the
  // faster CPU clock ends with the task, also when the task can't start.
  assert(begin.includes('tskIDLE_PRIORITY + FW_UPDATE_TASK_PRIORITY_OFFSET'));
  assert.equal(firmware.split('powerUpdating.store(true').length, 2);
  assert(/^[\s\S]*powerUpdating\.store\(true[\s\S]*== pdPASS\)[\s\S]*powerUpdating\.store\(false/.test(begin));
  assert.equal(firmware.split('powerUpdating.store(false').length, 3);
  // Once the restart gave up, Home stops saying that it's updating.
  assert(/RESTARTING && restartPending/.test(method('onlineUpdateNotice')));
  for (const guard of ['controlAllowsConfiguration(', '!outboundShotActive', '!outboundRinseActive', '!outboundDripActive'])
    assert(method('onlineUpdateAllowed').includes(guard), `no update while ${guard}`);
}
