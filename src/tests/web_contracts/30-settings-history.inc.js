{
  const childId = 'touchStopFallbackEnabled';
  const formatter = blockAt(runtimeJs, 'function formatShotEnded(');
  const ended = new Function(blockAt(runtimeJs, 'function verdictLabel(') +
    blockAt(runtimeJs, 'function shotEndedKind(') + formatter +
    ';return formatShotEnded;')();
  for (const reason of ['touch_weight_fallback', 'TOUCH_WEIGHT_FALLBACK']) {
    if (ended(reason) !== 'Scale touched')
      throw new Error('Ended must identify sustained-weight touch protection');
  }
  // The controller could not stop the machine: never claim an auto-stop.
  for (const reason of ['STOP_UNCONFIRMED', 'other'])
    if (ended(reason) !== 'Stop not confirmed')
      throw new Error('Ended must not claim a stop the machine never confirmed');
  for (const [reason, label] of [['extended_max_weight', 'Fast'], ['FAST_EXTRACTION_MIN_TIME', 'Fast'],
      ['slow_min_weight', 'Slow'], ['SLOW_EXTRACTION_MAX_TIME', 'Slow']]) {
    if (ended(reason, 'on_recipe') !== label)
      throw new Error('Ended must show Fast or Slow for extended and lowered cut stops');
  }
  if (!codeIncludes(statsRuntimeJs, 'formatShotEnded(r.stopDetail, r.verdict)') ||
      !codeIncludes(runtimeJs, 'formatShotEnded(d.endReason, d.verdict)')) {
    throw new Error('Stats and Home must share the Ended cause formatter');
  }
  if (html.indexOf(`id="${childId}"`) < html.indexOf('id="avoidAccidentalTouchEnabled"') ||
      !html.includes(`id="${childId}" type="checkbox" checked`) ||
      !network.includes('FIELD_BOOLEAN", "touchStopFallbackEnabled"')) {
    throw new Error('Touch fallback must be a default-ON subordinate setting');
  }
  const groups = runtimeJs.slice(runtimeJs.search(/function\s+updateConfigGroups\(\)\s*\{/),
    runtimeJs.indexOf('function extRate('));
  const payload = blockAt(allJs, 'function brewPayload()');
  const bindings = viewJs.settings.slice(
    viewJs.settings.search(/document\s*\.\s*querySelectorAll\(\s*['"]#workflowPanel input/),
    viewJs.settings.search(/\/\/ Set drip and Set learning speed apply at once/));
  // Shared switches save with Shared settings from their checkbox state, so
  // a disabled touch fallback keeps its saved value.
  const machine = blockAt(viewJs.settings, 'function machinePayload(');
  if (!['cupProtectionEnabled', 'stopIfCupRemoved', 'requireCupToStart',
        'avoidAccidentalTouchEnabled', childId, 'autoToManualGuardEnabled']
        .every(k => codeIncludes(machine, `"${k}",`)) ||
      !codeIncludes(machine, '].map((k) => [k, $(k).checked]),')) {
    throw new Error('Saving a disabled touch fallback must preserve its value');
  }
  for (const parent of [false, true]) for (const saved of [false, true]) {
    for (const bbw of [false, true]) for (const mutable of [false, true]) {
      const nodes = {};
      const get = id => nodes[id] ||= {
        checked: false, value: 'off', disabled: !mutable, closest: () => null
      };
      get('avoidAccidentalTouchEnabled').checked = parent;
      get(childId).checked = saved;
      get('brewByWeight').checked = bbw;
      get('autoToManualGuardEnabled').checked = saved;
      for (const key of ['cupProtectionEnabled', 'stopIfCupRemoved', 'requireCupToStart'])
        get(key).checked = saved;
      const document = {
        querySelector: () => null,
        querySelectorAll: selector => selector === '.touchStopOpt' ? [{
          classList: {toggle() {}}, querySelectorAll: () => [get(childId)]
        }] : [],
        documentElement: {classList: {contains: () => false}}
      };
      const refresh = new Function('$', 'document', 'controlsMutable', 'updateScalePreferenceOptions',
        'soundAlertsAreOn', 'updateScaleIncapableAlertControls', 'number',
        'updateBullseyeControls', 'updateBbwControls', groups + ';return updateConfigGroups;')(
        get, document, mutable, () => {}, () => true, () => {}, () => 50,
        () => {}, () => {});
      refresh();
      if (get(childId).checked !== saved ||
          get(childId).disabled !== (!mutable || !parent || !bbw)) {
        throw new Error('Inactive touch fallback must retain its saved checkbox value');
      }
      if (get('scaleLossOffNote').hidden !== saved)
        throw new Error('The scale-loss stop time must say when the backup is off');
      const result = new Function('$', 'R', 'document',
        payload + ';return brewPayload();')(get, {number: () => 36, sToMs: () => 1000, bbwFormPresetId: 1}, document);
      if (result.brewByWeight !== bbw ||
          [childId, 'cupProtectionEnabled', 'stopIfCupRemoved', 'requireCupToStart'].some(k => k in result) ||
          ['operationalWallMs', 'bbwProtectionMs'].some(k => result[k] !== 1000) ||
          ['doseG', 'goalWeightG', 'fastBeforeS', 'slowAfterS', 'fastMarginG', 'slowMarginG']
            .some(k => result[k] !== 36)) {
        throw new Error('The preset save must carry only the recipe');
      }
      if (mutable && parent) {
        const field = get('brewByWeight'), events = {};
        field.id = 'brewByWeight';
        field.addEventListener = (type, fn) => events[type] = fn;
        // Settings-owned helpers are module locals; the rest come from R.
        new Function('document', 'R',
            'const {clearBrewFieldErrors, refreshBrewWarnings, refreshBookooVolumeWarning,' +
            ' renderPresetReview, linkRecipe} = R, autosave = {};' + bindings)(
            {querySelectorAll: () => [field]}, {
          settingsSectionOf: () => 'brew', noteEdit() {}, linkRecipe() {}, uiState: {editedFields: new Set()},
          clearBrewFieldErrors() {}, refreshBrewWarnings() {}, refreshBookooVolumeWarning() {},
          updateBbwControls() {}, updateConfigGroups: refresh, renderPresetReview() {}
        });
        for (const type of ['input', 'change']) {
          field.checked = !field.checked;
          events[type]({type});
          if (get(childId).checked !== saved || get(childId).disabled === field.checked)
            throw new Error('BBW edits must update the fallback immediately without polling');
        }
      }
    }
  }
}

{
  const labels = ['Tare when you place a cup',
    'Tare items added to a cup', 'Tare when the shot starts',
    'Tare a late cup'];
  if (labels.some(label => !html.includes(label)) ||
      !html.includes('id="autoTareOutsideBrew" type="checkbox" checked') ||
      !html.includes('id="retareAccessoryOutsideBrew" type="checkbox" checked') ||
      html.indexOf('id="retareAccessoryOutsideBrew"') <
          html.indexOf('id="autoTareOutsideBrew"') ||
      html.indexOf('id="retareAccessoryOutsideBrew"') >
          html.indexOf('id="autoTare"') ||
      !network.includes('FIELD_BOOLEAN", "autoTareOutsideBrew"') ||
      !network.includes('FIELD_BOOLEAN", "retareAccessoryOutsideBrew"') ||
      !network.includes('"retareAccessoryOutsideBrew"') ||
      !firmwareCore.includes('candidate.autoTareOutsideBrew = command.config.autoTareOutsideBrew;')) {
    throw new Error('Idle tare must have an independent default-ON machine setting');
  }
  // Runtime helpers are injected as parameters, so drop the module qualifier.
  const payloadLine = blockAt(allJs, 'function machinePayload()').replace(/\bR\./g, '');
  if (!payloadLine) throw new Error('Missing machine payload function');
  const makePayload = new Function('$', 'number', 'sToMs', 'extRate',
    payloadLine + ';return machinePayload();');
  for (const idleOn of [false, true]) for (const accessoryOn of [false, true]) {
    const payload = makePayload(id => ({checked: (id === 'autoTareOutsideBrew' && idleOn) ||
      (id === 'retareAccessoryOutsideBrew' && accessoryOn),
      value: 'off'}), () => 1, () => 1000, value => value);
    if (payload.autoTareOutsideBrew !== idleOn ||
        payload.retareAccessoryOutsideBrew !== accessoryOn || payload.autoTare !== false) {
      throw new Error('Idle/accessory tare payload must be independent of shot-start tare');
    }
  }
  if (!codeIncludes(js, "['autoTare','autoTareOutsideBrew','retareAccessoryOutsideBrew','brewByWeight'")) {
    throw new Error('Settings hydration must restore both saved idle tare values');
  }
}

{
  const ids = ['presetNewCoffeeBtn', 'presetNewBtn', 'presetDupBtn', 'presetResetBtn',
    'presetDeleteBtn'];
  for (const id of ids) {
    if (!new RegExp(`id="${id}"[^>]*\\bdisabled>`).test(partialHtml.settings)) {
      throw new Error(`${id} must start disabled before settings load`);
    }
  }
  const source = runtimeJs.slice(runtimeJs.search(/function\s+updatePresetActionButtons\(\)\s*\{/),
    runtimeJs.indexOf('async function applyPreset('));
  const update = new Function('$', 'document', 'selectedPreset', 'controlsMutable', 'presetsLoaded',
    source + ';updatePresetActionButtons();');
  for (const loaded of [false, true]) for (const mutable of [false, true]) {
    for (const preset of [null, {isFactory: true, shotStats: {total: 3}}, {isFactory: false}]) {
      const nodes = Object.fromEntries(ids.map(id => [id,
        {id, disabled: false, classList: {toggle() {}}}]));
      update(id => nodes[id], {querySelectorAll: () => ids.map(id => nodes[id])},
        () => preset, mutable, loaded);
      const ready = loaded && mutable;
      const expected = [!ready || !preset?.shotStats?.total, !ready, !ready,
        !ready || !preset?.isFactory, !ready || !preset || !!preset.isFactory];
      if (ids.some((id, i) => nodes[id].disabled !== expected[i])) {
        throw new Error('Preset actions must wait for data and preserve editing restrictions');
      }
    }
  }
  if (!codeIncludes(runtimeJs, 'function ingestPresets(s){if(!s.presets)return;presetsLoaded=true;')) {
    throw new Error('Preset actions must refresh after loading settles');
  }
}

if (/R\.(homeFlushConfig|homeFlushPreset|configLoaded|formRev|brewDirty)\s*=/.test(js) ||
    !codeIncludes(js, 'function invalidateSettingsHydration(') ||
    !codeIncludes(js, 'function clearBrewDirty(')) {
  throw new Error(
      'View modules must call runtime helpers instead of assigning read-only ESM namespace exports');
}
if (!codeIncludes(ui, '<legend>Presets</legend>') ||
    !codeIncludes(ui, '<legend>Shared settings</legend><p class="scopeNote">These settings') ||
    !codeIncludes(ui, '<summary>Network</summary>') ||
    !codeIncludes(ui, '<summary>Access</summary>') ||
    !codeIncludes(ui, '<summary>Frontend</summary>') ||
    !codeIncludes(ui, 'id="presetCards"') ||
    partialHtml.settings.includes('id="presetCardsState"') ||
    partialHtml.settings.includes('class="presetCard skeleton"') ||
    codeIncludes(runtimeJs, 'settlePanel(') ||
    !partialHtml.settings.includes('id="presetCardsWrap" class="panelWrap"') ||
    !css.includes('.panelWrap{position:relative}') ||
    !codeIncludes(ui, 'id="presetNewBtn"') ||
    !codeIncludes(ui, 'id="presetDupBtn"') ||
    codeIncludes(ui, 'id="presetLoadBtn"') ||
    codeIncludes(ui, 'id="presetSaveBtn"') ||
    html.includes('id="saveBrewPresetButton"') || html.includes('id="saveConfigButton"') ||
    html.includes('id="exportShotsButton" class="btnGlyph btnInvert"') ||
    !css.includes('font-variant-emoji:text') ||
    !html.includes('<span class="g" aria-hidden="true">×</span>') ||
    !html.includes('<span class="g" aria-hidden="true">✓</span>') ||
    codeIncludes(ui, '💾') || codeIncludes(ui, '⚡') ||
    codeIncludes(ui, 'Save preset') ||
    !codeIncludes(ui, 'id="presetResetBtn"') ||
    !codeIncludes(ui, 'id="presetDeleteBtn"') ||
    !codeIncludes(ui, 'id="presetRenameDialog"') ||
    // The rename sheet checks the name itself, so an empty field never
    // blocks closing it.
    !/<form method="dialog" id="presetRenameForm" novalidate>/.test(partialHtml.settings) ||
    !codeIncludes(ui, 'id="homePresetAcc"') ||
    !html.includes('<legend>Presets</legend>') ||
    html.indexOf('id="presetPanel"') > html.indexOf('<legend>Presets <button type="button" id="presetLockButton"') ||
    html.indexOf('<legend>Presets <button type="button" id="presetLockButton"') > html.indexOf('id="homePresetAcc"') ||
    html.indexOf('id="homePresetBlock"') > html.indexOf('id="homePresetAcc"') ||
    codeIncludes(ui, 'id="quickSettingsPanel"') ||
    codeIncludes(ui, 'id="stopPanel"') || codeIncludes(ui, 'homeBrewByWeight') ||
    codeIncludes(ui, 'HOME_GUARD_SWITCHES') || codeIncludes(ui, 'presetLockNote') ||
    html.includes('id="homeBbwSub"') ||
    html.includes('id="homeNoScaleBbwMode"') ||
    !codeIncludes(ui, 'function formatAccidentalTouch(') ||
    html.includes('id="homeAlertsSub"') ||
    html.includes('>Alerts<span') ||
    html.indexOf('id="homePresetBlock"') > html.indexOf('id="equipmentPanel"') ||
    html.indexOf('<summary>Scale guard</summary>') < 0 ||
    html.indexOf('<summary>Fast shots</summary>') < 0 ||
    html.indexOf('<summary>Cup protection</summary>') < 0 ||
    html.indexOf('<summary>Recipe</summary>') >
        html.indexOf('<summary>Fast shots</summary>') ||
    html.indexOf('<summary>Fast shots</summary>') >
        html.indexOf('<summary>Cup protection</summary>') ||
    !codeIncludes(ui, 'id="cupProtectionEnabled"') ||
    html.indexOf('id="cupProtectionEnabled"') >
        html.indexOf('id="stopIfCupRemoved"') ||
    !codeIncludes(ui, 'id="stopIfCupRemoved"') ||
    !codeIncludes(ui, 'id="requireCupToStart"') ||
    html.indexOf('id="requireCupToStart"') >
        html.indexOf('<summary>Scale guard</summary>') ||
    codeIncludes(ui, 'id="cupPresentWeightG"') ||
    html.includes('id="cupPresentWeightG"') ||
    html.includes('id="requireCupToStart" type="checkbox" checked') ||
    !codeIncludes(ui, 'lift it and put it back.') ||
    html.indexOf('<summary>Slow shots</summary>') < 0 ||
    html.indexOf('<summary>Scale-loss backup</summary>') < 0 ||
    html.includes('<summary>Avoid accidental touch</summary>') ||
    html.indexOf('<summary>Cup protection</summary>') >
        html.indexOf('id="avoidAccidentalTouchEnabled"') ||
    html.indexOf('id="avoidAccidentalTouchEnabled"') >
        html.indexOf('<summary>Scale guard</summary>') ||
    html.indexOf('<summary>Fast shots</summary>') >
        html.indexOf('<summary>Slow shots</summary>') ||
    html.indexOf('<summary>Slow shots</summary>') >
        html.indexOf('<summary>Scale-loss backup</summary>') ||
    !codeIncludes(ui, 'function withCommandGate(') ||
    codeIncludes(ui, 'el.disabled=!controlsMutable||off||pend') ||
    !codeIncludes(ui, "classList.toggle('fieldOff',off)") ||
    !codeIncludes(ui, 'function cleanBrewForm(') ||
    html.includes('id="homeSoundAlertsEnabled"') ||
    !css.includes('justify-content:space-between') ||
    css.includes('.homeSwitchGrid') ||
    !css.includes('border-bottom:1px solid') ||
    css.includes('.switchState') ||
    css.includes('.homeGuardGrid') ||
    css.includes('.ruleChartHead') || css.includes('.ruleChartMode') ||
    codeIncludes(ui, 'id="clearLastShotButton"') ||
    css.includes('#shotPanel') ||
    !css.includes(':is(#shotTable,#historyTable) .btnGlyph{border:0;min-height:var(--tap);min-width:var(--tap);padding:0;flex:0 0 auto;background:none;filter:none') ||
    html.includes('id="lastCycle"') ||
    !codeIncludes(ui, 'function renderShotHero(') ||
    !codeIncludes(ui, 'function renderShotSpark(') ||
    !network.includes('\\"lastShot\\"') ||
    !network.includes('\\"curve\\":{"') ||
    !network.includes('formatShotCurveJsonBody') ||
    network.includes('lastShotClearHandler') ||
    network.includes('LAST_SHOT_CLEAR_NOT_CONFIRMED') ||
    !firmware.includes('lastShotFromEndedCycle') ||
    !firmware.includes('endedCycleDurationMs') ||
    firmware.includes('elapsedMs(relayBeforeOpen.closedAtMs)') ||
    firmware.includes('bool clearLastShot()') ||
    !firmware.includes('clearLastShotRuntimeState') ||
    !firmware.includes('serviceShotStorePersistence') ||
    !firmware.includes('durableFlashWriteAllowed(') ||
    !domainCore.includes('durableFlashWriteAllowed') ||
    !activationStoresIo.includes('shotLogPersistFailLatched_') ||
    !firmwareCore.includes(
        'shotStorePersistImage->serviceStep(FLASH_IO_LOCK_TIMEOUT_MS,') ||
    !firmwareCore.includes('shotStorePersistRetryAtMs') ||
    !firmwareCore.includes('SHOT_STORE_PERSIST_RETRY_MS') ||
    !firmware.includes('noteScaleHistory(seenMac, seenName, false)') ||
    wallClock.includes('monotonicMs >= anchorMonotonicMs_') ||
    !wallClock.includes('monotonicElapsedMs(monotonicMs, anchorMonotonicMs_)') ||
    !network.includes('StaJoinHints OpenBrewByWeightNetwork::staJoinHints()') ||
    !dualSlotFlashIo.includes(
        'flashIoWriteChunked(part, targetOffset, bytes, kHeaderBytes)') ||
    !lastShotIo.includes('copyToFlashIoScratch(&blob_') ||
    !jsonArena.includes('static const bool initialized') ||
    !jsonArena.includes('JSON_DOCUMENT_MAX_BYTES') ||
    !jsonArena.includes('JSON_DOCUMENT_MAX_DEPTH') ||
    !network.includes('workBuf_->~NetworkWorkBuf()') ||
    !firmware.includes('resetAllDurableStoresForNetwork') ||
    !firmware.includes(
        'return resetAllDurableStoresForNetwork(persistedSettings)') ||
    !network.includes('historyMutationAllowed') ||
    !network.includes('controlAllowsHistoryMutation') ||
    // One gate call per destructive history handler (shared helper plus
    // call sites); a dedup that reduces the raw occurrences is fine as long
    // as the gate itself stays in the network sources.
    (network.match(/historyMutationAllowed/g) || []).length < 4 ||
    codeIncludes(ui, 'id="view-presets"') ||
    codeIncludes(ui, 'data-route="/presets"') ||
    codeIncludes(ui, 'id="presetsPageCards"') ||
    codeIncludes(ui, 'id="homePresetChips"') ||
    codeIncludes(ui, 'id="homePresetCards"') ||
    !codeIncludes(ui, "action:'new'") ||
    !codeIncludes(ui, "action:'duplicate'") ||
    !codeIncludes(ui, "action:'rename'") ||
    !codeIncludes(ui, 'answer === "alt" ? "restore_factory_values" : "restore_factory_recipe"') ||
    !codeIncludes(ui, 'function startRenamePreset(') ||
    !codeIncludes(ui, 'function updatePresetActionButtons(') ||
    !codeIncludes(ui, 'function presetSummary(p)') ||
    !codeIncludes(ui, 'badge.textContent = presetBadge(p)') ||
    !codeIncludes(ui, 'flushSettings()') ||
    !codeIncludes(ui, 'saveBrewPreset') ||
    !codeIncludes(ui, '/api/v1/presets') ||
    codeIncludes(ui, 'id="presetNameInput"') ||
    !network.includes('/api/v1/presets') ||
    !network.includes('presetsHandler') ||
    !network.includes('restore_factory_values') ||
    !network.includes('restore_factory_recipe') ||
    !network.includes('delta.hashedField("presets"') ||
    network.includes('"/presets"') ||
    !css.includes('.presetCard') ||
    !css.includes('.presetAccItem') ||
    !css.includes('.btnGlyph') ||
    !css.includes('.btnGlyph .g') ||
    !css.includes('.btnGlyph .t')) {
  throw new Error('Brew presets CRUD UI must block factory delete, support reset, click-to-load, and save pending edits before switching');
}
{
  // Every top-level group draws its icon from a sprite symbol (initGroupRows).
  const assert = require('assert').strict;
  const sprites = rawShellHtml + rawPartialHtml.settings + rawPartialHtml.admin;
  for (const view of ['settings', 'admin']) {
    const nested = [];
    for (const [tag, attributes = ''] of rawPartialHtml[view].matchAll(/<details\b([^>]*)>|<\/details>/g)) {
      if (tag === '</details>') { nested.pop(); continue; }
      const group = /\bcfgGroup\b/.test(attributes), key = /data-g="([^"]+)"/.exec(attributes)?.[1];
      if (group && key && !nested.includes(true))
        assert(sprites.includes(`<symbol id="g-${key}"`), `${view} group ${key} has no icon`);
      nested.push(group);
    }
  }
  const diagHtml = html.slice(html.indexOf('id="view-diagnostic"'), html.indexOf('id="view-settings"'));
  const adminHtml = html.slice(html.indexOf('id="view-admin"'),
                               html.indexOf('id="firmwareFooter"'));
  const statusHtml = html.slice(html.indexOf('id="equipmentPanel"'),
                                html.indexOf('id="actionsPanel"'));
  if (!codeIncludes(ui, 'id="hCpu5s"') ||
      !codeIncludes(ui, 'id="hCpu1m"') ||
      !codeIncludes(ui, 'id="hCpu5m"') ||
      !codeIncludes(ui, 'id="hCpuMhz"') ||
      !codeIncludes(ui, 'id="hWifiState"') ||
      !codeIncludes(ui, 'id="hWifiPs"') ||
      !codeIncludes(ui, 'id="hWifiCoex"') ||
      !codeIncludes(ui, 'id="hSsid"') ||
      !codeIncludes(ui, 'id="hWifiChannel"') ||
      !codeIncludes(ui, 'id="hWifiIp"') ||
      !codeIncludes(ui, 'id="hWifiSignal"') ||
      !codeIncludes(ui, 'id="hWifiRssi"') ||
      !codeIncludes(ui, 'id="hApState"') ||
      !codeIncludes(ui, 'id="hApSsid"') ||
      !codeIncludes(ui, 'id="hApIp"') ||
      !codeIncludes(ui, 'id="hApClients"') ||
      !codeIncludes(ui, 'id="hUptime"') ||
      !codeIncludes(ui, 'id="hFirmware"') ||
      !codeIncludes(ui, 'id="hBoot"') ||
      !codeIncludes(ui, 'id="hResetReason"') ||
      !codeIncludes(ui, 'id="hTemp"') ||
      !codeIncludes(ui, 'id="hTPeak"') ||
      !codeIncludes(ui, 'id="hRamT"') ||
      !codeIncludes(ui, 'id="hRamU"') ||
      !codeIncludes(ui, 'id="hRamF"') ||
      !codeIncludes(ui, 'id="hTaskState"') ||
      !codeIncludes(ui, 'id="hTaskElapsed"') ||
      !codeIncludes(ui, 'id="taskProfilerStartButton"') ||
      !codeIncludes(ui, 'id="taskProfilerStopButton"') ||
      !codeIncludes(ui, 'id="hProfileState"') ||
      !codeIncludes(ui, 'id="hProfileElapsed"') ||
      !codeIncludes(ui, 'id="hProfileRecords"') ||
      !codeIncludes(ui, 'id="hProfileCapacity"') ||
      !codeIncludes(ui, 'id="hProfileWindow"') ||
      !codeIncludes(ui, 'id="scaleProfileAuto"') ||
      !codeIncludes(ui, 'id="scaleProfileStartButton"') ||
      !codeIncludes(ui, 'id="scaleProfileStopButton"') ||
      !codeIncludes(ui, 'id="scaleProfileDeleteButton"') ||
      !codeIncludes(ui, 'id="scaleProfileDownloadButton"') ||
      !codeIncludes(ui, 'btnGlyph btnInvert scaleProfileCtl"') ||
      !codeIncludes(ui, 'function applyScaleProfile(') ||
      !codeIncludes(ui, '/api/v1/diagnostic/scale-profile') ||
      !codeIncludes(ui, 'id="taskTable"') ||
      !codeIncludes(ui, 'id="taskTableBody"') ||
      !codeIncludes(ui, 'id="taskTableHint"') ||
      !codeIncludes(ui, 'function applyTaskProfiler(') ||
      !codeIncludes(ui, "[['taskProfiler','profiler','enabled'],['scaleProfile','scale-profile','action']") ||
      !codeIncludes(ui, 'id="hHeapMin"') ||
      !codeIncludes(ui, 'id="hHeapLargest"') ||
      !codeIncludes(ui, 'id="hPsramT"') ||
      !codeIncludes(ui, 'id="hPsramF"') ||
      !codeIncludes(ui, 'id="hPsramL"') ||
      !codeIncludes(ui, 'id="hLoopGap"') ||
      !codeIncludes(ui, 'id="hLoopMax"') ||
      !codeIncludes(ui, 'id="loopMaxResetButton"') ||
      !diagHtml.includes('Longest gap (<button id="scaleGapMaxResetButton" class="inlineAction diagCtl diagGate" type="button">Reset</button>)') ||
      !codeIncludes(ui, 'id="hScaleGapMax"') ||
      !codeIncludes(ui, 'id="loopTimingTable"') ||
      !codeIncludes(ui, 'id="loopTimingBody"') ||
      !diagHtml.includes('<th>Loop gap</th><th>Loop max</th>') ||
      !codeIncludes(ui, "[['loopMax','loop-max'],['scaleGapMax','scale-gap-max']") ||
      !codeIncludes(ui, "$(id+'ResetButton').onclick=()=>R.command('/api/v1/diagnostic/'+path+'/reset',{})") ||
      !codeIncludes(ui, "t('hScaleGapMax',withUnit(num(sc.maxPacketGapMs),") ||
      !codeIncludes(ui, 'id="lastCommandState"') ||
      !codeIncludes(ui, 'function updH(') ||
      !codeIncludes(ui, 'updH(s.health,s.safety)') ||
      !codeIncludes(ui, 'function applyDiagnosticStatus(') ||
      !codeIncludes(ui, "t('hLoopMax',withUnit(num(s.health.loopMaxGapMs),") ||
      !codeIncludes(ui, 'h.uptimeMs') ||
      !codeIncludes(ui, 'h.minimumFreeHeapBytes') ||
      !codeIncludes(ui, 'h.largestFreeHeapBlockBytes') ||
      !codeIncludes(ui, 'h.heap') ||
      !codeIncludes(ui, 'h.psramSizeBytes') ||
      !codeIncludes(ui, 'h.psramFreeBytes') ||
      !codeIncludes(ui, 'h.psramLargestFreeBlockBytes') ||
      !codeIncludes(ui, "withUnit(num(n/1024,1),'KB')") ||
      !codeIncludes(ui, 'resetReasonCode') ||
      !codeIncludes(ui, "RR[s.resetReasonCode]") ||
      !network.includes('"health.hwmon.') ||
      !network.includes('cpuLoad5s') ||
      !network.includes('cpuLoad1m') ||
      !network.includes('cpuLoad5m') ||
      !network.includes('cpu0Busy') ||
      !network.includes('cpu1Busy') ||
      !network.includes('cpuLoadValid') ||
      !network.includes('cpuMhz') ||
      !network.includes('flashReadMode') ||
      !network.includes('flashReadModeBuilt') ||
      !network.includes('flashMhz') ||
      !network.includes('psramMhz') ||
      !network.includes('psramMode') ||
      !network.includes('psramEcc') ||
      !network.includes('psramEccErrors') ||
      !codeIncludes(ui, 'cpuLoad5s') ||
      !codeIncludes(ui, 'cpuLoad1m') ||
      !codeIncludes(ui, 'cpuLoad5m') ||
      !codeIncludes(ui, 'cpuLoadValid') ||
      !codeIncludes(ui, 'cpuMhz') ||
      !codeIncludes(ui, 'id="hFlashMode"') ||
      !codeIncludes(ui, 'id="hFlashMhz"') ||
      !codeIncludes(ui, 'id="hPsramMode"') ||
      !codeIncludes(ui, 'id="hPsramClock"') ||
      !codeIncludes(ui, 'id="hPsramEcc"') ||
      !codeIncludes(ui, 'w.flashReadMode') ||
      !codeIncludes(ui, 'w.flashReadModeBuilt') ||
      !codeIncludes(ui, 'w.flashMhz') ||
      !codeIncludes(ui, 'w.psramMode') ||
      !codeIncludes(ui, 'w.psramMhz') ||
      !codeIncludes(ui, 'w.psramEcc') ||
      !codeIncludes(ui, 'w.psramEccErrors') ||
      !codeIncludes(ui, "mhz(w.cpuMhz)") ||
      !codeIncludes(ui, 'w.cpu0Busy') ||
      !codeIncludes(ui, 'w.cpu1Busy') ||
      !codeIncludes(ui, "t+' ('+num(a,2)+' + '+num(b,2)+')'") ||
      !codeIncludes(ui, "split(w.cpuLoad5s,w.cpu0Busy,w.cpu1Busy)") ||
      !network.includes('tempPeakC') ||
      !network.includes('ramTotalBytes') ||
      !network.includes('"health.uptimeMs"') ||
      !network.includes('"health.minimumFreeHeapBytes"') ||
      !network.includes('"health.largestFreeHeapBlockBytes"') ||
      !network.includes('"health.psramSizeBytes"') ||
      !network.includes('"health.psramFreeBytes"') ||
      !network.includes('"health.psramLargestFreeBlockBytes"') ||
      !network.includes('"safety.resetReasonCode"') ||
      !diagHtml.includes('id="diagnosticsPanel"') ||
      !diagHtml.includes('<legend>Diagnostics</legend>') ||
      !diagHtml.includes('<summary>States</summary>') ||
      !diagHtml.includes('<summary>Guards</summary>') ||
      !diagHtml.includes('<summary>Machine I/O</summary>') ||
      !diagHtml.includes('<summary>Serial</summary>') ||
      !diagHtml.includes('id="dSerialIo4"') ||
      !diagHtml.includes('id="dSerialState"') ||
      !diagHtml.includes('<summary>WiFi</summary>') ||
      !diagHtml.includes('<summary>AP</summary>') ||
      !diagHtml.includes('<summary>CPU</summary>') ||
      !diagHtml.includes('<summary>Flash and PSRAM</summary>') ||
      !diagHtml.includes('<summary>CPU profiling</summary>') ||
      !diagHtml.includes('<summary>RAM</summary>') ||
      !diagHtml.includes('<summary>HEAP</summary>') ||
      !diagHtml.includes('<summary>Scale</summary>') ||
      !diagHtml.includes('<summary>Date and time</summary>') ||
      !diagHtml.includes('<summary>Misc</summary>') ||
      !diagHtml.includes('id="dMachine"') ||
      !diagHtml.includes('id="dBrew"') ||
      !diagHtml.includes('id="dCup"') ||
      !diagHtml.includes('id="dGuardNoScaleUser"') ||
      !diagHtml.includes('id="dGuardNoScaleRaw"') ||
      !diagHtml.includes('id="dGuardAtmUser"') ||
      !diagHtml.includes('id="dGuardSlowUser"') ||
      !diagHtml.includes('id="dGuardFastUser"') ||
      !diagHtml.includes('id="dGuardTouchUser"') ||
      !diagHtml.includes('id="dGuardCupUser"') ||
      !diagHtml.includes('id="exportDebugDataButton"') ||
      !diagHtml.includes('id="dActivator"') ||
      !diagHtml.includes('id="dReed"') ||
      !diagHtml.includes('class="paddleOnly">Paddle</strong>') ||
      !diagHtml.includes('class="momentaryOnly">Switch</strong>') ||
      !diagHtml.includes('class="metric reedOnly"') ||
      !diagHtml.includes('id="dRelay"') ||
      !diagHtml.includes('id="dSource"') ||
      !diagHtml.includes('id="dSafety"') ||
      !diagHtml.includes('id="dFault"') ||
      !diagHtml.includes('id="dWatchdog"') ||
      !diagHtml.includes('id="dExternal"') ||
      !diagHtml.includes('id="dStream"') ||
      !diagHtml.includes('id="dControl"') ||
      !diagHtml.includes('id="dScaleRssi"') ||
      !diagHtml.includes('id="hScaleRate"') ||
      !diagHtml.includes('id="hRecoveredStales"') ||
      !diagHtml.includes('id="hStaleTime"') ||
      !codeIncludes(ui, "t('dMachine',s.machineState)") ||
      !codeIncludes(ui, "t('hFirmware',s.firmwareVersion)") ||
      !codeIncludes(ui, "t('hBoot',typeof s.bootId==='number'&&s.bootId?'#'+s.bootId:'')") ||
      !codeIncludes(ui, "t('dBrew',formatBackflushState(s)||s.state)") ||
      !codeIncludes(ui, "t('dCup',cp.state)") ||
      !codeIncludes(ui, 'function applyDiagnosticGuards(') ||
      !codeIncludes(ui, 'function exportDebugData(') ||
      !codeIncludes(ui, '/api/v1/debug/export') ||
      !codeIncludes(ui, "t('dActivator',s.physicalActivatorOn?'ON':'OFF'") ||
      !codeIncludes(ui, "t('dReed',s.reedOn?'ON':'OFF')") ||
      !codeIncludes(ui, "t('dStream',sc.streamState)") ||
      !codeIncludes(ui, "t('dControl',sc.controlState)") ||
      !codeIncludes(ui, "t('dScaleRssi',typeof sc.rssi==='number'?dbm(sc.rssi):'')") ||
      !codeIncludes(ui, "t('hScaleRate',typeof wi==='number'&&wi>0?") ||
      !codeIncludes(ui, "sub('{0} Hz (≈{1} ms)',[num(1000/wi,1),wi])") ||
      !codeIncludes(ui, "t('hRecoveredStales',String(sc.recoveredStaleCount))") ||
      !codeIncludes(ui, "t('hStaleTime',typeof sc.recoveredStaleMs==='number'?withUnit(num(sc.recoveredStaleMs),UNIT.ms):''") ||
      !diagHtml.includes('<strong>Heap min</strong>') ||
      !diagHtml.includes('<strong>Heap largest</strong>') ||
      !diagHtml.includes('<strong>PSRAM size</strong>') ||
      !diagHtml.includes('<strong>PSRAM free</strong>') ||
      !diagHtml.includes('<strong>PSRAM largest</strong>') ||
      !diagHtml.includes('<strong>Clock</strong>') ||
      !diagHtml.includes('<strong>Temp current</strong>') ||
      !diagHtml.includes('<strong>Temp peak</strong>') ||
      // 25 Diagnostics sections and folds, plus the log's Logging settings.
      (diagHtml.match(/<details/g) || []).length !== 26 ||
      // Shot storage is its own section after HEAP and NVS, read when opened.
      diagHtml.indexOf('<summary>HEAP</summary>') > diagHtml.indexOf('<summary>Shot storage</summary>') ||
      diagHtml.indexOf('<summary>Shot storage</summary>') > diagHtml.indexOf('<summary>Date and time</summary>') ||
      !codeIncludes(ui, '$("shotStorage").addEventListener("toggle", loadShotStorage)') ||
      !codeIncludes(ui, 'R.api("/api/v1/diagnostic/shot-storage", { timeoutMs: 15e3 })') ||
      !diagHtml.includes('<details class="fold"><summary>Last 10 resets</summary>') ||
      !diagHtml.includes('<details id="loopTimingWrap" class="fold"><summary>Loop timing</summary>') ||
      diagHtml.includes('<summary>Diagnostics</summary>') ||
      !diagHtml.includes('id="hFirmware"') ||
      !diagHtml.includes('id="hBoot"') ||
      !diagHtml.includes('<strong>Firmware</strong>') ||
      !diagHtml.includes('<strong>Boot</strong>') ||
      !diagHtml.includes('id="ntpStatus"') ||
      !diagHtml.includes('id="ntpServer"') ||
      !diagHtml.includes('id="uo"') ||
      !diagHtml.includes('id="ut"') ||
      !diagHtml.includes('id="ud"') ||
      !diagHtml.includes('id="lt"') ||
      !diagHtml.includes('id="ld"') ||
      diagHtml.indexOf('id="diagnosticsPanel"') > diagHtml.indexOf('id="logPanel"') ||
      diagHtml.indexOf('<summary>States</summary>') > diagHtml.indexOf('<summary>Machine I/O</summary>') ||
      diagHtml.indexOf('<summary>Machine I/O</summary>') > diagHtml.indexOf('<summary>Scale</summary>') ||
      diagHtml.indexOf('<summary>Scale</summary>') > diagHtml.indexOf('<summary>Guards</summary>') ||
      diagHtml.indexOf('<summary>Guards</summary>') > diagHtml.indexOf('<summary>WiFi</summary>') ||
      diagHtml.indexOf('<summary>WiFi</summary>') > diagHtml.indexOf('<summary>AP</summary>') ||
      diagHtml.indexOf('<summary>AP</summary>') > diagHtml.indexOf('<summary>Serial</summary>') ||
      diagHtml.indexOf('<summary>Serial</summary>') > diagHtml.indexOf('<summary>CPU</summary>') ||
      diagHtml.indexOf('<summary>CPU</summary>') > diagHtml.indexOf('<summary>CPU profiling</summary>') ||
      diagHtml.indexOf('<summary>CPU profiling</summary>') > diagHtml.indexOf('<summary>Flash and PSRAM</summary>') ||
      diagHtml.indexOf('<summary>Flash and PSRAM</summary>') > diagHtml.indexOf('<summary>RAM</summary>') ||
      diagHtml.indexOf('<summary>RAM</summary>') > diagHtml.indexOf('<summary>HEAP</summary>') ||
      diagHtml.indexOf('<summary>HEAP</summary>') > diagHtml.indexOf('<summary>Date and time</summary>') ||
      diagHtml.indexOf('<summary>Date and time</summary>') > diagHtml.indexOf('<summary>Companion</summary>') ||
      diagHtml.indexOf('<summary>Companion</summary>') > diagHtml.indexOf('<summary>Push</summary>') ||
      diagHtml.indexOf('<summary>Push</summary>') > diagHtml.indexOf('<summary>Misc</summary>') ||
      diagHtml.includes('<summary>Frontend</summary>') ||
      diagHtml.indexOf('id="hWifiState"') > diagHtml.indexOf('id="hWifiPs"') ||
      diagHtml.indexOf('id="hWifiPs"') > diagHtml.indexOf('id="hWifiCoex"') ||
      diagHtml.indexOf('id="hWifiCoex"') > diagHtml.indexOf('id="hSsid"') ||
      diagHtml.indexOf('id="hCpu5s"') > diagHtml.indexOf('id="hCpuMhz"') ||
      diagHtml.indexOf('id="hCpuMhz"') > diagHtml.indexOf('id="hTemp"') ||
      diagHtml.indexOf('id="hRamF"') > diagHtml.indexOf('id="hHeapMin"') ||
      diagHtml.indexOf('id="hHeapMin"') > diagHtml.indexOf('id="hHeapLargest"') ||
      diagHtml.indexOf('id="hHeapLargest"') > diagHtml.indexOf('id="hPsramT"') ||
      diagHtml.indexOf('id="hPsramT"') > diagHtml.indexOf('id="hPsramF"') ||
      diagHtml.indexOf('id="hPsramF"') > diagHtml.indexOf('id="hPsramL"') ||
      diagHtml.indexOf('id="hFirmware"') > diagHtml.indexOf('id="hBoot"') ||
      diagHtml.indexOf('id="ntpStatus"') > diagHtml.indexOf('id="ntpServer"') ||
      diagHtml.indexOf('id="ntpServer"') > diagHtml.indexOf('id="uo"') ||
      diagHtml.indexOf('id="uo"') > diagHtml.indexOf('id="ut"') ||
      diagHtml.indexOf('id="ut"') > diagHtml.indexOf('id="ud"') ||
      diagHtml.indexOf('id="ud"') > diagHtml.indexOf('id="lt"') ||
      diagHtml.indexOf('id="lt"') > diagHtml.indexOf('id="ld"') ||
      adminHtml.includes('id="diagnosticsPanel"') ||
      adminHtml.includes('id="currentTime"') ||
      adminHtml.includes('<summary>Diagnostics</summary>') ||
      statusHtml.includes('id="currentTime"') ||
      statusHtml.includes('id="ntpStatus"') ||
      !css.includes('.metric,.shotCard>*{') ||
      css.includes('#diagnosticsPanel .metric,#statusPanel .metric,#scalePanel .metric,.shotCard>*{') ||
      css.includes('diagGroup')) {
    throw new Error(
        'Diagnostics must be a non-collapsible fieldset at the top of Diagnostic, above Log, with States/Machine I/O/Scale/Guards/WiFi/AP/Serial/CPU/CPU Profiling/RAM/HEAP/Date and time/Companion/MISC sections and one value per label');
  }
}
{
  const assert = require('assert').strict;
  const first = ui.indexOf('function pad2(');
  const last = ui.indexOf('// The controller\'s UTC now', first);
  if (first < 0 || last < first) throw new Error('Missing wall-time formatter');
  const {formatWallTime, formatWallTimeLocal} = new Function('__WEBUI_TEXT__',
      ui.slice(first, last) +
      blockAt(viewJs.diagnostic, 'function formatWallTime(').replace(/\bR\./g, '') +
      ';return {formatWallTime,formatWallTimeLocal};')(
      key => key);
  assert.equal(formatWallTimeLocal(1704069000), '2024-01-01 00:30:00');
  assert.equal(formatWallTime(1704069000, -180), '2023-12-31 21:30:00');
  if (!codeIncludes(ui, "t('ut')(utc&&utc.slice(11))") ||
      !codeIncludes(ui, "t('ud')(utc&&utc.slice(0,10))") ||
      !codeIncludes(ui, "t('lt')(local&&local.slice(11))") ||
      !codeIncludes(ui, "t('ld')(local&&local.slice(0,10))") ||
      !codeIncludes(ui, 'function renderDiagClock(') ||
      !codeIncludes(ui, 'statusUtcAnchorSec+Math.floor((performance.now()-statusUtcAnchorAt)/1000)')) {
    throw new Error('Diagnostic UTC and local date/time fields must use the configured offset');
  }
}
{
  const assert = require('assert').strict;
  const source = viewJs.diagnostic;
  const nodes = Object.fromEntries(['hProfileState', 'hProfileElapsed', 'hProfileRecords',
    'hProfileCapacity', 'hProfileWindow', 'scaleProfileStartButton', 'scaleProfileStopButton',
    'scaleProfileDeleteButton', 'scaleProfileDownloadButton', 'scaleProfileAuto'].map(id => [id, {dataset: {}}]));
  const runtime = {...formatting, webUiOwner: true, formatUptime: ms => `${ms / 1000}s`};
  const render = new Function('$', 'R', '__WEBUI_TEXT__', 'const {formatUptime} = R;' +
    source.slice(source.indexOf('function applyScaleProfile('),
      source.indexOf('function updateCrashRow(')) + ';return applyScaleProfile;')(
      id => nodes[id], runtime, key => key);
  const profile = {state: 'recording', partitionAvailable: true, persistence: 'none',
    recordCount: 8192, recordCapacity: 16384, overwritten: 0, windowMs: 181000,
    elapsedMs: 181000, canStop: true, canDownload: true, autoStart: false,
    weightCount: 8000, eventCount: 192, lostCount: 0};
  render(profile);
  assert.equal(nodes.hProfileElapsed.textContent, '181s');
  assert.equal(nodes.hProfileCapacity.textContent, '50%');
  assert.equal(nodes.hProfileWindow.textContent, '181s');
  assert.equal(nodes.scaleProfileStopButton.disabled, false);
  // A recording downloads without stopping.
  assert.equal(nodes.scaleProfileDownloadButton.disabled, false);
  // A full ring keeps recording and says how many older records it dropped.
  render({...profile, recordCount: 16384, overwritten: 4200, windowMs: 1500000, elapsedMs: 3600000});
  assert.equal(nodes.hProfileCapacity.textContent, '100% · 4200 older records overwritten');
  assert.equal(nodes.hProfileWindow.textContent, '1500s');
  assert.equal(nodes.hProfileElapsed.textContent, '3600s');
  render({...profile, windowMs: 0});
  assert.equal(nodes.hProfileWindow.textContent, '—');
  render({...profile, state: 'saved', recordCount: 8192});
  assert.match(nodes.hProfileCapacity.textContent, /^50%/);
  render({...profile, state: 'stopped', persistence: 'failed', lastError: 'save_failed', canDownload: true});
  assert.match(nodes.hProfileState.textContent, /Couldn't save the recording/);
  assert.equal(nodes.scaleProfileDownloadButton.disabled, false);
  render({...profile, partitionAvailable: false, lastError: 'no_partition'});
  assert.equal(nodes.hProfileState.textContent, "There's no space to record");
  assert.equal(nodes.scaleProfileStopButton.disabled, true);
  assert.equal(nodes.scaleProfileAuto.disabled, true);
  render({...profile, lastError: 'none'});
  assert(!nodes.hProfileState.textContent.includes("Couldn't"));
  runtime.webUiOwner = false;
  render(profile);
  assert.equal(nodes.scaleProfileStopButton.disabled, true);
  assert.equal(nodes.scaleProfileAuto.disabled, true);
  render({...profile, state: 'saved', canDownload: true});
  assert.equal(nodes.scaleProfileDownloadButton.disabled, true);
  render(null);
  assert.equal(nodes.hProfileCapacity.textContent, '—');
  assert.equal(nodes.hProfileWindow.textContent, '—');
  for (const name of ['lastError', 'overwritten', 'windowMs', 'autoStart'])
    assert.ok(network.includes(`\\"${name}\\"`), `Missing profiler status field ${name}`);
  for (const name of ['reservedRecords', 'estimatedRemainingMs'])
    assert.ok(!network.includes(`\\"${name}\\"`), `Retired profiler status field ${name}`);
  assert.ok(!source.includes('p.durationLimitMs'), 'Profiler UI must not display a fixed deadline');
}
{
  const source = viewJs.diagnostic;
  const first = source.indexOf('function applyLoopTiming(');
  const last = source.indexOf('function updateCrashRow(', first);
  if (first < 0 || last < first) throw new Error('Missing loop timing renderer');
  const table = {rows: [], replaceChildren() { this.rows = []; }, insertRow() {
    const cells = [];
    this.rows.push(cells);
    return {insertCell() { const cell = {textContent: ''}; cells.push(cell); return cell; }};
  }};
  const maximum = {textContent: '12 ms'};
  const recent = {textContent: '5 ms'};
  const render = new Function('$', '__WEBUI_TEXT__', 'R', blockAt(viewJs.diagnostic, 'function unchanged(') + blockAt(viewJs.diagnostic, 'function fillRows(') + source.slice(first, last) +
    ';return applyLoopTiming;')(id => ({loopTimingBody: table, hLoopMax: maximum, hLoopGap: recent})[id],
    key => key, formatting);
  const status = {health: {loopIntervalGapMs: 5, loopMaxGapMs: 12}, tasks: {
    recentGapMs: 5, peakGapMs: 12, recentGapUs: 5000, peakGapUs: 12000,
    recentDelayUs: 3600, peakDelayUs: 7500,
    recentDispatchUs: 800, peakDispatchUs: 1400,
    rows: [{name: 'loopTask/safety/health',
      recentGapExecutionUs: 180, peakGapExecutionUs: 2630,
      maxExecutionUs: 9999, lastExecutionUs: 9999}]}};
  render(status);
  if (maximum.textContent !== '12 ms' || recent.textContent !== '5 ms' ||
      table.rows[0][1].textContent !== '0.18 ms' ||
      table.rows[0][2].textContent !== '2.63 ms' ||
      table.rows[1][0].textContent !== 'delay call' ||
      table.rows[1][1].textContent !== '3.60 ms' ||
      table.rows[1][2].textContent !== '7.50 ms' ||
      table.rows[2][1].textContent !== '0.80 ms' ||
      table.rows[2][2].textContent !== '1.40 ms' ||
      table.rows[3][1].textContent !== '0.42 ms' ||
      table.rows[3][2].textContent !== '0.47 ms') {
    throw new Error('Loop table must break down the two displayed gap events');
  }
  status.health.loopIntervalGapMs = 8;
  render(status);
  if (recent.textContent !== '5 ms' ||
      table.rows.map(row => row[1].textContent).join(',') !== '0.18 ms,3.60 ms,0.80 ms,0.42 ms') {
    throw new Error('A newer health gap must not hide or relabel the published recent breakdown');
  }
  status.tasks.recentGapMs = 8;
  status.tasks.recentGapUs = 8000;
  render(status);
  if (recent.textContent !== '8 ms' || table.rows[3][1].textContent !== '3.42 ms') {
    throw new Error('The recent total and breakdown must advance together');
  }
  status.health.loopMaxGapMs = 0;
  render(status);
  if (table.rows.some(row => row[2].textContent !== '—')) {
    throw new Error('Loop max reset must still hide the old peak breakdown');
  }
  delete status.tasks.recentGapMs;
  render(status);
  if (recent.textContent !== '—' || table.rows.some(row => row[1].textContent !== '—')) {
    throw new Error('A missing recent sample must remain unavailable');
  }
  delete status.tasks;
  render(status);
  if (recent.textContent !== '—' || table.rows.some(row => row[1].textContent !== '—')) {
    throw new Error('Missing task diagnostics must not throw or invent timing values');
  }
}
{
  const source = viewJs.diagnostic;
  const first = source.indexOf('function updateCrashRow(');
  const last = source.indexOf('async function downloadCrashes(', first);
  if (first < 0 || last < first) throw new Error('Missing coredump row renderer');
  const value = {children: [], replaceChildren() { this.children = []; },
    append(...nodes) { this.children.push(...nodes); }};
  const misc = {append() {}};
  let downloads = 0, empties = 0, tests = 0;
  const build = (busy) => new Function('$', '__WEBUI_TEXT__', 'R', 'crashBusy',
      'downloadCrashes', 'emptyCrashes', 'openCrashTest', 'document',
      blockAt(viewJs.diagnostic, 'function unchanged(') + blockAt(viewJs.diagnostic, 'function fillRows(') + source.slice(first, last) + ';return updateCrashRow;')(
    id => id === 'crashArchiveValue' ? value
        : id === 'crashArchiveRow' ? {} : {closest: () => misc},
    key => key,
    {webUiOwner: true, adminUnlockedFor: (s) => !!s.adminUnlocked}, busy,
    () => { downloads++; }, () => { empties++; }, () => { tests++; },
    {createElement: tag => ({tag, className: '', _text: '',
        get textContent() { return this._text; },
        set textContent(v) { this._text = String(v); }}),
      createTextNode: text => ({text})});
  const render = (status, busy) => {
    value.replaceChildren(); delete value._key; build(!!busy)(status); return value.children;
  };
  const links = children => children.filter(n => n.tag === 'a').map(n => n.textContent);
  const dimmed = children => children.filter(n => n.tag === 'a').map(n => !!n.inert);
  const admin = {crashCount: 2, crashState: 0, adminUnlocked: true};
  let children = render(admin);
  // A repeated paint of the same state keeps the links (and their focus) in place.
  build(false)(admin);
  if (value.children !== children) throw new Error('An unchanged coredump row must not be rebuilt');
  if (children[0].textContent !== '2' || children[0].className !== 'stateFault' ||
      children.filter(n => n === ' - ').length !== 2 ||
      links(children).join('|') !== 'download|empty' || dimmed(children).some(Boolean)) {
    throw new Error('An admin session with crashes must show the red count plus both actions');
  }
  children = render({...admin, adminUnlocked: undefined});
  if (children[0].textContent !== '2' || children[0].className !== 'stateFault' ||
      links(children).join('|') !== 'download|empty' || !dimmed(children).every(Boolean)) {
    throw new Error('Without an admin session the coredump actions must show dimmed');
  }
  children = render({crashCount: 2, crashState: 0, development: true});
  if (links(children).join('|') !== 'download|empty') {
    throw new Error('Development builds must keep the coredump actions available');
  }
  children = render({...admin, crashCount: 0});
  if (children[0].textContent !== '0' || children[0].className ||
      links(children).join('|') !== 'test') {
    throw new Error('An empty archive must show a plain zero and only the crash test');
  }
  children = render({...admin, crashCount: 1});
  if (links(children).join('|') !== 'download|empty|test') {
    throw new Error('An archive with room must offer the crash test after its actions');
  }
  children = render({...admin, crashCount: 0, crashState: 2});
  if (links(children).length) {
    throw new Error('A crash test must not be offered while the capture needs attention');
  }
  children = render({...admin, crashState: 1});
  if (children[0].textContent !== 'unavailable' || children[0].className || links(children).length) {
    throw new Error('Unsupported coredump storage must show neither count tone nor actions');
  }
  children = render(admin, true);
  if (links(children).join('|') !== 'download|empty' || !dimmed(children).every(Boolean)) {
    throw new Error('Coredump actions must dim while a download or empty run is busy');
  }
  children = render({...admin, crashState: 2});
  if (children.at(-1).text !== ' (capture needs attention)' ||
      links(children).join('|') !== 'download|empty') {
    throw new Error('A capture error must be reported next to the still-usable actions');
  }
  const [download] = render(admin).filter(n => n.tag === 'a');
  if (download.onclick() !== false || downloads !== 1 || empties !== 0 || tests !== 0) {
    throw new Error('The Download link must trigger only its own action');
  }
  const test = render({...admin, crashCount: 0}).find(n => n.tag === 'a');
  if (test.onclick() !== false || tests !== 1 || downloads !== 1) {
    throw new Error('The Test link must open only the crash test dialog');
  }
}
// Files that can hold private data are saved only after the reader agrees.
{
  const assert = require('assert').strict, source = viewJs.diagnostic;
  const run = async (name, notice, agree) => {
    const asked = [], calls = [];
    const R = {askConfirm: async (text) => (asked.push(text), agree), message() {},
      api: async () => (calls.push('api'), {exportSchemaVersion: 1}),
      apiBinary: () => (calls.push('api'), new Blob([])), refreshStatus: async () => {},
      noteReachOk() {}, noteReachFail() {}, formatCommandError: String};
    await new Function('R', '__WEBUI_TEXT__', '$', 'saveFile', 'downloadText',
        'let auditBusy=false,crashBusy=false;const auditItems=[1];' +
        ['function askPrivate(', `async function ${name}(`]
            .map((marker) => blockAt(source, marker)).join('') + `;return ${name}();`)(
        R, (key) => key, () => ({}), () => calls.push('save'), async () => calls.push('save'));
    return [asked.length, notice.test(asked[0]), calls.includes('api'), calls.includes('save')];
  };
  (async () => {
    for (const name of ['exportAudit', 'exportDebugData', 'downloadCrashes']) {
      const notice = name === 'downloadCrashes' ? /include your passwords/ : /hide anything private/;
      assert.deepEqual(await run(name, notice, false), [1, true, false, false], name + ' cancelled');
      assert.deepEqual(await run(name, notice, true), [1, true, true, true], name + ' agreed');
    }
  })().catch((e) => { console.error(e); process.exitCode = 1; });
  assert(partialHtml.diagnostic.split('id="logExportDialog"')[1].split('</dialog>')[0]
      .includes('hide anything private'), 'the log export carries the notice');
}
if (!codeIncludes(ui, 'id="shotTable"') ||
    !codeIncludes(ui, 'id="exportShotsButton"') ||
    // D1: Clear lives in Admin, not on Stats.
    codeIncludes(ui, 'id="clearShotsButton"') ||
    !html.includes('id="clearShotHistoryButton" class="inlineAction mutable"') ||
    // The generic invert rule follows the glass-bar button rule, so it wins there too.
    !(css.indexOf('.btnGlyph.btnInvert{background:var(--pri)') > css.indexOf('.glassBar>.btnGlyph{')) ||
    !codeIncludes(ui, '"/api/v1/stats/clear","CLEAR_SHOT_LOG"') ||
    !codeIncludes(runtimeJs, 'function setEmptyState(') ||
    !codeIncludes(ui, 'refreshShots()') ||
    !codeIncludes(js, "'shotDur'") ||
    !codeIncludes(js, "'shotActual'") ||
    !css.includes('#shotTable .shotDur,#shotTable .shotActual') ||
    !css.includes('grid-template-areas:"dur dur dur actual actual actual" "time time time time time time" "goal goal avgflow avgflow maxflow maxflow" "temp temp dose dose ratio ratio" "err err atcut atcut drip drip" "dripdelay dripdelay drop drop tare tare" "ended ended shot shot preset preset" "scale scale rate rate rate rate" "spark spark spark spark spark spark"') ||
    !css.includes('#shotTable tr.noSpark{grid-template-areas:"dur dur dur actual actual actual" "time time time time time time" "goal goal avgflow avgflow maxflow maxflow" "temp temp dose dose ratio ratio" "err err atcut atcut drip drip" "dripdelay dripdelay drop drop tare tare" "ended ended shot shot preset preset" "scale scale rate rate rate rate"}') ||
    !css.includes('#shotTable tr.noTemp{grid-template-areas:"dur dur dur actual actual actual" "time time time time time time" "goal goal avgflow avgflow maxflow maxflow" "dose dose ratio ratio err err" "atcut atcut drip drip dripdelay dripdelay" "drop drop tare tare ended ended" "shot shot preset preset scale scale" "rate rate rate rate rate rate" "spark spark spark spark spark spark"}') ||
    !css.includes('#shotTable tr.noTemp.noSpark{grid-template-areas:"dur dur dur actual actual actual" "time time time time time time" "goal goal avgflow avgflow maxflow maxflow" "dose dose ratio ratio err err" "atcut atcut drip drip dripdelay dripdelay" "drop drop tare tare ended ended" "shot shot preset preset scale scale" "rate rate rate rate rate rate"}') ||
    !codeIncludes(viewJs.stats, 'if (tempC === null) row.classList.add("noTemp")') ||
    !codeIncludes(viewJs.stats, 'if (v !== null) td(row, labels[i], v, cls[i])') ||
    css.includes('grid-area:guard') ||
    css.includes('grid-area:ext') ||
    css.includes('grid-area:stop') ||
    css.includes('grid-area:cut') ||
    !css.includes('#shotTable .shotDel') ||
    // Delete buttons share the table button rule that clears their background.
    !css.includes(':is(#shotTable,#historyTable) .btnGlyph{border:0;min-height:var(--tap);min-width:var(--tap);padding:0;flex:0 0 auto;background:none') ||
    !codeIncludes(js, "className='shotDel'") ||
    codeIncludes(statsRuntimeJs, '<span class="t">Delete</span>') ||
    !codeIncludes(ui, 'formatShotTime(r)') ||
    !codeIncludes(statsRuntimeJs, 'function formatShotEnded(') ||
    !codeIncludes(statsRuntimeJs, 'function shotDisplayActualG(') ||
    !codeIncludes(statsRuntimeJs, 'shotDisplayActualG(r.actualG,r.wCg)') ||
    !codeIncludes(statsRuntimeJs, 'shotFrame.card') ||
    !codeIncludes(statsRuntimeJs, 'const list=R.uiState.shotHistory.shots,') ||
    // Pages hold good shots only unless the filter's `bad` lists the others.
    network.includes('hideLowYield') ||
    !network.includes('parsed.includeBad = cJSON_IsTrue(bad);') ||
    !codeIncludes(statsRuntimeJs, 'shotDisplayFlowGS(r)') ||
    !codeIncludes(statsRuntimeJs, 'shotMaxFlowGS(r,m)') ||
    !codeIncludes(statsRuntimeJs, 'shotPresetName(r)') ||
    !js.includes('preset_id " +') || // Full header: 12-wire-freeze.
    !network.includes('const bool live = control.activeCycle || control.homePending') ||
    codeIncludes(statsRuntimeJs, 'const live=!!((s.cycle&&s.cycle.active)||s.liveShot)') ||
    codeIncludes(statsRuntimeJs, 'const live=!!((s.cycle&&s.cycle.active)||s.relayClosed)') ||
    !codeIncludes(statsRuntimeJs, 'drop=d.firstDropMs') ||
    !codeIncludes(statsRuntimeJs, 'formatShotEnded(r.stopDetail, r.verdict)') ||
    !codeIncludes(js, "labels=['Date','Dur','Goal','Yield','Err%','Drip','Avg flow','Max flow','Target temp','Dose','Ratio','1st drop','Late cup','Ended','Shot','Preset','Scale'") ||
    codeIncludes(js, "labels=['Time','Dur','Goal','Actual','Err%','Flow','1st drop','Ended','Shot']") ||
    codeIncludes(js, "labels=['Time','Dur','Goal','Actual','Err%','Flow','1st drop','Guard','Ext','Stop','Shot','Cut']") ||
    partialHtml.stats.includes('<th>Guard</th>') ||
    partialHtml.stats.includes('<th>Ext</th>') ||
    partialHtml.stats.includes('<th>Stop</th>') ||
    partialHtml.stats.includes('>Cut</th>') ||
    !partialHtml.stats.includes('<th>Ended</th>') ||
    !partialHtml.stats.includes('<th>Yield</th>') ||
    !partialHtml.stats.includes('<th>Err%</th><th>Drip</th>') ||
    !codeIncludes(statsRuntimeJs, 'r.actualWeightSource==="post_drip"') ||
    !partialHtml.stats.includes('<th>Avg flow</th>') ||
    !partialHtml.stats.includes('<th>Max flow</th>') ||
    !partialHtml.stats.includes('<th>Preset</th>') ||
    !partialHtml.stats.includes('<strong>Avg yield</strong>') ||
    !partialHtml.stats.includes('id="shotTableState" class="emptyState" role="status" hidden') ||
    partialHtml.stats.includes('<th>Actual</th>') ||
    !codeIncludes(ui, 'no time') ||
    !codeIncludes(ui, 'id="timezoneId"') ||
    !codeIncludes(js, '/api/v1/time/zones') ||
    codeIncludes(js, 'Request accepted.') ||
    codeIncludes(js, "message('Request queued.','ok')") ||
    codeIncludes(js, 'Request queued successfully.') ||
    !network.includes('hasWallTime') ||
    !network.includes('endedAtLocalSec') ||
    !network.includes('HISTORY_FLAG_NO_WEIGHT) != 0 ? ",\\"noWeight\\":true"') ||
    !codeIncludes(viewJs.history, 'r.type==="shot"&&r.noWeight?"histIcon histNoWeight"') ||
    !network.includes('\\"presetName\\":\\"%s\\"') ||
    !network.includes('SHOT_LOG_CLEAR_NOT_CONFIRMED')) {
  throw new Error('Shot history UI/API must expose table, CSV export, clear confirmation, and timezone setting');
}
if (codeIncludes(ui, 'id="shotRating"') ||
    partialHtml.home.includes('<strong>Rate</strong>') ||
    !partialHtml.stats.includes('<th>Rate</th>') ||
    !codeIncludes(statsRuntimeJs, 'function fillStarRate(') ||
    !codeIncludes(statsRuntimeJs, '0 0 24 24') ||
    codeIncludes(statsRuntimeJs, 'star.jpg') ||
    codeIncludes(statsRuntimeJs, 'star.png') ||
    !codeIncludes(statsRuntimeJs, "className='shotRateCell'") ||
    !codeIncludes(js, "dataset.label='Rate'") ||
    !codeIncludes(statsRuntimeJs, 'function postShotRating(') ||
    !codeIncludes(statsRuntimeJs, '{id,rating:n}') ||
    !js.includes('rating ended_at_ms') ||
    !css.includes('.starRate{display:inline-flex;align-items:center;margin-block:0;margin-inline:0 -.15rem}') ||
    !css.includes('.starRate button+button{margin-inline-start:-.18rem}') ||
    !css.includes('.starRate button.on{color:var(--ac)}') ||
    css.includes('.shotCard .shotRate') ||
    !css.includes('#shotTable td.shotRateCell{grid-area:rate}') ||
    !network.includes('shotsRateHandler') ||
    !network.includes('LAST_SHOT_NOT_FOUND') ||
    !network.includes('\\"rating\\":%u') ||
    !lastShotIo.includes('LAST_SHOT_SCHEMA_VERSION = 1') ||
    !lastShotIo.includes('void advance(const PersistedLastShot &last) {') ||
    !lastShotIo.includes('shotLogEligible(last.endReason, last.durationMs)') ||
    !firmwareCore.includes('lastShotNvsDirty = false') ||
    !shotLogIo.includes('updateRating') ||
    !shotLogIo.includes('copyRatingById') ||
    !firmwareCore.includes('rateLastShot') ||
    !firmwareCore.includes('rateShotRecord') ||
    firmwareCore.includes('lastShotStore.updateRating')) {
  throw new Error('Shot rating must be SVG stars on last shot and history, persisted on the device');
}
// A failure entry that is already a full sentence is shown as is, never
// wrapped again in a second failure sentence.
{
  const messages = new Function(`${blockAt(runtimeJs, 'function commandMessages(')};return commandMessages;`)();
  require('assert').deepEqual(messages('/api/v1/factory-reset'), ['Factory reset started.',
    "Couldn't restore the factory settings."]);
  require('assert').equal(messages('/api/v1/time/sync')[1], "Couldn't set the clock.");
  // Each Diagnostic log level names itself instead of "Shared settings saved.".
  require('assert').deepEqual(messages('/api/v1/config', {serialLogLevel: 'info', baseRevision: 3}),
      ['Serial log level saved.', "Couldn't save the USB log level."]);
}
if (!codeIncludes(js, 'function commandOkMessage(') ||
    !codeIncludes(js, 'function commandFailMessage(') ||
    !codeIncludes(js, 'function formatCommandError(') ||
    !codeIncludes(js, 'command(path,value={},soft,okMsg,failMsg,busyId)') ||
    codeIncludes(js, "message(e&&e.message?e.message:'Request failed.','error')") ||
    !codeIncludes(js, 'Shared settings saved.') ||
    !codeIncludes(js, "Couldn't save the shared settings.") ||
    !codeIncludes(js, 'Preset saved.') ||
    !codeIncludes(js, "'save the preset'") ||
    !codeIncludes(js, 'Wi-Fi settings saved. Restarting.') ||
    !codeIncludes(js, 'Wi-Fi sleep saved.') ||
    !codeIncludes(js, "Couldn't save the Wi-Fi settings.") ||
    !codeIncludes(js, 'Wi-Fi scan started.') ||
    !codeIncludes(js, "Couldn't look for networks.") ||
    !codeIncludes(js, 'Administration unlocked.') ||
    !codeIncludes(js, "Couldn't unlock Admin.") ||
    !codeIncludes(js, "R.noteReachOk();R.message('Administration unlocked.','ok')") ||
    !codeIncludes(js, 'Administration locked.') ||
    !codeIncludes(js, "Couldn't lock Admin.") ||
    !codeIncludes(js, "noteReachOk();message('Administration locked.','ok')") ||
    !codeIncludes(js, 'Shot history cleared.') ||
    !codeIncludes(js, "Couldn't clear your shots.") ||
    codeIncludes(js, 'Shot history cleared successfully.') ||
    codeIncludes(js, 'Unlock failed.') ||
    codeIncludes(js, 'Lock failed.')) {
  throw new Error('Web UI must show action-specific success and failure toasts instead of generic queued/failed copy');
}
{
  const commandFn = runtimeJs.slice(runtimeJs.indexOf('async function command('),
      runtimeJs.indexOf('async function setBleScanIntensity('));
  if (!codeIncludes(commandFn, "presetOp=path.endsWith('/presets'),quickOp=path.endsWith('/quick-settings'),waitForRevision=presetOp||quickOp||path.endsWith('/config')") ||
      !codeIncludes(commandFn, "result.state==='PERSISTED'||(!presetOp&&result.state==='APPLIED')") ||
      !codeIncludes(commandFn, 'configRevision!==previousRevision') ||
      !codeIncludes(commandFn, 'result?.requestId!==accepted.requestId') ||
      compactSource(commandFn).indexOf(compactSource("message(okMsg||")) <
          compactSource(commandFn).indexOf(
              compactSource("throw new Error('Device did not apply the change.')"))) {
    throw new Error('Config and preset saves must confirm their request and revision before showing success');
  }
}
if (!codeIncludes(viewJs.stats, 'SHOTS_PAGE_SIZE=10') ||
    !codeIncludes(viewJs.stats, 'SHOTS_EXPORT_LIMIT=1000') ||
    codeIncludes(statsRuntimeJs, "'/api/v1/stats?offset='") ||
    codeIncludes(statsRuntimeJs, "api('/api/v1/stats')") ||
    !codeIncludes(viewJs.stats, 'function startStatsStream(') ||
    !codeIncludes(viewJs.stats, 'function ensureStatsStream(') ||
    !codeIncludes(runtimeJs, 'function ensureBackgroundStreams(') ||
    // Navigation must settle a pending cold record entry so the serialized
    // poll gate never waits on an abandoned view's page.
    !codeIncludes(runtimeJs, 'if(activeView!==name)eachStream(leave)') ||
    !codeIncludes(viewJs.stats, 'leave(){R.closeMenuSheet();statsResolve?.(false);statsResolve=null;}') ||
    !codeIncludes(viewJs.stats, 'function statsStreamFrame(') ||
    !codeIncludes(viewJs.stats, 'function applyStatsStream(') ||
    !codeIncludes(viewJs.stats, 'subscribe:()=>(statsStreamWanted?statsSubscribeOp():null)') ||
    !codeIncludes(viewJs.stats, 'R.registerStream("stats",statsStream)') ||
    !codeIncludes(js, 'async function runExport(work){if(exportJob||statsExportInFlight)return;') ||
    !codeIncludes(js, 'async function exportShotsCsv(){return runExport(') ||
    codeIncludes(js, 'return statsExportInFlight') ||
    !codeIncludes(statsRuntimeJs, 'statsRequest=++statsNextRequest') ||
    !codeIncludes(js, "sendUiOperation({op:'stats',on:true,fetch:true,request:statsFetchMark.request,offset:statsFetchMark.offset,limit:SHOTS_PAGE_SIZE,sort:shotSort,dir:shotSortDir,}") ||
    !codeIncludes(js, "statsFrameWindow(0,SHOTS_EXPORT_LIMIT,'date','desc',180e3,filter)") ||
    !codeIncludes(statsRuntimeJs, 'function shotStatsViewActive(){') ||
    !codeIncludes(statsRuntimeJs, 'function renderShots(') ||
    !codeIncludes(viewJs.records, 'function armListSentinel(') ||
    !codeIncludes(viewJs.stats, 'R.armListSentinel("shotLogSentinel", R.loadMoreShots)') ||
    !partialHtml.stats.includes('id="shotLogSentinel"') ||
    !css.includes('#shotLogSentinel{min-height:1px') ||
    network.includes('parseShotsPageQuery') ||
    !network.includes('sendStatsStream') ||
    !network.includes('formatShotStatsRow') ||
    !network.includes('shotLogPageSlice') ||
    !network.includes('shotLogSortOrder(stored.records') ||
    !networkHeader.includes('SHOT_LOG_PAGE_DEFAULT') ||
    !networkHeader.includes('shotLogEpoch') ||
    !networkHeader.includes('sendStatsStream') ||
    !network.includes('\\"hasMore\\":%s') ||
    !network.includes('\\"total\\":%u') ||
    !codeIncludes(viewJs.stats, 'export const start=startStatsStream') ||
    !codeIncludes(appJsSource, 'R.ensureBackgroundStreams()') ||
    codeIncludes(appJsSource, 'setTimeout(R.ensureBackgroundStreams') ||
    // Backpressure pacing: the client guard covers a solo maximal row frame
    // (server rows are bounded by the external kJsonItem workspace), and a
    // tab returning from the background resyncs the owned socket instead of
    // tearing it down.
    !codeIncludes(statsRuntimeJs, 'event.data.length>28672') ||
    !codeIncludes(statsRuntimeJs, 'function requestShotResync(') ||
    !codeIncludes(statsRuntimeJs, 'function shotActivity(') ||
    codeIncludes(statsRuntimeJs, 'stopUiStream();startUiStream()')) {
  throw new Error('Shot history must page 10 shots over the owned WebSocket with infinite scroll and a streamed export');
}
const shotLogTypes = fs.readFileSync(
    path.join(sketchDir, 'OpenBrewByWeightShotLogTypes.h'), 'utf8');
if (!partialHtml.stats.includes('id="shotSort"') ||
    !partialHtml.stats.includes('class="shotSort"') ||
    !partialHtml.stats.includes('aria-label="Sort shots"') ||
    !css.includes('.shotSort{') ||
    !css.includes('.shotSort button[aria-pressed=true]') ||
    !codeIncludes(js, 'function setShotSort(') ||
    !codeIncludes(js, 'function syncShotSortButtons(') ||
    !codeIncludes(js, 'syncShotSortButtons();statsSendSubscribe()') ||
    !codeIncludes(js, "'date','desc'") ||
    !codeIncludes(statsRuntimeJs, "shotSort==='rating'") ||
    !codeIncludes(js, 'Highest rating') ||
    !codeIncludes(js, 'Oldest first') ||
    !codeIncludes(js, 'Lowest rating') ||
    !codeIncludes(viewJs.stats, 'sortDateButton') ||
    !codeIncludes(viewJs.stats, 'sortRatingButton') ||
    codeIncludes(viewJs.stats, 'sortDirButton') ||
    // The word Sort labels both sort controls so they read without icons, and
    // the direction arrow lives inside the active criterion button.
    !partialHtml.stats.includes('<span class="sortLbl">Sort</span><button id="sortDateButton" type="button" aria-pressed="true">') ||
    !css.includes('.shotSort .sortLbl{') ||
    !codeIncludes(js, 'b.textContent = on ? name + " " + arrow : name;') ||
    !partialHtml.history.includes('<span class="sortLbl">Sort</span>') ||
    !/<button id="historyDirButton"[^>]*>Date /.test(partialHtml.history) ||
    !codeIncludes(js, 'Newest first') ||
    !codeIncludes(viewJs.stats, "R.setShotSort('date')") ||
    !codeIncludes(viewJs.stats, "R.setShotSort('rating')") ||
    codeIncludes(viewJs.stats, 'R.toggleShotSortDir') ||
    !codeIncludes(viewJs.stats, 'R.syncShotSortButtons()') ||
    !shotLogTypes.includes('shotLogSortOrder') ||
    !shotLogTypes.includes('ShotLogSort::Rating') ||
    !network.includes('shotLogSortFromName') ||
    !network.includes('strcmp(sort->valuestring, "date")') ||
    !network.includes('strcmp(dir->valuestring, "asc")') ||
    !css.includes('button{appearance:none;border-radius:2rem}') ||
    !css.includes('.glassBar>.btnGlyph{flex:0 0 auto;min-height:2.1rem;min-width:0;padding:0 .8rem;border:0;border-radius:1.6rem;background:transparent;color:var(--ac);white-space:nowrap}') ||
    !css.includes('.shotSort{display:flex;align-items:center;gap:.25rem;max-width:100%}') ||
    !css.includes('.shotSort button{') ||
    !css.includes('.shotSort button{margin:0;border:0;border-radius:1.6rem;background:transparent;color:var(--ac);font:inherit;font-size:.8rem;font-weight:600') ||
    css.includes('.shotSort button{margin:0;border:0;border-inline-end:1px solid var(--ln);background:none') ||
    css.includes('#shotLogPanel .btnGlyph:not(.btnInvert){background:transparent') ||
    css.includes('#message,.configSaveBar,#shotLogPanel .btnBar{background:var(--bg)}') ||
    css.includes('#message,.configSaveBar{background:var(--bg)}') ||
    css.includes('html.themeDark #message,html.themeDark .configSaveBar,html.themeDark #shotLogPanel .btnBar{background:var(--bg)}') ||
    css.includes('html.themeDark #message,html.themeDark .configSaveBar{background:var(--bg)}')) {
  throw new Error('Shot history must sort by date or rating with unrated last and keep stats on newest shots');
}
// Toolbars keep one row: labels hide from the highest data-p down until the
// bar fits, a hidden item is skipped, and an icon-only item keeps its label as
// the accessible name. Every glyph button with a label carries a priority.
{
  const assert = require('assert').strict;
  const fitBar = new Function(`${blockAt(appJsSource, 'function fitBar(')};return fitBar;`)();
  const item = (p, w, hidden = false) => {
    const c = new Set();
    return {dataset: {p: String(p)}, hidden, c, w: () => (hidden ? 0 : c.has('iconOnly') ? 44 : w),
      classList: {add: (x) => c.add(x), remove: (x) => c.delete(x)}};
  };
  const items = [item(1, 100), item(3, 70), item(4, 90, true), item(2, 80)];
  const bar = {querySelectorAll: () => items, clientWidth: 230,
    get scrollWidth() { return items.reduce((s, i) => s + i.w(), 0); }};
  fitBar(bar);
  assert.deepEqual(items.map((i) => i.c.has('iconOnly')), [false, true, false, false],
      'only the lowest-priority visible label hides');
  bar.clientWidth = 200;
  fitBar(bar);
  assert.deepEqual(items.map((i) => i.c.has('iconOnly')), [false, true, false, true]);
  bar.clientWidth = 400;
  fitBar(bar);
  assert(items.every((i) => !i.c.has('iconOnly')), 'a wider column brings every label back');
  assert(codeIncludes(appJsSource, 'addNumberKeys(section);fitBars(section);') &&
         codeIncludes(appJsSource, 'root.querySelectorAll(".glassBar:has(> [data-p])")') &&
         codeIncludes(appJsSource, 'barItems.observe(bar,{subtree:true,attributeFilter:["hidden"]})'),
      'every view toolbar refits on width and on items showing or hiding');
  assert(css.includes('.glassBar.fit{flex-wrap:nowrap}') &&
         css.includes('.glassBar>.btnGlyph.iconOnly{width:var(--tap);padding:0}') &&
         css.includes('.glassBar>.iconOnly :is(.t,.sortLbl){position:absolute;width:1px;height:1px;overflow:hidden;clip-path:inset(50%)}') &&
         !css.includes('@media (width<=479px){.presetActions'),
      'icon-only items keep a tap target and an accessible label');
  for (const [view, html] of Object.entries(partialHtml))
    for (const bar of html.split('glassBar').slice(1))
      for (const b of bar.slice(0, bar.indexOf('</div>')).split('<button').slice(1))
        assert(!b.slice(0, b.indexOf('</button>')).includes('class="t"') || /^[^>]*data-p="\d"/.test(b),
            view + ': a labelled toolbar button needs a data-p priority');
}
{
  // Unified sort controls: pressing the already-selected criterion toggles the
  // direction, pressing the other one switches without resetting it, and the
  // active button carries the arrow plus a label naming the order a press
  // will produce.
  const assert = require('assert').strict, vm = require('vm');
  const button = () => ({attributes: {},
    setAttribute(name, value) {this.attributes[name] = String(value);},
    removeAttribute(name) {delete this.attributes[name];}});
  const sortButtons = {sortDateButton: button(), sortRatingButton: button()};
  let subscriptions = 0;
  const sortState = {shotSort: 'date', shotSortDir: 'desc'};
  const sortContext = vm.createContext({
    $: (id) => sortButtons[id] || null,
    R: {uiState: sortState}, statsSendSubscribe: () => {subscriptions++;},
  });
  vm.runInContext(
      blockAt(viewJs.stats, 'function syncShotSortButtons(') +
      blockAt(viewJs.stats, 'function setShotSort('), sortContext);
  const state = () => [
    sortButtons.sortDateButton.textContent, sortButtons.sortDateButton.attributes['aria-pressed'],
    sortButtons.sortRatingButton.textContent, sortButtons.sortRatingButton.attributes['aria-pressed']];
  sortContext.setShotSort('date');
  assert.deepEqual([sortState.shotSort, sortState.shotSortDir], ['date', 'asc'],
      'pressing the active criterion must toggle the direction');
  assert.deepEqual(state(), ['Date ↑', 'true', 'Rating', 'false']);
  assert.equal(sortButtons.sortDateButton.attributes['aria-label'], 'Newest first');
  sortContext.setShotSort('rating');
  assert.deepEqual([sortState.shotSort, sortState.shotSortDir], ['rating', 'asc'],
      'switching criteria must keep the current direction');
  assert.deepEqual(state(), ['Date', 'false', 'Rating ↑', 'true']);
  assert.equal(sortButtons.sortRatingButton.attributes['aria-label'], 'Highest rating');
  assert.equal(sortButtons.sortDateButton.attributes['aria-label'], undefined,
      'the inactive criterion must keep its plain visible name');
  sortContext.setShotSort('rating');
  sortContext.setShotSort('date');
  assert.deepEqual(state(), ['Date ↓', 'true', 'Rating', 'false']);
  assert.equal(sortButtons.sortDateButton.attributes['aria-label'], 'Oldest first');
  sortContext.setShotSort('duration');
  assert.deepEqual([sortState.shotSort, sortState.shotSortDir], ['date', 'desc'],
      'unknown sort fields must be ignored');
  assert.equal(subscriptions, 4, 'every sort change must resubscribe the stats stream');
}
const historyTypesIo = fs.readFileSync(
    path.join(sketchDir, 'OpenBrewByWeightHistoryTypes.h'), 'utf8');
const historyIo = fs.readFileSync(
    path.join(sketchDir, 'OpenBrewByWeightHistory.h'), 'utf8');
if (!historyTypesIo.includes('BACKFLUSH = 5') ||
    !codeIncludes(viewJs.history, 'HIST_TYPE_SVG.backflush=') ||
    !partialHtml.history.includes('id="hBF" viewBox="0 0 256 256"') ||
    !codeIncludes(runtimeJs, 'Backflush running') ||
    !codeIncludes(runtimeJs, 'Backflush not confirmed')) {
  throw new Error('Backflush must preserve history ordinals, supplied icon and state-driven guidance');
}
{
  // Every History type the firmware names (Full clean included) has a label,
  // an icon and a filter entry, and the stream's filter parser accepts it.
  const assert = require('assert').strict;
  const names = [...historyTypesIo.matchAll(/case HistoryType::\w+: return "(\w+)";/g)].map((m) => m[1]);
  const members = [...historyTypesIo.matchAll(/^  ([A-Z_]+) = \d+,/gm)].map((m) => m[1]);
  const source = fs.readFileSync(path.join(sketchDir, 'web', 'js', 'history.js'), 'utf8');
  const keys = /const HISTORY_TYPE_KEYS = \[([^\]]*)\]/.exec(source)[1].match(/\w+/g);
  assert.deepEqual([...keys].sort(), [...names].sort(), 'the History filter lists every type');
  assert(network.includes(`kLast = static_cast<uint8_t>(HistoryType::${members.at(-1)})`),
      'the History filter parser accepts the last type');
  assert(historyTypesIo.includes('CLEANING = 6') && names.includes('cleaning'));
  for (const name of names)
    assert(source.includes(`${name}: __WEBUI_TEXT__("runtime.type_${name}")`) &&
        (source.includes(`HIST_TYPE_SVG.${name} =`) || new RegExp(`^  ${name}:`, 'm').test(source)),
        `History type ${name} needs a label and an icon`);
  assert(partialHtml.history.includes('id="hFC" viewBox="0 0 24 24"'), 'Full clean draws its own icon');
}
{
  const formatter = blockAt(runtimeJs, 'function formatBackflushState(');
  const format = new Function(formatter + ';return formatBackflushState;')();
  for (const [state, backflush, expected] of [
    ['BACKFLUSH_CANDIDATE', {}, 'Checking backflush'],
    ['BACKFLUSH_RUNNING', {}, 'Backflush running'],
    ['REQUIRES_OFF', {stopReason: 'unconfirmed_end'}, 'Not a backflush'],
    ['REQUIRES_OFF', {stopReason: 'supervision_lost'}, 'Backflush stopped'],
    ['READY', {waiting: true, ready: true}, 'Turn the paddle on'],
    ['READY', {waiting: true, ready: false}, 'Backflush not confirmed'],
    ['READY', {unresolved: true}, 'Backflush not confirmed'],
  ]) {
    if (!format({state, backflush}).includes(expected))
      throw new Error('Incorrect backflush state guidance for ' + state);
  }
  if (format({state: 'READY', backflush: {}}) || format({state: 'BREW'}))
    throw new Error('Ordinary activity must retain its existing presentation');
}
if (!shellHtml.includes('href="/history" data-route="/history"') ||
    !shellHtml.includes('<section id="view-history" class="view" data-view="history"></section>') ||
    !codeIncludes(appJsSource, "'/history':'history'") ||
    !codeIncludes(appJsSource, "BUNDLES={stats:'records',history:'records'}") ||
    !codeIncludes(viewJs.history, 'export const start=startHistoryStream') ||
    codeIncludes(appJsSource, 'historyTimer') ||
    codeIncludes(appJsSource, '/api/v1/status/home') ||
    // Record subscriptions are session-standing: navigation must not stop them.
    codeIncludes(appJsSource, 'R.stopHistoryStream()') ||
    codeIncludes(appJsSource, 'R.stopStatsStream()') ||
    !codeIncludes(viewJs.history, 'R.armListSentinel("historySentinel", R.loadMoreHistory)') ||
    codeIncludes(viewJs.history, 'clearActivationHistory') ||
    !codeIncludes(viewJs.history, '.onclick=toggleHistoryDir') ||
    !codeIncludes(viewJs.history, 'syncHistoryDirButton()') ||
    !partialHtml.history.includes('id="historyPanel"') ||
    !partialHtml.history.includes('id="historyTable"') ||
    !partialHtml.history.includes('id="historyRows"') ||
    !partialHtml.history.includes('id="historyTableState" class="emptyState" role="status" hidden') ||
    !partialHtml.history.includes('id="historySentinel"') ||
    !partialHtml.history.includes('id="historyDirButton"') ||
    !partialHtml.history.includes('class="shotSort"') ||
    // D1: Clear lives in Admin, not on History.
    partialHtml.history.includes('id="clearHistoryButton"') ||
    !partialHtml.admin.includes('id="clearActivationHistoryButton" class="inlineAction mutable"') ||
    !css.includes('#historyTable{') ||
    !css.includes('#historySentinel{min-height:1px') ||
    css.includes('.panelState{') ||
    css.includes('.panelState.isOver{') ||
    !css.includes('#historyTable tr{display:grid;grid-template-columns:1.75rem minmax(0,1fr) auto auto;grid-template-areas:"icon type dur del" "icon time dur del"') ||
    !css.includes(':is(#shotTable,#historyTable) tr.histDay{display:block') ||
    !codeIncludes(viewJs.history, 'day = formatHistoryTime(r, R.formatHumanDay)') ||
    !codeIncludes(viewJs.history, 'head.className="histDay histDate"') ||
    !codeIncludes(viewJs.history, 'HISTORY_PAGE_SIZE=20') ||
    codeIncludes(historyRuntimeJs, "'/api/v1/history?offset='") ||
    !codeIncludes(viewJs.history, 'function startHistoryStream(') ||
    !codeIncludes(viewJs.history, 'function ensureHistoryStream(') ||
    !codeIncludes(viewJs.history, 'function historyStreamFrame(') ||
    !codeIncludes(viewJs.history, 'function applyHistoryStream(') ||
    !codeIncludes(runtimeJs, 'if(!diagStreamWanted)returnnull;if(!diagResolve)armDiagnosticReady();') ||
    !codeIncludes(viewJs.history, 'subscribe:()=>(historyStreamWanted?historySubscribeOp():null)') ||
    !codeIncludes(viewJs.history, 'R.registerStream("history",historyStream)') ||
    !codeIncludes(viewJs.history, 'function applyHistoryPage(') ||
    !codeIncludes(historyRuntimeJs, 'function renderHistory(') ||
    !codeIncludes(historyRuntimeJs, 'function deleteOneHistory(') ||
    !codeIncludes(js, 'function clearRecords(path,confirm,ask,done,fail,reset)') ||
    !codeIncludes(historyRuntimeJs, "power_on:'Power ON'") ||
    !codeIncludes(historyRuntimeJs, 'HIST_TYPE_SVG.power_on=\'<svg class="o"><use href="#hPW"/></svg>\'') ||
    !codeIncludes(historyRuntimeJs, 'Blocked: no scale') ||
    !codeIncludes(historyRuntimeJs, 'HIST_TYPE_SVG.no_scale_guard_aborted=\'<svg class="o"><use href="#g-noScale"/></svg>\'') ||
    partialHtml.history.includes('id="hNS"') ||
    !historyTypesIo.includes('NO_SCALE_GUARD_ABORTED') ||
    !codeIncludes(js, '"/api/v1/history/clear","CLEAR_HISTORY"') ||
    !codeIncludes(historyRuntimeJs, "'/api/v1/history/delete'") ||
    !codeIncludes(js, "'/api/v1/history/clear'") ||
    !codeIncludes(historyRuntimeJs, 'const toggleHistoryDir=()=>{') ||
    !codeIncludes(viewJs.history, "sendUiOperation({op:'history',on:true,fetch:true,request:historyFetchRequest,offset:historyFetchOffset,}") ||
    !partialHtml.history.includes('id="historyFilterButton"') ||
    !partialHtml.history.includes('id="exportHistoryButton"') ||
    !shellHtml.includes('id="hFl"') ||
    !codeIncludes(viewJs.history, 'R.exportActivationHistory') ||
    !codeIncludes(viewJs.history, 'historyFilterReset=R.createFilterMenu("historyFilterButton"') ||
    !codeIncludes(viewJs.history, 'R.uiState.historyTypes=sel.type||[];historySendSubscribe();') ||
    !codeIncludes(viewJs.history, '...(uiState.historyTypes.length&&{types:uiState.historyTypes}),') ||
    !codeIncludes(viewJs.history, 'offset,types:[],') ||
    !codeIncludes(js, 'function exportActivationHistory(') ||
    !codeIncludes(runtimeJs, 'function createFilterMenu(') ||
    codeIncludes(viewJs.history, 'loadMoreHistory()') ||
    !codeIncludes(js, 'function fetchHistoryWindow(') ||
    !codeIncludes(viewJs.history, 'historyExportWindow?.resolve(null)') ||
    // The owned-socket dispatcher must route export windows to the history
    // stream handler; dropping them by request id hangs the export.
    !codeIncludes(viewJs.history, 'historyExportWindow&&data.request===historyExportWindow.request') ||
    !codeIncludes(viewJs.history, 'const list=R.uiState.historyData.records;') ||
    !network.includes('uiStreamParseHistoryTypes(types, typeMask)') ||
    !codeIncludes(js, "Couldn't export the history.") ||
    !codeIncludes(historyRuntimeJs, 'No activations of the selected types.') ||
    !css.includes('.histFilterPanel{') ||
    !css.includes('.histFilterCount{') ||
    network.includes('parseHistoryPageQuery') ||
    network.includes('historyHandler') ||
    !network.includes('sendHistoryStream') ||
    !networkHeader.includes('copyHistoryPage') ||
    !networkHeader.includes('historyEpoch') ||
    !networkHeader.includes('sendHistoryStream') ||
    !network.includes('historyClearHandler') ||
    !network.includes('historyDeleteHandler') ||
    !networkHeader.includes('HISTORY_PAGE_DEFAULT') ||
    !network.includes('"CLEAR_HISTORY"') ||
    !network.includes('"HISTORY_CLEAR_NOT_CONFIRMED"') ||
    !network.includes('"HISTORY_RECORD_NOT_FOUND"') ||
    !networkHeader.includes('deleteHistoryRecord') ||
    !networkHeader.includes('clearHistoryLog') ||
    !firmwareCore.includes('historyLog.append(record, false)') ||
    !firmwareCore.includes('appendActivationHistory') ||
    !firmwareCore.includes('brewEndIsAbandonedStart(reason)') ||
    !historyTypesIo.includes('historyTypeFromCycle') ||
    !historyTypesIo.includes('HISTORY_CAPACITY = 1000') ||
    !historyTypesIo.includes('durationMs > protectionMs') ||
    !historyIo.includes('HISTORY_FLASH_SLOT_BYTES = 16384') ||
    !historyIo.includes('"history"') ||
    !activationStoresIo.includes('class ActivationStores {') ||
    !activationStoresIo.includes('TaskLockGuard(shotStoreMutex)')) {
  throw new Error('Activation history must page 20 records over the owned WebSocket with sort direction, a type filter, clear, delete, and a streamed CSV export');
}
// Record snapshots carry no ui object: page-level state rides the Home stream
// that the same socket delivers first in every dispatch.
if (network.includes('appendRecordPageUi') || network.includes('"\\"ui\\":')) {
  throw new Error('Record-page snapshots must not repeat the Home ui state');
}
const statsSection = partialHtml.stats.match(
    /<fieldset id="shotStatsPanel"><legend>Stats<\/legend>([\s\S]*?)<\/fieldset>/);
if (!statsSection ||
    partialHtml.stats.indexOf('id="shotStatsPanel"') < 0 ||
    partialHtml.stats.indexOf('id="shotStatsPanel"') >
        partialHtml.stats.indexOf('id="shotLogPanel"') ||
    !statsSection[1].includes('class="shotCard"') ||
    !statsSection[1].includes('class="shotDur"') ||
    !statsSection[1].includes('class="shotActual"') ||
    !statsSection[1].includes('<strong>Avg time</strong>') ||
    !statsSection[1].includes('<strong>Avg yield</strong>') ||
    !statsSection[1].includes('<strong>Daily shots</strong>') ||
    !statsSection[1].includes('<strong>Avg error %</strong>') ||
    !statsSection[1].includes('<strong>Avg flow</strong>') ||
    !statsSection[1].includes('id="statsAvgDur"') ||
    !statsSection[1].includes('id="statsAvgWeight"') ||
    !statsSection[1].includes('id="statsAvgDaily"') ||
    !statsSection[1].includes('id="statsAvgErr"') ||
    !statsSection[1].includes('id="statsAvgFlow"') ||
    !statsSection[1].includes('id="statsChartBar"') ||
    !['statsWindowButton', 'statsPresetButton', 'statsBandButton'].every((id) =>
      statsSection[1].includes(`id="${id}"`)) ||
    !codeIncludes(viewJs.stats, 'R.sendUiOperation({op:"stats",on:true,...statsScope(100)});') ||
    !codeIncludes(viewJs.stats, '...((uiState.statsSpan!=null||uiState.statsWindow!==10)&&statsScope(100)),') ||
    !codeIncludes(viewJs.stats, '...statsScope(1000),') ||
    !codeIncludes(viewJs.stats, 'shown=sizes.filter((v,i)=>i===0||sizes[i-1]<n);') ||
    !codeIncludes(viewJs.stats, '...(Object.keys(uiState.shotFilter).length&&{filter:uiState.shotFilter}),') ||
    !codeIncludes(viewJs.stats, 'R.createFilterMenu("shotFilterButton"') ||
    !codeIncludes(viewJs.stats, 'timeoutMs,filter={}){') ||
    !codeIncludes(viewJs.stats, 'dir,filter,});') ||
    !partialHtml.stats.includes('id="shotFilterButton"') ||
    !statsSection[1].includes('id="statsDurChart"') ||
    !codeIncludes(statsRuntimeJs, 'function renderStatsDurChart(') ||
    !codeIncludes(viewJs.stats, 'R.renderStatsDurChart()') ||
    !codeIncludes(statsRuntimeJs, 'statsDurChartPlot') ||
    !codeIncludes(statsRuntimeJs, 'statsDensPlot') ||
    !codeIncludes(statsRuntimeJs, 'statsDensZones') ||
    !codeIncludes(statsRuntimeJs, 'renderStatsDurChart()') ||
    codeIncludes(statsRuntimeJs, 'statsDurSparkY') ||
    !css.includes('#statsDurChart{margin-top:') ||
    !css.includes('.statsDensPlot{display:block;width:100%;height:3.75rem}') ||
    css.includes('#statsDurChartPlot{display:grid') ||
    !codeIncludes(statsRuntimeJs, 'function renderShotStats(){') ||
    !codeIncludes(statsRuntimeJs, 's.avgDurationS') ||
    !codeIncludes(statsRuntimeJs, 'shotStats=d.stats') ||
    !codeIncludes(statsRuntimeJs, 'renderShotStats();') ||
    codeIncludes(statsRuntimeJs, 'slice(0,20)') ||
    codeIncludes(statsRuntimeJs, "shotsUrl(0,SHOTS_PAGE_SIZE,'date','desc')") ||
    !css.includes('grid-template-areas:"dur dur dur actual actual actual" "goal goal err err avgflow avgflow"') ||
    css.includes('.shotCard:has(') ||
    css.includes('#shotStatsPanel') ||
    css.includes('#statsAvgDur') ||
    css.includes('statsAvgDaily') ||
    network.includes('shotLogComputeAverages') ||
    network.includes('\\"avgDailyShots\\"') ||
    network.includes('/api/v1/stats/stats') ||
    shotLogTypes.includes('shotLogComputeAverages') ||
    !shotLogTypes.includes('SHOT_LOG_STATS_WINDOW') ||
    shotLogTypes.includes('updateShotLogStats') ||
    !shotLogTypes.includes('shotLogBbwErrorEligible')) {
  throw new Error(
      'Stats view must be a 2+3 shotCard, arrival-time density curve, and stats aggregate computed by the firmware or, over the whole history, by the companion (never in the browser), with the window choices that apply');
}

{
  if (!statsSection[1].includes('class="panelWrap"') ||
      statsSection[1].includes('id="shotStatsState"') ||
      !css.includes('.panelWrap{position:relative}') ||
      css.includes('.panelState.isOver{') ||
      codeIncludes(runtimeJs, 'settlePanel(')) {
    throw new Error('Stats must use page loading without section waves');
  }
  const assert = require('assert').strict, vm = require('vm');
  (async () => {
    // Stats rides the owned socket: split pages assemble by rowBase until
    // more:false, snapshot frames hydrate UI state before rows render,
    // one-shot fetches append, the CSV export window resolves without
    // touching view state, and invalid frames fail closed.
    {
      const events = [], sent = [];
      const row = id => ({id, bootId: 9, endedAtMs: 30000 + id, hasWallTime: true,
        endedAtLocalSec: 1790794385, endedAtUnixSec: 1790809185,
        timezoneOffsetMinutesAtCommit: -180, durationS: 28.5,
        // Points (1000 ms, 100 cg) and (2000 ms, 200 cg) as the firmware's delta stream.
        wD: '/+gDZP/QB2Q=', wBreakBefore: [], wHeld: [], rating: 0});
      const context = vm.createContext({activeView: 'stats',
        viewReady: Promise.resolve(),
        shotHistory: {bootId: 0, total: 2, hasMore: true, shots: [{id: 2}, {id: 1}]}, shotsLoaded: false,
        shotStatsViewActive: () => true, webUiPollingActive: () => true, recordsActive: () => true,
        shotWs: {readyState: 1, send: op => sent.push(JSON.parse(op))},
        sendUiOperation: op => sent.push(JSON.parse(JSON.stringify(op))),
        statusPageOk: (page, state) => !!state, shotSort: 'date', shotSortDir: 'desc',
        SHOTS_PAGE_SIZE: 10, SHOTS_EXPORT_LIMIT: 500,
        setTimeout: () => 0, clearTimeout() {},
        developmentMode: false, compatMode: false, controlsMutable: false, firmwareVersion: '', bootId: 0,
        lastCommandStatus: null, configRevision: 0, dateTimeDirty: false, statusUtcAnchorSec: 0,
        statusUtcAnchorAt: 0, statusTimezoneOffsetMinutes: 0, performance: {now: () => 123},
        setMutable: value => {context.controlsMutable = value;}, $: () => null,
        syncTimezone: () => {}, checkFirmwareReload: () => {}, applyMachineTypeUi() {}, applyDiagnosticNavigation() {},
        applyCommonStatus: () => events.push('state'),
        applyShotPage: (data, mode) => {context.shotsLoaded = true; events.push('records:' + mode);},
        scheduleShotPaint() {},
        renderShots: () => events.push('render:' + context.controlsMutable), paint: (fn) => fn(),
        updateHeaderSignals() {}, updateFirmwareFooter() {}, noteReachOk() {},
        refreshMergedHeader() {}, archiveChanged() {}, streamArchive() {},
        atob, __WEBUI_TEXT__: key => key});
      // Shared state and runtime references resolve to this harness's globals.
      const stream = runtimeStateGlobals + blockAt(rawRuntimeJs, 'function decodeCurveDeltas(') + '\n' +
          rawViewJs.stats.slice(rawViewJs.stats.indexOf('// Stats pages assemble atomically;'),
          rawViewJs.stats.indexOf('const statsStream = {')) + '\n' +
          rawViewJs.stats.slice(rawViewJs.stats.indexOf('let statsExportInFlight'),
              rawViewJs.stats.indexOf('// The Stats page rides the owned socket')) + '\n' +
          blockAt(rawViewJs.stats, 'const loadMoreShots') +
          '\nthis.loadMoreShots=loadMoreShots;';
      vm.runInContext(stream, context);
      const loading = context.startStatsStream();
      await Promise.resolve();
      assert.deepEqual(sent.at(-1),
          {op: 'stats', on: true, request: 1, offset: 0, limit: 10, sort: 'date', dir: 'desc'},
          'Entering the view subscribes with the standing window');
      // The wire row: values in the page's column order, then the curve object.
      const cols = ['id', 'bootId', 'endedAtMs', 'hasWallTime', 'endedAtLocalSec', 'endedAtUnixSec',
        'timezoneOffsetMinutesAtCommit', 'durationS', 'rating'];
      const wire = r => [...cols.map(k => r[k]),
        Object.fromEntries(Object.entries(r).filter(([k]) => !cols.includes(k)))];
      const frame = extras => {
        const f = Object.assign({v: 1, type: 'stats', boot: 9, snapshot: true,
          epoch: 5, request: 1, seq: 1, stats: {avgDurationS: 28}, total: 2, offset: 0,
          limit: 10, hasMore: false, rows: [row(2)], rowBase: 0, more: true}, extras);
        return {...f, ...(f.rowBase ? {} : {cols: cols.join(','), tag: 77}), rows: f.rows.map(wire)};
      };
      context.applyStatsStream(context.statsStreamFrame(frame()));
      assert.deepEqual(events, [], 'A split page applies nothing until more:false');
      context.applyStatsStream(context.statsStreamFrame(
          frame({snapshot: false, rows: [row(1)], rowBase: 1, more: false})));
      assert.deepEqual(events, ['records:replace', 'render:false'],
          'The completed page applies its rows; UI state rides the Home stream');
      assert.equal(await loading, true, 'The view load settles on the first completed replace page');
      events.length = 0;
      context.applyStatsStream(context.statsStreamFrame(
          frame({snapshot: false, epoch: 6, seq: 2, rows: [row(2), row(1)], more: false})));
      assert.deepEqual(events, ['records:replace', 'render:false'],
          'An epoch push replaces stale rows from older pages');
      events.length = 0;
      context.loadMoreShots();
      assert.deepEqual(sent.at(-1),
          {op: 'stats', on: true, fetch: true, request: 2, offset: 2, limit: 10, sort: 'date', dir: 'desc'},
          'The sentinel asks for the next window without disturbing the subscription');
      context.applyStatsStream(context.statsStreamFrame(
          frame({snapshot: false, epoch: 6, request: 2, seq: 3, offset: 2, rows: [], more: false})));
      assert.deepEqual(events, ['records:append', 'render:false'],
          'One-shot fetches append the requested window');
      events.length = 0;
      const exported = context.statsFrameWindow(0, 500, 'date', 'desc', 50);
      assert.deepEqual(sent.at(-1),
          {op: 'stats', on: true, fetch: true, request: 3, offset: 0, limit: 500, sort: 'date', dir: 'desc',
            filter: {}},
          'The export asks for its own date/desc window, unfiltered');
      context.applyStatsStream(context.statsStreamFrame(
          frame({snapshot: false, epoch: 8, request: 3, seq: 4, limit: 500, hasMore: true, rows: [row(1)], more: false})));
      assert.deepEqual(events, [], 'The export window must not touch view state');
      assert.equal((await exported).length, 1, 'The export resolves with its assembled rows');
      await Promise.resolve();
      // The window sizes follow the stored good shots, which `good` counts only
      // while no result, preset or scale filter narrows the list.
      const goodUnder = (filter, good, seq) => {
        vm.runInContext('shotFilter = ' + JSON.stringify(filter), context);
        context.applyStatsStream(context.statsStreamFrame(frame({snapshot: false, epoch: 6, seq, good,
          rows: [row(2), row(1)], more: false})));
        return vm.runInContext('statsGood', context);
      };
      assert.deepEqual([goodUnder({}, 60, 5), goodUnder({result: ['slow']}, 3, 6),
        goodUnder({bad: true, preset: [2]}, 0, 7), goodUnder({bad: true}, 61, 8), goodUnder({}, 62, 9)],
      [60, 60, 60, 61, 62]);
      vm.runInContext('statsLastSeq = 4', context);
      events.length = 0;
      context.loadMoreShots();
      const pendingRequest = sent.at(-1).request;
      context.applyStatsStream(context.statsStreamFrame(frame({snapshot:false,epoch:9,
        request:pendingRequest,seq:5,offset:2,rows:[],more:false})));
      assert.equal(sent.at(-1).fetch, undefined, 'a changed epoch must restart the standing window');
      assert(sent.at(-1).request > pendingRequest, 'replacement replies need a new request identity');
      const interrupted = context.statsFrameWindow(0,100,'date','desc',50);
      const exportRequest = sent.at(-1).request;
      context.loadMoreShots();
      assert.equal(sent.at(-1).request,exportRequest,'scrolling must not preempt export');
      context.statsSendSubscribe();
      assert.equal(await interrupted,null,'sorting settles an interrupted export');
      const standingRequest = sent.at(-1).request;
      context.loadMoreShots();
      assert(vm.runInContext('statsFetchMark',context));
      context.applyStatsStream(context.statsStreamFrame(frame({snapshot:false,epoch:10,
        request:standingRequest,seq:6,rows:[row(2),row(1)],more:false})));
      assert.equal(vm.runInContext('statsFetchMark',context),null,
          'A standing replacement invalidates scroll offsets from the previous list');
      context.shotStatsViewActive = () => false;
      events.length = 0;
      context.applyStatsStream(context.statsStreamFrame(
          frame({snapshot: false, epoch: 10, seq: 7, hasMore: true, rows: [row(2)], more: false})));
      assert.deepEqual(events, ['records:replace'],
          'Frames on another view refresh the cached rows without rendering them');
      context.shotStatsViewActive = () => true;
      for (const bad of [frame({snapshot: false, boot: 10, seq: 6, rows: [row(2)], more: false}),
        frame({snapshot: false, seq: 1, rows: [row(2)], more: false}),
        frame({snapshot: false, epoch: 9, seq: 7, rows: [row(2)], rowBase: 1, more: false}),
        frame({snapshot: false, epoch: 9, seq: 8, rows: [{...row(3), wD: '!!'}], more: false}),
        frame({snapshot: false, epoch: 9, seq: 8, rows: [{...row(3), wRef: [0, 0]}], more: false}),
        frame({snapshot: false, epoch: 9, seq: 9, rows: [row(2), row(1)], hasMore: true, more: false}),
        {...frame({snapshot: false, epoch: 9, seq: 8, more: false}), cols: undefined},
        {...frame({snapshot: false, epoch: 9, seq: 8, more: false}), tag: undefined},
        {...frame({snapshot: false, epoch: 9, seq: 8, more: false}), rows: [[3, 9]]},
        {...frame({snapshot: false, epoch: 9, seq: 8, more: false}), rows: [[...wire(row(3)).slice(0, -1), []]]},
        frame({epoch: 9, seq: 10, total: -1, rows: [row(2)], more: false})]) {
        assert.throws(() => context.statsStreamFrame(bad),
            'invalid stats frames must fail closed');
      }
      // A subscribe names the standing page it holds by tag; an unchanged
      // page comes back as a snapshot of bare ids resolved from held rows.
      context.statsSendSubscribe();
      assert.equal(sent.at(-1).tag, 77, 'a resubscribe names the standing page it holds');
      const heldRow = context.statsStreamFrame(frame({seq: 20, total: 1, more: false})).rows[0];
      context.shotHistory = {bootId: 9, total: 1, hasMore: false, shots: [heldRow]};
      const keptPage = {...frame({seq: 21, total: 1, more: false}), rows: [heldRow.id]};
      assert.equal(context.statsStreamFrame(keptPage).rows[0], heldRow,
          'a kept snapshot resolves its ids from the rows the page holds');
    }
    // History rides the owned socket: snapshot frames hydrate UI state and
    // replace the page, one-shot fetch frames append, epoch pushes replace, and
    // invalid frames fail closed.
    {
      const events = [], resolved = [];
      const ui = {firmwareVersion: '2.0', configMutable: true, webUiOverrideActive: false,
        compatibilityMode: false, timeUtcSec: 1790809185, lastCommand: {requestId: 7, state: 'PERSISTED'},
        config: {revision: 8, timezoneId: 'America/Santiago', appliedTimezoneOffsetMinutes: -180,
          timezoneAutomatic: true, timezoneInitialized: true}};
      const context = vm.createContext({activeView: 'history', viewSeq: 1,
        historyLoaded: false, historyData: {bootId: 0, total: 0, hasMore: false, records: []},
        historyFetchOffset: -1, historyStreamBoot: 0, historyStreamEpoch: 0, historyFetchRequest: 2,
        historyTag: 0,
        historyExportWindow: null,
        historyResolve: value => resolved.push(value), historyViewActive: () => true,
        statusPageOk: (page, state) => !!state,
        developmentMode: false, compatMode: false, controlsMutable: false, firmwareVersion: '', bootId: 0,
        lastCommandStatus: null, configRevision: 0, dateTimeDirty: false, statusUtcAnchorSec: 0,
        statusUtcAnchorAt: 0, statusTimezoneOffsetMinutes: 0, performance: {now: () => 123},
        setMutable: value => {context.controlsMutable = value;}, $: () => null,
        syncTimezone: config => events.push('timezone:' + config.timezoneId),
        checkFirmwareReload: () => {}, applyMachineTypeUi() {}, applyDiagnosticNavigation() {},
        applyCommonStatus: () => events.push('state'),
        applyHistoryPage: (data, mode) => {context.historyLoaded = true; events.push('records:' + mode);},
        renderHistory: () => events.push('render:' + context.controlsMutable), paint: (fn) => fn(),
        updateHeaderSignals() {}, updateFirmwareFooter() {}, noteReachOk() {}, streamArchive() {},
        __WEBUI_TEXT__: key => key});
      const stream = runtimeStateGlobals + rawViewJs.history.slice(rawViewJs.history.indexOf('function historyStreamFrame('),
          rawViewJs.history.indexOf('const historyStream = {'));
      vm.runInContext(stream, context);
      const frame = extras => Object.assign({v: 1, type: 'history', boot: 9, snapshot: true,
        epoch: 5, request: 1, tag: 33, ui, total: 2, offset: 0, limit: 20, hasMore: false,
        records: [
          {id: 2, type: 'shot', durationS: 28.5, hasWallTime: true,
           endedAtUnixSec: 1790809185, endedAtLocalSec: 1790794385},
          {id: 1, type: 'rinse', durationS: 4, hasWallTime: false,
           endedAtUnixSec: 0, endedAtLocalSec: 0}]}, extras);
      context.applyHistoryStream(context.historyStreamFrame(frame()));
      assert.deepEqual(events, ['records:replace', 'render:false'],
          'A snapshot renders its rows; UI state rides the Home stream');
      assert.deepEqual(resolved, [true], 'The view load settles on the first replace frame');
      assert.equal(context.historyTag, 33, 'a standing page keeps its tag for the next subscribe');
      events.length = 0;
      context.applyHistoryStream(context.historyStreamFrame(frame({snapshot: false})));
      assert.deepEqual(events, ['records:replace', 'render:false'],
          'A standing update cannot retain deleted or reordered tail rows');
      events.length = 0;
      context.historyFetchOffset = 2;
      context.applyHistoryStream(context.historyStreamFrame(frame({snapshot: false,
        request: 2, offset: 2, hasMore: false, records: []})));
      assert.equal(context.historyFetchOffset, -1, 'A served fetch clears its in-flight marker');
      assert.deepEqual(events, ['records:append', 'render:false']);
      events.length = 0;
      context.historyViewActive = () => false;
      context.applyHistoryStream(context.historyStreamFrame(frame({snapshot: false})));
      assert.deepEqual(events, ['records:replace'],
          'Frames on another view refresh the cached records without rendering them');
      context.historyViewActive = () => true;
      for (const bad of [frame({snapshot: false, boot: 10}), frame({tag: undefined}),
        frame({snapshot: false, hasMore: true}),
        frame({snapshot: false, offset: 1, records: [
          {id: 3, type: 'shot', durationS: 1, hasWeight: true, hasWallTime: false,
           endedAtUnixSec: 1, endedAtLocalSec: 1},
          {id: 4, type: 'shot', durationS: 1, hasWeight: true, hasWallTime: false,
           endedAtUnixSec: 2, endedAtLocalSec: 2}]}),
        frame({records: [{id: 0, type: 'shot', durationS: 1, hasWeight: true,
          hasWallTime: false, endedAtUnixSec: 1, endedAtLocalSec: 1}]}),
        frame({records: [{id: 5, type: 'shot', durationS: Infinity, hasWeight: true,
          hasWallTime: false, endedAtUnixSec: 1, endedAtLocalSec: 1}]})]) {
        assert.throws(() => context.historyStreamFrame(bad),
            'invalid history frames must fail closed');
      }
      // A standing refresh, or the snapshot of the page a subscribe's tag
      // named, sends held records by id; an id the page cannot resolve fails
      // closed into a resync.
      const kept = frame().records[0], added = frame().records[1];
      vm.runInContext('uiState.historyData = {records: []}', context);
      context.uiState.historyData.records.push(kept);
      const refreshed = context.historyStreamFrame(frame({snapshot: false, records: [added, 2]}));
      assert.equal(refreshed.records[1], kept, 'a held id resolves to the record already held');
      assert.throws(() => context.historyStreamFrame(frame({snapshot: false, records: [added, 7]})));
      assert.equal(context.historyStreamFrame(frame({records: [added, 2]})).records[1], kept,
          'the snapshot of a page its tag named resolves held ids too');
    }
    assert.ok(network.includes('requestPendingNetworkConfirm()'),
        'Accepted socket ops keep confirming pending station settings');
    // The edit gate and override flag reach record pages through Home.
    assert.ok(codeIncludes(rawRuntimeJs, 'setMutable(!!s.configMutable||webUiOverrideFor(s));'));
  })().catch(error => {console.error(error); process.exitCode = 1;});
}
{
  const start = runtimeJs.indexOf('function axisLabel(');
  const end = runtimeJs.indexOf('function setEmptyState(');
  const chartAt = viewJs.stats.indexOf('const statsChosenPreset');
  const chartEnd = viewJs.stats.indexOf('function renderShotStats(');
  if (start < 0 || end <= start || chartAt < 0 || chartEnd <= chartAt) {
    throw new Error('Stats density curve helpers not found');
  }
  // The stub below records the axis ticks in place of the DOM writer.
  // Shared state reads come from the globals this harness sets; the Stats
  // module reaches runtime helpers through R, live for reassigned globals.
  const helpers = new Function('const uiState = globalThis;' + formattingJs +
      runtimeJs.slice(start, end) +
      viewJs.stats.slice(chartAt, chartEnd) +
      `;const R = {${formattingNames}, uiState, axisLabel, fadeFill, escHtml: String, lockControls() {},` +
      'PILL: "", placePill() {}, bindScrub() {},' +
      'sendUiOperation(op) { sentOps.push(op); }, get homeStatusCache() { return homeStatusCache; },' +
      'get presetState() { return presetState; }};' +
      'return{renderStatsDurChart,pick:pickStatsPreset,items:()=>statsPresetItems,merged(h){statsMerged=h;}};')();
  const histRoot = {dataset: {}, className: '', innerHTML: ''};
  // The Shot time cursor: its slider's aria text and the colour it carries.
  const node = () => ({attrs: {}, setAttribute(k, v) { this.attrs[k] = v; },
    style: {setProperty(k, v) { this[k] = v; }}});
  const densCursor = {...node(), firstChild: {children: [node(), node(), node()]}};
  const densPlot = {...node(), lastChild: densCursor};
  const cursorAt = () => densPlot.attrs['aria-valuetext'].replace(/[  ]/g, ' ') + '/' +
      densCursor.style['--c'];
  const histPlot = {innerHTML: '', style: {setProperty(k, v) { this[k] = v; }},
    querySelector(q) { return q === '.densPlot' ? densPlot : {}; }};
  const cutRoot = {hidden: true, innerHTML: ''};
  // The toolbar's preset button names the preset the charts follow; its menu
  // lists All and the presets the header names.
  const presetLabel = {textContent: ''};
  const presetButton = {hidden: true, querySelector: () => presetLabel};
  const pressed = () => presetLabel.textContent;
  const offered = () => helpers.items().map(([, name]) => name).join();
  const ticks = [];
  let tickMax = 0;
  global.sentOps = [];
  let mergedAsks = 0;
  global.refreshMergedHeader = () => mergedAsks++;
  global.saveStatsChart = () => {};
  global.$ = (id) => ({statsDurChart: histRoot, statsDurChartPlot: histPlot,
    statsPresetButton: presetButton, statsCutAccuracy: cutRoot})[id] || null;
  global.homeStatusCache = () => null;
  global.presetState = {activeId: 1, items: [{id: 1, name: 'House'}]};
  global.statsPreset = null;
  global.statsPresetSent = null;
  global.fillChartTicks = (host, marks, max) => {
    tickMax = max;
    ticks.splice(0, ticks.length, ...marks.map(m => m[1].replace(/[  ]/g, ' ')));
  };
  // The firmware's charts: density curves for all presets and the chosen one
  // (true = the same curve), the timed arrivals oldest first, and the presets.
  const curve = (lo, hi, a, b, shared, n) => ({lo, hi, a, b, shared, n,
    h: Array.from({length: 121}, (_, i) => Math.round(100 * Math.exp(-(((i - 60) / 20) ** 2))))});
  const charts = (all, active, t = [300], extra = {}) => ({dens: [all, active], cons: {t, p: 1},
    facets: {presets: [[1, 'Stored name'], [2, 'Lungo']]}, ...extra});
  const zones = () => [...histPlot.innerHTML.matchAll(/<b>(\d+)%<\/b>(\d+) ([A-Za-z ]+)</g)]
      .map(m => m[1] + '%/' + m[2] + '/' + m[3]).join();
  const fills = () => (histPlot.innerHTML.match(/fill="url\(#sd(fast|on_recipe|slow)\)"/g) || []).length;
  // It starts on the active preset, named as the presets name it, without
  // pinning it (the header keeps following the active one), with its shared
  // window in seconds and a legend in seconds too.
  global.shotStats = charts(curve(-7, 15, 0, 7, false, [1, 2, 2]), curve(21, 40, 27, 34, true, [1, 2, 1]));
  helpers.renderStatsDurChart();
  if (pressed() !== 'House' || offered() !== 'All,House,Lungo' ||
      global.statsPreset !== null || zones() !== '25%/1/Fast,50%/2/On recipe,25%/1/Slow' ||
      ticks.join() !== '27 s,34 s,22 s,39 s' || tickMax !== 19 ||
      histPlot.style['--zf'] !== '31.58%' || parseFloat(histPlot.style['--zo']).toFixed(2) !== '36.84' ||
      !histPlot.innerHTML.includes('<p class="dcTitle">') ||
      !histPlot.innerHTML.includes('<div class="statsLegend">')) {
    throw new Error('Stats must start on the active preset and draw its shared window in seconds');
  }
  // The cursor starts on the curve's peak, coloured by its zone, and reads the
  // share of shots within half a second of it.
  if (cursorAt() !== '30.3 s · 18% of shots/var(--ok)') {
    throw new Error('The Shot time cursor must start on the peak: ' + cursorAt());
  }
  // Until a preset is chosen, the page follows the active one with the header.
  global.presetState.activeId = 2;
  global.shotStats = charts(curve(-7, 15, 0, 7, false, [1, 2, 2]),
      curve(21, 40, 27, 34, true, [1, 2, 1]), [300], {preset: 2});
  helpers.renderStatsDurChart();
  global.presetState.activeId = 1;
  if (pressed() !== 'Lungo' || histPlot.hidden || global.sentOps.length) {
    throw new Error('Until a preset is chosen, Stats must follow the active one');
  }
  // All asks the controller for its own header, whose Cut accuracy covers
  // every preset's stops; a header built for another preset leaves the
  // charts as they are until it arrives.
  helpers.pick(0);
  if (pressed() !== 'All' || zones() !== '25%/1/Fast,50%/2/On recipe,25%/1/Slow' ||
      JSON.stringify(global.sentOps) !== '[{"op":"stats","on":true,"preset":0}]') {
    throw new Error('All must ask for its own header and keep the charts until it arrives');
  }
  global.shotStats = charts(curve(-7, 15, 0, 7, false, [1, 2, 2]),
      curve(21, 40, 27, 34, true, [1, 2, 1]), [300], {preset: 0});
  helpers.renderStatsDurChart();
  // All: every shot by its own verdict against its own window.
  if (fills() !== 3 || zones() !== '20%/1/Fast,40%/2/On recipe,40%/2/Slow' ||
      !histPlot.innerHTML.includes('<div class="statsDensZones"><span>') ||
      ticks.join() !== 'Window start,Window end,−5 s,+5 s' || tickMax !== 22 ||
      !cutRoot.innerHTML.includes('No shot in this view stopped by weight') ||
      cutRoot.innerHTML.includes('Active preset') || global.sentOps.length !== 1) {
    throw new Error('All presets must share out every shot by its own verdict against its own window');
  }
  if (cursorAt() !== '3.8 s into the window · 15% of shots/var(--ok)') {
    throw new Error('Across windows the Shot time cursor must read against the window: ' + cursorAt());
  }
  // The active preset from All asks for its own header, keeping All's charts
  // until it arrives.
  helpers.pick(1);
  if (pressed() !== 'House' || zones() !== '20%/1/Fast,40%/2/On recipe,40%/2/Slow' ||
      global.sentOps.at(-1).preset !== 1) {
    throw new Error('The active preset chosen from All must ask for its own header');
  }
  global.shotStats = charts(curve(-7, 15, 0, 7, false, [1, 2, 2]),
      curve(21, 40, 27, 34, true, [1, 2, 1]), [300], {preset: 1});
  helpers.renderStatsDurChart();
  if (zones() !== '25%/1/Fast,50%/2/On recipe,25%/1/Slow') {
    throw new Error('The active preset must draw once its header arrives');
  }
  helpers.pick(2);
  if (pressed() !== 'Lungo' || histRoot.hidden || histPlot.hidden ||
      zones() !== '25%/1/Fast,50%/2/On recipe,25%/1/Slow' || global.sentOps.at(-1).preset !== 2) {
    throw new Error('A header for another preset must keep the charts until the chosen one arrives');
  }
  global.shotStats = charts(curve(21, 40, 27, 34, true, [1, 1, 1]), true, [300], {preset: 2});
  helpers.renderStatsDurChart();
  if (histPlot.hidden || zones() !== '33%/1/Fast,34%/1/On recipe,33%/1/Slow') {
    throw new Error('Verdict shares must always add up to 100%, and true reuses the first curve');
  }
  global.shotStats = charts(curve(21, 40, 27, 34, true, [0, 1, 0]), true);
  helpers.renderStatsDurChart();
  if (zones() !== '0%/0/Fast,100%/1/On recipe,0%/0/Slow' || fills() !== 3) {
    throw new Error('A single shot still draws all three zones');
  }
  global.shotStats = charts(curve(21, 40, 27, 34, true, [0, 1, 0]), null);
  helpers.renderStatsDurChart();
  if (histRoot.hidden || !histPlot.hidden) {
    throw new Error('A preset without timed shots keeps only the selector visible');
  }
  // The companion's header asked for All before the page knew its presets
  // (or before the active preset changed) is asked again for the preset the
  // page follows; it draws as soon as that one arrives.
  global.statsPreset = null;
  mergedAsks = 0;
  helpers.merged(charts(curve(21, 40, 27, 34, true, [1, 1, 1]), true, [300], {preset: 0}));
  helpers.renderStatsDurChart();
  if (mergedAsks !== 1 || pressed() !== 'House' || !histPlot.hidden || global.sentOps.length !== 3) {
    throw new Error('A companion header for another preset must be asked again for the chosen one');
  }
  helpers.merged(charts(curve(21, 40, 27, 34, true, [1, 1, 1]), true, [300], {preset: 1}));
  helpers.renderStatsDurChart();
  helpers.merged(null);
  if (mergedAsks !== 1 || histPlot.hidden) {
    throw new Error('The companion header for the chosen preset must draw without asking again');
  }
  global.shotStats = {dens: [null, null], cons: {t: [], p: 0}};
  helpers.renderStatsDurChart();
  if (!histRoot.hidden) {
    throw new Error('Without good shots the charts must not show empty axes');
  }
  for (const name of ['$', 'shotStats', 'fillChartTicks', 'homeStatusCache', 'presetState',
    'sentOps', 'refreshMergedHeader', 'statsPreset', 'statsPresetSent'])
    delete global[name];
}
{
  // A page's header lands before the companion's is asked for: the presets
  // it names decide which preset that request follows.
  const apply = blockAt(viewJs.stats, 'function applyStatsStream(');
  if (!(apply.indexOf('applyShotPage(') < apply.indexOf('refreshMergedHeader()'))) {
    throw new Error('Stats must take the page header before asking the companion for its own');
  }
}

if (!codeIncludes(ui, 'id="firmwareFooter"') ||
    !codeIncludes(ui, 'id="inactiveFirmware"') ||
    !codeIncludes(ui, 'firmwareVersion') ||
    !codeIncludes(ui, 'updateFirmwareFooter()') ||
    !codeIncludes(ui, "const inactive=$('inactiveFirmware')") ||
    !css.includes('body.homeAdminActions .view[data-view=home]:not(.hidden)~.pageFooter{margin-bottom:calc(7rem + env(safe-area-inset-bottom))}') ||
    css.includes('body.homeAdminActions .view[data-view=home]:not(.hidden)~.pageFooter{display:none}') ||
    !css.includes('#actionsPanel{position:fixed;inset-inline:0') ||
    !css.includes('@media(width>= 700px){#actionsPanel{inset-inline:1rem') ||
    !network.includes('delta.field("firmwareVersion"') ||
    !network.includes('\\"bootId\\":%lu') ||
    !network.includes('FW_VERSION')) {
  throw new Error('Firmware version must remain exposed in status API, page footers, and Diagnostic');
}
if (!shellHtml.includes('https://github.com/Cheerpipe/Open-Brew-by-Weight') ||
    !shellHtml.includes('https://github.com/Cheerpipe') ||
    !shellHtml.includes('· Made by <a') ||
    !shellHtml.includes('>Cheerpipe</a>') ||
    !shellHtml.includes('class="pageFooter"') ||
    shellHtml.indexOf('class="pageFooter"') < shellHtml.indexOf('id="app"')) {
  throw new Error('Web UI page footer must credit the GitHub repo and Cheerpipe');
}
if (!shellHtml.includes('id="message"') ||
    !shellHtml.includes('id="messageText"') ||
    !shellHtml.includes('id="messageClose"') ||
    !codeIncludes(runtimeJs, 'function clearMessage(') ||
    !codeIncludes(runtimeJs, 'b.onclick=clearMessage') ||
    !codeIncludes(runtimeJs, "kind==='ok'?5e3") ||
    !codeIncludes(runtimeJs, "kind==='warn'&&!e.querySelector('button:not(#messageClose)')?15e3") ||
    !codeIncludes(runtimeJs, 'setTimeout(clearMessage,ms)') ||
    !css.includes('#message:not(.error,.warn){display:none}') ||
    !css.includes('.messageClose')) {
  throw new Error('Status message bar must auto-hide ok/warn and stay for errors');
}
if (!css.includes('.hidden,[hidden]{display:none!important}') ||
    css.includes('#message[hidden]{display:flex') ||
    !/#message\{[^}]*min-height:var\(--tap\)/.test(css)) {
  throw new Error('Status message bar must have an accessible visible target and no hidden footprint');
}
if (!/<fieldset[^>]*><legend>Log<\/legend>/.test(html) ||
    /authenticatedOnly[^>]*><legend>Log<\/legend>/.test(html) ||
    !codeIncludes(ui, 'startLogStream()') ||
    !codeIncludes(ui, 'function logStreamFrame(') ||
    !codeIncludes(appJsSource, "'diagnostic'].includes(name)") ||
    !codeIncludes(ui, 'id="view-diagnostic"') ||
    !codeIncludes(ui, 'data-route="/diagnostic"') ||
    !html.includes('<span>Diagnostic</span></a>') ||
    !codeIncludes(ui, 'id="logLevelFilter"') ||
    !codeIncludes(ui, 'e.level') ||
    !codeIncludes(viewJs.diagnostic, 'R.createFilterMenu("logFilterButton"') ||
    html.indexOf('id="ringRetainLogLevel"') < html.indexOf('id="view-diagnostic"') ||
    html.indexOf('id="ringRetainLogLevel"') > html.indexOf('id="view-settings"') ||
    html.indexOf('id="serialLogLevel"') < html.indexOf('id="view-diagnostic"') ||
    html.indexOf('id="serialLogLevel"') > html.indexOf('id="view-settings"') ||
    html.indexOf('id="ringRetainLogLevel"') > html.indexOf('id="serialLogLevel"') ||
    !html.includes('id="serialLogLevel" class="diagCtl"') ||
    !html.includes('id="ringRetainLogLevel" class="diagCtl"') ||
    !codeIncludes(runtimeJs, "e.classList.contains('diagCtl')") ||
    html.includes('id="navLogWrap"') ||
    codeIncludes(ui, 'function ringLogEnabled(') ||
    codeIncludes(ui, 'function updateLogNavVisibility(') ||
    // The logging settings change the controller, not the view: they close
    // the panel, collapsed, after the log and its toolbar.
    html.indexOf('<details class="cfgGroup logSettings">') < html.indexOf('id="logMarkButton"') ||
    html.indexOf('id="ringRetainLogLevel"') < html.indexOf('<details class="cfgGroup logSettings">') ||
    html.includes('class="logSep"') ||
    html.includes('data-route="/debug"') ||
    html.includes('id="view-debug"') ||
    html.includes('id="view-log"')) {
  throw new Error('Diagnostic tab must host always-visible Log with ring/serial controls in Logging settings');
}
if (!network.includes('historyOverwritten') ||
    !network.includes('missedEvents') ||
    !network.includes('serialDropped') ||
    !network.includes('hasMore') ||
    !network.includes('cursorInvalid') ||
    !codeIncludes(ui, 'logBootId') ||
    !codeIncludes(ui, 'Missed while disconnected') ||
    !codeIncludes(ui, 'm.cursorInvalid')) {
  throw new Error('Diagnostic log must distinguish history rotation from unread and serial loss');
}
if (!codeIncludes(ui, 'id="factoryResetButton"') ||
    !codeIncludes(ui, "confirm('Delete everything and start over?") ||
    !codeIncludes(ui, "confirm:'ERASE_ALL_SETTINGS'") ||
    !network.includes('FACTORY_RESET_NOT_CONFIRMED') ||
    !network.includes('resetAllDurableStores(next)') ||
    !network.includes('ensureFactoryResetIntent(') ||
    !network.includes('releaseNvsSpaceForFactoryReset') ||
    !codeIncludes(ui, 'id="restartPanel"') ||
    html.indexOf('id="saveDateTimeButton"') > html.indexOf('id="restartPanel"') ||
    html.indexOf('id="restartPanel"') > html.indexOf('id="factoryResetButton"') ||
    html.slice(html.indexOf('id="actionsPanel"'), html.indexOf('id="view-stats"'))
        .includes('restartButton') ||
    !html.includes('id="restartButton" class="btnGlyph btnWarn"') ||
    html.includes('id="restartButton" class="btnGlyph btnInvert"') ||
    !html.includes('id="factoryResetButton" class="btnGlyph mutable btnInvert"') ||
    html.includes('id="factoryResetButton" class="btnGlyph mutable btnWarn"') ||
    !css.includes('.btnGlyph.btnInvert')) {
  throw new Error('Factory reset must require UI and server-side confirmation');
}
if (!html.includes('<summary>NVS</summary>') ||
    !html.includes('id="hNvsLastFailure"') ||
    !codeIncludes(js, 'const nv=s.nvs||{}') ||
    !network.includes('\\\"availableEntries\\\"') ||
    !network.includes('\\\"flashIoLockTimeouts\\\"') ||
    !network.includes('captureNvsDiagnostics()')) {
  throw new Error('Diagnostic status, UI, and debug export must expose bounded NVS diagnostics');
}
if (!css.includes('.btnBar,.presetActions{display:flex;gap:.5rem') ||
    css.includes('.btnBar,.presetActions{display:flex;gap:0') ||
    !css.includes('.btnGlyph{display:inline-flex;align-items:center;justify-content:center;gap:.45rem;margin:0;border:1px solid var(--ln);border-radius:2rem;background:var(--bg)') ||
    css.includes('.btnGlyph.btnDanger,.btnGlyph.btnInvert{background:var(--pri)') ||
    !css.includes('.btnGlyph.btnInvert{background:var(--pri)') ||
    !css.includes('.btnGlyph.btnDanger{background:var(--bg);color:var(--ac);border-color:var(--ac)}') ||
    css.includes('#factoryResetButton,#clearShotsButton{') ||
    // flex:1 and the 2rem radius come from the base .btnGlyph rule.
    !css.includes('#actionsPanel .btnGlyph{border:1.5px solid var(--ac);background:transparent;color:var(--ac);min-height:3.25rem}') ||
    !css.includes('#actionsPanel .btnGlyph.btnDanger{background:var(--pri);color:var(--on);border-color:var(--pri)}') ||
    !css.includes('#shotLogPanel .glassBar,#historyPanel .glassBar,#statsChartBar{') ||
    !css.includes('#shotLogPanel .glassBar,#historyPanel .glassBar,#statsChartBar{position:sticky;top:max(var(--hdr),calc(var(--barH,0px) + .5rem));z-index:6;margin:0 0 .75rem') ||
    css.includes('#shotLogPanel .btnBar{position:sticky;top:var(--hdr);z-index:6;background:var(--sf);margin:0 0 .65rem;border:1px solid var(--ln);border-radius:var(--r);overflow:hidden}')) {
  throw new Error('Action buttons must be separate with a gap; btnDanger must not share invert fill');
}
if (html.includes('id="debugPanel"') ||
    html.includes('id="view-debug"') ||
    html.includes('data-route="/debug"') ||
    codeIncludes(ui, 'function debugBuzzer(') ||
    codeIncludes(ui, 'function debugBookoo(') ||
    codeIncludes(ui, '/api/v1/control/buzzer') ||
    codeIncludes(ui, '/api/v1/control/bookoo') ||
    network.includes('buzzerHandler') ||
    network.includes('bookooHandler') ||
    network.includes('/api/v1/status/debug') ||
    network.includes('"/debug"') ||
    network.includes('StatusPage::Debug')) {
  throw new Error('Debug tab/API must be removed from Web UI and network handlers');
}

{
  // Cup-minimum setup guidance: the Home stream's live platform weight
  // between 0.5 g and the configured minimum must surface the hint with both
  // placeholders substituted; everything else keeps it hidden without crashing.
  const assert = require('assert');
  let minimumCupWeightG = 10;
  const hint = {hidden: true, textContent: ''};
  const guidance = new Function('$', 'R',
    blockAt(viewJs.settings, 'function updateCupMinGuidance(') +
    ';return updateCupMinGuidance;')(
    id => id === 'cupMinGuidance' ? hint : null,
    {...formatting, number: () => minimumCupWeightG});
  guidance({scale: {observedWeightG: 4.21}});
  assert(!hint.hidden && hint.textContent.includes('4.2') &&
      hint.textContent.includes('10.0') &&
      !hint.textContent.includes('{x}') && !hint.textContent.includes('{n}'));
  for (const status of [{}, {scale: {}}, {scale: {observedWeightG: null}},
    {scale: {observedWeightG: 0.4}}, {scale: {observedWeightG: 12}}]) {
    guidance(status);
    assert(hint.hidden, 'Guidance must hide for absent, tiny and over-minimum cups');
  }
  minimumCupWeightG = Number.NaN;
  guidance({scale: {observedWeightG: 4.2}});
  assert(hint.hidden, 'An unparseable minimum must keep the guidance hidden');
  assert(settingsHtml.includes('id="cupMinGuidance" class="fieldHint" hidden'));
  assert(codeIncludes(viewJs.settings,
      'R.registerViewStatus("settingsLive",(s)=>{updateCupMinGuidance(s);refreshBookooVolumeWarning(s);})'),
      'The guidance and the Bookoo volume warning follow every Home frame while Settings is shown');
}

// NET-05: POST /api/v1/config validates every field into the candidate in one
// chain, so no field's branch can swallow the fields after it in one body.
{
  const start = network.indexOf('esp_err_t OpenBrewByWeightNetwork::configHandler(');
  const handler = network.slice(start, network.indexOf('\n}\n', start));
  const branches = [...handler.matchAll(/else if \(jsonFieldPresent\(root, "(\w+)"\)\s*(\S\S)/g)];
  require('assert').ok(branches.length > 0 && branches.every((branch) => branch[2] === '&&'),
      'Every config field branch must only validate into the candidate');
  for (const field of ['serialLogLevel', 'ringRetainLogLevel', 'showDiagnosticPage']) {
    require('assert').match(handler, new RegExp(
        `jsonFieldPresent\\(root, "${field}"\\) &&\\s*!json\\w+\\(root, "${field}",\\s*candidate\\.${field}\\)`));
  }
  // jsonHasOnlyUniqueFields rejects any body field outside the allow-list, so
  // a parse row whose field is missing from the list answers CONFIG_FIELDS_
  // INVALID before its branch runs and the setting is unsavable. Both sets
  // must match exactly.
  {
    const allowMatch =
        handler.match(/static const char \*const fields\[\] = \{([\s\S]*?)\};/);
    require('assert').ok(allowMatch, 'configHandler must name its allow-list fields[]');
    const allowed = new Set([...allowMatch[1].matchAll(/"(\w+)"/g)].map((m) => m[1]));
    const parsed = new Set([...handler.matchAll(/json\w+\(root, "(\w+)"/g)].map((m) => m[1]));
    require('assert').ok(allowed.size > 0 && parsed.size > 0);
    for (const field of parsed) require('assert').ok(allowed.has(field),
        `config field "${field}" is parsed but missing from the allow-list`);
    for (const field of allowed) require('assert').ok(parsed.has(field),
        `allow-list entry "${field}" is never parsed by configHandler`);
  }
}
