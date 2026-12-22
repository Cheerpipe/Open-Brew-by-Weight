# Scale-loss backup

The scale-loss backup (formerly the A→M time guard) protects brew-by-weight
shots. If the scale drops out mid-shot, the controller can no longer stop on
weight, so it picks the best stop time it can and stops the shot then, unless
the scale comes back first. **On by default.**

A→M means auto-to-manual: weight stop is paused, but the shot keeps running
until the backup time. Paddle builds open the relay; momentary builds request a
stop pulse subject to
[machine-state and safety conditions](../settings/momentary.md#stopping-and-time-limits).

## When it applies

Every brew-by-weight shot that started with the scale connected. It does
**not** apply to shots that start as manual (`MANUAL_NO_SCALE`), timer-only
(BBW off), or rinses.

The scale counts as lost when Bluetooth drops or **weight notifications stop
arriving** for about a second. It also counts as lost when it keeps reading
below minus your **Minimum cup weight** (or minus 10 g, whichever is lower):
after about four readings for a light cup, or after up to about 2.5 seconds
and three more readings when a heavy cup (around 250 g) is lifted. No cup of coffee weighs less than nothing, so such a
reading (for example a cup lifted with **Stop if cup is removed** off) cannot
be trusted to stop the shot. A steady weight is not a loss: fresh readings
still count even if the brew logic ignores one. The controller keeps trying to
reconnect for the **whole** shot. If the scale returns with three good
readings, weight stop resumes and the backup time is cancelled. If the scale
drops again later, a new backup time is chosen from what is known then.

## Choosing the backup time

If the preset has a time in **Stop time if the scale disconnects (s)**, the shot always stops at
that time.

Otherwise it depends on how much coffee was in the cup when the scale dropped.
The fuller the cup, the better the controller knows where *this* shot is
heading:

| In the cup | For a 36 g target | The shot stops |
| --- | --- | --- |
| Less than 20% of your target | Under about 7 g | At your **usual time**. It is too early to tell this shot apart from any other. |
| From 20% to 30% | About 7–11 g | Somewhere between the two, closer to the forecast the fuller the cup. |
| 30% or more | About 11 g and up | When **this shot** was going to reach its stop weight, judging by its own flow. |

Your **usual time** is a little after the typical finish of your recent shots on
this preset, never later than the end of your window. With fewer than three
recent shots, it is the middle of your window.

The forecast is the one that moves the landing point on Home's
[shot card](../settings/theme.md#hero-card). It works from the first shot of a
new preset, and gets closer after three shots stopped by weight.

A few situations worth knowing:

- **The shot was about to finish.** If it should already have stopped by the
  time the controller notices the loss, it stops right away.
- **The shot is far too slow.** If 30% or more is in the cup and the flow is too
  weak to reach the stop weight in time, the shot runs until **Max shot time**,
  as it would with the scale connected.
- **The cup was lifted or bumped just before the loss.** The controller ignores
  those last readings and keeps the forecast it had.

The backup time is never earlier than the last reading the scale sent or the
weight-cut delay, and never later than the max shot time.

## Parameters

| Setting | Default | Range / notes | Effect on the shot |
| --- | --- | --- | --- |
| **Finish by time if the scale disconnects** (**Settings → Shared settings → Scale-loss backup**) | ON | ON / OFF, shared by every preset; turn it off for now from the header's [guard panel](brew-by-weight.md#change-how-shots-stop-for-now) | OFF: if the scale never returns, the shot runs until paddle OFF or the machine circuit / max shot time. |
| **Stop time if the scale disconnects (s)** (**Settings → Presets → Time limits**) | empty | Empty, or Earliest weight stop … Max shot time, per preset | Empty picks the backup time as described above. A time you set always wins, however the shot is going. It has no effect while **Finish by time if the scale disconnects** is off, and Settings says so next to the field. |

The Diagnostic page's guard panel shows `Off` / `Idle` / `Armed` / `Scale lost · Ns`. Shot history records
`stop_detail = auto_to_manual` and `cut_type = limit`, along with how the
backup time was chosen.

## Recent shots

These set your usual time, the one used while there is little coffee in the cup.

Recent shots are the newest ten weight-stopped shots on the same preset.
Shots stopped by this backup, by the max shot time or by hand do not count,
and neither do rinses or shots where the coffee channeled.

After a new bag or a change to your dose, basket or grinder, tell the controller
so old shots stop counting: use **Relearn** in **Settings → Presets** or on
Home's grind-hint card (or the integration API's reset-guard-samples call).
Only shots made with the preset's current window and a target within 1 g
count, so changing the window or moving the target further starts fresh
automatically; going back to the earlier values counts those shots again.

## Example

An automatic 36 g Double with a 27–36 s window loses Bluetooth at 12 s, with 4 g
in the cup. The last three shots finished around 30 s, so the backup time is
about 31 s. The controller keeps reconnecting; if the scale comes back at 20 s
with three good readings, weight stop resumes and the backup time is cancelled.

Now suppose you ground finer and the scale drops at 22 s, with 14 g in the cup.
This shot is running slower than the last ones and is heading for 35 s, so it
stops at about 35 s instead of 31 s, which would have left the cup short.

Related: [Brew by weight](brew-by-weight.md), [Presets](presets.md),
[Alerts](../alerts.md) (Shot finished by backup time).
