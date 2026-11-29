// The offline copy (records.js): through a paired companion, this browser
// keeps the companion archive's shots, traces and activations, so Shots and
// History open with nothing in reach as they do online. Its Stats header is
// the companion's port of the firmware's, held to the shared header vectors;
// its pages answer the views' ops as the companion's mux does, held to the
// shared page vectors; its sync follows the archive's index, asks nothing
// when nothing changed, nothing during a shot and nothing of the controller.
{
  const assert = require('assert').strict, vm = require('vm');
  const records = rawViewJs.records;
  const section = records.slice(records.indexOf('// The offline copy. Through a paired companion'),
      records.indexOf('// Rows kept only by the companion are marked so')).replace(/^export /gm, '');
  // An in-memory IndexedDB: values are cloned in and out, transactions
  // complete on the next turn, and a deleted database starts over.
  function fakeIndexedDb() {
    const dbs = new Map();
    return {
      dbs,
      deleteDatabase: (name) => dbs.delete(name),
      open(name) {
        const q = {};
        setImmediate(() => {
          const fresh = !dbs.has(name);
          if (fresh) dbs.set(name, new Map());
          const stores = dbs.get(name);
          q.result = {
            createObjectStore: (store, options = {}) =>
              stores.set(store, {keyPath: options.keyPath, data: new Map()}),
            transaction() {
              const tx = {
                objectStore(store) {
                  const s = stores.get(store);
                  return {
                    get: (k) => ({result: structuredClone(s.data.get(k))}),
                    getAll: () => ({result: [...s.data.values()].map((v) => structuredClone(v))}),
                    put: (v, k) => (s.data.set(s.keyPath ? v[s.keyPath] : k, structuredClone(v)), {}),
                    delete: (k) => (s.data.delete(k), {}),
                  };
                },
              };
              setImmediate(() => tx.oncomplete?.());
              return tx;
            },
            close() {},
          };
          if (fresh) q.onupgradeneeded?.();
          q.onsuccess?.();
        });
        return q;
      },
    };
  }
  // A companion archive answering the copy routes, counting each request.
  function fakeCompanion() {
    const archive = {shots: new Map(), history: new Map(), generations: [{generation: 1, current: true}],
      holes: []};
    const asked = [];
    const index = (store) => ({
      rows: [...archive[store].values()].sort((a, b) => b.g - a.g || b.id - a.id)
          .map((r) => [r.g, r.id, r.rev, r.flags]),
      generations: archive.generations, holes: archive.holes,
    });
    const answer = async (path) => {
      asked.push(path);
      if (archive.fail) throw Object.assign(Error(archive.fail.message), archive.fail);
      const [, store, rest] = /^copy\/(shots|history)(.*)$/.exec(path);
      if (rest.startsWith('/rows?keys=')) {
        const keys = rest.slice(11).split(',');
        assert(keys.length <= 50, 'a batch asks at most 50 rows');
        if (archive.cut && !--archive.cut) throw Error('the network dropped');
        return {rows: keys.filter((k) => archive[store].has(k)).map((k) => {
          const r = archive[store].get(k);
          return {g: r.g, id: r.id, body: r.body, trace: r.trace ? Buffer.from(r.trace).toString('base64') : null};
        })};
      }
      const sum = zlib.crc32(JSON.stringify(index(store)));
      return rest === `?sum=${sum}` ? {sum, same: true} : {sum, ...index(store)};
    };
    return {archive, asked, answer};
  }
  function copyHarness(options = {}) {
    const idb = options.idb || fakeIndexedDb(), companion = options.companion || fakeCompanion();
    const frames = [], notes = [];
    const R = {
      offlineView: false, bootId: 43, presetState: {activeId: 1, items: []},
      companionHere: async () => options.here === undefined
        ? {paired: true, archive: {on: true, copy: 1}} : options.here,
      offlineCopyAllowed: () => options.allowed ?? true,
      noteOfflineCopy: (facts) => notes.push(facts),
      offlineCopy: () => notes.at(-1) || null,
      homeStatusCache: () => null,
      shotRunning: () => !!options.shot?.(),
      sleep: async () => options.slept?.(),
      paint: (fn) => fn(),
      deliverUiFrame: (frame) => frames.push(structuredClone(frame)),
      enterOfflineView: () => (R.offlineView = true),
    };
    const copy = new Function('R', 'companionArchive', 'indexedDB', 'navigator', 'window', `${section}
        return {syncCopy, copyTx, copyGet, copyTrace, copyVocabulary, copyStats, openOfflineCopy,
          offlineOp, statsHeaderOf, scaleKey, printed};`)(
        R, companion.answer, idb, {serviceWorker: {controller: 'worker' in options ? options.worker : {}}}, {indexedDB: idb});
    return {...copy, R, idb, companion, frames, notes};
  }
  const flush = async () => {
    for (let i = 0; i < 12; i++) await new Promise((resolve) => setImmediate(resolve));
  };

  // The header: every shared vector, windows and day ranges.
  const header = copyHarness();
  const headers = JSON.parse(fs.readFileSync(
      path.join(sketchDir, '..', 'docs', 'schemas', 'stats-header-v1.vectors.json'), 'utf8'));
  for (const c of headers.cases)
    assert.deepEqual(header.statsHeaderOf(c.rows, c.window, c.presetId, c.days || null), c.header, c.name);
  // A scale's key is the firmware's CRC-32 register; printed values round
  // half to even on an exact tie, as printf does.
  for (const name of ['Lunar', 'Pearl S', '', 'Café ☕'])
    assert.equal(header.scaleKey(name), (zlib.crc32(Buffer.from(name)) ^ 0xFFFFFFFF) >>> 0, name);
  assert.deepEqual([[0.125, 2], [0.375, 2], [0.25, 1], [0.75, 1], [2.35, 1], [1.115, 2], [28.6, 1]]
      .map(([v, p]) => header.printed(v, p)), [0.12, 0.38, 0.2, 0.8, 2.4, 1.11, 28.6]);

  // Pages: the shared page vectors over the same records, as copy rows.
  const pages = JSON.parse(fs.readFileSync(
      path.join(sketchDir, '..', 'docs', 'schemas', 'companion-records-v1.vectors.json'), 'utf8')).cases;
  const bodies = (name) => {
    const frames = pages.find((c) => c.name === name).frames.map((f) => JSON.parse(f).f);
    const cols = frames[0].cols?.split(',');
    return frames.flatMap((f) => f.rows || f.records)
        .map((r) => (cols ? {...Object.fromEntries(cols.map((k, i) => [k, r[i]])), ...r.at(-1)} : r));
  };
  const rows = (store, list) => list.map((body) => ({k: '1:' + body.id, g: 1, id: body.id, flags: 0,
    s: '1:0', body}));
  const pageHarness = copyHarness();
  await pageHarness.copyTx(['shots', 'history'], 'readwrite', (tx) => {
    for (const r of rows('shots', bodies('fetch_shots'))) tx.objectStore('shots').put(r);
    for (const r of rows('history', bodies('fetch_history'))) tx.objectStore('history').put(r);
  });
  const parsed = (frames, kind) => {
    const first = frames[0];
    const cols = first.cols?.split(',');
    const list = frames.flatMap((f) => f.rows || f.records).map((r) => (Array.isArray(r)
      ? {...Object.fromEntries(cols.map((k, i) => [k, r[i]])), ...r.at(-1)} : r));
    const kept = ['snapshot', 'total', 'offset', 'limit', 'hasMore', ...(kind === 'stats' ? ['good', 'stats'] : [])];
    return {...Object.fromEntries(kept.map((k) => [k, first[k]])), list};
  };
  for (const c of pages.filter((c) => c.name.startsWith('page_') && c.name !== 'page_stats_home_fetch')) {
    const {active, view: _view, ...op} = c.request;
    pageHarness.R.presetState.activeId = active ?? 1;
    pageHarness.frames.length = 0;
    pageHarness.offlineOp(op);
    await flush();
    assert.equal(pageHarness.frames.length, 1, c.name);
    const want = parsed(c.frames.map((f) => JSON.parse(f)), op.op);
    assert.deepEqual(parsed(pageHarness.frames, op.op), want, c.name);
  }
  // A window or preset change re-serves the standing page with its request;
  // a subscription resets what it leaves out; a fetch keeps the standing filter.
  const views = pageHarness.frames;
  views.length = 0;
  pageHarness.offlineOp({op: 'stats', on: true, request: 7, offset: 0, limit: 10, sort: 'date', dir: 'desc',
    filter: {result: ['fast']}});
  pageHarness.offlineOp({op: 'stats', on: true, days: [20000, 20001]});
  pageHarness.offlineOp({op: 'stats', on: true, fetch: true, request: 8, offset: 1, limit: 10});
  pageHarness.offlineOp({op: 'stats', on: true, request: 9, offset: 0, limit: 10, sort: 'date', dir: 'desc'});
  pageHarness.offlineOp({op: 'diagnostic', on: true});
  await flush();
  assert.deepEqual(views.map((f) => [f.request, f.snapshot, f.total]), [[7, true, 3], [7, false, 3],
    [8, false, 3], [9, true, 11]]);
  assert.equal(views[1].stats.shotCount, 0, 'the days without shots');
  assert(views.every((f, i) => !i || f.seq > views[i - 1].seq), 'each Stats page a newer seq');
  // The whole-history header's answer over the copy.
  const answered = await pageHarness.copyStats('stats?result=fast&window=1000&active=0&epoch=5');
  assert.deepEqual([answered.good, answered.epoch], [3, 5]);
  assert.deepEqual(answered.stats, pageHarness.statsHeaderOf(bodies('fetch_shots'), 1000, 0, null));

  // Sync: the first pass fetches every row in batches with its trace; an
  // unchanged archive costs one answer per store; a change fetches only the
  // changed and new rows and drops the deleted ones.
  const sync = copyHarness();
  const {archive, asked} = sync.companion;
  for (let id = 1; id <= 120; id++)
    archive.shots.set('1:' + id, {g: 1, id, rev: id, flags: 2,
      body: {id, bootId: 4, endedAtMs: 1000 * id, rating: 0}, trace: [id % 256, 1, 2]});
  for (let id = 1; id <= 3; id++)
    archive.history.set('1:' + id, {g: 1, id, rev: id, flags: 0, body: {id, type: 'shot'}});
  await sync.syncCopy();
  assert.deepEqual(asked.map((p) => p.replace(/keys=.*/, 'keys')), ['copy/history?sum=',
    'copy/history/rows?keys', 'copy/shots?sum=', 'copy/shots/rows?keys', 'copy/shots/rows?keys',
    'copy/shots/rows?keys']);
  assert.deepEqual([sync.notes.at(-1).shots, sync.notes.at(-1).history], [120, 3]);
  assert.deepEqual([...new Uint8Array(await sync.copyTrace({id: 7, bootId: 4, endedAtMs: 7000}))], [7, 1, 2]);
  asked.length = 0;
  await sync.syncCopy();
  assert.deepEqual(asked.map((p) => p.split('=')[0]), ['copy/history?sum', 'copy/shots?sum'],
      'unchanged: one small answer per store');
  archive.shots.get('1:5').rev = 500;
  archive.shots.delete('1:6');
  archive.shots.set('2:1', {g: 2, id: 1, rev: 1, flags: 1, body: {id: 1, bootId: 5, endedAtMs: 9}});
  archive.generations = [{generation: 2, current: true}, {generation: 1}];
  asked.length = 0;
  await sync.syncCopy();
  assert.deepEqual(asked.filter((p) => p.includes('rows')), ['copy/shots/rows?keys=2:1,1:5']);
  const held = await sync.copyTx('shots', 'readonly', (tx) => tx.objectStore('shots').getAll());
  assert.equal(held.length, 120);
  assert(!held.some((r) => r.k === '1:6') && held.find((r) => r.k === '1:5').s === '500:2');
  assert.equal(await sync.copyTrace({id: 6, bootId: 4, endedAtMs: 6000}), null, 'a deleted shot\'s trace goes');
  // An interrupted pass keeps what it stored and resumes with the rest.
  for (let id = 121; id <= 200; id++)
    archive.shots.set('2:' + id, {g: 2, id, rev: 1, flags: 0, body: {id, bootId: 5, endedAtMs: id}});
  archive.cut = 2;
  asked.length = 0;
  await sync.syncCopy();
  assert(sync.notes.at(-1).failed, 'a failed pass is noted for Diagnostic');
  asked.length = 0;
  await sync.syncCopy();
  assert.deepEqual(asked.filter((p) => p.includes('rows')).map((p) => p.split(',').length), [30],
      'only the rows the interrupted pass missed');
  // Never during a shot: the pass waits for it to end, asking nothing.
  let running = true;
  const waiting = copyHarness({shot: () => running, slept: () => {
    assert.equal(waiting.companion.asked.length, 0, 'nothing is asked during a shot');
    running = false;
  }});
  await waiting.syncCopy();
  assert.equal(waiting.companion.asked.length, 2);
  // Not through a companion: nothing asked, nothing erased; an unpaired
  // companion, its archive off, a sign-in not remembered or an ARCHIVE_OFF
  // answer erase the copy; without a service worker nothing is kept.
  for (const [here, allowed, worker, erased] of [[null, true, {}, false],
    [{paired: false, archive: {on: true, copy: 1}}, true, {}, true],
    [{paired: true, archive: {on: false, copy: 1}}, true, {}, true],
    [{paired: true, archive: {on: true, copy: 1}}, false, {}, true],
    [{paired: true, archive: {on: true}}, true, {}, false],
    [{paired: true, archive: {on: true, copy: 1}}, true, null, false]]) {
    const gated = copyHarness({here, allowed, worker});
    await gated.syncCopy();
    assert.deepEqual([gated.companion.asked.length, gated.notes.includes(null)], [0, erased],
        JSON.stringify([here, allowed, worker]));
  }
  const off = copyHarness();
  off.companion.archive.fail = {message: 'off', error: 'ARCHIVE_OFF'};
  await off.syncCopy();
  assert.deepEqual(off.notes, [null], 'the archive switched off erases the copy');
  // Opening it: the saved preset names stand in, then the copy catches up.
  await sync.copyTx('meta', 'readwrite', (tx) => tx.objectStore('meta').put({activeId: 3,
    items: [{id: 3, name: 'House'}]}, 'view'));
  await sync.openOfflineCopy();
  assert.deepEqual([sync.R.offlineView, sync.R.presetState.activeId], [true, 3]);
  // The trace vocabulary is kept only once there is a copy.
  const vocab = {version: 2};
  assert.equal(header.copyVocabulary(vocab), vocab);
  assert.equal(header.idb.dbs.size, 0, 'no copy: no database');
  assert.equal(sync.copyVocabulary(vocab), vocab);
  await flush();
  assert.deepEqual(await sync.copyVocabulary(), vocab);
}
// The runtime side: the marker and its privacy, the overlay's offer, the
// local socket, reconnecting from any other page, and the guards offline.
{
  const assert = require('assert').strict, vm = require('vm');
  const block = runtimeJs.slice(runtimeJs.indexOf('// Offline: with nothing in reach'),
      runtimeJs.indexOf('// After the first view paints'));
  const storage = (items = {}) => ({getItem: (k) => items[k] ?? null, setItem: (k, v) => (items[k] = v),
    removeItem: (k) => delete items[k], items});
  const events = [], timers = [];
  const button = {hidden: true};
  const context = vm.createContext({
    localStorage: storage(), indexedDB: {deleteDatabase: (name) => events.push('delete ' + name)},
    navigator: {serviceWorker: {controller: {}}, storage: {persist: async () => events.push('persist')}},
    setTimeout: (fn, ms, ...args) => timers.push([fn, ms, args]), clearTimeout: () => (timers.length = 0),
    document: {hidden: false, body: {classList: {add: (c) => events.push('+' + c), remove: (c) => events.push('-' + c),
      contains: () => true}}},
    $: (id) => (id === 'webUiOffline' ? button : null), uiState: {companionHere: null},
    SESSION_KEY: 'obbwSession', session: '', sessionToken: () => context.session,
    companionHere: async () => context.here, ensureViewHook: async () => ({openOffline: () => events.push('open')}),
    message: (text) => events.push(text), clearMessage: () => events.push('clear'),
    stopUiStream: () => { events.push('stop'); context.shotWs = null; },
    hideInactiveOverlay: () => events.push('hide'), showInactiveOverlay: () => events.push('overlay'),
    routeRendererHook: (path) => events.push('route ' + path),
    claimWebUiOwnership: (claimed, quiet) => events.push(quiet ? 'quiet claim' : 'claim'),
    webUiPollingActive: () => false, sub: (t, v) => t + v, __WEBUI_TEXT__: (k) => k,
    location: {pathname: '/settings'}, shotWs: null});
  vm.runInContext(block + ';this.api = {offlineCopy, noteOfflineCopy, offerOfflineView, enterOfflineView, ' +
      'leaveOfflineView, closeOfflinePage, recordsActive, offlineCopyAllowed, retryOnline, ' +
      'view: () => offlineView};', context);
  const {api} = context;
  assert.equal(api.offlineCopy(), null);
  api.noteOfflineCopy({at: 1, shots: 2, history: 0});
  assert.deepEqual(JSON.parse(context.localStorage.items.obbwCopy), {at: 1, shots: 2, history: 0, auth: false});
  assert(events.includes('persist'), 'the first copy asks to be kept');
  api.offerOfflineView(true);
  assert.equal(button.hidden, false, 'a copy with records is offered with nothing in reach');
  api.offerOfflineView(false);
  assert.equal(button.hidden, true);
  // With a Web UI password, only a remembered sign-in keeps and reads it.
  context.session = 'token';
  assert.equal(api.offlineCopyAllowed(), false);
  api.noteOfflineCopy({at: 2, shots: 2, history: 0});
  context.session = '';
  assert.equal(api.offlineCopy(), null, 'a copy kept for a sign-in this browser forgot is never read');
  context.localStorage.items.obbwSession = 'token';
  assert.equal(api.offlineCopy().at, 2);
  api.noteOfflineCopy(null);
  assert(!('obbwCopy' in context.localStorage.items) && events.includes('delete obbw-copy'));
  // An empty copy is offered when the companion's archive holds records for it.
  context.here = {paired: true, archive: {on: true, copy: 1, available: true, shotsTotal: 3}};
  api.offerOfflineView(true);
  await new Promise((resolve) => setImmediate(resolve));
  assert.equal(button.hidden, false);
  context.here = {paired: true, archive: {on: true, available: true, shotsTotal: 3}};
  api.offerOfflineView(true);
  await new Promise((resolve) => setImmediate(resolve));
  assert.equal(button.hidden, true, 'an older companion keeps no copy');
  // The local socket: ops go to the copy; Shots opens unless History was open.
  const sent = [];
  events.length = 0;
  api.enterOfflineView((op) => sent.push(op));
  context.shotWs.send('{"op":"stats","on":true}');
  assert.deepEqual([JSON.stringify(sent), api.view(), api.recordsActive()], ['[{"op":"stats","on":true}]', true, true]);
  assert.deepEqual(events, ['stop', '+offlineView', 'hide', 'route /stats']);
  // Back in reach, it comes online on its own: a quiet Reload every 30 s while
  // shown, and right away when the page shows again; a hidden page waits.
  assert.deepEqual(timers.map(([, ms]) => ms), [3e4], 'entering waits before the first try');
  events.length = 0;
  timers[0][0](...timers[0][2]);
  assert.deepEqual([events, timers.map(([, ms]) => ms)], [['quiet claim'], [3e4]]);
  context.document.hidden = true;
  api.retryOnline(true);
  assert.deepEqual([events, timers], [['quiet claim'], []], 'a hidden page tries nothing');
  context.document.hidden = false;
  events.length = 0;
  api.closeOfflinePage();
  assert.deepEqual(events, ['overlay', 'claim'], 'any other page tries Reload first');
  events.length = 0;
  api.retryOnline(true);
  api.leaveOfflineView();
  api.leaveOfflineView();
  assert.deepEqual([events, context.shotWs, api.recordsActive(), timers],
      [['quiet claim', '-offlineView', 'clear', 'stop'], null, false, []], 'leaving stops the tries');
  api.retryOnline(true);
  assert.deepEqual([events.length, timers], [4, []], 'online, nothing retries');
  // A reconnect leaves offline before the real socket opens; a sign-in prompt
  // erases the copy; offline, pages from the copy neither clear the message nor
  // count as reach, the page's visibility changes nothing, and no shot runs.
  assert(codeIncludes(blockAt(runtimeJs, 'async function claimWebUiOwnership('),
      'webUiInactiveReason = ""; leaveOfflineView(); resetWebUiInactivity(); startUiStream();'));
  assert(codeIncludes(blockAt(runtimeJs, 'async function showSignIn('), 'noteOfflineCopy(null);'));
  assert(codeIncludes(blockAt(runtimeJs, 'function noteReachOk('), 'if (offlineView) return;'));
  assert(codeIncludes(blockAt(runtimeJs, 'function onPageVisibility('),
      'if (offlineView) return retryOnline(true); if (document.hidden) {'));
  assert(codeIncludes(blockAt(runtimeJs, 'async function claimWebUiOwnership('), 'if (rec || quiet) return;'));
  assert(codeIncludes(runtimeJs, 'window.addEventListener("online", () => retryOnline(true));'));
  assert(codeIncludes(blockAt(runtimeJs, 'function shotRunning('), 'if (offlineView) return false;'));
  // The route: offline, the record pages start on the copy; any other page reconnects.
  assert(codeIncludes(blockAt(appJsSource, 'async function renderRoute('),
      'if (R.offlineView) { await ready; if (seq !== routeSeq) return; R.hideHomeBoot(boot); ' +
      'if (!BUNDLES[view]) return R.closeOfflinePage(); R.offlineViewNote(); return (await ensureView(view)).start(); }'));
  // Diagnostic names what this browser keeps and why its last update failed.
  assert(partialHtml.diagnostic.includes('id="dUiCopy"') &&
      codeIncludes(blockAt(viewJs.diagnostic, 'function renderScreen('), 'const copy = R.offlineCopy();'));
}
