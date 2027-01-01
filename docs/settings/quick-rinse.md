# Quick rinse

A firmware **rinse** keeps the group on for a configured duration, then turns
it off. It is not a shot: no shot history, no last-shot overwrite, and it does
not count toward the scale-loss backup's recent shots. Rinses do land in the [activation history](../features/activation-history.md)
as `rinse` entries.

On Micra, a gesture that starts as a shot with a connected scale pauses cloud
API work; live updates keep arriving. As soon as it is recognized as a rinse,
that pause ends and API work can continue while the rinse is still running. Ordinary
network and scale-connection restrictions on API work still apply. Quick rinse
is separate from [automatic backflush](linea-micra.md#automatic-backflush) and
never receives its longer safety limit.

The rinse duration counts from the moment the group starts running. When a
running shot is demoted to a rinse (a paddle flip OFF inside the gesture
window, or a momentary press hold reaching the threshold), the time already
elapsed counts toward it: the group runs for the configured duration in total
from the original start, and the reported duration matches. A rinse that
starts from idle (Released hold, Armed, web) runs for the full duration
from its start.

## Stop a rinse early

You can end a rinse before its time is up:

- **Paddle:** flip it ON and back OFF. The rinse stops as soon as the paddle
  is OFF again.
- **Switch:** press it once. The rinse stops on the press, or when you let go
  if **Start/stop on** is set to **Released**.

While the paddle is ON, the rinse timer waits for you. If you leave the paddle
ON for longer than the **Rinse gesture** time, the rinse turns into a manual
shot: the group keeps running until you flip the paddle OFF, with no stop by
weight. Its time counts from when the water first started. The switch can only
stop a rinse; it never turns one into a shot.

With [Double flick to rinse and turn the Micra off](#rinse-and-turn-the-machine-off)
on, a flick right after the one that started the rinse doesn't stop it. To stop the
water, wait until one **Rinse gesture** time is over and flick once.

**Settings → Shared settings → Quick rinse** is shown on paddle, momentary,
and reed firmware. Home **Start rinse** follows the same Quick rinse setting.

## Let the Mini R do the rinse

Your Linea Mini R already rinses by itself when you flick the paddle, for as long as
you chose in the La Marzocco app. With **Let the Mini R do the rinse** on, that's the
rinse you get, and it still shows up in your
[activation history](../features/activation-history.md). You'll find the option under
**Quick rinse**, and a new installation has both on. If you update with Quick rinse
already on, the controller keeps doing the rinse until you turn the option on.

Flick the paddle ON and back OFF within a second. If you leave it ON for longer, you're
pulling a shot.

With your [La Marzocco account](linea-micra.md) connected and **Machine power** on, the
controller reads the rinse time from the cloud. It reads it when you turn the option on,
when the controller starts and each time the machine turns on. The line under the option
tells you what it found:

- **How many seconds your Mini R rinses.** There's nothing to do.
- **A flick won't rinse until you turn the rinse on.** It's off in the La Marzocco app.
  Until you turn it on there, a flick runs only the water you let through with the paddle,
  and History stores it as **Other**.
- **Couldn't read your machine's rinse time.** Your machine still rinses. History shows
  your last **Rinse duration** until the time can be read. If you use the companion,
  update it, because older versions don't pass the rinse time on.

The last two also show a card on Home. If you close it, it stays away on that device until
you open Home with the rinse working. The next time there's a problem, you'll see it again.

Without an account, or with **Machine power** off, set **Rinse duration** to the time you
chose in the La Marzocco app. History uses it, and the rinse itself doesn't change.

Three things are different while the machine does the rinse:

- A flick is blocked like a shot when the [scale guard](no-scale-bbw.md) or the cup
  check doesn't let a shot start. **Rinse without a scale** only works for **Start rinse**
  on Home.
- **Start rinse** on Home is still the controller's rinse and lasts your **Rinse
  duration**. If an account hides that setting, turn the option off to change it.
- The controller can't see the water. If the machine skips a rinse, for example because
  its tank is empty, History still counts it.

## Rinse and turn the machine off

On a La Marzocco with a paddle, you can finish your session at the machine. Flick
the paddle twice in a row. The first flick starts a rinse, and the second one asks
the machine to turn off after it. The water runs for the whole rinse, and then the
machine goes to standby.

1. Connect your [La Marzocco account](linea-micra.md). The option stays hidden
   without one.
2. In **Settings → Shared settings → Quick rinse**, turn on **Quick rinse** and
   then **Double flick to rinse and turn the Micra off**. On a Linea Mini or Mini R
   the option names your machine instead.
3. Flick the paddle ON and back OFF, and do it again right away.

If the controller has a buzzer and your [alerts](../alerts.md) use it, you hear a
falling tune when the second flick counts. The pump starts only once, because the
water keeps running through the second flick.

If you [let the Mini R do the rinse](#let-the-mini-r-do-the-rinse), finish the second
flick within a second of the first. The machine turns off one second after its rinse
should end. If you leave the paddle ON instead, a shot starts after that second.

The second flick has to be over within one more **Rinse gesture** time, counted
from when you turned the paddle OFF the first time. A slower flick stops the rinse
and leaves the machine on. If you often miss it, make **Rinse gesture** longer.

Changed your mind? Flick the paddle once more, or leave it ON to keep the water
running as a manual shot. Either way the machine stays on. It also stays on if you
stop the rinse from the Web UI or a safety limit ends it.

The controller turns the machine off through La Marzocco's cloud, or
[over Bluetooth](linea-micra.md#when-the-cloud-is-down) while the cloud is down. If
it can't reach the machine, it gives up after 2 minutes and the machine stays on.
Using the paddle before the machine has taken the order cancels it too. Your
[standby rules](linea-micra.md#standby-on-its-own) still work as a backstop.

A rinse you start from the Web UI has no double flick.

## When it applies

**Quick rinse** must be on. A new installation or a factory reset starts with it **on**
for the Linea Micra and the Linea Mini R, and **off** for the others. Updates and restarts
keep your choice.

On the Mini R, [the machine does the rinse](#let-the-mini-r-do-the-rinse). The Linea Mini
starts with it off because newer ones rinse by themselves too
([FAQ](../FAQ.md#can-i-use-quick-rinse-on-the-linea-mini-or-linea-mini-r)).

With it off, a quick paddle ON→OFF is a very short shot, and holding the brew button does
what the machine normally does.

A Linea Micra paddle gesture recognized from a monitored OFF machine state —
current or stale, the last confirmed reading — only
wakes the machine. It never becomes a rinse, regardless of its hold duration.
See [Linea Micra](linea-micra.md#recognize-paddle-wake-gestures).

- **Paddle:** from Ready or during a brew, ON then OFF within the **gesture**
  time is a rinse. Holding ON past that time keeps a brew (or, if
  the [scale guard](no-scale-bbw.md) is armed, may refuse to close the machine
  circuit). An Armed rinse from Ready runs while **Rinse without a scale** is
  on (the default) and leaves the missing-scale warning for your next shot.
  Turn it off and the gesture runs no water but uses up the warning.
- **Momentary / reed:** a long-press that **starts from idle** (off / confirmed
  off) and reaches the gesture time is a rinse. In **Pressed** the shot
  starts on press and demotes to rinse at the threshold. In **Released**
  rinse starts directly (never a shot). A long-press during assumed/confirmed
  on of an existing shot is not a rinse. The same Armed-rinse rule applies:
  by default the rinse runs and the warning stays for your next shot; with
  **Rinse without a scale** off, no water runs and the warning is used up.

A web rinse (when remote machine control is compiled in) uses the same duration
and requires Admin unlock. Without unlock, Home shows the version footer
instead of the Actions panel. Web rinse is refused when Quick rinse is off.

## Parameters

Machine-level, **Settings → Shared settings → Quick rinse**.

| Setting | Default | Range | Effect |
| --- | --- | --- | --- |
| **Quick rinse** | Machine profile | ON / OFF | Firmware rinse on/off. On for Linea Micra and Linea Mini R, Off for every other profile. |
| **Let the Mini R do the rinse** | ON | ON / OFF, only on a Linea Mini R | A flick starts the machine's own rinse, and History still counts it. Hides **Rinse gesture**, and **Rinse duration** too while the time comes from the La Marzocco cloud. |
| **Rinse gesture (s)** | 1 s | 0.1–5 s | Paddle: how long you can leave the paddle ON and still get a rinse when you flip it OFF. Momentary: how long to hold the switch from idle before a rinse starts. |
| **Rinse duration (s)** | 4 s | 0.5–10 s | How long water runs through the group after a rinse starts. |
| **Double flick to rinse and turn the Micra off** | OFF | ON / OFF, on a La Marzocco with a paddle | A second flick right after the first one runs the whole rinse and then turns the machine off. Shown while a La Marzocco account is connected, and available while **Quick rinse** is on. |

Rinses are excluded from shot history by cycle type, not just by duration.

## Example

Default 1 s gesture / 4 s duration, with **Quick rinse** on. On paddle, flip
ON and back OFF within a second: the group runs for four seconds in total
(about three more after you flip OFF), then opens. On momentary, hold the
switch for at least a second from idle in Pressed mode: the shot demotes and
the group runs for four seconds in total from the press. In Released mode
the rinse starts from idle and runs for the full four seconds, then pulses
stop.

If a long button hold starts during an existing shot, it isn't the idle rinse
gesture. If **Require a scale** blocks the attempt, rinse is also blocked unless
the physical temporary override was deliberately completed. If **Warn once, then
allow** is Armed and **Rinse without a scale** is off, the rinse gesture uses
up the warning and doesn't run water. To
[rinse and turn the machine off](#rinse-and-turn-the-machine-off) you then need
three flicks, because the first one only uses up the warning.

Related: [Paddle](paddle.md), [Momentary](momentary.md), [Scale guard](no-scale-bbw.md),
[Shot history](../features/shot-history.md).
