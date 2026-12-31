# Install a ready-made release

This guide installs Open Brew by Weight on a new ESP32-S3 Relay X1 board
without compiling anything. You download the finished firmware from the
project's releases page and copy it to the board over USB with **esptool**,
Espressif's free, open-source installer for ESP32 chips. It works on Windows,
macOS and Linux, and takes about 15 minutes the first time.

Use it for the **first installation** of a board. If your controller already
runs Open Brew by Weight, [update it over Wi-Fi](#update-to-a-newer-release)
instead. That keeps all your settings.

> [!WARNING]
> Installing this way **erases the whole board**, including anything saved on
> it. Do it on the desk, with the board disconnected from the espresso
> machine and only the USB cable connected.

If you want to change build options or install a version that is not on the
releases page, follow [Build and install the firmware](BUILD.md) instead.

## Which file do you need?

Each release has two firmware files for each machine. The end of the name tells
them apart:

| | `…-full.bin` | `…-ota.bin` |
| --- | --- | --- |
| **What it is** | Everything a blank board needs: the startup program, the storage layout and the firmware | The firmware alone. OTA means "over the air", that is, over Wi-Fi |
| **Use it** | To install a new board over USB, or to start over on a board that no longer starts | To update a controller that already runs Open Brew by Weight |
| **How** | USB cable and esptool, following [the steps below](#what-you-need) | **Admin → Firmware update**, over Wi-Fi |
| **Your settings** | **Lost** | Kept |
| **Do not** | Do not use it to update, over Wi-Fi or USB | Do not install it on a new board, and never write it at `0x0` |

What happens if you mix them up:

- **`-full.bin` in Firmware update:** the page says it's the file for USB before
  uploading anything. Your controller and its settings don't change. Choose the
  `-ota.bin` file.
- **`-full.bin` over USB on a working controller:** it works as a new
  installation. It overwrites your settings, including Wi-Fi and the controller
  password, even if you skip the erase step. With the erase step, everything
  on the board is deleted.
- **`-ota.bin` over USB at `0x0`:** the board does not start, because the file
  lands where the startup program belongs. To recover, install the `-full.bin`
  file with the steps below. This is a new installation.

Releases older than 2.1.0 have no full file, and their `.bin` file, with no
`-ota` ending, is the OTA file.

## Update to a newer release

You need no cable, tools or compiling. If your version can
[update from the Web UI](features/ota.md#update-from-the-web-ui), Home tells you when
there's a new one and you install it there. Otherwise, or without internet, install it
from a file:

1. Open the [releases page](https://github.com/Cheerpipe/Open-Brew-by-Weight/releases)
   and, under the newest release, open **Assets**.
2. Download the file ending in `-ota.bin` that contains
   [your board and machine](#1-download-the-firmware).
3. In the Web UI, open **Admin → Firmware update** and unlock Admin. Choose **Install
   from a file** and pick the file. In version 2.8.2 and earlier, select the file there
   and choose **Upload and verify**.
4. Choose **Install and restart**.

[Firmware updates (OTA)](features/ota.md) explains what to expect while it runs.

## What you need

- an **ESP32-S3 Relay X1** board, N16R8 model (see [Hardware](HARDWARE.md));
- a **USB-C cable that carries data**: many cables only charge;
- a computer with Windows 10 or 11, macOS, or Linux, connected to the
  internet.

## 1. Download the firmware

1. Open the [releases page](https://github.com/Cheerpipe/Open-Brew-by-Weight/releases).
2. Find the newest release. Below its notes, open **Assets** to see its
   files.
3. Find the full file for your machine. Its name ends in `-full.bin` and
   contains your board and machine:

   | Your machine | The file name contains |
   | --- | --- |
   | La Marzocco Linea Micra | `esp32-s3-relay-x1-speaker--la-marzocco-linea-micra` |
   | La Marzocco Linea Mini (untested) | `esp32-s3-relay-x1-speaker--la-marzocco-linea-mini-UNTESTED` |
   | La Marzocco Linea Mini R | `esp32-s3-relay-x1-speaker--la-marzocco-linea-mini-r` |
   | Rancilio Silvia Pro X with a reed switch (untested) | `esp32-s3-relay-x1-speaker-reed--rancilio-silvia-pro-x-reed` |
   | Rancilio Silvia Pro X without a reed switch (untested) | `esp32-s3-relay-x1-speaker--rancilio-silvia-pro-x` |

   For example:
   `openbrewbyweight-X.Y.Z-esp32-s3-relay-x1-speaker--la-marzocco-linea-micra-full.bin`.
   In this guide, `X.Y.Z` stands for the version: use your file's exact name.
   [Commands for each machine](BUILD.md#8-commands-for-each-machine) explains
   how to choose between the Silvia Pro X builds.

4. Select the file to download it. Then download **`SHA256SUMS.txt`** from the
   same list.
5. Keep both files in your **Downloads** folder and do not rename them.

> [!IMPORTANT]
> Use only the file for your machine. Firmware for another machine drives the
> relay differently.

A file with **UNTESTED** in its name has never been tried on a real machine, and
it may not work. Read [Does it fit your machine?](../README.md#does-it-fit-your-machine)
before you install one.

The Silvia Pro X files are untested too, although their name
doesn't say so in 2.8.2 and earlier. The Linea Mini R's name has the mark only up to
2.9.0. The Linea Mini and the Linea Mini R have different files, so check the whole
name.

If the newest release has no file for your machine, use an older one that does or
[build it yourself](BUILD.md).

## 2. Check the download

This confirms the file arrived complete and is the one the project published.

**Windows:** open **PowerShell**: select Start, type `PowerShell` and press
<kbd>Enter</kbd>. Run this command, with your file's name in place of the
example:

```powershell
Get-FileHash "$HOME\Downloads\openbrewbyweight-X.Y.Z-esp32-s3-relay-x1-speaker--la-marzocco-linea-micra-full.bin"
```

**macOS:** open **Terminal** (Applications → Utilities → Terminal) and run:

```sh
shasum -a 256 ~/Downloads/openbrewbyweight-X.Y.Z-esp32-s3-relay-x1-speaker--la-marzocco-linea-micra-full.bin
```

**Linux:** open a terminal and run:

```sh
sha256sum ~/Downloads/openbrewbyweight-X.Y.Z-esp32-s3-relay-x1-speaker--la-marzocco-linea-micra-full.bin
```

The command prints a long code of letters and digits. Open `SHA256SUMS.txt` with
a text editor (Notepad, TextEdit, or any other) and find the line with your
file's name. Its code must be **exactly the same**; Windows shows it in
capital letters, which does not matter. If it differs, delete the file,
download it again and repeat this step. Never install a file whose code does
not match.

Keep the PowerShell or Terminal window open for the next steps.

## 3. Install esptool

esptool runs on Python. You install both once, and the same setup works for
later installations.

### Windows

1. Download Python from [python.org/downloads](https://www.python.org/downloads/)
   and run the installer.
2. On its first screen, tick **Add python.exe to PATH**, then select
   **Install Now**. When it finishes, select **Close**.
3. Close PowerShell and open it again, so it finds the new Python.
4. Create a private folder for esptool:

   ```powershell
   py -m venv "$HOME\esptool-env"
   ```

5. Install esptool into it:

   ```powershell
   & "$HOME\esptool-env\Scripts\python.exe" -m pip install "esptool>=5,<6"
   ```

6. Give it a short name for this window:

   ```powershell
   Set-Alias esptool "$HOME\esptool-env\Scripts\esptool.exe"
   ```

### macOS

1. Download Python from [python.org/downloads](https://www.python.org/downloads/)
   and run the installer, accepting the defaults. The Python that comes with
   macOS is too old for esptool.
2. Close Terminal and open it again. Check the version, which must be 3.10 or
   newer:

   ```sh
   python3 --version
   ```

3. Create a private folder for esptool:

   ```sh
   python3 -m venv ~/esptool-env
   ```

4. Install esptool into it:

   ```sh
   ~/esptool-env/bin/python -m pip install "esptool>=5,<6"
   ```

5. Give it a short name for this window:

   ```sh
   alias esptool="$HOME/esptool-env/bin/esptool"
   ```

### Linux (Ubuntu or Debian)

1. Install Python and its folder tool:

   ```sh
   sudo apt update && sudo apt install -y python3 python3-venv
   ```

2. Allow your user to use USB serial ports:

   ```sh
   sudo usermod -aG dialout "$USER"
   ```

3. **Sign out and back in** (or restart the computer) so the previous step
   takes effect, then open a terminal again.
4. Create a private folder for esptool:

   ```sh
   python3 -m venv ~/esptool-env
   ```

5. Install esptool into it:

   ```sh
   ~/esptool-env/bin/python -m pip install "esptool>=5,<6"
   ```

6. Give it a short name for this window:

   ```sh
   alias esptool="$HOME/esptool-env/bin/esptool"
   ```

### Check esptool

On every system, run:

```sh
esptool version
```

It prints a version that starts with `5.`. The short name lasts until you
close the window: if you open a new one later, run the last command of your
system's part again first.

## 4. Connect the board

1. Make sure the board is **not connected to the espresso machine**.
2. Connect the board to the computer with the USB-C data cable. Plug it
   straight into the computer, not into a hub, monitor or dock.
3. **macOS:** if macOS asks whether to allow the accessory to connect, select
   **Allow**.

The board needs no driver: Windows, macOS and Linux already include the one
it uses.

## 5. Find the board's port

The port is the name your computer gives the board's USB connection.

**Windows:**

1. Right-click **Start** and select **Device Manager**.
2. Expand **Ports (COM & LPT)**.
3. Find **USB Serial Device (COM5)** or **USB JTAG/serial debug unit**. The
   number may differ. To be sure it is the board, unplug the cable: the line
   disappears. Plug it in again.
4. Note its name, for example `COM5`.

**macOS:**

```sh
ls /dev/cu.usbmodem*
```

It prints a name such as `/dev/cu.usbmodem2101`.

**Linux:**

```sh
ls /dev/ttyACM*
```

It prints a name such as `/dev/ttyACM0`.

Now check that esptool can talk to the board. Replace `COM5` with your port in
this and every later command:

```sh
esptool --chip esp32s3 --port COM5 flash-id
```

Read the output and check two things:

- it mentions **ESP32-S3**;
- it shows **`Detected flash size: 16MB`**. A different size means the board
  is not the N16R8 model, and this firmware does not fit it. Stop here.

If it says `Failed to connect`, `No serial data received`, or cannot open the
port, put the board in installation mode and run the command again:

1. Press and hold the **BOOT** button on the board.
2. While holding it, press and release the **RST** button.
3. Release **BOOT**.

In installation mode the port name can change: check it again as above.

## 6. Erase the board

A new board comes with other firmware, and its leftovers must go. This
deletes everything on the board:

```sh
esptool --chip esp32s3 --port COM5 erase-flash
```

It takes up to a minute and ends with a line saying the flash memory was
erased.

## 7. Install the firmware

Run the install command with your port and your file. Always use the file you
checked in step 2.

**Windows:**

```powershell
esptool --chip esp32s3 --port COM5 write-flash 0x0 "$HOME\Downloads\openbrewbyweight-X.Y.Z-esp32-s3-relay-x1-speaker--la-marzocco-linea-micra-full.bin"
```

**macOS and Linux:**

```sh
esptool --chip esp32s3 --port /dev/cu.usbmodem2101 write-flash 0x0 ~/Downloads/openbrewbyweight-X.Y.Z-esp32-s3-relay-x1-speaker--la-marzocco-linea-micra-full.bin
```

The `0x0` is where the file starts on the board. Type it exactly as shown:
the file contains everything the board needs, from the very first byte.

Copying takes about half a minute. It ends with lines like these, and the
board restarts on its own:

```text
Hash of data verified.

Hard resetting via RTS pin...
```

If the board does not seem to start, press **RST** once. It is normal for the
board's port to disappear after the restart: the installed firmware keeps its
USB connection off.

## 8. Check that it started

Within a few seconds the board creates its own Wi-Fi network, named
**`OpenBrewByWeightAP-…`**. If your phone lists it, the installation worked.

Continue with [Connect it to your Wi-Fi](QUICKSTART.md#5-connect-it-to-your-wi-fi),
and read [Hardware](HARDWARE.md) before you wire the board into the machine.
From now on, [update over Wi-Fi](#update-to-a-newer-release) with the `-ota.bin`
file: updates keep your settings.

## Troubleshooting

**`'py' is not recognized` or `python3: command not found`.** Python is not
installed, or the window was open before you installed it. Close the window,
open it again and retry. On Windows, run the Python installer again and make
sure **Add python.exe to PATH** is ticked.

**`esptool` is not recognized, or `command not found: esptool`.** The short
name is gone because you opened a new window. Run the last command of your
system's part of [step 3](#3-install-esptool) again.

**`error: externally-managed-environment` (Linux).** You ran `pip` without
the private folder. Use the commands exactly as written in step 3: they start
with `~/esptool-env/bin/python`.

**`Permission denied: '/dev/ttyACM0'` (Linux).** Your user cannot use serial
ports yet. Repeat steps 2 and 3 of the Linux part, including signing out and
back in.

**`Failed to connect` or `No serial data received`.** Put the board in
installation mode with **BOOT** and **RST** as in
[step 5](#5-find-the-boards-port), then run the command again. If that does
not help, try another USB cable and another USB socket.

**`Could not open COM5`, or `the port is busy`.** Another program is using
the board. Close the Arduino IDE, serial monitors, and 3D-printing software
such as Cura or PrusaSlicer, then try again.

**`File not found` or `No such file or directory`.** The file name in the
command does not match the downloaded file. Copy its exact name from your
Downloads folder, or type the command up to `0x0 `, drag the file from your
file browser into the window, and press <kbd>Enter</kbd>.

**The phone does not show the `OpenBrewByWeightAP-…` network.** Press
**RST** once and wait half a minute. If it still does not appear, repeat
steps 6 and 7.

More USB problems and their fixes are in the build guide's
[USB and installation problems](BUILD.md#usb-and-installation-problems).
