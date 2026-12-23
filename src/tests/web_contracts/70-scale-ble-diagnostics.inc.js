// Execute the UI formatters against historical disconnect and command records.
{
  const assert = require('assert').strict;
  const rows = {values: [], replaceChildren() {this.values = [];}, insertRow() {
    const cells = []; this.values.push(cells);
    return {insertCell: () => {const cell = {}; cells.push(cell); return cell;}};
  }};
  const elements = {scaleCommandRows: rows, scaleCommandTable: {}, scaleCommandHint: {}};
  const apply = new Function('$', blockAt(viewJs.diagnostic, 'function unchanged(') + blockAt(viewJs.diagnostic, 'function fillRows(') +
    blockAt(viewJs.diagnostic, 'function applyScaleCommands(') +
    ';return applyScaleCommands;')(id => elements[id]);
  const commands = ['Tare', 'Volume', 'Start timer', 'Stop timer', 'Reset timer',
    'Tare and start timer', 'Power off'].map((name, i) => ({name,
      code: ['0x01', '0x02', '0x04', '0x05', '0x06', '0x07', '0x15'][i]}));
  apply({model: 'bookoo_ultra', supportedCommandsKnown: true, supportedCommands: commands});
  assert.equal(rows.values.length, 7); assert(!elements.scaleCommandTable.hidden);
  assert.equal(rows.values[6][1].textContent, '0x15');
  assert(elements.scaleCommandHint.textContent.includes('charging'));
  apply({model: 'bookoo_mini', supportedCommandsKnown: true, supportedCommands: commands});
  assert.equal(rows.values.length, 7); assert.equal(elements.scaleCommandHint.textContent, '');
  apply({model: 'unknown', supportedCommandsKnown: false, supportedCommands: []});
  assert(elements.scaleCommandTable.hidden); assert.equal(rows.values.length, 0);
  assert(elements.scaleCommandHint.textContent.includes('unknown'));
  // Every action button stays; only those the connected scale takes are live.
  const buttons = ['tare', 'start', 'power_off'].map(scaleAction => ({dataset: {scaleAction}}));
  const modeSelect = {replaceChildren(...options) {this.options = options;}}, modeRow = {};
  const applyActions = new Function('$', 'R', 'Option', blockAt(viewJs.diagnostic, 'function unchanged(') +
    blockAt(viewJs.diagnostic, 'function applyScaleActions(') + ';return applyScaleActions;')(
      id => ({scaleActionButtons: {children: buttons}, scaleMode: modeSelect, scaleModeRow: modeRow})[id],
      {webUiOwner: true}, function(text, value) {this.text = text; this.value = value;});
  applyActions({actions: ['tare', 'power_off']});
  assert.deepEqual(buttons.map(b => b.disabled), [false, true, false]);
  applyActions({});
  assert(buttons.every(b => b.disabled), 'No scale greys every action');
  assert(modeRow.hidden, 'A scale without modes offers none');
  applyActions({modes: ['one', 'two']});
  const options = modeSelect.options;
  assert.deepEqual(options.map(o => [o.text, o.value]), [['one', 0], ['two', 1]]);
  applyActions({modes: ['one', 'two']});
  assert(!modeRow.hidden && modeSelect.options === options, 'A status frame keeps the chosen mode');
}
{
  const source = runtimeJs;
  const first = source.indexOf('function formatScaleStatus(');
  const last = source.indexOf('function formatScaleTimer(', first);
  const elements = {cupWeight: {textContent: 'old'}, dCupWeight: {textContent: 'old'}, idleTareStatus: {textContent: 'old'},
    cupAccessory: {textContent: 'old'}};
  const helpers = new Function('$', formattingJs + source.slice(first, last) +
    ';return {formatCupWeight,clearCupWeights,formatIdleTare,formatCupAccessory};')(id => elements[id]);
  const good = {scale: {available: true, streamState: 'FRESH'},
    cupPresence: {present: true, weightValid: true, weightG: 80, placementId: 1}};
  if (helpers.formatCupWeight(good) !== '≈ 80.0 g') throw new Error('Cup weight format');
  for (const weight of [null, undefined, NaN, Infinity, '80']) {
    if (helpers.formatCupWeight({...good, cupPresence: {...good.cupPresence, weightG: weight}}) !== '—')
      throw new Error('Invalid cup weight must be unavailable');
  }
  if (helpers.formatCupWeight({...good, cupPresence: {present: false}}) !== 'No cup') throw new Error('Absent cup');
  for (const status of [{}, {...good, cupPresence: {}},
    {...good, cupPresence: {...good.cupPresence, present: false}, scale: {available: true, streamState: 'STALE'}},
    {...good, cupPresence: {...good.cupPresence, weightValid: false}},
    {...good, scale: {available: false, streamState: 'FRESH'}},
    {...good, scale: {available: true, streamState: 'STALE'}}]) {
    if (helpers.formatCupWeight(status) !== '—') throw new Error('Unavailable cup provenance');
  }
  for (const [accessory, accessoryG, expected] of [
    ['present', 42.2, '42.2 g'], ['absent', null, 'None'], ['settling', null, 'Settling…'],
    ['not_tracked', null, 'Not tracked. Lift the cup and put it back.'], ['off', null, 'Off'],
    ['present', null, 'Unknown']]) {
    if (helpers.formatCupAccessory({...good, cupPresence: {accessory, accessoryG}}) !== expected)
      throw new Error('Accessory state: ' + expected);
  }
  if (helpers.formatCupAccessory({...good, scale: {available: true, streamState: 'STALE'},
    cupPresence: {accessory: 'present', accessoryG: 42}}) !== 'Unknown') throw new Error('Stale accessory');
  helpers.clearCupWeights();
  if (Object.values(elements).some(el => el.textContent !== '—')) throw new Error('Stale cup UI');
  for (const [state, expected] of [
    ['empty', 'Waiting for the empty scale to settle'],
    ['ready', 'Ready for a cup'],
    ['pending', 'Taring…'],
    ['machine_not_off', 'Paused while the machine runs'],
    ['disabled', 'Off'],
    ['uncertain', 'Tare the empty scale, then reconnect it'],
  ]) {
    const s = {...good, cupPresence: {present: false, idleTare: state}};
    if (helpers.formatIdleTare(s) !== expected) throw new Error('Idle tare readiness: ' + expected);
  }
  for (const [delta, expected, waitS] of [
    [52, 'Waiting for the empty scale to settle. It reads 52.0 g above empty.'],
    [-12.04, 'Waiting for the empty scale to settle. It reads 12.0 g below empty.'],
    [0.2, 'Waiting for the empty scale to settle'], [null, 'Waiting for the empty scale to settle'],
    [52, 'Waiting for the empty scale to settle. It has read 52.0 g above empty for 4 s.', 4],
    [-12.04, 'Waiting for the empty scale to settle. It has read 12.0 g below empty for 61 s.', 61],
    [0.2, 'Waiting for the empty scale to settle', 9],
  ]) {
    const s = {...good, cupPresence: {present: false, idleTare: 'empty', anchorDeltaG: delta, anchorWaitS: waitS}};
    if (helpers.formatIdleTare(s) !== expected) throw new Error('Idle tare empty offset: ' + expected);
  }
  if (!network.includes('delta.field("cupPresence.anchorDeltaG"') ||
      !network.includes('delta.field("cupPresence.anchorWaitS"')) {
    throw new Error('Home cup delta must carry the empty-reference offset and wait');
  }
  for (const reason of ['remove', 'retry']) {
    const s = {...good, cupPresence: {present: true, idleTare: reason}};
    const text = helpers.formatIdleTare(s);
    if (!text.toLowerCase().includes('lift the cup')) throw new Error('Idle tare recovery');
  }
  if (helpers.formatIdleTare(good) !== '—') throw new Error('Older firmware idle tare fallback');
  for (const [available, streamState, expected] of [[false, 'FRESH', 'Disconnected'],
    [true, 'STALE', 'Not updating'], [true, 'NO_SAMPLE', 'No reading yet']]) {
    const s = {scale: {available, streamState}, cupPresence: {idleTare: 'ready'}};
    if (helpers.formatIdleTare(s) !== expected) throw new Error('Idle tare must show stream health: ' + expected);
  }
  const home = partialHtml.home;
  const diagnostic = partialHtml.diagnostic;
  const cup = home.match(/<details id="cupRow" class="lampRow">([\s\S]*?)<\/details>/);
  if (!cup || !cup[1].includes('id="cupState"') || !cup[1].includes('id="cupWeight"') || !cup[1].includes('id="idleTareStatus"') ||
      !cup[1].includes('id="cupAccessory"') ||
      !/<details id="scaleRow" class="lampRow">[\s\S]*?<\/details><details id="cupRow" class="lampRow">/.test(home) ||
      !/<summary>Scale<\/summary>[\s\S]*?id="dCupWeight"/.test(diagnostic) ||
      !diagnostic.includes('id="dCup"') || !/id="scaleActionButtons"[\s\S]*?data-scale-action="power_off"/.test(diagnostic) ||
      !codeIncludes(source, "setHomeSub('cupWeight',formatCupWeight(s))") ||
      !codeIncludes(viewJs.diagnostic, "t('dCupWeight',R.formatCupWeight(s))") ||
      !codeIncludes(source, 'function noteReachFail(err){clearCupWeights();') ||
      !codeIncludes(source, 'function stopViewPolls(){clearCupWeights();')) {
    throw new Error('Home and Diagnostic cup panel contract');
  }
  // The shared C++ projection is exercised natively by scale_profiler_host_test.
  // Keep the Web-specific legacy labels and shared projection binding explicit.
  if (!network.includes('idleTarePresentationCode(tare, control.cupPresent)') ||
      !network.includes('idleCode == IDLE_WAITING_FOR_SETTLE ? "empty"') ||
      !network.includes('idleCode == IDLE_READY_FOR_CUP ? "ready"') ||
      !network.includes('idleTarePresentationName(idleCode)')) {
    throw new Error('Idle tare Web projection must preserve its public labels');
  }
  const homeStream = (fs.readFileSync(path.join(sketchDir, 'network/OpenBrewByWeightHomeStream.inc'), 'utf8') +
      fs.readFileSync(path.join(sketchDir, 'network/OpenBrewByWeightRecordStreams.inc'), 'utf8'));
  const diagSender = homeStream.slice(
      homeStream.indexOf('bool OpenBrewByWeightNetwork::sendDiagnosticStream'),
      homeStream.indexOf('bool OpenBrewByWeightNetwork::sendLogStream'));
  for (const field of ['delta.field("cupPresence.state"',
                       'delta.field("cupPresence.present"',
                       'delta.field("cupPresence.weightG"',
                       'delta.field("cupPresence.weightValid"']) {
    // Home owns the cup state; the Diagnostic page reads it from the Home model.
    if (diagSender.includes(field) || !network.includes(field)) {
      throw new Error('Home cup deltas required, without a Diagnostic copy: ' + field);
    }
  }
  if (!network.includes('const bool cupWeightValid = control.cupPresent')) {
    throw new Error('Cup weight gating must stay in the Home projection');
  }
}

