# Firmware architecture and ownership

Use this reference when changing module boundaries. For the runtime sequence,
read [State machines](STATE_MACHINES.md); for a first code change, start with
[Contributing](../CONTRIBUTING.md).

The integration roots `src/openBrewByWeight.cpp` and `src/OpenBrewByWeightNetwork.cpp`
assemble implementation fragments in `src/control/`, `scale/`, `network/`,
`persistence/`, `diagnostics/`, and `platform/`. Fragments compile in their
owning translation unit. Shared headers carry fixed-size values, pure policy,
or explicit callback tables; each service owns its mutable state.

| Service | Owns mutable state | Accepts | Publishes |
|---|---|---|---|
| SafetyKernel | relay, safety timers, watchdog and reset history | bounded control intention | `RelaySafetySnapshot`, safety events |
| ControlOrchestrator | active session, cup/recipe policy and command arbitration | scale/machine/network messages | fixed-size control snapshots and commands |
| ScaleService | BLE central link, scale queues and radio policy | `ScaleCommand`, immutable worker policy | `ScaleEvent`, `ScaleLinkSnapshot`, RF state callback |
| SelectedMachineIntegration | concrete machine integration state; absent integrations use a no-op adapter | common lifecycle/config, physical-start disposition and optional backflush contract | normalized bounded backflush observations plus private feature status; no universal feature model |
| NetworkService | Wi-Fi/httpd/mDNS, request parsing and webhook transport | `NetworkBridgeCallbacks`, control snapshots | `WebCommand`, transport diagnostics |
| PersistenceService | NVS/partition serialization and write schedule | fixed-size records | success/failure result messages |
| DiagnosticsService | logs, counters, task/heap snapshots and exports | observational snapshots | JSON/serial evidence only |

## Dependency rules

1. SafetyKernel never includes or calls Wi-Fi, HTTP, JSON, webhook or network
   code. Its ISR path remains fixed-size, internal-memory-only and nonblocking.
2. ScaleService never references the `networkManager` singleton. Radio state
   crosses `ScaleWorkerBridgeCallbacks`, configured once before its task starts.
3. NetworkService requests control effects only through
   `NetworkBridgeCallbacks`; it cannot call machine/relay implementation APIs.
4. Persistence owns durable writes. Other services publish fixed-size requests
   and do not hold task/spin locks across flash I/O.
5. Diagnostics are observational. No diagnostic result authorizes the relay or
   mutates session state.
6. C task handles are borrowed lifecycle tokens: their owner must execute
   stop/ack/join. Other ESP/FreeRTOS handles use a unique non-allocating owner
   or an explicitly documented static lifetime.
7. Common machine-integration code exposes lifecycle hooks, physical-start
   disposition and an optional normalized backflush observation contract.
   Native protocol, authentication and provider policy remain in the selected
   module. Unsupported integrations return no permission. CMake compiles exactly
   one concrete adapter and only its private component dependencies.
8. EspressoScaleBLE knows how to talk to each scale and exposes facts and typed
   commands, declared as features. The firmware decides what to ask and when,
   from those features alone: it never sees a wire code or a mode number, and
   never branches on a brand, model or protocol. For example, `idealScaleMode()`
   picks the mode to keep from what the library says each mode does, so a new
   scale with modes needs only its protocol file.

`scripts/check_architecture.py` gates these rules and caps growth of the three
legacy concentration points. The caps are not quality targets: when a feature
would exceed one, extract it into its owning service rather than raising the
limit. Current independent host harnesses exercise SafetyKernel, OTA,
persistence, webhook policy, BLE protocol/runtime and shared resource owners
without including either monolithic integration root.
The same script rejects firmware code that names a concrete scale model or
protocol, and the project's former name anywhere in the repository; only the
README credit to the original kit keeps it.

## Wi-Fi traffic economy

Every radio exchange wakes the modem from sleep and takes airtime shared with
the BLE scale link. Any feature, endpoint, client, or protocol change that
sends or receives Wi-Fi traffic must be designed, in this order, to:

1. Minimize the number of transmissions and receptions: prefer events over
   polling, coalesce updates into one message, batch requests, and avoid
   keepalives, retries, or periodic refreshes that the requirement does not
   need.
2. Minimize the bytes per exchange: send only changed or required fields,
   keep payloads compact, and serve cacheable or compressed assets.

Apply both whenever the requirement can still be met without a functional or
technical tradeoff, such as added latency in safety- or brew-relevant
feedback, lost diagnostics, or weaker reliability. When an exception is
necessary, document the reason with the change. Modem sleep stays enabled;
these rules reduce wakeups rather than disabling power saving. The station
and SoftAP stay on HT20 channel width — each burst then leaves the other
half of the channel to the BLE scale — and the periodic gratuitous ARP
broadcast stays off; routers that age the ARP entry get an on-demand answer.

On Linea Micra builds with a companion on the La Marzocco route, the
controller's own La Marzocco traffic stops entirely: no TLS socket, no 15 s
WebSocket pings, no HTTPS reads or polling. It receives filtered state frames
and a 15 s ping over the companion link and sends only its commands and route
and hold changes; frames go out only when the service's outbox changes.

The companion's log and shot archive add no radio wakeup of their own. Plain
log events and the archive's store-epoch notice (`rs`, sent once the stores
held still for 30 s) leave with the next companion ping; the controller's
answer to that ping rides the same segment as its ACK. No synchronization
frame crosses Wi-Fi in either direction during a sync hold — a shot with a
scale, a scale connection or discovery, the BLE quiet interval, or any state
that closes the flash-write gate — and record answers are paced at 100 ms.
An unchanged store costs one small index frame per sync; a new shot about
40 KiB in one burst (two indexes, its row, its trace).

