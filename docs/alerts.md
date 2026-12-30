# Alerts

Sounds and the optional onboard LED that tell you what the controller is
doing: tare, first drops, paddle left ON, scale disconnected or connected,
extended-shot pulses, a machine ready for its cleaning backflush, and the
steps of a guided cleaning.

First-drop sound plays at most once per shot. A confirmed late-cup retare can
clear an earlier first-drop record, but cannot recall a sound already played.
A replacement first drop updates the shot data without another first-drop cue.

This page covers both the feature and the **Settings → Shared settings → Alerts** group. All of
these settings are **machine-level** (not per-preset).

## When it applies

**Sound alerts** is the master switch (default ON). Off silences operational
alerts on both the local buzzer and the scale; the individual switches keep
their positions.

Most sounds follow their event: tare/start/stop, first drop, paddle reminder,
completion extra, and scale-loss / no-scale / scale-link alerts follow **Play alerts on** when a
local buzzer is compiled in (hardware builds with a speaker; passive piezo
with RTTTL). `-DOPEN_BREW_BY_WEIGHT_ENABLE_BUZZER=0` omits the local buzzer. Channel selection is independent
of that flag, **except shot start and
stop**: those two cues always play on the local buzzer at the machine circuit relay
edge (close = start, open = stop), including auto, manual, and rinse.
They never wait for Bluetooth or for the scale timer to start or stop.

