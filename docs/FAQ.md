# Troubleshooting

Start with the symptom below. Defaults refer to fresh factory settings; a
saved recipe may differ. [First setup](GETTING_STARTED.md)
covers the normal path.

## Shot and scale

### The shot reached target but did not stop

Check, in order:

1. The active preset stops by weight: it is not **Manual**, and its **Brew by weight** is on.
2. Home shows fresh usable scale readings.
3. The [Earliest weight stop](features/cup-protection.md) time has passed.
4. A [fast shot](features/fast-and-slow-shots.md#fast-shots) is not deliberately running longer.
5. [Original paddle mode](settings/paddle.md#original) is not waiting for OFF.
6. On momentary firmware, the machine state permits an automatic stop pulse.

Use the stop action for your physical switch/mode if the result is unexpected.
In [Original](settings/paddle.md#original) and [Auto](settings/paddle.md#auto)
paddle modes, OFF after the first second lets a weight-controlled shot carry
on: to stop it, move the paddle ON, then OFF.

### The shot ended above or below target

Read how the shot **Ended** on its Stats history card (or the pills on Home's
last shot card) before changing calibration.

| Result | Likely check |
| --- | --- |
| Above target, **Fast** / **EXTENDED** | [Extend fast shots](features/fast-and-slow-shots.md#fast-shots) raised the cut line, up to the preset's extra yield. |
| Below target, **Slow** / **STOPPED EARLY** | [Shorten slow shots](features/fast-and-slow-shots.md#slow-shots) lowered the cut line, down to the preset's reduced yield. |
| **CHANNELING** | A sudden flow surge during the shot kept the cut line at the target. A channel present from the first drops shows up as a fast shot instead; see [Channeling](features/fast-and-slow-shots.md#channeling). |
| **MAX TIME**, around 60 s on factory Double | Max shot time, well after the 36 s window end. |
| After scale loss (**NO SCALE**) | The [scale-loss backup](features/auto-to-manual.md) time is measured from shot start, not disconnect. |
| Ordinary stop followed by extra dripping | Learned offset and drip delay; see [BBW](features/brew-by-weight.md). |

Prediction, sample timing and dripping mean the weight at stop need not equal
the final stored weight. Fast and slow shot handling does not guarantee extraction quality.

### The scale's timer doesn't start

Your scale is probably in a mode that ignores the start. Home tells you so after
the shot or rinse, and your shots still stop by weight.

1. On a Bookoo Themis, turn on **Keep the scale in the right mode** in **Settings →
   Shared settings → Scale → Bookoo**. Your next shot should start the timer.
2. If it doesn't, choose the mode on the scale: **flow** with auto off on an Ultra,
   or **timer** on a Mini.
3. On another scale, turn off its automatic mode if it has one.

If the message on Home goes away by itself, the mode was already fixed.

Home only notices this with scales that send their timer together with the weight,
such as Bookoo, Felicita Arc and Eclair.

### Why does my scale change its mode when it connects?

Open Brew by Weight puts your Bookoo in the mode where its timer starts with your
shot. It checks when the scale connects, when you place a cup and after each shot. It's
there for your convenience, so you don't have to check the scale's mode before you make
coffee.

If you'd rather choose the mode yourself, turn off **Keep the scale in the right
mode** in **Settings → Shared settings → Scale → Bookoo**. Your scale then stays in the
mode you leave it in, and its timer won't start with your shot if that mode is
automatic. More in
[Keep the scale in the right mode](settings/scales.md#keep-the-scale-in-the-right-mode).

### The scale disconnected

Weight stop pauses while reconnection continues. Three coherent readings on
the recovered link can restore it. The [scale-loss backup](features/auto-to-manual.md) and other
applicable limits still act. A steady unchanged weight is not a lost stream.

If the scale was absent at start, [Scale guard](settings/no-scale-bbw.md)
controls whether the attempt is blocked or manual. A scale arriving later
does not retroactively make every manual cycle an automatic one.

To find out why it dropped, look for `scale disconnected` in **Diagnostic → Audit
log**. The row starts with the cause:

- **signal lost**: the controller stopped hearing the scale. Look at the signal in
  the same row. Around −80 dBm or weaker, bring the scale closer to the machine.
- **the scale ended it** or **the scale powered off**: the scale closed the
  connection. It does this when you turn it off and when it turns itself off, and it
  doesn't tell the controller which of the two happened.
- **the controller turned it off**: your scale goes off with the machine because
  **Turn the scale off with the Micra** is on.

The row also tells you how long the scale was connected, how good the signal was,
how much battery was left and whether you were pulling a shot. The matching `scale
connected` row shows how long the scale had been away and how many tries it took to
come back.

### Can I place the cup late or brew without weight control?

A cup placed within the [retare window](features/tare-retare.md) can be tared
automatically. Later placement is not covered. **Require cup to start** blocks
the start instead.

For a timer-only session, turn BBW off in Home. Tare/timer remain available
when supported; weight stop, late retare and Max shot time do not. Home's
session selection does not overwrite the saved preset.

### Does the 60-second limit always stop water?

It limits electrical relay closure. On paddle installations that normally stops
brewing. A momentary machine needs a stop pulse and valid state conditions;
without scale/reed evidence, a tap-started machine may not receive it. Read
[Momentary limits](settings/momentary.md#stopping-and-time-limits).

## Mahlkönig grinder

### My Mahlkönig grinder does not sync

First check what **Settings → Mahlkönig** says; its legend shows the state
and the [Mahlkönig guide](settings/mahlkonig.md#if-something-goes-wrong) says
what to do for each one. Remember that the integration is not tested with a
real grinder yet, and that an E65W, E65T, E80W or E80T without Open Brew by
Weight Companion can miss a shot pulled soon after grinding.

To report it, send the Web UI log (**Log**) from around the shot and the
diagnostic data (**Diagnostic → Download diagnostic data**). The download's
`mahlkonig` section lists the last exchanges with the grinder (what was
asked, what came back, any error code) without your grinder's ids, and the
log names every change: the grinder checking in or going quiet, pairing
steps, and what each shot was reported as.

## Notifications

### A notification did not arrive

Open **Diagnostic → Push** through the companion: it shows where it stopped, and
can send a sample to the device. See [Notifications](features/notifications.md#test-and-troubleshoot).

## Network and access

### I cannot find the controller's Wi-Fi

On fresh settings, the [AP](settings/ap.md) starts at boot. Its name is
**`OpenBrewByWeightAP-`** plus eight characters unique to this controller.
USB `AP_STATUS` prints the exact name. Forget any saved network named only
`OpenBrewByWeightAP`. With saved Wi-Fi, fallback begins after roughly 25 s
without association. Automatic AP shuts down after 3 minutes with no associated
clients and does not restart after a later successful home-network connection
drops. Use USB `AP_START` or reboot.

### The phone says the Wi-Fi password is wrong

It is the controller password: **`ineedacoffee`** on a new or factory-reset
controller, otherwise the one you chose during setup or in Admin. Phones and
computers often show that message when they cannot finish joining, not only
when the letters are wrong. Join the unique `OpenBrewByWeightAP-xxxxxxxx`
name from USB `AP_STATUS`, forget any unsuffixed `OpenBrewByWeightAP`, and
retry next to the controller. The scale may wait to connect until you finish
this setup network.

### I saved Wi-Fi and the old page never returned

Reconnect your phone/computer to the home network, find the controller's DHCP
address in the router or USB `NET_STATUS`, then open that address and claim
the UI within 3 minutes. The AP address cannot follow a change to a different
network. Unconfirmed changes revert; see [Wi-Fi](settings/wifi.md).

### Wi-Fi drops now and then

The controller reconnects by itself. To find out why it dropped, look for
`station connection failed` in **Diagnostic → Log**. That line tells you why
the router connection ended and how strong the signal was when it did:

- **beacon timeout**: the controller stopped hearing the router. This is
  usually a weak signal. Inside a machine body, anything around −75 dBm or
  weaker is marginal; move the router or an access point closer.
- **no AP found**: the network wasn't visible when the controller tried to
  join.
- **auth failed**, **4-way timeout** or **handshake timeout** while joining:
  check the Wi-Fi password, or the router's security mode.
- **deauthenticated** or **disassociated**: the router ended the connection,
  for example when it restarted, changed channel or removed idle devices.

Any other reason shows as a number only. Include it when you report an
issue.

If you have more than one access point, the log also tells you which one the
controller is using. Look for `Wi-Fi joined`. The row shows the channel and the
address of the access point, which tell your access points apart when they all share
one network name. It shows the signal too, so you can see if the controller picked
one that is far away.

When it connects, the controller searches for the strongest one, and looks again if the one
it usually joins doesn't answer. The `Wi-Fi choice` rows right before `Wi-Fi joined` show
which ones it heard, how strong they were and which ones failed. The row right after it
tells you why it chose that one. After that the controller stays there until the connection
drops, even if a closer one comes back. Restart it to make it choose again.

A `Wi-Fi signal weak` row means the signal has averaged −80 dBm or worse, and pages
may load slowly or not at all. A `Wi-Fi signal recovered` row follows once it's back
to −75 dBm or better. The scale gets the same two rows, so you can tell when it's too
far from the machine. You'll see at most one pair every 10 minutes, even if the
signal keeps going up and down.

### How do I reach the controller the first time?

Once the controller has joined your home Wi-Fi, open
`openbrewbyweight.local` in a browser on any phone or computer connected to
the same network — there is no need to look up the IP address. The name comes
from the controller's default controller name; if you renamed it in
Admin → Network, open `<name>.local` instead (spaces become hyphens, so
`Cafe Bar` is `cafe-bar.local`). See [Wi-Fi](settings/wifi.md#discovery-by-name).

### I cannot open `openbrewbyweight.local`

Usually one of two things is happening. Either the controller never joined
your Wi-Fi (or your phone/computer is on a different network) — check that
both are connected to the same network. Or your network does not allow the
discovery behind `.local` names (mDNS), which guest and hotel networks
commonly block. In that case, find the controller's IP address in your
router's device list and open that instead. See
[Wi-Fi](settings/wifi.md#discovery-by-name).

### A custom web address jumps to the IP address or stops working

The controller answers only to its IP address, `<name>.local`, and the plain
controller name (also with `.lan`, `.home.arpa` or `.internal`), so a website cannot
reach it by disguising its own address. A page opened by any other name moves
to the controller's IP address; Home Assistant, scripts or a reverse proxy
using such a name get an error and need the IP address or the `.local` name
instead. The Diagnostic log shows each refused name. See
[Web UI access](settings/web-access.md#what-it-protects-and-what-it-doesnt).

### The browser shows its own cannot-connect page instead of "out of reach"

The out-of-reach screen comes from a saved copy of the app. Over the
controller's plain `http://` address, browsers keep that copy for about a day
after the last successful open, so after a longer absence the browser shows its
own error page until the controller answers again. If you want the app to open
while the controller is unreachable for longer, reach it through a reverse
proxy that serves it over HTTPS; browsers then keep the whole app until the
next firmware update. See [Out of reach](GETTING_STARTED.md#web-access).

### Controls are locked or another browser took over

Reload claims the Web UI. Admin unlock is a separate password check. Idle
timeouts, another browser's claim, and an active shot can each restrict
controls for different reasons. See [Web access](GETTING_STARTED.md#web-access).

### The Web UI asks me to sign in

Someone turned on the [Web UI password](settings/web-access.md). Enter the
controller password, the same one used for Admin and the setup network. If a phone
that used to open directly now asks again, it was signed out: the password was
changed, **Sign out other devices** was used, or it was not used for 90 days.

### I forgot the password or cannot reach any interface

Use [USB commands](SERIAL_CLI.md) or
[physical recovery](EMERGENCY_RECOVERY.md). Resetting only the password over USB
preserves Wi-Fi; access recovery also forgets the network. Factory reset erases
much more. Compare the procedures before choosing one. Each of them also turns
the Web UI password off.

### Automatic tare does not happen after switching on

Check **Home → Cup → Cup tare** and the scale status. With a positive
weight already present at startup, remove the cup, let the empty pan settle,
and replace it. If the Bookoo zeroed a load already on its pan, wait for the
initial zero to settle, remove it, let the negative empty reading settle, then
place a different-weight load. If it returns near zero, readings were lost, or
the negative reading was present from the first connection, tare the empty pan
using the scale's button, reconnect the scale, wait for stable zero and replace the load. Stable-looking
weight alone is insufficient after lost readings or a failed tare; an unchanged
cup is not automatically retried. See
[outside-brew tare](settings/tare.md#outside-a-brew).

### I pressed tare on the scale and the controller did not retare

The controller cannot verify a press of the scale's physical tare button from
the documented weight notifications. A return to 0 g can also mean a previously
removed load was put back. Home may still say **Cup present** and **Tared**
because those are its last known states. Tare the empty pan using the scale's
button, reconnect it, wait for stable zero, then place the cup again. The optional accessory retare
handles one stable addition to a controller-tared cup before a shot; it cannot
identify physical button presses. See [Tare](settings/tare.md#outside-a-brew).

### The scale connects slowly or the UI stutters

Close other scale-connected apps. Check the saved preferred scale and
**Admin → Power management → BLE scan mode**. Factory default is **Balanced**;
Relaxed uses less scanning radio time and Aggressive uses more. Try Relaxed
if idle scanning hurts UI response. On a Linea Micra, the
[machine-aware scale search](settings/linea-micra.md#machine-aware-scale-search)
can ease scanning while the machine is off.
**Admin → Power management → Wi-Fi sleep** can also affect latency.
See [Scales](settings/scales.md) and [Wi-Fi](settings/wifi.md).

### Why is there no remote Start or rinse?

It is a deliberate safety decision. The controller is built for a trusted
home network, not the internet, and it does not treat that network as
hostile — the integration API, for example, is unauthenticated. Any device
on the network can reach it, so a page that could start a shot or a rinse
would let a compromised phone or a guest laptop set a hot, unattended
machine brewing. The web interface reads data and edits settings; nothing
in it can make the machine run water. Remote start and rinse are disabled
in default firmware; an explicit development build can enable them, but
Admin unlock alone cannot. Remote Stop remains privileged (Admin unlock),
because stopping only ends brewing — it never begins it.
See [build options](BUILD.md#release-development-and-custom-flags).

### Why can't I turn the machine on from the web interface?

For the same reason: nothing you can reach over the network can switch the
machine on. The firmware does power the machine on by itself in some
automations — on a Linea Micra it can wake the machine when you switch the
scale on — but each of those begins with a physical action at the espresso
bar, such as the scale's power button or the machine's own switch. It is
never a decision the firmware makes on its own, and never one it takes from
the network. See
[Turn machine on when the scale powers on](settings/linea-micra.md#turn-machine-on-when-the-scale-powers-on).

### The web interface only shows the Admin page

The [firmware mode](settings/firmware-mode.md) switch is off: the controller
is running as a transparent pass-through and every other tab is hidden. This is
how a new or factory-reset controller starts. Unlock Admin with the controller
password, open **Open Brew by Weight**, and switch on
**Turn on Open Brew by Weight**.

## Hardware and compatibility

### Can I use this firmware with a machine other than Rancilio Silvia Pro X or La Marzocco Linea Micra?

Only the Linea Micra has been tested. There's firmware for the Silvia Pro X too, but
nobody has tried it on a real one and it may not work.

Any other machine needs its own setup, so find out these things about it first:

- Does its brew control stay where you leave it, like a paddle, or spring back, like a
  button?
- Does it have a reliable signal that a shot is running, such as a reed sensor?
- How does the controller's isolated, normally open relay have to connect to it?
- Which factory settings match the way you start and stop a shot on it?

Then make its [hardware and machine profiles](BUILD_PROFILES.md) and pass the bench and
manual tests that apply. A connector or switch that looks the same, or the same brand,
doesn't prove that a machine is compatible.

- **Boards / wiring:** [Hardware](HARDWARE.md). A GPIO map is not a complete
  machine installation guide.
- **Scale models / missing timer or sound:** [compatibility table](../libraries/EspressoScaleBLE/README.md#scale-compatibility).
  Implemented and physically tested support are different.
- **No USB port:** default app CDC needs GPIO4 held to GND at reset.
  ROM download uses BOOT + RST; see [USB console](HARDWARE.md#usb-console-jumper).
- **LED or beeps:** the connection LED is not a brew or safety-ready indicator.
  Output depends on [Alerts](alerts.md), local buzzer and scale capabilities.
- **Change GPIOs:** create or select a reviewed hardware profile and rebuild;
  the Web UI does not configure safety-critical pins.

### Does it work with the La Marzocco Linea Mini or Linea Mini R?

Two people have confirmed that it works on their Linea Mini R. Nobody has confirmed
the Linea Mini yet, and its paddle may not behave exactly like the Linea Micra's.

There are
[experimental builds](BUILD_PROFILES.md#experimental-builds-linea-mini-r-and-linea-mini)
for both. The author has neither machine and there's no wiring diagram for them, so if
you try one you do it at your own risk. Reports of what you find are welcome.

Each release has the firmware for both ready to download. The Linea Mini's has
**UNTESTED** in the file name, and releases up to 2.8.2 don't have it.

### What happens to my Linea Micra when the internet is down?

Your shots don't change: the scale, the paddle and the cut never depend on the
internet. After about a minute the controller also talks to the Micra over
Bluetooth, so you can still see whether it's on, switch it, and get each
preset's brew temperature. Steam settings and the automatic backflush wait for
the cloud. See
[When the cloud is down](settings/linea-micra.md#when-the-cloud-is-down).

### The La Marzocco app can't connect to my Micra over Bluetooth

The Micra accepts one Bluetooth connection at a time, and the controller uses it
while La Marzocco's cloud is down. Tap the machine icon in the Web UI header and
choose **Free Bluetooth for 5 minutes**, or turn **Use Bluetooth when the cloud
is down** off in **Settings → La Marzocco Cloud → Machine power**.

### Can I use Quick rinse on the Linea Mini or Linea Mini R?

Yes. Both machines rinse by themselves when you flick the paddle on and back off
within about a second, and you choose how long in the La Marzocco app.

**Linea Mini R:** Quick rinse is on, and you can
[let the machine do the rinse](settings/quick-rinse.md#let-the-mini-r-do-the-rinse). A
new installation starts that way. Your rinses show up in History, and a
[double flick](settings/quick-rinse.md#rinse-and-turn-the-machine-off) can turn the
machine off after one. If you prefer the controller's rinse, turn off **Let the Mini R
do the rinse** in **Settings → Shared settings → Quick rinse**.

**Linea Mini:** [Quick rinse](settings/quick-rinse.md) is off, so a flick stays the
machine's and History doesn't show it as a rinse. Turn on **Quick rinse** if yours is an
older Mini without a rinse of its own, or if you prefer the controller's. It also lets you
turn the machine off with a double flick. The controller then keeps the group running for its
own rinse time, so the machine's rinse no longer starts.

Your choice is kept across restarts and updates. To build firmware for a Linea Mini that
starts with Quick rinse already on, after a fresh installation or a factory reset, add the
rinse flag to the build:

```sh
./scripts/dev build \
  --hardware esp32-s3-relay-x1-speaker \
  --machine la-marzocco-linea-mini \
  --flags "-DOPEN_BREW_BY_WEIGHT_DEFAULT_RINSE_ENABLED=1"
```

Use `--machine la-marzocco-linea-mini` for the Linea Mini.

## Safety and diagnostics

After a watchdog/panic reset, the relay is forced open and the interrupted shot
does not resume. Persistent hardware/feedback faults may still block starting.
An open K1 cannot stop a welded contact; see [isolation](HARDWARE.md#isolation-must).

The **Diagnostic** page is always available at the address `/diagnostic`, also in
compatibility mode. **Admin → Web UI → Show diagnostic page** only shows or hides
its tab in the menu. Its measurements keep recording either way.

While the page is open, its **States**, **Machine I/O** and **Scale** sections,
including the scale's timer, update several times per second. You can follow the relay,
the switch, the cup and the weight without reloading. Every other section refreshes
every few seconds. The page finishes loading when those sections have arrived.

New log entries appear automatically while Diagnostic is open, and leaving the page
stops its live updates. Each time you open the page, the log starts over with its
newest 500 lines. Scroll up to bring in older ones, 500 lines at a time.

Tap **Subsystem** to follow one topic, or several at once: the list says what
each covers, such as **machine** for the machine's power and boilers or **shot**
for everything a shot goes through. **Search the log** keeps the lines with that
text, and **Time since start** shows each line's time since the controller
started, in thousandths of a second, to compare events that fall in the same
second. A new controller keeps events from **Info** up; one updated from an
earlier version keeps its **Kept in memory** level, so check it in **Logging
settings**, and pick **Debug** there before reproducing a problem. A line that ends in `...` was longer than
the log keeps. The log also
shows warnings and errors from the device's built-in system components — for
example, the exact reason a secure connection to the La Marzocco cloud
failed — so you can troubleshoot from the browser without opening the machine
or connecting a USB cable. After a crash, a watchdog reset or a restart, the
log starts with the last warnings and errors from before it, marked **Before
the restart**, so you can see what went wrong; a power cut loses them. If the
connection drops, the interface reconnects and reloads current readings. To
share a section, press and hold its name to copy its contents.

In **NVS**, unavailable entry and namespace measurements appear as a dash,
so a failed measurement is not mistaken for an empty store.

**Diagnostic → Shot storage** shows how the space for shot curves and traces
is used. It is read when you open the section, and not while a shot is
brewing or waiting for its last drips: opened then, it fills in by itself
once the shot is over. If the controller is busy for another reason, try
again in a moment. **Used by shots** is the space your stored shots take out of the
total, split into good and bad shots under **Shots stored**; **Oldest stored
shot** is how far back their curves and traces go. **Average shot** is the
typical size of one shot and roughly how many fit, never more than the 1,000
shots the history keeps. **Traces** counts the
stored traces and how many had events left out. **Traces without a shot** are
traces of shots the history did not keep and of shots interrupted by a
restart; the newest 16 are listed by their startup number at the end of the
section, where you can download each, and the section says when there are
more. **Deleted shots, freed when
recycled**, **Overhead** and **Never used** account for the rest of the
space: deleted shots' records stay until the oldest space is reused.
**Waiting to be saved** is a curve or trace saved right after its shot, and
**Traces not saved since restart** counts traces lost because shots followed
each other so closely that the controller had no moment to save them. **Last error** names the last storage failure, if
any.

**Diagnostic → Scale recording** records what the scale actually sent and
what the firmware decided about it. Press **Start** before reproducing a
problem — for example a wrong tare or an unexpected cup event — and **Stop**
when done; **Download** saves a plain-text trace and **Delete** removes it.
A recording keeps running while you leave the page and works with or without
a shot in progress. Every decoded weight is kept exactly as received —
including identical, negative, and rejected readings — together with the tare,
cup, touch, and first-drop decisions taken around it, so a support
conversation can point at one line instead of guessing. Starting a new
recording replaces the previous one, which is stated next to the buttons.

A recording keeps going until you stop it, or until the scale switches off or
stays away for 30 minutes; a connection that only drops for a moment keeps it
going, and a shot in progress is always recorded to its end. Once its space is
full, the oldest records make room for new ones, so it always holds the most recent stretch: about
25 minutes with an idle scale, and less during busy shots. **Time covered**
shows how far back the held records go, and **Capture capacity used** says how
many older records have already been overwritten. **Elapsed** is the time
since the recording started.

You can press **Download** while a recording is still running: you get
everything it holds at that moment and it keeps recording. If you press
**Stop**, the newest part of the recording that fits the controller's storage
is saved and survives a restart once it reports as **Saved**. Losing power
before then loses that recording. The state also explains recording errors,
such as insufficient memory or a failed save. If saving fails and
**Download** remains available, download the trace before restarting to keep
the recording held in memory.

Turn on **Start a new recording each time the scale connects** to keep a
recording running without remembering to press Start. Switching the scale on
then starts a fresh recording that replaces the previous one, as does a scale
coming back after 30 minutes or more away. When the connection only drops for
a moment, the current recording continues, so the drop itself stays in the
trace; nothing restarts during a shot. Download what you need before you
switch the scale back on.

While a recording runs, **Home** shows a yellow **Scale recording in
progress** card with **Stop** and **Download**. Once it has stopped, the card
reads **Scale recording ready** and offers **Delete** and **Download**
instead; Delete asks you to confirm first and becomes available once the
recording is saved. Downloading or deleting hides the card in that browser
until the next recording. Its **×** only puts it aside in that browser: it
comes back after your next shot, or when the recording stops. Download works for whoever is using the controller,
while Stop and Delete need the same access as the Diagnostic page's buttons.

On a 16 MB controller, **Diagnostic → Misc → Coredump** shows how many complete
crash records are saved, up to two. Their **Download**, **Empty** and
**Crash test** links stay dimmed until you unlock Admin, because a core dump
can hold private data such as passwords. The browser
saves a `.tar.gz` file when gzip is supported, or a `.tar` file otherwise.
Extract it with `tar -xzf <archive.tar.gz>` or `tar -xf <archive.tar>`.
Each crash folder contains the raw core dump, a short address list, and a
manifest with the matching firmware ELF fingerprint. Use the ELF from that
exact build when interpreting addresses. A watchdog dump may contain several
tasks; the short address list describes only the panic callback's view.
The archive can contain passwords or other private data, so share it only with
someone you trust. Downloading does not delete records; before the archive is
built, each saved dump is checked against its stored fingerprint, and a record
that no longer matches is left out (the count drops accordingly). **Empty** asks for
confirmation and permanently removes them; a full factory reset does too.
An incomplete panic or a reboot loop before the record is copied can leave
fewer than two records. The screen reports an error if a temporary dump cannot
be archived. The 8 MB profile does not offer persistent crash downloads.

After every crash, the next startup adds a `crash capture` row to the log and
the audit log. It says whether the core dump was saved and, if not, why: a
dump that failed its check or could not be copied, or none written at all
(ESP-IDF explains that last case only on the USB console). When no dump keeps
the crash, the row and up to three `frames` rows that follow it hold the
crash address, the backtrace the panic callback saw, and the start of the
firmware ELF fingerprint, enough to decode the crash with the ELF of that
exact build. When a watchdog reset the chip by itself before the panic
handler could finish, the row says so: no dump could have been written.

To check that crashes are recorded, unlock Admin and choose **test** next to
the Coredump count. Pick one of two tests and confirm:

- **Interrupt watchdog**: one processor core freezes. After the restart, the
  log shows `reset reason Interrupt WDT`, a `crash capture` row that says the
  core dump was saved, and the Coredump count goes up by one.
- **Hardware watchdog**: both cores freeze, so the chip resets before anything
  can be saved. The log shows `chip: TIMG1 watchdog` and a `crash capture` row
  saying the watchdog reset the chip before the panic handler finished.

The controller waits until no shot or cleaning is running, never brews during
the test, and is back on Wi-Fi in about a minute. A `crash test` row in the log
marks the crash as one you asked for. The test is offered only while the
archive has room, so it never replaces a real crash record: download and empty
the archive first if it already holds two.

If Wi-Fi, the scale or the machine cloud connection drops out intermittently,
memory may be fragmented rather than short. **Diagnostic → HEAP → Heap map →
download** saves a `heap-map.csv` file listing every block of the controller's
internal memory, used or free, at the startup moments that decide its layout
(before and after Wi-Fi starts, the first cloud connection, the end of
startup) and right now.
Attach it to your report along with the diagnostic export. While a shot is
brewing, the file contains only the startup moments.

To report an issue, include the firmware version, board and machine type, scale
model and firmware, the exact gesture and settings, and the redacted diagnostic
export. Never include passwords or webhook secrets.

The export's `audit` section lists rare faults and events the firmware kept aside from
the rotating log, which helps when the problem happened hours or days earlier. You'll
find the same records in **Diagnostic → Audit log**. They survive restarts, and the
newest come first, five at a time.

Each row tells you what happened in plain words, such as how low the memory fell or
which task held a lock too long. Tap a row to see the complete detail. A slow
control-loop entry also names the CPU speed, the tasks that held each core and what
the controller was doing at that moment.

Some rows are there to give you context, and they appear in a lighter color so warnings
and errors stand out:

- **Restarts:** a `firmware boot` row has the version, the reset reason and how long the
  previous run lasted. It also names what asked for the restart, such as a firmware
  update, the Restart button or low memory, with the chip's own reset cause in
  parentheses.
- **Updates:** one row for each step, from upload started and image staged to boot image
  switched and image confirmed.
- **Your machine:** on a connected La Marzocco, each time it turned on or went to
  standby, what caused it, and each return after losing its connection.
- **Your scale and Wi-Fi:** each time they connect or disconnect. See
  [The scale disconnected](#the-scale-disconnected) and
  [Wi-Fi drops now and then](#wi-fi-drops-now-and-then).

Phone screens leave out the level column, but you'll see it in the unfolded detail. A
missing time means the controller's clock wasn't set yet, as happens after a power cut.
The next `clock set` row tells you when that start was.

**Download** saves the whole audit log as a text file, and **Delete** there removes the
records for good, just like the `AUDIT_CLEAR` USB command. The file includes the name of
your Wi-Fi network and the addresses of your access points, which can reveal where you
live. The diagnostic data and the log history you download include them too. The Web UI
reminds you before it saves any of them, so read the file and hide what you want to keep
private before you share it.

When you're chasing a problem, **Hunt 30 m** adds a few extra debug events to the audit
log for thirty minutes, so you can catch a rare sequence. It ends by itself and never
changes how the machine is controlled. [USB HEALTH](SERIAL_CLI.md#diagnostics) and
[shot history](features/shot-history.md) help explain what you see.

A `stale scale event rejected` entry means an old weight update or scale
command was ignored. Its detail names the rejected item and reason; `gen(e/n)`
and `disc(e/n)` compare the event's link identifiers (`e`) with the current
link (`n`).
This is routine briefly after a scale disconnects or reconnects, so it is
logged as information rather than a warning.

A `PSRAM ECC detected … memory error(s)` warning means the controller's
external memory returned a faulty value and its error correction caught it.
**Diagnostic → Flash and PSRAM → PSRAM ECC** counts these errors since the last
restart. An isolated warning needs no action. Repeated warnings often point to
heat: check the temperature around the controller, its enclosure, and its
mounting inside the machine, and include the warning lines when you report
the issue.

## Where to change it

Use the [settings index](README.md#settings) for parameter references,
[OTA troubleshooting](features/ota.md#session-start-troubleshooting) for update
errors, and [webhook troubleshooting](features/webhooks.md#troubleshooting)
for delivery problems.
