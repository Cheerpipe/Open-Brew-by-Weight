# OTA

You can update the controller over Wi-Fi, without opening the machine or using a
cable. You keep your presets and settings.

- **[From the Web UI](#update-from-the-web-ui).** The controller finds the new version
  and installs it when you say so. This is the easiest way.
- **[From a file](#install-from-a-file).** For a controller without internet or for a
  version you built yourself.
- **[From the command line](#command-line-cli).** For people who develop the firmware.

## Update from the Web UI

The controller looks for a new version on
[GitHub](https://github.com/Cheerpipe/Open-Brew-by-Weight/releases) soon after it
starts and then every night between 2 and 3 AM. When it finds one, a card on Home tells
you.

1. On the card, choose **See what's new**. You can also open it in **Admin → Firmware
   update**.
2. Read what changed and choose **Update now**. If Admin is locked, enter the
   controller password.
3. Keep the machine on and don't use it until the update ends, because using it cancels
   the update. You can close the page.
4. The controller restarts, and a card on Home tells you how it went.

It never installs anything by itself, and it never checks or downloads during a shot, a
rinse or a cleaning. Open Brew by Weight has no warranty and you install updates at your
own risk, so read the [disclaimer](../../README.md#disclaimer) first.

If you aren't ready, close the card with its **×**. It comes back with the next version,
and **Admin → Firmware update** still offers this one.

### Settings

| Setting | What it does |
| --- | --- |
| **Check for updates automatically** | On from the start. The controller contacts GitHub, so GitHub can see your internet address. If you turn it off, you can still choose **Check for updates** whenever you want. |
| **Include beta versions** | Off from the start. A beta lets you try new features before they're finished, though some may not work well. If you turn it off while you have a beta, you stay on it until the next finished version comes out. It needs the automatic check. |

### If it doesn't update

| What you see | What to do |
| --- | --- |
| **Couldn't check for updates** or **Couldn't download the update** | Make sure your Wi-Fi has internet access and try again. Without internet, [install from a file](#install-from-a-file). |
| **Update cancelled** | Someone used the machine. Try again when nobody is making coffee. |
| **This update isn't safe to install** | The file didn't match the one that was published, so nothing was installed. Try again later. |
| **Another update is waiting** | A file you uploaded before is ready in **Admin → Firmware update**. Install it or discard it. |
| It says to install updates from a file | You have a version you built yourself. [Install a release from a file](#install-from-a-file) once, and from then on it can. |
| It says nobody has confirmed that the version works on your machine | You can install it, but nobody has tried that version on a machine like yours. |

If a new version can't start, the controller goes back to the one you had. That version
doesn't show up on Home again, but **Admin → Firmware update** still lets you try it.

## Requirements

- Authenticate each CLI run using the hidden password prompt or
  `OPENBREWBYWEIGHT_DEVICE_PASSWORD`. Scripts never store it. Do not put secrets
  in command arguments or shared logs.
- Installing from the Web UI needs Admin unlocked or the controller password.
- The file must be made for the same machine and controller board, with the same
  [compatibility revisions](ota-image-identity.md#when-the-names-dont-match), and can't
  be older than your version. You can skip some of this
  [at your own risk](#install-a-file-that-doesnt-match).

Compatibility mode does not restrict updates: with the [firmware mode
switch](../settings/firmware-mode.md) off, the Admin **Firmware update**
section and the whole OTA pipeline keep working.

## While an update runs

The Web UI stays live while the image uploads, verifies and flashes, and Home
Assistant and webhooks keep working. The update steps themselves run one at a
time, in the order they arrive. If the controller's web server is restarting,
a step answers `OTA_SERVER_STOPPING`; send it again once the controller is
back. The La Marzocco cloud connection also stays up, so power state and
machine commands keep working until the controller restarts into the new
firmware.

When you choose **Install and restart**, the page counts down while the
controller restarts. If a shot is running, the restart waits until it ends. You
don't need to do anything, because the page opens Home as soon as the new
firmware answers and a card there tells you how the update went. In compatibility
mode, which has no Home, the card appears on Admin.

If the countdown runs out, the page keeps checking. A new version that can't start
is replaced by the previous one, which takes a little longer.

The result card stays until you close it with its **×**, and the next update
starts over. Each phone and browser keeps its own answer, so closing the card
on one of them leaves it on the others:

- **Firmware updated** names the version now running and when it was built. It appears the same way
  after an update from the Web UI or the command line, in every browser that
  has opened the Web UI before. A browser that opens it for the first time
  shows no card for the version already running, unless it installed that
  version itself. Installing again the exact image already running only shows it
  in the browser that did it from Admin. After closing the card, **Don't show
  again** stops these cards in that browser; a failed update still shows.
- **Firmware update failed** means the new version failed while starting and the
  controller went back to the previous one. This can appear some time after the
  success card, because a new firmware is on trial for its first moments. The
  controller remembers it until the next update, so you'll see it in any browser
  and also after an update from the command line. **Diagnostic** may have saved
  details: a crash record on 16 MB controllers, and the log of the failed firmware
  if you use the companion, since the controller itself keeps its log in memory.

Other open Web UI pages notice the new version and reload themselves once. The
first time you open the Web UI afterwards it may also reload once; after that,
the start page and the page you opened load the new version directly. Other pages
opened straight from a bookmark may still reload once on their first visit.

## Safety behavior

The shot always has priority. The paddle is never blocked by an update.

- **No upload or flash during a shot.** Starting an update while the machine is pouring is refused (`CONFIG_LOCKED_DURING_ACTIVE_CYCLE`) so Wi-Fi does not compete with the scale.
- **Paddle during transfer aborts the upload** (`SAFETY_LOST`). The spare slot is discarded; the running firmware is untouched. A verified staged image is kept if you pull a shot *after* verify — flash waits until idle.
- **Discard waits for Ready.** **Discard** and `--discard-ota-session` are refused during a shot (`CONFIG_LOCKED_DURING_ACTIVE_CYCLE`), like the other update steps.
- **An abandoned update clears itself.** If the browser tab closes or Wi-Fi drops mid-upload and nothing resumes it, the partial update is dropped after 15 minutes without activity. Until then the controller keeps the radio at full power; afterwards it returns to normal on its own.
- **No planned restart during a shot.** Flash, Admin Restart, and serial `REBOOT` wait until the pour ends and the circuit is open. They do not open the relay to make way for the reset. The shot is kept: the restart also waits, up to 30 seconds, for its drip and its record to be saved. The restart can also take a few seconds to begin while the audit log saves its last entries.
- Confirming or rolling back a `PENDING_VERIFY` image writes otadata (flash cache off). That write is deferred while a shot is pouring or GATT is up.

While a new version is on trial, the controller doesn't save settings, so the previous
version still finds its own if it comes back. Your changes are saved once the trial
ends. If the new version no longer accepts a saved setting, only that group of settings
goes back to its factory values and the Web UI log says so.

Updates use a dual slot. After reboot, the new image boots as
`PENDING_VERIFY` and is confirmed when HTTP is available and boot uptime is
at least 15 s. Opening a browser is not required. A connected scale can defer
confirmation until 180 s; an active cycle or closed relay always defers it.
A second OTA while verification is still pending is refused
(`PENDING_VERIFY`).

If HTTP never comes up, the controller waits up to 180 s, then:

- **Previous slot bootable:** the running image is marked invalid and
  the bootloader rolls back on restart — no USB required. That restart
  still waits if a shot is in progress.
- **No bootable previous slot:** the running image is confirmed so the
  machine is not left without an application. Recover over USB; see
  [Emergency recovery](../EMERGENCY_RECOVERY.md).

Watchdog and panic still open the circuit and reset immediately: a hung
firmware cannot wait for the shot to finish.

Flashing leaves Wi-Fi credentials, presets, and calibration untouched. A firmware
version that changes history formats may start incompatible records empty.
An update over Wi-Fi never changes how the controller's storage is laid out;
a controller still running a development build from before v1 needs the
[clean USB installation](../BUILD.md#clean-installation) once.

## Install from a file

Your phone or computer must be on the same Wi-Fi as the controller, or on its own setup
network, where its address is always `192.168.4.1`.

1. Download the file for your machine from a
   [release](../INSTALL_RELEASE.md#update-to-a-newer-release). Its name ends in
   **`-ota.bin`**. A file that ends in `-full.bin` is only for
   [installing over USB](../INSTALL_RELEASE.md#which-file-do-you-need).
2. Open **Admin → Firmware update**, unlock Admin and choose **Install from a file**.
3. Choose the file. If it isn't the right one, the page tells you everything that doesn't
   match and which one to choose.
4. Check the version and choose **Install and restart**.
5. Keep the page open and don't use the machine, because using it cancels the update.

If the page says **This file doesn't match your controller**, look for your reason:

| What you see | What to do |
| --- | --- |
| **It's for another machine** or **another controller board** | Download the one for yours. |
| **It's for another revision of your machine** or **your board** | The file can't replace your version over Wi-Fi. [Install it over USB](../INSTALL_RELEASE.md) once. You'll lose your presets, shots and settings, and you'll set up Wi-Fi again. After that, updates work over Wi-Fi. |
| **It's the file for USB** | Download the one that ends in `-ota.bin`. |
| **It's older than your version** | Choose the same version or a newer one. |

If the upload stops halfway, **Firmware update** shows how much arrived. Choose the same
file within 15 minutes to continue, or choose **Discard** to start over.

### Install a file that doesn't match

> [!CAUTION]
> With another machine's firmware yours may not stop a shot, and hot water can keep
> running. In the worst case your controller stops working. You'd have to open your
> machine and [recover it over USB](../EMERGENCY_RECOVERY.md), and you may lose your
> presets, shots and settings. You're responsible for what happens.

This is for people who test firmware or need to go back to an older version. You can
install a file for another machine, for another revision of yours, an older version or
the file for USB. A file for another controller board is never installed, because its
wiring may be different.

1. Choose the file as above. Under the reasons, choose **install it at your own risk**.
2. Read what can go wrong and compare **This file** with **Installed**.
3. Tick the box and choose **Install and restart**.
4. Stay next to the machine for the first shots, ready to turn it off.

Afterwards:

- **Another machine:** your settings stay, but they were chosen for a different machine.
  Review them, starting with [Quick rinse](../settings/quick-rinse.md). The controller now
  takes itself for that other machine, so online updates bring its firmware. To go back,
  install your machine's file in the same way.
- **An older version:** you may lose the settings that it didn't have yet, so check them
  when you update again. If you use the companion and go back to a version before 2.4.0,
  you may have to pair it again.
- **Versions up to 2.9.6 can't install a file that doesn't match.** If you install one of
  them for another machine, the way back is over USB.

## Command line (CLI)

Use the project scripts from the repository root. The CLI authenticates with
the controller password; enter it at the hidden prompt or supply it through your
environment's secret mechanism. The password is never saved by the scripts.

The CLI computes the image SHA-256 before the transfer, creates a named OTA
session, and sends 64 KiB ranges. If Wi-Fi drops, it queries the confirmed
offset and repeats only the unconfirmed range; it never resends the complete
image. A later CLI invocation queries the controller first and adopts its
`transferId` when SHA-256, size, architecture, hardware, machine, and version
match. The device
keeps a checksummed, double-record journal every 512 KiB so the same transfer
can continue after a client or controller restart. A TCP cut keeps complete
4 KiB sectors; reboot can retreat to the last durable checkpoint and resend
its tail. Staged state is RAM-only: reboot after staging requires a new upload.
A different build is never overwritten silently: the CLI explains what the
slot holds and asks whether to discard it — Y is the default, so pressing
Enter replaces it and continues. `--discard-ota-session` answers that question
in advance, and `--yes` assumes yes for unattended runs.

Before the transfer, the CLI compares the image with the running firmware. If they
don't match it names every reason and stops. `--override` installs the image anyway,
[at your own risk](#install-a-file-that-doesnt-match), when it's for another machine or
revision of it, older, or a `-full.bin`, whose app it takes out. Another board is always
refused.

`--yes` never implies `--override`. A run with `--override` doesn't count as trying a
packaged release, so `release --tested` still refuses to publish it.

Success after reboot requires a changed `bootId`, the expected running image
digest and `confirmed: true`. Matching version strings alone are insufficient,
including reinstalling the same ROM. The Web retains the expected identity
across reloads and continues checking when Admin is unlocked again; it stores
no password. Older firmware without the evidence fields is reported as
unverified rather than successfully updated.

Session failures report the transport result, HTTP status, stable server error
code, and safe message. A controller with the immediately preceding resumable
schema can receive this upgrade. A controller that only exposes the older
single-POST protocol requires one USB update; the CLI never falls back to that
protocol silently.

`--no-check` is intentionally unavailable for resumable OTA because an image
without a verified SHA-256, architecture, hardware, machine, and version cannot
be safely matched to a staged slot or committed. Legacy arch-only images do
not match named profiles; install a current image over USB when crossing that
identity boundary.

The Web UI reads and hashes the image incrementally. It scans the whole file
for the identity (the linker may place it at any offset), validates the ESP32-S3
header and appended image checksum, and then resumes only a matching remote
session. Each range is checked against the hashes captured during that scan
before it is sent: if the file changes on disk while the upload runs —
typically because another build rewrote it — the upload stops with an error
instead of sending a mix of two builds. Selecting a different file never
discards the existing session.

From the repository root, build and upload one exact profile pair:

```sh
./scripts/dev build ota --confirm \
  --hardware esp32-s3-relay-x1-speaker \
  --machine la-marzocco-linea-micra --host 192.168.1.50
```

Enter the password when prompted, verify the reported image, then confirm
commit. Use `--host 192.168.4.1` when connected to the controller's AP.
Use the exact same profile pair that produced the image.

For an image already obtained elsewhere, add
`--image /path/to/file-ota.bin`. You don't need to compile it again. Its identity
must match the selected hardware and machine. With `--override` only the hardware has to.

To install a version you packaged with `./scripts/dev release`, give its number. This
uploads the same file you will publish:

```sh
./scripts/dev ota --release X.Y.Z --confirm \
  --hardware esp32-s3-relay-x1-speaker \
  --machine la-marzocco-linea-micra --host 192.168.1.50
```

The Web UI only looks for updates in a packaged or downloaded release. A firmware you
compile yourself with `build ota` doesn't.

OTA commit consent and post-boot verification are independent:

| Options | Commit behavior | Completion behavior |
| --- | --- | --- |
| neither | Ask in the terminal. | Return after commit is accepted. |
| `--yes` | Assume yes for every prompt: commit without asking, and discard a different remote image automatically. | Return after commit is accepted. |
| `--wait-for-confirmation` | Ask in the terminal. | Verify the expected new boot and confirmed image. |
| both | Commit without asking. | Verify the expected new boot and confirmed image. |

In unattended automation, provide `OPENBREWBYWEIGHT_DEVICE_PASSWORD` through a
secret environment and pass both `--yes` and `--wait-for-confirmation` when a
confirmed boot is required:

```sh
OPENBREWBYWEIGHT_DEVICE_PASSWORD="$DEVICE_SECRET" \
  ./scripts/dev ota --confirm \
    --hardware esp32-s3-relay-x1-speaker \
    --machine la-marzocco-linea-micra \
    --host 192.168.1.50 \
    --yes --wait-for-confirmation
```

`--confirm` authorizes the facade's hardware action; it does not imply commit
consent or verification. A non-interactive OTA without `--yes` fails before
upload. The removed `--force` spelling is rejected with migration guidance.

When USB is connected too, append `monitor` and provide its local port. The
network host and serial endpoint are separate:

```sh
./scripts/dev build ota monitor --confirm \
  --hardware esp32-s3-relay-x1-speaker \
  --machine la-marzocco-linea-micra \
  --host 192.168.1.50 \
  --port /dev/cu.usbmodem2101 --speed 115200 \
  --yes --wait-for-confirmation
```

Build and flash flow: [Build environment](../BUILD.md). Script flags and
CLI reference: [Build scripts](../SCRIPTS.md).

Related: [Wi-Fi](../settings/wifi.md), [AP](../settings/ap.md),
[Emergency recovery](../EMERGENCY_RECOVERY.md).

## Session-start troubleshooting

1. Read the reported HTTP status, `error`, and `message`; do not retry blindly.
2. For `PENDING_VERIFY`, inspect `confirmBlockReason`, `confirmAttempts`,
   `confirmLastError`, and `bootState` in OTA status. `WAIT_UPTIME`, `WAIT_HTTP`,
   `WAIT_BLE`, `WAIT_CYCLE`, and `WAIT_RELAY` identify the unmet gate.
   `FLASH_BUSY`, `STATE_ERROR`, `CONFIRM_ERROR`, and `ROLLBACK_ERROR` preserve
   the actual error and retry at one-second intervals. If it persists beyond
   180 s at idle, save the diagnostic export rather than repeatedly uploading.
3. For `CONFIG_LOCKED_DURING_ACTIVE_CYCLE`, stop the cycle and wait for Ready.
4. For a matching partial image, select the same file or run the same CLI
   command; it resumes automatically from `nextOffset`.
5. For a different partial image, the CLI asks before replacing it (Y is the
   default). To keep it, answer no and re-upload the matching build later, or
   discard it on purpose with **Discard** in Admin or `--discard-ota-session`.
   Unattended `--yes` runs discard it automatically.
6. For `NO_IDENTITY` or a controller without the resumable session schema,
   install one current image over USB. Do not use `--no-check` or a legacy OTA
   fallback to bypass the incompatibility.
7. For `INVALID_OTA_SESSION` with `--override`, the controller's firmware is older than
   this option. Install an image that matches it first.
8. For `OTA_ALREADY_FLASHED`, the new firmware is already selected and only a
   restart is missing. Restart the controller to start it; repeating the CLI
   flash also requests the restart again. A new upload or **Discard** is
   refused until then.

## Protocol details and verification

How the controller finds and downloads a version is in
[Online updates](../ARCHITECTURE.md#online-updates).

Image parsing and identity fields have one canonical reference:
[OTA image identity contract](ota-image-identity.md).

Session POST accepts exactly `size`, `sha256`, `arch`, `hardware`, `machine`,
`version`, `transferId`, and an optional boolean `override`. With `override: true` that
session skips two checks: the machine comparison and `DOWNGRADE`. Every other check stays,
and the image must carry the board, machine and version the session declared. The
permission lives in RAM and ends with the session or a restart, so an upload that a
restart interrupts starts over. Each accepted one leaves a warning in the Web UI log.

PATCH offsets and non-final lengths must be multiples of 4096. The advertised
maximum remains 65536. On interruption, query the session and reconstruct the
next range from `nextOffset`, including backward movement after reboot.

`running.imageSha256` and `staged.imageSha256` are the verified appended image
digest. Session `sha256` remains the hash of the entire file, including that
digest. `bootState` uses IDF image states (unknown read failure is -2).

`firmwareBuiltAt`, in the Home stream and `/api/v1/status/admin` with no unlock, is
the Unix time of the build, also shown in **Diagnostic → Misc**. `runningImage`, in
the same places, is
the first 16 hex digits of the running image's digest, which the Web UI compares
with the prefix the browser last acknowledged. `rolledBackImage`, in the same places, is that prefix
for the image a rollback left in the spare slot, and empty otherwise. It comes from the slot's ABORTED or INVALID
otadata state, read once at boot, so it survives restarts until the next commit
or a USB installation rewrites otadata (writing only the application with
`--image` leaves it). Each browser keeps its acknowledgements in its own
storage, `obbwCard:image` and `obbwCard:rollback`; on its first visit it records
the running and rolled back prefixes without showing a card, unless its own
flash record (`obbwFwResult`) names the running version. Admin's **Show hidden
notes again** keeps these two keys, so an old update never comes back as news.
The controller keeps no card dismissal: it serves no dismissal route, its status
carries no `dismissed` record, and at boot it removes the NVS key
`cardDismissals` that older firmware wrote. The Web UI's wait after a flash ends only on a `200` status
whose `bootId` changed, or on `AUTH_REQUIRED`: the old boot keeps answering until
it restarts, and a companion answers for a controller that is down. That status
needs the Web UI claim, which a restart clears, so a `UI_TAKEN_OVER` answer makes
the wait claim and read again.

Run the focused functional regression suite with `bash src/tests/run_ota_tests.sh`.
Hardware qualification must cover Web and CLI without a browser open during
confirmation, fragmented/disconnected transfers, power loss around a journal
checkpoint, equal-version builds, same-ROM reinstall, and rollback. Host
tests do not certify radio timing, physical circuit safety, or power-cut behavior.
