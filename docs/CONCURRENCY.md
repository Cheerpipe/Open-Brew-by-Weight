# Concurrency and lock order

Mutable state has one owner unless its publication is explicitly listed here.
Task-only compound snapshots use `TaskMutex` (a priority-inheriting FreeRTOS
mutex); ISR-shared scalar state uses a `portMUX`; monotonic counters and latches
use lock-free atomics. No code may perform Serial, network, flash, allocation,
formatting, a PSRAM walk, or an unbounded copy while holding a `portMUX`.

This also applies to kernel copies: FreeRTOS queue storage, queue source and
destination buffers, and the `uxTaskGetSystemState` capture array must be in
internal RAM. The persistence queue carries a small work discriminator. Its
settings mailbox is immutable from enqueue, and the PSRAM-backed shot-store
image belongs to the worker, which fills it, until control consumes the
worker's generation-tagged completion. A failed
enqueue releases that ownership immediately; the dirty generation remains
pending.

## Lock DAG

Locks are normally acquired one at a time. The only permitted nesting is:

1. lifecycle mutex → webhook state mutex;
2. network work-buffer mutex → JSON document lifetime;
3. OTA task mutex → flash-I/O recursive mutex, and OTA task mutex → OTA
   published-snapshot mutex (a leaf);
4. NimBLE advertisement mutex → NimBLE client-state mutex; and
5. native BLE host-task lifetime mutex → native BLE runtime state spinlock.

The Micra facade mutex nests nothing: every Micra log line, including the
mux-wait anomaly report, is emitted after releasing it, so a facade holder
waiting on the debug log mutex cannot strand the priority a control-loop
waiter would otherwise lend it.

The debug log mutex is a leaf: no holder logs or takes another lock. The
ESP-IDF log hook relies on that when it retains component lines in the Web UI
ring from whichever task logs; it skips contexts that cannot block and never
re-enters for application (`obbw.*`) lines, which are already retained.

The shot-trace mutex is a leaf in the same way: `addDebugEvent` takes it, so it
may sit under whatever its caller holds (for example `shotStoreMutex`), and no
holder logs, allocates, touches flash or takes another lock. It is never
nested with the scale profiler's capture mutex: the profile note path appends
to the trace first and then to the profiler, one lock at a time.

No reverse edge is permitted. A callback that would require one must publish a
queue item or atomic latch for the owner instead.

Control status gathers machine/relay, scale telemetry, preferred-scale,
and persistence inputs before taking its publication mutex. The
machine facade supplies a small scalar sample; publication does not allocate a
second full status snapshot. Readers can use the previous committed version
while an input owner is busy. The status version is published with the completed
commit, and refresh acknowledgment follows it.
The scalar publication stays internal; curve arrays reside in PSRAM. The same
mutex covers both writes and the full reader copy, so their snapshot version,
cycle identity and observations cannot tear. The control gate remains a
separate internal snapshot with its existing owner and lock.

Stats copies the records in slices of 64, each in its own short acquisition of
`shotStoreMutex`, and starts over when the epoch moved between two of them, so
records and epoch always belong together; it sorts and transmits without the
lock. Each preset statistic is likewise its own acquisition. Long readers sleep
one tick between holds, so a control-task waiter on the other core takes the
store first. A shot start takes it for none of this: its recent arrivals,
reference flow and flow shape come from a control-owned cache that the status
publication refreshes while idle, whenever the store changed
(`presetShotHistory`); a change made during a shot waits for its end. The flow
shape is read from the curve cache, so the curves loaded back after boot count
as a change twice, with the first of them and when the load ends, though
neither has anything to save. The Stats capture is retained externally,
protected by the Network workspace mutex. Continuations
reuse the capture; epoch changes reload it and window/order changes rebuild
only the page projection. Debug export invalidates this cache before overwriting
its record array. Each row's curve is fetched in its own short acquisition:
from the PSRAM cache of the newest 500, or, for an older shot, its identity is
copied under the lock, the lock is released and the pool record is read under
the flash lock; while a shot runs that read answers busy instead. The page
fingerprint never reads flash (a stored curve hashes by its shot id). No second
full curve cache or store-lock-to-network-I/O edge is introduced.

