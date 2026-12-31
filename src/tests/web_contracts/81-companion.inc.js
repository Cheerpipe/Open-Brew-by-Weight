{
  // Open Brew by Weight Companion on every build: Admin pairs and switches
  // through one Admin-unlocked POST, Home announces an open request or offers
  // to pair the companion a page came through, and Diagnostic → Companion
  // shows this screen and the link. The La Marzocco parts stay in Linea Micra
  // builds.
  const assert = require('assert').strict, vm = require('vm');
  const admin = partialHtml.admin, adminJs = viewJs.admin;
  // A forgotten or switched-off companion keeps no live state.
  // With no feature needing the link, Admin says when the relay last worked: its
  // session outlives a companion that went away, so it never claims connected.
  {
    const only = new Function('return ' + adminJs.match(/const companionRelayOnly = (.*);/)[1])();
    assert.equal(only({relay: 'ready', log: false, archive: false, lm: false}), true);
    assert.equal(only({relay: 'ready', log: false, archive: false}), true, 'a build without La Marzocco');
    for (const on of ['log', 'archive', 'lm'])
      assert.equal(only({relay: 'ready', [on]: true}), false, 'the link tells while ' + on + ' needs it');
    assert.equal(only({relay: 'down'}), false);
    assert.ok(!/companionRelayOnly\(c\)\s*\|\||\|\|\s*companionRelayOnly\(c\)/.test(adminJs),
        'A relay-only companion is not reported as connected');
  }
  const companionAdmin = readSources(['network/OpenBrewByWeightCompanionAdmin.inc']);
  assert.ok(codeIncludes(companionAdmin, 'self.closeRelayedUiStreams();serialTraceCategoryf(LogLevel::INFO,DebugCategory::COMPANION,"Companion\'%s\'forgotten",name);') &&
      codeIncludes(companionAdmin, 'if(!ui)self.closeRelayedUiStreams();') &&
      codeIncludes(blockAt(readSources(['network/OpenBrewByWeightCompanionRelay.inc']),
          'void OpenBrewByWeightNetwork::closeRelayedUiStreams('), 'companionRelayedStreamsEnd(uiStreams_'),
      'Forget and Web UI off close the relayed ui-stream');
  assert.ok(admin.includes('<details id="companionPanel" data-g="companion" class="cfgGroup"><summary>Companion <span id="companionNew" class="newChip" hidden>New</span></summary>') &&
      admin.indexOf('id="accessPanel"') < admin.indexOf('id="companionPanel"') &&
      admin.indexOf('id="companionPanel"') < admin.indexOf('id="scheduledRestartPanel"'),
      'Admin → Companion follows Access in every build');
  // A row with news says it and shows its "New" chip: a version the controller
  // offers, unless it is being installed, and a companion waiting to be paired.
  {
    assert.ok(admin.includes('<summary>Firmware update <span id="updateNew" class="newChip" hidden>New</span></summary>'));
    const source = fs.readFileSync(path.join(sketchDir, 'web/js/admin.js'), 'utf8');
    const rows = (update, companion, pairable = false) => {
      const els = {updateNew: {}, companionNew: {}}, said = {};
      vm.runInNewContext('let companionState = companion;\n' +
          source.slice(source.indexOf('const updateNews ='), source.indexOf('// Clear empties a whole list')) +
          '\nrenderAdminRows();', {
        companion, $: (id) => els[id] ?? id, __WEBUI_TEXT__: (key) => errorCatalog[key],
        document: {documentElement: {dataset: {fw: '2.9.16'}}}, companionRelayOnly: () => false,
        R: {homeStatusCache: () => update && {update}, companionPairable: () => pairable,
          sub: (text, [name]) => text.replace('{0}', () => name),
          renderGroupRows: (_, of) => { for (const k of ['update', 'companion']) said[k] = of[k](); }},
      });
      return [said.update, !els.updateNew.hidden, said.companion, !els.companionNew.hidden];
    };
    assert.deepEqual(rows(null, null), ['2.9.16', false, 'Not paired', false], 'nothing known yet');
    assert.deepEqual(rows({version: '', running: false}, {paired: false}), ['2.9.16', false, 'Not paired', false]);
    assert.deepEqual(rows({version: '2.9.17', running: false}, {paired: false, request: {name: 'home'}}),
        ['2.9.17', true, 'Wants to pair', true]);
    assert.deepEqual(rows({version: '2.9.17', running: true}, {paired: false}, true),
        ['2.9.16', false, 'Ready to pair', true]);
    assert.deepEqual(rows(null, {paired: true, link: 'open', name: 'home'}, true),
        ['2.9.16', false, 'Connected to home', false]);
  }
  // The glyph ships once in the shell sprite defs: the header indicator draws
  // it on every view and the Admin device list reuses it through <use>.
  assert.ok(rawShellHtml.includes('<symbol id="g-companion" viewBox') &&
      codeIncludes(adminJs, "companion: '<use href=\"#g-companion\"/>'") &&
      rawShellHtml.includes('id="companionSignal"') &&
      rawShellHtml.indexOf('id="companionSignal"') < rawShellHtml.indexOf('id="wifiSignal"') &&
      rawShellHtml.includes('id="companionDetails"'),
      'The shell pairs the header companion indicator with the one companion glyph');
  // The header is shared by every view, and the Home stream is the one every
  // view keeps receiving: the indicator's fields ride it beside the Wi-Fi and
  // scale rows, while the full link report stays diagnostic-only (the cloud
  // popup also names the route, so that one field rides along on Micra builds).
  {
    const homeStreamSource = (fs.readFileSync(path.join(sketchDir, 'network/OpenBrewByWeightHomeStream.inc'), 'utf8') +
      fs.readFileSync(path.join(sketchDir, 'network/OpenBrewByWeightRecordStreams.inc'), 'utf8'));
    const homeRegion = homeStreamSource.slice(
        homeStreamSource.indexOf('bool OpenBrewByWeightNetwork::sendHomeStream'),
        homeStreamSource.indexOf('bool OpenBrewByWeightNetwork::sendUiStreamFrame'));
    const companionPaths = [...homeRegion.matchAll(/delta\.(?:hashed)?[fF]ield\("(companion\.[^"]+)"/g)]
        .map((m) => m[1]).sort();
    assert.deepEqual(companionPaths,
        ['companion.archive', 'companion.link', 'companion.name', 'companion.paired', 'companion.peerProtocol',
         'companion.requestAddress', 'companion.requestName', 'companion.route'],
        'The Home stream carries the header indicator fields, nothing more');
    assert(homeRegion.indexOf('companion.link') <
            homeRegion.indexOf('delta.field("cupPresence.state"'),
        'The companion rows sit with the connection rows the header reads');
    assert(homeRegion.includes(
        '#if OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION == OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION_LA_MARZOCCO_CLOUD\n    // The header\'s cloud popup names the route the machine\'s data takes.\n    delta.field("companion.route"'),
        'The route rides the Home stream only on Linea Micra builds');
  }
  for (const id of ['saveCompanionButton', 'revertCompanionButton'])
    assert.ok(new RegExp(`id="${id}"[^>]*data-dirty="0"[^>]*disabled`).test(admin),
        `${id} must start visibly disabled`);
  for (const needle of [
    "R.api('/api/v1/companion/admin',{method:'POST',body:R.body(body)})",
    "{action:'approve',code:$('companionCode').value,log:$('companionApproveLog').checked,archive:$('companionApproveArchive').checked,bc:$('companionApproveBc').checked&&$('companionApproveArchive').checked,gbs:$('companionApproveGbs').checked&&$('companionApproveArchive').checked,...(__LA_MARZOCCO__&&{lm:$('companionApproveLm').checked}),}",
    "$('companionCode').value='';if(__LA_MARZOCCO__)$('companionApproveLm').checked=true;$('companionApproveLog').checked=true;$('companionApproveArchive').checked=$('companionApproveBc').checked=$('companionApproveGbs').checked=true",
    "!link&&c.peerProtocol>0?' · '+",
    "{action:'ignore'}",
    "{action:'unignore'}",
    "{action:'forget'}",
    "{action:'switches',ui,log:$('companionLog').checked,archive:$('companionArchive').checked,bc:$('companionBc').checked,gbs:$('companionGbs').checked,...(__LA_MARZOCCO__&&{lm:$('companionLm').checked}),}",
    "if(e.code==='COMPANION_CODE')R.showFieldError('companionCode',",
    "window.open(url,'_blank','noopener')",
    "saveCompanionButton:'revertCompanionButton'",
    "constcompanionSwitches=()=>document.querySelectorAll('#companionPaired input')",
    "for(const el of companionSwitches())el.onchange=()=>(companionBcNeedsArchive(),sectionDirty('companion',true))",
    "$('revertCompanionButton').onclick=()=>revertSection('companion')",
    "if(!R.uiState.companionDirty){$('companionUi').checked=c.ui!==false;if(__LA_MARZOCCO__)$('companionLm').checked=!!c.lm;$('companionLog').checked=!!c.log;$('companionArchive').checked=!!c.archive;$('companionBc').checked=c.bc!==false;$('companionGbs').checked=c.gbs!==false;companionBcNeedsArchive();R.uiState.companionBaseline=R.snapshotControls(companionSwitches())}",
    "if(__LA_MARZOCCO__)$('companionRouteState').textContent=companionRouteText(c)",
    "applyCompanionStatus(s.companion)",
    "initCompanion()",
    "['blePanel','dateTimePanel','webhookPanel','companionPanel','machineControlPanel']",
    // Pairing ends at step 3 once the relay or the link is up.
    "p.stage=!c.paired?1:c.link!=='open'&&c.relay!=='ready'?2:3",
  ])
    assert.ok(codeIncludes(adminJs, needle), 'Admin → Companion wiring: ' + needle);
  assert.ok(!/__LA_MARZOCCO__\)\s*(applyCompanionStatus|initCompanion)/.test(adminJs) &&
      !adminJs.includes('...(__LA_MARZOCCO__ && { companion'),
      'Admin → Companion runs in every build');
  assert.ok(/<form id="companionRequest"[^]*<label class="laMarzoccoOnly"><input id="companionApproveLm" type="checkbox" role="switch" checked[^]*id="companionApproveButton"/.test(admin),
      'The approval panel chooses the La Marzocco switch before the account is handed over, on by default, in Micra builds');
  assert.ok(/<div id="companionPaired"[^]*<div class="accessRow laMarzoccoOnly"><span><b>La Marzocco[^]*<input id="companionUi" type="checkbox" role="switch" checked[^]*<label class="laMarzoccoOnly"><input id="companionLm"/.test(admin),
      'Paired: the Web UI switch in every build, the La Marzocco route and switch in Micra builds');
  assert.ok(admin.includes('Connect to a companion at…') &&
      codeIncludes(adminJs, "That code doesn't match."),
      'A wrong code says so at the code field');
  // Turning the Web UI off from a companion screen warns and names the
  // controller's direct address.
  const save = blockAt(adminJs, 'async function saveCompanionSettings(');
  assert.ok(codeIncludes(save, "if(!ui&&companionState?.ui!==false&&R.uiState.companionHere&&!confirm(R.sub(") &&
      codeIncludes(save, "['http://'+companionDirect]))") &&
      codeIncludes(blockAt(adminJs, 'function applyAdminStatus('),
          "companionDirect=s.network.staIp||s.network.mdnsHost+'.local'"),
      'Turning the Web UI off from a companion screen warns with the direct address');
  {
    const run = vm.createContext({URL});
    vm.runInContext(blockAt(adminJs, 'function companionPairUrl(') +
        blockAt(adminJs, 'function companionRouteText('), run);
    assert.equal(run.companionPairUrl('192.168.1.20'), 'http://192.168.1.20/__companion/pair');
    assert.equal(run.companionPairUrl('https://home.local:8443/x'), 'https://home.local:8443/__companion/pair');
    assert.equal(run.companionPairUrl('user@host'), '');
    const route = (c) => run.companionRouteText(c);
    assert.equal(route({route: 'companion', lm: true}), 'Through the companion');
    assert.equal(route({route: 'pending', lm: true}), 'Moving to the companion');
    assert.equal(route({route: 'direct', lm: false}), 'Directly from the controller');
    assert.equal(route({route: 'direct', lm: true, link: 'down'}),
        "Directly from the controller · the companion isn't connected");
    assert.equal(route({route: 'direct', lm: true, link: 'open', credentials: true, upstream: false}),
        'Directly from the controller · the companion is connecting to La Marzocco');
    assert.equal(route({route: 'direct', lm: true, link: 'open', credentials: true, upstream: true,
      refused: true}),
    'Directly from the controller · the companion is connecting to La Marzocco');
    assert.equal(route({route: 'direct', lm: true, link: 'open', credentials: true, upstream: true,
      refused: false}),
    'Directly from the controller · it moves over when no water is running');
  }
  {
    // S3: through the companion, Admin → Companion shows how far its copy of
    // the history is and how many pages it answered itself; Records offers
    // Clear log history only then.
    const els = {companionCopyRow: {hidden: true}, companionCopyState: {}, companionCopyCounts: {},
      clearLogHistoryButton: {hidden: true}};
    const run = vm.createContext({$: (id) => els[id],
      R: {sub: (text, args) => text.replace(/\{(\d)\}/g, (_, i) => args[i])}});
    vm.runInContext(blockAt(adminJs, 'function companionCopy('), run);
    run.companionCopy(null);
    assert.equal(els.companionCopyRow.hidden, true, 'opened directly: no row');
    assert.equal(els.clearLogHistoryButton.hidden, true, 'opened directly: no log history to clear');
    run.companionCopy({archive: {on: false, replica: {shots: 'off', history: 'off'}}});
    assert.equal(els.companionCopyRow.hidden, true, 'archive off: no row');
    run.companionCopy({paired: true, archive: {on: true, replica: {shots: 'current', history: 'catchingUp'}, served: 12,
      fallbacks: 1, catchUpFetches: 3}});
    assert.equal(els.companionCopyRow.hidden, false);
    assert.equal(els.clearLogHistoryButton.hidden, false, 'through the companion: Clear log history');
    assert.equal(els.companionCopyState.textContent, 'Shots up to date · History catching up');
    assert.equal(els.companionCopyCounts.textContent,
        'Pages answered from the copy: 12 · Pages passed to the controller: 1 · Requests for missing records: 3');
    run.companionCopy({archive: {on: true, replica: {shots: 'off', history: 'off'}}});
    assert.equal(els.companionCopyState.textContent, 'Shots off · History off');
    assert.ok(codeIncludes(adminJs, 'R.companionHere(true).then(companionCopy)'));
    assert.ok(/<div id="companionPaired"[^]*<div id="companionCopyRow" class="accessRow" hidden>/.test(admin));
  }

  // Entry point (c): an https: page asks its companion's same-origin status;
  // an unpaired one may be asked to pair (JSON POST), then the code it shows
  // is typed in Admin, never filled in.
  {
    const calls = [];
    let status = {name: 'nas', paired: false, pairing: {state: 'unpaired'}};
    const erased = [];
    const run = vm.createContext({location: {protocol: 'https:'}, uiState: {companionHere: null},
      sleep: async () => {}, noteOfflineCopy: (facts) => erased.push(facts),
      fetchJson: async (path, options) => {
        calls.push([path, options?.method || 'GET', options?.headers?.['Content-Type']]);
        if (path === '/__companion/pair') {
          status = {...status, pairing: {state: 'requesting'}};
          return [{ok: true}, {state: 'unpaired'}];
        }
        const answer = [{ok: true}, status];
        if (status.pairing.state === 'requesting') status = {...status, pairing: {state: 'pending', code: null}};
        else if (status.pairing.state === 'pending') status = {...status, pairing: {state: 'pending', code: '123456'}};
        return answer;
      },
      __WEBUI_TEXT__: (key) => key});
    vm.runInContext(rawRuntimeJs.slice(rawRuntimeJs.indexOf('let companionHereLoad = null;'),
        rawRuntimeJs.indexOf('// `claimed` is a sign-in response')), run);
    (async () => {
      assert.equal((await run.companionHere()).name, 'nas');
      assert.equal(run.companionPairable(), true);
      assert.deepEqual(erased, [null], 'an unpaired companion erases the offline copy');
      await run.companionHere();
      assert.equal(calls.length, 1, 'the status is asked once per page unless fresh');
      await run.pairCompanionHere();
      assert.deepEqual(calls[1], ['/__companion/pair', 'POST', 'application/json']);
      assert.deepEqual(run.uiState.companionHere.pairing, {state: 'pending', code: '123456'},
          'pairing waits until the code is ready');
      assert.equal(run.companionPairable(), false);
      for (const state of ['already_paired', 'ignored', 'requesting']) {
        run.uiState.companionHere = {paired: false, pairing: {state}};
        assert.equal(run.companionPairable(), false, state);
      }
      run.uiState.companionHere = {paired: true, pairing: {state: 'paired'}};
      assert.equal(run.companionPairable(), false);
      run.location.protocol = 'http:';
      assert.equal(await run.companionHere(true), null, 'a direct page never asks');
    })().catch((error) => {console.error(error); process.exitCode = 1;});
  }
  assert.ok(admin.includes('<div id="companionHere" class="accessRow" hidden>') &&
      admin.indexOf('id="companionHere"') < admin.indexOf('id="companionAddress"') &&
      codeIncludes(adminJs, "$('companionHere').hidden=!R.companionPairable()") &&
      codeIncludes(rawViewJs.admin, "code?R.sub(__WEBUI_TEXT__('admin.companion_code_here'),[code])") &&
      !codeIncludes(adminJs, "$('companionCode').value=code") &&
      codeIncludes(adminJs, 'await R.pairCompanionHere().catch('),
      'Admin → Companion offers to pair the companion this page came through and shows its code');

  // Home: one card at a time, keyed to nothing, so a new request always shows.
  assert.ok(partialHtml.home.includes('<section id="companionHint" class="homeCard infoHint" hidden>') &&
      partialHtml.home.includes('href="/admin#companionPanel"') &&
      !partialHtml.home.includes('id="companionHintDismiss"') &&
      partialHtml.home.includes('<section id="companionPairHint" class="homeCard infoHint" hidden>') &&
      partialHtml.home.includes('id="companionPairHintDismiss"') &&
      partialHtml.home.indexOf('id="companionHint"') < partialHtml.home.indexOf('id="companionPairHint"') &&
      partialHtml.home.indexOf('id="companionPairHint"') < partialHtml.home.indexOf('id="accessHint"') &&
      codeIncludes(viewJs.home, 'const request=s.companion?.requestName,') &&
      codeIncludes(viewJs.home, 's.companion.requestAddress') &&
      codeIncludes(viewJs.home, "['companionHint',!!request]") &&
      codeIncludes(viewJs.home, "['companionPairHint',!request&&R.companionPairable()]") &&
      codeIncludes(viewJs.home, "for(const id of['companionHint','companionPairHint','accessHint',"),
      'Home announces a companion request until it is answered or expires, and offers to pair');

  // Diagnostic → Companion: this screen and the controller's link in every
  // build, the La Marzocco rows in Micra builds.
  const diag = partialHtml.diagnostic, diagJs = viewJs.diagnostic;
  assert.ok(diag.includes('<details class="cfgGroup" data-g="companion"><summary>Companion</summary><div class="statusColumn"><b class="blockHead">This screen</b>') &&
      diag.includes('<div class="statusColumn"><b class="blockHead">Companion</b>') &&
      ['dUiMode', 'dUiAccess', 'dUiWorker', 'dCoName', 'dCoAddress', 'dCoVersion', 'dCoLink',
        'dCoLinkCounts', 'dCoUi', 'dCoRoute', 'dCoLm', 'dCoCounts'].every((id) => diag.includes(`id="${id}"`)) &&
      ['dCoRoute', 'dCoLm', 'dCoCounts'].every((id) =>
        new RegExp(`<div class="metric laMarzoccoOnly"><strong>[^<]*</strong><div id="${id}">`).test(diag)) &&
      codeIncludes(diagJs, 'R.companionHere(true).then(renderScreen)') &&
      codeIncludes(diagJs, 'screens=Array.isArray(c?.screens)?c.screens.length:c?.screens') &&
      codeIncludes(rawViewJs.diagnostic, "screens>0?' · '+R.sub(__WEBUI_TEXT__('diagnostic.screen_count'),[screens]):''") &&
      codeIncludes(diagJs, 'if(s.companion)renderCompanionDiagnostic(s.companion)') &&
      codeIncludes(diagJs, "c.paired?c.name:'Not paired'") &&
      codeIncludes(diagJs, "c.linkAgeS>=0?' · '+formatUptime(c.linkAgeS*1e3):''") &&
      codeIncludes(diagJs, "on(c.ui!==false)+(c.relay?' · '+c.relay:'')") &&
      codeIncludes(diagJs, 'if(!__LA_MARZOCCO__)return;') &&
      codeIncludes(diagJs, "c.protocol>0?") && codeIncludes(diagJs, "c.peerProtocol>0?"),
      'Diagnostic → Companion shows this screen and the controller\'s companion link');
  // On the companion route the WebSocket row names its source and drops the
  // direct socket's figures; cleaning is "not live" only without supervision.
  assert.ok(codeIncludes(diagJs, "renderLaMarzoccoCloudDiagnostic(s.laMarzocco,s.companion?.route==='companion')") &&
      codeIncludes(diagJs, "link=api?0:ws.live?1:") &&
      codeIncludes(diagJs, "if(el)el.hidden=!!via") &&
      codeIncludes(diagJs, "(!ws.live||(ws.machineConnectedKnown&&!ws.machineConnected)"),
      'The WebSocket row tells the companion feed from the controller\'s own socket');

  // Other builds keep the companion and drop only the La Marzocco parts.
  (async () => {
    const noLaMarzocco = await webUi.generate({webUiLanguage: 'EN', profile: profiles.silvia,
      write: false});
    const out = [noLaMarzocco.html, noLaMarzocco.js, noLaMarzocco.runtimeJs, ...Object.values(noLaMarzocco.partials),
      ...Object.values(noLaMarzocco.modules)].join('\n');
    const leaked = ['id="companionLm"', 'id="companionApproveLm"', 'id="companionRouteState"', 'id="dCoRoute"',
      'id="dCoLm"', 'id="dCoCounts"', 'id="laMarzoccoSignal"', 'id="laMarzoccoDetails"', 'dg-marzocco-cloud'].filter((s) => out.includes(s));
    assert.deepEqual(leaked, [], 'The La Marzocco companion parts stay out of builds without the La Marzocco integration');
    const missing = ['id="companionPanel"', 'id="companionHint"', 'id="companionPairHint"', 'id="companionUi"',
      'id="g-companion"', 'id="dCoName"', 'id="dCoUi"', 'id="dUiAccess"', '/api/v1/companion/admin',
      '/__companion/pair', '/__companion/status', 'requestName'].filter((s) => !out.includes(s));
    assert.deepEqual(missing, [], 'Every build pairs a companion and uses the Web UI through it');
  })().catch((error) => {console.error(error); process.exitCode = 1;});
}
