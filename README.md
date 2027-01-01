<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/banner-hero-dark.jpg">
    <img src="docs/images/banner-hero-light.jpg" alt="Open Brew by Weight: brew by weight that just works. A preset graph shows where a shot will stop on a 36 g recipe.">
  </picture>
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-AGPL--3.0--or--later-blue" alt="License: AGPL-3.0-or-later"></a>
  <a href="https://github.com/Cheerpipe/Open-Brew-by-Weight/releases/latest"><img src="https://img.shields.io/github/v/release/Cheerpipe/Open-Brew-by-Weight?label=stable" alt="Latest stable version"></a>
  <a href="https://github.com/Cheerpipe/Open-Brew-by-Weight/releases"><img src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2FCheerpipe%2FOpen-Brew-by-Weight%2Fbadges%2Ffirmware-downloads.json" alt="Firmware downloads"></a>
  <a href="https://github.com/Cheerpipe/ha-open-brew-by-weight"><img src="https://img.shields.io/badge/Home_Assistant-integration-18BCF2?logo=homeassistant&logoColor=white" alt="Home Assistant integration"></a>
</p>

# Open Brew by Weight

Stop every espresso shot at the weight you want, on the machine you already
have.

- 🔓 **Open source forever.** The code is free to use, change and share.
- 💸 **Dirt cheap.** About US$30 in parts, plus a Bluetooth scale.
- 🎯 **Insanely precise.** Set your yield to a tenth of a gram, and it learns from
  your shots to land closer.
- ↩️ **Fully reversible!** On the Linea Micra you don't cut a single factory wire,
  so you can take it all out again.

**Make coffee the way you always do, only better.** Once it's set up, there's no
app to open, no screen to tap and nothing to adjust before each shot. Turn on your
scale, place your cup and use your machine's own paddle or brew button.

A small controller hidden inside the machine reads your Bluetooth scale and stops
the shot at your target yield. It learns how much coffee still drips after the
stop and allows for it in your next shots. You won't see it, and you can forget
it's there.

**Love the details? They're all there when you want them:**

- **Presets** for each coffee, with their own dose, yield and time.
- **A live timer** on your phone or tablet that follows the shot in real time.
- **Statistics** that show how consistent your shots are.
- **Your data where you want it**, from Home Assistant and Beanconqueror to
  Visualizer.coffee.
- **Fine control over the math**, such as the drip correction, how fast it learns
  and what happens when a shot runs fast or slow.

This is a do-it-yourself project, so you need the skills to wire a controller
inside your machine.

