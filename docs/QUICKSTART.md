# Quickstart

The shortest path for the reference build: an ESP32-S3 Relay X1 controller on
a La Marzocco Linea Micra. You install the firmware over USB, print the
enclosure, wire the controller into the machine, and then set it up from your
phone. Each step links to its full guide. Other machines follow the same path with their
own [build profile](BUILD_PROFILES.md) and wiring.

## 1. Get the parts

| Part | Qty | Reference price (USD) | Notes |
| --- | ---: | ---: | --- |
| [ESP32-S3 1-channel relay board](https://es.aliexpress.com/item/1005013070576654.html), N16R8 | 1 | 15–23 | Must be the N16R8 module (16 MB flash, 8 MB PSRAM). The pin headers come loose in the bag: solder them to the board before wiring. |
| [20 cm Dupont lead pack](https://es.aliexpress.com/item/1005009071621102.html), "20cm 3kinds 120pcs" | 1 | 3 | Every lead the Micra needs. |
| Supported [Bluetooth scale](../libraries/EspressoScaleBLE/README.md#scale-compatibility) | 1 | 130–150 | Bookoo Themis Mini shown; other models cost more or less. |
| USB-C data cable | 1 | 3 | Charge-only cables cannot install firmware. |
| [Passive 3.3 V buzzer module](https://es.aliexpress.com/item/1005007287329656.html) (optional) | 1 | 1–4 | Alert sounds. Must be passive. |
| Dupont housings (optional): one [2×10 housing](https://www.aliexpress.com/item/1005012190859135.html) and an [assorted housing pack](https://www.aliexpress.com/item/1005012842619301.html) | 1 set | 8 | Not required: the 1×1 leads from the pack work on their own. Housings make a tidier harness that is harder to plug in wrong. |
| [Printed enclosure](HARDWARE.md#3d-printable-enclosure) | 1 | 1–2 | Filament only: PETG or better. See step 3. |

Without the scale, the required parts cost about US$22–31. Prices are a
November 2026 reference from AliExpress, before shipping and taxes, and change
often.

You also need a soldering iron, a multimeter, a wire stripper and a small
screwdriver.

## 2. Build and install the firmware

> [!TIP]
> **Rather not compile anything?** Skip this step's commands and follow
> [Install a ready-made release](INSTALL_RELEASE.md), then continue with
> step 3.

On macOS (Linux and Windows steps, and a slower walkthrough, are in the
[build guide](BUILD.md)):

```sh
brew install git python cmake ninja cjson node cppcheck ccache

# ESP-IDF 6.1.1; the project scripts find it here on their own
git clone -b v6.1.1 --recursive https://github.com/espressif/esp-idf.git ~/esp/esp-idf-v6.1.1
~/esp/esp-idf-v6.1.1/install.sh esp32s3

git clone https://github.com/Cheerpipe/Open-Brew-by-Weight.git
cd Open-Brew-by-Weight
git checkout "$(git describe --tags --abbrev=0)"   # latest release
npm ci
./scripts/dev doctor
```

Connect only the board by USB, then build and install. The script finds the
board and asks you to confirm its port: press Enter. If it finds none, try
another USB cable: many only charge. Many ESP32 boards need their **BOOT**
button held to accept new firmware; the Relay X1 does not.

```sh
./scripts/dev build flash --confirm --erase-all \
  --hardware esp32-s3-relay-x1-speaker \
  --machine la-marzocco-linea-micra
```

`--erase-all` is for the first installation on a new board: it wipes the whole
flash. Later updates install over Wi-Fi ([OTA](features/ota.md)) and keep
your settings.

## 3. Print the enclosure

The controller goes inside the machine in a printed case. The designs live in
the [Open Brew by Weight enclosure](https://github.com/Cheerpipe/open-brew-by-weight-enclosure)
repository, which is the official source for them, so download the files there.
There are three versions: a full case with a bridge that holds the 2×10
connector down, the same bridge on a minimal tray, and an open minimal tray.
Print every part in the folder of the one you choose, following the repository's
print settings and assembly steps. [3D-printable enclosure](HARDWARE.md#3d-printable-enclosure)
shows what each version looks like.

The inside of an espresso machine gets hot, so never print the case in PLA. Use
PETG at least; ABS, or a composite that resists warping under heat, such as
glass-fiber PETG, is better. The case is a fit reference, not a heat or
electrical rating.

## 4. Wire it into the Micra

Unplug the machine from the mains first. Measure which CN4 pins carry 5 V and
GND before connecting anything, and connect CN9 only to the relay's **COM** and
**NO** terminals.

![Linea Micra wiring with power from the relay board's six-pin header](images/micra_diagram_header_power.png)

<details>
<summary>Cable list: which Dupont lead goes where</summary>

![Linea Micra cable list: the Dupont leads for power, the paddle, CN9 and the optional buzzer](images/micra_cable_list.png)

</details>

Powering from the green terminal instead, or building a harness with housings?
See [Linea Micra wiring](HARDWARE.md#linea-micra-wiring).

## 5. Connect it to your Wi-Fi

Plug the machine back in and turn it on: the controller starts with it.

1. On your phone, join the **`OpenBrewByWeightAP-…`** network. The password is
   `ineedacoffee`. Stay joined even if the phone says there is no internet.
2. The setup page opens on its own within a few seconds. If it does not, open
   **`http://192.168.4.1/setup`**.
3. Choose how you want to brew and a starting recipe, then pick your own
   password. It replaces `ineedacoffee` and is the one you use to sign in from
   now on.
4. Choose your home network, type its password and select **Connect**. When the
   page confirms the controller got in, select **Save Wi-Fi**.
5. Select **Finish**, switch your phone back to your home network and open
   **`http://openbrewbyweight.local`**, or the address the setup page showed.

These are the screens you go through on your phone. The example network is
called Home; yours shows your own network and address.

<table>
<tr>
<td width="33%" valign="top"><b>1. Welcome.</b> The page lists the three parts. Select <b>Start</b>.<br><br>
<picture><source media="(prefers-color-scheme: dark)" srcset="images/onboarding-1-welcome-dark.png"><img src="images/onboarding-1-welcome-light.png" width="260" alt="Setup welcome screen listing the three parts: your controller, Wi-Fi and review"></picture></td>
<td width="33%" valign="top"><b>2. How you brew.</b> Keep brewing as usual, or stop shots by weight.<br><br>
<picture><source media="(prefers-color-scheme: dark)" srcset="images/onboarding-2-mode-dark.png"><img src="images/onboarding-2-mode-light.png" width="260" alt="Choice between brewing as usual and stopping shots by weight"></picture></td>
<td width="33%" valign="top"><b>3. Starting recipe.</b> Shown when you stop shots by weight. You can switch recipes any time from the Home screen.<br><br>
<picture><source media="(prefers-color-scheme: dark)" srcset="images/onboarding-3-recipe-dark.png"><img src="images/onboarding-3-recipe-light.png" width="260" alt="List of starting recipes with dose, yield and ratio"></picture></td>
</tr>
<tr>
<td width="33%" valign="top"><b>4. Your password.</b> Type it twice. <b>Save and continue</b> stores everything in this part.<br><br>
<picture><source media="(prefers-color-scheme: dark)" srcset="images/onboarding-4-password-dark.png"><img src="images/onboarding-4-password-light.png" width="260" alt="Password form with its checklist and a summary of what the step saves"></picture></td>
<td width="33%" valign="top"><b>5. Wi-Fi.</b> Choose your network, type its password and select <b>Connect</b>. Only 2.4 GHz networks work.<br><br>
<picture><source media="(prefers-color-scheme: dark)" srcset="images/onboarding-5-wifi-dark.png"><img src="images/onboarding-5-wifi-light.png" width="260" alt="Wi-Fi form with a network chosen and its password typed"></picture></td>
<td width="33%" valign="top"><b>6. Connected.</b> The connection works but is not saved yet: select <b>Save Wi-Fi</b>.<br><br>
<picture><source media="(prefers-color-scheme: dark)" srcset="images/onboarding-6-connected-dark.png"><img src="images/onboarding-6-connected-light.png" width="260" alt="Connected screen asking to save the Wi-Fi network"></picture></td>
</tr>
<tr>
<td width="33%" valign="top"><b>7. Review and finish.</b> Everything is saved. Note the address, rejoin your home network and select <b>Finish</b>.<br><br>
<picture><source media="(prefers-color-scheme: dark)" srcset="images/onboarding-7-summary-dark.png"><img src="images/onboarding-7-summary-light.png" width="260" alt="Summary of the saved choices with the addresses to open the controller"></picture></td>
</tr>
</table>

[First setup](GETTING_STARTED.md#connect-for-the-first-time) explains every
choice on these screens in detail.

## 6. Pull the first shot

Connect the scale, choose a recipe and brew: see
[First shot](GETTING_STARTED.md#first-shot).
