# Scales

Finding a compatible, connectable scale pauses outbound cloud calls, webhooks
and time synchronization before Bluetooth setup begins. They resume after the
scale is ready and its quiet interval has ended. If it disappears, the controller
waits for five seconds of actual scanning without another candidate. This also
applies to machine profiles without Micra integration. Wi-Fi stays connected
and local settings remain accessible.

Which Bluetooth scale to use, the scale timer stop delay, and Bookoo-specific
volume / combined tare. Machine-level, under
**Settings → Shared settings → Scale**. How long the controller waits for the
last drips before it records the yield is under [Drip wait](drip-wait.md).

Choosing a **My scale** saves it right away, like every other setting on the
page. While a saved scale is the selected value, the dropdown carries a
**Forget** key (×) inside it, left of the arrow: the first tap arms it and a
second tap forgets the scale — it leaves the saved list with its rename, and
searching pauses for 30 s so you can turn the old scale off or turn the new
one on. A scale that is still on can be found again, unnamed. **(rename)**
is a separate action that takes effect when confirmed.

Daily defaults assume a **Bookoo** Themis Mini or Ultra. **Acaia**,
**Felicita**, **AtomHeart Eclair**, **Decent**, **DiFluid Microbalance / Ti**,
**MyScale**, **Varia AKU**, **Eureka Precisa** (named GAP), and **WeighMyBru**
are also supported through the vendored EspressoScaleBLE library. Compatibility
details:
[Scale compatibility](../../libraries/EspressoScaleBLE/README.md#scale-compatibility).

If something seems off with an Acaia, a log from one shot is enough for us to
check it; see [how to send one](#la-marzocco-connected-scale-untested).

The **La Marzocco Connected Scale** (made by Acaia; its Bluetooth name should
start with `LMZ-`) has support that nobody has tried with a real scale yet. If you
have one, [help us finish it](#la-marzocco-connected-scale-untested).

Timemore Black Mirror DUO, Timemore Dot, Acaia Umbra, and Eureka units that
advertise no GAP name are not supported.

This controller connects to scales without authenticated Bluetooth pairing. Use
weight-controlled brewing where nearby Bluetooth devices are trusted: a compatible
transmitter could send misleading weight readings. The machine still requires
a physical start, and implausible or stale readings suspend weight control.

## La Marzocco Connected Scale (untested)

This is the scale La Marzocco sells for its own brew by weight. The controller
should find it and use it like any other scale, but it has never been tried
with a real one, so stay by the machine for the first shots and be ready to
stop them yourself. The scale's own timer is the part most likely to fail; the
shot stops by weight either way.

If a La Marzocco machine or grinder is already connected to the scale, the
controller probably won't find it. Disconnect it there first.

Whether it works or not, your log can help us complete the support. The same
log helps with any Acaia scale: it records what the controller needs to show
whether your scale works as it should, so you only have to export it:

1. In **Diagnostic → Log**, open **Logging settings** and check that **Kept in
   memory** is **Info** or **Debug**.
2. Turn the scale off and on, and wait for the controller to connect.
3. Put a cup on it, tare it, and pull one shot.
4. Back in the log, set **Level** to **Info and above**, leave every subsystem
   showing, and choose **Copy**. Paste it into a text file. If you open the Web
   UI through the companion, **Export…** downloads the file for you.
5. Attach the file to a
   [new issue](https://github.com/Cheerpipe/Open-Brew-by-Weight/issues). Tell us
   the scale's Bluetooth name, whether the weight matched its display, whether
   its timer started and stopped, and which firmware it has, if you know it.

If the scale never appears, another Bluetooth app on your phone can show you its
name.

A Lunar converted to La Marzocco's firmware, or a Connected Scale whose name
starts with `LUNAR-`, connects as a regular Acaia Lunar. Weight and stop by
weight should work, but its own timer may not start. Please send us its log
too, following the same steps: the controller records the details that can
tell it apart from a regular Lunar, which we cannot do yet.

## Rename a scale

Scales broadcast names such as `BOOKOO_SC 715097`; you may still want to
distinguish two scales of the same model. Next
to the preferred scale on **Home**, on **Diagnostic → Connected scale**, and beside
**My scale** in **Settings → Scale** — where the link follows the
scale chosen in the dropdown, so you can rename any remembered scale, not
just the one that is connected — choose **(rename)** to give that scale your
own name, for example `Espresso corner scale`. Your name replaces the
broadcast name everywhere the scale is listed — Home, Diagnostic, and the
preferred-scale list in Settings — and stays with that scale across restarts.
Any remembered scale can have its own name, whether or not it is preferred.
Diagnostic shows the name of the scale connected now, or **Not connected** when
there is no connection. Home continues to show the saved preferred scale.

Bookoo Themis models identify themselves in that broadcast name, so the
scale library proposes a readable model name for you: a scale broadcasting
`BOOKOO_SC` with digits appears as **BOOKOO Themis Mini**, and one
broadcasting `BOOKOO_SC_U` with digits appears as **BOOKOO Themis Ultra**.
The proposed name appears when the scale is first detected and added to the
list, and keeps working after a restart. A name you choose always takes
precedence.

Use up to 30 plain letters (A–Z, without accents), numbers, spaces, or
hyphens. Saving with an empty text field returns to the proposed model name, or to the broadcast name when the
model is unknown. Renaming is unavailable while a shot is
running.

## Reading scale diagnostics

**Supported commands** lists the commands available for the connected,
identified Bookoo model. Both Themis models list tare, volume, start/stop/reset
timer, tare and start timer, power off, set mode and read mode. Power off needs Mini firmware 1.4.3
or Ultra firmware 4.0.0 or later, and the Ultra ignores it while charging. An
unidentified model shows that command support is unknown.

When no scale is connected, the Bluetooth symbol and its signal bars in the
header share the same faded appearance in both light and dark modes.

In **Diagnostic → Scale**, **Weight updates** shows the recent, smoothed
interval between weight readings and the corresponding rate. **Scale gaps**
counts pauses longer than 250 ms between consecutive readings while the scale
is connected and ready for weight control. The count lasts until the controller
restarts; it does not count individual missing packets or time disconnected.

**Longest gap** shows the longest of those pauses in milliseconds since
startup or its last reset. Select **(Reset)** beside it to begin a new maximum
measurement; this leaves the Scale gaps count unchanged. A value of **0 ms**
means no qualifying pause has been recorded in that measurement period.
The maximum remains visible after readings recover or the scale reconnects.
It is recorded when the next reading arrives, so it does not measure an ongoing
silence. Use it alongside Stream, Control and Reconnects when investigating
delayed readings; the duration alone does not establish the effect on a shot.

## Scale battery

Some scales report how much charge they have left: Bookoo Themis Mini and
Ultra, Felicita Arc, DiFluid Microbalance and Microbalance Ti, and Acaia scales
that connect through Acaia's newer protocol. While one of them is connected, the controller shows its battery
in a few places:

- **Header:** the Bluetooth icon gains a small upright battery after the
  signal bars, filled to the current charge. It stays quiet while the charge
  is healthy, turns amber at 15 % or less, red at 10 % or less, and blinks at
  5 % or less. Tap the icon to see the exact percentage (on a phone, with a
  bar of the charge in the same colours),
  or turn on [**Show battery percentage**](app.md) to keep the number beside it.
- **Live shot view:** the same header icons sit at the top of the view, so
  you can keep an eye on the battery during a shot.
- **Home → Equipment → Scale** and **Diagnostic → Scale** show a
  **Battery** row.
- **Home notice**, while no shot is running: at 15 % or less a reminder to
  charge the scale soon; at 10 % or less a red notice; at 5 % or less a red
  notice to charge it before your next shot. A missing scale is always
  reported first. On La Marzocco Linea Micra builds, a very low or almost
  empty battery comes before the "Micra heating up" notice, while a simple
  low-battery reminder waits until the machine is ready.

A charge reading can wobble by a point or two. The controller shows a drop
right away but waits for a rise of at least 3 points, for example after
charging, so the notices never flicker. With **Diagnostic → Log → Ring log
level** set to **Info** or **Debug**, the log records the first reading after
each connection and every further drop of 5 points.

The battery is only shown, never used: it does not change how shots start,
stop, or tare. Scales that do not report a battery, including Acaia scales on
the older protocol, simply show no battery icon, row, or notice. Battery
reporting has not yet been confirmed on every model; see
[Scale compatibility](../../libraries/EspressoScaleBLE/README.md#scale-compatibility).

## Bluetooth on/off

**Admin → BLE → Turn on Bluetooth** is the master switch for Bluetooth scales.
It is the first group on the Admin page and defaults to **on**. The switch
only takes effect when you press the group's **Save settings** button; the
arrow button beside it discards the change and restores the saved position.

- **On** (default): scales are searched for and connected exactly as always.
- **Off**: searching stops and any connected scale is disconnected within a
  moment. No new scale can connect until the switch is turned back on.

With the switch off, the controller behaves exactly as if no scale existed:
brew by weight falls back to the behavior described in
[Scale guard](no-scale-bbw.md), and reconnecting after enabling again takes
a few seconds because the controller honors the standard quiet period that
follows every scale disconnect. The setting changes nothing else — scan mode,
preferred scale, history, and every other setting keep their own values, and
turning Bluetooth back on restores normal operation without a restart.

## Scale power-off support

**Turn the scale off with the Micra**
([La Marzocco Linea Micra](linea-micra.md#turn-scale-off-when-the-machine-powers-off))
switches the connected scale off over Bluetooth, but only when the scale
itself accepts a power-off command. The explicit support list:

| Scale | Power-off over Bluetooth |
| --- | --- |
| Bookoo Themis Ultra | Yes — BooKoo's published protocol, command `0x15`, firmware 4.0.0 or later; ignored while charging |
| Bookoo Themis Mini | Yes — BooKoo's published protocol, command `0x15`, firmware 1.4.3 or later |
| Acaia (Lunar, Pearl S, Pyxis, Cinco, Proch) | No — no power-off command is documented for the Acaia protocol |
| La Marzocco Connected Scale | No |
| Felicita (Arc) | No |
| AtomHeart Eclair | No |
| Decent Scale | No |
| DiFluid Microbalance / Ti | Yes — DiFluid's published protocol, a long press of the power button; not yet confirmed on a scale |
| MyScale KP2048B | No |
| Varia AKU / Mini / Pro | No |
| Eureka Precisa | No |
| WeighMyBru | No |

Both identified Bookoo models receive the shutdown command. If a Bookoo
broadcast does not reveal the model, the controller keeps the existing generic
Bookoo behavior, so shutdown may be attempted. Other scales without power-off
support receive no shutdown command.

BooKoo does not say how older scale firmware reacts to the command. If the
scale is still connected three seconds after the shutdown — because it is
charging or its firmware predates power-off — the controller notes it in the
log, disconnects, and reconnects normally once the scale is found again; the
scale simply stays on.

For Bookoo, the controller leaves at least 100 ms between Bluetooth commands.
Once it asks the scale to shut down, it sends no more commands on that
connection. The BLE library blocks commands, reads, scanning, and reconnection
for 3,000 ms, starting before the shutdown command and restarting the full
interval as soon as the scale's disconnect is observed. The first valid
advertisement after that quiet period can reconnect normally, once the previous
connection has fully closed. If a command times out during shutdown, the
controller waits for the old connection to close before searching again; a
delayed disconnect starts a fresh three-second pause.

## Bookoo volume

**Bookoo volume** sets the Bookoo's speaker for alerts, together with the
alert output chosen under [Alerts](../alerts.md#choose-an-output):

- **1–5**: the volume used when alerts play on the scale (**Scale only** or
  **Scale first**). With **Buzzer only**, or with sound alerts off, the scale
  is kept silent so it does not beep alongside the buzzer. The Themis Ultra
  goes up to 3; a saved 4 or 5 is skipped on it with a warning in the log.
- **Off**: the scale is always kept silent.
- **Don't change**: the controller never sends a volume, so the scale keeps
  whatever you set on it or in the BooKoo app.

The controller sends the volume after the first valid weight on the first
connection of that scale in each session; reconnecting does not resend it.
Changing a setting that alters the effective volume applies it to a connected
scale right away; saving unrelated settings sends nothing.

When the chosen value does not suit the alert output, a note right below the
setting explains why — for example **Off** with **Scale only**, where no alert
would be heard, or a volume with **Buzzer only**, where the scale stays
silent anyway. The value is still saved exactly as you chose it.

Firmware updates keep what you hear today: a previously muted scale keeps its
level, and a scale that was left alone in **Buzzer only** with sound alerts on
becomes **Don't change**.

## Keep a Bookoo awake while the machine is on

A Bookoo switches itself off after the idle time set on the scale. With
**Keep the scale awake while the machine is on** turned on, the controller
restarts that countdown about every two minutes while your machine is on and
no shot or rinse is running, so the scale is ready whenever you come back.
As soon as the machine is off, or its state is no longer certain, the
controller stops and the scale's own auto-off works again. The scale's
auto-off setting itself is never changed.

The option needs a machine connection that reports whether the machine is on,
with its power monitoring turned on; without one it is unavailable and does
nothing. A machine that is only assumed to be on — for example right after a
wake command, before the machine confirms it — does not count.

If your machine connection also puts the machine in standby when the scale
switches off, keeping the scale awake means that only happens when you switch
the scale off yourself: its auto-off no longer does it while the machine is
on.

Keeping the scale awake uses more of its battery. It works with Bookoo Themis
Mini firmware 1.4.3 or later and Themis Ultra firmware 4.0.1 or later; BooKoo
does not say how older firmware reacts. If the command cannot be sent, the log
notes it once per connection and the controller tries again two minutes later.

## Keep the scale in the right mode

A Bookoo Themis only starts its timer with your shot in some of its modes. With
**Keep the scale in the right mode** on, the controller changes it for you:

| Scale | It goes to |
| --- | --- |
| Themis Ultra | **flow**, with auto off |
| Themis Mini | **timer** |

It checks your scale at these moments, and changes the mode only if it's wrong:

- When the scale connects.
- When you place a cup, once the cup is tared.
- After a shot or rinse, when the last drips are in.
- When your machine turns on, if a machine connection can tell.
- When an Ultra says that its auto mode did something.

It never changes the mode during a shot, a rinse, a backflush or a cleaning. If you
change it on the scale between placing the cup and starting, that shot runs without
the scale's timer. It still stops by weight, and the mode is fixed for the next one.

Turn the option off if you use your scale's auto or ratio mode, or if you'd rather
choose the mode yourself. The controller then never asks for the mode or changes it.

The controller doesn't insist. If your scale doesn't answer or refuses three times
in a row, it's left alone until it connects again. The same happens to an Ultra with
firmware older than 3.0.4. If you hid the flow mode in the scale's own settings, show
it again there. The Web UI log says what was found, what changed and why.

This hasn't been confirmed on a real scale yet. BooKoo publishes how to change the
mode of an Ultra. Reading the mode, and everything about the Mini, comes from other
people's projects. If something goes wrong, your scale stays connected and your shots
still stop by weight.

## Scale commands for diagnosis

The button bar at the bottom of **Diagnostic → Scale** sends one command at a
time to the connected scale, so you can check that it responds without pulling
a shot:

| Button | What the scale does |
| --- | --- |
| **Tare** | Zeroes the weight; the timer and volume stay as they are. |
| **Start timer** / **Stop timer** / **Reset timer** | Runs, pauses, or clears the scale's own timer. |
| **Tare and start** | Zeroes the weight and starts the timer in one step. |
| **Beep** | Beeps once without changing anything else. |
| **Keep awake** | Restarts the scale's own auto-off countdown, or sends the link keep-alive on scales that have no countdown to restart. |
| **Power off** | Switches the scale off; turn it on by hand to reconnect. |
| **Read mode** | Nothing. The mode it's in appears in the log. |
| **Set mode** | Changes to the mode you chose under **Scale mode**. |

Every button is always shown, but only the commands the connected scale
supports can be pressed; the rest stay greyed, and all of them do while no
scale is connected. Commands are refused while a shot or another cycle is
running. The Web UI log reports whether each command reached the scale.

A manual tare does not change your tare settings. For an isolated test, turn
off automatic tare outside a brew and late-cup retare beforehand.

### Check or change the scale's mode

To see the mode your Bookoo is in, press **Read mode** and look at the log. To
change it, choose one under **Scale mode** and press **Set mode**. The scale is
read again afterwards, so the log tells you whether it really changed. Both
buttons work only while no shot or rinse is running.

To try another mode, first turn off
[Keep the scale in the right mode](#keep-the-scale-in-the-right-mode). Otherwise the
controller changes it back at its next check. These buttons use the same commands, so
they haven't been confirmed on a real scale either.

To see exactly what the scale answers, set the level of the Web UI log to **Debug**.

**Diagnostic → Scale → Supported commands** lists the commands implemented for
the connected, identified Bookoo model in a two-column table, with command names
on the left and their hexadecimal codes on the right.
When the model is unknown or another brand is connected, the page says that
command support is unknown. The Ultra's power-off command can be ignored while
the scale is charging.

## When it applies

A usable scale is required for automatic brew-by-weight. If the scale is
missing, see [Scale guard](no-scale-bbw.md). If it drops mid-shot, see
[Scale-loss backup](../features/auto-to-manual.md). A Bluetooth link that
goes silent, because the scale moved out of range or lost power without
saying goodbye, is given up after two seconds, so the controller starts
searching for the scale again promptly while a brief radio hiccup still
leaves the link, and your tare, untouched.

## Parameters

| Setting | Default | Range / notes | Effect |
| --- | --- | --- | --- |
| **Which scale** | My scale first | Any scale / My scale first / Only my scale | **Any scale** connects whichever compatible scale appears first and never locks it. **My scale first** waits briefly for the preferred scale, then accepts another. **Only my scale** connects only to the saved preferred scale. If either selected mode has no saved scale yet, it uses the bootstrap flow below. |
| **My scale** | First detected | First detected, No preferred, or a BLE-seen scale | **First detected** is shown only while no preferred MAC is saved and **My scale first** or **Only my scale** is active. The controller scans by compatible name and adopts the first scale that completes a successful connection; advertisements and failed connections are not enough. **Any scale** instead shows **None saved** because that mode never locks a scale. The dropdown's **Forget** key removes the scale from the saved list, rename included, and pauses discovery for 30 s; the Scale preference mode stays. |
| **Scale timer stop delay (ms)** | 0 ms | 0–1000 ms | Pad after the scale timer catches up to circuit whole seconds, before `STOP_TIMER`. `0` stops in that same instant. Does not delay the local machine circuit beep. |
| **Bookoo combined command** | ON | ON / OFF | Combined tare + start-timer. Requires automatic tare at shot start. Also listed under [Tare](tare.md). |
| **Bookoo volume** | 3 | Don't change, Off, 1–5 | Bookoo/generic: set after the first valid weight on the first connection of that scale in this Open Brew by Weight session, and again when a settings change alters it. See [Bookoo volume](#bookoo-volume). |
| **Keep the scale awake while the machine is on** | OFF | ON / OFF | Bookoo only: while a machine connection reports the machine confirmed on and no shot or rinse runs, restarts the scale's own auto-off countdown so it stays on. See [Keep a Bookoo awake](#keep-a-bookoo-awake-while-the-machine-is-on). |
| **Keep the scale in the right mode** | ON | ON / OFF | Bookoo Themis only: puts the scale in the mode where its timer starts with your shot. See [Keep the scale in the right mode](#keep-the-scale-in-the-right-mode). |
| **AtomHeart Eclair** | informational | — | Uses normal tare/timer commands. No configurable volume, beep, mode, combined command, or documented command sound. In Buzzer only and Scale priority, alerts use the local buzzer; Scale only omits unsupported sounds. |

If the scale disconnects or **notifications go silent** during an automatic
extraction, weight control is suspended. Rejected brew samples (post-tare,
slew) and a stable accepted weight do not count as a lost scale. Recovery
needs three coherent samples on the current connection. Physical stop behavior depends on the selected switch/mode; applicable time
limits remain in force.

## Example

The integrated scale protocols expose weight/timer readings and firmware
command results, but no verified physical-button tare notification. Preserving
a cup at zero after such a button press is therefore not supported by the
current integration; weight alone cannot distinguish it from cup removal.
Firmware idle tare preserves the known cup reference. See [Tare](tare.md).

On a new controller, **My scale first** and **First detected** are selected.
Turn on your Bookoo: after its first successful connection, its MAC and name
replace **First detected** and are saved. From then on, the controller waits
briefly for that scale before accepting another compatible one.
Bookoo volume is not rewritten on reconnections during the same controller
session. Restarting the controller or explicitly clearing that preferred
scale opens a new first-connection session for it.

The controller also knows the Bookoo Themis power-on and power-off sounds:
with a local buzzer, it can play them when the scale connects and disconnects.
Choose this under [Alerts](../alerts.md#the-scales-own-sounds).

If no compatible scale is available, the controller stays in the bootstrap
name scan indefinitely and does not silently change the saved preference.
Choosing **My scale first** before a scale has been adopted uses the same
bootstrap; after adoption, its normal preferred-first fallback applies.
When **My scale first** is active and a scale is already saved, Home suggests
switching to **Only my scale**; its button changes this setting for you.
Saving a changed preference mode or selected scale restarts an in-progress
search with the new filter. If **Only my scale** is enabled while a
different scale is connected, that connection is closed before directed
discovery begins.

If you cancel a connection just as it completes, the controller closes that
connection before starting another search. It waits for Bluetooth to confirm
the closure; if searching remains stuck because that confirmation never
arrives, restart the controller.

If a visible scale repeatedly refuses a Bluetooth connection, the first few
attempts remain quick and later attempts spread out, up to five seconds apart.
The controller keeps trying automatically; fresh weight after a healthy
connection restores the quick initial timing. A scale that stops advertising
does not trigger blind connection attempts.

With INFO serial logging enabled, `ble tx` shows each submitted Bluetooth
command once, with its name and hexadecimal bytes. For commands, `command done`
reports the result and elapsed time; `gap_ms` shows how long it has been since
the previous command. A result with `submitted=0` means the command was not
sent. The scale address is not included.

## Replace a scale or diagnose a missing connection

Home distinguishes **No reading yet** (connected but no accepted weight yet), **Not updating**
(last weight too old), and **Disconnected**. A saved scale name or last displayed
weight does not prove the connection is usable. The first valid packet has a
5 s deadline; Bookoo disconnects after 8 s without valid packets. Automation
rejects readings older than 1 s, before that link timeout. Check
**Cup → Cup tare** for the separate placement/readiness requirements.

1. Turn off other compatible scales and close phone apps connected to the one
   you want.
2. Select the intended remembered scale (it is saved at once), or use the
   dropdown's **Forget** key for a new one. Forgetting removes the scale
   from the saved list, rename included, and pauses discovery for 30 s —
   the pause is the window to turn the old scale off, because a scale that
   is still on can be found and saved again.
3. With **Only my scale** and no saved preference, let the intended scale
   complete its first connection. Check Home for fresh weight, not just a name.
4. If discovery is slow, check **Admin → Power management → BLE scan mode**:
   factory **Balanced**, with **Aggressive** searching harder and **Relaxed**
   trading some speed for less radio time. The saved mode always decides how
   hard the search runs; [Performance boost and Idle power saving](power-management.md)
   only manage CPU and radio hardware and never change the search intensity.
   On a La Marzocco Linea Micra, the
   [machine-aware scan options](linea-micra.md#machine-aware-scale-search)
   can search harder while the machine is on and ease off while it is off.
5. If the scale is found but fails to connect three times in a row, the
   controller leaves it alone for 30 s before trying again, and keeps doing
   so until a connection works. A scale stuck like this usually needs to be
   switched off and on; meanwhile Wi-Fi, the companion and the cloud keep
   working normally.

Related: [Brew by weight](../features/brew-by-weight.md), [Tare](tare.md),
[Alerts](../alerts.md).

## Recording what the scale reports

When a scale misbehaves in a way settings cannot explain, the diagnostic page
can record a trace of everything the scale sends and every tare, cup,
touch, and first-drop decision that follows. See
[the diagnostic guide](../FAQ.md)
for how to start, stop, and download the recording, and for the option that
starts a new recording each time the scale connects. A recording runs until
you stop it or the scale switches off or stays away for 30 minutes: once its space is full, the oldest records make room for new
ones, and the page shows how much time the held records cover.

Use **Diagnostic → Scale recording** to investigate unexpected cup detection,
tare, or weight-controlled brewing. Start a capture, reproduce the behavior,
stop the capture, and download the text file. For example, start with an empty
pan, place a cup, wait for automatic tare, then lift the cup again.

The recording includes received weights and the controller's interpretation:
cup placement/removal, waiting for the pan or cup to settle, readiness for a
cup, tare requests and results, uncertain references, and related brewing
states. A successful tare command and a confirmed zero are separate events.
Waiting or blocked states include reasons where the controller knows them.

You can start while an operation is already underway. The first observation
establishes its current state; later entries record changes without repeating
unchanged states. The recording cannot recover events that happened before
you started it. Cup events describe what the controller detected from the
weight, rather than an independent measurement of the physical cup.

A busy session covers less time because weights and state changes share the
same space, so download soon after reproducing the problem. You can download
while the recording keeps running; the file's header says whether it was
still recording and how many older records it no longer holds. A recording
you stop is saved when safe and survives a restart; the saved copy keeps its
newest part. Starting another recording replaces the previous one.