{
  // Historical disconnect/command summaries render through the shared live
  // renderer (diagnostic.js applyDiagnosticLive), shared with the socket stream.
  const runtimeSource = viewJs.diagnostic;
  const first = runtimeSource.indexOf('function applyDiagnosticLive(');
  const last = runtimeSource.indexOf('\n}', first) + 2;
  if (first < 0 || last < first) throw new Error('Missing scale diagnostic formatters');
  const elements = {};
  const live = new Function('$', '__WEBUI_TEXT__', 'R', 'renderLaMarzoccoDiagnostic',
    runtimeSource.slice(first, last) + ';return applyDiagnosticLive;')(
    id => elements[id] || (elements[id] = {textContent: ''}),
    key => ({'diagnostic.none_2': 'NONE', 'diagnostic.none_3': 'none'}[key] || key),
    {...formatting, formatBackflushState: () => '', formatCupWeight: () => '', formatScaleWeight: () => '',
      formatScaleTimer: () => '', updateScaleRenameUi() {},
      scaleBatteryText: pct => (Number.isInteger(pct) ? pct + '%' : '')}, () => {});
  const record = lastDisconnect => live({laMarzocco: null, safety: {}, scale: {
    lastDisconnect, lastDisconnectReasonName: lastDisconnect ? undefined : 'NONE',
    lastCommandFailure: {sequence: 1, summary: 'volume · status 15 · 0ms'},
    cupPresence: {}, backflush: {}}, cupPresence: {}});
  record({summary: 'SUPERVISION_TIMEOUT · gap · hci 520 · 5s ago'});
  const historical = elements.hLastDisconnect.textContent;
  for (const expected of ['SUPERVISION_TIMEOUT', 'gap', 'hci 520', '5s ago']) {
    if (!historical.includes(expected)) throw new Error('Missing disconnect detail: ' + expected);
  }
  record(null);
  if (elements.hLastDisconnect.textContent !== 'NONE') {
    throw new Error('Legacy scale status compatibility failed');
  }
  if (elements.hScaleCommandFailure.textContent !== 'volume · status 15 · 0ms')
    throw new Error('Command failure must be separate from disconnect');
  live({laMarzocco: null, safety: {}, scale: {lastCommandFailure: {sequence: 0}, cupPresence: {}}, cupPresence: {}});
  if (elements.hScaleCommandFailure.textContent !== 'none') throw new Error('Missing-event rendering');
  if (!elements.dScaleBatteryRow.hidden) throw new Error('A scale without a battery reading hides the row');
  live({laMarzocco: null, safety: {}, scale: {available: true, batteryPct: 62, cupPresence: {}}, cupPresence: {}});
  if (elements.dScaleBatteryRow.hidden || elements.dScaleBattery.textContent !== '62%')
    throw new Error('Diagnostic shows the connected scale battery');
  live({laMarzocco: null, safety: {}, scale: {available: false, batteryPct: 62, cupPresence: {}}, cupPresence: {}});
  if (!elements.dScaleBatteryRow.hidden) throw new Error('A disconnected scale hides its battery');
  // The machine's ages count from the telemetry frame that brought them: other
  // frames never restart the count, and an age that reads the same again does.
  const stamps = new Function('$', '__WEBUI_TEXT__', 'R', 'clock', `let laMarzoccoDiagnosticStatus = null,
    agesUptimeMs = null, agesReceivedAtMs = 0;
    const Date = {now: () => clock.ms}, renderLaMarzoccoDiagnostic = () => {};
    ${runtimeSource.slice(first, last)}
    return (uptimeMs) => {
      applyDiagnosticLive({laMarzocco: {sampleAgeMs: 1000}, health: uptimeMs && {uptimeMs}, safety: {}, scale: {}});
      return laMarzoccoDiagnosticStatus.receivedAtMs;
    };`);
  const clock = {ms: 100};
  const receivedAt = stamps(id => elements[id] || (elements[id] = {textContent: ''}), key => key,
    {...formatting, formatBackflushState: () => '', formatCupWeight: () => '', formatScaleWeight: () => '',
      formatScaleTimer: () => '', updateScaleRenameUi() {}, scaleBatteryText: () => ''}, clock);
  const at = (ms, uptimeMs) => { clock.ms = ms; return receivedAt(uptimeMs); };
  if (at(100) !== 100 || at(150, 8000) !== 150 || at(2000, 8000) !== 150 || at(4150, 12000) !== 4150)
    throw new Error('Machine ages must count from the telemetry frame that carried them');
}
// Scale recording: the automatic-session switch rides the Diagnostic action,
// a recording downloads its frozen window while it keeps running, and Home
// learns of a recording through one transition-only stream field.
{
  const handler = blockAt(network, 'esp_err_t OpenBrewByWeightNetwork::scaleProfileHandler(');
  const download = blockAt(network, 'esp_err_t OpenBrewByWeightNetwork::scaleProfileDownloadHandler(');
  for (const needle of ['static const char *const fields[] = {"action", "enabled"};',
    '(strcmp(action, "auto") == 0 ? jsonBoolean(root, "enabled", enabled)',
    'type = WebCommandType::SCALE_PROFILE_AUTO;'])
    if (!handler.includes(needle)) throw new Error('Scale recording handler misses: ' + needle);
  for (const needle of ['live ? "no (recording)"', 'overwritten=%lu',
    'scaleProfiler().downloadRecords(sent, scaleProfileDownloadBatch, wanted)',
    '"# truncated: %lu records overwritten during download"'])
    if (!download.includes(needle)) throw new Error('Scale recording download misses: ' + needle);
  if (!network.includes('delta.field("scaleRecording", "\\"%s\\"",') ||
      !network.includes('delta.field("scaleRecordingId",'))
    throw new Error('Home must carry the recording state and its session id as fingerprinted fields');
  if (!firmwareCore.includes('case WebCommandType::SCALE_PROFILE_AUTO: {') ||
      !firmwareCore.includes('persistAutoScaleRecord(command.bleScan.autoScaleRecord != 0);') ||
      !firmwareCore.includes('scaleProfiler().setAutoStart(bleScanPersistedSettings.autoScaleRecord ==') ||
      !firmwareCore.includes('autoSession.observe({.connected = link.state == ScaleLinkState::CONNECTED,') ||
      !firmwareCore.includes('if (ended) request = ScaleProfilerRequest::END;'))
    throw new Error('Automatic scale recording must persist, load at boot, and decide per connection');
}

