# La Marzocco Linea Micra

Firmware built for the **La Marzocco Linea Micra** shows its controls in
**Settings → La Marzocco Cloud**, between Presets and Shared settings. Other
machine profiles omit the section and its diagnostics.

The controller follows your machine through La Marzocco's cloud service, which
leaves its Bluetooth to your scale. If the cloud stops answering, it can talk
to the Micra over Bluetooth until the cloud is back: see
[When the cloud is down](#when-the-cloud-is-down).

## Connect an account and select a machine

Open Brew by Weight must be connected to your normal Wi-Fi network in station mode.
While the setup network is open or the controller isn't on your home Wi-Fi,
**Sign in** is unavailable and a note explains why.

1. Enter the email address and password you use in the La Marzocco app.
2. Choose **Sign in**, or press Enter in either field. The form makes way
   for a short progress list — **Signing in**, **Finding your machines** and
   **Connecting this controller** — where the current step spins and each
   finished one turns green. The section title shows **Connecting…**
   meanwhile.
3. If the account has one Linea Micra, that's it: the controller connects to
   it and saves the recommended options right away, without asking you to
   choose. This also happens if you reopen Settings while a single machine is
   waiting to be selected. If saving it fails, the machine is offered for you
   to select instead.
4. If the account has several, each machine is listed with its name and serial
   number. Choose the one this controller is paired with and select **Use this
   machine** (or press Enter), or **Cancel** to sign out again.

If the sign-in fails, the form returns and the line under **Sign in** says why in plain words — for
example, when La Marzocco doesn't accept the email and password or the account
has no Linea Micra — and the password field is ready for another try. The
password is cleared after every attempt.

Before an account is connected, only the sign-in form is shown. Once a machine
is selected, the form is replaced by the connected machine — its name and
serial number with a **(Change)** link, a coloured status pill, and your
account email with a **(Disconnect)** link. A short note confirms that the recommended
options are on; it goes away as soon as you change one of them.

The status pill shows the most important thing to know right now:

| Pill | Colour | Meaning |
| --- | --- | --- |
| **Ready** · Set to 93.5 °C | Green | The machine is on and up to temperature. |
| **On** · Set to 93.5 °C | Green | The machine is on; its readiness isn't known yet. |
| **Heating up** / **Steam heating up** | Amber | The machine is on and still reaching temperature. |
| **No water** | Red | The machine reports an empty tank. |
| **Standby** | Grey | The machine is in standby. |
| **Machine offline** | Amber | La Marzocco reports the machine itself as disconnected. |
| **Cloud unreachable** | Amber | The controller can't reach La Marzocco right now. |
| **Waiting for the clock** | Amber | Sign-in waits for the controller's clock to sync. |
| **Account not accepted** | Red | La Marzocco no longer accepts the saved account; disconnect and sign in again. |
| **Paused during Wi-Fi setup** | Amber | Cloud checks wait while the setup network is open. |
| **Power state off** | Grey | **Show power state** is off. |
| **Power state unknown** | Grey | No reliable reading yet. |

The brew temperature is added while the machine is on, and **Paused during
shot** while cloud requests wait for a shot with a connected scale. Hover over the pill to read the full
explanation of a problem.

### Recommended options

A new controller, or one that was factory reset, starts with every option on
except **Turn the Micra on with the scale**, which you switch on deliberately
because it starts heating the machine even when you're not next to it.
**Standby when the scale turns off** starts with a 15-second delay. Updating the
firmware keeps the options you already saved.

### Change the options

The options are grouped under **Machine power**, **Scale automations** and
**Presets**. Like everything else in Settings, each option is saved as soon as
you change it. **Sign in**, **Use this machine**, **(Change)** and
**(Disconnect)** are actions of their own and also take effect immediately.

The three options that rely on **Show power state** are listed under it.
**Turn the scale off with the Micra**, under **Scale automations**, relies on it
too. When **Show power state** is off these options are dimmed and can't be
changed, but keep their choices.

### Change machine

Choose **(Change)** next to the selected machine to see the machines on your
La Marzocco account, pick the one this controller should follow, and select
**Use this machine**.
You don't need to sign in again, and your option choices carry over to the new
machine. Until you confirm, the controller keeps working with the machine it
already has; **Cancel** takes you back without changing anything.

If your account has only one Linea Micra, the list shows just that machine and
there is nothing to change. The controller asks La Marzocco for your machines
only when you choose **(Change)**; opening Settings never does it on its own.
If La Marzocco does not answer, it tries again a few times over about 20
seconds before showing an error.

### Disconnect

Choose **(Disconnect)** next to your account email to remove the saved credentials and selected machine and
stop cloud checks; the sign-in form returns. Your option choices are kept for
the next connection. Saving options does not sign in again, validate the cloud
account, or reload the machine list. A very long machine name is shortened to
48 bytes, and a machine without a name is listed by its serial number.

The email, password, selected machine, and device installation key are stored
in the controller so it can sign in again after a restart. Settings and
Diagnostics show the saved email as a read-only value; the password, installation
key, and short-lived access and refresh tokens are never returned by the Web UI
or diagnostics. The access token is reused and renewed after 50
minutes; if the cloud rejects it, it is discarded and acquired again on the
next attempt. Authentication, machine commands and the initial state read use the
cloud API, reusing its secure HTTP connection when possible. Renewing the token
does not interrupt live updates: the connection stays open the whole time. **Disconnect**
removes the saved account credentials, installation key, selected machine,
cached list, in-memory session tokens, and cloud connection.

Scheduled reads and cloud failures do not disable **Disconnect** or the
Micra options. Disconnect only forgets the saved integration; it does not send
a live command to the machine.

The cloud interface used by the La Marzocco app is not a documented public API
and can change independently of this firmware. A cloud outage or API change
affects Micra monitoring, but never scale operation, paddle handling, relay
safety, or local shot control. Much of that monitoring continues
[over Bluetooth](#when-the-cloud-is-down) during an outage.

### When La Marzocco updates its terms

From time to time La Marzocco publishes new terms, and its cloud stops
answering for your account until someone accepts them. The La Marzocco app
asks you to accept them the next time you open it (usually right after an app
update). Until then, the controller, Home Assistant, and anything else that
uses your account can't see or turn on your machine.

When this happens, Home shows a card that stays until the terms are accepted,
and the machine row and the cloud icon in the header read **Terms not
accepted**. Meanwhile the controller keeps checking only at its slow pace
after a failure, with a single short request each time.

Nothing at the machine tells you this happened. To hear about it on your phone,
even with the app closed, see
[La Marzocco terms](../features/notifications.md#la-marzocco-terms).

You have two ways out:

- **Open the La Marzocco app** and accept the terms there. This is the
  recommended way, because the app shows you the text you are accepting. The
  controller notices at its next check and the card goes away on its own.
- **Choose Accept here** on the Home card to accept from the controller and
  use the machine right away. The controller accepts only the required terms;
  the optional marketing and profiling consents La Marzocco asks for alongside
  them are always declined. La Marzocco's cloud doesn't say which version of
  the terms is pending, so the controller can't show you their text: read
  them in the app or on La Marzocco's website if you want to know what they
  say.

Accepting applies to the whole La Marzocco account, so it also brings back
Home Assistant and any other app that uses the same account.

### When La Marzocco refuses your account

If La Marzocco stops accepting your account for any other reason, Home shows a
card that says so and stays until the account works again. The machine row
and the cloud icon in the header read **Account not accepted**. A one-off
refusal, such as an expired session, never shows the card: the controller
signs in again first, and the card appears only if that fails too.

- **Couldn't sign in to La Marzocco** means it turns down the saved
  email and password, usually because the password was changed. Check that
  they work in the La Marzocco app, then choose **Check account** and sign in
  again. Until you do, the controller does not try that email and password
  again, even after a restart, so La Marzocco has no reason to lock the
  account.
- **Your La Marzocco account can't use this machine** means the account no longer has
  access to the machine. Open the La Marzocco app with the same account, make
  sure your machine is listed and nothing is waiting for you there, then
  choose **Check account**.

The controller never retries a refused password on its own, so your La
Marzocco account is not locked by repeated attempts.

## When the cloud is down

Your internet can fail, La Marzocco can have an outage, or it can stop accepting
your account. With **Use Bluetooth when the cloud is down** on, in **Settings →
La Marzocco Cloud → Machine power**, the controller then talks straight to your
Micra over Bluetooth. It's on by default, works without Wi-Fi, and goes back to
the cloud by itself.

There is nothing to pair. While the cloud works, the controller gets the key to
your machine from La Marzocco and recognizes the Micra nearby as it looks for
your scale. That needs your account connected once and the controller within
Bluetooth range of the machine. **Diagnostic → La Marzocco Bluetooth → Setup**
says **Ready** when both are done. If it keeps waiting to find the machine, turn
your scale off for a minute or two: the controller only looks while no scale is
connected. It needs to find the machine just once.

After an outage starts, expect about a minute before Bluetooth takes over. The
machine icon in the header then carries a Bluetooth mark, and Home says
**Bluetooth** beside the machine's state.

| Over Bluetooth | What you get |
| --- | --- |
| Machine on or in standby | Works, read every 10 seconds except during shots with a scale |
| Turning the machine on and off | Works from Home, Home Assistant, the scale, the standby rules and a double flick of the paddle, with the same permissions and limits as always |
| Paddle wake gesture | Works |
| A preset's brew temperature | Works |
| A preset's steam settings | Waits. Choose the preset again once the cloud is back |
| Boiler readiness | Shows the cloud's last estimate, marked as such |
| Automatic backflush and its alert | Needs the cloud |
| Signing in and choosing another machine | Needs the cloud |

Your scale always comes first. During a shot with a scale, until the final
weight is taken, the controller disconnects from the machine and Home keeps
showing its last state; it connects again right after. Without a scale it stays
connected. The machine is never switched or adjusted during a shot or a rinse,
and Bluetooth work for it gives way while a scale connects.

When the cloud returns, the controller checks that it agrees with the machine
for at least a minute before it closes the Bluetooth connection, so the state you see
doesn't jump. If the cloud works but reports **Machine offline**, the
controller doesn't switch to Bluetooth: check the machine's own Wi-Fi.

### Use the La Marzocco app during an outage

The Micra accepts one Bluetooth connection at a time, so the La Marzocco app
can't reach it over Bluetooth while the controller is connected. Tap the machine
icon in the header and choose **Free Bluetooth for 5 minutes**. The controller
lets go at once and comes back after five minutes if the cloud is still down.

If you would rather always leave the machine's Bluetooth to the app, turn
**Use Bluetooth when the cloud is down** off. During an outage the controller
then shows the machine's last known state for 15 minutes, and after that the
state is unknown.

## Monitor machine power state

Enable **Show power state** to follow the machine through live updates from
the La Marzocco cloud. Each time the live connection starts, the controller
also reads the current state once, so Home is right from the start; a
reconnect repeats that read, and newer power updates take priority over it.
Earlier firmware also offered a periodic check every 30 seconds; a controller
that used it keeps it until you next choose **Save La Marzocco settings**,
which switches it to live updates.

Both wait for station Wi-Fi, a synchronized clock and a closed setup access
point. Once open, the live connection stays open through shots and while the
controller finds and connects to a scale. During a shot with a connected
scale, it goes quiet so the scale has the radio to itself: La Marzocco updates
pause from the start of the shot until the pump stops, then resume at once, and
the machine's state arrives within a few seconds. Shots without a scale keep
receiving updates throughout. If monitoring needs a new connection during a shot
with a scale or while a scale connects, it waits until that activity and the
scale's communication pause have ended. Wi-Fi and the local Web UI remain
available.
Micra API requests, including sign-in, Refresh and machine commands, wait
through scale connection. During a shot with a connected scale, API requests
pause and reads wait; if the shot is recognized as a
[quick rinse](quick-rinse.md), that pause ends. Starting any shot cancels
pending power commands, including shots without a scale. Requests already in
progress are canceled by the cloud worker as soon as it observes the pause;
local control never waits for that cancellation.
Paddle wake gestures and starts blocked by a guard keep observation connected;
they do not count as shots or rinses.

Home shows **Power** as **On**, **Off**, or **—** when unknown.
An active local estimate appears as **On, not confirmed yet** or **Off, not confirmed yet**.
If observation pauses during that estimate, its effective value stays on screen
with stale quality until a fresh power update arrives after reconnection.
Connection or temperature updates alone cannot confirm power.

The same state, optimistic estimates included, guides
[Idle power saving](power-management.md#linea-micra-power-state): while the
machine is on the controller keeps its processor at its working speed, and
once the machine is off it starts saving energy straight away instead of
waiting for the five-minute cooldown. While the connection to the machine is
lost, the last known state stands in for 15 minutes, then counts as unknown.

Diagnostics → Machine distinguishes the last observed mode from its quality:

| Micra response | Displayed state |
| --- | --- |
| `StandBy` | OFF |
| `BrewingMode` | ON |
| `EcoMode`, missing or unsupported mode | UNKNOWN |

In WebSocket mode, the initial API reading stays current while the subscription
remains healthy, even if the machine sends no power update for several minutes
or hours. The next power update replaces it. Diagnostics shows the source beside
**Mode**, for example **StandBy (API)**, **StandBy (WebSocket)** or
**StandBy (API via WebSocket)**. The last label means the initial API reading
requested when the WebSocket subscription starts; a later manual API read shows
**API**. The sample age keeps increasing; unrelated messages do not reset it.
An explicit machine-offline report, a lost subscription or a lost Wi-Fi link
keeps the last value as a stale estimate for 15 minutes; moving the paddle
tells the controller the machine is on and restarts that period. After it the
state is unknown. When the controller is the one that can't reach the cloud,
[Bluetooth](#when-the-cloud-is-down) usually replaces the estimate with a real
reading within about a minute. When the machine comes back online, La Marzocco sends its
full state over the WebSocket, so no extra API reading is needed.

In API mode, power evidence becomes stale after 30 seconds. API failures use
four attempts with 3, 6 and 9 second delays. Regular API polling resumes its
30-second cadence after exhaustion; the last reading stays on screen as a
stale estimate for the same 15 minutes, with the error in the status pill and
the Web UI log. A failed WebSocket initialization does not
start recurring API polls or discard valid power updates already received.
WebSocket losses retain the last effective value as stale and reconnect right
away, then retry after 1, 3, 6, 9 and 60 seconds, 2 minutes, and then every 5
minutes until the cloud answers. In both modes,
rejected credentials (for example after changing the La Marzocco password)
stop automatic sign-in attempts so the account is not locked by repeated
failures. Reconnect the account with the new password, or use
**(Refresh)** once the password is fixed, to resume.
Pauses and network recovery preserve this authentication stop; they do not
restart automatic sign-in attempts.
**(Refresh)** adds a gated dashboard read. It follows the same shot, scale,
clock and post-wake rules; it does not enable continuous API polling in
WebSocket mode.

**Machine cleaning** is available through WebSocket only. It shows **Inactive**,
**Waiting for paddle**, **Cleaning in progress**, or an unknown reported value.
The row identifies its last update and marks retained values stale when the
stream is paused or the machine is offline. API mode shows that cleaning is
unavailable. A cloud cleaning update never starts the machine or turns an
existing shot into backflush. Transitions while the stream is paused for
maintenance or waiting to reconnect may be missed.

### Through a companion

With [Open Brew by Weight Companion](../features/companion.md) connected and
its La Marzocco switch on, the companion can keep the La Marzocco connection
for the controller. Everything above works the same way: Home, power, boiler
readiness, cleaning, wake gestures, preset temperatures and scale-driven power
commands. The difference is that the controller itself no longer talks to the
La Marzocco cloud; it receives the machine's state from the companion and
sends its commands through it, which leaves more of its Wi-Fi and memory for
your scale. During a shot with a scale the companion stays quiet as well: the
machine's updates wait out the shot and the newest one arrives right after, so
those seconds of radio belong to your shot.

You do not need to do anything. The controller hands over only when nothing
is happening: no shot, no scale connecting, no cleaning cycle and no machine
command on the way. If the companion goes away, the controller reconnects to
La Marzocco on its own. During a shot with a scale it waits until the shot is
over, exactly as it does today; otherwise it reconnects right away. Either
way, the companion takes over again at the next quiet moment. If the
companion keeps dropping, the controller stays on its own connection for five
minutes before trying again.

Signing in, choosing a machine and **Disconnect** always happen on the
controller. The companion receives the new account automatically, encrypted,
and forgets it when you disconnect or turn its La Marzocco switch off.

Automatic backflush keeps every safety limit when the companion carries the
cleaning updates: if the companion or its La Marzocco connection is lost
during a cleaning cycle, the cycle stops just as it does when the controller
loses its own connection.

The Web UI log records each change of route and why the controller is using
its own connection, for example **La Marzocco route companion -> direct
reason=link_lost**. Only an unexpected loss of the companion is a warning;
planned switches, such as before a firmware update, are informational. When
the companion went quiet, the line also says for how long (**reason=ping_missing
silent=30012ms**), and if its next check-in arrives soon after, a **companion
ping late** line shows how late it was: a slow network then looks different
from a companion that stopped.

La Marzocco ends the companion's connection now and then, and the companion
opens a new one. The log shows this as **companion feed reset**, followed by
**companion feed restored after 2500 ms** once the machine's state is current
again. Both lines are informational. If the state does not come back within 30
seconds, the controller switches to its own connection.

## Boiler readiness

While the machine is on, La Marzocco's cloud reports whether each boiler is
still warming. Home uses that instead of assuming: the machine row reads
**Heating up** while the brew boiler heats, **Steam heating up** once shots
are possible but the steam boiler is still below temperature, and **Ready**
only when both boilers report ready. When the water tank needs refilling the
row reads **No water**, and while a wake-up is still being confirmed it
shows a plain **On** rather than claiming readiness.

Next to that state, the row shows how many minutes are left while either boiler
warms up, using the machine's own estimate. Once the machine is ready, it shows
the brew temperature the machine is set to instead. When there is nothing to
show, the row shows a dash with a short note: **Turn on to brew** while the
machine is off, **Refill the tank** when it needs water, and **Starting up**
while a wake-up is still being confirmed. The Micra doesn't
share its live boiler temperature, so Home never shows how hot it is right now.

The open machine panel adds one row per boiler. Each shows its state and,
while heating, the machine's own estimate of the time remaining, for example
`Warming up · ready in ~6 min`. The estimate counts down on the screen without
extra network traffic. While the brew boiler warms up, a notice at the top of
Home says the same, for example **Machine warming up · ready in ~6 min**, so you
don't need to open the panel. The steam row also shows the steam level (1–3),
whether it was set in the La Marzocco app or by a preset's **Steam power**, and
**Off** when the steam boiler is off, for example after choosing a preset that
turns it off. The Micra controls steam by level rather than by temperature;
the current temperature of either boiler is not available through the cloud
service.

Diagnostics groups every machine-reported state under **Linea Micra**:
readiness, power state, observed mode, both boilers (with the brew target
temperature and remaining estimate), water, cleaning, and observation quality.
Connection and account details stay in **La Marzocco cloud**.

The ready time is La Marzocco's estimate, and a machine that is still warm can
be ready well before it. To check what the cloud reported, the Web UI log
records every change of either boiler's state or estimate, for example
**La Marzocco boilers brew=heating_up ready_in=1140s steam=off ready_in=none**.

These states are informational. Nothing about paddle handling, guards, brew
control, or how the machine is turned on and off changes with them. In API
mode the same states arrive with each dashboard read instead of as live
pushes.

### Automatic backflush

With firmware enabled, WebSocket monitoring can supervise the automatic
backflush selected in the La Marzocco app. Follow the machine's cleaning
instructions and prepare the machine before requesting the program.

1. Leave the paddle OFF and request automatic backflush in the app.
2. Wait until Home reports **Backflush ready. Turn the paddle on.** Then move the
   paddle ON within the opportunity offered by the app. A short call on the
   buzzer announces the same moment, so you don't need to watch the screen;
   turn it off with **Backflush ready** in [Alerts](../alerts.md).
3. Home first shows **Checking backflush**, then **Backflush running**
   when the machine confirms the program. Return the paddle OFF after it ends.

The controller does not reproduce the app's start countdown. Until the program
is confirmed, the usual 60-second protection applies. A qualified confirmation
allows at most **180 seconds from the original activation**, including the time
spent checking. The allowance ends as soon as the controller receives a state
outside backflush in progress. It also opens the activation circuit on loss of
supervision, a safety stop, or paddle OFF. The circuit opens at 180 seconds even
if the reported program is still running.

If the request ends before confirmation, the circuit opens and History records
**Other**. If the connection was just established, or a previous request was
interrupted, Home may ask you to cancel and request backflush again in the app.
That prevents an old request from receiving the longer allowance. An
unconfirmed or ambiguous activation never receives 180 seconds. When the
physical paddle remains ON after any stop, return it OFF before trying again;
restoring the connection cannot restart the machine.

Automatic backflush needs the cloud; it isn't available over Bluetooth. If the
connection to La Marzocco drops while a backflush is requested or
running — your router, the internet or the cloud goes down — the controller
stops supervising it and, for three minutes, the longest a cleaning program can
run, it does not start the machine. After that the paddle works normally again,
with the usual protections, even while the connection is still down. If the app
still shows the backflush request once the connection returns, cancel it and
request it again.

The same three-minute limit applies if La Marzocco reports a cleaning status
the controller does not recognize, for example after an update to the
machine or the app, or stops reporting the cleaning status at all. The log
names an unrecognized status, so it can be supported in a later firmware
version, and says when the status is no longer reported.

Disabling observation, switching to API monitoring, or changing the connected
account or machine ends supervised backflush. Return the paddle OFF before
starting again. The previous cleaning request does not keep ordinary operation
blocked after that configuration change; the normal 60-second protection applies.

Backflush works without a scale. A connected scale keeps receiving weight, and
can reconnect during the program; backflush does not tare it, run its timer, or
add a shot to Stats. WebSocket monitoring continues throughout. Temperature
changes wait while cleaning is pending or active, and pending automatic machine
power commands are canceled. A start can be refused if a machine command is
still finishing, the cloud session needs renewal, or the controller is busy
with the cloud connection at the very moment you move the paddle. The machine
never waits on the cloud: return the paddle OFF and move it ON again.

History records a confirmed activation as **Backflush**, including an
interrupted one. Its duration is the time the activation circuit was enabled;
the record does not certify a successful cleaning, and it is separate from a
[guided cleaning](../features/guided-cleaning.md)'s **Full clean**. Cloud updates can arrive
late, so opening follows the received state, manual stop or local safety limit,
not a guarantee of simultaneous physical completion. With firmware enabled,
API monitoring and other machine profiles retain their normal 60-second cap.
[Compatibility mode](firmware-mode.md) mirrors the physical paddle without a
duration cap and does not supervise automatic backflush.

### Guided cleaning with cleaner

Automatic backflush runs the program set in the La Marzocco app. For the full
cleaning routine from the Micra's quick start guide, with cleaner, a flush and
a ten-cycle rinse, use [guided cleaning](../features/guided-cleaning.md) from
**Admin → Maintenance** instead. It needs no La Marzocco connection: you move
the paddle, and the controller times every cycle and tells you when to change
the basket.

### Cloud diagnostics and logs

**Diagnostic → La Marzocco cloud**, immediately above **Compile flags**, shows the saved
account email and the active selected machine. The email is visible to anyone
who can view diagnostics. The panel also shows the most recently completed
cloud call: its start date and time in UTC, API name and HTTP method, result,
HTTP status when available, and duration in milliseconds. Duration helps spot
slow cloud connections. Before the first call, the panel reads **None yet**.
WebSocket connection state appears separately, including whether the live
connection is receiving updates or closed, along with retry time, message/power/pong ages, payload receive and
transmit rates, totals, errors and stop latency.
Two counters distinguish **Planned connections** from **Unexpected
reconnections**. Planned connections include the normal initial
connection and resumes after maintenance and account or monitoring changes.
Shots, scale connections and session renewal keep the existing connection. Unexpected recoveries follow Wi-Fi loss, cloud or protocol
errors, or connection and message timeouts, even when the controller closes the
socket to recover. A recovery remains unexpected if a planned pause occurs
before reconnection. Only connections that reach the cloud subscription count;
failed attempts do not. Both counters reset when the controller restarts and
describe WebSocket monitoring, rather than individual HTTP API calls.
Payload byte counts exclude TLS and network overhead.
Connection setup allows up to ten seconds for each transport operation, so a
slow secure connection has time to complete. A connection error adds a warning
to the log with HTTP, TLS and socket error codes, without credentials or payloads.
The last completed HTTP call stays visible during the next request; this history is
kept until the controller restarts, including after Disconnect.

Each request logs its method and route when it starts, then its API name,
matching request ID, duration, HTTP status, and result when it finishes. These
entries are under **machine_link** in the serial and Web logs and respect their
configured log levels. Request starts, successful calls and cancellations use
**Debug**; temporary connection, session, rate-limit, or server failures use
**Warning**. Permanent rejections, invalid or oversized responses, and request
setup failures use **Error** and are also kept in the audit log.
Routes replace the machine serial with `{serial}`; logs never contain account
credentials, tokens, or response bodies. The transient `HTTP_CLIENT` header-wait
warning is hidden from serial output. Use the final result to tell whether the
call failed, even if the server returned HTTP 200.

UNKNOWN is treated like ON for paddle behavior. It never qualifies a wake
gesture, so brewing and rinse behavior remain unchanged when no confirmed ON
or OFF observation is available.

**Diagnostic → La Marzocco Bluetooth** shows the same for the
[Bluetooth connection](#when-the-cloud-is-down): where the machine's state
comes from right now, whether the controller is ready to use Bluetooth, the
state of the connection with its signal strength, the last reading, the last command and the
last problem. **Connections since the start** counts the ones made and the ones
lost or failed. Under **Side effects since the start**, both figures stay at 0
while the cloud works; include them in a report if your scale behaves differently after an outage.

The **Tests** buttons there let you try that connection without
waiting for an outage. They use Bluetooth only, one step at a time, and never
during a shot:

- **Connect** and **Disconnect** open and close the connection. One you leave
  unused closes by itself after 10 minutes.
- **Read state** asks the machine whether it is on.
- **Turn machine on** and **Turn machine off** need **Admin → Machine control**.
- **Setup** forgets the machine's Bluetooth address and finds the machine again.
  It needs La Marzocco's cloud working. Keep your scale off until it finishes.

The buttons need Admin unlocked, unless the Diagnostic page is open to everyone.

## Machine-aware scale search

Two switches directly under **Show power state** tie scale
discovery to the machine's power state:

- **Find the scale faster while the Micra is on** — searches more actively for a
  scale while the machine is on, whatever the saved scan mode is.
- **Search for the scale less in standby** — uses less Bluetooth
  scanning time while the machine is off; finding a scale may take longer.

Both start on for new installs and after a factory reset, and start off after
updating from firmware that did not have them; a saved choice is kept across
reboots and updates until you change it. Each option acts only in its own state:
enabling the ON option changes nothing while the machine is off, and enabling
the OFF option changes nothing while it is on. When no matching state is
available — monitoring off, no account connected, the state unknown, or an
unsupported reading — the saved [BLE scan mode](scales.md)
applies unchanged.

The options need **Show power state** on, because they read the
same observed state. With monitoring off both switches are disabled but
keep their saved choices. The options follow the same resolved state Home
shows, including optimistic ON/OFF estimates and values retained through a
temporary connection pause. There are no timers to configure or wait for,
and paddle or scale power events alone never change the search.

The override only changes how hard the controller searches for a scale; it
never stops discovery, powers a scale off, or changes the ESP32's CPU and
radio hardware policy (see [Power management](power-management.md)).

## Recognize paddle wake gestures

Keep **Paddle wakes the Micra** on to use a monitored OFF state. The
last confirmed OFF counts while it is current or stale, so the next physical
paddle ON is then treated only as the Micra's standby wake
gesture. The controller mirrors the paddle through its normal relay safety path,
but it does not start brew or rinse, evaluate or consume guards, command the
scale, play alerts, call brew webhooks, or add shot/rinse
history. The gesture itself never changes scale discovery; the optimistic ON
it produces can select Aggressive searching only when
[Boost scale detection when machine is on](#machine-aware-scale-search) is
enabled. Returning the paddle to OFF opens the relay and ends the gesture,
regardless of how long it was held. History adds one **Power ON** entry with
the gesture's date, time, and duration; Stats remains unchanged.

The OFF→ON edge immediately adds an optimistic ON overlay for at most 60
seconds—twice the normal read interval—and delays the next dashboard read for 15
seconds so the cloud can converge. The overlay makes the operational state ON
without rewriting the last cloud-confirmed OFF classification. **(Refresh)**
waits for the same deadline. A fresh matching WebSocket power update confirms the estimate as soon as it
arrives, usually within a few seconds. A contrary update retains it until the
15-second deadline. At that point, if live updates are connected, their latest
state settles the estimate with no cloud request; only without live updates
does a reconciliation read supply the next confirmed classification. A request
started before the edge cannot publish stale OFF or change the deadline. A
failed read does not extend optimism. A pause retains the effective value until
a fresh power observation arrives, even after the estimate expires. Paddle movement while the confirmed state is ON,
UNKNOWN, or an optimistic overlay is already live does not create or extend
optimism and follows the normal brew/rinse
flow.

This option is independent from monitoring. Turning monitoring off keeps the
saved wake preference, but the effective state becomes UNKNOWN, so wake
recognition is inactive until monitoring produces a confirmed OFF observation.

## Turn the machine on and off from Home

With **Admin → Machine control → Allow turning the Micra on and off** on,
Home shows a power button beside the machine's name: hold it to turn the
Micra on or off, and watch its ring fill while the machine heats up. It is
off by default, needs **Show power state**, and is
separate from the scale options below. See [Machine control](machine-control.md).

## Turn machine on when the scale powers on

Keep **Turn the Micra on with the scale** on to wake the Micra when
you switch the scale on. It is the mirror of the shutdown option above: the
machine turns on — the same wake the La Marzocco app performs — when the
scale comes back from its own power-off. A scale that merely reconnects after
a lost signal, and the first connection after the controller starts, never
wake the machine, so an ordinary reconnect never sends a cloud command. If the
live connection already shows the machine on, nothing is sent either. If the
cloud reports the machine offline (for example, unplugged), the wake is
dropped rather than kept for later, so the machine never turns on long after
you switched the scale on.

The machine is never woken while a shot or rinse is running; that power-on
is ignored completely and nothing is queued for later. Starting a shot or rinse
also cancels a wake that was still waiting to run. A saved, connected account is
required: without one the option stays disabled and has no effect even if it
was on before the account was removed.

If the controller temporarily cannot reach the La Marzocco cloud when the
scale powers on, it tries [over Bluetooth](#when-the-cloud-is-down). If that
isn't possible either, the command stays pending and is retried for up to 2
minutes. Whoever switches the scale on expects the machine to start now, so
after 2 minutes the wake is dropped and the log says so; switch the scale off
and on again, or use Home, once the connection is back. The moment the cloud accepts it, the controller treats
the machine as already on, exactly like the paddle wake gesture, and the
next fresh matching power update confirms that view; a delayed dashboard read
can reconcile a contrary update.
Turning this option off or disconnecting the account cancels a pending
wake.

Turning the scale off and then quickly back on combines naturally with the
shutdown option and its delay: switching the scale off starts the shutdown
countdown, and switching it back on inside the window cancels the shutdown
while leaving the machine on.

## Turn machine off when the scale powers off

Keep **Standby when the scale turns off** on to put the Micra in
standby — the same state the La Marzocco app calls standby — when you switch
the scale off. It reacts only to the scale being switched off by its own
control: a scale that merely loses signal, stops reporting weight, or runs out
of range never turns the machine off.

The machine is never turned off while a shot or rinse is running. If the
scale is switched off during one, that power-off is ignored completely and
the shot finishes with its normal protections; nothing is queued for later.
Starting a shot or rinse also cancels a shutdown command still waiting to run.
If the live connection already shows the machine in standby, or the cloud
reports it offline, nothing is sent. Nothing is sent either when the scale
turned off because the controller switched it off after the Micra went to
standby (**Turn the scale off with the Micra**).

The option only works with scales that report their power-off to the
controller. A saved, connected account is required: without one the option stays disabled
and has no effect even if it was on before the account was removed.

While the option is on, a **Standby delay** choice appears below it:
**Immediately**, **5 s**, **15 s** (the default), **30 s**, or **60 s**. With **Immediately** the machine
goes to standby as soon as the scale powers off. With a delay, the controller
waits that long first, so switching the scale back on inside the window
cancels the shutdown and nothing happens. The delay also covers an accidental
power-off: pick the value that gives you comfortable time to notice and turn
the scale back on.

Turning this option off or disconnecting the account stops any pending
shutdown. If the controller temporarily cannot reach the La Marzocco cloud
when the delay ends, it tries [over Bluetooth](#when-the-cloud-is-down). If
that isn't possible either, the command stays pending and is retried for up to 15
minutes, so a router restart or a short cloud outage still ends in standby (a
shutdown queued while the clock is still synchronizing is also sent as soon as
readiness clears). After 15 minutes the shutdown is dropped and the log says
so: by then the machine may have been switched off and on again in a way the
controller cannot see. The saved
delay is kept with the option so it is restored the next time it is enabled.

The moment the cloud accepts the shutdown command, the controller treats the
machine as already off: the operational state reads OFF for at most 60
seconds—twice the normal read interval—while the last confirmed reading still
says ON, and the next dashboard read is delayed 15 seconds so the cloud can
settle. This mirrors the wake gesture, where the paddle ON is trusted before
the cloud agrees. A matching live update replaces the overlay as soon as it
arrives; after the delay, live updates settle it without a cloud request, and
only without them does the first successful read replace it. If no read succeeds within the 60
seconds, the confirmed ON simply becomes the visible state again until the
next read lands.

## Turn scale off when the machine powers off

Keep **Turn the scale off with the Micra** on and the connected
scale switches itself off once the Micra is confirmed off — after the cloud
dashboard reports standby following a confirmed on state. A stale or
optimistic reading never triggers it, and it happens exactly once per
on-to-off transition, so a flaky connection cannot switch the scale off.

Only scales that accept a power-off command over Bluetooth are switched off.
See [Scales](scales.md#scale-power-off-support) for the explicit list. If the
connected scale does not support the command, nothing is written to it and
the log records a warning that the power-off was skipped; if no scale is
connected at that moment, nothing happens either.

The two directions never loop: this option runs only after the machine is
already confirmed off, so the disconnect that follows the scale powering
down cannot queue another machine shutdown, and the machine going to
standby through the shutdown option above only powers the scale off once.
Neither option acts while a shot or rinse is running.

After sending the scale shutdown command, the controller blocks any later
scale command on that connection. Its BLE library also blocks reads, scanning,
and reconnection for 3,000 ms, beginning before shutdown is submitted and
restarting the interval when the scale's disconnect is observed. Normal
reconnection resumes after that quiet period, without waiting for a second
advertisement.

Like every cloud option, it requires a saved, connected account: without one
the switch stays disabled. The account requirement covers the machine
observation; the scale command itself is local Bluetooth and works with the
connected scale regardless of brand.

## Standby on its own

Two optional rules at the end of **Machine power** put the Micra in standby
when you have finished, so you can leave the machine's own standby timer long
as a backstop. Both are off by default, and both need a connected account and
**Show power state**.

- **Standby after a shot** — the Micra goes to standby a set time after your
  last shot, backflush or guided cleaning: **5**, **10**, **15** (the
  default), **20** or **30 min**. Each new shot, backflush or cleaning starts
  the count again. Rinses and other short paddle uses don't. With a connected
  scale, a long warm-up flush that leaves less than 2 g on it never starts the
  count; if the count is already running, it starts again, so the machine
  doesn't go off as you get ready for the next shot. Without a scale the
  controller can't tell a long flush from a shot, so use a
  [quick rinse](quick-rinse.md) to warm up.
- **Standby when idle** — the Micra goes to standby once nobody has used it
  for a set time: **30 min**, **45 min**, **1 h** (the default), **1 h 30
  min**, **2 h**, **3 h** or **4 h**. Any paddle use counts, rinses included,
  and so does turning the machine on, whether you do it or the machine's own
  wake-up schedule does. Steaming milk doesn't, because
  the controller only sees the paddle. This is the safety net for a machine
  left on by mistake, for example in the morning before anyone pulls a shot.

The delay choice appears while its rule is on and is kept while it is off.
The two rules are independent: whichever runs out first sends the machine to
standby, and both counts end once the machine is off. Choosing a delay that
has already passed sends it to standby as soon as you save.

Both counts also stop when the machine goes to standby for any other reason. That
can be its own timer, the La Marzocco app, Home, the scale or a
[double flick of the paddle](quick-rinse.md#rinse-and-turn-the-machine-off).
Turning it back on starts the idle count afresh.

Set the Micra's own standby time in the La Marzocco app to at least the times
you choose here; otherwise the machine switches itself off first.

The controller never sends standby during a shot, a rinse, a backflush or a
guided cleaning (including the waits between its steps), or while the cloud
reports a cleaning in progress. The one exception is a cleaning started on the
machine that still waits for the paddle after 30 minutes: it counts as
forgotten and no longer keeps the machine on. If a count runs out during one of them, the
standby waits until it ends. Every paddle use starts the idle count again,
and a shot, backflush or cleaning also starts the after-shot count again. A
rinse doesn't, so an after-shot standby that ran out during a rinse goes ahead
when the rinse ends.

The counts live in the controller's memory only. After a restart, the idle
count starts as soon as the controller sees the machine on; the after-shot
count starts with your next shot.

### If the machine stays on

A standby can get lost, for example because the cloud is down and the machine
is out of Bluetooth range. While the
controller sees the machine on and nobody uses it, it asks again every 30
minutes until the machine is off. A new shot, backflush or cleaning ends that
and starts the counts again. A rinse or a warm-up flush only moves an
after-shot standby to 30 minutes after it.

Turning the machine on from Home, Home Assistant, the scale or the paddle also
ends it and starts the idle count again. If the after-shot count is still
running at that moment, it starts again too.

Losing the connection doesn't restart the idle count. For the first 15 minutes
the controller assumes that the machine is still as it last saw it, so the
counts go on as usual. After that it can't tell whether the machine is on: it
sends nothing and waits until it can. From then on it gives you at least 30
minutes, in case you turned the machine on from the La Marzocco app in the
meantime.

When two standbys in a row didn't work, or the controller still can't see the
machine 30 minutes after a count ran out, a card on Home says that the machine
may still be on. It goes away once the machine is off or back in use, or when
you switch off the rule. You can also
[get a notification](../features/notifications.md#machine-left-on).

### Power entries in the log

To see only when the machine went on and off, open **Diagnostic → Log**, tap
**Subsystem** and pick **machine**. Three kinds of line tell the asking, the
sending and the result apart, and typing the first words in **Search the log**
shows just that kind:

| Line | What it tells you |
| --- | --- |
| **Power request:** | Someone or something asked: the Web UI, Home Assistant, the scale, a standby rule, or two quick flicks of the paddle |
| **Power command:** | What happened to that order: sent (over the cloud, the companion or Bluetooth), accepted, confirmed, not needed, retried later, or dropped with the reason (for example `expired`, `shot`, `cleaning` or `activity`) |
| **Power state:** | What the machine itself reports, such as `on -> standby`, once per change |

Commands and changes name their origin:

- **scale**: the scale options above.
- **manual**: Home or Home Assistant.
- **auto_shot**: Standby after a shot.
- **auto_idle**: Standby when idle.
- **double_flick**:
  [Double flick to rinse and turn the Micra off](quick-rinse.md#rinse-and-turn-the-machine-off).

A change can also come from the paddle (**wake_gesture**) or be **external**, from
outside the controller: the machine's own timer, the La Marzocco app or the power
switch. It says how long
after the order it was seen, and where it was read. After each start the first
reading says whether the machine was already on (**first_reading**).

**machine unreachable** and **machine reachable again after … s** mark when the
machine itself lost its connection to La Marzocco. A change that happened in
between is dated when the controller could see it again.

Changes, first readings and returns also go to the
[audit log](../FAQ.md#safety-and-diagnostics), so the history of your machine turning on and off
survives restarts. How the controller reaches the machine (cloud calls,
sign-in, Bluetooth, the companion's route) is under **machine_link**.

La Marzocco's cloud can accept a command that the machine then refuses. With
live updates, the controller notices within moments, writes
**La Marzocco machine refused the power command** with La Marzocco's reason in
the log, and sends the command once more. If the machine refuses it again, the
controller stops and Home keeps showing the machine as it really is.

## Machine settings in presets

**Machine settings in presets** (in **Preset extensions**) adds a **Machine**
group to each preset, between **Recipe** and **Fast shots**. It holds three
settings the Micra receives when you choose the preset:

- **Brew temperature**, in 0.1 °C steps.
- **Steam boiler**, on or off. Turn it off for presets you never steam milk
  with: the Micra is ready sooner and uses less energy.
- **Steam power**, level 1, 2 or 3, as in the La Marzocco app. It is dimmed
  while the steam boiler is off, and the Micra's level is left as it is.

New and factory-reset presets start at 91.0 °C with the steam boiler on at
level 3. Duplicates copy the source preset's values. Turning the option off
or disconnecting the account keeps every saved value.

Only what differs is sent: when the Micra already has a preset's brew
temperature, steam setting or steam level, that setting is not sent again,
and when it has all three nothing is sent at all. The Web UI log lists each
setting sent and notes when a preset needed nothing.

The brew temperature's limits are the ones your machine reports through La
Marzocco's cloud, 80.0 to 100.0 °C on a Linea Micra, so the field appears once
the connected account has read them. The controller never sends a temperature
the machine has not said it accepts: until the machine has reported its
limits, no temperature is sent.

If a preset was saved with a value the machine's limits no longer allow, the
preset keeps that value and the machine gets the nearest one it accepts. A
note under the field says which, for example **Your Micra accepts 85.0–100.0 °C,
so it gets 85.0 °C instead of this preset's 80.0 °C**, and the Web UI log
records it. You can still change the preset's other fields; a new temperature
has to fit the limits.

When a preset change has been saved successfully, Open Brew by Weight sends its
machine settings to the selected Micra. Saving an already-active preset also
sends them after persistence when one of them changed. A newly connected scale
sends the active preset's settings again, which covers sessions where the
machine or controller was unavailable when the preset was selected. Repeated
triggers are combined, and only the latest active preset remains pending. When
the live connection already shows the machine with every setting, nothing is
sent: the preset is reported as applied without contacting the cloud. Without
a live connection the controller reads the machine first and sends only what
differs. While the La Marzocco cloud reports the machine offline, the settings
wait and are sent as soon as the machine is back online. During a cloud outage
the brew temperature goes [over Bluetooth](#when-the-cloud-is-down); steam
settings need the cloud.

Application waits while a shot or backflush is active, while a backflush request
is pending, and while the scale is connecting. These conditions cancel an
in-progress cloud request without affecting
the relay, BLE connection, or local shot control; the latest target remains
pending and is retried after activity ends. If a change is queued while the
clock is still synchronizing or station Wi-Fi is not ready, it is sent as soon
as those conditions clear, without waiting for a cooldown. Temporary cloud and
authorization failures use the same bounded retries and saved account session
as power-state monitoring. The integration never asks for credentials or registers a new
installation merely to retry a preset's settings.

The application is complete only after the machine reports every setting
that was sent. With live updates this normally arrives within seconds of the change;
if it has not arrived after 10 seconds, a dashboard read checks instead. Once
the cloud accepts a change, delayed confirmation retries only that check
instead of resending the change. The exception is a change the machine itself
refuses: the log names the setting and La Marzocco's reason, the controller
sends that setting once more, and a second refusal ends the attempt until the
next trigger. Status and diagnostics
distinguish a pending, running, confirmed, canceled, rejected, unconfirmed, or
communication-failed application from the Micra's last reported target, without
mixing that result into power-observation quality. Status also reports whether
the change was already accepted and whether another automatic attempt remains
scheduled.

Connection timeouts, rate limits, and temporary server failures remain pending
and retry after the cooldown, up to three rounds while the machine is online;
after that the attempt stops until the next trigger. An expired session gets bounded refresh/sign-in
attempts first; if authorization remains invalid, automatic attempts stop. A
redirect or other permanent request rejection also stops automatic attempts for
that trigger, avoiding repeated cloud requests. Selecting or saving a preset
again, or reconnecting the scale, creates a new trigger. Turning this option
off or disconnecting the account prevents writes; so does losing both the cloud
and Bluetooth. Saved preset values remain unchanged. Applying machine
settings does not require **Show power state** to be enabled.

Factory reset removes the Micra cloud account, selected machine, installation
key, RAM session, and everything stored for the Bluetooth connection. The options return to the
[recommended defaults](#recommended-options), and presets return to 91.0 °C
with the steam boiler on at level 3. See
[Factory reset](factory-reset.md) and [Presets](../features/presets.md).