During a shot, the Home shot card shows a **scale touched** capsule while the
platform reads a sustained unexpected load, such as a finger resting on it.
It is visual only: it makes no sound and stops nothing by itself. Weight
stops wait for the load to make sense again; see
[BBW](features/brew-by-weight.md#when-touch-protection-delays-a-stop).

A **Scale touched** ending uses the same completion cue as other automatic
stops, subject to **Sound alerts** and the available sound output.

[Guided cleaning](features/guided-cleaning.md) plays its own three sounds on
the local buzzer. A short triple call means it needs you, and a rising tune means
it has finished. A falling tune plays when it ends from the machine (the exit
gesture) or after a long wait. They have no switch of their
own: they follow **Sound alerts**, and stay silent when Play alerts on is Scale
only. You hear the same falling tune when a second flick of the paddle turns a
[Quick rinse](settings/quick-rinse.md#rinse-and-turn-the-machine-off) into a rinse
that also turns the machine off.

A recognized Linea Micra standby wake is relay-only and intentionally silent:
it does not play shot start/stop, missing-scale, or missing-cup cues. See
[Linea Micra](settings/linea-micra.md#recognize-paddle-wake-gestures).

If the local tare cue is sounding or waiting when the machine circuit starts,
the shot-start cue cuts it off and plays immediately. A sound that the scale
itself has already started as command feedback cannot be recalled over
Bluetooth, so that scale sound may finish while the local shot-start cue begins.

Without buzzer support, Play alerts on and the local-only switches are hidden.
The default channel is then **Scale only**.

Start/stop cues are local feedback, not independent proof that water flow
changed. On momentary machines, check the actual group and its state feedback.

## Parameters

| Setting | Default | Range / notes | Effect |
| --- | --- | --- | --- |
| **Sound alerts** | ON | ON / OFF | Master switch in **Settings → Shared settings → Alerts**. |
| **Play alerts on** | **Buzzer only** with a local buzzer; **Scale only** without | Buzzer only / Scale only / Scale first | Where most alerts play. **Buzzer only**: all sound on the local buzzer. **Scale only**: scale path; scale-incapable local cues are muted. **Scale first**: scale when connected/able, else buzzer; never both for one event. Shot **start** and **stop** always use the local buzzer at machine circuit when a buzzer is compiled in. Shown only with buzzer support. |
| **Scale connected** | ON (Buzzer only or Scale first) | ON / OFF | Rising RTTTL when a scale connects or reconnects. Always the local buzzer. |
| **Use the scale's own power-on tone** | ON | ON / OFF | Plays the scale's own power-on sound instead of the controller's rising tone. Only scales whose sounds are known (today Bookoo Themis Mini and Ultra); other scales keep the controller's tone. Available only while **Scale connected** is on and Play alerts on is not Scale only. |
| **Scale disconnected** | (buzzer builds) | ON / OFF | Descending RTTTL on the local buzzer when the scale disconnects (idle or during a shot). Hidden / disabled when Play alerts on is Scale only. |
| **Use the scale's own power-off tone** | ON | ON / OFF | Plays the scale's own power-off sound instead of the controller's descending tone. Only scales whose sounds are known (today Bookoo Themis Mini and Ultra); other scales keep the controller's tone. Available only while **Scale disconnected** is on and Play alerts on is not Scale only. |
| **Manual without scale (BBW on)** | (buzzer builds) | ON / OFF | Warns on the local buzzer that Brew by weight cannot start normally because the scale is missing, including the first blocked attempt. See [Scale guard](settings/no-scale-bbw.md). |
| **First drops** | ON | ON / OFF | One beep on first coffee drops during an automatic shot. Ignored when brew by weight is off. |
| **Fast-shot beeps** | Fast | Disabled / Slow / Medium / Fast / Rapid | Local-buzzer pulses from the moment a fast shot would have stopped at the target but keeps going for its extra yield. Disabled when Play alerts on is Scale only. |
| **Slow-shot beeps** | Fast | Same rates | Pulses from the moment a shot runs past your shot time window without having stopped. |
| **Shot finished by backup time** | (buzzer builds) | ON / OFF | Distinct RTTTL on the local buzzer when the [scale-loss backup](features/auto-to-manual.md) finishes a shot by time after the scale dropped. Disabled when Play alerts on is Scale only. |
| **Bullseye melody** | OFF | ON / OFF; Buzzer only | Plays the saved custom RTTTL tune once when a shot stopped by weight **On recipe** settles at exactly its target weight. Important alerts, such as a lost scale, interrupt the melody so you never miss them. The text is retained when disabled. |
| **Custom RTTTL** | empty | Up to 500 ASCII characters / 250 notes | Editable once Bullseye melody is on; otherwise it stays visible and read-only. Bullseye melody and its tune are saved together: switching it on saves nothing until you paste a tune, and a valid tune then saves both by itself. A tune that isn't valid RTTTL is marked and neither is saved. |
| **Backflush ready** | ON | ON / OFF; La Marzocco machines | A short call on the local buzzer when the controller learns that your machine is set up for an automatic cleaning backflush and will keep it running for the whole program: move the paddle ON when you hear it. It plays once per backflush request, when Home shows **Backflush ready. Turn the paddle on.**. Shown only with the [La Marzocco connection](settings/linea-micra.md#automatic-backflush); disabled when Play alerts on is Scale only. Needs the La Marzocco cloud; it stays silent while the cloud is down. |
| **Paddle-off reminder** | 30 s | OFF / 15 / 30 / 60 / 120 s | Repeat beeps at the chosen interval while the **physical paddle stays ON** and **machine circuit is already open**; OFF silences them. |
| **Paddle reminder limit (min)** | 15 min | 1–60 min | Stop beeping after this time even if the paddle remains ON. |
| **Blue light while connected** | ON | ON / OFF | Onboard light on GPIO 1: steady while a scale is connected, fast blink while it connects, slow blink when a connected scale stops sending weight. Independent of Sound alerts. |

## The scale's own sounds

With a Bookoo Themis, the buzzer can greet the scale the way the scale greets
you: when it connects you hear the Bookoo's own power-on melody, and when it
disconnects (for example because you switched it off) you hear its power-off
melody. Both switches are on by default and only choose which melody plays;
**Scale connected**, **Scale disconnected**, **Sound alerts** and **Play alerts
on** still decide whether anything plays. For a scale whose sounds the
controller does not know, nothing changes: it keeps the controller's own
connected and disconnected tones. The melody that confirms a
[Require a scale](settings/no-scale-bbw.md) gesture always uses the controller's
tone, since no scale is connected then.

## Bullseye timing

Bullseye applies only to automatic shots stopped by weight whose verdict is
**On recipe** (they reached the target inside the shot time window and were
neither extended nor stopped sooner); fast, slow, manual, timer-only and limit
endings never play it, nor do rinses.
It is active only when **Sound alerts** is on, **Play alerts on** is **Buzzer
only**, and a local buzzer is compiled in.

The melody plays when the shot's yield is recorded, and only if it's exactly the
target to a tenth of a gram, as Last Shot and history show it. The yield is the
weight the cup settles at after the drips, as
[drip wait](settings/drip-wait.md#when-it-applies) explains. A shot that creeps
up to its target a few seconds after the stop still counts.

The yield is recorded when you lift the cup, so that's when the melody plays. If
you leave the cup in place, it plays at the maximum drip wait. There's no Bullseye
if you lift the cup in the first one to three seconds after the stop. You also miss
it if you start another shot or a rinse before the weight settles.

In **Buzzer only** (and Scale first when the scale is not usable),
tare/retare sounds follow paddle/retare immediately and do not wait for a
Bluetooth round-trip. Shot **start** and **stop** always follow machine circuit on the
local buzzer whenever one is compiled in, including Scale only and Scale
priority with a connected scale. The scale timer may keep running briefly
after machine circuit opens; that does not delay the stop beep.

**Bookoo volume** lives under [Scales](settings/scales.md#bookoo-volume). It
follows the output you choose here: a level applies only while alerts play
on the scale, and with **Buzzer only** the scale stays silent unless the
volume is set to **Don't change**.

## Example

Brew by weight finishes, machine circuit opens, but you left the paddle ON. The
paddle-off reminder repeats every 30 s for up to 15 minutes until you return
the paddle to OFF.

## Choose an output

Use **Buzzer only** for local cues with a compiled passive buzzer. Use
**Scale only** if the scale supports the requested sound. **Scale first**
falls back to the buzzer for unsupported/unavailable scale sounds.
Start/stop local cues are the exception described above.

If a sound is missing, check Sound alerts, the output mode, the reminder
setting or other individual sound controls, and [scale capabilities](settings/scales.md)
before changing wiring.
A scale can support tare/timer without supporting arbitrary beeps.
Custom RTTTL follows `name:defaults:notes`, for example
`done:d=8,o=5,b=120:c,e,g`; paste it with Bullseye on and it is checked as it saves.
The defaults section accepts only `d=` (note length, 1–64), `o=` (octave, 4–8)
and `b=` (tempo, 25–900 beats per minute); a tune with any other setting or an
out-of-range value is rejected instead of playing at the wrong speed or pitch.
Two identical notes in a row play as two separate notes, with a short break between them.

Related: [scale-loss backup](features/auto-to-manual.md),
[fast and slow shots](features/fast-and-slow-shots.md),
[Hardware](HARDWARE.md) (buzzer GPIO and LED).
