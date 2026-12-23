# EspressoScaleBLE
Native ESP-IDF NimBLE gateway for espresso scales on ESP32-S3 devices with PSRAM.

Maintained by **Felipe Urzúa** (`cheerpipe@gmail.com`) as part of
[Cheerpipe/Open-Brew-by-Weight](https://github.com/Cheerpipe/Open-Brew-by-Weight).
See [Acknowledgement](#acknowledgement) for protocol references and contributors.

## Scale Compatibility

Ratings and listed firmware versions are retained observations, not a promise
that every model was requalified on the current build. **Testing** means the
protocol is implemented but target validation remains incomplete; **Untested**
means no result is recorded for that capability. For daily setup, use
[Scales](../../docs/settings/scales.md).

| Mfr    | Model   | Submodel | Firmware | Connection Performance | Auto-Tare | Auto-Start/Stop Timer | Auto-Reset Timer | Battery |
| ------ | ------- | ------- |------- |------ | ------ |------ |------ |------ |
| Acaia  | Lunar   | USB-Micro <br>(Pre-2021) | v2.6.019 | Great | Yes | Yes | Untested | New protocol only |
| Acaia  | Lunar   | USB-C <br> (2021 version)  | v1.0.016 | Hit or Miss    | Yes | Yes | Yes | New protocol only |
| Acaia  | Pearl S | USB-Micro                  | v1.0.056 | Ok    | Yes | Yes | Yes | New protocol only |
| Acaia  | Pearl S | USB-C                      | ----     | Ok    | Yes | Yes  | Yes | New protocol only |
| Acaia  | Pyxis   | ----                       | v1.0.022 | Good  | Not Recommended (too sensitive) | Yes | Yes | New protocol only |
| La Marzocco | Connected Scale (`LMZ-…`, made by Acaia) | ---- | ---- | Untested | Untested | Untested | Untested | Untested |
| Bookoo | Themis  Mini | ----                       | v1.0.5   | Great | Yes | Yes | Yes | Testing |
| Bookoo | Themis Ultra  | ----                 | ----   | Great | Yes | Yes | Yes | Testing |
| Felicita | Arc   | ----                       | ----   | ---- | Yes | Yes | Yes | Testing |
| AtomHeart | Eclair | ----                      | v2.1.0 | Testing | Yes | Yes | Yes | No |
| Decent | Scale / EspressiScale | ----              | ----   | Testing | Yes | No | No | No |
| DiFluid | Microbalance / Ti | ----                 | ----   | Testing | Yes | No | No | Testing |
| MyScale | KP2048B | ----                      | ----   | Testing | Yes | No | No | No |
| Varia | AKU / Mini / Pro | ----                   | ----   | Testing | Yes | Yes | Yes | No |
| Eureka | Precisa (`CFS-9002`, `LSJ-001`) | named GAP only | ---- | Testing | Yes | Yes | Yes | No |
| WeighMyBru | ---- | ----                      | ----   | Testing | Yes | No | No | No |

Not supported: Timemore Black Mirror DUO, Timemore Dot, Acaia Umbra, Eureka
Precisa units that advertise no GAP name (manufacturer-data only). Weight is
always reported in grams.

Scales without timer or volume bits follow the Eclair-like firmware path:
tare if present, local buzzer for alerts, no combined tare+start.

## La Marzocco Connected Scale

**Not tested on hardware.** `src/protocols/Lmz.cpp` is independent from
`Acaia.cpp`, although the scale is an Acaia Lunar with La Marzocco firmware:
completing one can never change the other. Only an advertised name that starts
with `LMZ-` selects it, the name La Marzocco's cloud reports for this scale.
That name has not been confirmed over Bluetooth. A Lunar converted to La
Marzocco's firmware may keep its `LUNAR-` name and use the regular Acaia
protocol, and so does a preferred scale that the client reaches by its address
before it has received the name.

Frames and commands follow the
[Acaia Open Protocol 1.0](https://github.com/acaia/AcaiaSDK/blob/main/protocol/acaia-open-protocol.md),
which does not mention this scale. Beyond the regular Acaia protocol, the client:

- joins frames split across notifications, up to `SCALE_MAX_FRAME_LENGTH`;
- exchanges the ATT MTU before subscribing, and continues if it is refused;
- waits 150 ms between the identify and notification requests, and repeats both
  every second until the scale sends something;
- numbers the timer commands of each connection and keeps them 250 ms apart.
  A shot start sends reset, start and tare in that order, so its tare goes out
  that much later. The worker keeps reading weights during the pause.

Unlike the Open Protocol, which reserves it for the original Pearl, the client
sends the heartbeat, as the regular Acaia protocol does.

The link logs what a real scale has to confirm, at info level: `lmz chr` (the
characteristics it streams or takes writes on), `lmz ready` (name, MTU,
characteristic properties), `lmz rx` (the first two frames of each kind per
connection, in hexadecimal) and `lmz timer at stop` (the scale's own timer when
a shot ends: 0 means it never started, or that the scale sent no timer at all
if `age_ms` is 4294967295).

Every regular Acaia logs, at info level, what an exported log needs to judge
its support, including whether a scale on the regular `acaia` protocol runs this
firmware: nothing tells them apart yet. The lines carry the protocol id
(`acaia` or `acaia_legacy`). They are evidence, not a verdict: a normal Lunar
logs them too, and that is the baseline to compare with. Nothing else changes
for these scales; the controller's own `Scale connected` line already gives the
name, address and protocol.

- `acaia chr` (names with an Acaia prefix only: the name is the only hint before
  the protocol is chosen) and `acaia ready`, as above. A normal Lunar 2021
  offers `49535343-1e4d-…` (weight), `49535343-8841-…` (commands) and
  `49535343-4c8a-…`.
- `acaia rx`: the first two notifications of each kind, classified like LMZ
  frames but never joined, so a frame split across notifications shows as its
  pieces. Look for message type `07` (`EFDD07…`), which the regular parser
  drops. A normal Lunar 2021 sends `EFDD07070219010005012108`; bytes 7 to 9 look
  like its firmware version (`01 00 05`), an inference the protocol does not
  document, and it may not arrive on every connection. Compare also the length
  and contents of the status message, type `08`.
- `acaia weight differs`: at most once per connection, a frame whose weight the
  regular parser reads differently from the full four-byte value, or rejects
  (`regular_cg=rejected`), in hundredths of a gram, with the frame. Weights
  above 655.35 g and ounces show up here; a log without it saw none.
- `acaia timer at stop`: the scale's own timer, read from its frames the way the
  `lmz` protocol reads it, since its last start (`none`: no frame carried one,
  always the case on `acaia_legacy`), and `rejected_total`, every frame the
  parser rejected since the controller started. A timer still at 0 or `none`
  when the shot ends is the strongest behavioral hint, though a normal Lunar can
  also miss one command; a total that grows between shots means frames the
  parser does not understand.

For both protocols, a status message with the top bit of its battery byte set
(the scale's timer running, as aioacaia observed on a Lunar 2021) counts as a
kind of its own, so `rx` shows it during the shot.

La Marzocco machines appear to drive the timer with message type `26`. It is
undocumented, and Acaia warns that undocumented messages can leave a scale
needing service, so the library does not send it.

## Scale power-off command

`EspressoScaleBLE::model()` identifies a Bookoo Themis Mini or Ultra from its
advertised name only on a ready Bookoo connection. Ambiguous or nameless
connections remain `ScaleModel::Unknown`. Mini names use `BOOKOO_SC <digits>`.
Ultra names use `BOOKOO_SC_U <digits>` (the spaced `BOOKOO_SC U <digits>` form
is also recognized).

The pure helper `scaleDefaultFriendlyName()` derives the
model's display name from an advertised name, so an owner can show it before
connecting. `EspressoScaleBLE::catalog()` lists the implemented commands of an
identified model, with their wire codes as display text, and its modes.

`EspressoScaleBLE::powerOff()` sends command `0x15`
(`03 0A 15 00 00 1C`) to both Bookoo models; BooKoo documents it from Mini
firmware 1.4.3 and Ultra firmware 4.0.0, and the Ultra ignores it while
charging. BooKoo does not document how older firmware reacts, so the owner
disconnects a scale that stays connected after the shutdown. A recognized
Ultra accepts volume 0–3, while a recognized Mini accepts 0–5; invalid Ultra
levels return `ScaleCommandResult::InvalidArgument` without a write. Unknown
Bookoo models retain the generic family behavior, and other protocols retain
their existing feature sets.

DiFluid also declares `ScaleFeaturePowerOff`: `powerOff()` sends the
power-button long press (`DF DF 03 04 01 01 C7`), which DiFluid's published
protocol documents as shutdown. It is not yet confirmed on a scale.

`EspressoScaleBLE::resetAutoOff()` sends `0x25` (`03 0A 25 00 00 2C`), which
restarts the Bookoo auto-off countdown (Mini 1.4.3+, Ultra 4.0.1+). It is
declared by `ScaleFeatureAutoOffReset` and is not a link heartbeat: the
library never schedules it, so a connected scale keeps its own auto-off unless
the owner sends it. Bookoo has no link heartbeat; packet silence is its
watchdog.

The Ultra also sends automatic-mode event (`03 0D`) and powder-weight
(`03 0F`) frames. `ScaleProtocol::ignorableFrame` recognizes them by envelope
and checksum, so they are never counted as rejected packets. Only
[mode control](#scale-modes) uses the events.

Once an admitted shutdown is requested, that BLE
connection generation is closed to every later application command, even if
the scale takes time to disconnect. The three-second communication barrier is
armed immediately before this terminal write. A later GAP disconnect callback
marks the link lost before the application can observe it and restarts the full
interval after any already-admitted radio submission returns.


## Scale modes

Some scales accept a timer command only in some of their modes. A model that can
report and change its mode declares `ScaleFeatureModeControl`:

- `catalog()->modes` describes each mode by what it does, not by its number: its
  name, what its screen shows, whether it is automatic and whether it accepts
  timer commands. The owner chooses a mode by its position in that list.
- `requestMode()` asks for the current mode, and for the scale's firmware version
  the first time. `modeReport()` returns the latest answer with its sequence and
  arrival time.
- After the first request, `modeReport()` also counts what an automatic mode
  announces by itself (`automaticEvents`). `automaticBusy` says that it is timing,
  and a scale may refuse a change until that ends.
- `selectMode(mode, admission)` writes the change and never confirms it: read the
  mode again to know what the scale did. It returns `Unsupported` when no format
  is known for the scale's firmware, and `Deferred` until that version is known.

None of these calls wait, and the owner decides when to use them: the library
never reads or changes a mode by itself. Mode answers may arrive on the command
characteristic, so the client subscribes to it on the first request. If that
fails, it is logged, the answers on the weight characteristic still count, and
the link stays up. Mode frames never reach the weight queue, the silence
watchdog or the rejected-packet count.

To add modes to another scale, fill a `ScaleModelSupport` in its protocol file
and return it from the protocol's `modelSupport` hook. It holds the catalog and a
`ScaleModeControl`, which encodes the requests and parses the answers. Test its
exact bytes. The client and the application need no change.

| Bookoo command | Source | Tested on a scale |
| --- | --- | --- |
| Set mode `0x0C`, Ultra 3.2.0 or later | BooKoo's Ultra protocol | No |
| Set mode `0x0C`, older Ultra 3.x | BooKoo's Ultra protocol, without the automatic modes | No |
| Firmware version, request `0x0A` | BooKoo's Ultra protocol | No |
| Read mode `0x0F` and its reply `0x0E` | Community projects | No |
| Automatic events `0x0D` | BooKoo's Ultra protocol. Community projects for the characteristic they use | No |
| Everything about the Mini's modes | Community projects | No |

The community projects are
[Sofronio/decaid-bookoo-scale](https://github.com/Sofronio/decaid-bookoo-scale)
and [BarYamin/bookoo-lm-pi](https://github.com/BarYamin/bookoo-lm-pi).

## Scale-reported flow rate

Some scales send their own flow rate with every weight reading. A protocol
declares this with `ScaleFeatureFlowRate` and supplies `parseFlowRate`, which
reads signed grams per second from a frame that `parseWeight` accepts; host
tests require the flag and the hook to come together. The client then fills
`flowRateValid` and `flowRateGps` in `getWeightSample()`. Applications ask
`features().has(ScaleFeatureFlowRate)` instead of checking a brand. Bookoo and
DiFluid declare it; adding another scale means implementing `parseFlowRate` for
its frames and setting the flag, with no application change.

Each frame is integrity-checked once, by `parseWeight`. Protocols whose timer
rides inside the weight frame (Bookoo/generic FF11, Felicita, Eclair) declare
`ScaleFeatureTimerInWeightFrame`; the client then calls their `parseTimer`
and `parseFlowRate` only on frames `parseWeight` accepted, so those hooks
decode without repeating the checksum. Protocols with standalone timer frames
(Acaia, Varia) keep validating them in `parseTimer`.

## Scale battery level

A protocol whose scale reports its battery in frames it already sends declares
`ScaleFeatureBatteryLevel` and supplies `parseBattery`, which returns a whole
percent from 0 to 100; host tests require the flag and the hook to come
together. Brand-specific conversion stays inside the protocol file, and a raw
value outside the expected range is rejected rather than turned into a reading.
`battery()` returns the latest reading of the current connection (`valid`,
`percent`, `receivedAtMs`) and is cleared on every new connection. Enabling it
adds no command or initialization write.

Bookoo (byte 13 of the weight frame) and Felicita (byte 15, raw about 129 to
158 mapped onto 0–100 %) carry the level inside the weight frame, so the client
passes `weightFrame` and their hooks skip the checksum. New-protocol Acaia
reports it in its own event (`EF DD 0C`, event `06`, percent in the first
payload byte), which the existing notification request already subscribes;
that hook validates its own frame and checksum. DiFluid reports it in the
reply to its heartbeat, Get Device Status (`DF DF 03 05`, percent in the
second data byte), so it costs no extra write. Like a timer-only frame, a
battery-only frame is a valid packet but not a weight packet: it is never a
rejected packet and never keeps a silent weight stream alive. Legacy Acaia and
the other protocols report no battery. The offsets are not yet confirmed on
hardware, which is why the compatibility table lists them as Testing; an Acaia
scale reports its battery only when it connects through the new protocol.

## Stock tones

`ScaleProtocol::stockTones` holds a brand's own power-on and power-off sounds
as RTTTL strings (`ScaleStockTones`), or `nullptr` where they are unknown;
`stockTones()` returns them for the connected scale and nulls otherwise. The
library never parses or plays them: the firmware validates each string against
its buzzer limits and falls back to its own melody when one is missing or
invalid. To add a brand's tones, set them in its protocol file; host tests
require both pointers to be null or both to be non-empty. Only Bookoo declares
tones today, shared by the Themis Mini and Ultra.

## Requirements

Release 6.0.0 uses the native NimBLE C APIs from ESP-IDF 6.1.x. The supported
integration is the IDF component in this repository, pinned to ESP-IDF 6.1.1.
It targets ESP32-S3 n16r8 boards. Standalone Arduino Library Manager and
SAMD builds are no longer supported.

The BLE lifecycle is asynchronous and deadline-bounded. The runtime owns the
single NimBLE host, while the scale worker remains the sole owner of scale
state. Pair the library with task watchdogs and fail-open outputs; it is not a
standalone machine-safety mechanism. See the project
[concurrency model](../../docs/CONCURRENCY.md).

## Robust connection behavior

Discovery, connection, GATT resolution, subscription and writes run through a
bounded native NimBLE state machine. Every asynchronous operation is tied to a
connection generation and deadline; late callbacks cannot revive a discarded
connection. Cleanup is idempotent, eight consecutive invalid notifications
force a recoverable disconnect, and the first-valid-packet and silence limits
remain protocol-specific.

After selecting an advertised candidate, setup starts the connection as soon as
scan cancellation completes, with no additional settling delay.

Cancelling setup or closing an established connection retains one cleanup
operation until GAP confirms closure or the controller reports that the link
no longer exists. If connection success wins a cancellation race, the owner
terminates that link; callbacks never submit the termination. A shutdown write
timeout retains the same obligation while the quiet interval defers termination.
New scans and connections wait for confirmed closure and the full quiet interval
following it. A missing acknowledgement keeps reconnection blocked; rejected
termination attempts are spaced by the quiet interval. Host reset discards the
old cleanup operation so a reused handle is untouched.

Keep the facade alive while the BLE runtime is active. Destruction drains
callbacks already using the object and prevents access after destruction, but
cannot reconcile a connection success delivered after callback ownership has
been released. Dynamic destruction during connection setup is therefore not a
supported way to guarantee peer disconnection.

The client owns a fixed 3,000 ms post-disconnect communication barrier. The GAP
callback immediately blocks new admissions and invalidates old-link data. If a
radio submission was already admitted, the full quiet interval starts when
that submission returns; otherwise it starts in the callback. The same final
admission point covers writes, RSSI, scan/cancel, connect/cancel, discovery,
subscription, initialization, and termination. Blocked commands are not replayed;
pending link cleanup remains the owner's responsibility. In-memory callback
cleanup may continue, while old-link RX frames
and results are discarded. `communicationSilenced()` exposes read-only state
so an owner can avoid futile work but cannot shorten or bypass the barrier.

The owner consumes bounded queued RX evidence before deciding packet silence.
Only frames captured before the relevant deadline and still fresh when serviced
can refresh it; malformed, stale, or previous-generation frames cannot revive
the stream. First-packet timeout is 5 s; Bookoo's valid-packet timeout is 8 s.
After the first weight, timer-only frames keep neither limit open: weight
silence for the valid-packet timeout also disconnects so the link can recover.
Heartbeat intervals sit at or below 80% of the scale's keep-alive timeout, and
attempts keep that interval even after a recoverable write rejection. The
worker continues consuming fresh weights and checking packet timeouts while the
link remains up.

DiFluid frames follow DiFluid's [published Microbalance protocol](https://github.com/DiFluid/difluid-sdk-demo/blob/master/docs/protocolMicrobalance.md):
`DF DF func cmd len data… sum`, where the checksum is the byte sum of
everything before it. Both models use characteristic `AA01`, under service
`00EE` (Microbalance) or `00DD` (Ti); besides `Microbalance…`, the Ti's short
`MB Ti` / `Mb Ti` advertising name is matched, a form other open-source clients
use but not yet confirmed on hardware. The weight frame carries a signed weight,
the flow ×10 and the unit the scale shows: grams ×10 are read directly, ounces
×1000 are converted, and any other unit is dropped, so a double press of the
scale's power button cannot turn ounces into a weight jump. Setting echoes,
button events and other well-formed replies on the shared channel are valid
traffic, not rejected packets. The scale's timer is not driven: DiFluid
documents its start, stop and reset clicks as inconsistent, and the frame's
time field has no documented unit.

Bookoo weight/timer packets require the 20-byte `03 0B` envelope and XOR of the
first 19 bytes. They also carry the scale's flow rate: byte 10 is its sign,
bytes 11–12 its value ×100 (big endian), so Bookoo declares
`ScaleFeatureFlowRate`; the manufacturer does not define the sign bytes, so
the flow follows the weight's sign rule and an unknown sign byte drops only the
flow reading. Command packets use `03 0A` and XOR of the first five bytes,
including start/stop/reset and combined tare-start. Host fixtures check this
against the [manufacturer's protocol](https://github.com/BooKooCode/OpenSource/blob/main/bookoo_mini_scale/protocols.md).
These checks establish protocol conformance; the tightened parser and corrected
commands still require qualification on the actual scale hardware.

Command responses use a dedicated, statically allocated semaphore; general
worker wakeups cannot complete an ATT write. Submission resource errors and
completed ATT rejections preserve a usable link. Unknown errors, stale GATT
handles and unresolved one-second command timeouts still terminate it. Commands
with uncertain outcomes are never automatically replayed. GAP/reset causes and
teardown errors are recorded separately from command failures and survive
reconnection in `diagnostics()`. Its snapshot uses the same lock as callback
publication, so silence metadata remains coherent during disconnect. A later disconnect completing local teardown
also logs `ble teardown complete raw=... at_ms=...`, preserving its reason and
arrival time without replacing the original command failure.

Each protocol may define a minimum application-command interval. Bookoo uses
100 ms for both acknowledged and unacknowledged writes; the client services
disconnect evidence while waiting and revalidates the connection generation
at the common NimBLE admission point immediately before submission. Other
protocols keep their existing timing.
`tare()`, `tareStartTimer()`, `resetTimer()`, `startTimer()`, `stopTimer()`,
`beepWithoutStateChange()`, and `setBeepLevel()` take a `ScaleCommandAdmission`
(`nullptr` skips the owner check). Its owner-only callback runs
after spacing, outside BLE locks, and can reject a command before transmission.
For tare operations it supplies a notification capture boundary, rechecked
under the existing final radio-admission lock. A rejected callback or changed
boundary returns `ScaleCommandResult::Deferred` without sending the command.
The owner decides whether to retry a command known not to have been sent;
uncertain writes are never replayed.
The optional log bridge emits one INFO `ble tx` line for each command accepted
by NimBLE and each subscription or initialization write attempt, with its label,
response mode, and full hexadecimal payload. A separate `command done` line
records command outcomes, connection generation, inter-command gap, raw result,
and elapsed time. A locally rejected command has only `command done` with
`submitted=0`. Peer addresses are not logged.

Classified BLE failures produce one `WARNING` `ble error` line with the
operation, status domain, NimBLE raw value (decimal and hexadecimal), low-byte
code, and firmware reason. This includes connection failures, unexpected scan
and GATT failures, recoverable command rejections, RSSI read errors, and cleanup
errors; normal discovery completion is not an error. The log covers statuses
reaching this client, not every controller-internal HCI event. A command failure
may also have its existing `INFO` `command done` outcome line.

Relaxed / Balanced / Aggressive scan presets retain their 25%, 50% and 100% duty
semantics. Fixed advertisement slots and fixed GATT handle storage avoid a
heap allocation per advertisement. Protocols that permit UUID-only discovery
still match without a GAP name; Varia and Eureka continue to require one. The
production host uses the hardware-qualified external NimBLE allocator, a 4096
byte internal host-task stack, MTU 23 and conservative fixed pools.

Connections are requested with explicit link parameters: a 15-50 ms
connection interval, no slave latency and a 2000 ms supervision timeout; the
initiating scan runs at full duty, as NimBLE does by default, because it must
catch one advertisement within the connect timeout (the discovery presets do
not apply to it). Peer connection-parameter update requests are answered with
the requested interval clamped into that range and the same latency and
timeout, so a scale can shorten the interval but never stretch it or the loss
detection beyond those bounds; a link-layer request is answered through
`self_params`, an L2CAP request by clamping the struct NimBLE applies. The
supervision timeout keeps a link alive across a one-to-two second Wi-Fi
coexistence stall, so cup and tare evidence survive it, while still releasing
a silent link before NimBLE's 2.56 s default. The live interval, latency and
timeout are logged at `INFO` as `link params` after every connection and
every accepted update, with `peer_itvl_ms` naming an interval the clamp
overrode; the facade's link-params observer hands the same values to the
firmware, which keeps every overridden request in the persistent audit log as
a WARNING (`scale link interval overridden`).

Connectability follows the newest advertisement from each peer. A later
nonconnectable report cannot reuse an older connectable report, while the scan
response paired with a connectable advertisement can still complete name or
service discovery. Failed connection attempts begin with short delays, then
spread out progressively to a five-second maximum; valid weight data restores
the short initial delay.

`EspressoScaleBLE` is a single-owner object: create it, call it, and destroy it
from one task only. It is intentionally non-copyable and is not thread-safe.
Call `disconnect()` before transferring BLE ownership to another component.

Useful diagnostics are available through:

- `isScanning()`
- `lastDisconnectReason()` / `lastDisconnectReasonName()`
- `rejectedPacketCount()`
- `reconnectCount()`

Every command validates connection and protocol capability internally.
`beepWithoutStateChange()` never substitutes tare for sound and succeeds only
on Bookoo/generic scales.

The current `ScaleProtocol` contract parses weight and timer readings, plus
the scale's own flow rate when the protocol declares `ScaleFeatureFlowRate`
and its battery when it declares `ScaleFeatureBatteryLevel`;
it has no verified physical-button tare notification. Consumers must not interpret a
weight drop to zero as proof of tare: removing an untared cup can produce the
same trace. Firmware-issued tare and its known cup reference are handled by
the controller's [tare policy](../../docs/settings/tare.md).

The single worker owner can read `getWeightSample()` after
`newWeightAvailable()`: grams, notification capture time and capture sequence
are returned from the same consumed RX frame. When the connected `features()`
include `ScaleFeatureFlowRate`, `flowRateValid` and `flowRateGps` (signed g/s)
come from that frame too; otherwise `flowRateValid` is false and consumers
derive flow from the weights themselves. `notificationSequence()` reads
the latest queued notification identity to establish a command boundary;
buffered earlier frames retain their original identity/time. Sequence zero is
reserved and skipped on wrap. Native notification callbacks only copy bounded
frames into the RX ring; the bundled owner processes that ring on a 10 ms
cadence and never from an ATT command-yield path. Its final pre-tare safety
harvest runs in that post-spacing admission callback, before tare submission.
Neither write
completion nor these metadata certify unobservable physical cup motion.

Run the host lifecycle/parser suite with:

```sh
./libraries/EspressoScaleBLE/tests/run_host_tests.sh
```

The suite also executes the production NimBLE client with deterministic
platform doubles for callback ordering, worker wakeups, command errors and
invalid notifications. The portable lifecycle reducer is a separate model,
not the production client's state machine. Target scheduling and radio behavior
still require hardware qualification.
The client tests also run notification callbacks on a real thread against
power-off publication using a synchronized platform double. This TSAN coverage
is limited to that boundary. Accepted parser fixtures seed length and bit
mutations, including repaired integrity bytes, for ten known grammars; these
are parser contracts, not device captures. Legacy Acaia and MyScale framing
still need independent device evidence.

Build the bundled firmware through `./scripts/dev build`; see
[Build environment](../../docs/BUILD.md).

## Integration

This is an internal IDF component dependency, not a standalone Arduino sketch.
Build and validate the bundled application with:

```sh
./scripts/dev test ble
./scripts/dev build --hardware esp32-s3-relay-x1-speaker \
  --machine la-marzocco-linea-micra
```

For a new consumer, follow the ownership/lifecycle rules above and inspect the
existing `OpenBrewByWeightScaleWorker.cpp` scale worker. It demonstrates
host readiness, serialized commands and connection-generation handling; calling
BLE APIs from arbitrary application callbacks is not an equivalent integration.

## Espresso Machine Compatibility

Machine wiring and stop behavior belong to the host application, not this scale
library. Use the current [machine types](../../docs/HARDWARE.md#machine-types) and
[hardware guidance](../../docs/HARDWARE.md). Configure the application through
[Build](../../docs/BUILD.md) and the [settings index](../../docs/README.md#settings).

Known limits include grams-only reporting and the Pyxis auto-tare sensitivity
noted in the capability table.

## Acknowledgement
This library is maintained by Felipe Urzúa
([Cheerpipe/Open-Brew-by-Weight](https://github.com/Cheerpipe/Open-Brew-by-Weight)).

This is largely a basic port of the  [LunarGateway](https://github.com/frowin/LunarGateway/) library written for the ESP32.

In addition to some minor notes from [pyacaia](https://github.com/lucapinello/pyacaia) library written for raspberryPI.

Felicita Arc support contributions from baettigp and A-TWJ

Bookoo contributions from philgood and same31

AtomHeart Eclair protocol information from AtomHeart-Lang

Decent, DiFluid, MyScale, Varia, Eureka, and WeighMyBru protocol knowledge from
[gaggimate/esp-arduino-ble-scales](https://github.com/gaggimate/esp-arduino-ble-scales)
by [jniebuhr](https://github.com/jniebuhr) and contributors. Those protocols
were reimplemented here from that public reference; no source was copied.

La Marzocco Connected Scale, studied without copying any source:

- [acaia/AcaiaSDK](https://github.com/acaia/AcaiaSDK): Acaia's official Open
  Protocol 1.0 (frames, commands, timer counter and spacing, MTU). Its example
  frames appear in the tests; the protocol document is licensed
  [CC BY 4.0](https://github.com/acaia/AcaiaSDK/blob/main/protocol/LICENSE).
- [kaspizzo/lamarzocco](https://github.com/kaspizzo/lamarzocco): what a La
  Marzocco machine asks of its scale.
- [zweckj/pylamarzocco](https://github.com/zweckj/pylamarzocco),
  [home-assistant/core](https://github.com/home-assistant/core) and
  [pacificsky/angstrom](https://github.com/pacificsky/angstrom): the `LMZ-`
  name, the last one on a grinder.
- [jeffsf/pyDE1](https://github.com/jeffsf/pyDE1): the characteristics and the
  info message of a normal Lunar 2021, one of which is in the tests.
- [zweckj/aioacaia](https://github.com/zweckj/aioacaia): real Lunar 2021 status
  messages, one of which is in the tests.

lunar 2019 contributions from jniebuhr
