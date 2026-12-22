# Presets

Presets store brew recipes. A new controller comes with six factory presets:
**Double · Adaptive**, **Single · Adaptive**, **Double · Fixed**,
**Single · Fixed**, **Ristretto** and **Manual** (active until you pick another
one, for example on the first-time setup page). Adaptive presets run fast shots a little
longer and stop slow shots a little sooner; Fixed presets always stop at the
target (see [Fast and slow shots](fast-and-slow-shots.md)). **Manual** never
stops the shot for you: pick it when you want to end each shot yourself, then
switch back to a brewing preset to stop by weight again.

Open **Settings → Presets** while the machine is idle. The preset actions sit
in a bar above the list (see [Preset actions](#preset-actions)). Each preset appears as a
card with its name, an **Adaptive**, **Fixed** or **Manual** badge, and a summary such as
**18 → 36 g · 1:2.0 · 27–36 s** (dose, target yield, ratio and shot time
window). Tap a card to use and review it. Below the cards, **How this preset
cuts** draws the preset's cut line. Besides your target, it names how far the
line moves for fast and slow shots, for example **Up to 42 g** over its high
level and **Down to 33 g** under its low one. The editor groups its settings:

| Group | Settings |
| --- | --- |
| **Recipe** | Brew by weight, Dose (g) and Target yield (g) with the link between them, Ratio, Brew temperature (°C, Linea Micra only), Shot time window (s), Grind hints |
| **Fast shots** | Extend fast shots, Extend by up to (g), Transition (s), Transition curve and its hardness |
| **Slow shots** | Shorten slow shots, Shorten by up to (g), Transition (s), Transition curve and its hardness |
| **Time limits** | Earliest weight stop (s), Max shot time (s), Stop time if the scale disconnects (s) |
| **Drip compensation** | Drip correction with its recent-shots chart, Learning speed, each applied with its **Set** key |

Each change is saved to the preset in use as soon as you make it. Everything
under **Shared settings** further down applies to every preset and is saved the
same way.

On Home, the **Presets** section lists the recipes as rows: the active one is
marked with a filled circle and expands to show how it cuts, with one line
for each weight it can stop at:

- An Adaptive preset reads **Before 27 s · Up to 42 g**,
  **Between 27–36 s · Stops at 36 g** and **After 36 s · Down to 33 g**.
- When only one side adapts, the other one stops at your target too, so it
  joins the target's line. With only slow shots shortened, the first line
  reads **Up to 36 s · Stops at 36 g**, with **On recipe from 27 s · faster
  shots too** below it; with only fast shots extended, it reads
  **From 27 s · Stops at 36 g** and **On recipe until 36 s · slower shots too**.
- A Fixed preset shows its target and **Every shot stops at 36 g.**
- **Manual** reads **You end every shot**. The controller times the shot but
  doesn't stop it at your target. Any shot still running at 60 seconds ends there,
  even one you meant to run longer. If your machine has a brew button and no
  [brew sensor](../settings/momentary.md#stopping-and-time-limits), that limit only
  works with a scale. Without a scale, the controller can't be sure that the machine
  is brewing, so always stop the shot yourself.

Tap the arrow under these lines to open a small chart, and tap it again to
fold the chart away. Manual has no arrow, because it has no cut line. The chart shows
the same cut line over the shot, the colored fast, on-recipe and slow zones,
the opening seconds where weight never stops the shot, and dots on the cut line
where your recent shots on that preset stopped. Drag the dot on the cut line
to try shot timings, just like **How this preset stops a shot** in Settings: the
example shot follows it right away. On a touch screen, put your finger on the
dot itself to grab it; anywhere else, the chart scrolls the page as usual. A note below
it says where its reference pace starts.
The shot card at the top of Home draws a lighter version behind your shot: the
cut line with its **Up to** and **Down to** weights, the reference paces that
separate fast, on-recipe and slow, the on-recipe zone between them, dotted
marks where the time window starts and ends, and a faint hatch over the
seconds when weight never stops the shot.
Low in the chart, a soft shaded area traces your flow, the same flow the shot
history shows, smoothed so scale jitter and splashes don't show as spikes;
after the machine stops, the drip tail fades further.
Holding another row applies that recipe, or a tap once the list is unlocked
(see [Lock the preset list on Home](#lock-the-preset-list-on-home)).
These rows show the recipe's own values; learned drip compensation and time
limits still apply.

The preset list and its action bar stay hidden behind a loading animation
until presets are ready. The other Settings groups remain available as
collapsed groups. Once loaded, the available actions depend on the selected
preset and whether editing is allowed.

## Preset actions

| Action | What it does |
| --- | --- |
| **Relearn** | Use after a new bag or a change to your dose, basket or grinder. Your next shots teach the grind hints, the scale-loss backup, Home's live forecast and the usual first-drop time on the preset graph. The shots so far are set aside, and so is one that's still dripping. Your settings don't change. You don't need it for ordinary grind tweaks, because the grind hints notice them on their own. |
| **New** | Creates an Untitled preset from the Double · Adaptive values. |
| **Duplicate** | Copies the selected preset into a new one. |
| **Restore** | Factory presets only: returns the preset to its factory values. You choose whether to keep what it has learned from your shots. Shared settings do not change. See [Restore a factory preset](#restore-a-factory-preset). |
| **Delete** | Your own presets only: removes the preset. This cannot be undone. |

## Restore a factory preset

A factory preset holds two kinds of things: the recipe you can edit, and what
it has learned from your shots. **Restore** asks which ones to put back:

- **Restore recipe** returns the recipe to its factory values: target, shot
  time window, fast and slow shot settings, the starting drip correction and
  learning speed, and the machine settings. What the preset has learned stays:
  the drip correction in use and its shot statistics, which feed grind hints,
  the scale-loss backup and the usual first-drop time. This is the button to
  use when you only want to undo your edits.
- **Restore recipe and learning** also starts the learning over, as on a new
  preset: the drip correction goes back to its factory value with a learning
  speed of 0.30, a quick start begins, and the shot statistics start from your next
  shot. Use it when the preset should forget your earlier shots, for example
  after a big change to your setup.
- **Cancel** changes nothing.

Either way the preset keeps its name, and settings shared by all presets do
not change.

## Apply a preset when the scale connects

In Settings → Presets, below the preset cards, **On scale connect, switch to**
chooses an optional default preset. With one chosen, that preset becomes active
the first time the scale connects after the controller starts — on machines
that power on together, that is right when the espresso machine turns on. It
stays chosen across restarts until you change it, and **Keep the last preset**
turns the behavior off.

Until the connection happens, the preset you left active keeps running. A
preset you pick during the day is never overridden by a later reconnect: only
the first connection after the controller starts applies the default, and an
attempt that lands while the machine is busy with a shot or a rinse is
refused. The preset cards mark the chosen recipe with an **On connect** badge.
Deleting that preset simply turns the setting off; the preset that was active
stays active.

While that change is still ahead, Home tells you: with the scale off and another
preset active, the chosen preset's row says which one it will take over from,
such as "Replaces **Ristretto** on scale connect". The line goes away once the
scale connects, and does not come back until the controller starts again.

## Lock the preset list on Home

A stray tap on Home could switch your recipe, so the list of presets starts
locked. The lock next to the **Presets** title shows **Locked**, and tapping
another preset leaves your current one in place: its label briefly reads
**Locked · hold to switch** instead.

- **Switch while locked:** press and hold the preset you want. A ring fills
  around its circle, and when it closes that preset becomes the active one.
  The list stays locked.
- **Unlock:** press and hold the lock next to the title until its ring closes.
  It reads **Unlocked**, and a normal tap switches presets again.
- **Lock again:** press and hold the lock the same way.

The lock stays as you leave it until you change it. It belongs to this phone
or browser, like the [settings for this device](../settings/app.md): other
devices keep their own lock, and Home Assistant and webhooks are not
affected. With a keyboard, hold Space or Enter instead of pressing.

## Change the target weight from Home

Open `http://<device-address>/?edit_weight=1` to change the active preset's
target weight without opening Settings. A panel opens at the bottom of the
screen. It shows the weight, the dose and the ratio as two small
labels (for example **18.0 g in** and **1:2.0**), and a sliding scale between
**−** and **+** buttons:

- The scale moves with your finger: drag it left for a higher weight, right
  for a lower one. Slow drags follow your finger exactly, a tenth of a gram
  at a time; a quick flick moves up to three times farther. Let go of a
  flick and the scale keeps sliding a little before it settles; touch it,
  tap **−** / **+** or **Reset** to stop it at once.
- Tap **−** or **+** to change the weight by exactly a tenth of a gram. Hold
  either one and it repeats, then speeds up to a whole gram at a time.
- Every whole gram on the scale carries its number, with smaller marks at the
  half gram and the tenth. Marks the recipe can't use are dimmed, and the
  scale cannot stop on them.
- The scale only offers targets the recipe can actually use: from 10.0 g to
  200.0 g, in tenths of a gram. The extra and reduced yields for fast and
  slow shots are kept as a distance from the target, so they move with it.
  When you reach either end, a small **Target minimum** or **Target maximum**
  label appears next to the weight.
- **Reset** appears once you move away from the recipe's weight; tap it to go
  back.
- **Save** lights up once the weight differs from the recipe's. Closing the
  panel — with **Save**, a swipe down, or tapping outside — saves the new
  weight to the active recipe right away. The change is the same as
  saving the target in Settings.

The address parameter is used once and removed, so refreshing the page
afterwards shows the normal Home.

## Create or change a recipe

1. Tap the preset you want to start from.
2. Select **Duplicate** to copy that recipe, or **New** for an Untitled
   preset with the Double · Adaptive values.
3. Rename the card and edit its settings; each change is saved as you go.
   On a phone the name opens in a panel from the bottom of the screen: tap
   **Save**, or swipe the panel down to keep the old name. An empty name,
   one another preset already uses, or one that is too long stays open with the
   reason. A name holds up to 23 Latin letters without accents. Each accented
   letter takes the room of two, so fewer fit, and so do emoji and other
   scripts: about 11 letters in Cyrillic or 7 characters in Chinese.
   Values that conflict with another field are flagged in yellow and saved
   once the conflict is fixed. Shot statistics only count shots made with the
   preset's current window and a target within 1 g, so if you change the
   window or move the target further, a note after the save says they start
   over. Going back to the earlier values brings those shots back. The usual
   first-drop time does not depend on either and stays.
4. Switch to another preset and back to check the saved recipe.

Duplicate names receive a suffix, such as "Espresso copy 2"; long names are
shortened so the suffix fits. You can keep up to eight presets in total, the
six factory presets included. Once you have eight, New
and Duplicate stop creating cards — delete one of your own presets to make room
for a new one. Factory presets can be restored but not deleted. The active
preset survives reboot.

## What is saved where

| Scope | Settings |
| --- | --- |
| Preset (**Settings → Presets**) | Brew by weight, dose, target yield and the link between them, shot time window, grind hints, fast and slow shot options and amounts, earliest weight stop, max shot time, the optional scale-loss stop time, starting drip correction and learning speed, learned drip correction, learning speed and its provenance, and the preset's shot statistics; Linea Micra builds also retain a brew-boiler target |
| **Shared settings** | Linea Micra, paddle or switch behavior, quick rinse, scales, tare, cup detection, cup protection (including avoid accidental touch and stop after sustained weight), the scale guard, the scale-loss backup switch, the scale-connect default preset, alerts; Bluetooth and network settings are in Admin |
| Header panel / Home Assistant switches | Temporary: **By weight / Manual** and the six guards change only until you pick another preset or restart. Nothing is saved to the preset or to Settings, and picking a preset brings back its saved values. |

To make an intentional recipe change permanent, edit and save it in Settings;
the target weight alone can also be set from Home as described above.
**Stop after sustained weight** is a shared setting for every preset and is on
by default. Turning
**Avoid accidental touch** off preserves that choice but disables the backup
and its editor. See [touch-stop backup](brew-by-weight.md#when-touch-protection-delays-a-stop).
Home and Settings can therefore display different BBW values.
Home Assistant follows the same scopes: BBW is session-only, the scale guard is a
shared policy, fast and slow shot switches persist only in the active preset
without changing its target or learned values, and the scale-loss backup, cup
protection and accidental touch are shared settings.
Save remains bound to the preset whose fields were loaded into the form; an
asynchronous active-preset change cannot redirect those values to another recipe.
With a Linea Micra account connected and **Machine settings in presets** on,
each preset also has a **Machine** group with the brew temperature, the steam
boiler on or off, and the steam power (level 1–3). New and factory-reset
presets start at 91.0 °C with steam on at level 3 (Ristretto starts at
92.0 °C); duplicating a preset copies
these values, and turning the option off or disconnecting the account does not
erase them. Choosing a preset, saving a change to the active one, or
connecting the scale sends the Micra only the settings it doesn't already
have, never during a shot or while the scale connects. The brew temperature
stays inside the range the machine reports (80.0–100.0 °C on a Linea Micra).
While La Marzocco's cloud is down it can still reach the machine
[over Bluetooth](../settings/linea-micra.md#when-the-cloud-is-down), but steam
can't: choose the preset again once the cloud is back.
See [machine settings in presets](../settings/linea-micra.md#machine-settings-in-presets).

## Factory recipes

| Value | Double · Adaptive | Single · Adaptive | Double · Fixed | Single · Fixed | Ristretto |
| --- | ---: | ---: | ---: | ---: | ---: |
| Dose | 18 g | 9 g | 18 g | 9 g | 18 g |
| Target yield | 36 g | 18 g | 36 g | 18 g | 27 g |
| Shot time window | 27–36 s | 23–32 s | 27–36 s | 23–32 s | 22–29 s |
| Extend fast shots: extend by up to | 6 g (42 g) | 3 g (21 g) | off (6 g saved) | off (4 g saved) | off (6 g saved) |
| Shorten slow shots: shorten by up to | 3 g (33 g) | 1.5 g (16.5 g) | off (3 g saved) | off (1.5 g saved) | off (3 g saved) |
| Fast and slow transitions | 6 s, Gentle: Steep early (fast), Steep late (slow) | same as Double | 5 s, Even, Gentle (saved) | 5 s, Even, Gentle (saved) | 5 s, Even, Gentle (saved) |
| Drip correction | 0.1 g | 0.1 g | 0.1 g | 0.1 g | 0.1 g |

All six start with brew by weight and grind hints on, Max shot time 60 s,
Earliest weight stop 12 s, and no fixed scale-loss stop time. The Fixed
presets keep their fast and slow amounts saved but switched off, so they always
stop at the target — useful while dialing in a new coffee.

**Ristretto** cuts the Double recipe early: same dose and grind, and the shot
always stops at 27 g (1:1.5). The cup keeps the first, most concentrated part
of the extraction — smaller, denser and brighter than the Double presets,
without touching the grinder. It never extends fast shots, and on a Linea
Micra it brews at 92.0 °C to round the shorter extraction.

**Manual** keeps the Double · Adaptive values, but brew by weight, Extend fast
shots and Shorten slow shots are off, so the shot runs until you stop it. Its
card still shows the Double recipe for reference. Protections such as cup
protection belong to the whole controller, not to a preset, so choosing Manual
does not change them.

Every factory preset, Manual included, can be returned to these values with
**Restore** but never deleted.

If you update a controller that already has presets, Ristretto appears between
Single · Fixed and Manual after the update restarts it. It is added only when
there is a free slot and none of your presets is already called "Ristretto";
otherwise your list stays as it is, and Ristretto appears after a later
restart once a slot is free and the name is available.

Learning follows the preset. New and factory recipes seed the offset from
the table above and use current/base α=0.30. Duplicating a preset copies the
baseline, offset and gain/provenance into an independent recipe with empty
candidate evidence. A restart keeps those values and the candidate evidence
alike.

Use a separate preset for each physical portafilter/basket setup. The learned
drip correction in grams, gain α and candidate observations belong to that preset; shots
from another preset do not train it. All of it, and the shot log, survive a
restart; deleting the preset deletes its learning. When you change the physical setup
under the same preset (another basket, a spouted or bottomless portafilter, a
different dose), the correction is not re-detected: use **Quick start** under
the chart, or the **Drip correction** field's **Set** key, to start it again.

**Set** on the **Drip correction** field uses the value you enter from the next shot and keeps
it as the preset's starting point. Your next three shots then correct it in full
instead of in small steps, starting with the first one. **Quick start**, under the chart, does
the same from the correction already in use without changing it, for a setup
change when you don't know the new value yet. **Set** on the learning-speed field
(0.01–1.00, step 0.01) applies a new speed at once and keeps the correction. The
**Set** and **undo** keys appear inside the field while your value differs from
the one in use: undo puts the value in use back without applying, and typing
that value back makes both leave. Pressing Enter applies.
**Restore** on a factory preset returns its factory values; see
[Restore a factory preset](#restore-a-factory-preset). A device factory reset
additionally erases other settings and history. See
[BBW learning](brew-by-weight.md#cutoff-behavior-and-learning)
for prediction, gain selection and reset behavior.

Example: duplicate Double · Adaptive, set a 40 g target and save. Loading
Single · Adaptive later does not overwrite the 40 g recipe or its learned
offset.

New history records capture the originating preset ID; CSV exports `preset_id`
alongside the cutoff metadata. Keep the ID-to-physical-setup mapping with exports;
see [history provenance](shot-history.md#read-a-result) for older records and ID lifecycle.

Related: [BBW](brew-by-weight.md), [Fast and slow shots](fast-and-slow-shots.md),
[scale-loss backup](auto-to-manual.md), [cup protection](cup-protection.md).