Scale results, fallback mailboxes and the weight FIFO share one task mutex.
The consumer checks results and selects a weight only if none is pending,
without releasing that mutex between the two decisions. Producers use the same
mutex, so a newly published result cannot slip between them. One atomic flag says
that something waits: producers set it under the mutex after storing the event, and
the consumer clears it under the mutex only when every source is empty. A drain that
finds it clear skips the mutex and takes a later event on its next pass; one that
stops at its event limit leaves it set. The persistence results work the same way:
their ready flags are atomics set under their mutex after the result, and the
in-flight flags belong to the control task alone. The consumer processes
the copied event after unlocking and retains both control-loop drain checkpoints.
A successful shot tare installs its
capture boundary once per request ID; older or duplicate results cannot re-arm
the baseline, and buffered samples at or before that boundary cannot enter cup,
flow, or trajectory evidence.
The existing retained successful late-tare result also installs that boundary
when its queue event is lost; control rechecks it before processing each selected
weight as well as at drain entry. Control keeps one near-zero sample while its
completion is pending so result/sample processing order does not lose valid
effect evidence. Confirmation requires the same request, cycle and connection,
a capture sequence after the boundary, and a fresh timestamp within the
completion-anchored grace and shot end. Clearing first-drop data and pending
finalization projections remains exclusively control-owned.
Confirmation advances the sample boundary through the observed zero, so older
buffered samples cannot seed a replacement first-flow candidate or machine sense.
Weight delivery uses a fixed 16-event FIFO under its existing task mutex;
overflow explicitly invalidates sample evidence instead of silently joining
nonconsecutive readings. No parsing or cup-state transition runs under that
mutex. Native NimBLE notification callbacks only copy bounded frames into the
client RX ring and then notify the scale owner's task, which drains and
publishes every queued frame on that wake (bounded by the ring depth); its
10 ms linked tick is only the fallback for a missed notification, and
ATT-yield paths do not drain the ring. The safety-critical final
pre-tare harvest runs after the library's command-spacing wait. The worker keeps its 1 ms
service cadence only while establishing a connection. Idle-tare
claim/cancel/approved-sequence updates use the separate request
mutex; neither mutex nests with the other or spans ATT. Unvalidated publication
defers claim using the existing worker tick and unchanged command expiry.
The post-spacing pre-write harvest precedes the idle claim. Its weight sample must
match the latest notification sequence and the control-approved published
packet; otherwise the still-queued command yields to control. The claim freezes
the capture boundary, which the library rechecks under its existing final radio
admission lock. A notification arriving before that admission defers the write;
the worker returns an idle claim to QUEUED for control to validate. Thus a zero
captured during command spacing cannot acknowledge a tare. No new mutex spans ATT.
The same request mutex protects a control-approved pre-tare sample copy. Control
publishes that copy before approving the corresponding idle claim. Immediately
before each tare, the worker copies it only if its packet/generation matches the
published stream and its capture time is fresh; no mutex spans the BLE write.
The frozen pre-write weight returns through the existing command event or durable
idle status. Control translates the anchor, or invalidates it when evidence is
unavailable; enqueue-time load changes cannot accumulate as reference error.
Control publishes the active scale-command cycle under the same request mutex
and revokes it before finalization or failed-start cleanup. A mode change checks
that same cycle just before its write. The rest of the
[scale mode check](STATE_MACHINES.md#scale-mode-check) crosses tasks through
atomics: control publishes a permission and trigger bits, and the worker alone owns
the exchange. Post-spacing admission
rejects queued start/reset/tare operations from another or ended cycle. An
already-admitted operation may finish; timer STOP remains exempt and prioritized.
Preferred-scale persistence acknowledges the copied MAC, name, and history in
one compare-and-clear critical section under its existing task mutex. A newer
identity remains dirty for the next persistence attempt.
Cup/idle-tare diagnostic scalars and worker outcome/drop snapshots are gathered
by control before taking its status publication mutex. Debug export reads the
committed copy, including uncertainty and the last terminal reason.
Calculated cup weight and validity travel in the same `CupTareDiagnostics` copy
inside `ControlStatusSnapshot`, with the placement identity. Control alone
qualifies the FSM's stable absent/present records, calculates their difference,
and invalidates the evidence. Qualified idle unloading can reuse its trusted
empty anchor without forging a new stable-absence record. The scale worker returns
an opaque request ID, pre-write weight, and tare outcome for uncertainty handling.
The Home stream publishes `cupPresence`
with `weightG` (finite grams or null), `weightValid`, and `placementId` from that
committed snapshot. `cupPresence.idleTare` projects readiness and
`cupPresence.accessory`/`accessoryG` the accessory state from those same
diagnostics; the Web layer never reads or changes the cup FSM directly.
The NimBLE advertisement mailbox copies a raw six-byte address and bounded name
under the existing nested spinlocks; the consumer formats its private address
copy after unlocking. A concurrent advertisement remains pending for the next
consumption.

Cancelled setup and established-link teardown retain one operation, handle, and
runtime epoch until GAP acknowledges closure or the controller reports no link.
A late success only publishes its handle; the scale owner performs termination
outside all spinlocks, deferring it through an active quiet interval. New attempts
remain blocked while cleanup is unresolved, preventing slot overwrite and handle
reuse. A matching late disconnect restarts the full quiet interval and publishes
its completion for the owner without reviving old data. Host reset clears that
ownership before further radio work. Power-off closes the library command
generation under the same client mux used by RX callbacks.

Application scale writes remain single-owner operations. Protocol metadata
sets their minimum interval (100 ms for Bookoo), and the NimBLE owner services
callbacks while waiting before rechecking ready state, disconnect evidence,
handle, and connection generation. A power-off request publishes a terminal
generation barrier under the existing scale mailbox spinlock before it can
compete with queued work. Producers then reject new commands, queued commands
complete through their stale-result path. Debug, STOP, beep and volume writes
also check that barrier after command spacing; STOP remains exempt from cycle
cancellation. A write already admitted before shutdown publication may finish.
Connection-transition cleanup preserves an accepted shutdown for the newly
published generation. No scale lock spans ATT or GAP. The GAP callback
immediately marks link loss and rejects new admissions. If one radio submission
was already admitted, it finishes before the full 3,000 ms quiet interval
starts; otherwise the interval starts in the callback. Every NimBLE procedure
shares that library-owned final admission point; firmware can observe the
remaining time but cannot clear or bypass it. Pre-disconnect weight events
carry the disconnect sequence and are rejected after the epoch changes. Every
actual application-command submission and terminal outcome is emitted at INFO with
its operation, generation, response mode, spacing, raw status, and elapsed
time; payload bytes and peer addresses are excluded.

The owner copies native BLE diagnostics under the callback's client-state mux
before taking the firmware link-publication spinlock. Native host stack sampling
retains the task through a static task mutex until the stack read finishes.
Health sampling never waits for that mutex and returns cached stack telemetry
during teardown or another sample. Shutdown acquires it within its existing
timeout budget before stopping/joining/deleting the host. Stack walks and host
teardown remain outside spinlocks; the final watermark survives deletion.

The relay and independent safety-timer `portMUX` sections are independent and
may never nest with another lock. The timer captures callback state under its
spinlock, invokes the relay callback after releasing it, and rejects stop/re-arm
while that callback is in flight. Relay sections contain only GPIO and bounded
DRAM scalar state. The local buzzer, debug ring, and other task-only compound
state use `TaskMutex`. Heap/CPU sampling and task-profiler capture belong to the
core-0 health worker; control consumes its one-slot mailbox without waiting and
ages stale samples explicitly. The same health worker owns the manual scale
profiler: the health worker maintains the capture clock on its service tick,
independently of browser reads, and takes the automatic-session decision from
copies of the scale link and control gate snapshots. Producers (scale worker
and control loop) append 32-byte records to the ring through one leaf capture
mutex they only take after releasing their own locks; the ring never refuses a
record. Flash invalidate/save run as single cache-off steps on the
settings_persist worker between safe-write gates, and a download lease pins the
generation so Start/Delete/Restart cannot replace a trace while it streams. A
live download copies sort keys and records in 32-record holds of the capture
mutex and sorts the copies outside it; while the lease is held the health
worker builds no index, so the network task alone writes it. The
per-shot trace (see [shot trace](SHOT_TRACE.md)) is opened, discarded and
completed by the control loop, which alone owns its state-change cache and
reading statistics. Before the relay acts it only resets the header and
counters; the snapshot (including the network status copy) and the pre-shot
ring freeze follow once the machine started. Its producers (scale worker, control loop, health worker,
httpd, the Linea Micra WebSocket task and any `addDebugEvent` caller) append
fixed 8-byte records in constant time under its leaf mutex, or bump relaxed
atomic counters; `WEIGHT_ACCEPTED` and every closed-window call return after
one atomic load, before any lock. The httpd export copies an immutable
completed buffer in 4 KiB chunks through a static PSRAM buffer under that
mutex, never across a send, and stops when a capture opens. The buffers sit
in PSRAM no-init memory: boot recovery reads their headers under the same
mutex before any producer runs. The first export verifies a recovered trace
under that mutex on httpd, once, hashing at most about 15.6 KB. Cache
write-backs never run under the trace mutex: tasks call `esp_cache_msync`
(the IDF wrapper with its own cache spinlock) after releasing it, for the
shutdown hook and for each header whose magic changed; only the panic handler,
with the other core stopped, calls the raw ROM write-back. The shot trace flash pool
(`ShotTracePool`) belongs to the settings_persist worker: recovery, appends
and clear run on its idle passes, one flash operation per step under the
shared flash lock, only while the durable write gate is open and no trace
capture is open; the pass returns as soon as either closes. One writer mutex
(`shotTracePoolWriterMutex`) serializes that worker with a factory reset,
which drops the curve cache and clears the pool on network_manager under the
maintenance lease while holding `shotStoreMutex` (a pool it cannot clear is
left requested for the worker) (lock order: `shotStoreMutex`, writer mutex, flash
lock, then the pool or the trace mutex). The worker takes
`shotStoreMutex` only while it does not hold the writer mutex: it stages the
oldest unsaved curve (and checks that no capture is open) under the store
lock, reads the trace and loads the curve cache back after boot with no lock
held, then appends under the writer mutex, and marks the curve saved under
the store lock again after releasing it. The worker reads a completed trace
by generation under the trace mutex, one bounded copy per step, so a capture
opened over its buffer fails the copy instead of mixing two shots; the control
loop's `begin()` picks that buffer and counts an overwritten unsaved trace
under the same mutex. Clear all only sets an atomic request the worker lands,
once no capture is open, before it persists the shot log. Its leaf mutex guards only the RAM index; the writer drops
the entries of a sector before erasing it, and readers look the index up,
release the mutex, read flash under the flash lock and check after every chunk
that the record is still indexed. Lock order is flash lock, then pool mutex.
Only the RAM statistics (`stats()`, whose callback runs under the pool mutex)
may be called with `shotStoreMutex` held: `open()`, `read()`, `contains()` and
`headerAt()` read flash and run with no store lock, because control takes
`shotStoreMutex` blocking. Control takes neither pool lock. The httpd
readers (the per-shot trace download and Shot storage) check the write gate
first and again between chunks, so they never read flash during a shot; they
look the summary up, and Shot storage sorts the summaries' index tags and
takes the RAM statistics, under `shotStoreMutex`, then release it before any
flash read. Their 4 KiB chunk, which also holds those tags, is static PSRAM
owned by the httpd task, which serves one request at a time. USB application logs are emitted by the bounded
`serial_log` queue on core 0. Eight short log records remain internal while a
bounded 2.5 KiB PSRAM buffer carries the CLI reply published to that owner;
saturation increments dropped/truncated counters instead of waiting in control.

## P2 spinlock inventory

This is the retained-lock inventory for the resource/concurrency qualification
work; the filename/section label is preserved for existing references.

The task-only bullseye configuration,
settings-persistence handoff, and the shared scale result/weight handoff use static
FreeRTOS mutexes. These paths can be reached from lower-priority HTTP,
network, persistence, BLE or control tasks and therefore require priority
inheritance; disabling interrupts was not justified.

The remaining `portMUX_TYPE` groups are tracked explicitly:

- relay and independent hardware-timer state: shared with an ISR; must remain
  spinlocked and be measured on target;
- scale link/beep/debug snapshots: hot BLE/control publication, pending the
  event-driven worker conversion;
- time service, native BLE runtime, and EspressoScaleBLE
  callback registries/queues: callback-facing state whose call context must be
  proven before conversion.

No listed section may allocate, log, access flash/PSRAM-dependent data or call
a blocking API while locked. Qualification is incomplete until target tracing records
the maximum interrupts-disabled duration for every retained group.

## Snapshot contract

BBW candidate windows, learning generations and both per-preset offsets belong
to control. Network reads gain, alpha baseline, provenance, evidence count and both offset
previews from the same committed control snapshot as the active preset ID;
it never reads candidate RAM. Cycle/finalizer snapshots retain the actual applied
gain and generation. Deferred persistence still owns writes; no new task, queue,
mutex or lock-order edge is introduced.

Control, gate, recipe, profiler, scale-link, network, OTA and webhook readers
must use their snapshot APIs. A snapshot includes a publication timestamp or
age; control status also carries a monotonic `snapshotVersion`. Observational
monotonic metrics may be atomic. Metrics used to authorize control must be part
of the same coherent snapshot as the decision state.

The network task progress timestamp is a relaxed atomic because it is a
monotonic observational metric. Reset-history checkpoint and clear operations
hold the shared flash-I/O lock across the durable write and publication of the
live mirror/checkpoint timestamp, so failed writes cannot publish or resurrect
state.

## Micra push observation and outbound admission

The cloud worker is the sole owner of the HTTP session and WebSocket init,
start, stop, unregister and destroy. SDK stop joins actual transport shutdown
and is never called from an event or while holding the facade mutex. The SDK
callback can hold its own recursive lock: the permitted edge is SDK lock →
facade snapshot mutex. No application-mutex → SDK-call edge is permitted.
The bounded callback parser publishes complete field updates directly, so an
HTTP operation cannot delay push publication. Identity/epoch/intent and
independent power, temperature and online-evidence revisions prevent older
results overwriting newer evidence. A repeated online report advances its own
revision without blocking initial power from the API. Diagnostic readers only
copy under the facade mutex; socket generations are initialized under that same
mutex before startup. The control loop never blocks on the facade: every
loop-side entry takes the mutex with a zero-timeout acquire. On contention the
status poll and backflush poll serve the loop-owned cache — the last locked
status resolution (with a poll cache older than 250 ms counting as unknown, so
the effectively-off shortcut can only fail toward queueing a
server-revalidated StandBy) or the last backflush resolution with a zeroed
change count, which hides new ring edges for one poll instead of re-serving
drained ones; a cleaning admission stamps the post-admission resolution into
that cache. A contended physical-start edge decides from that same cached
backflush resolution: a busy cleaning episode refuses the edge (the barista
presses again), anything else is a normal start, and the atomic ingress fence
still retires bytes in flight; cleaning admission and wake recognition run
only under the lock. Contended temperature/power commands and cleaning
releases wait in loop-owned slots (latest wins per kind, except that a standby
rule never replaces a waiting power command, and paddle activity empties the
slot of a standby that a rule or a double flick asked for) and are applied first
at the loop's next successful acquire, which the backflush poll forces while
any is pending. Receive-path
subscription checks copy only the subscribed
flag under that mutex; traffic-rate aggregation belongs to diagnostic reads.
WS transport operations use the SDK's 10-second timeout, including initial TLS
and Upgrade. The connected SDK task normally polls input every second; a TLS
handshake or stalled frame already in progress can delay owner stop until its
transport operation returns. Failure callbacks publish authentication metadata
before signaling failure to the owner. Safe disconnect logs contain only numeric
HTTP/TLS/socket error codes; signed headers and event payloads are never logged.
A scale-worker-owned atomic connection flag qualifies the admitted-shot
transport gate. Unscaled shots do not abort API reads or fence WS ingress;
scale loss releases that gate independently of the shot's starting scale.
A lock-free disconnect generation also invalidates in-flight HTTP evidence
when a scaled-shot pause starts and ends before the cloud owner runs; deferred
HTTP observations retain held state. The WSS subscription is never paused:
pushes received during and after a shot remain evidence, and token renewal
happens over HTTP while the same socket stays subscribed.
A separate shot generation cancels queued power commands even when a complete
cycle occurs between worker turns. Queue admission captures it before checking
the shot gate; commands from earlier cycles cannot resume afterward. Scale-only
inhibition still defers those commands. Backflush admission cancels active
machine commands without canceling parallel API observation or WSS.

A discovery-owned atomic acquisition latch is published under the existing
NimBLE discovery critical section before Candidate becomes consumable. Its
callback performs atomic stores and notifications only: no task mutex, heap,
network API or wait. HTTP/webhook/NTP owners close their transports independently;
The companion route adds one producer of Micra state: the companion link calls
the service's `companion*` entry points from the HTTP or network task. Each
decodes outside the facade mutex, takes it once, and logs only after releasing
it, exactly like the socket callback; a push samples the cleaning ingress
attempt before any mutex. The socket and the companion feed publish through the
same locked bodies (`applyPushLocked`, `mergeReadLocked`) and the same fence,
and only one of them is the source: the `full` frame ends the socket's epoch in
the same locked step that installs the companion basis. While the route is
pending the cloud worker does not service the socket, so that switch never
races a reconnection; `stopWebSocket()` leaves the feed's subscription and
supervision alone once the companion is the source. Command paths read the
route through a lock-free mirror; a companion command waits on the worker's
task notification, which the result, a link loss or a cancellation sends. The
outbox notifier is called outside the mutex.

The machine's Bluetooth client (`OpenBrewByWeightLaMarzoccoBle`) belongs to the
cloud worker, which calls it and reads its state without a lock. The NimBLE
host task reaches it only through one mailbox under a spinlock: callbacks copy
what happened, tagged with the number of the attempt or request they belong
to, and notify the worker. A callback whose number has ended is ignored, so a late
event never touches a newer link. The worker applies a reading under the facade
mutex through the same fence as a cloud reading, and takes neither lock inside
the other.

Radio turns (`OpenBrewByWeightBleLease`) are a spinlock leaf, safe from any task
and from NimBLE callbacks; nothing in them waits. A firm request that finds the
radio taken stays pending for 1 s unless it is repeated, and no new yieldable
turn is granted meanwhile. A host reset cancels every turn. Returning a turn that has already passed on
has no effect.

An established Micra WSS connection stays open and subscribed through scale
acquisition.
New WSS setup and reconnection wait for acquisition, setup, BLE quiet and scale
connection gates to clear; admission is rechecked after session preparation and
before SDK init/start. A handshake already in flight can still finish.
Ready
clears acquisition, and so does the end of any attempt (failure, cancel or
user disconnect); disappearance requires five seconds of actual active scan
opportunity. A peer whose attempts fail three times in a row rests 30 s in the
negative cache, so its advertisements cannot re-arm acquisition meanwhile.
Station reassociation waits for acquisition at most 60 s after a lost link,
and a scale connection never aborts an association already started. Setup, communication quiet, shot and maintenance reasons remain
independent; stale periodic connecting snapshots cannot release acquisition.
Acquisition closes admission before updating its fence; release publishes the
new fence before opening admission, so an old callback cannot cross the release.

The integration mutex also owns the eight-entry ordered backflush handoff.
Control copies/drains it and evaluates outside the lock. The callback samples
the atomic attempt counter before taking any mutex, so lock contention cannot
retag a pre-edge frame. Tokens persist across fragments; continuity latches loss across
rapid recovery. SDK callbacks publish loss immediately without waiting for
transport destruction. Control opens on its next service, with no reconnect
grace period. An invalidation after a promotion check is handled on the next
turn; this is not a cross-task atomic actuation transaction.
Explicit account, machine or transport replacement retires the old unresolved
episode; a live attempt remains busy until control observes invalidation and
opens. Ordinary connection loss retains unresolved cleaning for reconciliation.
Socket liveness compares callback timestamps against a clock sampled after
the snapshot, preventing concurrent publication from underflowing its age.
The relay driver keeps the old task timer while replacing the independent
deadline, then replaces the task deadline and commits under its ISR-shared
lock. A racing trip or failed rearm wins. No timer operation holds the network
mutex, and promotion never writes GPIO closed.

The cloud owner retains assumed power before every live socket stop. HTTP-only
cancellation and retry interruption preserve an admitted WSS connection; shot,
network and maintenance fences still stop it. Graceful SDK CLOSED events trigger
the same bounded recovery as transport errors. Authentication recovery counts survive pauses and workspace
parking; only manual retry, account/transport changes or stable streaming reset
them. The IDF transport_ws log tag is disabled before client startup because its
write-error path prints signed Upgrade headers; application diagnostics retain
safe status/reason fields.

Owner completion telemetry certifies transport teardown, not RF or DNS
silence. An SDK resolution already submitted can finish. No resolver
replacement or global DNS-cache mutation is introduced. Webhooks resolve the
receiver through lwIP's asynchronous resolver, polled under the admission gate
and the delivery deadline, so the transport's own lookup is answered from the
cache instead of blocking the worker. They progress plain HTTP asynchronously
on the pinned IDF 6.1 transport with one connection per POST, keep one
absolute 1800-ms deadline and do not replay an ambiguously dispatched POST.
NTP closes callback acceptance before owner stop. OTA publishes its own atomic
busy gate. OTA session creation, range writes, commit and discard run in FIFO
order on the transient `ota_worker` task through ESP-IDF async requests, so
the httpd task keeps serving the Web UI stream and API reads during erase and
write. Those operations hold the OTA mutex for seconds; status readers on
httpd use `snapshot(false)`, which takes the copy published at the last state
change or written sector instead of waiting. The transient `fw_update` task
installs an online update through the same OTA mutex and session, so it and an
upload exclude each other. It runs once at a time (`onlineUpdateRunning_`),
publishes its state under `dataMux_`, and ends at its next read when a cycle
starts or someone cancels. `stopHttpServer()` refuses new
OTA jobs and waits, feeding its watchdog, until every accepted job has been
answered before `httpd_stop` frees the sessions those jobs hold; a range
write aborts at its next sector once the stop is visible. Maintenance parks
and frees the Micra workspaces without delaying
control or BLE. Settings writes resume only after image confirmation, with
the original queued dirty generations intact.