// The Bookoo volume explains, below itself, every value that does not suit
// the alert output, keeps the value, and clears once the mismatch is gone.
{
  const assert = require('assert').strict;
  const els = {
    bookooVolume: {value: '3', attrs: {}, setAttribute(k, v) {this.attrs[k] = v;},
      removeAttribute(k) {delete this.attrs[k];}},
    alertOutputChannel: {value: 'scale_only', noBuzzer: false,
      closest() {return this.noBuzzer ? {} : null;}},
    soundAlertsEnabled: {checked: true},
    bookooVolumeWarning: {id: 'bookooVolumeWarning', textContent: '', hidden: true},
  };
  const R = {uiState: {}};
  const refresh = new Function('$', 'R',
      blockAt(viewJs.settings, 'function refreshBookooVolumeWarning(') +
      ';return refreshBookooVolumeWarning;')(id => els[id], R);
  const cases = [
    ['0', 'scale_only', true, false, null, "won't hear any alert"],
    // Without a buzzer, Off never suggests sending alerts to one.
    ['0', 'scale_priority', true, true, null, 'Choose a volume.'],
    ['0', 'scale_priority', true, false, null, "while it's connected"],
    ['0', 'buzzer_only', true, false, null, ''],
    ['3', 'buzzer_only', true, false, null, "this volume isn't used"],
    ['3', 'buzzer_only', true, true, null, ''],
    ['3', 'scale_only', true, false, null, ''],
    ['5', 'scale_priority', true, false, 'bookoo_ultra', 'goes up to 3'],
    ['5', 'scale_priority', true, false, 'bookoo_mini', ''],
    ['255', 'scale_only', true, false, null, ''],
    ['0', 'scale_only', false, false, null, ''],
  ];
  for (const [volume, channel, sound, noBuzzer, model, expected] of cases) {
    els.bookooVolume.value = volume;
    els.alertOutputChannel.value = channel;
    els.alertOutputChannel.noBuzzer = noBuzzer;
    els.soundAlertsEnabled.checked = sound;
    R.uiState.bookooModel = model;
    refresh();
    const w = els.bookooVolumeWarning;
    assert.equal(els.bookooVolume.value, volume, 'the warning never changes the value');
    assert.equal(w.hidden, !expected, `${volume}/${channel}`);
    assert.ok(expected ? w.textContent.includes(expected) : w.textContent === '', `${volume}/${channel}`);
    assert.equal(els.bookooVolume.attrs['aria-describedby'], expected ? w.id : undefined);
  }
  assert.ok(!/\bmessage\(/.test(blockAt(viewJs.settings, 'function refreshBookooVolumeWarning(')),
      'Bookoo volume warnings belong below the setting, never in the message bar');
}
