# Brew by weight

Automatic brew-by-weight (BBW) stops the shot where its weight, plus the coffee
still on its way and a small learned drip correction, meets the recipe's
**cut line**. The cut line is your target
yield while the shot is on recipe; on the Adaptive presets it rises a little
for shots that run fast and drops a little for shots that run slow, always
smoothly. See [Fast and slow shots](fast-and-slow-shots.md). It is **on by
default**.

Turn it off if you want the paddle (or switch) and the firmware 60 s cap
only. Tare and the shot timer still run; weight stop, cup protection at
start, automatic retare, Max shot time, and drip learning do not.

## When it applies

BBW runs on an automatic shot that started with a usable scale. It does not
run on a rinse, a timer-only shot (BBW off), or a manual no-scale shot.

Once the selected paddle mode permits weight stopping and the start-of-shot
protection window ends (see
[Cup protection](cup-protection.md)), two fresh scale samples at or above
`cut line − drip correction` can request a stop. A prediction from the recent
flow usually stops a moment earlier, so the coffee still in flight and the
drip land on the cut line. The drip correction is capped at 5.0 g and can be
reset to its starting value from the Web UI.

The protection window affects when BBW may stop the machine. It does not
decide whether a completed cycle appears in [shot history](shot-history.md):
recording always requires more than 12 seconds and a valid final yield over
2 g, including for manual and timer-only endings.

