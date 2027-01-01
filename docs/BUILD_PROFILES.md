# Hardware and machine build profiles

Build profiles describe one complete Open Brew by Weight installation at compile time.
They separate facts about the assembled controller from facts about the coffee
machine connected to it:

| Profile | Owns | Does not own |
| --- | --- | --- |
| Hardware | ESP32 target and memory, GPIO assignments, electrical levels, relay contact and drive, installed peripherals | Coffee-machine gestures and factory settings |
| Machine | Manufacturer and model, switch topology, available feedback, factory settings | Controller pinout, relay polarity, speaker presence |
| CLI flags | Development features and deliberate per-build overrides or additions | The source-of-truth identity of either selected profile |

Profiles are version-controlled JSON files under `config/hardware/` and
`config/machines/`. They are independent and have no inheritance: each file
must completely describe its side of the installation. A role that is not
installed is written explicitly as `{ "present": false }`; it is never implied
by an omitted key or placeholder GPIO.

## Naming and available profiles

File names and `id` values use lowercase kebab-case. A hardware capability is a
suffix, so the speaker-equipped assembly is named
`esp32-s3-relay-x1-speaker.json`. This is easier to use in paths and generated
artifact names than spaces, `_w_`, or `+`, while the human-readable name remains
in `display_name`.

The initial profiles are:

| File | Meaning |
| --- | --- |
| `config/hardware/esp32-s3-relay-x1-speaker.json` | ESP32-S3 Relay X1 assembly, N16R8, passive speaker, current Open Brew by Weight pinout |
| `config/hardware/esp32-s3-relay-x1-speaker-reed.json` | Same controller assembly with the reed input physically installed on GPIO13 |
| `config/machines/rancilio-silvia-pro-x.json` | Rancilio Silvia Pro X, momentary button without machine-state feedback |
| `config/machines/rancilio-silvia-pro-x-reed.json` | Rancilio Silvia Pro X, momentary button with required reed feedback |
| `config/machines/la-marzocco-linea-micra.json` | La Marzocco Linea Micra, maintained paddle input plus cloud power observation and optional wake-gesture recognition |
| `config/machines/la-marzocco-linea-mini-r.json` | La Marzocco Linea Mini R. Experimental: the Linea Micra profile with its own identity and cloud model, confirmed by two users but not an officially supported build |
| `config/machines/la-marzocco-linea-mini.json` | La Marzocco Linea Mini. Experimental and not tested on a machine. Its cloud features need the machine's IoT board |

The Linea Micra is this project's reference machine: the command examples
throughout the documentation select the `esp32-s3-relay-x1-speaker` hardware
with the `la-marzocco-linea-micra` machine.

Every initial integration is marked `unqualified`. The JSON is a supported
build definition, not evidence that its wiring has passed the manual electrical
and machine tests.

## Selecting profiles

List the exact built-in IDs, capabilities, and compatible hardware pairs:

```sh
./scripts/dev profiles
```

Then select exactly one hardware profile and one machine profile:

```sh
./scripts/dev build \
  --hardware esp32-s3-relay-x1-speaker \
  --machine la-marzocco-linea-micra
```

Each selector accepts either an exact built-in ID or an explicit JSON path.
IDs are not fuzzy-matched. Both options are mandatory for every firmware build;
there is no architecture-only build, implicit default, or remembered previous
pair. They may also come from `OPENBREWBYWEIGHT_HARDWARE` and
`OPENBREWBYWEIGHT_MACHINE`, but neither selection is saved in `.openbrewbyweight`.
USB flash and OTA require the same pair; an `--image` must carry its identity.

`--arch` is not a board selector. If supplied alongside both profiles, it can
only confirm the architecture derived from hardware; a different value fails
before compilation. Analysis tools that inspect an existing compilation
database may still use `--arch` and `--build-dir`.

The resolver performs these operations in order:

1. Parse both JSON files and reject missing, unknown, or invalid fields.
2. Apply supported `OPEN_BREW_BY_WEIGHT_*` definitions from `--flags` to a copy of the
   profile data.
3. Validate the complete resolved hardware, machine, GPIO ownership, and
   cross-profile compatibility.
4. Generate the build header and resolved manifest.
5. Compile in an isolated directory for the `<hardware>--<machine>` variant.

No flash, OTA upload, or hardware action is part of `build`.

### Experimental builds: Linea Mini R and Linea Mini

