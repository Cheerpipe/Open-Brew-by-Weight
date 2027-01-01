{
  // Optional Web UI login: off by default, effective only with a non-factory
  // device password, sessions separate from the WebUI claim, and the
  // Integration API gated only while the login is on.
  const assert = require('assert').strict, vm = require('vm');
  const access = fs.readFileSync(
      path.join(sketchDir, 'network', 'OpenBrewByWeightWebAccessHttp.inc'), 'utf8');
  const core = fs.readFileSync(path.join(sketchDir, 'OpenBrewByWeightWebAccess.h'), 'utf8');
  const body = (source, marker) => {
    const start = source.indexOf(marker);
    assert.ok(start >= 0, `missing ${marker}`);
    return source.slice(start, source.indexOf('\n}\n', start));
  };

  assert.ok(body(access, 'bool OpenBrewByWeightNetwork::webAccessActive()')
      .includes('g_webAccess.stored.enabled != 0 && !passwordIsFactoryDefault(settings_)'),
      'The login must need a stored opt-in and a non-factory device password');
  const sessionGate = body(access, 'bool OpenBrewByWeightNetwork::webAccessSessionAllowed(');
  assert.ok(sessionGate.includes('if (!webAccessActive() || softApPeer(request)) return true;') &&
      body(access, 'bool OpenBrewByWeightNetwork::softApPeer(')
          .includes('socketServedBySoftAp(httpd_req_to_sockfd(request))'),
      'Login off and SoftAP setup peers need no session');
  assert.ok(body(network, 'bool OpenBrewByWeightNetwork::requireActiveWebUiClient(')
      .indexOf('webAccessSessionAllowed(request)') <
      body(network, 'bool OpenBrewByWeightNetwork::requireActiveWebUiClient(').indexOf('webUiClaim(caller.relayed)'),
      'Every claimed API route checks the session before the claim');
  assert.ok(body(network, 'esp_err_t OpenBrewByWeightNetwork::claimHandler(')
      .includes('webAccessSessionAllowed(request)'), 'Claiming control needs a session');
  for (const route of ['{"/api/v1/auth", HTTP_GET, authStatusHandler, false, true}',
                       '{"/api/v1/auth/login", HTTP_POST, authLoginHandler, false, true}',
                       '{"/api/v1/auth/logout", HTTP_POST, authLogoutHandler, false, true}',
                       '{"/api/v1/auth/access", HTTP_POST, authAccessHandler}',
                       '{"/api/v1/auth/pairing", HTTP_POST, authPairingHandler}']) {
    assert.ok(network.includes(route), `Missing access route ${route}`);
  }
  assert.ok(network.includes('if (matched->open) return matched->handler(request);'));
  // Each browser keeps its own Home dismissals: the controller serves no
  // dismissal route and sends no dismissal record, the access note shows
  // whenever the login is off (SoftAP setup aside), and the record older
  // firmware kept for every browser goes at boot.
  assert.ok(!network.includes('/api/v1/auth/notice') && !network.includes('/api/v1/home/dismiss') &&
      !network.includes('"dismissed"') && !network.includes('\\"dismissed\\"') && !network.includes('noticeDismissed') &&
      network.includes('notice = !login && !session.fromSoftAp;') &&
      body(network, 'bool OpenBrewByWeightNetwork::begin(').includes('if (!eraseStaleCardDismissals()) {') &&
      core.includes('stored.reserved <= 1'), 'Home dismissals stay in the browser');
  // NET-02: every registered handler passes the DNS-rebinding Host gate
  // first; captive-probe hosts pass only while the SoftAP is up.
  const timed = body(network, 'esp_err_t timedHandler(');
  assert.ok(network.includes('descriptor.handler = timedHandler;') &&
      timed.includes('rejectForeignHost(request)') &&
      timed.indexOf('rejectForeignHost(request)') < timed.indexOf('request->user_ctx'));
  const hostGate = body(network, 'bool OpenBrewByWeightNetwork::rejectForeignHost(');
  assert.ok(hostGate.includes('webAccessHostAllowed(host, network.mdnsHost)') &&
      hostGate.includes('(network.apActive && captiveProbeHost(request) != nullptr)') &&
      hostGate.includes('logRefusedHost(host, network.mdnsHost)') &&
      hostGate.includes('"HOST_NOT_ALLOWED"'), 'Foreign Hosts are refused and logged');
  // NET-04: diagnostic mutations need Admin or the public Diagnostic page.
  const owned = body(network, 'esp_err_t OpenBrewByWeightNetwork::ownedApiHandler(');
  for (const handler of ['heapMapDownloadHandler', 'auditVerboseHandler', 'clearResetHistoryHandler',
                         'taskProfilerHandler', 'scaleProfileHandler', 'loopMaxResetHandler',
                         'scaleGapMaxResetHandler', 'scaleActionHandler']) {
    assert.match(owned, new RegExp(`${handler},\\s*false, false,\\s*true\\}`), handler);
  }
  assert.ok(codeIncludes(owned, 'if(matched->diagnostic&&!self.diagnosticPageEnabled()&&' +
      '!self.requireAdminUnlock(request)){'), 'Diagnostic routes check Admin or the public page');
  assert.ok(body(access, 'esp_err_t OpenBrewByWeightNetwork::authAccessHandler(')
      .includes('if (!self.requireAdminUnlock(request)) return ESP_OK;'),
      'Turning the login on or off stays inside an unlocked Admin');
  assert.ok(body(access, 'esp_err_t OpenBrewByWeightNetwork::authAccessHandler(')
      .includes('"FACTORY_PASSWORD"'), 'The factory password can never back a login');
  // One failure counter and cooldown for every device-password check.
  for (const handler of ['authLoginHandler', 'authAccessHandler', 'integrationAccessRoute']) {
    assert.ok(body(access, `OpenBrewByWeightNetwork::${handler}(`).includes('checkDevicePassword('));
  }
  assert.ok(body(network, 'esp_err_t OpenBrewByWeightNetwork::adminUnlockHandler(')
      .includes('self.checkDevicePassword(request, password)'));
  // OTA keeps its device-password and Admin-unlock paths; the password header
  // shares the sign-in cooldown and a browser also needs its sign-in.
  const otaAuth = body(network, 'bool OpenBrewByWeightNetwork::authorizeOtaRequest(');
  assert.ok(otaAuth.includes('checkDevicePassword(request, password) == PasswordCheck::OK') &&
      otaAuth.includes('adminUnlockAllowed(request) && webAccessSessionAllowed(request)'));

  // Factory-password restores turn the login off; a password change keeps
  // the session that asked for it and Home Assistant's token.
  assert.ok(network.includes('if (passwordIsFactoryDefault(settings_)) webAccessDisable(g_webAccess);'));
  assert.ok(network.includes('webAccessSignOut(keepValid ? keep : nullptr, false);'));
  assert.ok(network.includes("self.keepPasswordChangeSession(request, command.requestId);"));
  assert.ok(/RESET_NETWORK_AP\) \{\s*webAccessSignOut\(nullptr, true\);/.test(network));
  assert.ok(network.includes('g_webAccess = WebAccessState{};  // the durable reset erased its record'));
  const service = body(access, 'void OpenBrewByWeightNetwork::serviceWebAccess()');
  assert.ok(network.includes('serviceWebAccess();') && service.includes('networkFlashWriteAllowed()'),
      'The network task persists access state only through the shared flash-write gate');
  assert.ok(service.includes('webAccessRetryAtMs_ != 0 &&') && service.includes('webAccessRetryAtMs_ = 0;'),
      'A save retry must not stall saving once millis() passes 2^31');
  assert.ok(service.indexOf('if (!dirty) {') > 0 &&
      service.indexOf('if (!dirty) {') < service.indexOf('WebAccessStored stored;'),
      'A pass with nothing to save must not copy the sessions');
  assert.ok(network.includes('passwordKeepRequestId_ == command.requestId'),
      'Only the request that captured a session keeps it');
  assert.ok(fs.readFileSync(path.join(sketchDir, 'OpenBrewByWeightDurableStores.h'), 'utf8')
      .includes('!eraseWebAccessStored()'), 'Every factory reset erases the access record');

  // Tokens stay out of logs and URLs.
  assert.ok(!access.includes('serialTraceCategoryf('), 'Access logs never format values');
  assert.ok(!/session=|token=/.test(rawRuntimeJs), 'Session tokens never travel in a URL');
  assert.ok(core.includes('static_assert(sizeof(WebAccessStored) == 388'));

  // Integration API: info, exchange and pairing answer first; every other
  // route needs the Home Assistant token only while the login is on.
  const integration = body(access, 'bool OpenBrewByWeightNetwork::integrationAccessRoute(');
  for (const route of ['/api/v1/integration/info', '/api/v1/integration/auth',
                       '/api/v1/integration/pair']) {
    assert.ok(integration.includes(route), `Missing integration access route ${route}`);
  }
  assert.ok(integration.indexOf('if (!active) return false;') <
      integration.indexOf('readWebAccessToken(request, "Authorization", "Bearer ", token)'));
  // The Web UI's own Quick Settings calls use its session, not a bearer token.
  assert.ok(integration.includes('if (webAccessSessionAllowed(request)) return false;'));
  assert.ok(codeIncludes(rawRuntimeJs, 'command("/api/v1/integration/quick-settings"'));

  // The Home stream drives the notice and the pairing prompt.
  for (const field of ['access.login', 'access.notice', 'access.pairId', 'access.pairCode',
                       'access.pairRemainingS']) {
    assert.ok(network.includes(`delta.field("${field}"`), `Home stream misses ${field}`);
  }
  for (const id of ['id="webUiLogin"', 'id="loginRemember"', 'autocomplete="username"',
                    'id="pairDialog"', 'id="accessHint"', 'id="accessPanel"',
                    'id="loginEnabled"', 'id="loginSheet"']) {
    assert.ok(codeIncludes(ui, id), `Missing ${id}`);
  }
  assert.ok(codeIncludes(rawRuntimeJs, 'if (data.error === "AUTH_REQUIRED") showSignIn(true);'));
  // One device password: the confirmation sheet hides the change form, and
  // flipping the switch back cancels it.
  assert.ok(blockAt(viewJs.admin, 'function openLoginSheet(').includes('$("devicePasswordForm").classList.add("hidden")') &&
      blockAt(viewJs.admin, 'function closeLoginSheet(').includes('$("devicePasswordForm").classList.remove("hidden")') &&
      codeIncludes(viewJs.admin, '$("loginEnabled").checked === !!accessState.loginEnabled'));
  // Admin → Access lists every signed-in device by id (never by token), the
  // browser sends a label at sign-in, and one device signs out at a time.
  const accessStatus = body(access, 'bool OpenBrewByWeightNetwork::appendWebAccessStatus(');
  assert.ok(accessStatus.includes('\\"sessions\\":[') && accessStatus.includes('webAccessSessionId(g_webAccess, own)') &&
      !accessStatus.includes('formatWebAccessToken'));
  assert.ok(body(access, 'esp_err_t OpenBrewByWeightNetwork::authAccessHandler(')
      .includes('webAccessRevokeId(g_webAccess, body.id)'));
  assert.ok(core.includes('copyWebAccessLabel(stored.remembered[target].label, label)') &&
      core.includes('copyWebAccessLabel(target->label, label)'));
  assert.ok(codeIncludes(rawRuntimeJs, 'remember: $("loginRemember").checked, device: deviceLabel()'));
  const deviceRow = blockAt(viewJs.admin, 'function deviceRow(');
  assert.ok(deviceRow.includes('title.textContent = name') && deviceRow.includes('small.textContent = detail'),
      'Device labels are rendered as text');
  assert.ok(codeIncludes(ui, '<details id="accessDevices" class="cfgGroup hidden">'),
      'The device list is a collapsible accordion');
  assert.ok(body(access, 'esp_err_t OpenBrewByWeightNetwork::authAccessHandler(')
      .includes('webAccessRenameId(g_webAccess, body.id, body.device)') &&
      blockAt(viewJs.admin, 'function editDeviceName(').includes('input.replaceWith(title)'),
      'Device names are edited in place');
  assert.ok(blockAt(viewJs.admin, 'function renderAccessDevices(').includes('querySelector(".confirm, input")'),
      'Polls do not wipe a row that is asking for confirmation');
  // Sign out sits inline in the footer's firmware line, shown only with the
  // login on, and keeps the line height (no tap-size min-height there).
  assert.ok(codeIncludes(ui, 'id="footerSignOut"') &&
      blockAt(rawRuntimeJs, 'function renderHomeStream(').includes('session.hidden = !status.access?.login') &&
      css.includes('.pageFooter .textLock{min-width:0;min-height:0'));
  // The locked Admin page never announces the public factory password.
  assert.ok(!codeIncludes(ui, 'adminFactoryHint') && !codeIncludes(viewJs.admin, 'adminFactoryHint'));
  // Home's "Set up" lands on the Access panel once Admin is unlocked.
  assert.ok(codeIncludes(ui, 'href="/admin#accessPanel"') &&
      blockAt(viewJs.admin, 'function applyAdminStatus(').includes('location.hash'));
  assert.ok(blockAt(rawRuntimeJs, 'function renderHomeStream(').includes('applyPairingPrompt(status.access)') &&
      !blockAt(rawRuntimeJs, 'function applyCommonStatus(').includes('applyPairingPrompt'),
      'Only the Home stream drives the pairing prompt');

  // A remembered session goes to localStorage, a browser-only one to
  // sessionStorage, and every API request carries it.
  const store = () => {
    const values = new Map();
    return {getItem: (k) => values.get(k) ?? null, setItem: (k, v) => values.set(k, String(v)),
            removeItem: (k) => values.delete(k), values};
  };
  const context = vm.createContext({localStorage: store(), sessionStorage: store(),
    WEB_UI_CLIENT_HEADER: 'X-WebUI-Client', WEB_UI_SESSION_HEADER: 'X-WebUI-Session',
    SESSION_KEY: 'obbwSession', sessionMemory: '', webUiClientId: 'abc'});
  vm.runInContext(['function sessionToken(', 'function storeSession(', 'function webUiHeaders(']
      .map((marker) => blockAt(rawRuntimeJs, marker)).join('\n'), context);
  assert.deepEqual({...context.webUiHeaders()}, {'X-WebUI-Client': 'abc'});
  context.storeSession('t1', true);
  assert.equal(context.localStorage.values.get('obbwSession'), 't1');
  assert.equal({...context.webUiHeaders({a: 1})}['X-WebUI-Session'], 't1');
  context.storeSession('t2', false);
  assert.equal(context.localStorage.values.size, 0);
  assert.equal(context.sessionStorage.values.get('obbwSession'), 't2');
  context.storeSession('', false);
  assert.deepEqual({...context.webUiHeaders()}, {'X-WebUI-Client': 'abc'});
  // Through the companion every screen shares one session: Home names the
  // screen holding the Admin unlock or the override by the 8-hex FNV-1a of
  // its client id, and only that screen unlocks; the direct flags still win.
  vm.runInContext(rawRuntimeJs.slice(rawRuntimeJs.indexOf('const webUiScreen ='),
      rawRuntimeJs.indexOf('let webUiOwner =')).replace(/^const /gm, 'var '), context);
  assert.equal(context.webUiScreen, '1a47e90b', 'FNV-1a of "abc", lowercase and zero-padded');
  for (const [s, admin, override] of [
    [{adminUnlocked: true, webUiOverrideActive: true}, true, true],
    [{relay: {adminScreen: '1a47e90b', overrideScreen: ''}}, true, false],
    [{relay: {adminScreen: '00000000', overrideScreen: '1a47e90b'}}, false, true],
    [{relay: {adminScreen: '', overrideScreen: ''}}, false, false],
    [{}, false, false],
  ]) {
    assert.equal(context.adminUnlockedFor(s), admin, JSON.stringify(s));
    assert.equal(context.webUiOverrideFor(s), override, JSON.stringify(s));
  }
  for (const [source, needle] of [
    [rawRuntimeJs, 'const admin=adminUnlockedFor(s),'],
    [rawRuntimeJs, '(adminUnlockedFor(s)?s.bleScan'],
    [rawRuntimeJs, "if(v==='admin'&&adminUnlockedFor(s)){"],
    [viewJs.admin, 'const unlocked=R.adminUnlockedFor(s);'],
    [viewJs.admin, 'a=R.webUiOverrideFor(s)&&r>0,'],
    [viewJs.diagnostic, 'const u=R.adminUnlockedFor(s);'],
    [viewJs.diagnostic, '(R.adminUnlockedFor(s)||!!s.development)&&'],
  ])
    assert.ok(codeIncludes(source, needle), 'Admin unlock follows this screen: ' + needle);
  // A companion screen set aside for a direct page says so, with Reload.
  assert.ok(codeIncludes(rawRuntimeJs, 'deactivateWebUi(event.reason);') &&
      codeIncludes(blockAt(rawRuntimeJs, 'function deactivateWebUi(reason) {'),
          "if(reason==='direct')setInactiveHint(__WEBUI_TEXT__('runtime.opened_directly'));showInactiveOverlay();") &&
      codeIncludes(blockAt(rawRuntimeJs, 'function setInactiveHint(text) {'), 'h.dataset.d||=h.textContent'),
      'The direct takeover explains itself and the overlay keeps its own text');
  // Home cards show independently, each whenever its own condition holds, and
  // none waits for another or for the grind hint. Each browser keeps its own
  // dismissals; a close (×) stores its own at once and leaves an Undo strip.
  const order = ['rinseOffHint', 'rinseUnknownHint', 'laMarzoccoPolicyHint', 'laMarzoccoStandbyHint', 'laMarzoccoAccountHint', 'companionHint', 'scaleTimerHint', 'companionPairHint', 'accessHint', 'laMarzoccoCloudHint',
    'recipeHint', 'scaleOnlyHint'];
  const nodes = {grindHintCard: {hidden: true}};
  for (const id of order) nodes[id] = {hidden: true};
  const $ = (id) => nodes[id] ||= {textContent: '', hidden: false, dataset: {},
    classList: {toggle() {}, add() {}, remove() {}, contains: () => false}};
  const cards = new Map(), here = {companionHere: null};
  let recorded = false, pairable = false, cycle = '1/7', utc = 0;
  const closes = [];
  const home = {R: {$, applyHomeStatus() {}, reveal() {}, homeStatusCache: () => null, presetState: {items: []},
    deviceUtcSec: () => utc, deviceLocalSec: () => utc && utc + 3600,
    cardDismissed: (k) => cards.get(k) || '',
    dismissCard: (k, v = '1') => (v ? cards.set(k, v) : cards.delete(k)), shotRecorded: () => recorded,
    shotCycle: () => cycle, closeCard: (card, text, commit, undo) => closes.push({card, text, commit, undo}),
    controlsMutable: true, uiState: here, companionHere: () => Promise.resolve(here.companionHere),
    companionPairable: () => pairable, sub: (t, a) => t + ':' + a.join(','),
    plural: (t, ...a) => t.other + ':' + a.join(',')},
    document: {}, __LA_MARZOCCO__: false, __NATIVE_RINSE__: true, __WEBUI_TEXT__: (key) => key};
  vm.runInNewContext(viewJs.home.replace(/import\s*\*\s*as\s+R\s+from\s*['"][^'"]+['"];?/, '')
      .replace(/export /g, ''), home);
  const fresh = {access: {notice: true}, machineIntegration: 'la_marzocco_cloud', presetsTag: 7,
    laMarzocco: {accountConfigured: false}, config: {scaleMacCacheMode: 'prefer'}, scale: {preferredMac: 'AA'}};
  const shown = (s) => (home.applyStatus(s), order.filter((id) => !nodes[id].hidden));
  assert.deepEqual(shown(fresh), ['accessHint', 'laMarzoccoCloudHint', 'recipeHint', 'scaleOnlyHint']);
  assert.deepEqual(shown({...fresh, access: {notice: false}}), ['laMarzoccoCloudHint', 'recipeHint', 'scaleOnlyHint']);
  cards.set('obbwCard:access', '1');
  assert.deepEqual(shown(fresh), ['laMarzoccoCloudHint', 'recipeHint', 'scaleOnlyHint'],
      'The access note closed in this browser');
  cards.delete('obbwCard:access');
  const noCloud = {...fresh, access: {notice: false}, laMarzocco: {accountConfigured: true}};
  assert.deepEqual(shown(noCloud), ['recipeHint', 'scaleOnlyHint']);
  recorded = true;
  assert.deepEqual(shown(noCloud), ['scaleOnlyHint']);
  assert.deepEqual(shown({...noCloud, config: {scaleMacCacheMode: 'only'}}), []);
  assert.deepEqual(shown({...noCloud, scale: {preferredMac: ''}}), []);
  const stuck = {...noCloud, scale: {preferredMac: '', timerStuck: true}};
  assert.deepEqual(shown({...stuck, liveShot: true}), [], 'The timer note waits for the shot to end');
  assert.deepEqual(shown(stuck), ['scaleTimerHint']);
  // A refused La Marzocco account shows with no
  // dismissal: pending terms offer Accept, which follows the controls lock;
  // a refused sign-in or access names its cause and sends to Settings.
  const refused = (accountProblem) => ({...noCloud, laMarzocco: {accountConfigured: true, accountProblem}});
  const causes = ['auth', 'access'].map((problem) => {
    assert.deepEqual(shown(refused(problem)), ['laMarzoccoAccountHint', 'scaleOnlyHint']);
    return nodes.laMarzoccoAccountHintTitle.textContent + nodes.laMarzoccoAccountHintText.textContent;
  });
  assert.ok(causes[0] && causes[1] && causes[0] !== causes[1], 'Each refusal names its own cause');
  assert.deepEqual(shown(refused('')), ['scaleOnlyHint']);
  // A standby that did not work shows until it does, unless a refused account
  // already explains it.
  const left = (accountProblem) => ({...noCloud,
    laMarzocco: {accountConfigured: true, accountProblem, standbyUndelivered: true}});
  assert.deepEqual(shown(left('')), ['laMarzoccoStandbyHint', 'scaleOnlyHint']);
  assert.deepEqual(shown(left('auth')), ['laMarzoccoAccountHint', 'scaleOnlyHint']);
  // The machine's own rinse: off in its app, or its time unreadable. A refused
  // account already explains the second, and each card closes on its own.
  const rinse = (rinseProblem, accountProblem = '') => ({...noCloud,
    laMarzocco: {accountConfigured: true, accountProblem, rinseProblem}});
  assert.deepEqual(shown(rinse('')), ['scaleOnlyHint']);
  assert.deepEqual(shown(rinse('off')), ['rinseOffHint', 'scaleOnlyHint']);
  assert.deepEqual(shown(rinse('unknown')), ['rinseUnknownHint', 'scaleOnlyHint']);
  assert.deepEqual(shown(rinse('unknown', 'auth')), ['laMarzoccoAccountHint', 'scaleOnlyHint']);
  cards.set('obbwCard:rinseUnknown', '1');
  assert.deepEqual(shown(rinse('unknown')), ['scaleOnlyHint']);
  assert.deepEqual(shown(rinse('off')), ['rinseOffHint', 'scaleOnlyHint']);
  // Nothing known yet keeps a closed card closed. Once the rinse works, its
  // next problem is a new one and shows again.
  cards.set('obbwCard:rinseOff', '1');
  for (const state of ['', 'off', 'unknown'])
    assert.deepEqual(shown(rinse(state)), ['scaleOnlyHint'], state);
  assert.deepEqual(shown(rinse('none')), ['scaleOnlyHint']);
  assert.deepEqual(shown(rinse('off')), ['rinseOffHint', 'scaleOnlyHint']);
  assert.deepEqual(shown(rinse('unknown')), ['rinseUnknownHint', 'scaleOnlyHint']);
  const blocked = refused('policy');
  assert.deepEqual(shown(blocked), ['laMarzoccoPolicyHint', 'scaleOnlyHint']);
  assert.strictEqual(nodes.laMarzoccoPolicyHintAccept.disabled, false);
  home.R.controlsMutable = false;
  shown(blocked);
  assert.strictEqual(nodes.laMarzoccoPolicyHintAccept.disabled, true);
  home.R.controlsMutable = true;
  assert.ok(partialHtml.home.includes('id="laMarzoccoPolicyHintAccept"') &&
      !partialHtml.home.includes('laMarzoccoPolicyHintDismiss'), 'The terms card offers Accept, no dismissal');
  assert.ok(partialHtml.home.includes('id="laMarzoccoAccountHint"') &&
      !partialHtml.home.includes('laMarzoccoAccountHintDismiss'), 'The account card sends to Settings, no dismissal');
  // A preset change retires the recipe hint for good, in this browser.
  recorded = false;
  shown({...noCloud, presetsTag: 8});
  assert.equal(cards.get('obbwCard:recipe'), '1');
  cards.set('obbwCard:scaleOnly', '1');
  assert.deepEqual(shown({...noCloud, presetsTag: 9}), []);
  assert.ok(codeIncludes(viewJs.home, 'R.closeCard($(id),"You won’t see this again.",()=>{R.dismissCard(cardKey(id));renderHints(R.homeStatusCache());},()=>{R.dismissCard(cardKey(id),"");renderHints(R.homeStatusCache())') &&
      !viewJs.home.includes('/api/v1/auth/notice') && !rawAllJs.includes('/api/v1/home/dismiss'),
      'Closing a note keeps it closed in this browser and its Undo takes it back');
  for (const id of order.slice(6))
    assert.ok(codeIncludes(partialHtml.home, `<button id="${id}Dismiss" class="cardClose" type="button" aria-label="Dismiss">×</button>`), id);
  for (const id of order.slice(2, 6))
    assert.ok(!partialHtml.home.includes(id + 'Dismiss'), id + ' has no close');
  // A page that came through an unpaired companion offers to pair it; the
  // request it sends then replaces that offer, with the code typed in Admin.
  pairable = true;
  here.companionHere = {name: 'nas', paired: false, pairing: {state: 'unpaired'}};
  assert.deepEqual(shown(fresh), ['companionPairHint', 'accessHint', 'laMarzoccoCloudHint']);
  assert.match(nodes.companionPairHintText.textContent, /^Pair the companion .*:nas/);
  const asking = {...fresh, companion: {requestName: 'nas', requestAddress: '192.168.1.20'}};
  assert.deepEqual(shown(asking), ['companionHint', 'accessHint', 'laMarzoccoCloudHint']);
  assert.match(nodes.companionHintText.textContent, /^If it's yours, .*:192\.168\.1\.20$/);
  here.companionHere = {name: 'nas', paired: false, pairing: {state: 'pending', code: '123456'}};
  assert.deepEqual(shown(asking), ['companionHint', 'accessHint', 'laMarzoccoCloudHint']);
  assert.match(nodes.companionHintText.textContent, /^Enter the code .*:123456$/);
  cards.set('obbwCard:companionPair', '1');
  assert.deepEqual(shown(fresh), ['accessHint', 'laMarzoccoCloudHint'], 'the pairing offer can be closed in this browser');
  pairable = false;
  nodes.grindHintCard.hidden = false;
  assert.deepEqual(shown(fresh), ['accessHint', 'laMarzoccoCloudHint'], 'the grind hint holds no card back');
  // A scale recording shows its card: Stop while it runs, Delete once it is
  // held. Stop and Delete follow the Diagnostic page's gate, Download only
  // this window's ownership.
  Object.assign(home.R, {webUiOwner: true, diagnosticVisible: false,
    adminUnlockedFor: (s) => !!s.adminUnlocked});
  const recording = {...noCloud, scaleRecording: 'recording', scaleRecordingId: 4};
  shown(recording);
  assert.equal(nodes.scaleRecCard.hidden, false);
  assert.ok(!nodes.scaleRecStop.hidden && nodes.scaleRecDelete.hidden);
  assert.equal(nodes.scaleRecTitle.textContent, 'Recording your scale.');
  assert.equal(nodes.scaleRecStop.disabled, true);
  assert.equal(nodes.scaleRecDownload.disabled, false);
  for (const gate of [{adminUnlocked: true}, {development: true}]) {
    shown({...recording, ...gate});
    assert.equal(nodes.scaleRecStop.disabled, false, JSON.stringify(gate));
  }
  home.R.diagnosticVisible = true;
  shown(recording);
  assert.equal(nodes.scaleRecStop.disabled, false);
  home.R.webUiOwner = false;
  shown(recording);
  assert.ok(nodes.scaleRecStop.disabled && nodes.scaleRecDownload.disabled);
  home.R.webUiOwner = true;
  const held = {...recording, scaleRecording: 'held'};
  shown(held);
  assert.ok(nodes.scaleRecStop.hidden && !nodes.scaleRecDelete.hidden && !nodes.scaleRecDelete.disabled);
  assert.equal(nodes.scaleRecTitle.textContent, 'Scale recording ready.');
  shown({...held, scaleRecording: 'busy'});
  assert.ok(nodes.scaleRecDelete.disabled && !nodes.scaleRecDownload.disabled,
      'Delete waits for the save; Download stays available');
  // A handled recording stays hidden until the next one; no recording clears it.
  // Its close hides it until the next shot or a change of state.
  cards.set('obbwCard:scaleRec', nodes.scaleRecCard.dataset.snooze);
  assert.equal(nodes.scaleRecCard.dataset.snooze, '4h1/7');
  shown(held);
  assert.equal(nodes.scaleRecCard.hidden, true);
  shown({...held, scaleRecording: 'busy'});
  assert.equal(nodes.scaleRecCard.hidden, true, 'A save in progress is the same held state');
  cycle = '1/8';
  shown(held);
  assert.equal(nodes.scaleRecCard.hidden, false, 'The next shot brings it back');
  cards.set('obbwCard:scaleRec', nodes.scaleRecCard.dataset.snooze);
  shown(recording);
  assert.equal(nodes.scaleRecCard.hidden, false, 'A change of state brings it back');
  cards.set('obbwCard:scaleRec', '4');
  shown(held);
  assert.equal(nodes.scaleRecCard.hidden, true);
  shown({...held, scaleRecordingId: 5});
  assert.equal(nodes.scaleRecCard.hidden, false);
  cards.set('obbwCard:never:scaleRec', '1');
  shown({...held, scaleRecordingId: 6});
  assert.equal(nodes.scaleRecCard.hidden, true, 'Scale recording cards turned off in this browser');
  cards.delete('obbwCard:never:scaleRec');
  shown({...held, scaleRecording: '', scaleRecordingId: 0});
  assert.ok(nodes.scaleRecCard.hidden && !cards.has('obbwCard:scaleRec'));
  assert.ok(codeIncludes(rawPartialHtml.home, '<section id="scaleRecCard" class="homeCard warnHint" hidden>') &&
      codeIncludes(partialHtml.home, '<button id="scaleRecDismiss" class="cardClose" type="button" aria-label="Hide for now">×</button>') &&
      codeIncludes(viewJs.home, 'R.closeCard($("scaleRecCard"),"Hidden until your next shot.",()=>{R.dismissCard(cardKey("scaleRec"),key);renderHints(R.homeStatusCache());},()=>{R.dismissCard(cardKey("scaleRec"),"");renderHints(R.homeStatusCache());},["scaleRec","Scale recording cards are off in this browser. Recordings stay in Diagnostic."]') &&
      codeIncludes(viewJs.home, 'R.command("/api/v1/diagnostic/scale-profile",{action:"stop"})') &&
      codeIncludes(viewJs.home, '"Delete this scale recording? This can\'t be undone.")&&handled(await R.command("/api/v1/diagnostic/scale-profile",{action:"delete"}))') &&
      codeIncludes(viewJs.home, '$("scaleRecDownload").onclick=async()=>handled(await R.downloadScaleProfile());') &&
      codeIncludes(rawRuntimeJs, 'apiBinary("/api/v1/diagnostic/scale-profile/download")'),
      'The recording card stops and deletes through the Diagnostic actions and downloads without stopping');
  // The weekly Full clean reminder, from the controller's clock: seven days
  // after the last one or with none on record, never during a shot or a
  // cleaning; its close lasts until the next local day, Don't show again for
  // good in this browser, and Admin's switch everywhere.
  const day = 86400;
  const cleanAt = (lastUtc, extra = {}, cleaning = {}) =>
    ({...noCloud, cleaning: {reminder: true, lastUtc, status: {view: 'idle'}, ...cleaning}, ...extra});
  const reminder = (s) => (shown(s), !nodes.cleanReminderHint.hidden);
  assert.ok(!reminder(cleanAt(0)), 'No reminder before the controller knows the time');
  utc = 100 * day;
  assert.ok(reminder(cleanAt(0)) && /^No cleaning recorded yet\./.test(nodes.cleanReminderHintText.textContent));
  assert.ok(!reminder(cleanAt(utc - 7 * day + 1)), 'Six days and change is not a week');
  assert.ok(!reminder(cleanAt(utc + 60)), 'A clean the clock now puts ahead is recent, not missing');
  assert.ok(reminder(cleanAt(utc - 7 * day)) && /^Your last cleaning was \{0\} days ago.*:7$/.test(nodes.cleanReminderHintText.textContent));
  for (const [s, why] of [[cleanAt(utc - 8 * day, {liveShot: true}), 'a shot'],
    [cleanAt(utc - 8 * day, {}, {status: {view: 'pump'}}), 'a cleaning'],
    [cleanAt(utc - 8 * day, {}, {reminder: false}), 'the Admin switch'],
    [cleanAt(utc - 8 * day, {compatibilityMode: true}), 'compatibility mode'],
    [{...noCloud}, 'a build without a cleaning program']])
    assert.ok(!reminder(s), 'No reminder with ' + why);
  cards.set('obbwCard:cleanReminder', nodes.cleanReminderHint.dataset.day);
  assert.ok(!reminder(cleanAt(utc - 8 * day)), 'A close hides it for the rest of the day');
  utc += day;
  assert.ok(reminder(cleanAt(utc - 9 * day)) && /:9$/.test(nodes.cleanReminderHintText.textContent),
      'It comes back the next day with the days counted again');
  cards.set('obbwCard:never:cleanReminder', '1');
  assert.ok(!reminder(cleanAt(utc - 9 * day)), 'Don\'t show again turns it off in this browser');
  cards.delete('obbwCard:never:cleanReminder');
  assert.ok(codeIncludes(viewJs.home, 'R.closeCard(card,"Hidden until tomorrow.",()=>R.dismissCard(key,card.dataset.day),()=>R.dismissCard(key,before),["cleanReminder","Cleaning reminders are off in this browser. You can turn them off everywhere in Admin → Maintenance."]') &&
      codeIncludes(rawPartialHtml.home, 'href="/admin#maintenancePanel"'),
      'The reminder closes until tomorrow and sends to Admin → Maintenance');
  assert.ok(codeIncludes(rawPartialHtml.home, 'href="/settings#recipeSettings"') &&
      codeIncludes(rawPartialHtml.settings, 'id="recipeSettings"') &&
      !codeIncludes(rawPartialHtml.home, 'type="checkbox"'));
  // A close hides its card and stores its dismissal at once; its Undo strip
  // is only the timed offer to take that back, so Undo re-shows the card and
  // reverts, and the strip goes when its line ends or stops (leaving the
  // view). Closes in a row keep independent strips, each with its own line. A card that comes back on
  // its own also offers Don't show again, which swaps in a fresh strip whose
  // Undo takes both back.
  const closeSrc = rawRuntimeJs.slice(rawRuntimeJs.indexOf('function closeCard('),
      rawRuntimeJs.indexOf('function firmwareResult('));
  const el = () => ({remove() { this.removed = true; }, contains(n) { return n === this; },
    setAttribute() {}, append(...c) { (this.kids ||= []).push(...c); }, focus() { this.focused = true; },
    addEventListener(kind, f) { this[kind] = f; },
    style: {setProperty(k, v) { this[k] = v; }}});
  const key = {matches: (q) => q === ':focus-visible'};
  const card = () => {
    const c = {hidden: false, refocused: false, after(strip) { this.strip = this.nextElementSibling = strip; },
      contains: (n) => n === key,
      querySelector: () => ({focus: () => { c.refocused = true; }})};
    return c;
  };
  const stored = new Map();
  const close = {__WEBUI_TEXT__: (k) => k, getComputedStyle: () => ({borderLeftColor: 'rgb(1, 2, 3)'}),
    dismissCard: (k, v = '1') => (v ? stored.set(k, v) : stored.delete(k)), document: {createElement: el, activeElement: key}};
  vm.runInNewContext(closeSrc + ';this.closeCard = closeCard;', close);
  const actions = (c) => c.strip.kids[1].kids;
  const lineEnds = (c, animationName = 'undoTime') => c.strip.animationend({animationName});
  const commits = [], reverts = [], a = card(), b = card(), p = card();
  close.document.activeElement = null;
  close.closeCard(p, 'gone', () => {}, () => {});
  assert.ok(!actions(p)[0].focused, 'A pointer close leaves Undo unfocused so its line runs');
  close.document.activeElement = key;
  close.closeCard(a, 'gone', () => commits.push('a'), () => reverts.push('a'));
  assert.ok(a.hidden && a.strip.kids[0].textContent === 'gone' && actions(a).length === 1 &&
      actions(a)[0].textContent === 'runtime.undo' && actions(a)[0].focused,
      'A close hides its card at once and offers Undo');
  assert.deepEqual(commits, ['a'], 'The dismissal is stored when the card closes');
  assert.deepEqual(reverts, [], 'The strip has reverted nothing yet');
  assert.equal(a.strip.style['--cardAc'], 'rgb(1, 2, 3)', 'The strip takes its card\'s accent');
  actions(a)[0].onclick();
  assert.ok(!a.hidden && a.strip.removed && a.refocused, 'Undo brings the card back');
  assert.deepEqual(reverts, ['a'], 'Undo reverts the dismissal it closed');
  close.closeCard(a, 'gone', () => commits.push('a2'), () => reverts.push('a2'));
  close.closeCard(b, 'gone', () => commits.push('b'), () => reverts.push('b'));
  assert.ok(!a.strip.removed && !b.strip.removed,
      'Another close keeps the first strip and its Undo');
  actions(b)[0].onclick();
  assert.ok(!b.hidden && b.strip.removed && a.hidden, 'Each Undo restores only its own card');
  lineEnds(a, 'undoIn');
  assert.ok(!a.strip.removed, 'The strip\'s fade-in is not its line');
  lineEnds(a);
  assert.ok(a.strip.removed, 'The strip goes when its own line ends');
  close.closeCard(b, 'gone', () => commits.push('b2'), () => reverts.push('b2'));
  b.strip.animationcancel({animationName: 'undoTime'});
  assert.ok(b.strip.removed, 'Leaving the view ends the strip instead of replaying its line later');
  assert.deepEqual(commits, ['a', 'a2', 'b', 'b2'], 'A strip\'s end commits and reverts nothing');
  assert.deepEqual(reverts, ['a', 'b'], 'Every Undo took its own dismissal back');
  close.closeCard(a, 'until next', () => commits.push('n'), () => reverts.push('n'), ['image', 'off here']);
  const first = a.strip, [never, undo] = actions(a);
  assert.ok(never.textContent === 'runtime.dont_show_again' && undo.textContent === 'runtime.undo' &&
      undo.focused, 'A card that comes back offers Don\'t show again before Undo');
  close.document.activeElement = {matches: key.matches, closest: () => first};
  never.onclick();
  assert.ok(first.removed && a.strip !== first && a.hidden && a.strip.kids[0].textContent === 'off here' &&
      stored.get('obbwCard:never:image') === '1' && actions(a).length === 1 && actions(a)[0].focused,
      'Don\'t show again turns the kind off here and swaps in its own strip');
  actions(a)[0].onclick();
  assert.ok(!a.hidden && !stored.has('obbwCard:never:image') && reverts.at(-1) === 'n',
      'Its Undo takes both back');
  // Admin counts and names what this browser hides; its restore brings all
  // of it back but the firmware acknowledgements.
  const notesStore = {}, adminNodes = {};
  const renderHidden = new Function('$', 'R', 'localStorage',
      'let notesRestored = false;' + blockAt(viewJs.admin, 'const NOTE_OCCURRENCE') + '\n' +
      blockAt(viewJs.admin, 'function renderHiddenNotes(') +
      ';return (restored) => { notesRestored = restored; renderHiddenNotes(); };')(
      (id) => (adminNodes[id] ||= {}),
      {cardDismissed: (k) => notesStore[k] || '', ...formatting}, notesStore);
  renderHidden(false);
  assert.ok(adminNodes.hiddenNotesState.textContent === 'None' && adminNodes.restoreNotesButton.disabled);
  Object.assign(notesStore, {'obbwCard:image': 'a'.repeat(16), 'obbwCard:rollback': 'b'.repeat(16),
    'obbwCard:wifi': '7:CONFIRMED:Home', 'obbwCard:scaleRec': '4', 'obbwCard:update': '2.9.18', 'obbwCard:recipe': '1',
    'obbwCard:grind': '3:41:vary: 4:7:finer:likely', 'obbwCard:never:grind': '1', 'obbwCard:never:image': '1',
    'obbwCard:never:update': '1', obbwFwResult: '{}'});
  renderHidden(false);
  assert.ok(adminNodes.hiddenNotesState.textContent ===
      '6 hidden · turned off: grind advice, firmware update notices, new version notices' && !adminNodes.restoreNotesButton.disabled,
      'Admin counts notes, each ignored advice and each kind turned off, and names the kinds');
  for (const k of Object.keys(notesStore)) if (!/^obbwCard:(image|wifi|scaleRec|update|rollback)$/.test(k)) delete notesStore[k];
  renderHidden(true);
  assert.equal(adminNodes.hiddenNotesState.textContent, 'Back on Home', 'Occurrence acknowledgements are not counted');
  // Every kind a card can turn off has its name here.
  const kinds = [...(rawRuntimeJs + rawViewJs.home).matchAll(/\["(\w+)", __WEBUI_TEXT__\("(?:runtime|home)\.never_/g)].map((m) => m[1]);
  assert.equal(new Set(kinds).size, 6);
  for (const kind of kinds) assert.match(blockAt(viewJs.admin, 'const NOTE_OCCURRENCE'), new RegExp('\\b' + kind + ':'), kind);
  assert.ok(codeIncludes(partialHtml.admin, '<button id="restoreNotesButton" class="inlineAction mutable" type="button">') &&
      codeIncludes(viewJs.admin, 'for(const k of cardKeys())if(!/^obbwCard:(image|rollback)$/.test(k))R.dismissCard(k,"");renderHiddenNotes();'),
      'Admin restores hidden notes in this browser, firmware acknowledgements aside');
}