> [!WARNING]
> **You'll work next to mains voltage, hot water, steam and a pressurized
> boiler.** Always unplug the machine before you open it. If you aren't used to
> this kind of work, have a qualified technician do the installation.
>
> Opening the machine may void its warranty. Open Brew by Weight isn't a
> certified product, and you install and use it at your own risk. Read
> [Hardware](docs/HARDWARE.md) before you open your machine and the
> [Disclaimer](#disclaimer) before you install anything.

## Does it fit your machine?

| Your machine | What to expect |
| --- | --- |
| La Marzocco Linea Micra | The machine this project is built and tested on. It has a complete wiring guide. |
| La Marzocco Linea Mini R | Two people have confirmed that it works on theirs. There's [firmware for it](docs/BUILD_PROFILES.md), but no wiring guide or support yet. |
| La Marzocco Linea Mini, Rancilio Silvia Pro X | Not tested. There's [firmware for each](docs/BUILD_PROFILES.md), but no wiring guide or support yet, and it may not work. |
| Another machine with a paddle or brew button | It may work, but you'll have to work out the wiring and [make your own profile](docs/BUILD_PROFILES.md). |

On a machine with a brew button, the controller may not always know that a shot is
running, and then it can't stop it. Read
[how that works](docs/settings/momentary.md#stopping-and-time-limits) before you
decide.

## Main features

You set it up and follow your shots from the browser on your phone, tablet or
computer. There's no app store involved.

### While you brew

- **[Brew by weight](docs/features/brew-by-weight.md).** Start the shot, leave
  the paddle on, and it stops at your target yield.
- **[Presets](docs/features/presets.md).** Start with a ready-made one for a
  single, a double or a ristretto, or make one for each coffee.
- **[Fast and slow shots](docs/features/fast-and-slow-shots.md).** When the grind
  is off, a fast shot can run a little longer and a slow one can stop a little
  earlier.
- **Live view.** Watch the time, the weight and the point where the shot will
  stop, on your phone or tablet.
- **[Automatic tare](docs/features/tare-retare.md).** The scale goes to zero when
  you place the cup, even if you place it after the shot starts.
- **[Cup protection](docs/features/cup-protection.md).** The shot stops if you
  lift the cup, and a bump doesn't end it early.
- **[Backup if the scale disconnects](docs/features/auto-to-manual.md).** The shot
  still stops close to your target.
- **[Sounds](docs/alerts.md).** Hear the first drops, a lost scale or a paddle you
  left on, from the controller or from a Bookoo scale.

### After the shot

- **[Shot history and statistics](docs/features/shot-history.md).** Compare and
  rate your shots, and see how consistent they are.
- **[Beanconqueror](docs/settings/beanconqueror.md).** Import a shot with its
  curve, time and yield, and only add the bean.
- **[Export](docs/features/shot-history.md#export-and-share-shots).** Take your shots to
  Visualizer.coffee or save them in the Gaggiuino format.
- **[Mahlkönig grinders](docs/settings/mahlkonig.md) (untested).** A grinder with
  Grind-by-Sync can adjust its grind from your real shots.

### Keep the machine clean

- **[Quick rinse](docs/settings/quick-rinse.md).** Rinse the group with a flick of
  the paddle or by holding the brew button.
- **[Guided cleaning](docs/features/guided-cleaning.md), only on the Linea Micra.**
  Follow a full backflush with cleaner, timed step by step on your phone.

### On a La Marzocco Linea Micra

- **[Power with your scale](docs/settings/linea-micra.md).** Turning the scale on
  can wake the machine, and turning it off can put it in standby.
- **[A temperature for each preset](docs/settings/linea-micra.md).** The machine
  changes its brew temperature when you change presets.
- **[Works without the cloud](docs/settings/linea-micra.md#when-the-cloud-is-down).**
  If La Marzocco's cloud goes down, the controller switches to Bluetooth.

### Connect it

- **[Home Assistant](docs/features/home-assistant.md)** and
  **[webhooks](docs/features/webhooks.md).** Use your shots in your smart home.
- **[Companion](docs/features/companion.md).** Add an optional helper on a computer
  at home. It keeps every shot, lets you use several screens at once and gives you
  a secure address.
- **[Notifications](docs/features/notifications.md), with the companion.** See each
  shot's time and yield on your phone, even with the app closed.

### Set up and maintain

- **[Setup on your phone](docs/QUICKSTART.md#5-connect-it-to-your-wi-fi).** A guided
  page takes you through how you brew, your password and your Wi-Fi.
- **[Updates in one tap](docs/features/ota.md).** The controller looks for a new version on
  GitHub once a day and tells you. You decide when to install it, and if it can't
  start, the previous one comes back.
- **[Forgot the password?](docs/EMERGENCY_RECOVERY.md)** Reset it with the paddle or
  the brew button. You keep your recipes and shots and only set up Wi-Fi again.

You can turn it all off at any point, and the paddle works as it did before. See
[every guide](docs/README.md#features).

## What you need

- **An ESP32-S3 relay board**, the
  [N16R8 version](docs/QUICKSTART.md#1-get-the-parts), plus a few leads and a
  printed case.
- **A Bluetooth scale.** Bookoo Themis scales are the most tested. Acaia,
  Felicita, Decent, DiFluid, Varia, Eureka and others also work, some with less
  testing. [Check yours](libraries/EspressoScaleBLE/README.md#scale-compatibility)
- **Basic tools.** A soldering iron, a multimeter, a wire stripper and a small
  screwdriver.

## Install it

The [Quickstart](docs/QUICKSTART.md) takes you from the shopping list to your
first shot on a Linea Micra:

1. [Get the parts](docs/QUICKSTART.md#1-get-the-parts)
2. [Install a ready-made release](docs/INSTALL_RELEASE.md) over USB, or
   [build the firmware yourself](docs/QUICKSTART.md#2-build-and-install-the-firmware)
3. [Print the case](docs/QUICKSTART.md#3-print-the-enclosure)
4. [Wire it into the machine](docs/QUICKSTART.md#4-wire-it-into-the-micra)
5. [Set it up from your phone](docs/QUICKSTART.md#5-connect-it-to-your-wi-fi)
6. [Pull the first shot](docs/QUICKSTART.md#6-pull-the-first-shot)

After that, you can [update it over Wi-Fi](docs/features/ota.md).

## Learn more

| I want to… | Read |
| --- | --- |
| Use it every day | [First setup and daily use](docs/GETTING_STARTED.md) |
| Change a setting | [Settings](docs/README.md#settings) |
| Fix a problem | [Troubleshooting](docs/FAQ.md) and [recovery](docs/EMERGENCY_RECOVERY.md) |
| Contribute | [Contributing](CONTRIBUTING.md) and [testing](docs/TESTING.md) |
| Find anything else | [All the documentation](docs/README.md) |

These projects go with it:

- [Companion](https://github.com/Cheerpipe/open-brew-by-weight-companion): an
  optional helper for a computer at home. It lets you use the Web UI on several
  devices at once and keeps every shot you pull.
- [Home Assistant integration](https://github.com/Cheerpipe/ha-open-brew-by-weight)
- [Printed cases](https://github.com/Cheerpipe/open-brew-by-weight-enclosure)

## Why I made it

I wanted a [Shot Stopper](https://github.com/tatemazer/AcaiaArduinoBLE), Tate
Mazer's wonderful project, but built further into the machine. The paddle had to
work as it always had, and the shot had to stop at the right weight without me
thinking about it. That's still the goal: make coffee the way you always do, and
forget the controller is there.

## Disclaimer

**Use at your own risk.** Anyone who builds, installs, configures, or operates
firmware from this repository does so **under their sole responsibility**. The
authors and contributors **accept no liability** for any harm, loss, or damage
whatsoever — including but not limited to **personal injury, death, property
damage, equipment damage, business interruption, or psychological distress** —
arising from the use or misuse of this software, documentation, or any
derivative work.

You are solely responsible for:

- **Designing and building a correct, safe circuit** — suitable relay or contact,
  electrical isolation, ratings, polarity, feedback, and any external safety
  barrier (e.g. K2) appropriate for your machine and jurisdiction.
- **Installing and verifying that circuit** on your equipment before connecting
  to a live espresso machine.
- **Configuring the firmware correctly and safely** — including GPIO assignment,
  compile-time pin maps, polarity, machine circuit limits, and workflow parameters — so
  that paddle readback, machine control, and automatic stop behavior match your
  hardware. GPIO and other safety-critical pin assignments are **not**
  configurable from the Web UI; they must be set in source and verified at
  build time (see [Hardware](docs/HARDWARE.md) and the [FAQ](docs/FAQ.md)).

**Espresso machines are inherently hazardous.** A machine such as the La
Marzocco Linea Micra contains **pressurized boilers, hot water, and steam at high
temperature**. Adding automatic or remote control — including brew-by-weight
stop, relay actuation, Wi-Fi commands, and timer-based limits — can increase
risk if wiring, isolation, configuration, or software behavior is wrong.
Malfunction or misconfiguration could leave the brew circuit energized too long,
defeat intended safety interlocks, or cause scalding, flooding, electrical
hazard, or fire. **Do not connect this firmware to mains-powered espresso
equipment unless you understand these risks and have validated your entire
system on the bench first.**

**Opening or modifying your espresso machine may void its warranty.** Check
your manufacturer's warranty terms before you install anything; any loss of
warranty coverage is your own responsibility.

This project provides software and documentation only. It **does not**
certify, warrant, or guarantee safe operation on any machine. No statement in
this repository should be interpreted as professional electrical, plumbing, or
machinery safety advice.

This project was developed with substantial assistance from artificial
intelligence tools. AI helped with design, implementation, documentation, and
testing workflows; human review, hardware validation, and safety judgment remain
the author’s responsibility. Use on real espresso equipment only after you have
verified wiring, isolation, and behavior on your own setup.

**Open Brew by Weight is an independent project.** It is not associated with,
affiliated with, endorsed by, or sponsored by Gaggiuino, GaggiMate, Shot
Stopper, Beanconqueror, or La Marzocco in any way. All product names and
trademarks mentioned in this project, including those of scale makers and other
services, belong to their respective owners and are used only to describe
compatibility.

## License

Open Brew by Weight is licensed under the
[GNU Affero General Public License](LICENSE), version 3 or later
(AGPL-3.0-or-later).

You may use, modify, and distribute it freely, including for commercial
purposes. If you distribute a modified version, or offer one to users over a
network, you must provide the complete corresponding source code under the
AGPL. Closed proprietary forks are not allowed.

Earlier snapshots of this repository were published under the MIT License.
Those historical releases remain available to their recipients under MIT.
The current code is an independent implementation: scale protocols were written
from official vendor documentation and public references, and obsolete
references to earlier projects have been cleaned up. See [LICENSE](LICENSE) for
the full terms.

### Logo and icons

The Open Brew by Weight logo and app icons are licensed separately under
[Creative Commons Attribution 4.0](LICENSES/CC-BY-4.0.txt) (CC BY 4.0). You can
use them in articles, videos, store listings, or your own projects, change
them, and use them commercially, as long as you give credit, for example:
"Open Brew by Weight logo by Felipe Urzúa, CC BY 4.0". Mention it if you
changed the artwork.

This applies only to the logo (`docs/images/OpenBrewByWeight.svg`), the brand
mark (`resources/icons/brand-mark.svg`), the favicon, and the app icons in
`resources/icons/android/`, `ios/`, and `windows/`, as listed in
[REUSE.toml](REUSE.toml). Everything else stays under the
AGPL-3.0-or-later.

The license covers the artwork, not the name. Please don't use the name or
logo in a way that suggests your product or fork is the official Open Brew by
Weight project.

## Credits

Open Brew by Weight is maintained by **Felipe Urzúa**
(`cheerpipe@gmail.com`) —
[Cheerpipe/Open-Brew-by-Weight](https://github.com/Cheerpipe/Open-Brew-by-Weight).

Thanks to **[Tate Mazer](https://github.com/tatemazer)**, whose [Shot Stopper](https://github.com/tatemazer/AcaiaArduinoBLE) inspired this project.

Thanks to **[AtomHeart-Lang](https://github.com/AtomHeart-Lang)** for the
AtomHeart Eclair protocol information that keeps Eclair in the supported scale
set.

Thanks to **[Skamba](https://github.com/Skamba)**, author of
[gbs-anywhere](https://github.com/Skamba/gbs-anywhere), and
**[zpmdd](https://github.com/zpmdd)**, author of
[gbs-anywhere-esp32](https://github.com/zpmdd/gbs-anywhere-esp32). Thank you for
the knowledge and the research on Mahlkönig Grind-by-Sync that you made public.
No code was copied from either project.

The EspressoScaleBLE library also credits:

- [LunarGateway](https://github.com/frowin/LunarGateway/) (frowin)
- [pyacaia](https://github.com/lucapinello/pyacaia) (lucapinello)
- Felicita Arc: baettigp, A-TWJ
- Bookoo: philgood, same31
- AtomHeart Eclair: [AtomHeart-Lang](https://github.com/AtomHeart-Lang)
- Decent, DiFluid, MyScale, Varia, Eureka, WeighMyBru: protocol knowledge from
  [gaggimate/esp-arduino-ble-scales](https://github.com/gaggimate/esp-arduino-ble-scales)
  ([jniebuhr](https://github.com/jniebuhr) et al.), reimplemented here without
  copying source
- Lunar 2019: jniebuhr

For the La Marzocco Connected Scale, we learned from these projects; no source
was copied:

- [acaia/AcaiaSDK](https://github.com/acaia/AcaiaSDK): Acaia's official Open
  Protocol 1.0, whose example frames are in our tests (protocol document under
  [CC BY 4.0](https://github.com/acaia/AcaiaSDK/blob/main/protocol/LICENSE))
- [kaspizzo/lamarzocco](https://github.com/kaspizzo/lamarzocco): what a La
  Marzocco machine asks of its scale
- [tatemazer/AcaiaArduinoBLE issue 40](https://github.com/tatemazer/AcaiaArduinoBLE/issues/40)
  by [logimon23](https://github.com/logimon23): the only public report of a
  scale with La Marzocco firmware
- [mrecachinas/acaiaarduinoble issue 2](https://github.com/mrecachinas/acaiaarduinoble/issues/2):
  real Lunar 2021 captures, one of them in our tests
- [zweckj/pylamarzocco](https://github.com/zweckj/pylamarzocco),
  [home-assistant/core](https://github.com/home-assistant/core) and
  [pacificsky/angstrom](https://github.com/pacificsky/angstrom): the `LMZ-` name
- [jeffsf/pyDE1](https://github.com/jeffsf/pyDE1): the characteristics and info
  message of a normal Lunar 2021
- [zweckj/aioacaia](https://github.com/zweckj/aioacaia): real Lunar 2021 status
  messages

See the [library acknowledgement](libraries/EspressoScaleBLE/README.md#acknowledgement).

Runtime and tooling:

- [Espressif ESP-IDF](https://github.com/espressif/esp-idf)