The Linea Mini R and Linea Mini profiles are **experimental**. They reuse the
Linea Micra firmware, guided cleaning included, with each machine's own
identity, and the project's author has neither machine to test them on. Two people
have confirmed that the firmware works on their Linea Mini R. Nobody has confirmed the
Linea Mini, so it may not work.

No support is offered beyond the Linea Micra, and if you try one you do it at your own
risk. Reports of what you find are welcome.

You can download the firmware for both ready-made from the
[releases page](https://github.com/Cheerpipe/Open-Brew-by-Weight/releases), and
[Install a ready-made release](INSTALL_RELEASE.md) explains how to use it. The Linea
Mini's files have **UNTESTED** in their name. The Linea Mini R's have it only up to
2.9.0. Releases up to 2.8.2 don't have the Linea Mini.

Both use the same ESP32-S3 Relay X1 controller as the Micra. Build and install
over USB in one command, replacing the port with your controller's:

```sh
./scripts/dev build flash --confirm \
  --hardware esp32-s3-relay-x1-speaker \
  --machine la-marzocco-linea-mini-r \
  --port /dev/cu.usbmodem2101
```

```sh
./scripts/dev build flash --confirm \
  --hardware esp32-s3-relay-x1-speaker \
  --machine la-marzocco-linea-mini \
  --port /dev/cu.usbmodem2101
```

The La Marzocco Cloud features of the Linea Mini need the machine's IoT board,
the one that makes it appear in the La Marzocco app. The
[wiring guide](HARDWARE.md) covers the Linea Micra only: there is no
installation guide for either Mini yet. See [Flash (USB)](BUILD.md#6-flash-usb)
for ports, a clean first installation, and the checks to make afterwards.

### Capability matching

Profiles do not name or depend on one specific counterpart. The hardware
profile provides physical capabilities through each role's `present` value;
the machine profile consumes them through its selected interface. The resolver
matches the two contracts:

| Machine requirement | Hardware capability | Result |
| --- | --- | --- |
| `feedback: "reed"` | `reed.present: true` | Valid momentary+reed build (`OPEN_BREW_BY_WEIGHT_MACHINE_TYPE=2`) |
| `feedback: "reed"` | `reed.present: false` | Hard error before CMake: required feedback is absent |
| `feedback: "none"` | `reed.present: false` | Valid momentary-only or paddle build |
| `feedback: "none"` | `reed.present: true` | Valid; the extra passive input is compiled as unused by that machine topology |

This keeps electrical facts in hardware and behavioral facts in the machine.
The machine profile never owns a reed GPIO, and the hardware profile never
selects momentary or paddle behavior. Each machine profile declares its
compatible hardware profiles in its `hardware` list, and the resolver rejects
any other pairing. Automated validation builds the official pairs with
`-O2`:

```text
esp32-s3-relay-x1-speaker       + rancilio-silvia-pro-x
esp32-s3-relay-x1-speaker-reed  + rancilio-silvia-pro-x-reed
esp32-s3-relay-x1-speaker       + la-marzocco-linea-micra
```

The experimental pairs are built only when a gate is asked for them, with
`./scripts/dev validate --experimental-pairs` or
`./scripts/dev quality --experimental-pairs`:

```text
esp32-s3-relay-x1-speaker       + la-marzocco-linea-mini
esp32-s3-relay-x1-speaker       + la-marzocco-linea-mini-r
```

## Common profile identity

Both JSON types start with these fields:

| Field | Contract |
| --- | --- |
| `schema_version` | JSON contract version. The only supported value is `1`. |
| `id` | Stable lowercase kebab-case identifier, at most 63 characters. It becomes part of build paths and firmware identity. |
| `display_name` | Human-readable name, at most 63 characters. |
| `compatibility_revision` | Positive revision from 1 to 65535. Increment it when a change must make old and new OTA images incompatible. |

Profile objects are strict: unknown fields fail validation. Text must be
non-empty, at most 63 characters, and cannot contain control characters, `"`,
or `\`. Identity comes from `id` plus `compatibility_revision`; changing only
`display_name` does not create a new OTA compatibility identity.

## Hardware profile contract

The complete current hardware profile is:

```json
{
  "schema_version": 1,
  "id": "esp32-s3-relay-x1-speaker",
  "display_name": "ESP32-S3 Relay X1 with speaker",
  "compatibility_revision": 1,
  "metadata": {
    "product_url": "https://aliexpress.com/item/1005011880181624.html",
    "identifiers": ["303E32S3DC2", "5437314A_Y1248-250908"]
  },
  "target": { "chip": "esp32s3", "memory_profile": "n16r8", "psram_ecc": true },
  "activator": {
    "gpio": 21,
    "active_level": "low",
    "pull": "up",
    "debounce_ms": 30
  },
  "relay": {
    "gpio": 2,
    "contact_type": "normally_open",
    "closed_level": "high",
    "open_level": "low"
  },
  "scale_status_led": { "present": true, "gpio": 1, "active_level": "high" },
  "speaker": { "present": true, "type": "passive_pwm", "gpio": 14, "active_level": "low" },
  "usb_console_jumper": {
    "present": true,
    "gpio": 4,
    "active_level": "low",
    "pull": "up",
    "sample_at": "boot"
  },
  "reed": { "present": false },
  "external_safety": { "present": false }
}
```

The reed-equipped variant remains a separate complete hardware profile. Its
identity ends in `-reed`, and its physical reed declaration is:

```json
"reed": {
  "present": true,
  "gpio": 13,
  "active_level": "low",
  "pull": "up",
  "debounce_ms": 30
}
```

All other roles are still written explicitly in that file; this excerpt only
highlights the capability that differs from the preceding complete example.

### Traceability metadata

`metadata` is a required but intentionally open JSON object. Its contents are
not schema-validated: maintainers may add fields such as `brand`, `author`,
`sku`, `identifiers`, `links`, fabrication notes, or nested objects without
changing the profile schema or resolver. The complete object is copied into the
resolved `build-profile.json`; it does not generate firmware macros, appear in
Diagnostic, or participate in OTA compatibility. This keeps provenance and
procurement references useful without making metadata changes incompatible with
an installed image.

The two initial X1 profiles refer to the same relay module, so both contain the
same product URL and identifiers `303E32S3DC2` and
`5437314A_Y1248-250908`. Because the resolver deliberately treats this object as
opaque data, maintainers must review it normally. Do not store access tokens,
account-specific URLs, or other secrets in profile metadata.

### Target, input, and relay

| Object / field | Values and behavior |
| --- | --- |
| `target.chip` | Currently `esp32s3`. |
| `target.memory_profile` | Currently `n16r8`: 16 MB flash and 8 MB OPI PSRAM. This describes capacity, not the physical board or pinout. |
| `target.psram_ecc` | `true` or `false`. `true` builds the image with the PSRAM hardware error correction (ECC), which needs a memory profile with octal PSRAM such as `n16r8`. ECC reserves 1/16 of the PSRAM for check bytes and makes each PSRAM read the cache cannot serve slightly slower; Espressif rates octal-PSRAM modules for a higher ambient temperature with it on. Images built with either value install over each other by OTA, so changing it needs no `compatibility_revision` increment. Diagnostic's **Flash and PSRAM** section shows the value the running image was built with. |
| `activator.gpio` | Physical brew-switch input, GPIO 0–48. |
| `activator.active_level` / `pull` | Current driver requires `low` with internal pull `up`. |
| `activator.debounce_ms` | Input debounce, 1–99 ms. |
| `relay.gpio` | Relay drive output, GPIO 0–48. |
| `relay.contact_type` | Currently only `normally_open`. K1 is open at startup and on safety failure. |
| `relay.closed_level` / `open_level` | Output levels that energize/close and release/open K1. They must differ. The X1 assembly closes on `high` and opens on `low`. |

`contact_type` describes the physical contact path; `closed_level` and
`open_level` describe the controller signal. Keeping both avoids assuming that
a normally-open contact is necessarily driven by a particular logic level.

### Installed and absent resources

Every optional physical role has a required `present` boolean. If it is `true`,
all fields for that role are mandatory. If it is `false`, `present` must be the
only field; do not retain a GPIO for hardware that is not installed.

| Role | Fields when present | Current constraints |
| --- | --- | --- |
| `scale_status_led` | `gpio`, `active_level` | Level is `low` or `high`. |
| `speaker` | `type`, `gpio`, `active_level` | Type is currently `passive_pwm`. `active_level` is the input level that makes the buzzer sound: `low` for PNP (S8550) modules, `high` for NPN (S8050) modules and bare piezos; silence holds the opposite level. Presence enables the local buzzer; `-DOPEN_BREW_BY_WEIGHT_ENABLE_BUZZER=0` omits it. |
| `usb_console_jumper` | `gpio`, `active_level`, `pull`, `sample_at` | Current driver requires active-low, pull-up, sampled at `boot`; GPIO 0, 45, and 46 are rejected as strapping pins. |
| `reed` | `gpio`, `active_level`, `pull`, `debounce_ms` | Current driver requires active-low and pull-up; debounce is 1–99 ms and must equal the activator debounce. |
| `external_safety` | `heartbeat_gpio`, `heartbeat_idle_level`, `feedback_gpio`, `feedback_closed_level`, `feedback_pull`, `heartbeat_period_ms`, `feedback_settle_ms` | Current driver requires low heartbeat idle and feedback pull-up; periods are 10–1000 ms and 1–1000 ms respectively. |

All present roles own their GPIOs exclusively. A collision between any input,
relay, LED, speaker, jumper, reed, or external-safety pin fails before CMake or
the compiler runs.

## Machine profile contract

A machine profile adds these required identity and integration fields:

| Field | Contract |
| --- | --- |
| `brand` | Manufacturer stored separately, for example `Rancilio` or `La Marzocco`. |
| `model` | Product model stored separately, for example `Silvia Pro X` or `Linea Micra`. It is shown to people and selects no behavior. |
| `integration_revision` | Kebab-case description of the reviewed integration. Initial profiles end in `unqualified` until physically tested. |
| `integration` | Compile-time digital integration: `none` or the allow-listed `la_marzocco_cloud`, the La Marzocco cloud client. This is explicit and is never inferred from brand, model, ID, or display name. |
| `interface.control` | `momentary` or `paddle`. |
| `interface.feedback` | `none` or `reed`. Paddle currently permits only `none`. |
| `factory_defaults` | Defaults appropriate to the selected control topology. |
| `machine_icon` | The machine's own icon, drawn as a short list of SVG shapes; see [Machine icon](#machine-icon). |

Four more fields may appear:

| Field | Contract |
| --- | --- |
| `short_model` | The everyday name the Web UI copy uses for the machine, for example `Micra` in **Paddle wakes the Micra**. A profile without it is called by its `model`. `--flags` cannot override it. |
| `cloud_model` | Required with `la_marzocco_cloud` and rejected with `none`. La Marzocco's model code for the machine: `LINEAMICRA`, `LINEAMINIR`, or `LINEAMINI`. The controller lists only account machines of this model. It selects no other behavior: the firmware reads whichever steam boiler report the machine sends, a level or a temperature. `--flags` cannot override it. |
| `cleaning_program` | The maker's detergent backflush for [guided cleaning](features/guided-cleaning.md); without it Admin offers no Maintenance group. `cleaner_dose_g` (1–10) and 1–6 `stages`, each with `name` (`dissolve`, `wash`, `flush`, `rinse`), `group` (what is locked in: `blind_cleaner`, `none`, `blind_clean`), `cycles` (1–20), `pump_ms` (1000–15000) and `rest_ms` (0–60000). The first stage holds cleaner and the last rinses with a clean basket; a change of `group` adds a basket gate, and a stage followed by another pump without one (more `cycles`, or a next stage in the same `group`) needs a `rest_ms` of at least 1000. Every pump phase is an ordinary relay close, so it stays far below the 60 s limit. `--flags` cannot override it. |
| `native_rinse` | For a paddle machine that rinses by itself after a flick. `gesture_ms` (100–5000) is the longest flick it takes as one. The build then offers to let the machine do the rinse, on by default: the relay only follows the paddle, and the controller keeps the rinse's time. Only the Linea Mini R has it. `--flags` can't override it. |

The brand, model, and integration are not parsed from the file name, ID, or
display name. Brand and model are compiled separately and shown separately in
Diagnostic and in Home's machine heading, where the build bakes them into the
Web UI. An unknown integration fails profile resolution; adding one
requires its own isolated implementation and build registration.

### Machine icon

The Web UI shows the machine's own icon in Home's machine heading and
Equipment row, and in Diagnostic's La Marzocco group. The profile holds the
icon itself: an ordered list of 1 to 16 flat SVG shapes drawn in a 24×24 box,
each an object whose one key is the element name and whose value holds its
attributes. Each build ships only its own machine's icon. The Web UI strokes
the shapes in the text color with no fill, so a profile gives the geometry and
only the stroke details a shape needs. The Linea Micra's icon:

```json
"machine_icon": [
  { "path": { "d": "M4 2.5h16a1 1 0 0 1 1 1v5l-1.6 1.6-1.2 5.9H5.8l-1.2-5.9L3 8.5v-5a1 1 0 0 1 1-1ZM10.5 5.5h3M12 9.5v2.5M5.5 18h13" } },
  { "circle": { "cx": 6.5, "cy": 5.5, "r": 1.3 } },
  { "circle": { "cx": 17.5, "cy": 5.5, "r": 1.3 } },
  { "rect": { "x": 3, "y": 16, "width": 18, "height": 5, "rx": 1 } }
]
```

| Element | Required attributes | Also accepted |
| --- | --- | --- |
| `path` | `d` | |
| `circle` | `cx`, `cy`, `r` | |
| `ellipse` | `cx`, `cy`, `rx`, `ry` | |
| `rect` | `x`, `y`, `width`, `height` | `rx`, `ry` |
| `line` | `x1`, `y1`, `x2`, `y2` | |
| `polyline`, `polygon` | `points` | |

Every element also accepts `stroke-width` (a number above 0, at most 4),
`stroke-linecap` (`butt`, `round`, or `square`), `stroke-linejoin` (`miter`,
`round`, or `bevel`), and `fill` (`none` or `currentColor`). Coordinates and
sizes are JSON numbers from −24 to 48, and `r`, `rx`, `ry`, `width`, and
`height` must be above 0. `d` and `points` hold SVG path data of at most 1024
characters: path command letters, digits, signs, exponents, spaces, commas, and
periods. The whole icon must stay within 2048 bytes of markup, because every
build carries it in each place that shows it.

Anything else fails profile resolution with the exact spot, for example
`machine.machine_icon[2].circle.r`: an unknown element or attribute, an object
with more or fewer than one key, an empty or longer list, or an icon that is
too large. Older profiles named an icon instead (`"machine_icon":
"linea-micra"`); that form now fails and points here.

### Momentary machines

Silvia Pro X uses the historical momentary source defaults:

```json
{
  "schema_version": 1,
  "id": "rancilio-silvia-pro-x",
  "display_name": "Rancilio Silvia Pro X",
  "compatibility_revision": 1,
  "brand": "Rancilio",
  "model": "Silvia Pro X",
  "integration_revision": "momentary-only-v1-unqualified",
  "integration": "none",
  "interface": { "control": "momentary", "feedback": "none" },
  "factory_defaults": {
    "operational_wall_ms": 60000,
    "momentary": {
      "start_edge": "press",
      "stop_pulse_ms": 300,
      "max_single_press_ms": 1000,
      "assume_idle_on_scale_connect": true,
      "shot_reaction_timeout_s": 0
    },
    "quick_rinse": { "enabled": false, "gesture_ms": 1000, "duration_ms": 4000 }
  }
}
```

| Field | Accepted values | Meaning |
| --- | --- | --- |
| `operational_wall_ms` | 5000–60000 | Logical operational limit seeded for the machine. |
| `start_edge` | `press`, `release` | Edge on which firmware applies logical Start/Stop. It does not change the normal physical relay mirror. |
| `stop_pulse_ms` | 50–1000 | Pulse used to request an automatic stop. Historical default: 300 ms. |
| `max_single_press_ms` | 100–5000 | Longest hold treated as one logical press. Historical default: 1000 ms. |
| `assume_idle_on_scale_connect` | Boolean | Seeds the button-only inference behavior. Historical default: `true`. |
| `shot_reaction_timeout_s` | `0`, or 3–30 | Quiet-flow inference timeout. `0` preserves the compiled historical fallback, currently 12 seconds. |
| `reed_confirm_timeout_ms` | 200–5000 | Required only when feedback is `reed`; omitted when feedback is `none`. |

The complete reed machine profile differs in identity, selects reed feedback,
and adds the historical 1000 ms confirmation timeout:

```json
{
  "schema_version": 1,
  "id": "rancilio-silvia-pro-x-reed",
  "display_name": "Rancilio Silvia Pro X with reed",
  "compatibility_revision": 1,
  "brand": "Rancilio",
  "model": "Silvia Pro X",
  "integration_revision": "momentary-reed-v1-unqualified",
  "integration": "none",
  "interface": { "control": "momentary", "feedback": "reed" },
  "factory_defaults": {
    "operational_wall_ms": 60000,
    "momentary": {
      "start_edge": "press",
      "stop_pulse_ms": 300,
      "max_single_press_ms": 1000,
      "assume_idle_on_scale_connect": true,
      "shot_reaction_timeout_s": 0,
      "reed_confirm_timeout_ms": 1000
    },
    "quick_rinse": { "enabled": false, "gesture_ms": 1000, "duration_ms": 4000 }
  }
}
```

It only resolves with the hardware profiles the machine profile declares; the
reed machine requires hardware whose reed role is present. For example:

```sh
./scripts/dev build \
  --hardware esp32-s3-relay-x1-speaker-reed \
  --machine rancilio-silvia-pro-x-reed
```

### Paddle machines

The Linea Micra uses the historical paddle source defaults, with Quick rinse
enabled. The experimental Linea Mini R and Linea Mini profiles repeat it and
differ only in identity, `cloud_model`, icon, and Quick rinse. Both machines run
their own rinse on the same paddle gesture. The Mini R leaves it to the machine
with `native_rinse`, and the Mini ships with Quick rinse disabled:

```json
{
  "schema_version": 1,
  "id": "la-marzocco-linea-micra",
  "display_name": "La Marzocco Linea Micra",
  "compatibility_revision": 1,
  "brand": "La Marzocco",
  "model": "Linea Micra",
  "integration_revision": "paddle-v1-unqualified",
  "integration": "la_marzocco_cloud",
  "cloud_model": "LINEAMICRA",
  "interface": { "control": "paddle", "feedback": "none" },
  "factory_defaults": {
    "operational_wall_ms": 60000,
    "paddle": {
      "mode": "natural",
      "return_reminder": {
        "enabled": true,
        "interval_ms": 30000,
        "max_duration_ms": 900000
      }
    },
    "quick_rinse": { "enabled": true, "gesture_ms": 1000, "duration_ms": 4000 }
  }
}
```

| Field | Accepted values | Meaning |
| --- | --- | --- |
| `paddle.mode` | `natural`, `original`, `auto` | Initial paddle behavior. Historical default: `natural`. |
| `return_reminder.enabled` | Boolean | Enables the reminder while the paddle remains ON after automatic stop. |
| `return_reminder.interval_ms` | 5000–120000 | Reminder interval. Current factory default: 30000 ms. The Web selector offers OFF, 15, 30, 60, and 120 seconds. |
| `return_reminder.max_duration_ms` | At least 60000 and the interval, up to 3600000 | Maximum reminder duration. Historical default: 900000 ms. |

Both topologies require `quick_rinse`: `enabled` is Boolean, `gesture_ms` is
100–5000, and `duration_ms` is 500–10000 without exceeding
`operational_wall_ms`. The
historical timing defaults are a 1000 ms gesture and 4000 ms duration. It is
enabled only in the Linea Micra and Linea Mini R profiles.

## Defaults, persistence, and factory reset

Machine values are factory defaults, not a forced runtime policy. They seed a
new installation and are restored by factory reset. Valid settings already in
persistent storage continue to win after a normal boot, so
changing a profile default does not silently rewrite an existing user's setup.

Topology and physical wiring are compile-time choices. A persisted setting
cannot turn a paddle build into momentary, add a missing reed, move a GPIO, or
reverse relay polarity.

## CLI override and extension rules

The JSON supplies the base configuration. Definitions in `--flags` are parsed
next and supported values update the resolved manifest before its final
validation. Other compiler definitions and warnings are passed through as
additions. For example:

```sh
./scripts/dev build \
  --hardware esp32-s3-relay-x1-speaker \
  --machine la-marzocco-linea-micra \
  --flags "-DOPEN_BREW_BY_WEIGHT_RELAY_GPIO=3"
```

Supported physical overrides cover activator, relay, present LED/speaker/USB
jumper/reed/external-safety GPIOs, their supported active levels, and timing
values. Supported machine-default overrides cover the operational wall, rinse
settings, paddle mode/reminder settings, and momentary pulse, press, edge,
idle-assumption, reaction, and reed-confirmation settings.

The following safety rules still apply after overrides:

- Profile IDs, compatibility revisions, brand, and model cannot be overridden.
- Presence flags cannot contradict the physical profile. A GPIO cannot be
  assigned to a role whose `present` value is `false`.
- Overridden GPIOs are checked again for ownership collisions.
- `OPEN_BREW_BY_WEIGHT_MACHINE_TYPE` may only repeat the type implied by the machine
  profile; a conflicting value fails.
- A machine requesting reed feedback requires hardware with `reed.present=true`.
- Buzzer support follows `speaker.present`; forcing `=1` without a speaker fails.
- The architecture cannot contradict `target`.

Development mode, JTAG, remote machine control, buzzer enablement, warnings,
and other non-physical build switches remain CLI concerns. The `--release`
profile (the default) compiles with neither admin unlock nor the JTAG console;
the `--development` profile combines `--no-auth-admin --jtag`. `--no-auth-admin`
adds `OPEN_BREW_BY_WEIGHT_DEVELOPMENT=1` for that run without saving it and
conflicts with an explicit `OPEN_BREW_BY_WEIGHT_DEVELOPMENT=0`. These profile
and unlock switches must never be added to a JSON profile.

## Generated files and runtime identity

A named build uses:

```text
build-idf/<hardware-id>--<machine-id>/
```

Its `generated/` directory contains:

- `build-profile.json`: the fully resolved hardware and machine data after
  supported overrides, plus the derived `machine_integration` and
  `machine_type`; the Web UI generator reads it for everything the Web UI shows
  about the machine (type, integration, icon, brand, model, and everyday name);
- `OpenBrewByWeightBuildProfileGenerated.h`: compile-time macros consumed by the
  firmware, including `OPEN_BREW_BY_WEIGHT_ENABLE_BUZZER` from `speaker.present`;
- `OpenBrewByWeightVersion.h` and `.cpp`: architecture and profile compatibility
  identities in the header; the commit-dependent firmware version and the OTA
  image tag in the source, so a new commit recompiles only that unit.

The build also copies the OTA image, under a name that says which pair it is for,
to `openbrewbyweight-<hardware-id>--<machine-id>-ota.bin` inside the same build
directory.
Generated files are build outputs; edit source profiles instead of editing
them.

The firmware reports `hardwareProfile`, `machineProfile`, `machineBrand`, and
`machineModel` in status/build information. OTA identity uses the architecture and
`<id>-r<compatibility_revision>` for both profiles. An image built for a different
hardware or machine compatibility identity is rejected, even when its ESP32 memory
configuration is identical. Someone can still install another machine's image
[at their own risk](features/ota.md#install-a-file-that-doesnt-match), but never one for
another board or another revision of it.

**Diagnostic → Compile flags** shows the chip, the board and the machine, each with its
revision. It also shows the build: a published release or built from source, the
ESP-IDF version and the optimization level. A release carries the repository it updates
from, so that label is a hint and not proof. Two log lines at each start leave the same
details in the log.

Architecture-only firmware builds are rejected because `n16r8` does not identify
a physical board, pinout, relay circuit, or coffee machine.

## Adding or changing a profile

1. Copy the closest profile of the same type and give it a new stable kebab-case
   file name and `id`.
2. Describe every field, including absent physical roles. Do not copy a pinout
   or machine topology based only on a product-family name.
3. Record brand and model separately for a machine. Use an `unqualified`
   integration revision until the exact circuit and machine revision pass the
   manual acceptance plan.
4. Draw the machine's `machine_icon` (see [Machine icon](#machine-icon)). A
   new machine needs no Web UI change: its build takes the icon and names from
   the profile.
5. Increment `compatibility_revision` whenever the same ID changes in a way
   that must block cross-installation OTA. A different partition table or bootloader
   needs a new revision of every hardware profile, and `release` stops without it. Use a
   new ID when it represents a different assembled controller or machine integration,
   other wiring or GPIOs included.
6. Run the profile contract test, the Web UI checks, and an exact named build:

   ```sh
   ./scripts/dev test tooling
   ./scripts/dev test web
   ./scripts/dev build \
     --hardware <hardware-id> \
     --machine <machine-id>
   ```

7. Classify the complete change and run the required validation gate. Hardware
   qualification, flashing, relay operation, and HIL require separate explicit
   authorization and evidence.

Related references: [Build](BUILD.md), [script reference](SCRIPTS.md),
[hardware installation](HARDWARE.md), [momentary behavior](settings/momentary.md),
[paddle behavior](settings/paddle.md), and [OTA image identity](features/ota-image-identity.md).