Automatic brew-by-weight cycles are limited by **Max shot time** and a
firmware hard cap of **60 seconds**. Timer-only (BBW off) and manual
no-scale shots skip Max shot time. In Original paddle mode, weight stop and the
operational wall are held off
while the paddle stays ON; the 60 s electrical cap remains. Momentary stop
pulses depend on machine-state confirmation: see
[Stopping and time limits](../settings/momentary.md#stopping-and-time-limits).

## Parameters

Defaults below describe factory Double; see [Presets](presets.md) for Single.
These are saved with each preset under **Settings → Presets**, except where
noted, as soon as you change them. Values that conflict with another field are
flagged in yellow right away and are saved once you fix them. How a shot stops follows the active preset: choose the
**Manual** preset to stop shots yourself every time, or switch for now from the
header (see below).

### Change how shots stop for now

Two icons sit next to the Wi‑Fi indicator at the top of every page. The scale
means shots stop by weight; it turns into a grey hand when you stop them
yourself. The shield shows your guards: green when all six are on, red when
some are off, and faded when none are on. On a wider screen the shield opens
up into the six guard icons, so you can see at a glance which one is off.
Each guard has the same icon and name here as in Settings.

Tap either icon to open the panel. On a phone it rises from the bottom of the
screen, with how shots stop and how many guards are on at the top; swipe it
down or tap outside it to close it. There you can switch between **By weight**
and **Manual**, and turn each guard on or off. These changes are temporary:
they apply to your next shots right away but are never saved to the preset or
to Settings. Picking another preset or restarting the controller always brings
back your saved values. Home Assistant shows and changes the same switches, so
both always agree. The panel can't be used during a shot, and the guards are
paused while shots stop manually.

**Duration** chooses when your changes undo themselves:

- **Next shot**: after the next shot you pull. Rinses don't count.
- **15 min**, **30 min**, or **1 h** (the default): that long after your last
  change. Every new change starts the countdown again, and everything goes back
  together.
- **No limit**: until you pick another preset or restart.

The note at the bottom of the panel tells you when your changes end, and
**Reset now** brings back the preset's settings straight away. The controller
keeps time on its own, so this works even when no browser is open. If the time
runs out during a shot, the settings change back once the shot ends. Your
Duration choice returns to **1 hour** after a restart.

Settings keeps showing your saved values. When one of them is changed for now
from the panel, an orange note appears right below it; **Use saved setting**
there undoes just that change. For Brew by weight, fast and slow shots, the note
appears while you are looking at the active preset.

| Setting | Group | Default | Range | Effect on the shot |
| --- | --- | --- | --- | --- |
| **Brew by weight** | Recipe | ON | ON / OFF | ON: stop by weight when a scale is usable. OFF: paddle, **Stop**, and the 60 s firmware cap only; the fast and slow options, the scale-loss backup, Max shot time, and the scale guard become read-only. |
| **Dose (g)** | Recipe | 18 g | 5–30 g in 0.1 g steps | Coffee in the basket. Shows your ratio; on its own it never changes the cut. |
| **Target yield (g)** | Recipe | 36 g | 10–200 g in 0.1 g steps | Drink weight in the cup, drips included. The stop leaves room for the coffee still on its way and the drip correction. |
| **Dose and yield link** | Recipe | OFF | ON / OFF | The chain button between Dose and Target yield. ON: change either one and the other follows, so your ratio stays put; the field that moved flashes. A change that would take the other field out of its range shows the usual warning and is not saved. Changing the target from Home moves only the yield, even with the link on; the link then keeps the new ratio. |
| **Ratio** | Recipe | Your dose and yield | Slider from 1:1 to 1:4 in 0.1 steps | Sets the target yield for your dose; the dose stays. Ristretto, Espresso and Lungo mark the usual ratios, with no hard edges between them. A ratio above 1:4, typed in the fields, shows as **1:4+**. Releasing the slider saves. |
| **Shot time window (s)** | Recipe | 27–36 s | See [Fast and slow shots](fast-and-slow-shots.md#settings) | Reaching the target inside the window is On recipe. |
| **Earliest weight stop (s)** | Time limits | 12 s | 3–30 s, and at least the retare window plus 3 s (7 s with the default 4 s window); see [Cup protection](cup-protection.md) | The scale cannot stop the shot before this, so tare and first drops cannot trigger it. |
| **Max shot time (s)** | Time limits | 60 s | 5–60 s | The shot always stops here, target reached or not. Ignored on timer-only and no-scale shots. Cannot exceed the hard 60 s cap. |
| **Stop time if the scale disconnects (s)** | Time limits | empty | Earliest weight stop to Max shot time | Leave empty to follow the shot's own flow once enough coffee is in the cup, and your recent shots or the middle of your window before that. See [scale-loss backup](auto-to-manual.md#choosing-the-backup-time). |
| **Drip correction (g)** | Drip compensation | 0.1 g in new presets | 0–5 g, applied with the field's **Set** key | Coffee allowed for after the stop on top of what the flow already predicts, so it can be much smaller than the drip you see, even zero. It learns from every eligible weight-stopped shot that passes its plausibility checks, shown next to a chart of what your last ten shots needed. **Set** uses a new value from the next shot and starts a quick start. |
| **Learning speed** | Drip compensation | 0.30 | 0.01–1.00, applied with the field's **Set** key | How strongly each shot moves the drip correction. It may tune itself after about 20 shots; **Set** applies a new value at once and keeps the correction. |
| **Stop after sustained weight** | Shared settings → Cup protection | ON | ON / OFF | A backup for a weight stop blocked by **Avoid accidental touch**. Fresh readings must stay above the applicable cut threshold for 1 second. Applies to every preset; takes effect on the next shot. |

**Home → Presets** shows how each recipe cuts, one line for each weight it can
stop at, for example **Before 27 s · Up to 42 g**,
**Between 27–36 s · Stops at 36 g** and **After 36 s · Down to 33 g**. A side
that is switched off stops at the target, so it joins the target's line; a
Fixed recipe shows a single line. See [Presets](presets.md). The active recipe
arrives expanded.

Fixed behavior (not separate settings):

- Direct stop: two fresh samples at the threshold after Earliest weight stop.
- Predictive stop: from the flow of the last 3 seconds, it stops when the
  weight plus the coffee still in flight will meet the cut line.
- Scale loss: weight control pauses; physical stop behavior and applicable time
  limits stay in force.
  See [scale-loss backup](auto-to-manual.md).

## Example

Double · Adaptive at 36 g, drip correction 0.1 g, shot time window 27–36 s.
A shot reaching the target inside the window stops with roughly **34.8 g** on
a Bookoo scale: the coffee the flow says is still on its way (about 1.1 g at
2 g/s) plus the 0.1 g correction bring the cup close to 36 g. A shot running early gets
a slightly higher cut line (up to 42 g), one running late a slightly lower one
(down to 33 g); see [Fast and slow shots](fast-and-slow-shots.md).

## Cutoff behavior and learning

### When touch protection delays a stop

**Stop after sustained weight** sits directly below **Avoid accidental touch**.
It only works when both options and BBW are on. If touch protection is off, the
backup keeps its saved ON/OFF selection but becomes read-only and has no effect.
Turning BBW off also makes it read-only immediately, without clearing its selection.
Turning touch protection back on restores that choice. New and reset recipes
start with the backup on; upgrading a supported earlier settings record also
turns the new option on without changing your touch-protection choice.

The normal weight stop does not wait an extra second. The backup starts counting
only when touch protection rejects weight that would otherwise allow a stop.
Fresh readings must remain above the applicable threshold for at least one second;
the weight may keep increasing. A brief spike, silence after one reading, a drop
below the threshold, a new tare or a connection interruption cannot complete that
interval. When the hand is lifted and the reading returns to the coffee's weight,
touch protection releases and normal stopping resumes immediately. While the
reading stays above the threshold, touch protection keeps holding, so a resting
hand or a cup set down mid-shot ends the shot through this backup rather than
as a normal stop. Below the threshold, a hand left on the scale for a few
seconds is eventually counted as coffee, which can end the shot early; with the
backup off, the same happens above the threshold.

The backup uses the cut line at each reading, minus the drip correction, so a
fast shot can still run to its raised cut line and a slow one stops at its
lowered line. When the cut line moves from one part to another (raised,
target, lowered) the interval restarts. Delayed scale readings count only
toward the part of the line that applied when they arrived.

A finger held on the scale can also trigger this backup. It favors ending an
uncertain shot over continuing to wait; it does not prove that the reading is
coffee. Sampling, machine response and dripping mean the final yield can still
overshoot. Under-reported weight or vibration repeatedly crossing below the
threshold may prevent this backup from firing, so the existing time limits remain.
Backup endings appear as **Scale touched** and do not train the drip correction
or the scale-loss backup's recent shots.

### One cutoff algorithm

The former **Linear regression + offset correction** mode was removed. Moving
a device from a firmware that still had it is a fresh start: the installation
uses `--erase-all`, saved recipes and shot history are not carried over, and
brew-by-weight begins from the factory EWMA defaults.

Every shot uses the smooth cut: a flow estimate `q` from a least-squares fit
over the accepted samples of the last 3 seconds (at least four samples over at
least 2 seconds, with outlying readings excluded), and the earliest stop time
`t*` where

```text
weight + q × (t* − t_sample) + q × τ + offset ≥ cut_line(t*)
```

`τ` is the scale's reporting lag plus 0.1 s for the valve (plus the stop pulse
on push-button machines). Without a usable flow (below 0.3 g/s, or not enough
samples) the shot stops by two-sample direct confirmation, and the existing time
limits always apply.

EWMA describes learning **between shots**, not live scale filtering. For
captured offset `O`, the cut line at the stop `G`, and final weight `W`, define
error `e = W-G`
and effective compensation `z = O+e`. Reject nonfinite observations and
`abs(z) > 5 g` before smoothing. Otherwise:

The next offset after an eligible shot is `clamp(O + α*e, 0, 5)`. The scale's
reporting lag and the coffee in flight are already covered by `q × τ`, so the
offset only learns what that lead does not explain. Smaller gains smooth
noise; larger gains respond faster. With `O=1.50 g`, `G=36 g`, `W=36.20 g`,
α=0.30 learns **1.56 g**, and history retains **1.50 g** for that shot.
EWMA requires the accepted post-drip measurement to remain fresh, with valid
baseline and connection provenance, following a weight cut on any part of the
cut line. Manual stops, time/safety limits, scale-loss stops, cup removal,
detected channeling, cuts made without a usable flow reading (for example right
after the scale reconnects) and excluded shots do not train it: these stops do
not measure normal cutoff error. A cup you set down after starting the shot is
not one of them: once the automatic retare has zeroed it, the shot trains like
any other.

Before an observation trains the drip correction, two plausibility checks guard it. A
physical bound comes first: with the flow measured at the stop, only so much
coffee can keep dripping afterwards, so an observation that would need the
water to keep flowing — a valve problem or a scale event, not a drip — is
discarded outright. A statistical check then compares the observation with
your recent accepted shots: one that lands far beyond their normal spread is
held instead of moving the correction. A held shot is not lost — if the next shot
lands on the same new value, both were measuring a real change (a new basket,
a different grind) and the correction moves straight to that value; if not, the odd
shot is discarded as noise. Discarded and held shots never train the correction,
never influence the automatic learning-speed choice, and never count toward a
quick start.

Four candidate gains (0.10, 0.30, 0.50, 1.00) score compensation predictions
before updating them; only observations that pass the plausibility checks
enter the scoring, so one odd shot cannot tilt the choice. After 20 eligible
EWMA observations, evaluation occurs
every five observations. A challenger needs at least 10% lower squared-error
loss in two consecutive evaluations, and at least ten observations between
switches. The first possible switch is observation 25. Ties, insufficient
evidence and excluded shots retain the gain. Selection affects future shots
and never jumps the active offset to a candidate's offset. These are provisional
engineering constants, not an empirically optimal tuning policy.

EWMA v2 accepts any current α in hundredths from 0.01 to 1.00. A custom
incumbent is scored alongside those four candidates, using the same window
and switch criteria; it is not rounded to a candidate. Observations are replayed
from each trajectory's state before the oldest retained sample, without using
future measurements. Once a candidate wins, subsequent choices use the four
fixed gains. Saving dose, grind-hint or link changes does not reset learning.

Each preset retains its own offset and learning. A restart or a power cut
loses nothing: the offset, the gain and its initial/learned provenance, a
quick start in progress, the recent shots the plausibility check and the gain
scoring compare against, and a shot held for confirmation all come back as
they were, so the next shot is judged exactly as it would have been without
the restart. Only a power cut in the second after a shot is saved can make
that preset's evidence start over, as a recipe change does. Recipe or relevant
tare/drip timing changes restart evidence without erasing the offset or gain.

In **Settings → Presets → Drip compensation** you see the drip correction in use, its
status, and a small chart of what each of your last ten shots with this preset
needed, drawn against a line for the correction in use. Shots that did not train the
correction — a moved cup, a manual stop, or a shot the plausibility checks discarded
— keep their bar but show it hatched with diagonal stripes, so you can see at
a glance what was ignored; shots without a usable weight, and ignored shots
that read below zero, show as skipped. A legend under the chart says what
each kind of bar it shows was used for: the current correction, quick start
as well, only the correction from before you last set it, or nothing. While a
quick start runs, the line above the chart stays empty after one shot; from
two on it says whether your shots still agree closely enough to quick start.
Tap a bar, or drag across the chart, to see that shot: a dot marks the bar
and a label above it shows the shot's number (the same one Shots uses), when you pulled it, how long it ran, how
much reached the cup against your target, the drip it needed against the
correction in use at the time, and how the shot counted. For a shot that
was left out it also says why, for example that the scale stopped reporting
before the drip wait ended. When something disturbed the scale during the
shot, it names what happened first: the cup was nudged or something was set
on the scale, the cup was lifted, a knock made the reading jump, a press
pushed the scale beyond its range, a press ended the shot on its safety
backup, or the scale lost its connection. The matching Web UI log line also
says how many seconds into the shot it happened. Tap anywhere else to close
it; with a keyboard, the arrow keys move between shots. The Web UI log keeps
the same reason for every shot, and a line for every change you make to the
correction: what changed, the correction and learning speed now in use, and
whether it came from this Web UI or through the companion. With
brew by weight
off the section is hidden; each field carries a **Set** key with a tick and
an **undo** key that appear inside the field, next to the − key, while your
value differs from the one in use — typing the value in use back makes both
leave on their own. **Set** applies the change; **undo** puts the value in
use back without changing anything. Both need an editable, idle
configuration with no recipe change still being saved.

- **Set** on the **Drip correction** field puts the value in use from your next shot and keeps it as the
  preset's starting point. It also starts a **quick start**, which corrects in
  full from your very next shot instead of taking the usual small steps. After
  the first shot the correction is what that shot needed, and after the second it
  is the average of the two. If the third agrees with them within 0.4 g, it
  settles on the middle one. If it doesn't, normal learning carries on from there. Only shots stopped at the target count: while the quick start
  runs, a shot that **Extend fast shots** or **Shorten slow shots** stopped still
  trains the correction a little, as usual, but is not one of the three.
  The chart colors the shots the quick start counts and marks
  where it began and where it decided. Any preset that hasn't learned from a shot
  yet starts the same way, whether you created it, restored it with its learning
  or got it with an update. If the screen doesn't show the quick start yet, it
  appears after that preset's first learning shot, which already counts. A
  correction learned with an earlier firmware stays as it is.
- **Quick start**, in the row under the chart, starts a quick start without
  changing anything else: the correction in use and the learning speed stay as they
  are, and the shots before it stop counting — for the quick start, for the
  check that holds odd shots and for the automatic choice of learning speed —
  so your next three learning shots move the correction at once, however far
  they land from the old one. Use it after a change that affects the drip,
  such as a new basket, portafilter or shower screen, or a different pressure.
  The row leaves while the quick start runs and comes back once it ends.
- **Set** on the learning-speed field applies a new α at once, restarts its
  evidence and marks it as your choice; the correction stays as it is.
- **Undo** discards a pending edit and puts the value in use back; nothing
  is sent.

For the example above, α=0.10 gives a next offset of 1.52 g, α=0.30 gives
1.56 g and α=0.60 gives 1.62 g. Higher α reacts faster but follows shot noise
more; lower α smooths more but adapts slower. The gain applies between shots,
not to live scale filtering, and can still tune itself later.

A shot still being analysed when you press either Set button cannot undo it. A future change to the firmware's
initial gain must preserve valid retained learning. Nothing here changes guard,
physical-stop, relay, watchdog or time-limit authority. No improved physical
accuracy is claimed without representative machine/scale measurements.

Related: [Fast and slow shots](fast-and-slow-shots.md),
[Cup protection](cup-protection.md), [Tare](../settings/tare.md),
[Scales](../settings/scales.md), [Scale guard](../settings/no-scale-bbw.md).