A Mahlkönig grinder ([Grind-by-Sync](MAHLKONIG_GBS.md)) is answered or
asked only while its integration is on. An E64 WS polls every 2 s; each poll
gets a precomputed answer of about 230 bytes with its request, also during a
shot, because an unanswered poll costs more airtime. Without the companion
the controller asks an E65/E80 every 15, 20 or 25 s (one TLS handshake per
request, the grinder drops kept-open connections), backs off to 60 and 120 s
while it does not answer, starts nothing during a sync hold, and asks once
right after a shot. With the companion route the controller sends or
receives nothing per poll: the companion polls the grinder, and the link
carries only `cfg.gbs` and a status frame on change.

Documented exception: the Admin page reads its own status by REST every 10
seconds while visible and owned. Live and shared state (machine, scale,
presets, command results, configuration revision) reaches every page on the
Home stream, Settings has its own standing stream, and command confirmation
waits on the Home stream; the slow poll only catches device-side changes the
Admin forms show that have no stream projection (network, OTA, webhooks),
which would otherwise need a stream of their own.

Looking for [a new version](#online-updates) opens a few short connections a day, none
while the machine is in use, and is a setting people can turn off. Progress polls every
2 seconds only while someone watches an update.

## Web UI files and caching

`scripts/gen_web_ui.js` compresses every Web UI file at build time, and the
controller serves them as constant bytes from flash: one `WEB_ASSETS` row per
file, no decompression, no templates. Translations are ordinary rows behind the
single `/i18n/*` route, so a language adds flash but no code path, route, socket,
setting or parsing. The controller never reads a catalog: no control or safety
decision can depend on a translated text.

| File | URL | Kept by the browser |
| --- | --- | --- |
| The page itself | `/`, `/settings`… | One day, checked against its ETag on reload |
| Scripts, styles, icons, languages | `/…?v=<asset tag>` | A year, as immutable; never asked for again |
| The same files under any other `?v=` | | Not kept (`no-store`) |
| Service worker | `/sw.js` | Checked on each update (`no-cache`, ETag, 304) |

The asset tag is a hash of every file's bytes, languages included. An update that
changes none of them keeps everything cached, and one that changes any gives all of
them new URLs. A language's URL names the language, so nothing depends on
`Accept-Language` or a cookie. A failed or partial answer is never kept.

What a page asks for, beyond what it would ask for in English:

| Visit | English | Another language |
| --- | --- | --- |
| First, on Home | nothing | its core file |
| First view other than Home | nothing | its views file |
| Any later visit | nothing | nothing |
| Change of language | nothing | the new language's two files, once |
| First after a Web UI update | nothing | its core file, then its views file |

The installed app keeps the language in use for offline opening, about 3 more
requests when a new version installs, and drops the old version's files with their
cache. The [companion](COMPANION_LINK.md) learns every file and its hash from the
controller's list, checks each one and keeps it under the same rules: the
controller sends each file once per version, whatever the number of screens, and
only for languages somebody uses.

## PSRAM cache before flash

Everything a person can change from the Settings and Home pages, and the shot
history with its records and curves, is read from and written to its PSRAM
cache only. Request handlers and the tasks that apply a change never read or
write flash for these values: they update the cache, and the cache's own
deferred persistence (the settings persist worker, the shot-store image
writer) decides when and what reaches flash, coalescing bursts into one write.
Reads always come from the cache, never from flash; flash is read only at boot
to fill it. This covers presets, shared settings, Bullseye, scale choice and
names, Linea Micra options and machine selection, quick settings, drip and
learning-speed sets, and every history or shot mutation. Shot curves are the
one bounded exception: the cache keeps the newest 500, filled back from the
[shot trace pool](SHOT_TRACE.md#curves-in-the-pool) after boot, and an older
curve is read from its pool record on demand, never while a shot runs.

Only some Admin operations may read or write flash directly, because they must
be durable before they take effect: Wi-Fi and access point, controller password and
Web UI access, webhooks, firmware mode, factory reset, restart, and OTA. The
onboarding brewing choice (`saveSetupBrew`) is the one non-Admin exception: it
writes the setup intent directly because the next boot applies it, with or
without a saved Wi-Fi network. A new setting belongs to the cached group
unless it has the same durability need; an exception must be documented with
the change.

## Machine integration modules

The machine profile declares an allow-listed `integration` value explicitly;
brand, model, ID and display text never select executable code. Profiles with
`integration: none` compile the no-op adapter and do not link a concrete machine
protocol component. Linea Micra builds compile its adapter, service, bounded
feature types, HTTPS cloud client and the pinned WSS/STOMP observer. Future machines may expose entirely
different feature APIs while retaining only the small lifecycle boundary needed
by boot, network-state publication, and generic physical-start disposition.

The Micra adapter owns a dedicated low-priority worker, bounded PSRAM response
workspace, and a PSRAM-only mbedTLS allocation profile so transient handshakes
do not fragment internal DRAM. It registers an installation key, signs La
Marzocco cloud requests, keeps short-lived access and refresh tokens in RAM,
lists account machines, and reads only the selected serial's dashboard. The
network service publishes STA, AP, and shot state through the common lifecycle
boundary. The worker never starts cloud work without STA, cancels it when AP
starts or STA is lost, and pauses state observations during shots.

Bluetooth stands in for the cloud on the same worker, with no task of its own.
`OpenBrewByWeightLaMarzoccoBle` is the client of one machine: the only Micra unit
that uses NimBLE, unaware of the cloud, the routes and the scale, and advanced
by `service()` without ever waiting. `LaMarzoccoRoutePolicy` is a pure decision
of which route carries the state and the commands; the service supplies the
facts and acts on the answer. Both routes publish through one state and one
observation fence, and a command keeps every permission, shot, cleaning and
expiry check whichever route carries it. The architecture check keeps NimBLE and
radio-turn names out of the service; the cloud, the routes and the scale out of
the client; and the route out of everything but the machine, the network and the
factory reset.

The scale keeps priority through radio turns (`OpenBrewByWeightBleLease`): the
NimBLE host runs one scan or connection attempt at a time, so each client takes
a turn and nobody cancels another's procedure. Scanning is yieldable and
connecting is firm, for at most 7 s. The controller never searches for the
machine: it learns the address from advertisements that the scale's own search
already receives. The Micra gives its name, with the serial, only in its scan
response, and the controller gets very few of those: 7 among 920 advertisements
in a measured search that took 221 s. Its main advertisement names its service
and needs no request, so the first machine heard that way is used at once. The
name, or the machine accepting the token, then proves the address; until then
the client keeps listening, and a name heard at another address replaces it. A
refused token also casts doubt on the address. A known address is only ever
replaced by name. The Web UI log says how the address was learned and, while the
machine is missing, how many advertisements were heard and how many came from a
La Marzocco. The last figure of `adv=` in its `NimBLE client` debug line counts
the scan responses.

During a shot or rinse with a scale the radio is the scale's alone: the client
stops listening, drops a connection that is still opening and closes an open
one. This lasts until the final weight is taken after the cut, even if the scale
is lost, so it can reconnect. The route stays on Bluetooth meanwhile and opens
its link again afterwards, with the setup network open too. Without a scale the
link stays and the state is still read. No order is sent to the machine during
any shot or rinse.

The cloud client deliberately does full TLS 1.2 handshakes. Session-ticket
resumption was shipped and reverted twice: ESP-IDF 6.1 re-applies the saved
session on every step of an asynchronous handshake, so each resumed reconnect
fails with `MBEDTLS_ERR_SSL_FEATURE_UNAVAILABLE`; a Web contract rejects
`save_client_session` until ESP-IDF fixes asynchronous resumption. TLS 1.3 stays
off: the cloud server repeats the key exchange when resuming TLS 1.3 sessions,
so it saves one round trip but almost no CPU, at a flash cost.

The Micra service also owns power-state freshness and the optimistic ON/OFF
overlay lifetime.
Its adapter returns normal, wake, backflush-candidate or cleaning-blocked
physical-start dispositions. Control consumes them before brew, rinse, guards
and scale effects; those subsystems never depend on Micra types.

Backflush uses an optional common bounded handoff of eight ordered transitions,
copied under the integration mutex and drained only by control. Opaque
continuity, episode and first-ingress attempt tokens fence discontinuities and
pre-edge frames. Micra owns native state, transport liveness and qualification;
control owns candidate/running activity without a brew session. The existing
relay driver alone promotes a live 60-second candidate to the original close
time plus 180 seconds, transactionally replacing its independent and task
deadlines. Every non-active state after confirmation, observation loss, physical
release or safety failure opens the relay. The end path appends one electrical
duration record without scale commands, shot statistics or brew events.

The settings blob carries the `LaMarzoccoPersistedSettings` record in every
profile; its connection type is explicitly WebSocket=0 and API=1. Settings
saves and resets wait for successful OTA trial confirmation, preserving the old
durable records for rollback. This admission does not gate boot readiness or
other stores.

One facade reduces HTTP and WebSocket field updates. Each admitted subscription
queues one initial dashboard cycle in the existing HTTP worker, concurrent with
push reception. Its identity, epoch, connection revision and independent field
revisions are captured at subscription; ordinary reads capture them at request
start. Both capture intent at request start; callbacks capture intent when a
fragmented message starts. Old results cannot overwrite newer push evidence or
offline/reconnect transitions. Compatible queued reads coalesce; post-command
reconciliation retains its request-time field baseline. Accepted power alone
changes its source (`api_initial`, `api`, `websocket`) and synchronization.
WebSocket power stays current during healthy silence; API mode retains its
30-second age limit. Accepted commands do not fabricate power/temperature samples.
A 60-second optimistic overlay and a separate stale suspension hold preserve
the effective power without changing the last cloud evidence timestamp; the
hold stands in for 15 minutes (`kStaleRetentionMs`), then reports unknown, and
a paddle gesture restarts it. The service publishes one resolved
`assumedPower` (ON, OFF, ON_STALE, OFF_STALE, UNKNOWN) that every consumer
switches on; see [State machines](STATE_MACHINES.md#assumed-machine-power).
The SDK callback publishes decoded updates under the facade mutex, independently
of the HTTP worker. Only the worker stops/destroys the WebSocket.
Observation pauses require both an admitted shot and a currently connected
scale. Scale loss or rinse classification releases the pause. Unscaled shots,
wake, backflush and rejected starts keep observation available. Actual-shot
command safety and relay-critical webhook/NTP admission remain independent
of the scale-qualified transport pause.

Scale discovery publishes a generic atomic inhibit before exposing an eligible
Candidate mailbox. Micra HTTP, webhooks and NTP consume it, regardless of
machine profile. Discovery releases acquisition at Ready, or after five seconds
of actual scan opportunity without a candidate. Setup, shot and the library's
three-second quiet interval remain separate gates. Local access remains active;
this is transport quiescence, not a physical RF-silence guarantee. Micra WSS is
excluded from the scale inhibit so backflush supervision survives BLE acquisition.

## BBW policy and storage

Brew-by-weight uses a single cutoff policy, the smooth cut (`corridor`): a
pure integer kernel (`OpenBrewByWeightCorridor.h`: cut line f(t), time-window
flow estimator with a MAD gate, crossing solver, verdict, channeling predicate,
arrival statistics and the scale-loss deadline) with adaptive EWMA learning of
the drip offset. The kernel holds no globals and allocates nothing; the control
task owns the per-shot `CorridorState` (≤ 512 B) and is its only writer. Shared
scale qualification, direct confirmation, control arbitration and
machine/safety authority remain outside the kernel; it never actuates hardware
or writes flash. The trend fit remains only for accidental-touch sensing. The
`replay` host test fixed the timed law, D = 5 s and the channeling floor from a
synthetic uncensored corpus, and a D = 0 oracle reproduces the captured legacy
Fast/Slow decisions. Each preset sets its Fast and Slow ramps on their own:
length D (0–25.5 s, 5 s by default) and a curve from `RAMP_CURVES`, the
regularized incomplete beta I(u; a, b) with integer a, b ≥ 2 (monotone and
flat at both ends, as the crossing bisection requires). The kernel evaluates
it exactly as floor(margin · Bernstein sum / d^(a+b−1)) in a 128-bit
multi-limb integer; the default Beta(2,2) is the original smoothstep bit for
bit, and the Web UI repeats the same law with `BigInt`.

Control owns `BbwLearningBank`: up to eight identity-keyed states, under 3,000
bytes total, with 20 observations and five trajectory anchors per preset.
Four fixed gains compete against the current gain, including a custom incumbent.
Scoring replays the retained window from its anchors and is bounded
post-finalization work, with no allocation or per-sample persistence. The cycle
and pending finalizer capture preset, algorithm/profile, full-precision offset,
actual alpha, the rate at the stop and a per-learner generation. Learning checks
the originating state; reset/delete/recreation or a conflicting update
invalidates it. Recipe changes clear evidence.
Editing reset bases alone preserves current learning and evidence.
The Settings stream publishes the active-preset identity, the drip in use and
the gain together from the existing coherent control snapshot.

Settings schema 2 stores `PersistedSettings` as a tagged encoding (see
[Settings encoding and evolution](#settings-encoding-and-evolution)). A preset
stores the recipe: target, dose (reference
only), shot time window (`fastBeforeMs`/`slowAfterMs`), fast and slow side
switches with margins relative to the target (decigrams), weight-cut delay, max
shot time, the optional fixed scale-loss stop time, drip compensation, grind
hints and its statistics epoch (`learningEpoch`, a shot-log record id, moved
only by Relearn (the `new_coffee` command), create, duplicate, the full restore (`restore_factory_values`; the recipe-only
`restore_factory_recipe` keeps the epoch, the drip in use and the adapted
learning speed) and the reset-guard-samples command). Arrival statistics also require each shot's stored window and a
target within 1 g of the preset's; the first-drop median ignores both and
falls back to the other presets' shots while the preset has none. The live
forecast of a running shot (`src/OpenBrewByWeightShotPredictor.h`) never stops a
shot while the scale is connected. It latches its last trusted arrival and the
weight it was made at, which only a tare or a new shot clears, and at a scale
loss `corridor::lossDeadline` blends the history or window time into it: the
time alone below 20 % of the target, the arrival alone from 30 %, and a shot
that never arrives held to max shot time only from 30 %. A fixed scale-loss
time bypasses the blend. The forecast reads how the preset's flow evolves as the
cup fills from the stored curves of its newest five weight cuts since the epoch
(three at least), whatever their window and without channeling
(`predictor::flowShapeOf`); below a quarter of the target, or with fewer shots,
it extrapolates the flow's own acceleration. Nothing of it is stored: the
control task derives it while idle and a shot keeps the one it started with.
The grind hint stores nothing either: each status snapshot replays the preset's
shot-log rows for its current window and target (`corridor::grindHintOf`, under
`shotStoreMutex`, on the HTTP task), deriving segments, spread, phase and the
hint lifecycle from record ids, stop details, arrival, duration and final
weight. Rows before `learningEpoch` feed only the spread estimates. A reboot or
an OTA update therefore yields the same hint, and no settings or shot-log
schema field exists for it. Cup
protection, accidental-touch, touch-stop fallback and the scale-loss backup
switch are device-level `RuntimeConfig` fields and are never overlaid from a
preset. A fresh or factory-reset bank holds six permanent factory presets (ids
1–4: Double · Adaptive, Single · Adaptive, Double · Fixed, Single · Fixed;
254: Ristretto; 255: Manual); they can be restored but not deleted. A golden schema-2 blob in the host tests
proves later firmware keeps settings across OTA. Candidate
anchors/observations and the held outlier live in control-owned RAM
(`BbwLearningBank`) and survive restarts as NVS key `bbwLearn`, saved by the
settings_persist worker from a staged copy; their generations are
session-only. Deferred persistence retains offsets, gain/provenance, and
profile through the existing dual-slot owner.
`idlePowerSavingEnabled` (tag 3, the former single power setting),
`performanceBoostEnabled` (tag 88, inherits tag 3 when a blob predates it),
`beanconquerorEndpoint` (tag 91, Off when a blob predates it),
`integrationBeanconqueror`/`integrationMahlkonig` (tags 96/97, on/off when a
blob predates them), `mahlkonigModel` and `mahlkonigPushCadenceS` (tags 98/99,
none and 20 s when a blob predates them), `cleaningReminderEnabled` (tag 103,
on when a blob predates it), `updateCheckEnabled` and `updateBetaEnabled` (tags 106/107,
on and off when a blob predates them), webhook preset
delivery, and Rinse without a scale are current explicit fields.
Presets never copy the global power settings.
`touchStopFallbackEnabled` is a device-level runtime field, defaulting to true. Revisions and
dual-slot ownership remain unchanged.
The shot log is the authority for a completed shot: confirmed, non-rinse,
strictly more than 12,000 ms of brewing and a finite settled yield strictly
above 2 g. The fixed recording threshold does not alter the configurable BBW
protection window or actuation. Home and the integration snapshot resolve the
newest eligible log record by ID under `shotStoreMutex`; the curve and
rating use that same ID. Deleting the newest record advances Home to the next
eligible row, and clearing the log empties the idle card. The in-progress card
continues to use the live control snapshot. The legacy `LastShotStore` blob
remains in the binary layout for internal completed-cycle diagnostics, but its
separate good-shot field is not a public shot authority. An erase-all install
starts both histories empty; no upgrade migration is required.

History schema 0 keeps the current fixed records and entries. In shot-log
records the side-flags byte (bits 0–1 fast/slow side on, 2–4 rating) uses bits 5–7 to encode
profile (0 unknown, 1 pre-selector regression with unknown version, 2 regression v1,
3 adaptive EWMA v1, 4 EWMA v2, 5 smooth cut v1). Alpha is 0 unknown or 1–100 hundredths;
extension bits 2–4 hold its low three bits, cut-type bits 4–7 its high four.
Extension bits 5–6 encode learning application (0 unknown,
1 skipped, 2 applied). Guard, rating, extension and weight-source meanings are
preserved in the current layout. Shot-type bits 2–7 and cut-type
bits 2–3 hold the captured preset ID (low six/high two bits); type/cut readers
mask the low two bits. Preset/BBW writers preserve each other's bit fields.
Any non-v1 history store is discarded instead of decoded. The ID follows
existing preset allocation, while the stored name is historical data rather
than a lookup through the current preset bank.
Stats values are derived under the store mutex from shot records in RAM;
no aggregate is persisted. The read visits at most 100 ring entries and copies
at most ten records for general metrics. BBW error has its own ten-cut window
across the same ring, counting every weight cut (target, raised or lowered
segment) and measuring each against its stored cut line.
Available flow is counted separately within the general window.

The stats shot log and the independent activation history are owned by one
RAM data layer (`ActivationStores`) whose every access runs under the single
`shotStoreMutex`, as does the PSRAM curve cache beside it. Control and HTTP
mutate only RAM and advance a generation; each change also moves the store's
own generation once, so the epoch a client follows moves with the change and
not again when it is saved. Control housekeeping dispatches the core-0
persistence worker, which copies the two logs into its image a slice per hold
of that mutex, starting over when a change comes in between (clean stores are
skipped); curves never ride it: each reaches flash in its shot's pool
record. The worker performs
flash I/O without the store mutex. Control acknowledges completion and clears
live dirtiness only when the completion generation still matches.
Acknowledgement carries the image's
flash progress back to each live store even when newer RAM edits remain dirty,
so the next snapshot advances from the committed physical state. ShotLog and
History keep their two-slot generations. The manual scale
profiler follows the same deferred pattern: the health worker owns one
PSRAM capture of raw decoded weights plus correlated firmware decisions, and
the persistence worker commits a user-stopped trace to a dedicated flash
partition with the validity-bearing header written last. The capture is a
512 KiB ring of 16,384 records that overwrites its oldest record, so it ends
only on request, when an opt-in automatic session replaces it, or when its
scale switches off or stays away for 30 minutes outside a brew cycle; the health
worker decides that once per scale connection from the link snapshot
(restart after the scale's own power-off or a 30-minute gap, continue across
a lost link, never during a brew cycle) and a superseded session is never
saved. The unchanged 256 KiB flash payload keeps the newest 8,192 records in
time order. The network task may download a running capture: it freezes a
window that leaves the writer 1,024 slots of headroom, orders it outside the
capture lock from keys copied in short lock holds, and ends the stream if the
writer overtakes an unsent record. Persistence state remains separate from
capture occupancy. Existing record/header fields extend timestamps without
changing the 32-byte record size or partition layout; see the
[diagnostic API](INTEGRATION_API.md#post-apiv1diagnosticscale-profile). Independently
of that manual capture, every brew cycle started with a scale records a
compact [shot trace](SHOT_TRACE.md) of the controller's decisions in PSRAM
no-init memory; a shot cut short by a panic, watchdog or software restart is
recovered at boot as an interrupted trace linked to the crashed boot. The
persistence worker saves one record per stored shot, its curve with its
trace, to a log-structured flash pool over `reserved` and `shotcurve` on its
idle passes while no shot runs, recovering the pool and loading the curve
cache back on its first pass; clear all lands in the pool before the shot
log, and factory reset clears and verifies it. The Web UI reads a shot's
trace from its record on demand (its view and the diagnostics export) and the
Diagnostic Shot storage section on demand; both answer busy while a shot
runs, and nothing reads them on a timer.
A save erases the inactive slot's
first sector, so from then on only the active slot is valid, then compares each
later sector the store occupies and rewrites the ones that differ, one 4 KiB
erase or one 1 KiB staged chunk at a time, and writes the validity-bearing
header last; a power cut at any step leaves the active slot in charge. A stored
shot rewrites about 4 of the shot log's 33 sectors until the log is full; from
then on the oldest-first layout moves every record and rewrites them all. The
worker rechecks the current
machine and scale gates between steps. The shot log's whole 132,104-byte store of 1,000 records and the
16,104-byte activation-history store live in PSRAM and move to and from their
slots in 1 KiB chunks staged through the small internal flash-I/O scratch only
while that owner holds the flash lock. Each keeps two slots in its own data
partition — 2×504 KiB for `shotlog` (room for 1,000 records of up to 516 bytes), 2×16 KiB for `history` — with generation
and checksum selection preserving the atomic whole-store update; a failed
write never erases the last-good slot. Writes remain deferred until the shot
has ended. The shot log uses schema 2 in its dedicated partition (132-byte records, each
a self-contained snapshot of the cut parameters in force: target, window,
side switches, margins, delay, max shot time, each side's ramp length and
curve (a 124-byte record widens to one ramp length for both sides and
smoothstep), plus the cut
line at the stop, arrival time, packed verdict byte, the machine integration's
target temperature, the preset's dose, the shot's brew ratio and its good-shot
number, which a 128-byte store assigns to its good records oldest first when
it widens, carrying its deletion marks along); any other
schema is discarded and the shot history starts empty. Within schema 2,
records grow only by appending fields: the header stores the record size, and
an image with longer records widens a store of shorter ones on load (appended
fields read as zero, so zero must mean "missing" for them unless the widening
sets an explicit default). History and the statistics replayed from it
therefore survive an OTA update that grows the record. The reverse is not
supported: an earlier image discards a store written with longer records.
Each slot leaves room for 516-byte records at 1,000 records, but every save
rewrites the whole store (33 sector erases and 132 KB at today's 132-byte
records), so the per-shot write cost grows with the record size. The boot
ID lives in its own small NVS key, so a boot never rewrites the shot log.

On n16r8, ESP-IDF writes one ELF core dump to a 640 KiB capture partition
after a panic. Once the relay is open and the durable boot ID has been saved,
boot code validates that image and promotes it into one of two 704 KiB slots
in the crash-history partition. Each slot commits a checksum-protected metadata
sector last, after the dump copy and SHA-256 verification. Later boots list
records by that metadata checksum alone; the dump digest is re-verified, chunk
by chunk under the flash lock, when a download is requested, and a record whose
dump no longer matches is dropped from the list then. The copy replaces
the oldest valid slot only when both slots are occupied; interruption before
commit leaves the capture available for retry. The capture's first sector is
erased only after commit, so a reboot between those operations is recognized
by the boot ID and dump digest. HTTP download reads bounded chunks under the
shared flash lock and releases the lock before sending each chunk. The raw
archive requires Admin unlock because task stacks may contain secrets.

Shot curves use schema 3: delta-encoded observations (its
extension event marks the cut line leaving the target) plus per-observation
break and held bitmaps. Each point is one time byte and one weight byte
relative to the previous point; a step outside one byte stores a marker
(`0xFF` time, `0x80` weight) and the little-endian absolute value. The
observations stay in this one stream end to end: capture appends to it,
the PSRAM cache, the pool's curve section and the Web UI curve JSON carry it
unchanged, and only the browser decodes it. Each accepted extraction or drip weight, and each reading the accidental-touch
classifier held, is paired with its relative reception time in milliseconds;
repeated weights and equal timestamps remain observations. Held readings are
flagged, never control weight, and never start a segment. The 1201-observation capacity covers a 60 s
shot with observations at least 50 ms apart. That spacing is a capacity
assumption, not a grid or rate limiter. Known rejected observations, reference
changes and link discontinuities mark the next accepted observation as a new
segment. Overflow preserves the prefix, marks it incomplete and leaves control
and scalar history running.

The 5608-byte RAM record (header, the stream reserved for the valid-record
worst case of 5274 bytes, and both bitmaps) and the 2,804,012-byte cache of
the newest 500 curves live in PSRAM; copies move only the used stream and
bitmap bytes. Curve events also preserve elapsed milliseconds in 16-bit
fields, with `UINT16_MAX` reserved for unavailable values.
Curve JSON keeps the seconds-based `dropS`, `extendedS`, `atmS`, `atmClearedS`
and `endS` fields with three decimal places; scalar shot metrics retain their
existing precision and meaning.
On flash a curve is the curve section of its shot's
[pool record](SHOT_TRACE.md#record) (22 to 5,598 bytes), written with the
shot's trace once the shot is over; the legacy store of fixed 8 KiB blocks in
`shotcurve` is retired, and the pool's ring now covers that partition except
its two legacy epoch sectors. Deleting a shot drops its summary and cached
curve; its record is reclaimed when the ring recycles its sector. A clear or
factory reset clears the pool, so a reused shot ID never reaches an older
curve, and the record identity (shot ID, boot ID, end time) protects the rest.

Capture performs no flash I/O. After cutoff, control appends valid same-connection
drip observations to the pending curve until finalization or cup discontinuity.
The existing 1201-reading/60-second bounds include this tail; overflow retains
the captured prefix and sets `wTruncated`. Rejected readings, reference changes
and link discontinuities retain segment breaks. The cutoff event keeps its
original time; accepted post-drip yield updates its separate weight annotation.
Curve JSON exposes the points as the base64 delta stream `wD` (a fragment
also names the point it continues in `wRef`), segment-start indices in
`wBreakBefore`, held-reading indices in `wHeld`, and `wTruncated`. Weight
and flow consumers use actual
times; event annotations never become observed samples. The Web weight chart
draws post-cutoff observations dashed without fill and uses a fixed-size hollow
marker only when the complete tail's last observation matches settled yield.
Flow applies the same supported-window estimator to extraction and drip readings;
CSV includes both. Its faint, unfilled dashed continuation starts at cutoff,
with a visual-only interpolated boundary when continuous support exists.
Post-cutoff endpoint estimates with midpoints before cutoff do not alter the
earlier solid trace. Extraction Max flow excludes post-cutoff endpoints, while
the plot range includes drip rates. Scalar shot metrics,
independent Stats eligibility windows, sorting and exact-ID joins remain owned
by ShotLog. This firmware is installed over USB with `--erase-all`; OTA
updates remain supported from then on.

Decoding checks the supplied length before reading record CRCs and copies only
that validated length; compact inputs do not require a full-store allocation.
Profile rules are immutable: changing prediction, gain candidates or eligibility
requires versioned compatibility, not relabeling historical data. Numeric and
user contracts are in [BBW](features/brew-by-weight.md#cutoff-behavior-and-learning)
and [shot history](features/shot-history.md).

## Online updates

`OpenBrewByWeightOnlineUpdate.h` decides what may be installed and
`network/OpenBrewByWeightOnlineUpdate.inc` connects it to the controller. They only
replace where the image comes from. The OTA service writes, verifies and selects it as
it does an uploaded file, and first-boot confirmation, rollback and recovery don't know
the difference.

- **What it reads.** `online-update.json` of GitHub's latest release, over HTTPS with
  ESP-IDF's certificate bundle. With betas on, it also reads the tags of the 3 newest
  releases, from the repository's Atom feed, and the file of the highest one. [Releases](RELEASE.md#online-updatejson)
  describes the file.
- **Where from.** Only `https`, and only the repository compiled into
  `FW_UPDATE_REPOSITORY` and GitHub's own storage. `./scripts/dev release` sets the
  repository. Any other build has none and reports `supported: false`.
- **What it accepts.** One build with this board's architecture and both compatibility
  ids, newer than the running version. The UNTESTED mark, the file's name and the notes
  don't take part. The OTA service then checks the whole file's SHA-256, the image's own checks and
  its identity, and the staged image digest must match the published one before commit.
  There's no signature: whoever can publish in the repository can publish a version.
- **When.** 2 minutes after starting and then every night at a random moment between 2
  and 3 AM in the controller's timezone, or UTC without one, retrying a failure once
  after an hour. The check after starting covers a controller that's off at night.
  Nothing is checked until the clock is set. After a crash the first check waits a day,
  so a fault here can't cause a restart loop. It waits while a shot, a rinse, a cleaning
  or the drip delay runs, a scale connects, or an update awaits confirmation. A check or install someone asks for
  gives a scale that's connecting up to 15 seconds to finish.
- **Connections.** GitHub redirects each download to its storage. The task keeps one
  connection to `github.com` and another to the storage, so each site verifies its
  certificates once per check or install. Before reusing one it reads what's left of the
  previous answer. If GitHub closed it, or it doesn't answer in 5 seconds, the task
  connects again. The one to `github.com` closes when the image starts to arrive, because
  that takes minutes.
- **Task.** The transient `fw_update` task exists only while it checks or installs. Its
  buffers live in PSRAM. Moving the paddle or pressing the button cancels it, and the task
  ends when its current step does. `github.com` uses ECDSA P-384 certificates, which this
  chip verifies in software, for seconds and without a pause. The task therefore runs at
  idle priority, so core 0's idle task still feeds its watchdog, and at 160 MHz whatever
  the power settings, except during a shot. It only uses `github.com` and its storage,
  because `api.github.com` hangs up on a handshake that takes about 10 seconds.
- **Interruptions.** A dropped connection resumes with a `Range` request from the last
  verified offset, up to 5 times without progress. When GitHub doesn't answer, or answers
  429 or 5xx, it waits 10 seconds before the next try. Any other unexpected answer ends
  the download. Nothing resumes after a restart.
- **Log.** Every line in the Web UI log starts with `Online update:`. INFO has the start
  with the running version, each quarter of the download, the result and when the next
  check is. A warning gives the cause of each failure, such as GitHub's answer or the OTA
  service's own result, because the error on screen covers several causes. DEBUG has each
  request, its answer, its size, its times and the CPU speed, and the memory at the end.
  The storage's address is never logged, because it carries a signature.
- **State.** Offers and errors live in RAM. Only `updateCheckEnabled` and
  `updateBetaEnabled` are saved. A version this controller already rolled back from
  isn't announced on Home.

`GET /api/v1/updates` reports it and `POST` accepts `check`, `cancel` and `install` with
the exact version the person saw; `install` and `cancel` need the
Admin unlock or the controller password.

## Live settings notifications

The global `timezoneId` is an IANA region/city string in the settings
blob. Network validates it against the firmware's generated tzdata2026d
catalog; control owns the effective setting and first-auto provenance; the
existing persistence worker saves both in the same settings generation.
The `timezoneAutomatic` preference occupies former runtime padding at byte 6,
preserving the remaining layout. Saved zones and their provenance survive
same-schema OTA updates.
Automatic time zone defaults to on for new records.
Flash persistence publishes `timezoneInitialized` only after loading a valid
saved zone or verifying a settings write containing one; factory reset clears
it. Until then, a zone-only browser initialization is permitted without Admin.
Once initialized, zone-only browser updates require saved automatic mode.
Other date/time patches, including mode changes, still require Admin. Control
rechecks the revision and automatic-update eligibility before applying commands;
the existing worker retries persistence failures without repeated UI writes.
`src/OpenBrewByWeightTimeZoneData.h` is an immutable flash table of 597 supported
IDs and 4,341 transitions, deduplicated into 67 schedules for UTC instants in
2025–2099. `scripts/generate_timezones.py` regenerates it from the pinned
upstream archive without runtime allocation or a global C library `TZ` state.
There is no mutable catalog copy or per-request allocation. On n16r8, the
existing PSRAM XIP profile places this read-only data in PSRAM at startup;
other profiles keep their configured read-only mapping. The API exposes the current
zone and the offset resolved at the current UTC instant separately. Without a
configured/resolvable zone, UTC offset zero is the explicit fallback.

The control task captures UTC and its resolved offset when a cycle ends.
Pending shot finalization keeps that pair in RAM through drip delay; the shot
and activation stores retain their existing UTC/local/offset representation
without a storage migration. NTP continues to own UTC synchronization and
does not change the monotonic control timers. The Web preview resolves a draft
zone without saving it; a browser UTC estimate is used only for preview when
the controller clock is unavailable.

First-auto provenance reads UTC once under the wall-clock owner's lock so
its timestamp and quality cannot disagree during an NTP state transition.
Configuration and preset saves are patches: the Web UI sends only the fields
that changed, and the firmware merges them into the saved configuration or
the stored preset recipe, validates the merged result as a whole, and
persists it. A preset save that omits a recipe field keeps its stored value;
a full recipe is still accepted.
Configuration and preset saves are acknowledged by their request ID and
result, together with the resulting revision; unrelated revision changes do
not acknowledge a pending command. Applied settings may still await the
existing asynchronous persistence worker.

Live settings commit publishes the new runtime snapshot, then dispatches a
fixed, allocation-free table of subscriptions on the control task. Each owner
provides its own old/new value predicate and callback; the settings dispatcher
knows neither the effect nor its destination. One callback runs at most once per
commit even when several of its input fields change. The NTP subscription
publishes the new network snapshot and its change generation under the same
data lock; the network task performs the rearm. Other settings commits still
publish the network snapshot without rearming NTP. Cup-placement and idle-tare
evidence likewise use separate RAM generations. Boot initialization and a
scale's initial connection retain their
own policy application paths. Persistence and status publication are independent
of these operational triggers. No callbacks run from an ISR or across a flash
write, and the OTA update path remains available.

## Settings encoding and evolution

Settings schema 2 (`OpenBrewByWeightSettingsCodec.h`) stores the settings as
groups of tagged fields: a header (magic, schema, body length, storage
revision), the body and a CRC-32. Each group (runtime, bullseye, device and
network, one per preset, preset bank, one per scale-history entry, webhook,
Linea Micra) holds `tag, length, value` fields with LEB128 tags and lengths.
Every persisted struct member has one table row; `static_assert` checks that
each table covers its struct apart from padding, so a member added without a
row fails the build. Encoding is canonical (table order, every field, text at
its real length), and a save verifies the read-back length, revision and CRC.

Loading starts from the struct defaults. Unknown groups and fields are
skipped, so earlier firmware reads a later blob; a missing field keeps its
default, so later firmware reads an earlier blob. Integers convert between
widths while the value fits. A malformed value (bad length, out of range,
unterminated text) keeps its default and makes the load a repair, logged as
`CONFIG_REJECTED` in the Web UI log like a section repair. A blob that does not
frame, fails its CRC, or belongs to another schema epoch never loads.

Rules for every later change:

- a released tag keeps its meaning forever and is never reused; a retired tag
  is listed in the codec header;
- a member whose type or meaning changes gets a new tag;
- the encoded worst case stays within `PERSISTED_SETTINGS_NVS_BUDGET`
  (4,096 B, never reduced), so earlier firmware can always read a later blob;
- `CONFIG_SCHEMA_VERSION` changes only for a change the tags cannot express,
  together with a load path that converts the previous epoch.

The other persisted records (flash stores and the remaining NVS records) keep
fixed layouts guarded by `static_assert` size checks; a layout change there
needs a versioned load path or discards that record.

## Residual qualification

`autoTareOutsideBrew` remains a global machine setting rather than part of the
per-shot/preset recipe snapshot. No records from earlier schemas are converted
at boot. The optional idle accessory retare uses spare bit 6 of
the already-packed `noScaleBbwMode` byte. New and factory-reset records default
on; existing saved records retain their stored bit, including OFF. The bit is
preserved when the no-scale mode changes.

Idle tare arbitration lives in `control/OpenBrewByWeightCycleRuntime.inc`, reusing
the cup FSM's PLACED event and ScaleService's TARE_ONLY transport. Worker
request lifetime and control-owned cup provenance remain separate; see
[scale commands](STATE_MACHINES.md#scale-commands-scalecommandtype--outbound).

Source boundaries do not prove real FreeRTOS interleavings or interrupt
latency. Release evidence must still include the target trace and HIL runs in
`SCHEDULABILITY.md` and `P2_RESOURCE_BUDGETS.md`.
