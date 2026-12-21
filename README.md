<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/banner-hero-dark.jpg">
    <img src="docs/images/banner-hero-light.jpg" alt="Open Brew by Weight: brew by weight that just works. Free, open-source firmware for the ESP32-S3 with a predictive, adaptive cut, a real-time shot monitor, presets, shot history, statistics, three paddle modes, Home Assistant and La Marzocco Cloud integration. Works with Bookoo, Acaia, Felicita, Decent, DiFluid, Varia, Eureka and more.">
  </picture>
</p>

# Open Brew by Weight

Open Brew by Weight is free, open-source firmware that adds brew by weight to
the espresso machine you already have. A small ESP32-S3 controller sits inside
the machine, follows a Bluetooth scale, and stops each shot at your recipe's
weight, while you keep starting and stopping shots with the machine's own
paddle or button.

It is a do-it-yourself project: you buy a few inexpensive parts, install the
firmware, and wire the controller into the machine. It was developed on a La
Marzocco Linea Micra, which has the most complete guide; other machines with a
paddle or a push button can follow the same path with their own wiring.

> [!WARNING]
> **Safety and responsibility.** Installing Open Brew by Weight means opening
> your espresso machine and working on its electrical wiring, next to mains
> voltage, a pressurized boiler, hot water, and steam. Opening or modifying the
> machine may void its warranty. Open Brew by Weight is not a certified product:
> you install and use it at your own risk and under your sole responsibility,
> and the author and contributors accept no liability for any injury, damage,
> or loss. Always unplug the machine before you open it, and if you are not
> comfortable working on mains-powered equipment, have a qualified technician
> do the installation. Read [Hardware](docs/HARDWARE.md) before you open your
> machine and the full [Disclaimer](#disclaimer) below before you install it.

## Why Open Brew by Weight

I wanted a [Shot Stopper](https://github.com/tatemazer/AcaiaArduinoBLE) by Tate
Mazer. It is a wonderful project, but its hardware layout limits how much of
the machine it can control, and its firmware covers the basics. What I was
after was brew by weight built into the machine as natively as possible, with
full control of the paddle and no workarounds: start a shot, and the automatic
stop simply works, with no conditions and no compromises.

That is how this firmware started. Without planning it, it grew into a serious,
advanced piece of software, packed with features the community asked for and
others designed around my own workflow, such as cut curves that move the stop
for fast and slow shots.

Six ideas shape every decision:

- **The machine's own interface.** The paddle remains the way you use the
  machine. Nothing to add, nothing new to learn.
- **The stock workflow.** Move the paddle and that's it, just like the stock
  machine or a Linea Mini with built-in brew by weight. It works without you
  noticing that the firmware is doing its job.
- **Complete, yet forgettable.** As complete as firmware can be, and robust
  enough to use every day and forget it is there.
- **Affordable.** The same result for about US$20–30 in parts, plus your scale,
  instead of US$200–300.
- **Easy to get, easy to build.** Starting this project isn't for everyone, but
  I have worked hard to make it as accessible as possible: the hardware is easy
  to find, and the project's tools make building, customizing, and installing
  the firmware as simple as they can be.
- **Open forever, integrated where it counts.** Free and open source for good
  and built to work with virtually any machine, while integrating as deeply as
  possible with the Linea Micra.

## Quickstart

**New here? Start with the [Quickstart](docs/QUICKSTART.md).** It takes the
reference build, an ESP32-S3 Relay X1 controller on a La Marzocco Linea Micra,
from a shopping list to your first shot by weight in six steps:

1. [Get the parts](docs/QUICKSTART.md#1-get-the-parts)
2. [Build and install the firmware](docs/QUICKSTART.md#2-build-and-install-the-firmware)
3. [Print the enclosure](docs/QUICKSTART.md#3-print-the-enclosure)
4. [Wire it into the Micra](docs/QUICKSTART.md#4-wire-it-into-the-micra)
5. [Connect it to your Wi-Fi](docs/QUICKSTART.md#5-connect-it-to-your-wi-fi)
6. [Pull the first shot](docs/QUICKSTART.md#6-pull-the-first-shot)

> [!TIP]
> **Rather not compile anything?** Download a ready-made release and install
> it with a free tool on Windows, macOS or Linux:
> [Install a ready-made release](docs/INSTALL_RELEASE.md). Use the `-full.bin`
> file for a new board and the `-ota.bin` file for later updates.

## Main features

| Need | Feature |
| --- | --- |
| Get started in minutes | Easy onboarding: a [guided setup page](docs/QUICKSTART.md#5-connect-it-to-your-wi-fi) on your phone walks you through how you brew, your password, and Wi-Fi |
| Stop at your recipe's weight | [Brew by weight](docs/features/brew-by-weight.md): a predictive cut with learned drip compensation that learns your machine shot by shot |
| Handle fast and slow shots | [Fast and slow shots](docs/features/fast-and-slow-shots.md): cut curves move the stop when a shot runs fast or slow |
| Use different recipes | [Presets](docs/features/presets.md): factory Single and Double in Adaptive and Fixed versions, plus your own |
| Follow the shot as it happens | A real-time shot timer and a live shot view while you brew |
| See everything at a glance | A live dashboard on Home: the shot chart with its cut line, your presets, and the state of your scale and machine |
| Review results | [Shot history and statistics](docs/features/shot-history.md), with export to Visualizer.coffee and the Gaggiuino format |
| Log shots in Beanconqueror | [Beanconqueror](docs/settings/beanconqueror.md) imports your shots in the Gaggiuino or GaggiMate format, as if the controller were one of those machines |
| Let your grinder dial itself in | [Mahlkönig Grind-by-Sync](docs/settings/mahlkonig.md): the grinder learns each shot's real time and yield and adjusts its grind for the next one; the E64 WS works on its own, the E65W, E65T, E80W and E80T work best with [the companion](docs/features/companion.md). Not yet tested with a real grinder |
| Place the cup after starting | [Tare and retare](docs/features/tare-retare.md) |
| Handle cup removal or bumps | [Cup protection](docs/features/cup-protection.md) |
| Limit a shot after scale loss | [Scale-loss backup](docs/features/auto-to-manual.md): a timed limit takes over if the scale drops out |
| Rinse with a switch gesture | [Quick rinse](docs/settings/quick-rinse.md), with a machine-profile default |
| Keep the group clean | [Guided cleaning](docs/features/guided-cleaning.md): a complete four-step backflush with cleaner (dissolve, wash, flush, rinse), guided and timed step by step on your phone. The Micra's own automatic clean is a short, basic cycle; this one follows La Marzocco's full recommended routine, and the controller runs it the same way on paddle and brew-button machines. Available today on Linea Micra builds |
| Use the scale you have | Bookoo, Acaia, Felicita, Decent, DiFluid, Varia, Eureka, and more; see [scale compatibility](libraries/EspressoScaleBLE/README.md#scale-compatibility) |
| Fit your machine | Paddle, momentary, and momentary-plus-reed builds; see [Machine types](docs/HARDWARE.md#machine-types) |
| Run on a small, inexpensive board | Extremely efficient use of the ESP32-S3: careful memory use and as few Wi-Fi transmissions as possible keep the radio free for your scale |
| Integrate with a Linea Micra | [La Marzocco Cloud](docs/settings/linea-micra.md) keeps your scale and the machine's power in sync, so turning the scale on can wake the Micra and turning it off can put it on standby; it also sets each preset's brew-boiler temperature and knows when the paddle is only waking the machine. If the cloud goes down, it carries on over Bluetooth |
| Hear local feedback | [Alerts](docs/alerts.md): buzzer tones, or your Bookoo's own sounds |
| Connect your smart home | [Home Assistant](docs/features/home-assistant.md) (integration in [its own repository](https://github.com/Cheerpipe/ha-open-brew-by-weight)), [webhooks](docs/features/webhooks.md), and [notifications](docs/features/notifications.md) |
| Go further (advanced users) | The optional [companion](docs/features/companion.md), a small server at home that opens the Web UI over HTTPS, lets several screens use it at once, and takes La Marzocco's cloud work off the controller |
| Update safely without a USB cable | [Over-the-air updates](docs/features/ota.md) over Wi-Fi into a spare firmware slot, with boot verification and automatic rollback |
| Recover from a mistake | [Emergency recovery](docs/EMERGENCY_RECOVERY.md) restores access or resets settings from the machine's own switch |

## Documentation

| I want to… | Read |
| --- | --- |
| Go from parts to the first shot on a Linea Micra | [Quickstart](docs/QUICKSTART.md) |
| Check whether my equipment fits | [Requirements](docs/HARDWARE.md#requirements) and [machine types](docs/HARDWARE.md#machine-types) |
| Choose a controller and machine build | [Hardware and machine build profiles](docs/BUILD_PROFILES.md) |
| Build and install the firmware | [Build and USB installation](docs/BUILD.md) |
| Install the firmware without compiling | [Install a ready-made release](docs/INSTALL_RELEASE.md) |
| Set up the controller and brew | [First setup and daily use](docs/GETTING_STARTED.md) |
| Change how brewing works | [Features](docs/README.md#features) and [settings](docs/README.md#settings) |
| Connect Home Assistant | [Home Assistant setup](docs/features/home-assistant.md) |
| Understand an unexpected result | [Troubleshooting](docs/FAQ.md) |
| Update or recover the controller | [OTA](docs/features/ota.md) / [Recovery](docs/EMERGENCY_RECOVERY.md) |
| Develop or contribute | [Contributing](CONTRIBUTING.md) and [testing and validation](docs/TESTING.md) |
| Look up a technical term | [Technical glossary](docs/GLOSSARY.md) |
| Find anything else | [Documentation index](docs/README.md) |

## Related repositories

| Repository | What it holds |
| --- | --- |
| [Open Brew by Weight Companion](https://github.com/Cheerpipe/open-brew-by-weight-companion) | The optional [companion](docs/features/companion.md) server for your home network |
| [Open Brew by Weight enclosure](https://github.com/Cheerpipe/open-brew-by-weight-enclosure) | The official 3D-printable cases for the controller, in three versions |
| [Open Brew by Weight for Home Assistant](https://github.com/Cheerpipe/ha-open-brew-by-weight) | The [Home Assistant](docs/features/home-assistant.md) integration |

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
