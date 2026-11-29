// Compile the actual delivery helper and log producer. A source-token check
// cannot catch valid escaping embedded in invalid JSON, or a stale retry flag.
{
  const assert = require('assert').strict, {spawnSync} = require('child_process');
  const stream = (fs.readFileSync(path.join(sketchDir, 'network/OpenBrewByWeightHomeStream.inc'), 'utf8') +
      fs.readFileSync(path.join(sketchDir, 'network/OpenBrewByWeightRecordStreams.inc'), 'utf8'));
  const webhook = fs.readFileSync(path.join(sketchDir, 'OpenBrewByWeightWebhook.h'), 'utf8');
  // Pairing a companion is not a takeover: the window claims again quietly and keeps Admin.
  const pairedRuntime = fs.readFileSync(path.join(sketchDir, 'web/js/runtime.js'), 'utf8');
  const pairedClaim = fs.readFileSync(
      path.join(sketchDir, 'network/OpenBrewByWeightHttpAuthAssets.inc'), 'utf8');
  assert(pairedRuntime.indexOf('event.reason === "paired"') > 0 &&
      pairedRuntime.indexOf('event.reason === "paired"') < pairedRuntime.indexOf(
          'const held = webUiTakeoverVisible();'));
  assert(pairedClaim.includes('if (!moved) self.clearAdminUnlock(relayed, attach ? screen.id : nullptr);'));
  // One claim per channel: neither takes the other's claim, Admin, override or stream.
  const channelStream = fs.readFileSync(
      path.join(sketchDir, 'network/OpenBrewByWeightUiStream.inc'), 'utf8');
  assert(pairedClaim.includes('WebUiClaim &claim = self.webUiClaim(relayed);') &&
      pairedClaim.includes('self.webUiOverride_.relayed == relayed') &&
      pairedClaim.includes('adminUnlock_.relayed == relayed'));
  assert(channelStream.includes('other.bound && other.relayed == session->relayed'),
      'binding supersedes only its own channel');
  assert(channelStream.includes('uiStreamFreeSlot(self.uiStreams_, relayed)'),
      'the first slot stays the companion\'s');
  // Two stalled peers hold httpd no longer than one: the budget is per dispatch.
  const channelBudget = channelStream.indexOf('uiStreamDeadlineStartMs = millis();');
  assert(channelBudget > 0 && channelStream.indexOf('uiStreamDeadlineStartMs = millis();', channelBudget + 1) < 0 &&
      channelBudget < channelStream.indexOf('if (session.fd < 0) continue;', channelBudget));
  // The window that approved stays in control, and Admin links to the companion.
  assert(fs.readFileSync(path.join(sketchDir, 'web/js/admin.js'), 'utf8').includes(
      'icon.dataset.level = link ? "on" : c.relay === "ready" ? "partial" : "off"'),
      'the paired companion\'s icon shows its state');
  assert(fs.readFileSync(path.join(sketchDir, 'web/js/admin.js'), 'utf8').includes(
      'location.protocol === "https:" || c.ui === false'), 'no link from a companion page or with its Web UI off');
  assert(pairedRuntime.includes('url.protocol === "https:" ? url.origin : ""'),
      'only a secure address is taken from the link');
  // A companion that requires pairing takes an open window to its page, wherever it finds out;
  // the controller's own use of the code, directly or relayed, and an older companion, which
  // keeps proxying, keep the window.
  assert.equal(pairedRuntime.split('data.error === "COMPANION_NOT_PAIRED"').length - 1, 2);
  assert.equal(pairedRuntime.split('location.replace("/__companion/?pair=1")').length - 1, 1);
  assert(pairedRuntime.includes(
      'c?.pairingRequired === true && location.replace("/__companion/?pair=1")'));
  const utf8 = fs.readFileSync(path.join(sketchDir, 'OpenBrewByWeightUtf8.h'), 'utf8');
  const networkSource = fs.readFileSync(path.join(sketchDir, 'OpenBrewByWeightNetwork.cpp'), 'utf8');
  const body = (source, signature) => {
    const start = source.indexOf(signature);
    assert(start >= 0, signature);
    return source.slice(start, source.indexOf('\n}', start) + 2);
  };
  const directory = path.resolve(sketchDir, '..', 'temp', 'ai_temp_websocket_contract');
  fs.mkdirSync(directory, {recursive: true});
  const binary = path.join(directory, 'delivery-' + process.pid);
  const statsSender = body(stream, 'bool OpenBrewByWeightNetwork::sendStatsStream(');
  const selectStats = statsSender.slice(statsSender.indexOf('  const bool initial ='),
      statsSender.indexOf('  if (!session.statsPaging && !initial'));
  const completeStats = statsSender.slice(statsSender.lastIndexOf('  session.statsPaging = false;'),
      statsSender.lastIndexOf('  return true;'));
  const native = `
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>
#include "OpenBrewByWeightDomain.h"
using namespace openbrewbyweight;
constexpr int ESP_OK=0, HTTPD_WS_TYPE_TEXT=1;
constexpr size_t LOG_BATCH_SIZE=32, kUiStreamFrameBudget=20480;
const char *FW_VERSION="test";
struct NetworkWorkBuf {
  static constexpr size_t kJsonItem=24576,kStatusJson=40960;
  char jsonItem[kJsonItem]{},statusJson[kStatusJson]{};
  DebugEvent logBatch[LOG_BATCH_SIZE]{};
  DebugLogReadMetadata logMetadata{};
} work;
auto *g_work=&work;
struct UiStreamSession {
  bool relayed=false;
  int fd=1; char clientId[8]="owner"; bool logPush=true; uint32_t logAfter=0;
  bool statsResync=true,statsFetch=false,statsPaging=false,statsPageFetch=false;
  uint32_t statsBoot=0,statsRequest=1,statsFetchRequest=2,statsPageRequest=0;
  uint32_t statsPageEpoch=0,statsEpoch=0,statsFingerprint=0;
  int16_t statsPresetChoice=-1;
};
struct TaskLockGuard { explicit TaskLockGuard(int){} };
struct httpd_ws_frame_t { int type=0; uint8_t *payload=nullptr; size_t len=0; };
bool uiStreamSendCleanAbort=false;
const char *uiStreamSendKind="control";
int sendResult=ESP_OK;
std::vector<std::string> delivered;
int httpd_ws_send_frame_async(int,int,httpd_ws_frame_t *frame){
  if(sendResult==ESP_OK)delivered.emplace_back(reinterpret_cast<char *>(frame->payload),frame->len);
  return sendResult;
}
DebugRingBuffer ring;
struct OpenBrewByWeightNetwork {
  int dataMux_=0,server_=1; struct WebUiClaim{char clientId[8]="owner";};WebUiClaim directClaim_;WebUiClaim &webUiClaim(bool){return directClaim_;}
  struct {
    uint32_t (*debugLogLatestSequence)()=+[](){return ring.latestSequence();};
    size_t (*copyDebugEvents)(uint32_t,DebugEvent*,size_t,DebugLogReadMetadata*)=
      +[](uint32_t cursor,DebugEvent *events,size_t capacity,DebugLogReadMetadata *metadata){return ring.copyAfter(cursor,events,capacity,metadata);};
  } callbacks_;
  bool companionRecordsSession(const UiStreamSession &) const {return false;}
  bool companionRecordsSend(size_t,bool,bool &){return false;}
  bool sendUiStreamFrame(const UiStreamSession &,size_t,bool &);
  bool sendLogStream(UiStreamSession &,const ControlStatusSnapshot &);
};
${body(networkSource, 'bool __attribute__((format(printf, 2, 3)))\nstatusJsonAppend(')}
${body(utf8, 'inline size_t utf8SequenceBytes(')}
${body(webhook, 'inline bool escapeJsonString(')}
${body(stream, 'bool OpenBrewByWeightNetwork::sendUiStreamFrame(')}
${body(stream, 'bool OpenBrewByWeightNetwork::sendLogStream(')}
bool selectStatsFetch(UiStreamSession &session,const ControlStatusSnapshot &control,uint32_t epoch){
  const bool rowsOnly=false;
${selectStats}
  return fetch;
}
struct HeldRow { uint32_t id,hash; };
constexpr size_t kHeldRows=32;
size_t pageCount=10;
struct { HeldRow statsHeld[kHeldRows]{},statsNext[kHeldRows]{}; uint8_t statsHeldCount=0; } held;
void completeStatsPage(UiStreamSession &session,bool fetch,uint32_t epoch,uint32_t fingerprint){
${completeStats}
}
int main(){
  OpenBrewByWeightNetwork network; UiStreamSession session; bool retry=true;
  strcpy(work.statusJson,"{}");
  assert(network.sendUiStreamFrame(session,2,retry)&&!retry);
  sendResult=-1;uiStreamSendCleanAbort=true;
  assert(network.sendUiStreamFrame(session,2,retry)&&retry);
  sendResult=ESP_OK;
  assert(network.sendUiStreamFrame(session,2,retry)&&!retry);
  sendResult=-1;uiStreamSendCleanAbort=false;
  assert(!network.sendUiStreamFrame(session,2,retry));
  sendResult=ESP_OK;strcpy(session.clientId,"other");
  assert(!network.sendUiStreamFrame(session,2,retry));
  strcpy(session.clientId,"owner");delivered.clear();
  ControlStatusSnapshot control{};control.bootId=193;
  // Subscribe, then export before dispatch: neither snapshot preparation nor
  // standing-page completion may silently cancel the accepted export.
  session.statsFetch=true;
  assert(!selectStatsFetch(session,control,5)&&session.statsFetch);
  session.statsResync=false;session.statsBoot=193;session.statsPaging=true;
  session.statsPageEpoch=5;session.statsPageRequest=1;
  assert(!selectStatsFetch(session,control,5)&&session.statsPaging);
  held.statsNext[0]={7,70};
  completeStatsPage(session,false,5,42);
  // A completed standing page becomes the rows the page holds.
  assert(held.statsHeldCount==10&&held.statsHeld[0].id==7&&held.statsHeld[0].hash==70);
  assert(session.statsFetch&&selectStatsFetch(session,control,5));
  session.statsPaging=true;session.statsPageFetch=true;session.statsPageRequest=2;
  assert(selectStatsFetch(session,control,5)&&session.statsPaging);
  session.statsFetchRequest=3;
  assert(selectStatsFetch(session,control,5)&&!session.statsPaging);
  held.statsNext[0]={8,80};
  completeStatsPage(session,true,5,99);
  assert(!session.statsFetch&&session.statsFingerprint==42);
  assert(held.statsHeld[0].id==7);  // a fetch page never replaces the held standing rows
  const char *texts[]={"NimBLE runtime state=2", "quotes \\\" slash \\\\ newline\\n", "", "café"};
  for(const auto *text:texts)ring.add({10,0},LogLevel::INFO,DebugCategory::SYSTEM,DebugCode::LOG_TEXT,1,2,text);
  assert(network.sendLogStream(session,control));
  assert(session.logAfter==4&&!session.logPush);
  assert(network.sendLogStream(session,control)&&delivered.size()==1);
  for(const auto &frame:delivered)puts(frame.c_str());
  session.logAfter=100;session.logPush=true;delivered.clear();
  assert(network.sendLogStream(session,control)&&session.logAfter==0);
  assert(network.sendLogStream(session,control)&&session.logAfter==4);
  for(const auto &frame:delivered)puts(frame.c_str());
  ring.clear();session.logAfter=0;session.logPush=true;delivered.clear();
  char large[128];memset(large,1,127);large[127]=0;
  for(int i=0;i<32;++i)ring.add({10,0},LogLevel::INFO,DebugCategory::SYSTEM,DebugCode::LOG_TEXT,0,0,large);
  sendResult=-1;uiStreamSendCleanAbort=true;
  assert(network.sendLogStream(session,control)&&session.logAfter==0&&session.logPush);
  sendResult=ESP_OK;
  while(session.logPush){assert(network.sendLogStream(session,control));}
  assert(session.logAfter==32&&delivered.size()>1);
  for(const auto &frame:delivered){assert(frame.size()<=kUiStreamFrameBudget);puts(frame.c_str());}
}
`;
  try {
    const compiled = buildHostProgram(binary, native, ['-Wall', '-Wextra', '-Werror',
      '-DOPEN_BREW_BY_WEIGHT_HOST_TEST=1', '-I', sketchDir]);
    assert.equal(compiled.status, 0, compiled.error?.message || compiled.stderr);
    const result = spawnSync(binary, [], {encoding: 'utf8'});
    assert.equal(result.status, 0, result.error?.message || result.stderr);
    const frames = result.stdout.trim().split('\n').map(line => JSON.parse(line));
    assert.equal(frames[0].events[0].message, 'NimBLE runtime state=2');
    assert.equal(frames[0].events[3].message, 'café');
    assert(frames[1].cursorInvalid);
    assert.equal(frames[2].events.length, 4);
    assert(frames[3].hasMore, 'budget-limited log frames must advertise the remaining backlog');
    assert.equal(frames.at(-1).hasMore, false);
    assert.equal(frames.slice(3).flatMap(frame => frame.events).length, 32);
  } finally { fs.rmSync(binary, {force: true}); }
}

