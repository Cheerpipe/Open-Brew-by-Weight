# Guided cleaning

Guided cleaning walks you through a full backflush with espresso machine
cleaner, step by step. The controller times every cycle and tells you when to
change the basket. A short sound calls you whenever it needs you, so you don't
have to watch the screen the whole time.

The program follows the cleaning routine your machine's maker recommends. On
the La Marzocco Linea Micra that is:

1. **Dissolve**: one 15-second cycle with cleaner, then 30 seconds of soaking.
2. **Wash**: five cycles of 5 seconds on and 5 seconds off, still with cleaner.
3. **Flush**: 5 seconds of water with the portafilter out, to clear the group.
4. **Rinse**: ten 5-second cycles with the rinsed blind basket, to clear what is
   left of the cleaner.

Because it is the maker's full routine, it takes longer than quicker cleans,
such as the one in the La Marzocco app; **Admin → Maintenance** says so too.

Guided cleaning is available on builds whose machine has a cleaning program;
today that is the Linea Micra. It is not offered in
[compatibility mode](../settings/firmware-mode.md).

## Before you start

- Heat the machine up fully.
- Empty the drip tray: the cleaner water drains into it.
- Have a blind basket and the dose of espresso machine cleaner the panel names
  (3 g on the Micra).

## Start the cleaning

Open **Admin → Maintenance** (Admin must be unlocked) and choose **Clean the
group**. A panel rises from the bottom of the screen with how long it takes and
what you need. Choose **Start** when you are ready.

The controller can start a cleaning only while the machine is idle: no shot,
rinse, water or update running. From that moment the panel follows you on every page
of the Web UI until the cleaning ends. Close it to look at something else; a
**Cleaning** button stays at the bottom of the screen to bring it back, and the
panel comes back by itself whenever the next step needs you. Opening the Web UI
on another phone or computer during a cleaning shows the same panel at the same
step. While the panel is open, your phone or tablet keeps its screen on so the
countdown stays in view; this needs the Web UI opened over HTTPS, such as
through [the companion](companion.md).

Admin is needed only to start. If you reload or close the Web UI halfway, open
it again and carry on: you can confirm the next basket, stop, or rinse without
the Admin password.

While a cleaning runs, the controller does not accept setting changes or
firmware updates; save them after it ends.

## Each step

Every basket change follows the same pattern:

1. The panel tells you what to put in the group, for example **Lock in the
   blind basket with cleaner**, how to prepare it, and what happens next.
2. Do it, then choose **It's locked in**. The controller never runs water until
   you confirm the basket.
3. Start the water as the panel says. The controller runs the cycles of that
   step, counting down each one, and stops at the next basket change or at the
   end.

How you start the water depends on your machine.

### Machines with a paddle

Leave the paddle OFF while you change the basket. After you confirm it, move the
paddle to ON and keep it there: after about a second the controller runs the
cycles, opening and closing the water on time. If the paddle was already ON,
move it to OFF and back to ON.

Move the paddle to OFF at any time to pause. The panel keeps the time that was
left, and moving the paddle back to ON resumes the same cycle.

### Machines with a brew button

Press the brew button once to start each cycle; the panel says **Press now**
when it is your turn. Presses during a soak or before you confirm the basket do
not reach the machine, so an early press does nothing.

- **With a brew sensor**, the controller stops the water itself at the end of
  each cycle. A press while it waits for the sensor to see the water stop
  does not reach the machine. If the sensor still sees water running after
  that, the panel asks you to press the brew button to stop it. The controller
  never presses again on its own.
- **Without a brew sensor**, the controller cannot press for you. The panel
  counts each cycle down and asks you to press the brew button again when it
  reaches 0.

## Stop or leave the cleaning

- Choose **Stop cleaning** in the panel and confirm. On a paddle machine the
  water stops at once. On a machine with a brew button, a running cycle is
  stopped first: with a brew sensor the controller presses the button for you,
  otherwise the panel asks you to press it. If stopping
  fails, the panel says why and you can try again.
- Without a screen nearby, use the machine itself: flip the paddle OFF and ON
  three times within 3 seconds, or press the brew button three times within
  2 seconds. A falling sound confirms that the cleaning ended.
- If nothing happens for a while, the cleaning ends by itself: after
  15 minutes at the first basket, and after 5 minutes at any later step. A call
  sounds a minute before.

The controller also ends a cleaning on any safety stop. The pump always stays
off afterwards. On a paddle machine, move the paddle to OFF before the next
shot.

## Rinse only

When a cleaning stopped after cleaner went into the group and before the rinse
finished, Admin → Maintenance shows **Rinse needed** and offers **Rinse only**.
It starts straight at the flush and the rinse, so you can clear the cleaner
without repeating the whole program. **Rinse needed** stays until a cleaning
or a rinse finishes, even across a restart. It belongs to that cleaning's Full
clean entry in History, so deleting the entry or clearing History removes it
too.

## Sounds

The local buzzer plays three cleaning sounds, following **Sound alerts** in
[Alerts](../alerts.md):

- a short triple call when the cleaning needs you: a basket change, your turn
  to press, water that did not stop, or a cleaning about to end for
  inactivity;
- a rising tune when the cleaning finished;
- a falling tune when you ended it from the machine, or when it ended because
  nothing happened for a while. Stopping it from the panel is silent.

They play on the controller's buzzer only, never on the scale.

## History

Every cleaning that ran water appears in
[History](activation-history.md) as **Full clean**, with how long the cleaning
lasted from start to end in minutes and seconds, whether it finished or
stopped early; a rinse only is recorded the same way. The panel that opens with **Clean the
group** shows when the group was last cleaned, taken from the newest Full
clean. The machine's own quick backflush is a separate **Backflush** entry: it
does not count as a cleaning, and it never changes **Rinse needed** or when
the group was last cleaned.

## Weekly reminder

A week after the last Full clean, Home shows **Time to clean the group.** with
how many days have passed and a **Clean the group** link to Admin →
Maintenance. A new controller, or one whose History was cleared, shows it
until the first Full clean. The reminder needs the controller's clock to be
set, and it never shows during a shot or while a cleaning runs. A Full clean
done before the clock was set still counts: once the clock is set, the
controller dates it, using the time it last started up if it has restarted
since.

Close it with × and it stays hidden until tomorrow; it comes back every day,
with the days counted again, until the next Full clean. **Undo** brings it
back at once. **Don't show again** turns the reminder off in that browser
only. To turn it off on every phone and computer, unlock Admin, switch off
**Weekly cleaning reminder** in **Admin → Maintenance** and choose **Save
maintenance**. The reminder is on by default.

## Safety

The controller keeps every protection it has during a shot. The water runs only
during a timed cycle, after you confirmed the basket and started the cycle
yourself, and no single cycle comes near the 60-second limit. A paddle machine
keeps its water off whenever the paddle is OFF, and a machine with a brew button
is never pressed to start water.

Related: [Linea Micra](../settings/linea-micra.md),
[momentary switch](../settings/momentary.md), [Alerts](../alerts.md).
