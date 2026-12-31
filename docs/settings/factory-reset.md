# Factory reset

A factory reset also restores the La Marzocco Cloud options to their
recommended defaults. Disconnecting only the account keeps your option choices.
During an
unconfirmed firmware trial, settings saves and resets wait for confirmation
so a rollback can recover the prior settings.

Erases saved configuration and returns the controller to first-boot
credentials. Firmware on the flash is not erased.

## Clear a history

To start a shot or activation history over without resetting anything else,
unlock Admin and open **Shot, activation and log history**: **Clear shot
history** empties Stats and **Clear activation history** empties History. Each
asks you to confirm, cannot be undone, and leaves the other history, your
settings and presets as they are. Export what you want to keep from Stats or
History first.

When you open the Web UI through a [companion](../features/companion.md#the-diagnostic-logs-history),
**Clear log history** appears there too. It deletes the diagnostic log history
the companion keeps; the controller keeps its own recent log, so the
Diagnostic log still shows the latest events.

Clearing empties the whole list, including the copy a
[companion](../features/companion.md#deleting-records) keeps, older records it
alone holds and histories from before a factory reset. Opened directly on the
controller, the confirmation says so, since that screen cannot show the older
records. The controller must be idle, as for a single delete.

## What is erased

- Your Wi-Fi network, including the last one that worked.
- Your settings, presets, calibration with its learned offset, and preferred scale.
- Your shot history and activation history, and the saved crash records on 16 MB
  controllers.
- The time zone. The next time you set up the Web UI, it can detect the zone again.
- On Linea Micra firmware, the cloud account, installation key, selected machine and
  session, and the machine's Bluetooth key and address.
- The [Web UI password](web-access.md), every remembered device and Home Assistant's
  access. Home shows the access note again in every browser that hasn't closed it.

The controller also forgets a paired [companion](../features/companion.md), but the
companion keeps everything it copied, including its shot archive. Pair them again and
the archive carries on, with your shots from before the reset as an earlier history.

These values return to how they came:

- The six factory presets: Double · Adaptive, Single · Adaptive, Double · Fixed,
  Single · Fixed, Ristretto and Manual. Manual is the active one.
- On Linea Micra firmware, the presets brew at 91.0 °C, with Ristretto at 92.0 °C, and
  the steam boiler is on at level 3. The three integration options and **Use Bluetooth
  when the cloud is down** are on, and the scale search options are off.
- Performance boost, Idle power saving and Wi-Fi sleep are on, and the BLE scan mode is
  Balanced.
- The controller password is **`ineedacoffee`** and the controller name is
  **`openbrewbyweight`**.

A reset doesn't touch what each phone or browser closed on Home, because each keeps its
own choices. To bring back its closed notes and grind advice, use **Show hidden notes
again** in **Admin → Web UI** there.

[Open Brew by Weight](firmware-mode.md) is left off, so the machine works as usual until
you choose how to brew on the setup page or in Admin. The controller then restarts.

## Ways to run it

Use Web/USB reset while the machine is idle, the activator is OFF, the relay
is open and the controller is Ready. The physical recovery gesture runs before
Wi-Fi and keeps the relay open. Check actual idle state on momentary machines.

| Path | How | Notes |
| --- | --- | --- |
| **Web UI** | Admin → unlock with the controller password → Factory reset, confirm `ERASE_ALL_SETTINGS` | Controller password required. Device restarts. |
| **USB serial** | `FACTORY_RESET` | Same erase. See [USB serial CLI](../SERIAL_CLI.md). |
| **Paddle gesture** | Power on with paddle ON, hold it still through the 30 s wait, then five `OFF→ON` cycles | Last-resort. See [Emergency recovery](../EMERGENCY_RECOVERY.md). |

A shorter paddle gesture (three cycles) restores the controller password / forgets STA
**without** erasing recipes, calibration, or history. It also turns off the
[Web UI password](web-access.md).

## After reset

Factory Single/Double use adaptive EWMA with offsets at their 0.10/0.10 g
baselines, current/base α=0.30, initial provenance and empty candidate
evidence. In Settings, offset-only reset restores the saved baseline; **Reset
EWMA learning** additionally resets the gain to the preset's saved alpha
baseline and clears evidence. Neither is a device factory reset. See
[BBW](../features/brew-by-weight.md#cutoff-behavior-and-learning).

**Tare when you place a cup** and **Retare when adding or removing an
accessory** return to ON. See [Tare](tare.md) for the
placement trigger and how a tared cup at zero satisfies the cup-start guard.

Follow [first setup](../GETTING_STARTED.md) using the
[factory AP connection](ap.md#first-connection). Which scale returns to **My scale first**, with
**First detected** shown until the first compatible scale connects
successfully. See [Scales](scales.md), [AP](ap.md), and the
[first setup](../GETTING_STARTED.md#connect-for-the-first-time).

## If reset fails

Before changing settings, factory reset writes a durable recovery intent. If
that write fails specifically because NVS is full, it removes only the stored
last-shot aggregates, retries the intent once, and then performs the full reset
(which itself clears the flash-backed shot and activation histories).
Timeouts, corruption, and other storage errors do not trigger this space
recovery. If the intent still cannot be saved, settings remain unchanged and
the controller does not restart. Check **Diagnostic → NVS** for capacity and
the last storage error.

Once the controller restarts, it finishes the reset before anything else
starts. If it cannot finish, it plays a long-short-long sound and starts
normally, so the Web UI and its access point stay reachable. If the reset
keeps crashing the controller instead, after three failed restarts in a row it
only restores the factory Wi-Fi and password, so you can reach it through its
access point again; shots and other data may be partly erased. Only if that
also keeps failing does it start with its previous settings. Either way the
Web UI log shows `recovery=fail`; run the factory reset again once you are
connected. A power cut during the reset is not a failure: the next start
simply finishes it.

Related: [Wi-Fi](wifi.md), [Emergency recovery](../EMERGENCY_RECOVERY.md),
[Linea Micra](linea-micra.md), [FAQ](../FAQ.md).