// Replay the real diagnostic assembly/lifecycle against an asynchronous socket.
{
  const assert = require('assert').strict, vm = require('vm');
  const sockets=[],timers=new Map(),paints=[],els={};let nextTimer=0;
  class Socket {
    static OPEN=1;
    constructor(){this.readyState=0;this.sent=[];sockets.push(this);}
    send(frame){const m=JSON.parse(frame);this.sent.push(m,...(m.ops||[]));}
    close(){this.readyState=3;this.onclose?.({});}
  }
  const context=vm.createContext({WebSocket:Socket,location:{protocol:'http:',host:'device.local'},
    document:{hidden:false,addEventListener(){}},window:{addEventListener(){}},
    setTimeout:(fn,delay)=>{timers.set(++nextTimer,{fn,delay});return nextTimer;},clearTimeout:id=>timers.delete(id),
    requestAnimationFrame:()=>1,webUiPollingActive:()=>true,webUiClientId:'owner',webUiPowerSeconds:()=>0,
    activeView:'diagnostic',diagnosticUnlocked:true,developmentMode:false,lastLog:0,viewReady:Promise.resolve(),homeResolve(){},invalidateHomeStream(){},noteReachFail(){},
    // The view entry refreshes the log's strip: the harness stubs just the
    // elements that refresh touches and answers the text lookup silently.
    __WEBUI_TEXT__:(k)=>k,console:{error(){},log(){}},
    $:(id)=>['logStrip','logStripTitle','logStripNote','logNav','logLiveButton','logExportButton','logMarkButton']
        .includes(id)?(els[id]??(els[id]={hidden:false,className:'',textContent:'',querySelectorAll:()=>[]})):null,
    // The Diagnostic view restarts the log subscription from its status paint.
    viewStatusHandlers:{diagnostic:s=>{assert(s.health);assert(s.tasks);paints.push(s);context.startLogStream();}}});
  vm.runInContext(runtimeStateDecl+'let homeFrame=null;'+runtimeJs.slice(runtimeJs.indexOf('function statusStreamFrame('),runtimeJs.indexOf('function renderHomeStream('))+
      runtimeJs.slice(runtimeJs.search(/let\s+shotWs\s*=/),runtimeJs.indexOf('function setHomeSub('))+recordsStreamJs+logStreamJs+statsExportJs,context);
  (async()=>{
    let settled=false;
    const pending=context.loadDiagnosticStatus().then(value=>{settled=true;return value;});
    const socket=sockets[0];socket.readyState=1;socket.onopen();
    await Promise.resolve();assert(!settled,'opening the socket must not cancel its pending view load');
    context.startDiagnosticStream();
    assert.equal(socket.sent.filter(m=>m.op==='diagnostic').length,1,'subscribing twice must be idempotent');
    const deliver=changes=>socket.onmessage({data:JSON.stringify({v:1,type:'diagnostic',boot:193,snapshot:false,changes})});
    socket.onmessage({data:JSON.stringify({v:1,type:'diagnostic',boot:193,snapshot:true,changes:{state:'READY',machineState:'IDLE',relayClosed:false,controlSource:'none','cupPresence.state':'UNKNOWN','safety.state':'OPEN','scale.streamState':'NO_SAMPLE'}})});
    context.paintDiagnosticStream();await Promise.resolve();
    assert(!settled&&paints.length===0,'the initial base frame lacks sampled metrics');
    deliver({'health.loopMaxGapMs':12,'health.hwmon':{},nvs:{}});
    deliver({tasks:{state:'never',rows:[]}});
    context.paintDiagnosticStream();await Promise.resolve();assert(!settled);
    deliver({scaleProfile:{partitionAvailable:false}});
    const status=await pending;
    assert.equal(status.health.loopMaxGapMs,12,'load returns assembled status, never a boolean');
    context.paintDiagnosticStream();assert.equal(paints.length,1);
    assert(socket.sent.some(m=>m.op==='log'&&m.on),'a recovered diagnostic stream restarts the log subscription');
    context.stopDiagnosticStream();
    const messages=socket.sent.length;
    deliver({'scale.constructor.prototype':{bad:true}});
    assert.equal(socket.sent.length,messages,'unsubscribed queued frames must not trigger resync');
    const waiting=context.loadDiagnosticStatus();context.stopUiStream();
    assert.equal(await waiting,null,'intentional socket stop settles the pending view load');
    context.startUiStream();const current=sockets.at(-1);current.readyState=1;current.onopen();
    const timerCount=timers.size;socket.onclose({});
    assert.equal(timers.size,timerCount,'an old close event must not clear current socket deadlines');
    const exported=context.statsFrameWindow(0,100,'date','desc',50);
    context.requestShotResync();
    assert.equal(await exported,null,'resync must settle exports canceled by the server');
    context.stopUiStream();
  })().catch(error=>{console.error(error);process.exitCode=1;});
}
{
  const send = network.slice(network.indexOf('void OpenBrewByWeightNetwork::sendUiStream('),
                             network.indexOf('bool OpenBrewByWeightNetwork::sendShotCard('));
  const stages = ['sendShotCard(', 'sendDiagnosticStream(', 'sendHistoryStream(',
                  'sendStatsStream(', 'sendLogStream('];
  if (!network.includes('constexpr uint32_t kUiStreamDispatchBudgetMs = 800;') ||
      stages.some(stage => !send.includes('within() && ' + stage)) ||
      !send.includes('if (!open) httpd_sess_trigger_close(server_, session.fd);')) {
    throw new Error('A stalled UI stream peer must be closed once it exceeds the ' +
                    'per-dispatch budget instead of holding the httpd task');
  }
}
// Log frames carry their own cursor and the firmware advances it on send, so a
// pending snapshot resync must not drop them: the log handler is marked
// `cursor` and the handler dispatch honors it ahead of the resync gate.
{
  const onMessage = compactSource(blockAt(runtimeJs, 'function startUiStream('));
  const handlerAt = onMessage.indexOf('if(deliverUiFrame(data))return');
  const gateAt = onMessage.indexOf('if(shotResync&&!data.snapshot)return');
  if (handlerAt < 0 || gateAt < 0 || handlerAt > gateAt ||
      !codeIncludes(blockAt(runtimeJs, 'function deliverUiFrame('),
          'if (stream && (stream.cursor || !shotResync || data.snapshot)) stream.frame(data);') ||
      !codeIncludes(blockAt(viewJs.diagnostic, 'const logStream = {'), 'cursor:true,')) {
    throw new Error('Log frames must be dispatched before the stream resync gate');
  }
}
// Route changes stop the Diagnostic and log streams: only a live subscription
// sends "off", and the leaving view holds the history paging until the next
// entry restarts the log on its newest page (one stored page tops up a short
// live ring), because a hidden view drops its scroll and a re-shown one must
// not read as a reader parked at the top. A tab
// loaded in the background settles its view once it shows instead of reporting
// a failure, a failed view import is retried with a fresh URL, and modified
// nav clicks keep the browser's own handling.
{
  const assert = require('assert').strict;
  assert(codeIncludes(viewJs.diagnostic,
      'if(logStreamWanted){logEntryHold=true;sendUiOperation({op:log,on:false})}'));
  assert(codeIncludes(viewJs.diagnostic,
      'logEntryHold||logHistoryBusy||logHistoryDone||logHistoryFull()'));
  assert(codeIncludes(viewJs.diagnostic,
      'logEntryHold=false;logJumpAt=logJumpBoot=logJumpDay=null'));
  assert(codeIncludes(viewJs.diagnostic,
      'restartLogHistory(R.uiState.logEvents.length < LOG_HISTORY_PAGE)'));
  assert(codeIncludes(runtimeJs, "if(diagStreamWanted&&shotWs&&shotWs.readyState===1)shotWs.send('{\"op\":\"diagnostic\",\"on\":false}')"));
  assert(codeIncludes(appJsSource, 'if(e.button||e.metaKey||e.ctrlKey||e.shiftKey||e.altKey)return;'));
  const calls = [], loading = new Set(['pageLoading']),
    doc = {hidden: true, body: {classList: {contains: (c) => loading.has(c)}}};
  const settle = new Function('R', 'document', '__WEBUI_TEXT__', 'activeView', 'preloadRecords',
      `${blockAt(appJsSource, 'function settleView(')};return settleView;`)(
      {hideHomeBoot: () => calls.push('boot'), ensureBackgroundStreams: () => calls.push('streams'),
        webUiPollingActive: () => true, message: (m) => calls.push(m)}, doc, (k) => k, 'home',
      () => calls.push('preload'));
  settle(undefined, 1);
  assert.deepEqual(calls, [], 'a hidden tab that loaded nothing reports no failure');
  doc.hidden = false;
  settle(true, 1);
  assert.deepEqual(calls, ['boot', 'streams', 'preload'], 'showing the tab finishes the view');
  settle(false, 1);
  assert.equal(calls.at(-1), 'Unable to load view');
  // RV-04: a loaded page shown again leaves one failed refresh to the debounce.
  loading.clear();
  settle(false, 1);
  assert.equal(calls.length, 4, 'a loaded page reports no view failure on return');
  assert(/visibilitychange[\s\S]*?startView\(activeView, seq\)\.then\(\(ok\) => seq === routeSeq && settleView\(ok\)\)/.test(appJsSource));
  (async () => {
    const urls = [];
    let fail = true;
    const fetchView = new Function('BUNDLES', 'assetQuery', 'importModule',
        appJsSource.slice(appJsSource.indexOf('function fetchView('), appJsSource.indexOf('async function ensureView('))
            .replace(/import\(/g, 'importModule(') + ';return fetchView;')({}, '?v=t',
        async (url) => { urls.push(url); if (fail) throw new TypeError('offline'); return {init() {}}; });
    await assert.rejects(fetchView('admin'));
    fail = false;
    await fetchView('admin');
    assert.equal(urls[0], '/js/admin.js?v=t');
    assert.match(urls[1], /^\/js\/admin\.js\?v=t&retry=/, 'a retry must not reuse the failed module URL');
  })().catch((error) => { console.error(error); process.exitCode = 1; });
}
