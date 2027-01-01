# Integration API

This is the public LAN contract used by the Open Brew by Weight Home
Assistant integration. It is available in firmware `0.1.0` and later at
`http://<controller>/api/v1/integration`. Like the Web UI API, it is open by
default and must be used only on a trusted local network; while the optional
[Web UI login](settings/web-access.md) is on, it requires a token (see
[Access](#access)). It observes
brewing and manages the single webhook destination, active preset, Home Quick
Settings, and a safe queued controller restart. On La Marzocco builds it can
also turn the machine on or into standby, through the same gated path as the
Web UI's power button (see
[`POST /api/v1/integration/machine/power`](#post-apiv1integrationmachinepower)).
It cannot start, stop, or rinse, and it never drives the relay.

## Common rules

- Requests and responses use `application/json`; request bodies are limited to
  2,048 bytes and response collections to `MAX_SHOT_PRESETS` items.
- Success responses contain `apiVersion: 1`, except the integration snapshot,
  which uses `apiVersion: 2` and `minimumClientApiVersion: 2` for its unified
  `lastShot` contract. Errors use
  `{"error":"STABLE_CODE","reason":"STABLE_REASON","message":"English diagnostic"}`;
  see [Error reasons](#error-reasons).
- While the Web UI login is off, every route is open on the trusted LAN and
  needs no token. That includes reading and changing the webhook destination
  (with its Home Assistant webhook ID) and restarting the controller, so turn
  the login on when other devices on the network are not trusted. While it is
  on, every route except the [access routes](#access) needs
  `Authorization: Bearer <token>`, and any signed-in Web UI device can
  approve a pairing request.
- Responses carry no cross-origin (CORS) headers, so a web page served from
  another site cannot read the API through a visitor's browser. Call it from a
  LAN client such as Home Assistant, a script, or the controller's own Web UI.
- Every route, like the Web UI, answers only when the request's `Host` names
  the controller: an IP address (IPv4 or bracketed IPv6), its mDNS name
  `<name>.local` (including a `<name>-2.local` conflict rename), the bare name,
  or the name under `.lan`, `.home.arpa` or `.internal`, with or without a
  port. Any other host name gets `403 HOST_NOT_ALLOWED`, which keeps a website
  from reaching the controller through DNS rebinding. Point clients at the IP
  address or the `.local` name, and make a reverse proxy forward one of them.
- Durable mutations return `202` and a `requestId`; this acknowledges only that
  the existing control queue accepted the operation. Poll the request-status
  route until it reports `PERSISTED`. A mutation is not successful before that
  state. Clients time out after 10 seconds and may retry idempotent operations.
- Restart is the exception: its accepted response is final because the
  controller intentionally becomes unreachable. Do not poll its request ID.
- Webhook, preset, and Quick Settings mutations retain the firmware's existing
  safe-state gate and are rejected while a shot cycle is active. Restart is
  accepted during a shot but the existing control owner defers it until idle.

## Status and error codes

| HTTP | Code                                | Meaning                                                                            |
| ---- | ----------------------------------- | ---------------------------------------------------------------------------------- |
| 400  | `INVALID_REQUEST`                   | Malformed JSON, field, identifier, or bound                                        |
| 401  | `INTEGRATION_AUTH_REQUIRED`         | The login is on and the bearer token is missing or no longer valid                 |
| 401  | `DEVICE_PASSWORD_INVALID`           | Wrong controller password in an exchange                                               |
| 403  | `HOST_NOT_ALLOWED`                  | The `Host` header does not name this controller                                    |
| 409  | `AUTH_NOT_REQUIRED`                 | Exchange or pairing asked for while the login is off                               |
| 429  | `AUTH_COOLDOWN`                     | Five wrong controller passwords in a row from this client; retry after 30 s            |
| 429  | `PAIRING_BUSY`                      | Another pairing request is open or was just decided; retry later (at most 2.5 min) |
| 404  | `PRESET_NOT_FOUND`                  | Stable preset ID does not exist                                                    |
| 409  | `CONFIG_LOCKED_DURING_ACTIVE_CYCLE` | Existing firmware safety gate is closed                                            |
| 409  | `STALE_REVISION`                    | Quick Settings changed since the caller's snapshot                                 |
| 409  | `REQUEST_BUSY`                      | Another persistent request owns the queue/staging slot                             |
| 413  | `CONTENT_TOO_LARGE`                 | Body exceeds the fixed request buffer                                              |
| 500  | `PERSISTENCE_FAILED`                | The durable write failed                                                           |
| 503  | `CONTROL_QUEUE_FULL`                | The bounded control queue could not accept the command                             |
| 503  | `WEBHOOK_UNAVAILABLE`               | Test event could not be queued or delivered                                        |

### Error reasons

Every error body carries a third field between `error` and `message`:

```json
{
  "error": "SHOT_TRACE_BUSY",
  "reason": "SHOT_STORAGE_BUSY",
  "message": "The controller is busy with a shot, a rinse or the scale. Try again in a moment."
}
```

- `error` is the original code and it is **frozen**: no existing value ever
  changes or disappears. Keep branching on it, exactly as before.
- `reason` names the exact sentence the controller answered with. Every
  sentence has one unique stable code, so a `reason` is always more specific
  than its `error` — several sentences share the coarse `error`
  `INVALID_REQUEST`, for example, while each keeps its own `reason`.
  Reason codes are **permanent**: they never change meaning and are never
  reused.
- `message` is **non-normative**: a human debugging aid only. Its wording may
  change in any release, so never parse, match on, or present it as stable
  output — the contract is the HTTP status plus the `error` and `reason`
  codes. Map `reason` to your own text for anything a person will read.
- Some reasons are **validation rules**, not one fixed sentence: their body
  carries a `params` array between `reason` and `message`, and the sentence
  is the rule's template with the params substituted in order. Validation of
  a saved config, for example, answers:

  ```json
  {
    "error": "INVALID_CONFIG",
    "reason": "FIELD_RANGE",
    "params": ["Max shot time", "5", "60 s"],
    "message": "Max shot time must be from 5 to 60 s.",
    "field": "operationalWallMs"
  }
  ```

  `params` is purely additive: substitute it into the template when you render
  the sentence yourself, ignore it when you map `reason` to your own text.
  Parameters appear exactly as `message` shows them, without JSON escaping
  beyond the body's own quoting.

- The sentence behind each `reason` lives in one editable catalog (the Web UI
  locale, `en.json`); the controller derives both its API prose and its Web
  UI text from that catalog at build time, so the two can never drift apart.
- One remaining exception: the companion relay handshake's signed erase
  reply (see [Companion link](COMPANION_LINK.md)) keeps its frozen
  `{"error":"COMPANION_NOT_PAIRED","message":...,"erase":...}` body shape
  without a `reason` member — it is a companion-native protocol surface
  with its own `erase` member rather than a Web UI error. Its sentence is
  catalog-sourced like every other (`COMPANION_FORGOTTEN`), and whether
  the body ever adopts `{error, reason, message}` is a separate
  companion-protocol decision.

The 332 codes, grouped by the routes that answer with them.

#### Validation rule templates (parameterized)

These codes carry a `params` array; the sentence is the template with the
params substituted in order (see the example above).

| Reason                  | Template                                | `params`, in order |
| ----------------------- | --------------------------------------- | ------------------ |
| `FIELD_BOOLEAN`         | {0} must be a boolean.                  |
| `FIELD_ENUM`            | {0} must be {1}.                        |
| `FIELD_GRAMS`           | {0} must be a number of grams.          |
| `FIELD_INTEGER`         | {0} must be an integer.                 |
| `FIELD_INTEGER_MS`      | {0} must be an integer (milliseconds).  |
| `FIELD_NONZERO_INTEGER` | {0} must be a non-zero integer.         |
| `FIELD_NUMBER`          | {0} must be a number.                   |
| `FIELD_RANGE`           | {0} must be from {1} to {2}.            |
| `FIELD_RANGE_INT`       | {0} must be an integer from {1} to {2}. |
| `FIELD_RANGE_NUMBER`    | {0} must be a number from {1} to {2}.   |
| `FIELD_REQUIRED`        | {0} is required.                        |
| `FIELD_SECONDS`         | {0} must be a number of seconds.        |
| `FIELD_STRING_MAX`      | {0} can have up to {1} characters.      |

#### Sign-in, Admin unlock, and the owned Web UI routes

| Reason                             | `message` sentence                                            |
| ---------------------------------- | ------------------------------------------------------------- |
| `ADMIN_UNLOCK_COOLDOWN`            | Too many failed unlock attempts. Try again shortly.           |
| `AUTH_COOLDOWN`                    | Too many attempts. Try again in 30 seconds.                   |
| `AUTH_NOT_REQUIRED`                | This Web UI doesn't ask for a password.                       |
| `CONFIRMATION_REQUIRED`            | An explicit confirmation is required.                         |
| `DEVICE_PASSWORD_INVALID`          | That isn't the controller password. Check it and try again.   |
| `DEVICE_PASSWORD_REQUIRED`         | Enter the controller password.                                |
| `FACTORY_PASSWORD`                 | Choose a new controller password before turning on the login. |
| `INTEGRATION_REQUEST_EXPIRED`      | This Home Assistant request is no longer waiting.             |
| `LOGIN_PASSWORD_MISSING`           | password is required.                                         |
| `NEW_PASSWORD_LENGTH_INVALID`      | The new controller password must have 8 to 63 characters.     |
| `NEW_PASSWORD_NOT_FACTORY_DEFAULT` | The new controller password can't be the factory one.         |
| `NEW_PASSWORD_REQUIRED`            | Enter a new controller password.                              |
| `NOTHING_SAVED`                    | Nothing was saved.                                            |
| `OTA_JSON_REQUEST_REQUIRED`        | A JSON request is required.                                   |
| `PASSWORD_LOCKED_ACTIVE_CYCLE`     | You can change this once the shot ends.                       |
| `SESSION_NOT_FOUND`                | That device is no longer signed in.                           |
| `UI_CLAIM_REQUIRED`                | Claim WebUI control before using this API.                    |
| `UI_CLIENT_INVALID`                | X-WebUI-Client must be a 16-24 character lowercase hex id.    |
| `UI_TAKEN_OVER`                    | The Web UI is open somewhere else. Reload to use it here.     |
| `UNKNOWN_ACCESS_ACTION`            | Unknown access action.                                        |
| `UNLOCK_NOT_CONFIRMED`             | The unsafe WebUI override wasn't explicitly confirmed.        |

#### Control and status routes

| Reason                                      | `message` sentence                                                           |
| ------------------------------------------- | ---------------------------------------------------------------------------- |
| `ACTION_FIELD_INVALID`                      | The action field must be start, rinse, confirm, or stop.                     |
| `CALIBRATION_LOCKED_ACTIVE_CYCLE`           | You can change this once the shot ends.                                      |
| `CALIBRATION_RESET_BUSY`                    | The controller is busy, so nothing changed. Try again in a moment.           |
| `CONTROL_QUEUE_FULL`                        | The controller is busy. Try again in a moment.                               |
| `CONTROL_STATE_CONFLICT`                    | You can't do that right now. Wait until the machine is idle, then try again. |
| `EMPTY_JSON_REQUIRED`                       | An empty JSON object is required.                                            |
| `FIELD_ON_MUST_BE_BOOLEAN`                  | The on field must be boolean.                                                |
| `FORCED_PULSE_REQUIRES_EMPTY_OBJECT`        | The forced pulse request must be an empty object.                            |
| `GUARD_SAMPLES_LOCKED_ACTIVE_CYCLE`         | You can change this once the shot ends.                                      |
| `GUARD_SAMPLES_RESET_BUSY`                  | The controller is busy, so nothing changed. Try again in a moment.           |
| `GUARD_SAMPLES_RESET_REQUIRES_EMPTY_OBJECT` | The guard samples reset request must be an empty object.                     |
| `JSON_BODY_REQUIRED`                        | A JSON body is required.                                                     |
| `MACHINE_TYPE_UNSUPPORTED`                  | Forced switch pulses require a momentary machine build.                      |
| `NO_ACTIVE_SHOT`                            | There is no active shot to stop.                                             |
| `REMOTE_CONTROL_DISABLED`                   | This version can't control the machine remotely.                             |
| `RINSE_REQUIRES_READY`                      | Wait until the machine is idle, then try again.                              |
| `SCALE_ACTION_INVALID`                      | The action field must name a scale action the Diagnostic page offers.        |
| `SCALE_ACTION_REQUIRES_READY`               | Wait until the machine is idle, then try again.                              |
| `STATE_FIELD_INVALID`                       | The state field must be "off" or "on".                                       |
| `STATE_OVERRIDE_SWITCH_ONLY`                | Inferred-state override is only available on switch-only builds.             |
| `STATUS_PAGE_UNKNOWN`                       | Unknown status page. Use /api/v1/status/admin.                               |
| `STATUS_TOO_LARGE`                          | Status snapshot exceeds its size limit.                                      |
| `STOP_PREDICTION_FIELDS_INVALID`            | Use fullEwma, dripG (0–5 g), alpha (0.01–1.00) or quickStart alone.          |

#### Settings, presets, and setup

| Reason                                   | `message` sentence                                                                                                         |
| ---------------------------------------- | -------------------------------------------------------------------------------------------------------------------------- |
| `ADMIN_LOCKED`                           | Unlock Admin with the controller password first.                                                                           |
| `BBW_ALGORITHM_INVALID`                  | bbwAlgorithm must be corridor.                                                                                             |
| `BBW_ALPHA_BASELINE_INVALID`             | bbwAlphaBaseline must be 0.01–1.00 in steps of 0.01.                                                                       |
| `BBW_LEARNING_READ_ONLY`                 | BBW learning state is read-only.                                                                                           |
| `BULLSEYE_MELODY_TUNE_REQUIRED`          | The Bullseye melody needs a tune in RTTTL format.                                                                          |
| `BULLSEYE_RTTTL_INVALID`                 | That tune isn't valid. Paste one in RTTTL format, with up to 250 notes.                                                    |
| `BULLSEYE_STAGE_BUSY`                    | The controller is busy, so nothing changed. Try again in a moment.                                                         |
| `BULLSEYE_TEST_BUSY`                     | The controller is busy, so nothing changed. Try again in a moment.                                                         |
| `BULLSEYE_TEST_REQUEST_REQUIRED`         | A Bullseye RTTTL test request is required.                                                                                 |
| `BULLSEYE_TEST_REQUIRES_READY`           | Wait until the machine is idle, then try again.                                                                            |
| `CLOCK_SYNC_REQUIRES_IDLE`               | Wait until the machine is idle, then try again.                                                                            |
| `CONFIG_BBW_RETARE_RELATION`             | Earliest weight stop must be at least 3 s longer than Late cup time.                                                       |
| `CONFIG_BOOKOO_VOLUME_RANGE`             | Bookoo volume must be 0 (off) to 5, or 255 to leave the scale's volume unchanged.                                          |
| `CONFIG_COMBINED_TARE_REQUIRES_AUTOTARE` | To use the Bookoo combined command, turn on Tare when the shot starts.                                                     |
| `CONFIG_FAST_BEFORE_RULES`               | The shot time window must start at least 2 s after the earliest weight stop, end at least 1 s later, and use 0.5 s steps.  |
| `CONFIG_FAST_MARGIN_RULES`               | Extra yield for fast shots must be 0.5 to 25.5 g, at most half of the target, and keep the target plus extra within 200 g. |
| `CONFIG_FAST_RAMP_STEPS`                 | Fast transition must be from 0 to 25.5 s in 0.5 s steps.                                                                   |
| `CONFIG_FIELDS_INVALID`                  | Config must be a JSON object with known fields and correct types.                                                          |
| `CONFIG_DRIP_WAIT_RELATION`              | Maximum drip wait must be from 5 to 25 s and at least the minimum drip wait.                                               |
| `CONFIG_INVALID`                         | Invalid configuration.                                                                                                     |
| `CONFIG_LOCKED_DURING_ACTIVE_CYCLE`      | You can change this once the shot ends.                                                                                    |
| `CONFIG_NTP_CUSTOM_INVALID`              | The custom NTP server can have only letters, digits, dots and hyphens, up to 63 characters.                                |
| `CONFIG_PADDLE_REMINDER_RELATION`        | Paddle reminder limit must be from 1 to 60 min and at least the reminder interval.                                         |
| `CONFIG_PATCH_EMPTY`                     | Config patch must include at least one setting field.                                                                      |
| `CONFIG_RETARE_STABILITY_RELATION`       | Stable time is too long. Lower it, or raise the samples or the gap between them.                                           |
| `CONFIG_REVISION_STALE`                  | These settings changed on another screen. Reload and try again.                                                            |
| `CONFIG_SCALE_LOSS_WINDOW`               | The scale-loss stop time must be empty or between the earliest weight stop and the max shot time.                          |
| `CONFIG_SHOT_REACT_TIMEOUT_RANGE`        | Shot reaction timeout must be 0 (compiled default) or from 3 to 30 s.                                                      |
| `CONFIG_SLOW_AFTER_RULES`                | The shot time window must end at least 1 s before the max shot time, in 0.5 s steps.                                       |
| `CONFIG_SLOW_MARGIN_RULES`               | Less yield for slow shots must be 0.5 to 25.5 g and leave at least 5 g.                                                    |
| `CONFIG_SLOW_RAMP_STEPS`                 | Slow transition must be from 0 to 25.5 s in 0.5 s steps.                                                                   |
| `CONFIG_TIMING_RELATION`                 | Rinse, late cup and earliest weight stop times can't be longer than Max shot time.                                         |
| `CONFIG_WEIGHT_OFFSET_INTERNAL`          | The internal offset isn't valid, and it can't be changed from the Web UI.                                                  |
| `DATE_TIME_DISABLED`                     | You can't change the date and time while Open Brew by Weight is off.                                                       |
| `FACTORY_RESET_BUSY`                     | The controller is busy, so nothing changed. Try again in a moment.                                                         |
| `FACTORY_RESET_CONFIRMATION_REQUIRED`    | An explicit factory-reset confirmation is required.                                                                        |
| `FACTORY_RESET_NOT_CONFIRMED`            | The factory reset wasn't explicitly confirmed.                                                                             |
| `FACTORY_RESET_REQUIRES_IDLE`            | Wait until the machine is idle, then try again.                                                                            |
| `FIRMWARE_MODE_REQUIRES_IDLE`            | Wait until the machine is idle, then try again.                                                                            |
| `FIRMWARE_MODE_SAVE_FAILED`              | Couldn't turn Open Brew by Weight on or off. Try again.                                                                    |
| `HOST_NOT_ALLOWED`                       | Open the controller by its IP address or its .local name.                                                                  |
| `INVALID_LA_MARZOCCO_CONFIG`             | Some La Marzocco settings aren't valid. Check them and try again.                                                          |
| `INVALID_WEBHOOK`                        | Use an http:// address without a user name or password in it. HTTPS isn't supported.                                       |
| `JSON_TOO_LARGE`                         | JSON too large for device buffer                                                                                           |
| `LA_MARZOCCO_PRESET_STEAM_INVALID`       | laMarzoccoSteamEnabled must be true or false, and laMarzoccoSteamLevel 1, 2 or 3.                                          |
| `LA_MARZOCCO_PRESET_TARGET_RANGE`        | That temperature is outside the range your machine accepts.                                                                |
| `LA_MARZOCCO_PRESET_TARGET_UNSUPPORTED`  | This version can't change the machine settings in presets.                                                                 |
| `LA_MARZOCCO_ACTION_FIELDS_INVALID`      | action is required and all fields must be known.                                                                           |
| `LA_MARZOCCO_ACTION_UNKNOWN`             | Unknown La Marzocco action.                                                                                                |
| `LA_MARZOCCO_BOUNDED_JSON_REQUIRED`      | A bounded La Marzocco JSON request is required.                                                                            |
| `LA_MARZOCCO_BUSY`                       | La Marzocco is busy with another change. Try again in a moment.                                                            |
| `LA_MARZOCCO_CHANGE_PENDING`             | Your last change is still being saved. Try again in a moment.                                                              |
| `LA_MARZOCCO_CONNECT_FIELDS_ONLY`        | connect requires only username and password.                                                                               |
| `LA_MARZOCCO_NOT_READY`                  | Sign in to La Marzocco and choose a machine first.                                                                         |
| `LA_MARZOCCO_POWER_FIELDS_REQUIRED`      | power requires only the boolean on.                                                                                        |
| `LA_MARZOCCO_READONLY_ACTIONS`           | disconnect, refresh, relist, and acceptPolicy don't accept setting fields.                                                 |
| `LA_MARZOCCO_REQUIRES_READY`             | Wait until the machine is idle, then try again.                                                                            |
| `LA_MARZOCCO_SAVE_BUSY`                  | The controller is busy, so nothing changed. Try again in a moment.                                                         |
| `LA_MARZOCCO_SAVE_FIELDS_REQUIRED`       | save requires a selected machine and at least one valid machine option.                                                    |
| `LA_MARZOCCO_SELECT_FIELDS_REQUIRED`     | select requires serial and all machine options.                                                                            |
| `LA_MARZOCCO_SELECT_MACHINE_UNKNOWN`     | Select a machine returned by the latest account connection.                                                                |
| `LA_MARZOCCO_STA_REQUIRED`               | Connect the controller to your home Wi-Fi first.                                                                           |
| `MACHINE_POWER_DISABLED`                 | To turn the machine on or off here, allow it in Admin → Machine control.                                                   |
| `MACHINE_POWER_REQUIRES_READY`           | Wait until the machine is idle, then try again.                                                                            |
| `MAHLKONIG_ACTION_INVALID`               | action must be pair, cancel, pairing_id (with pairingId), release, trust, or forget.                                       |
| `MAHLKONIG_BODY_TOO_LARGE`               | A grinder request body is at most 1024 bytes.                                                                              |
| `MAHLKONIG_HOST_INVALID`                 | pair needs host, the grinder's IPv4 address without leading zeros, or a host name. Other actions take none.                |
| `MAHLKONIG_NOT_READY`                    | Choose an E65 or E80 grinder and enter its address first.                                                                  |
| `MAHLKONIG_OFF`                          | The Mahlkönig integration is off in Admin → Integrations.                                                                  |
| `MAHLKONIG_PAIRING_ID_INVALID`           | pairingId must be the number the grinder shows, from 1 to 4294967295.                                                      |
| `MAHLKONIG_PEER`                         | Grinder requests must come from the local network and not from a browser.                                                  |
| `NETWORK_SETTINGS_CHANGED_RETRY`         | These settings changed on another screen. Reload and try again.                                                            |
| `NETWORK_SETTINGS_LOCKED_ACTIVE_CYCLE`   | You can change this once the shot ends.                                                                                    |
| `NETWORK_SSID_PASSWORD_INVALID`          | Check the network name and the password.                                                                                   |
| `NOT_FOUND`                              | The controller doesn't have what was asked for.                                                                            |
| `NO_SCALE_PROFILE`                       | No scale profile is available to download.                                                                                 |
| `OTA_ACTION_INVALID`                     | action must be start, stop, or delete.                                                                                     |
| `OTA_SERVER_STOPPING`                    | The web server is restarting. Try again in a moment.                                                                       |
| `PREFERRED_SCALE_CLEAR_BUSY`             | The controller is busy, so nothing changed. Try again in a moment.                                                         |
| `PREFERRED_SCALE_LOCKED_ACTIVE_CYCLE`    | You can change this once the shot ends.                                                                                    |
| `PREFERRED_SCALE_MAC_INVALID`            | preferredScaleMac must be empty or a BLE address AA:BB:CC:DD:EE:FF.                                                        |
| `PREFERRED_SCALE_MAC_STRING`             | mac must be a string (empty clears the preferred scale).                                                                   |
| `PREFERRED_SCALE_NAME_INVALID`           | name contains unsupported characters.                                                                                      |
| `PRESET_ACTION_UNKNOWN`                  | Unknown preset action.                                                                                                     |
| `PRESET_NAME_TOO_LONG`                   | The preset name is too long. Shorten it: accents and non-Latin letters take up more room.                                  |
| `PRESET_SAVE_FIELDS_REQUIRED`            | save requires at least one preset recipe field.                                                                            |
| `PRESET_SAVE_FIELD_INVALID`              | save has an invalid preset recipe field.                                                                                   |
| `RELAY_INVALID`                          | The companion's relay was refused.                                                                                         |
| `RESET_HISTORY_CLEAR_BUSY`               | The controller is busy, so nothing changed. Try again in a moment.                                                         |
| `RESET_HISTORY_CONFIRMATION_REQUIRED`    | An explicit reset-history confirmation is required.                                                                        |
| `RESET_HISTORY_NOT_CONFIRMED`            | Confirm reset-history clearing explicitly.                                                                                 |
| `SAVE_BUSY`                              | The controller is busy, so nothing changed. Try again in a moment.                                                         |
| `SCALE_FORGET_LOCKED_ACTIVE_CYCLE`       | You can change this once the shot ends.                                                                                    |
| `SCALE_JSON_BODY_REQUIRED`               | JSON body is required.                                                                                                     |
| `SCALE_MAC_EMPTY_OR_BLE`                 | mac must be empty or a BLE address AA:BB:CC:DD:EE:FF.                                                                      |
| `SCALE_MAC_INVALID`                      | mac must be a BLE address AA:BB:CC:DD:EE:FF.                                                                               |
| `SCALE_MAC_STRING_REQUIRED`              | mac must be a string with the scale's BLE address.                                                                         |
| `SCALE_NAME_LOCKED_ACTIVE_CYCLE`         | You can change this once the shot ends.                                                                                    |
| `SCALE_NAME_RANGE`                       | name must be 1-30 letters, digits, spaces, or hyphens (empty clears the friendly name).                                    |
| `SCALE_NAME_SAVE_BUSY`                   | The controller is busy, so nothing changed. Try again in a moment.                                                         |
| `SCALE_PROFILE_BUSY`                     | The scale profile is changing or already downloading.                                                                      |
| `SCALE_PROFILE_CORRUPT`                  | The saved scale profile failed its checksum.                                                                               |
| `SCALE_PROFILE_UNCHANGED`                | The scale recording didn't change. Try again.                                                                              |
| `SCALE_SELECT_BUSY`                      | The controller is busy, so nothing changed. Try again in a moment.                                                         |
| `SCAN_FIELDS_INVALID`                    | scanIntensity must be balanced, aggressive, or relaxed. enabled must be a boolean.                                         |
| `SCAN_INTENSITY_UNCHANGED`               | The Bluetooth search setting didn't change. Try again.                                                                     |
| `SETUP_ACTION_CONFIRM_ONLY`              | Confirm request must include only action="confirm".                                                                        |
| `SETUP_ACTION_DISCARD_ONLY`              | Discard request must include only action="discard".                                                                        |
| `SETUP_ACTION_FINISH_ONLY`               | Finish request must include only action="finish".                                                                          |
| `SETUP_ACTION_FORGET_ONLY`               | Forget request must include only action="forget".                                                                          |
| `SETUP_ACTION_INVALID`                   | action must be "save", "forget", "confirm", "skip", "finish", "brew", or "discard".                                        |
| `SETUP_ACTION_SKIP_ONLY`                 | Skip request must include only action="skip".                                                                              |
| `SETUP_APPLY_LIVE_ONLY`                  | apply must be "live" when provided.                                                                                        |
| `SETUP_APPLY_LIVE_SETUP_ONLY`            | Live apply is available only from the setup network.                                                                       |
| `SETUP_BREW_FIELDS_INVALID`              | brewByWeight must be a boolean, with a non-zero presetId only when true.                                                   |
| `SETUP_BREW_FIELDS_ONLY`                 | Brew request accepts only action="brew" and the brewing choice.                                                            |
| `SETUP_BREW_SAVE_FAILED`                 | Couldn't save how you want to brew. Try again.                                                                             |
| `SETUP_BREW_SETUP_ONLY`                  | The brewing choice is part of setup only while the firmware is off.                                                        |
| `SETUP_DHCP_NO_STATIC_FIELDS`            | DHCP save must not include static address fields.                                                                          |
| `SETUP_NAME_INVALID`                     | Use 1 to 32 letters, numbers, spaces or hyphens, without accents. It can't start or end with a space or a hyphen.          |
| `SETUP_NAME_LENGTH`                      | Save request name must be 1-32 characters.                                                                                 |
| `SETUP_NO_NETWORK_BREW`                  | No setup network to save the brewing choice.                                                                               |
| `SETUP_NO_NETWORK_DISCARD`               | No setup network to discard a test from.                                                                                   |
| `SETUP_NO_NETWORK_FINISH`                | No setup network to finish.                                                                                                |
| `SETUP_NO_NETWORK_SKIP`                  | No setup network to skip.                                                                                                  |
| `SETUP_NO_PENDING_CONFIG`                | No pending network configuration to confirm.                                                                               |
| `SETUP_PASSWORD_OPEN_EMPTY`              | Open network password must be empty.                                                                                       |
| `SETUP_PASSWORD_REQUIRED`                | Choose your own controller password before finishing setup.                                                                |
| `SETUP_PASSWORD_SAVED_OR_EMPTY`          | Wi-Fi password must be 8–63 characters, or empty to keep the saved password.                                               |
| `SETUP_PASSWORD_SECURED`                 | Wi-Fi password must be 8–63 characters for a secured network.                                                              |
| `SETUP_SAVE_FIELDS_REQUIRED`             | Save request requires action, ssid, password, open, wifiSleep, and ipMode.                                                 |
| `SETUP_SSID_LENGTH`                      | SSID must be 1–32 characters.                                                                                              |
| `SETUP_STATIC_FIELDS_INVALID`            | Static IP save requires valid ip, netmask, gateway, and dns1.                                                              |
| `SETUP_STATIC_SUBNET_INVALID`            | Static IP, netmask, gateway, and DNS must be valid and on the same subnet (not 192.168.4.x).                               |
| `SHOT_REACT_TIMEOUT_FIELD_INVALID`       | shotReactTimeoutS must be 0 (compiled default) or an integer from 3 to 30.                                                 |
| `STATUS_BUSY`                            | The controller is busy. Try again in a moment.                                                                             |
| `TASK_PROFILER_UNCHANGED`                | The task profiler didn't change. Try again.                                                                                |
| `TIMEZONE_ALREADY_SET`                   | The time zone was already saved.                                                                                           |
| `TIMEZONE_ID_CHOOSE`                     | Choose a supported IANA time zone.                                                                                         |
| `TIMEZONE_ID_INVALID`                    | timezoneId must be a supported IANA zone name.                                                                             |
| `TIME_SYNC_DISABLED`                     | You can't set the clock while Open Brew by Weight is off.                                                                  |
| `UNKNOWN_ROUTE`                          | Unknown API route.                                                                                                         |
| `UNKNOWN_SCALE`                          | mac isn't a known scale.                                                                                                   |
| `UNSUPPORTED_MACHINE`                    | This version doesn't include La Marzocco.                                                                                  |
| `WEBHOOK_CONFIG_SAVE_PENDING`            | Your last change is still being saved. Try again in a moment.                                                              |
| `WEBHOOK_REQUIRES_READY`                 | Wait until the machine is idle, then try again.                                                                            |
| `WEBHOOK_SETTINGS_CHANGED_RETRY`         | These settings changed on another screen. Reload and try again.                                                            |
| `WEBHOOK_UNAVAILABLE`                    | The webhook worker is unavailable or its queue is full.                                                                    |
| `WIFI_SCAN_BUSY`                         | The controller is busy, so nothing changed. Try again in a moment.                                                         |
| `WIFI_SCAN_REQUIRES_READY`               | Wait until the machine is idle, then try again.                                                                            |
| `ZONE_DETECTION_REQUIRES_TIMEZONE_ID`    | Zone detection requires timezoneId.                                                                                        |

#### Companion pairing and relay

| Reason                           | `message` sentence                                           |
| -------------------------------- | ------------------------------------------------------------ |
| `ALREADY_PAIRED`                 | This controller is already paired with a companion.          |
| `AUTH_FIELDS_INVALID`            | The request fields are invalid.                              |
| `COMPANION_AUTH`                 | The relay handshake didn't authenticate.                     |
| `COMPANION_BUSY`                 | Another companion link is being opened.                      |
| `COMPANION_CODE_DENIED`          | Three wrong codes: the request was denied.                   |
| `COMPANION_CODE_MISMATCH`        | That isn't the code the companion shows.                     |
| `COMPANION_CODE`                 | Enter the six-digit code the companion shows.                |
| `COMPANION_ID_INVALID`           | The id is invalid.                                           |
| `COMPANION_IGNORED`              | This companion was ignored on this controller.               |
| `COMPANION_MEMORY`               | The controller has no memory for a companion link right now. |
| `COMPANION_NOT_PAIRED_WITH_PEER` | This controller isn't paired with this companion.            |
| `COMPANION_NOT_PAIRED`           | This controller isn't paired with a companion.               |
| `COMPANION_PEER`                 | Companions connect only from the local network.              |
| `PAIRING_BUSY`                   | Another companion's request is waiting.                      |
| `PAIRING_FIELDS_INVALID`         | The pairing request fields are invalid.                      |
| `PAIRING_KEY_MISMATCH`           | The key doesn't match an open pairing request.               |
| `PAIRING_LOCAL_NETWORK_ONLY`     | Companions pair only from the local network.                 |
| `PAIRING_NOT_PENDING`            | No companion request is waiting.                             |
| `PAIRING_NOT_READY`              | The controller is still preparing this request.              |
| `PAIRING_RATE_LIMITED`           | Wait a few seconds before asking again.                      |
| `RELAY_CONTENT_TYPE_REQUIRED`    | Send the relay request as application/json.                  |
| `RELAY_FIELDS_INVALID`           | The relay request fields are invalid.                        |
| `RELAY_LOCAL_NETWORK_ONLY`       | Companions relay only from the local network.                |
| `UNKNOWN_COMPANION_ACTION`       | Unknown companion action.                                    |
| `UNSUPPORTED_MEDIA_TYPE`         | Send the pairing request as application/json.                |

#### The public integration routes

| Reason                                 | `message` sentence                                                                                   |
| -------------------------------------- | ---------------------------------------------------------------------------------------------------- |
| `ACCESS_PAIRING_BUSY`                  | Another pairing request is open. Try again shortly.                                                  |
| `AUTH_REQUIRED`                        | Sign in with the controller password.                                                                |
| `BOUNDED_JSON_REQUIRED`                | A bounded JSON request is required.                                                                  |
| `CONTROLLER_AUTH_NOT_REQUIRED`         | This controller doesn't ask for a password.                                                          |
| `CORRELATION_ID_INVALID`               | correlationId must be 1-64 URL-safe characters.                                                      |
| `EMPTY_BOUNDED_JSON_REQUIRED`          | An empty bounded JSON object is required.                                                            |
| `INTEGRATION_AUTH_REQUIRED`            | Connect with the controller password or approve this request in the Web UI.                          |
| `INTEGRATION_SNAPSHOT_OVERFLOW`        | The integration snapshot exceeded its fixed buffer.                                                  |
| `LAST_SHOT_OVERFLOW`                   | The last shot exceeded its fixed buffer.                                                             |
| `PRESETS_LOCKED_ACTIVE_CYCLE`          | You can change this once the shot ends.                                                              |
| `PRESET_CHANGE_BUSY`                   | The controller is busy, so nothing changed. Try again in a moment.                                   |
| `PRESET_ID_INVALID`                    | id must be a non-zero preset ID.                                                                     |
| `PRESET_NOT_FOUND`                     | That preset doesn't exist anymore.                                                                   |
| `PRESET_SNAPSHOT_OVERFLOW`             | The preset snapshot exceeded its fixed buffer.                                                       |
| `PRESET_UPDATE_PENDING`                | Your last change is still being saved. Try again in a moment.                                        |
| `QUICK_SETTINGS_BOUNDED_JSON_REQUIRED` | A bounded Quick Settings JSON request is required.                                                   |
| `QUICK_SETTINGS_BUSY`                  | The controller is busy, so nothing changed. Try again in a moment.                                   |
| `QUICK_SETTINGS_CHANGED_RETRY`         | These settings changed on another screen. Reload and try again.                                      |
| `QUICK_SETTINGS_FIELDS_INVALID`        | Provide baseRevision and one or more valid Quick Settings fields, or revertAfter or revertNow alone. |
| `QUICK_SETTINGS_LOCKED_ACTIVE_CYCLE`   | You can change this once the shot ends.                                                              |
| `RESTART_QUEUE_BUSY`                   | The controller is busy, so nothing changed. Try again in a moment.                                   |
| `RESTART_REQUIRES_EMPTY_OBJECT`        | Restart requires an empty JSON object.                                                               |
| `SETTINGS_UPDATE_PENDING`              | Your last change is still being saved. Try again in a moment.                                        |
| `SHOT_CURVE_BUSY`                      | The last shot's curve is still loading. Try again in a moment.                                       |
| `SHOT_STORAGE_BUSY`                    | The controller is busy with a shot, a rinse or the scale. Try again in a moment.                     |
| `STATS_HEADER_OVERFLOW`                | The stats charts exceeded their fixed buffer.                                                        |
| `STATS_QUERY_INVALID`                  | window must be 10, 25, 50 or 100 and preset a preset ID from 0 (All) to 255.                         |
| `UNKNOWN_INTEGRATION_ROUTE`            | Unknown integration API route.                                                                       |
| `WEBHOOK_BOUNDED_JSON_REQUIRED`        | A bounded webhook JSON request is required.                                                          |
| `WEBHOOK_CONFIG_INVALID`               | A valid bounded http:// webhook configuration is required.                                           |
| `WEBHOOK_SAVE_BUSY`                    | The controller is busy, so nothing changed. Try again in a moment.                                   |
| `WEBHOOK_SETTINGS_LOCKED_ACTIVE_CYCLE` | You can change this once the shot ends.                                                              |
| `WEBHOOK_STATUS_OVERFLOW`              | The webhook status exceeded its fixed buffer.                                                        |
| `WEBHOOK_TEST_NOT_QUEUED`              | Couldn't send the test message. Try again.                                                           |
| `WEBHOOK_UPDATE_PENDING`               | Your last change is still being saved. Try again in a moment.                                        |

#### Firmware updates (OTA)

| Reason                               | `message` sentence                                                                                                     |
| ------------------------------------ | ---------------------------------------------------------------------------------------------------------------------- |
| `ARCH_MISMATCH`                      | This file is for another machine or controller board. Choose the one for yours that ends in -ota.bin.                  |
| `BAD_IMAGE`                          | This isn't a firmware file for the controller. Choose the file for your machine that ends in -ota.bin.                 |
| `BAD_LENGTH`                         | This file is too small to be a firmware update.                                                                        |
| `BUSY`                               | Another firmware update is already running.                                                                            |
| `COMMIT_FAILED`                      | Couldn't install the update. Your current version is still running.                                                    |
| `DEVICE_PASSWORD_OR_UNLOCK_REQUIRED` | Unlock Admin with the controller password first.                                                                       |
| `DOWNGRADE`                          | This file is older than the version on the controller.                                                                 |
| `INTERNAL`                           | This version can't check updates. Install the new one over USB.                                                        |
| `NOTHING_STAGED`                     | Upload a firmware file first.                                                                                          |
| `NO_IDENTITY`                        | This controller can't tell which updates are made for it. Update it once over USB.                                     |
| `NO_MEMORY`                          | The controller doesn't have enough memory for the update right now. Restart it and try again.                          |
| `NO_TAG`                             | This isn't an Open Brew by Weight firmware file.                                                                       |
| `OK`                                 | The update is uploaded and checked.                                                                                    |
| `ONLINE_UPDATE_ACTION_INVALID`       | Choose check, install or cancel, and give the version to install.                                                      |
| `ONLINE_UPDATE_RUNNING`              | The controller is already checking for updates or installing one. Try again in a minute.                               |
| `ONLINE_UPDATE_UNAVAILABLE`          | This firmware isn't an official release, so install updates from a file.                                               |
| `OTA_ALREADY_FLASHED`                | An update is already installed. Restart the controller to use it.                                                      |
| `OTA_FLASHED_WAITING_RESTART`        | An update is already installed. Restart the controller to use it.                                                      |
| `OTA_FLASH_REQUIRES_READY`           | Wait until the machine is idle, then try again.                                                                        |
| `OTA_IMAGE_FLASHED_RESTART`          | The update is installed. Restart the controller to use it.                                                             |
| `OTA_IMAGE_IDENTITY_FIELDS_INVALID`  | size, sha256, arch, hardware, machine, version, and transferId must identify one image.                                |
| `OTA_INVALID_RANGE`                  | Range headers must agree. Offsets and non-final lengths must be aligned to 4096 bytes.                                 |
| `OTA_JOURNAL_FAILED`                 | Couldn't start the update. Your current version is still running. Try again, and check Diagnostic if it keeps failing. |
| `OTA_OFFSET_MISMATCH`                | The upload didn't finish. Reload this page and try again.                                                              |
| `OTA_PATCH_RANGE_MISMATCH`           | PATCH must contain matching offset, length, and Content-Range headers.                                                 |
| `OTA_RANGE_NOT_IN_SESSION`           | The upload didn't finish. Reload this page and try again.                                                              |
| `OTA_RESTART_PENDING`                | An update is already installed. Restart the controller to use it.                                                      |
| `OTA_SESSION_CONFLICT`               | Another update is already in progress. Discard it to upload a different file.                                          |
| `OTA_SESSION_CREATE_FIRST`           | Create /api/v1/ota/session, then upload PATCH ranges.                                                                  |
| `OTA_SESSION_EXPIRED`                | The upload didn't finish. Reload this page and try again.                                                              |
| `OTA_SESSION_IDENTITY_MISMATCH`      | The upload didn't finish. Reload this page and try again.                                                              |
| `OTA_SESSION_IDENTITY_REQUIRED`      | A JSON OTA session identity is required.                                                                               |
| `OTA_SHA256_MISMATCH`                | The file was damaged during the upload, so nothing was installed. Try again.                                           |
| `OTA_UPDATE_REQUIRES_READY`          | Wait until the machine is idle, then try again.                                                                        |
| `PENDING_VERIFY`                     | The controller is still checking the version it's running. Try again in a moment.                                      |
| `RECEIVE_FAILED`                     | The upload was interrupted. Choose the same file to continue.                                                          |
| `REVISION_MISMATCH`                  | Install this version over USB once, with the file that ends in -full.bin. You'll lose your presets, shots and settings. |
| `SAFETY_LOST`                        | The paddle moved or a shot started, so the update was canceled. Upload the file again.                                 |
| `SESSION_REQUIRED`                   | Create an OTA session before sending image ranges.                                                                     |
| `TOO_LARGE`                          | This firmware file is too big for the controller.                                                                      |
| `UNAVAILABLE`                        | This controller can only be updated over USB.                                                                          |
| `UNKNOWN`                            | The firmware update failed.                                                                                            |
| `VERIFY_FAILED`                      | The file was damaged during the upload, so nothing was installed. Try again.                                           |
| `WRITE_FAILED`                       | Couldn't save the update. Your current version is still running. Try again.                                            |

#### Scales, records, and diagnostics

| Reason                                   | `message` sentence                                                                          |
| ---------------------------------------- | ------------------------------------------------------------------------------------------- |
| `ACTIVATION_HISTORY_CLEAR_FAILED`        | Couldn't clear the activation history. Try again, and check Diagnostic if it keeps failing. |
| `ACTIVATION_HISTORY_CLEAR_NOT_CONFIRMED` | The activation-history clear wasn't explicitly confirmed.                                   |
| `ACTIVATION_HISTORY_CLEAR_REQUIRES_IDLE` | Wait until the machine is idle, then try again.                                             |
| `AUDIT_ERASE_FAILED`                     | Couldn't clear the audit log. Try again.                                                    |
| `AUDIT_EXPORT_UNAVAILABLE`               | The audit log isn't available.                                                              |
| `AUDIT_LOG_CLEAR_REQUIRES_READY`         | Wait until the machine is idle, then try again.                                             |
| `AUDIT_LOG_DELETE_NOT_CONFIRMED`         | Confirm audit-log deletion explicitly.                                                      |
| `AUDIT_VERBOSE_UNAVAILABLE`              | The controller's clock isn't set yet. Try again in a moment.                                |
| `CRASH_CLEAR_REQUIRES_READY`             | Wait until the machine is idle, then try again.                                             |
| `CRASH_DELETE_NOT_CONFIRMED`             | Confirm crash deletion explicitly.                                                          |
| `CRASH_ERASE_FAILED`                     | Couldn't clear the crash records. Try again.                                                |
| `CRASH_TEST_ARCHIVE_UNAVAILABLE`         | Download and empty the saved crash records before running a crash test.                     |
| `CRASH_TEST_NOT_CONFIRMED`               | Choose a crash test and confirm it explicitly.                                              |
| `CRASH_TEST_PENDING`                     | A crash test is already waiting to run.                                                     |
| `CRASH_TEST_REQUIRES_IDLE`               | Wait until the machine is idle, then try again.                                             |
| `FIELD_ENABLED_MUST_BE_BOOLEAN`          | enabled must be a boolean.                                                                  |
| `HISTORY_DELETE_REQUIRES_IDLE`           | Wait until the machine is idle, then try again.                                             |
| `HISTORY_RECORD_ID_REQUIRED`             | A non-zero history record id is required.                                                   |
| `HISTORY_RECORD_NOT_FOUND`               | That record doesn't exist anymore.                                                          |
| `LAST_SHOT_NOT_FOUND`                    | There is no last shot to rate.                                                              |
| `LOOP_TIMING_UNAVAILABLE`                | Couldn't reset the loop timing. Try again.                                                  |
| `NO_CRASHES`                             | No saved crash records are available.                                                       |
| `NO_SHOT_TRACE`                          | No shot trace is available since the last restart.                                          |
| `SCALE_TIMING_UNAVAILABLE`               | Couldn't reset the longest scale gap. Try again.                                            |
| `SHOT_DELETE_REQUIRES_IDLE`              | Wait until the machine is idle, then try again.                                             |
| `SHOT_HAS_NO_TRACE`                      | This shot has no stored trace.                                                              |
| `SHOT_HISTORY_CLEAR_FAILED`              | Couldn't clear your shots. Try again, and check Diagnostic if it keeps failing.             |
| `SHOT_HISTORY_CLEAR_NOT_CONFIRMED`       | The shot-history clear wasn't explicitly confirmed.                                         |
| `SHOT_HISTORY_CLEAR_REQUIRES_IDLE`       | Wait until the machine is idle, then try again.                                             |
| `SHOT_ID_REQUIRED`                       | A non-zero shot id is required.                                                             |
| `SHOT_NAME_FIELDS_INVALID`               | id, boot and end must name a shot.                                                          |
| `SHOT_NOT_FOUND`                         | That shot doesn't exist anymore.                                                            |
| `SHOT_RATING_FIELDS_REQUIRED`            | A rating 0-5 and either a shot id or lastShot is required.                                  |
| `SHOT_RATING_REQUIRES_IDLE`              | Wait until the machine is idle, then try again.                                             |
| `SHOT_STORAGE_BUSY`                      | The controller is busy with a shot, a rinse or the scale. Try again in a moment.            |
| `SHOT_STORAGE_UNAVAILABLE`               | Couldn't read the saved shots. Try again.                                                   |
| `SHOT_TRACE_SAVING`                      | This shot's trace is still being saved. Try again in a moment.                              |
| `SHOT_TRACE_UNAVAILABLE`                 | Couldn't read the shot trace. Try again.                                                    |

## Access

These routes always answer without a token. They let a client discover whether
the controller asks for one and obtain it without the user copying anything.

### `GET /api/v1/integration/info`

```json
{
  "apiVersion": 1,
  "name": "openbrewbyweight",
  "firmwareVersion": "0.1.0",
  "authRequired": true,
  "relayFeatures": 1
}
```

`name` is the controller's device name. `authRequired` is `true` only while the
Web UI login is on. `relayFeatures` is for [Open Brew by Weight Companion](COMPANION_LINK.md#relay-features);
other clients can ignore it.

### `POST /api/v1/integration/auth`

Exchanges the controller password, once, for the integration token:
`{"password": "<controller password>"}` returns `{"apiVersion": 1, "token": "<32
lowercase hex digits>"}`. The client must not keep the password. Wrong
passwords share the Web UI's failure counter and cooldown.

### `POST /api/v1/integration/pair` and `GET /api/v1/integration/pair?id=<id>`

Asks the person at the Web UI to approve the client instead. `POST` with `{}`
returns `{"apiVersion": 1, "id": 3735928559, "code": "4821", "expiresInS":
120}`; show `code` to the user, who sees the same four digits in the Web UI and
taps **Allow** or **Deny**. Poll `GET ?id=<id>` about once a second; `state` is
`pending`, `approved`, `denied`, `expired`, or `unknown`. `approved` carries
`token` exactly once. Only one request exists at a time: an open request
blocks new ones for up to 2 minutes, and a denied or expired one (or an
approved one whose token was not fetched) for 30 s more.

### Token rules

- One integration token exists at a time; a new exchange or approval replaces
  the previous one.
- It survives restarts and device-password changes. It ends when the user taps
  **Disconnect** in Admin → Access, turns the login off, or restores the factory
  password.
- Any `401 INTEGRATION_AUTH_REQUIRED` means "ask the user again": start a
  reauthentication with either method above.

## Routes

### `GET /api/v1/integration`

Returns identity, compatibility, current shot state, the newest recorded shot,
preset revision, and the complete Quick Settings snapshot.

```json
{
  "apiVersion": 2,
  "minimumClientApiVersion": 2,
  "deviceId": "AA:BB:CC:DD:EE:FF",
  "wifiMac": "AA:BB:CC:DD:EE:FF",
  "bluetoothMac": "AA:BB:CC:DD:EE:10",
  "manufacturer": "Open Brew by Weight",
  "model": "Open Brew by Weight",
  "firmwareVersion": "0.1.0",
  "capabilities": [
    "webhook_v1",
    "preset_select_v1",
    "quick_settings_v1",
    "restart_v1",
    "stored_shots_v1",
    "preset_rules_v1",
    "last_shot_curve_v1",
    "stats_charts_v1"
  ],
  "shotState": "idle",
  "bootId": 123,
  "activePresetId": 2,
  "presetRevision": 19,
  "quickSettings": {
    "revision": 19,
    "activePresetId": 2,
    "brewByWeight": true,
    "noScaleBbwMode": "warn_once",
    "autoToManualGuardEnabled": true,
    "slowExtractionGuardEnabled": true,
    "fastExtractionGuardEnabled": true,
    "avoidAccidentalTouchEnabled": true,
    "cupProtectionEnabled": true
  },
  "lastShot": null,
  "lastActivation": null,
  "stats": {
    "window": 10,
    "shotCount": 0,
    "totalDurationS": 0,
    "avgDurationS": null,
    "avgYieldG": null,
    "avgErrorPct": null,
    "avgFlowGps": null,
    "shotsPerDay": null,
    "durationsS": []
  },
  "shotEpoch": 57,
  "companion": null
}
```

`lastShot` is nullable and describes the newest good shot in shot history: a
confirmed non-rinse cycle longer than 12 seconds with a valid final yield over
2 g. Shot history also stores the other cycles started with a scale as bad
shots, which no integration field reports; other completed activations appear
only in `lastActivation`. A bad cycle never changes `lastShot`: its cycle
fields (`cycleId`, `stopDetail` and the like) come from the last cycle when
that cycle is this shot, otherwise from the last good shot, exactly as Home
shows it.
When present, `lastShot` contains
`cycleId`, `shotId` (the shot's id in shot history, the `id` column of
[the last shot route](#get-apiv1integrationshotslast)), `uptimeMs`, `durationMs`, `targetWeightG`, `presetId`, `presetName`,
`shotType`, `stopDetail`, `savePending`, and the optional `firstDropMs`, `weightG`,
`averageFlowGps`, and `rating` fields defined by the webhook contract. When the
controller has a valid clock at shot completion, it also includes
`endedAtUnixSec` (UTC) and `endedAtLocalSec`; otherwise both are absent.
The local value uses the saved time zone's offset at shot completion and stays
fixed if the zone changes later. Consumers should use `endedAtUnixSec` for an
unambiguous instant.
`savePending` is true while the deferred flash write still needs confirmation;
if saving fails, the record remains in RAM for a retry. Firmware with the
earlier v1 snapshot instead had distinct `lastShot` and `lastGoodShot` fields.
Clients that require that older meaning should check `apiVersion` before using
the new field.

`lastActivation` mirrors the newest activation-history record (the Web UI
History page). It is null before the first activation after a full data reset
and otherwise carries `id`, `type` (`shot`, `rinse`, `other`, `backflush`, `cleaning`,
`power_on`, or `no_scale_guard_aborted`), `durationS`, `hasWallTime`,
`endedAtUnixSec`, and `endedAtLocalSec`.

`backflush` identifies a confirmed automatic-cleaning activation, including an
interrupted one. Duration measures electrical activation, not certified program
completion. `cleaning` (the Web UI's **Full clean**) is a
[guided cleaning](features/guided-cleaning.md) or rinse only that ran water,
measured from start to end. Neither updates shot statistics. Both additive
types preserve the existing history record layout and schema; firmware older
than the `cleaning` type reports such a record as `unknown`. Later firmware
may add types here and in `integration_history_end`: a client should show a
type it does not know as unknown rather than reject the snapshot or event
(the Home Assistant integration 0.9.2 and earlier rejects `cleaning`).

`stats` carries the rolling aggregate the Web UI Stats page shows by default:
`window`, `shotCount`, `totalDurationS`, `avgDurationS`, `avgYieldG`,
`avgErrorPct`, `avgFlowGps`, `shotsPerDay`, and `durationsS` for the duration
chart. `window` is always `10`: the integration aggregate covers the newest ten
good shots, including manual and timer-only endings, whichever
window the Web UI shows. `avgErrorPct` is the mean absolute percentage miss of
the newest ten weight cuts (normal, raised or lowered cut line), measured
against the cut line at the stop rather than the target. Unavailable averages are `null`.
The controller derives these values from RAM; the Web UI streams the same
object over its data WebSocket, and this payload carries it under `stats`,
alongside `savePending`.

`shotEpoch` names the current state of shot history: it changes whenever a
shot is stored, rated, deleted, or the history is cleared, so a client reads
the [stats charts](#get-apiv1integrationstats) again only when it moved.
`companion` is `{"address":"192.168.1.20"}` while a paired
[companion](features/companion.md) keeps the shot archive (Admin →
Companion, Shot archive on), and `null` otherwise. That companion serves the
same Stats header over the whole history, up to 1,000 shots, at
`GET https://<address>/__companion/archive/stats?window=&active=&epoch=`
(HTTPS only, under the certificate authority it offers at
`http://<address>/openbrewbyweight-ca.crt`), answering once its copy reached
`epoch`, the `shotEpoch` above. Home Assistant prefers it and falls back to the
controller's own route.

La Marzocco builds add the `machine_power_v1` capability and `machinePower`:
`on`, `off` (standby) or `unknown`, the same assumed power state the
controller acts on. It counts an accepted command and a retained reading
until the machine confirms otherwise, and reads `unknown` without an account,
with **Show power state** off, or before the first reading. They also add
the `machine_standby_v1` capability and `machineStandby`, the saved standby
rules: `{"afterShot":false,"afterShotMinutes":15,"whenIdle":false,"idleMinutes":60}`.
Other builds leave out all of them.

`shotState` is `idle` or `brewing`. `wifiMac` and `bluetoothMac` repeat the
station interface addresses as upper-case `AA:BB:CC:DD:EE:FF` strings; the
Bluetooth address uses the controller's Bluetooth MAC base. Receivers may
surface them as device connections but must keep using `deviceId` as the
stable identity.

### `GET /api/v1/integration/request`

Returns the most recent durable command as
`{"apiVersion":1,"requestId":17,"state":"PERSISTED"}`. Compare its ID with
the mutation response. Valid terminal states are `PERSISTED`, `FAILED`, and
`CANCELED`.

### `GET /api/v1/integration/webhook`

Returns `enabled`, `url`, `brewState`, `firstDrop`, `end`, `presetChanges`, and
`deferDuringShot`. When that flag is true, queued requests wait while a shot is
active; a request that already started is never cancelled.

The read-only `delivery` object reports the outbound worker without Admin
access:

| Field                                                          | Meaning                                                                                                         |
| -------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------- |
| `workerReady`, `sending`                                       | The delivery task runs; a request is in flight                                                                  |
| `held`, `queued`                                               | Outbound admission currently withholds events (shot deferral or scale acquisition); events waiting in the queue |
| `lastEvent`, `lastAttemptAgoMs`                                | Newest attempted event and its age, or `null` before the first attempt                                          |
| `lastSuccess`, `lastHttpStatus`, `lastError`                   | Outcome, receiver HTTP status (0 when none arrived), and ESP-IDF error code                                     |
| `lastPhase`, `lastCancellation`                                | Request phase reached (`prepare` … `response`) and why it was cancelled, if it was                              |
| `sent`, `dropped`, `staleConfigDropped`, `workerStartFailures` | Counters since boot                                                                                             |

Each failed attempt is also logged at Warning level in the `integration`
category of the Diagnostic log ring; a delivery given up on is logged once at
Error level (`webhook dropped`) and kept in the audit log.

### `PUT /api/v1/integration/webhook`

Requires all webhook fields. The URL must be a bounded `http://` URL without
embedded credentials. Repeating the same request is successful and does not
create another destination.

### `POST /api/v1/integration/webhook/test`

Accepts `{"correlationId":"<1-64 URL-safe>"}` and queues the matching `test`
event. The event echoes `correlationId` so Home Assistant can prove that its
newly registered receiver is reachable.

### `GET /api/v1/integration/presets`

Returns a bounded snapshot. With the `preset_rules_v1` capability each item
is the same preset render the Web UI draws its preset chart from (shortened
here to one item):

```json
{
  "apiVersion": 1,
  "revision": 19,
  "activeId": 1,
  "items": [
    {
      "id": 1,
      "name": "Double · Adaptive",
      "isFactory": true,
      "brewByWeight": true,
      "ratioLinked": false,
      "doseG": 18.0,
      "goalWeightG": 36.0,
      "fastBeforeS": 27.0,
      "slowAfterS": 36.0,
      "fastMarginG": 6.0,
      "slowMarginG": 3.0,
      "operationalWallMs": 50000,
      "bbwProtectionMs": 12000,
      "fastExtractionGuardEnabled": true,
      "slowExtractionGuardEnabled": true,
      "grindHintsEnabled": true,
      "laMarzoccoBrewTargetC": 93.0,
      "laMarzoccoSteamEnabled": true,
      "laMarzoccoSteamLevel": 3,
      "fastRampS": 5.0,
      "slowRampS": 5.0,
      "fastCurve": "even",
      "slowCurve": "even",
      "fastCurveHardness": 0.0,
      "slowCurveHardness": 0.0,
      "shotStats": { "n": 5, "total": 5, "minS": 21.4, "maxS": 34.2, "medianS": 30.6 },
      "firstDropS": 4.9,
      "firstDropN": 5,
      "arrivalsS": [21.4, 29.1, 30.6, 32.7, 34.2],
      "grindHint": null
    }
  ]
}
```

`id`, `name`, and `isFactory` are the original contract; the rest is
additive. Each side eases between the target and its extended or shortened
cut line over its own transition: `fastRampS` before the window and
`slowRampS` after it (0–25.5 s; 0 is a step), along a curve named by
`fastCurve` / `slowCurve` (`early`, `even` or `late`: where the change is
steepest) with a continuous hardness `fastCurveHardness` /
`slowCurveHardness`: a number 0.0–100.0 in 0.5 steps (earlier firmware sent
the strings `soft`, `medium` or `hard`, which `SET` still accepts). The
curves are the regularized incomplete beta I(u; a, b) of the firmware's
`RAMP_CURVES`, blended between the two adjacent integer curves at a
fractional hardness; a reader that draws the line must use the same exact
integer law to match the stops. Earlier firmware sent one top-level
`cutRampS` for both sides instead. The rule fields mirror the preset
editor: the on-recipe window runs from `fastBeforeS` to `slowAfterS`, the
cut line is raised by `fastMarginG` before it and lowered by `slowMarginG`
after it when the matching guard is enabled, nothing is cut before
`bbwProtectionMs`, and the shot ends by `operationalWallMs`. `shotStats` and
`arrivalsS` describe the preset's newest timed shots (arrival times at the
target, oldest first), `firstDropS` is their median first drop (`firstDropN`
shots; `0` falls back to other presets), and `grindHint` is the Web UI grind
hint object or `null`. `ratioLinked` is the Web UI's dose and yield link
(the Recipe chain button), which Settings and Home's target dial both follow;
it never changes the cut. `laMarzoccoBrewTargetC`, `laMarzoccoSteamEnabled`
and `laMarzoccoSteamLevel` (1–3) only matter on La Marzocco builds; other
builds refuse them with `LA_MARZOCCO_PRESET_TARGET_UNSUPPORTED`. A save may
change the brew target only while the connected machine has reported its brew
range, and only to a value inside that range. What the machine is sent is that
value brought inside the range, and nothing before the machine has reported
one. Only the settings the machine does not already hold are sent; a level is
sent only while the preset keeps steam on and the machine sets steam by level. The statistics follow every stored good shot (bad shots never count),
so Home Assistant's read after the `end` webhook already returns the new
arrival.

Preset IDs are stable while an item exists and names are unique. A fresh or
factory-reset controller has the six factory presets (ids 1–4, 254 and 255),
which can be restored but not deleted. User presets never receive a factory id.
Ristretto (id 254) always stops at its 27 g target (1:1.5, window 22–29 s,
92.0 °C brew target on a Linea Micra). Manual (id 255) has brew by weight off.
A controller updated from earlier firmware gains Ristretto after Single · Fixed
on restart when a slot is free and no preset is named "Ristretto".

### `GET /api/v1/integration/shots/last`

Available with the `last_shot_curve_v1` capability. Returns the shot that
`lastShot` in the snapshot describes as one row of the Web UI Stats page,
with its weight curve:

```json
{"apiVersion":1,"cols":"id,bootId,endedAtMs,…,actualWeightSource,rating,badReason",
 "shot":[1042,30,930100,true,…,"post_drip",4,null,
   {"wD":"AAAA…","wBreakBefore":[],"wHeld":[],"wTruncated":false,
    "dropS":5.200,"dropCg":20,"extendedS":null,"extCg":null,"atmS":null,
    "atmCg":null,"atmClearedS":null,"endS":31.000,"endCg":3632}]}
```

`shot` is `null` before the first qualifying shot. When the shot's curve
cannot be read right now, the route answers `503 SHOT_CURVE_BUSY` instead of
the shot without its curve: right after a boot, until the controller has
loaded the newest curves back from storage, and, rarely, during a shot or its
drip delay when the newest good shot is older than the curves kept in memory.
Keep the copy you hold and read it again on your next refresh (the Home
Assistant integration does this). `cols` names the row's
values in order and the last element is the curve object; read values by
column name, because later firmware may add columns. The columns and curve
keys are the ones the Stats page and the [shot JSON export](schemas/README.md)
use: for example `goalG`, `actualG`, `durationS`, `firstDropS`, `doseG`,
`ratio`, `targetTempDeciC`, `cutLineG`, `arrivalS`, `verdict`, `stopDetail`,
`scaleName`, and the rule the shot ran with (`fastBeforeS`, `slowAfterS`,
`fastMarginG`, `slowMarginG`, `delayS`, `wallS`, `fastRampS`, `slowRampS`,
`fastCurve`, `slowCurve`, `fastCurveHardness`, `slowCurveHardness`).
`badReason` is `short`, `no_yield` or `low_yield` for a bad shot and `null`
for a good one; this route always returns a good shot.

`wD` is the curve as base64 point records: each point is a time step in
milliseconds (one byte, or `255` followed by the absolute time as a
little-endian `uint16`) and a weight step in centigrams (one signed byte, or
`-128` followed by the absolute weight as a little-endian `int16`), starting
from 0 ms and 0 cg. `wBreakBefore` lists points that start a new segment,
`wHeld` points the scale held, and the scalars mark the first drop, a
fast-shot extension, the scale-loss takeover, and the end of the shot.

The newest 500 curves are kept in memory, so this route's curve is normally
there at once; a shot without a stored curve comes with an empty one. The row
is a few kilobytes, so read it once per shot: after the `end` webhook, and only when the snapshot's `lastShot.shotId` differs from the
`id` of the shot you already hold.

### `GET /api/v1/integration/stats`

Available with the `stats_charts_v1` capability. Requires `window` (`10`,
`25`, `50`, or `100`) and `preset` (`0` for All, or a preset id) and returns
the header the Web UI Stats page draws its charts from, for that window and
chart preset, plus `good`, how many good shots the log holds:

```json
{"apiVersion":1,"good":42,"stats":{"window":10,"shotCount":10,…,
 "dens":[{"lo":18.0,"hi":42.0,"a":25.0,"b":33.0,"shared":true,"n":[2,7,1],"h":[0,1,…]},true],
 "cons":{"t":[281,295,…],"p":2,"f":250,"s":330,"v":[0,1,…]},
 "facets":{"presets":[[2,"Double"]],"scales":[[2884452355,"Lunar"]]},
 "preset":2,"cut":{"t":360,"p":2,"e":[12,-8,…]}}}
```

`stats` is exactly the [Stats live updates](#stats-live-updates) header
(`dens`, `cons`, `facets`, `preset`, and `cut`, with the aggregate fields),
so a client draws the Shot time, Shot consistency, Recipe timing, and Cut
accuracy charts as the Web UI does. A `preset` without good shots in the log still answers;
follow the Web UI and pick All, or the active preset, when `facets` does not
list it. Offer each window smaller than `good` plus the smallest one covering
it, and no choice up to ten shots. `400 STATS_QUERY_INVALID` refuses any other
query. Like the companion's record sync, the route answers
`503 SHOT_STORAGE_BUSY` during a shot and its drip delay, a rinse, or while the
scale connects: read it again after the `end` webhook. The header changes only
when the shot log does, so read each window and preset a client shows once
after the `end` webhook, a deletion, or a cleared history, never on a timer.

### `PUT /api/v1/integration/presets/active`

Requires `{"id":2}`. The `202` response identifies the existing persistent
command. After it reaches `PERSISTED`, read the preset snapshot for the
authoritative active value. A failed or timed-out write never reports the
candidate as confirmed.

An optional controller setting loads a chosen preset on the first scale
connection after the controller starts: `defaultPresetId` in
`POST /api/v1/config` (0 or a missing field keeps the last preset; a preset id
that no longer exists is rejected like any invalid save). The automatic apply
is indistinguishable from a manual one — same command, revision bump,
`presets_changed` webhook and machine-settings flow — and never runs while a
cycle is active. Later reconnects in the same boot do not re-apply it.

### `PUT /api/v1/integration/quick-settings`

Requires `baseRevision` plus one or more settings. Boolean settings are
`brewByWeight`, `autoToManualGuardEnabled`, `slowExtractionGuardEnabled`,
`fastExtractionGuardEnabled`, `avoidAccidentalTouchEnabled`, and
`cupProtectionEnabled`; `noScaleBbwMode` accepts `off`, `warn_once`, or
`require_scale`. Settings sent together are one change: they are validated
together and go live all at once or not at all, with one revision, one
`quick_settings_changed` webhook, and one restart of the revert timer. Unknown,
duplicate, or incorrectly typed fields are rejected. Instead of settings, the
request may carry only `revertAfter` (`next_shot`, `15m`, `30m`, `60m`, or
`keep`) to choose how long overrides last, or only `revertNow: true` to drop
every override at once. A request with a single setting, as earlier clients
send, keeps working unchanged.

The Web UI header panel sends one such request per pause: switches flip at
once on screen, and about 0.3 s after the last tap only the switches that end
up different from the controller's values travel, at most one request every
second. A switch turned back before then sends nothing.

These are the same session-only overrides as the Web UI header panel. A change
applies to the next shot immediately and is never written to flash, a preset,
or the shared settings: it lasts until the active preset changes or the
controller restarts, which restores the saved values. `revertAfter` can end it
sooner: after the next shot that ends (rinses and abandoned starts excluded),
or 15, 30, or 60 minutes after the last override change, each change restarting
one shared timer. The controller performs the revert itself, waits for an
active cycle to end and the relay to open, and then emits
`quick_settings_changed`. The policy is RAM-only and returns to `60m` at boot. `brewByWeight=false`
stops shots manually for now without changing the preset. Snapshots and
webhooks report the effective values, overrides included, so the Web UI and
every integration show the same state. Overrides are refused during an active
cycle. A later Settings save that changes the same shared setting, or an edit
of the active preset's Brew by weight, fast or slow choice, replaces the
override with the saved value.

In the Web UI, which is separate from this API, the Home stream marks the
overrides as `quickRevert.overrides`, a bit mask in field order: `brewByWeight`
(1), `noScaleBbwMode` (2), `autoToManualGuardEnabled` (4),
`slowExtractionGuardEnabled` (8), `fastExtractionGuardEnabled` (16),
`avoidAccidentalTouchEnabled` (32), and `cupProtectionEnabled` (64); 0 means no
override is active. The Settings stream adds `quickRevert.saved`, the saved value
each active override hides, keyed by the same field names, so the Settings form
shows saved values while Home shows the effective ones.

The command completes as soon as it is live, so its `lastCommand` reaches
`PERSISTED` without a flash write; an unchanged value completes immediately.
Authoritative-refresh rules are otherwise identical to active-preset selection.

### `POST /api/v1/integration/restart`

Requires the exact empty object `{}`. A `202` response means the existing safe
restart path accepted the request. During an extraction it waits for the cycle
to end; it never closes the relay or resumes a cycle after boot. This trusted-
LAN route exposes no actuation counterpart.

### `POST /api/v1/integration/machine/power`

Available with the `machine_power_v1` capability. Requires exactly
`{"on":true}` (turn on) or `{"on":false}` (standby); anything else is
`400 LA_MARZOCCO_POWER_FIELDS_REQUIRED`. It runs the Web UI's power action
with the same checks in the same order, documented under the
[La Marzocco Web API](#la-marzocco-web-api): `403 MACHINE_POWER_DISABLED`
while **Admin → Machine control** is off (the default), then
`409 LA_MARZOCCO_NOT_READY`, `409 MACHINE_POWER_REQUIRES_READY` during any
active cycle, `409 LA_MARZOCCO_STA_REQUIRED`, and `503 LA_MARZOCCO_BUSY`.
`202` means queued, not done: the result arrives as a `machine_power`
webhook. The Web UI log names Home Assistant on every accepted request and on
refusals. Builds without La Marzocco answer `404 UNSUPPORTED_MACHINE`.

### `PUT /api/v1/integration/machine/standby`

Available with the `machine_standby_v1` capability. Changes the standby
rules of **Settings → Machine power** with a patch of at least one of
`afterShot` and `whenIdle` (booleans), `afterShotMinutes` (5, 10, 15, 20 or 30) and `idleMinutes` (30, 45, 60, 90, 120, 180 or 240); every field it omits
keeps its saved value. Anything else, a repeated field or another delay is
`400 LA_MARZOCCO_SAVE_FIELDS_REQUIRED`; during a shot or another cycle it is
`409 LA_MARZOCCO_REQUIRES_READY`, and without a connected account
`409 LA_MARZOCCO_NOT_READY`. It saves through the Web UI's own La Marzocco
path, so the same `503 LA_MARZOCCO_CHANGE_PENDING` and
`503 LA_MARZOCCO_SAVE_BUSY` apply, and `202` reports the request id that
`lastCommand` follows. A rule only ever sends standby and needs
**Show power state**; see the [Linea Micra guide](settings/linea-micra.md#standby-on-its-own).
Builds without La Marzocco answer `404 UNSUPPORTED_MACHINE`.

### `POST /api/v1/diagnostic/audit/empty`

Erases the durable audit log and the RAM latch. Requires the Admin unlock (or
a development build) and the exact body `{"confirm":"EMPTY_AUDIT_LOG"}` while
the machine is Ready; responds `200` with `{}` on success. Mirrors
`crashes/empty` semantics (gate, confirmation, single flash owner).

### `POST /api/v1/diagnostic/audit/verbose`

Arms or stops a 30-minute verbose audit hunt session with
`{"enabled":true|false}`. While armed, marked debug events join the audit log
in addition to the always-audited errors and allowlisted warnings, and the
loop-gap audit limit drops from 200 ms to 100 ms (see
[loop-gap audit records](SCHEDULABILITY.md#loop-gap-audit-records)). Requires a
synchronized wall clock; without one it responds `409 AUDIT_VERBOSE_UNAVAILABLE`.
The session is RAM-scoped (a reboot ends it) and never affects control.

### `GET /api/v1/diagnostic/audit`

Downloads the whole retained audit log (durable window plus RAM latch, oldest
first) as a plain-text attachment (`openbrewbyweight-audit.txt`): a small header
with the store state, then one tab-separated line per record — wall time in
UTC (or `unset` when the record predates clock synchronization), level,
category, event, and the full detail text. It needs only the active Web UI
session, since the records hold no passwords or keys; emptying the log still requires
the Admin unlock. The Wi-Fi records do name the network and its access points.

The diagnostic stream carries the audit surface on its own fingerprinted
frame under `changes.audit`: `state` (`ready` / `unsupported` / `io_error`),
`retained`, `dropped`, `rateLimited`, `verboseUntilUtcSec`, and `items` with
the newest records (`sequence`, `wallSec`, `level`, `category`, `code`,
`text`); the debug export's records also carry `atMs`, `argument1` and
`argument2`. In both this frame and the debug export, `text` is the full
human-readable detail, rebuilt from the record's
stored arguments and excerpt — for example
`health heap low free=31000 largest=12000 (limits 49152/16384 bytes)`. Loop-gap
(`health loop gap high`, `health loop gap episode`, `health loop gap stack`), boot (`firmware boot`),
crash (`crash capture`) and [link](SCHEDULABILITY.md#link-audit-records) records store a binary context instead of an
excerpt, and their `text` renders it after the headline, up to 767 characters
in all;
see [loop-gap audit records](SCHEDULABILITY.md#loop-gap-audit-records). A
`firmware boot` record's `argument2` is the uptime, in seconds, at which the
previous run ended (records from earlier firmware hold the packed firmware
version there); a `crash capture` record's `argument1` is the crashed boot id
(0 when unknown) and `argument2` the crash PC (0 when unknown); a
`clock set` record's `argument1` is the boot id and `argument2` the uptime, in
seconds, of its first time sync; a
`health loop gap stack` record's `argument1` is the gap and `argument2` the
time the loop iteration had run when its stack was read, both in ms. The
debug export's `audit` section carries the same records for the whole
retained window.

### `POST /api/v1/diagnostic/scale-profile`

Starts, stops, or deletes the scale profile capture, or turns automatic
sessions on or off. Requires the exclusive Web UI claim like every owned API
route. The body is `{"action":"start"}`, `{"action":"stop"}`,
`{"action":"delete"}`, or `{"action":"auto","enabled":true|false}`
(`enabled` is accepted with `auto` only); replies `202 Accepted` with a
request id that follows the common acknowledgement rules. `auto` is a
persisted setting (off by default, cleared by factory reset): its result
reaches `persisted` once the settings_persist worker has written it, and it
is refused like other configuration changes while configuration is locked.
Bounded state (including `state`, `persistence`, counts, `stopReason`,
`lostCount`, `autoStart`, and `canStart`/`canStop`/`canDelete`/`canDownload`)
is reported as `scaleProfile` in the diagnostic status document.

Capture has no duration or capacity cutoff: the records form a 16,384-slot
ring that overwrites its oldest record once full, so a capture ends only on
request (`user`), when an automatic session replaces it (`superseded`,
never saved), or when its scale leaves (`scale_gone`, saved like a user Stop).
The health worker stops a running capture that was recording when the link
dropped, automatic or not, once the scale ended that link itself or the link
has been down for 30 minutes, never while a brew cycle is active; a capture
started after the drop keeps running. `elapsedMs` reports elapsed capture time. A user Stop saves the
newest 8,192 records in time order (the flash payload is unchanged); a
superseded session never touches flash.

With `autoStart` on, the health worker decides once per scale connection: a
new session starts when none is recording, when the scale ended the previous
link itself (`REMOTE_DISCONNECTED`, the scale's power-off), or when the link
was down for 30 minutes or more; any other reconnection continues the running
session, and a running session is never restarted while a brew cycle is
active (a connection that finds no session recording starts one even then). The
disconnect reason is latched when the link drops, before reconnection scans
replace it. A restart refused while a download streams or a flash step runs is
retried on the next tick. Every decision is written to the log (and so to the
Web UI log) with its reason.

| Status field                     | Meaning                                                                                                                                           |
| -------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------- |
| `recordCount` / `recordCapacity` | Records held by the current capture, or saved in flash (at most 8,192) / ring slots (16,384). Empty/preparing states expose zero current records. |
| `overwritten`                    | Older records of the session that are no longer held: overwritten by the ring, or, once saved, also those left out of the flash payload.          |
| `windowMs`                       | Time between the oldest and the newest record held in memory; zero when none are held (empty, or saved and released).                             |
| `autoStart`                      | Whether automatic sessions are on.                                                                                                                |
| `weightCount` / `eventCount`     | Weights and events appended over the whole session, including overwritten ones.                                                                   |
| `lostCount`                      | Records the capture refused; the ring refuses none, so new captures report zero.                                                                  |

`canDownload` is true while recording as well. `persistence` remains the
authority for pending/saving/saved/failed state: recorded bytes are not
claimed as durable before the save completes.

### `POST /api/v1/diagnostic/scale-action`

Sends one command to the connected scale, like the buttons in **Diagnostic →
Scale**. The body is `{"action":"<name>"}` with one of `tare`, `start`,
`stop`, `reset`, `tare_start`, `beep`, `keep_awake`, `power_off`, `read_mode`,
or `set_mode`; replies
`202 Accepted` with a request id that follows the common acknowledgement
rules. An unknown action answers `422 SCALE_ACTION_INVALID`, and a request
during a cycle `409 SCALE_ACTION_REQUIRES_READY`. The control task refuses a
command the connected scale does not support, or any command while none is
connected. The status stream's `scale.actions` lists the actions the connected
scale supports (empty without one). `keep_awake` restarts the scale's auto-off
countdown, or sends the link heartbeat when the scale has no countdown.

`set_mode` also needs `"mode"`, the position of the wanted mode in the status
stream's `scale.modes`, a list of names that is empty for a scale without modes:
`{"action":"set_mode","mode":1}`. A missing or unknown position, or a `mode` sent
with another action, answers `422 SCALE_ACTION_INVALID`. The `202` only accepts
the request: the mode the scale reports, before and after a change, is written
to the log.

### `GET /api/v1/diagnostic/scale-profile/download`

Streams the current or most recent capture as a chunked `text/plain`
attachment (`Content-Disposition: attachment`,
`Cache-Control: no-store`). A trace that stopped but has not finished saving
downloads from memory and is labeled accordingly; Start, Delete and automatic
restarts are refused while the download streams, while Stop is not.

A recording downloads without stopping. The handler freezes a window of the
newest held records (all but the 1,024 oldest ring slots, which give the
writer room while the window is ordered), orders it outside the capture lock
from keys copied in short lock holds, and reads it in batches of 32. The
header says `saved=no (recording)` and `stopReason=none`, and `durationMs` is
the elapsed time at the request. If the recording overwrites a record before
it is sent, the stream ends with
`# truncated: N records overwritten during download`, where `N` counts the
records of the window that were not sent. A Stop during such a download
delays the save until the download ends.

The `records=` header line also carries `overwritten=N`: the session's older
records the file does not hold. `weights=` and `events=` count the whole
session.

The trace retains the 32-byte record layout and schema version 1; new event IDs
are appended, preserving the meaning of saved records. `STATE_CHANGED` rows
contain a named scalar signal, `from`, `to`, originating `capture` sequence,
and connection generation. `from=initial` means the first control-owner
observation in this capture, not a transition from an assumed default.
Control observations are contiguous batches; their timestamps are observation
times, independently of the initial header snapshot. No initial observations
means control was not observed before capture stopped. Unchanged signals are
omitted; a new connection generation renews the observations.

New `PROFILE_START` rows state `limit=rolling`; earlier `limit=capacity`,
`maxMs` and timeout overrun rows remain readable, as does the `buffer_full`
stop reason of traces saved by earlier firmware. Durations and exported
relative times can exceed the 32-bit millisecond rollover: ordinal bits 0–23
hold the append count (wrapping) and bits 24–31 the high word of the record
time. The header word after `checksum` (`durationMsHigh`) holds the high word
of `durationMs`, and the next one (`omittedCount`) the session's older
records the trace does not hold. Traces saved by earlier firmware used bits
14–31 for the time extension; their times read the same unless the capture
ran longer than 49.7 days. Readers that decode binary records must combine
these words before sorting or displaying long captures.

Signals cover cup presence, settling and removal qualification, reference/mass
validity, tare eligibility/presentation/reasons, request and placement IDs,
accessory settling, stream and weight control, retare/baseline waiting, first
flow/touch phases, brew protection, scale-loss guard, and pending finalization.
`IDLE_STATUS` uses the same decision rule as Web status, with readable
`waiting_for_settle` and `ready_for_cup` names for Web `empty` and `ready`.
Other booleans use 0/1. `*_CG` values are signed centigrams (unknown references
are rendered `unknown`); `*_MS` values are milliseconds. Effective tare/cup
thresholds and timing settings are emitted initially and when they change.
Raw `WEIGHT` rows retain the received floating-point weight precision.

`TARE_PHASE` preserves queued/writing/succeeded/failed command transitions even
when they occur between control observations. Its ID belongs to the idle-tare
request namespace; `boundary` is a capture sequence. `TARE_REJECTED` identifies
the placement in `context`; a placement while idle tare is not eligible is
rejected with its eligibility reason (for example `maintenance`).
`CUP_QUALIFICATION_RESET` uses context 0 for empty
pan, 1 for cup placement, and 2 for accessory settling. Their `pkt` is the
control packet sequence. `CUP_ANCHOR_REJECTED` marks one steady empty-pan
plateau rejected as off the empty reference, with its `placement` and signed
`offset_cg`. `CUP_RESET` is a logical reset, not proof of physical
removal. `CUP_PLACED` with `source=tare` is a cup the shot-start tare proved
before it had time to qualify. `FINALIZE_CANCELLED` distinguishes cup
continuity, a new cycle, rinse, and Relearn (`new_coffee`). `DRIP_HOLD_END` closes every other drip
hold with the recorded yield as its weight, `held_ms` since the stop and a
`reason`: `immediate` (minimum wait 0), `max_wait` or `no_reading`; `settled`
appears only in profiles from firmware where a settle still ended the hold. A
hold the cup lift ends is a `FINALIZE_CANCELLED` with cup continuity, which a
scale that reconnects during the hold loses too.
The `settings=` header line ends with `dripMs:` minimum/settle/maximum waits. Existing shot-end reasons continue to describe guard stop outcomes.

For correlation, follow `IDLE_REQUEST_ID`/`IDLE_PLACEMENT_ID`/`IDLE_ORIGIN` for
idle tare, and `SHOT_TARE_REQUEST_ID`/`RETARE_REQUEST_ID`/`CYCLE_ID` for shot
tare. Do not equate idle request IDs with shot request IDs, or packet sequences
with capture sequences. A zero sequence means no specific sample is identified
(for example, a timer-only observation). Transport success does not establish
physical zero; baseline confirmation and timeout remain separate events.
For existing `TARE_REQUEST` rows, `seq` is the qualifying control packet for
idle/accessory tare and zero for shot/manual requests. A return from writing
to queued in `TARE_PHASE` means the worker deferred the write; it is not success.
Internal per-sample counters, UI rendering, unrelated network state, and
unreported physical scale-button actions are outside this trace's scope.

The capture still reserves a terminal record and reports overflow/loss. Its
per-signal deduplication cache is bounded PSRAM, reset for every capture;
no new partition, endpoint, or control owner is introduced. Older captures
remain readable; unknown event IDs render their numeric payload safely.

### `GET /api/v1/diagnostic/shot-trace`

Downloads one [shot trace](SHOT_TRACE.md) as chunked
`application/octet-stream`. Requires the exclusive Web UI claim like every
owned route. A trace exists for every brew cycle started with a scale; its
header links it to the stored shot by id, boot id and end time, and carries a
CRC-32. Nothing is read or sent while a shot runs.

- **Without a query**: the newest completed trace still in RAM, as the
  attachment `openbrewbyweight-shot-trace.bin` with `Cache-Control: no-store`.
  RAM keeps at most the last two traces until they are saved; after a
  restart it has none until the next shot, except an
  [interrupted trace](SHOT_TRACE.md#interrupted-traces) recovered from the
  crash.
- **`?id=<shot id>&boot=<boot id>&end=<endedAtMs>`**: that shot's trace from
  its [flash pool](SHOT_TRACE.md#flash-pool) record, the trace section only.
  A stored shot is reached only through its summary, so all three must match
  the shot's Stats row (`id`, `bootId`, `endedAtMs`); a deleted shot has
  none. `id=0&boot=<boot>&end=<end>` is a trace without a summary: an
  interrupted one (`end=0`, the boot that crashed) or one whose shot the log
  refused (Diagnostic Shot storage lists the newest 16 by boot and end). The URL names an
  immutable record, so the answer carries `ETag: "<record CRC, 8 hex>"` and
  `Cache-Control: private, max-age=31536000, immutable`; a request with that
  `If-None-Match` gets `304` without the body.

| Status | Code                     | When                                                                                                                                                                                                                                                                     |
| ------ | ------------------------ | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| `200`  | —                        | The trace, 800 B to 16 KiB (792 B for one saved before the drip waits)                                                                                                                                                                                                   |
| `304`  | —                        | `If-None-Match` names the record's current ETag                                                                                                                                                                                                                          |
| `404`  | `NO_SHOT_TRACE`          | No query: no trace since the last restart (or the recovered one failed verification). With a query: no summary with that identity, the shot has no trace (made without one, or a later shot's capture overwrote it before it was saved), or the pool recycled the record |
| `409`  | `SHOT_TRACE_BUSY`        | The controller may not read storage now: a shot runs (cycle start to the end of its drip delay), or a rinse, a closed relay, a scale connecting or a maintenance lease holds the durable write gate                                                                      |
| `409`  | `SHOT_TRACE_SAVING`      | The shot's record is not written yet (its curve or trace still waits, or the pool is not recovered after the boot); ask again shortly                                                                                                                                    |
| `422`  | `INVALID_SHOT_TRACE`     | The query is not three whole numbers `id`, `boot` and `end`                                                                                                                                                                                                              |
| `503`  | `SHOT_TRACE_UNAVAILABLE` | The pool failed to recover, or a flash read failed                                                                                                                                                                                                                       |

A shot that starts mid-download, or a record the ring recycles while it is
sent, ends the stream without its terminating chunk, so the client sees a
broken download, never other data.

### `GET /api/v1/diagnostic/shot-trace/vocabulary`

The names of a trace's numbers, from the firmware's own tables, so the Web UI
needs no copy of them: `{"version":<vocabulary version>,"profile":[…],
"debug":[…],"signals":[…],"endReasons":[…],"weightSources":[…]}`, each list
indexed by the event kind, debug code, signal, end reason or yield source
(an unused number is `""`).
Names apply to traces whose header has the same `vocabularyVersion`. The list
changes only with the firmware, so the Web UI asks with the firmware version
string as the query (`?fw=1.1.0%2Babc1234`): for a unique build identity
(`x.y.z+sha`) the answer is cacheable (`Cache-Control: private,
max-age=31536000, immutable`); a build with uncommitted changes (`-dirty`) or
without Git (`+unknown`) answers `Cache-Control: no-cache`. About 6 KB.

### `GET /api/v1/diagnostic/shot-storage`

The Diagnostic **Shot storage** section, read on demand when the section opens
(it is not in the polled status). Needs Admin or the public Diagnostic page,
like the other Diagnostic actions. `409 SHOT_STORAGE_BUSY` while the
controller may not read storage, as for `SHOT_TRACE_BUSY`.

```json
{
  "ready": true,
  "lastError": "none",
  "poolBytes": 5476352,
  "liveBytes": 1212416,
  "reclaimableBytes": 20480,
  "unindexedBytes": 61440,
  "unusedBytes": 4182016,
  "records": 412,
  "meanRecordBytes": 2992,
  "droppedRecords": 0,
  "good": 380,
  "bad": 30,
  "traceOnly": 1,
  "interrupted": 1,
  "traces": 402,
  "truncated": 3,
  "sinceShotId": 7,
  "sinceLocalSec": 1792840364,
  "pendingCurves": 0,
  "pendingTraces": 0,
  "tracesDropped": 0,
  "shotCapacity": 1000,
  "orphanTraces": [
    { "boot": 43, "end": 918204 },
    { "boot": 41, "end": 0 }
  ]
}
```

`poolBytes` = `liveBytes` + `reclaimableBytes` + `unindexedBytes` +
`unusedBytes`. A record is live while a summary of its identity exists, or
when it is a trace without one (shot 0); a deleted or evicted shot's record is
reclaimable until the ring recycles it. `good` and `bad` count the live
records of good and bad summaries, `traceOnly` the traces of shots the log
refused and `interrupted` the interrupted ones. `orphanTraces` lists these
traces without a shot, newest first, at most 16, by `boot` and `end` (`end` 0
is interrupted); each is reached through the trace route with `id=0`. `traces` counts the
live records holding a trace and `truncated` those whose events did not all
fit. Records written or recycled while the section is read can shift a count
by one.
`sinceShotId` and `sinceLocalSec` (local Unix seconds, `0` without wall time)
are the oldest stored shot that still has its record. `pendingCurves` and
`pendingTraces` (0 to 2) wait for the worker, `tracesDropped` counts traces a
later shot's capture overwrote before they were saved since the restart, `droppedRecords`
those the full index dropped since the last recovery, and `lastError` is
`none`, `read`, `erase`, `program`, `lock`, `too_large` or `source`.
`shotCapacity` is how many summaries the history keeps (an upper bound for
how many shots the pool can serve, whatever their size). `ready` is `false`
until the pool is recovered after the boot.

## Web UI record API

Neither record page has a REST read: Stats and History both subscribe over
the owned WebSocket (see [History live updates](#history-live-updates) and
[Stats live updates](#stats-live-updates)). Both surfaces require the active
`X-WebUI-Client` obtained from `POST /api/v1/ui/claim`. They are separate from
the public integration routes described above. Mutations stay confirmed REST
commands: `POST /api/v1/stats/clear|delete|rate`,
`POST /api/v1/history/clear|delete`. The four clear and delete commands also
need the Admin unlock of the caller (a companion screen's own, through the
relay): without it they answer `401 ADMIN_LOCKED` before reading the body or
touching a store, and a successful one refreshes the unlock like the other
Admin routes. Development builds keep them public. `POST /api/v1/stats/rate`
needs no unlock. The former `POST /api/v1/last-shot/clear` is removed.

`GET /api/v1/auth` answers `{"loginRequired":…,"signedIn":…,
"adminUnlocked":…,"deviceName":"…"}`. `adminUnlocked` is the caller's own
Admin unlock (always `true` on development builds and on the setup network);
reading it never extends the unlock. The companion asks it, as the
requesting screen, before deleting a record or the log history it alone
keeps.

A save may name the state its form was filled from, so a form left open on
one screen cannot silently undo another screen's save: `POST /api/v1/config`
takes `baseRevision` (the config `revision`), and the webhook and Wi-Fi
saves (`POST /api/v1/webhooks` and `POST /api/v1/network` with
`"action":"save"`) may send `baseRevision` set to `webhooks.revision` or
`network.revision` from `GET /api/v1/status/admin`, an opaque number that
changes whenever those settings do. A stale one answers `409`
(`CONFIG_REVISION_STALE` for the config, `STALE_REVISION` for webhooks and
Wi-Fi) and nothing is saved; without `baseRevision` nothing changes.

Stats and History frames both carry `boot`, `total`, `offset`, `limit`, and
`hasMore`. Stats frames also
carry `stats` (the firmware-computed aggregate, without the integration
payload's `window`, `totalDurationS` and `durationsS`, which the page does not
show) and `rows`. The first frame
of a page names the row fields once in `cols`, a comma-separated list; each
row is then an array of those values in that order, followed by the row's
curve object. The browser rebuilds the row objects (the same fields the table
and CSV export use) before validating them; pages larger than the frame
budget continue across frames with `rowBase` and `more` until a terminating
frame, and continuation frames reuse the page's `cols`. History frames carry
`records`. Paging and sorting parameters are unchanged: `offset`, `limit`, and `dir` (`asc` or `desc`), plus
`sort` (`date` or `rating`) for Stats. The page sizes used by the browser are
ten shots and twenty activations. Both lists filter in the firmware (History
`types`, Stats `filter`, below): `total`, `offset`, `hasMore`, and every page
count the matching records only, so each page is full of matches in the
selected order.

The browser derives each shot's error from its displayed yield and goal;
WS rows omit `errorG` and `errorPct`. Per-shot `bootId` remains part of the
row identity. History records carry `hasWallTime` and both timestamps;
the unused `hasWeight` flag is omitted. These owned Web UI projections
ship with the embedded frontend and do not change the public integration API.

Record frames carry no page-level UI state: ownership and the edit gate, the
clock anchor, timezone, firmware version and header signals come from the
Home stream, which the firmware sends first in every dispatch on the same
socket. Accepted WebSocket ops (claim, bind,
activity, and the view subscriptions) retain the confirmation of pending
Wi-Fi settings on a station connection.

Home's live stream and the Admin status response include
`connections` (the Home stream names the scale link `scale.available`
instead of `connections.bluetoothConnected`): `wifiConnected` and
`bluetoothConnected` are booleans;
`wifiLevel` and `bluetoothLevel` are firmware-calculated levels:
`1` weak, `2` medium, `3` strong, or `null` when unavailable. The connection
booleans determine whether to display disconnected, regardless of a cached level.
`wifiName` is the connected station SSID; `bluetoothName` is the connected
scale's saved friendly name, falling back to its recognized model name, or to
its advertised BLE name when the model is unknown. Names
are empty when the link is disconnected or no matching scale identity is
available. The browser hides these identities when the snapshot is stale.
Wi-Fi refers to the controller's station link, and Bluetooth refers to its scale
link. Valid readings range from −128 through 0 dBm. The header uses three
display levels: weak below −80 dBm, medium from −80 to below −60 dBm, and
strong at −60 dBm or above. Once a link has a level, it changes only when the
reading clears the boundary by 3 dB (for example, medium becomes strong at
−57 dBm and strong drops to medium below −63 dBm), so a link sitting on a
boundary does not flicker. A disconnected link takes
precedence over any reading. Stale control snapshots or missing measurements
show unavailable signal quality. These display fields add no radio queries or
extra polling requests and do not change the public integration endpoints.

### Home live updates

The claimed browser binds the existing WebSocket at `/api/v1/ui/ui-stream`
with `{"op":"bind","client":"<claimed X-WebUI-Client>"}`. A reconnecting page
adds the `presetsTag` of the presets it still holds; when it matches, that
connection's first Home snapshot omits `presets` (it still carries
`presetsTag`) and the page keeps its copy. Home sends `presetsTag` with every
presets change. The bind also carries the page's standing subscriptions as
`"ops":[…]`, each exactly the op it would otherwise send on its own (Settings,
History, Stats, Diagnostic and its log), so a reconnect costs one request
frame; a page with nothing to replay omits the list. The controller runs them
in order once the bind is accepted, and one it rejects, or a list that is not
an array, closes the stream with code 4003 like a separate op. A request
frame holds at most 640 bytes, so the page sends any subscription that does
not fit (a Stats subscribe with a long filter) as its own op after the bind.
Home receives an
initial snapshot and then field changes, without periodic REST status requests.
While a browser is connected and a scale is streaming, the firmware's periodic
comparison of the published state runs right after every second weight sample
(about every 200 ms with a 10 Hz scale, never closer than 150 ms), so stream
traffic stays clear of the scale's next Bluetooth reading. Without a scale,
while it is silent, or when two samples take longer than 300 ms, it compares
every 300 ms. Urgent updates (shot start and end, control changes, and
subscription requests) are sent immediately.
Unchanged displayed values produce no Home data frames. Weight
and timer are inspected only while the scale is connected, at the displayed
precision (0.1 g and 0.1 s); unavailable readings become `null` once.
`scale.batteryPct` is the connected scale's battery as a whole percent (0–100)
when its protocol reports one, otherwise `null`. It is display-only: the
firmware publishes a drop at once and a rise only from 3 points up, and the
field changes only with that published value, so it adds no frames of its own
during a shot. `scale.timerStuck` is true when the scale accepted the last timer
start and its timer never moved. It stays until the next shot or rinse
starts, or until the controller corrects the scale's mode.

A Home snapshot has `v: 1`, `type: "home"`, `boot`, `snapshot: true`, and
`changes`; a Home increment carries only `type` and `changes`, and continues
the identity of the last snapshot on the socket.
The header uses the firmware-calculated signal levels described above.
RSSI changes within a level produce no signal delta; raw RSSI remains
available in Diagnostics. The header popups display level names without dBm.
The initial snapshot supplies the complete Home state; subsequent `changes`
objects contain only changed paths, such as `scale.timerMs` or
`laMarzocco.websocket.cleaning`. Objects such as `presets` are replaced as a
unit when they change. Reliable, ordered WebSocket delivery applies these
scalar assignments in order. The shot card and curve retain their independent
sequence and cursor contract on the same socket. A shot snapshot
(`snapshot: true`) names the whole identity (`v`, `boot`, `seq`, `cycle`,
`stale`, `phase`, `cursor`) and carries the complete card and curve.
Each following frame carries only `seq` and `cursor` (plus `stale` and `phase`
together when either changed), the card fields that changed, which the browser
merges over the previous card, the curve points after the previous cursor
(with `wBreakBefore` or `wHeld` left out when the new points add no index to
it; a snapshot always carries both), and
the curve scalars (`wTruncated` and the markers: first drop, extension, scale
loss and recovery, end) that changed. A frame whose card did not change
carries an empty `card` object; everything a frame omits continues from the
previous one, and a sequence gap requests recovery. Only a new shot or controller boot, a reconnect or resync, or a
change to an already sent point starts a new snapshot. Equipment updates do not resend an
unchanged shot card or curve. Commands continue to use the existing
HTTP endpoints and ownership checks.

Micra firmware streams an informational boiler-readiness layer on the same
frames: `laMarzocco.readiness` (the derived rollup: `off`, `warming_up`,
`waiting_for_steam`, `ready`, `needs_water`, or `unknown`),
`laMarzocco.boiler.coffee.state` and `laMarzocco.boiler.steam.state`, and each
boiler's `readyAtUtcSec` estimate, and `laMarzocco.boiler.steam.level`:
`level_1`–`level_3`, `none` for a steam boiler set by temperature (Linea Mini,
which offers no steam power), or `unknown` before the machine has reported
it. `readyAtUtcSec` is an absolute UTC second
timestamp (0 when the machine gave no estimate), and the browser derives the
ticking countdown locally, so a stable estimate emits no frames. Readiness is
never evidence for control; power stays ON/OFF-only.
`laMarzocco.warmingSinceUtcSec` is the UTC second this controller first saw the
current warm-up (`warming_up` or `waiting_for_steam` with the machine on; a
controller that starts mid-warm-up uses its first observation), kept through
new estimates and cleared to 0 once the machine is ready, off, or of unknown
power: it changes once per warm-up, and the browser fills Home's warm-up ring
from it and the later `readyAtUtcSec` on its own clock. `machineControl.power`
is `true` while **Admin → Machine control → Allow turning the machine on and
off** is on (Micra firmware only); it decides whether Home offers the power
button and authorizes nothing by itself.

Builds whose machine profile carries a `cleaning_program` stream
[guided cleaning](features/guided-cleaning.md): `cleaning.program` (sent once:
`control` `latch`, `reed` or `guide`, `doseG`, and `stages` with `name`,
`group`, `cycles`, `pumpMs`, `restMs`), `cleaning.status` (an object replaced
as a unit: `view`, the last `end`, `stage`, `cycle`, `rest`, `confirmed`,
`armedOff`, `water`, `fromStart`), `cleaning.leftS` (whole seconds left in a
pump, rest or pause, else 0), `cleaning.waitS` (time before an idle step ends
the run: whole minutes above 60 s, seconds below), `cleaning.rinseNeeded`,
`cleaning.lastUtc` (the newest Full clean, 0 when unknown), and
`cleaning.reminder` (**Admin → Maintenance → Weekly cleaning reminder**,
`cleaningReminderEnabled` in `/api/v1/config`, which needs Admin unlock).
Countdowns change once per second only
while a phase runs. The state is `CLEANING` while a run is active. The Web UI
drives it with `POST /api/v1/control/cleaning` and `{"action":"start"|"rinse"|"confirm"|"stop"}`.
Only `start` needs the Admin unlock (`401 ADMIN_LOCKED`); the others need just
the claim, so a page reopened during a run can finish or stop it. The result
arrives as `lastCommand`, where an action the current state refuses ends
`FAILED`; with no run active, `rinse` is refused unless `cleaning.rinseNeeded`
is true. It is not a public integration route
and is unaffected by remote machine control: the barista's paddle or press
still starts all water.

Every build streams the news of [online updates](ARCHITECTURE.md#online-updates):
`update.version` (the version on offer, or the one being installed, else empty),
`update.beta` and `update.running`. `imageConfirmed` is false while a new firmware is
still on trial. The rest is in `GET /api/v1/updates`, which only the Web UI uses.

Every build streams `companion.requestName` and `companion.requestAddress`
while a companion asks to pair (empty strings otherwise), and
`companion.archive` while a paired companion keeps the
[shot archive](COMPANION_LINK.md#archive-sync). When the Web UI runs
through [Open Brew by Weight Companion](features/companion.md), the companion
holds a claim and ui-stream session of its own for all its screens through the
signed [relay](COMPANION_LINK.md#relay): a companion screen's claim attaches to
that claim. A browser at the controller's own address has the other claim and
session, and neither displaces the other. Admin unlock and the unsafe override
belong to the screen that opened them. Only that relayed stream carries
`relay.adminScreen` and `relay.overrideScreen`, each the holding screen's
`X-WebUI-Client` as 8 hex digits of FNV-1a or `""`; a screen is unlocked when
`adminUnlocked` is true or `relay.adminScreen` names its own id, and the same
applies to the override banner with `webUiOverrideActive`. A direct page never
receives these fields.

Reconnect and `{"op":"resync"}` request fresh snapshots; the resync op also
forces a fresh History snapshot for subscribed sessions. The browser sends a
resync only after rejecting a frame. Returning to a page that stayed open
needs none: the socket delivered every frame in order, so the browser only
sends its liveness `activity` message. A page hidden for 5 minutes or longer
(screen locked, another app or tab) closes its stream and reconnects with
fresh snapshots when it becomes visible again, except while a shot is live.
The firmware also closes a bound session that has sent nothing for 5.5
minutes outside a live cycle (a phone that froze the page) with WebSocket
close code 4002 and notes it in the Web UI log; the page reconnects quietly
once visible, without the out-of-reach notice. Neither close affects the
15-minute inactivity deactivation, and a setup session never closes on hide. A takeover on the same channel
closes the previous socket with code 4001. An op from the owning page that
fails validation closes the stream with code 4003 and a Web UI log warning; the
page clears its list filters and Stats window before it reconnects, so the
rejected subscription is not repeated. A `records` op, with which earlier pages
asked for a record index, is ignored without an answer or a close. The browser's bounded
`{"op":"activity","seconds":0-30,"hidden":bool}` message, answered with
`{"type":"alive"}`, only fills gaps in the traffic the page already has: every
received frame proves the socket and clears the liveness deadline, and every
op or claimed API request proves the page (an accepted API request also renews
the silence timer of that client's stream). The page sends `activity` every
20 seconds while the user is active outside a live shot (`seconds` keeps the
existing power activity window), during a live shot only after 20 seconds
without frames, and otherwise at least every 2 minutes. These messages do not
request or repeat Home data. A hidden page sends `activity` with
`hidden: true` at once; the firmware then holds that session's frames outside a
live shot (an owed snapshot still goes out), gathers nothing for it and keeps
its fingerprints, so the visible `activity` (`hidden: false`) is followed by
one catch-up delta instead of every intermediate change. Clock synchronization
supplies a new time anchor; the browser advances relative time locally.
Home also carries `scaleRecording` for the Home recording card:
`"recording"` while a capture runs, `"held"` for a stopped or saved capture
that can be deleted, `"busy"` while a save or download keeps it from being
deleted, and `""` otherwise; `scaleRecordingId` is that capture's session id
(0 without one), which the browser uses to hide a handled card until the next
capture. Both change only on those transitions. `GET /api/v1/status/home` no longer exists: navigation visibility
(`diagnosticPageVisible`, `compatibilityMode`) is carried by the Home stream
itself and applied on every view, and the browser no longer probes a status
route when entering Stats, History, or Diagnostic. Settings and Diagnostic are
WebSocket-only as well and are described next; only the Admin page (and the
setup portal) still reads `GET /api/v1/status/admin`. These Web UI routes and
streams belong to the embedded page alone: Home Assistant and other
integrations use the public `/api/v1/integration` routes and webhooks.

### Settings live updates

The Settings page subscribes on the same owned socket with
`{"op":"settings","on":true}` once per connection, in the background after the
first view has loaded, and stays subscribed for the rest of the session, so
opening Settings paints at once from the model it already holds, without
another message or request. Compatibility mode, which has no Settings page,
never subscribes. The op accepts only `op`, `on` (which must be `true`) and an
optional `tag`; anything else closes the stream with code 4003 and a Web UI log
warning, like the other ops. Settings has no REST status route.

A settings snapshot has `v: 1`, `type: "settings"`, `boot`, `snapshot: true`,
`changes` and `tag`; later frames carry `type`, `changes` and `tag`, with only
the paths whose values changed. The frame carries only paths the Home frame
does not: Home owns `config.revision`, the shared `config.*` keys it already
streams, `presets` (including the active preset's dose and grind-hint switch),
`lastCommand`, `quickRevert.after`, `quickRevert.overrides`,
`quickRevert.remainingS` (rounded up to whole minutes, the resolution the
header panel shows), `connections`, `scale.preferred*` and its
`laMarzocco.*` keys, and the page reads them from the Home model, so a change
to one of those settings reaches the browser on the Home frame alone. Home's
`config.*` values are the effective ones, Quick Settings overrides included.
The settings frame adds `quickRevert.saved`, an object with the saved value of
each overridden field (empty when none is active, sent whole when it changes),
which the form shows in place of the effective value so **Use saved setting**
sends it and drops exactly that override. It also adds the remaining
`config.*` keys the form shows, the drip
chart and quick start as one `config.bbwDrip` object (sent whole when any part
changes), `config.bbwPresetId`, `config.bbwEwmaOffsetG` and `config.bbwAlpha`,
`scale.history`, `scaleLoss.projectedS` and `scaleLoss.source`,
`buzzerSupported`, and in Micra firmware the Settings part of `laMarzocco`
described under [Linea Micra Web API](#la-marzocco-web-api). The cup-minimum
hint follows Home's `scale.observedWeightG`, so this frame carries no live
measurement.

A dispatch writes its Home, shot-card and settings frames together, so a
save's new `config.revision` and its settings changes arrive in one write and
in order. The firmware evaluates the projection only when one of its sources
changed (saved settings and their revision, the saved values behind Quick
Settings overrides, the bullseye tune, scale history,
drip and learning readback, the scale-loss projection, Micra account state),
so an idle controller sends no settings frames; each dispatch only compares a
checksum of those sources, without formatting the projection. In
compatibility mode the controller accepts the subscribe but sends no
settings frames.
`tag` names the exact model a frame leaves the page with. The page keeps that
model when the socket drops and replays the subscribe with
`"tag":<last tag>`; when the controller's model still matches, that connection
sends no settings snapshot and only later changes follow. `{"op":"resync"}`
and a controller restart always send one. Saves stay REST commands and still
wait for `lastCommand` and `config.revision` on the Home frame; the form then
follows the streamed values field by field and keeps any field with a pending
local edit.

### Diagnostic live updates

The Diagnostic page subscribes on the same owned socket with
`{"op":"diagnostic","on":true}` when the view appears and unsubscribes on
every navigation. The first frame after subscribing is a snapshot; later
frames are `changes` deltas merged in order, exactly like Home. The
`{"op":"resync"}` message re-arms a fresh snapshot, and `GET /api/v1/log`
and `/api/v1/status/diagnostic` no longer exist.

Diagnostic frames follow the same shape: the snapshot names `v: 1`,
`type: "diagnostic"`, `boot` and `snapshot: true`; later frames carry only
`type` and `changes`. They carry only paths no other frame owns: the page
reads the machine and cup state, safety state, scale weight, timer and stream
state, guard switches (the `config.*` and `noScaleShotGuard.*` paths),
firmware identity, unlock state, last command, timezone and the Micra summary
from the Home frame, which every dispatch sends first, and the Micra account,
selection and request phase from the Settings frame. In compatibility mode,
which has no Settings subscription, Diagnostic sends those four Micra paths
itself. The extraction guards share one `guards.activeStopWeightG` and one
`guards.targetReachedEarly`. A field is sent only when its value changed since it was last
sent. An unchanged projection emits no frame; displayed ages, uptime,
traffic and other live measurements can still change on an otherwise idle device.
Event-driven state (control, safety, guards, maintenance, crash count, NTP
and Wi-Fi link state, machine integration) is evaluated on every dispatch
tick and lands within one tick (about 200 ms with a 10 Hz scale, at most
300 ms). Countdowns are quantized to whole seconds (the no-scale
cooldown to whole minutes) so a ticking value costs at most one small frame
per second. Sampled telemetry (heap and CPU health, hardware monitor, NVS
statistics, steady-state Wi-Fi RSSI and signal quality, task profiler, scale
profiler, machine-integration traffic counters) shares a four-second
evaluation gate, so its producers cost no more than the retired status poll.
Ages ride that gate too, in whole seconds: the companion's link, log, archive
and notification ages, the machine and boiler sample ages, and the last scale
disconnect's summary, so an idle Diagnostic page receives about one frame every
four seconds. Ages sent together belong to the frame whose `health.uptimeMs`
moved: a page that counts them between frames starts from that one, since an
age that reads the same is not repeated.
NTP synchronization age/retry countdowns and raw Micra subscription/reconnect
counters are not sent to this view. The task-profiler projection includes
the displayed CPU, stack and loop-gap measurements; the full debug export
retains additional capture and execution statistics. Scale-profile action
availability and errors remain in the live projection, while internal
session and storage metadata remain owned by the profiler.
A snapshot arrives in stages: the core frame carries the live projection and
the following frames deliver the heavier sections; the page renders each
section as it lands. The wall clock is not streamed: the page renders UTC and
local time from the Home stream's time anchor and ticks locally.

The serial log subscribes on the same socket with
`{"op":"log","on":true,"after":<last rendered sequence>}` while the page is
shown and unsubscribes on navigation. Log frames have `v: 1`, `type: "log"`,
the display payload (`bootId`, `historyOverwritten`,
`missedEvents`, `serialDropped`, `hasMore`,
`cursorInvalid`, `events`), and are pushed when the log ring advances; a
backlog pages across dispatches with `hasMore`, and an invalidated cursor
refills the view from the oldest retained event without a client round trip.
Each event carries `sequence`, `atMs`, `wallSec`, `localSec`, `level`,
`category` and the formatted `message`; internal event codes and arguments
are retained in the firmware rather than repeated on the wire.

Commands from the Diagnostic page (log levels, profiler start and stop, loop
and scale-gap resets, reset-history clearing, machine-integration refresh)
keep their HTTP endpoints; their results reach the page through the stream's
`lastCommand` and configuration revision fields, so no status polling backs
them. The diagnostic actions under `/api/v1/diagnostic/` (verbose audit,
task profiler, scale profile start/stop/delete/auto, heap map, loop and scale-gap
resets, scale actions, reset-history clearing) additionally need **Show diagnostic
page** on or the Admin unlock; otherwise they answer `401 ADMIN_LOCKED`.

The former `/api/v1/shots` route family was renamed to `/api/v1/stats` and its
GET read has since moved to the owned WebSocket: external Web UI API callers
must use the stream described below for reads and keep the POST URLs
`/api/v1/stats/clear`, `/api/v1/stats/delete`, and `/api/v1/stats/rate`
(request bodies and mutation safety checks are unchanged; clear and delete
now also need the Admin unlock).
The public `/api/v1/integration` endpoints are unchanged.

Stats shot records and Home's WebSocket `curve` carry the observations as
`wD`, the firmware's delta stream in base64: recorded centigram weights with
their elapsed reception times in integer milliseconds, up to 1201
observations. Each point is one time byte (0–254 ms after the previous point)
and one signed weight byte (−127…127 cg); a larger step stores the marker
`0xFF` (time) or `0x80` (weight) followed by the little-endian absolute value.
A whole curve starts from 0 ms / 0 cg; a Home fragment that continues earlier
points names the last one it follows as `wRef: [atMs, cg]`, which must match
the point the client already holds. The browser decodes the stream into the
`wCg`/`wAtMs` arrays its charts and CSV use. `wBreakBefore` lists zero-based indices that
start new continuous segments. `wHeld` lists the indices of readings the
accidental-touch guard held (a hand on the cup or scale): they are what the
scale showed, not coffee weight, and belong to no segment. Curves recorded
before this field existed report it empty. `wTruncated` identifies an
incomplete capture.
Curve event fields such as `dropS` and `endS` remain seconds and retain three
decimal places. Events are annotations, not extra received observations.
The [shot-history export contract](features/shot-history.md#read-a-result)
describes the corresponding ordinal CSV sample groups.

### History live updates

The History page rides the same owned WebSocket as Home. Entering the view
subscribes with the page window:

```json
{ "op": "history", "on": true, "offset": 0, "limit": 20, "dir": "desc", "types": ["shot", "rinse"] }
```

`types` (optional) lists the activation types to show — `shot`, `rinse`,
`backflush`, `cleaning`, `power_on`, `other`, `no_scale_guard_aborted` — and a subscribe
without it shows every type. The session keeps this standing window and
filter. Scrolling to the page sentinel sends a one-shot append fetch for the
next window without disturbing the subscription; a fetch without `types`
keeps the standing filter, and the CSV export sends `"types":[]` to read
every record. A fetch may also name its own `limit` and `dir` (the standing
ones apply when omitted), which lets one session serve pages of another
window, as the companion does for its screens:

```json
{ "op": "history", "on": true, "fetch": true, "offset": 20 }
```

History subscribes on the first visit to the view, and leaving the view does
not unsubscribe it: the browser keeps the History window standing for the
rest of the UI session, so arriving records update the page even while
another view is open. Opening History again with that live data paints
straight from the cached page. After a reconnect the browser
replays the subscription, so the first open still starts from a snapshot;
returning to a page whose socket stayed open needs no resync. Every accepted
subscribe forces the next frame to be a snapshot of the requested window.

Every History frame carries `tag`, which names the standing page it leaves
the browser with. A subscribe may add `"tag":<last tag>` for the page the
browser still holds (also after a reconnect); when the controller's page
still matches, that snapshot sends every record as its bare `id`, so an
unchanged page costs a few bytes. `{"op":"resync"}` always sends whole
records.

History frames have `v: 1`, `type: "history"`, `boot`, `snapshot`, `epoch`,
`request`, `tag`, `total`, `offset`, `limit`, `hasMore`,
and `records`. Each record carries `id`, `type`, `durationS`, `hasWallTime`,
`endedAtUnixSec`, and `endedAtLocalSec`. A store epoch and a fingerprint over the finished frame
suppress sends while the page is unchanged, the same no-change contract as the
Home delta: an untouched activation log produces no frames. Appends, single
deletes, and clears move the epoch, so the standing subscription pushes the
updated page without any browser request; clearing and deleting remain the
confirmed REST commands above. In such a standing refresh (`snapshot: false`)
a record the browser already holds unchanged from the previous standing page
is sent as its bare `id` number, so a new activation costs one record; a
snapshot carries whole records unless its subscribe named the unchanged page
by `tag`, append fetches always carry whole records, and an id the browser
cannot resolve requests a resync.

### Stats live updates

The Stats page uses the same owned WebSocket. Entering the view subscribes
with the page window:

```json
{
  "op": "stats",
  "on": true,
  "offset": 0,
  "limit": 10,
  "sort": "date",
  "dir": "desc",
  "window": 50,
  "filter": { "result": ["fast", "slow"], "preset": [3], "scale": [2884452355] }
}
```

`filter` (optional) narrows the shot list: `result` takes `fast`, `slow`, and
`on_recipe` (only timed by-weight shots have one), `preset` takes preset ids,
and `scale` takes the scale keys listed in the header's `facets`. Each list
holds at most eight values; an empty or missing list does not restrict, lists
combine with AND and the values of a list with OR. Every page and fetch holds
good shots only (longer than 12 s with a settled yield over 2 g); `"bad":true`
also lists the bad shots, combined with the other lists as usual, and each row
names why it is bad in `badReason` (`short`, `no_yield`, `low_yield`, or
`null` for a good shot). `window` (`10`, `25`, `50`, or `100`, default `10`)
picks how many of the newest good shots the `stats` header covers; a page
opened through the companion with its archive may show 500 or 1,000, still
subscribes with `100` and draws the header the companion builds over the whole
history (the controller's when the companion cannot answer). `days`
(`[since, until]`, instead of `window`) makes the header cover a range of days
instead: local days since 1970-01-01 in the controller's zone (a shot's
`endedAtLocalSec` divided by 86,400), both included, `1`–`65535` with `since`
at most `until`. It covers the range's newest 100 good shots with a wall time
(the companion's whole-history header, asked with `days=since,until`, its
newest 1,000); the facets still cover the whole log. Its `shotsPerDay`
divides by the range's days, `until − since + 1`, or, when the range holds
more shots than the header covers, by the days from the oldest covered shot
to `until`. Each of `window` and
`days` replaces the other. `preset` (`0`–`255`) picks the preset the header's
preset chart and cut series follow, `0` for All; without it they follow the
active preset. A subscribe carrying only `window` or `days`, `preset`, or both
(no `request`) changes the header alone: the firmware sends a standing refresh
with the new header and the rows it already holds as bare ids. A fetch may
name its own `preset` as it names its `window` or `days`: its header follows
it without changing the subscription.

Scrolling to the page sentinel sends a one-shot fetch for the next window,
and the CSV and JSON exports ask for their own export window — up to 1,000
rows, newest-first by date, good shots only (the diagnostics export adds
`"bad":true`), regardless of the on-screen sort. A fetch without `filter`
keeps the standing filter, and one without `window` heads its first frame
with the standing window's `stats`; a fetch with `window` heads it with that
window's instead, without changing the subscription. Nothing is exported during a shot, drip delay
included: while the shot's trace capture is open (Home's `cycle.capturing`)
the firmware sends no frame of a fetch, an export window or a scroll page,
and resumes it when the capture closes. The Web UI starts no export then and
cancels a running one when a shot starts, by subscribing again, which drops
the pending fetch:

```json
{"op":"stats","on":true,"fetch":true,"offset":20}
{"op":"stats","on":true,"fetch":true,"offset":0,"limit":1000,"sort":"date","dir":"desc","filter":{}}
```

Stats likewise subscribes on the first visit, and leaving the view does not
unsubscribe it: the window stays standing for the rest of the UI session,
refreshes in the background while any view is open, and re-opens paint
straight from the cached rows. After a reconnect the browser replays the
subscription, and every accepted op except a
window-only change forces the next page to start from a snapshot. As in
History, a subscribe may name the standing page the browser still holds with
`"tag":<last tag>`; a page that still matches comes back as a snapshot whose
rows are bare ids (the header is sent again).

Stats frames have `v: 1`, `type: "stats"`, `boot`, `snapshot`, `epoch`,
`seq`, `request`, the `stats` aggregate, `cols`, the page's `tag` and `good`
(first frame of a page only), `total`, `offset`, `limit`, `hasMore`, `rows`,
`rowBase`, and `more`. `good` counts the good shots among the filter's
matches (`total` also counts bad ones when the filter lists them); the Web UI
offers each window smaller than `good` plus the smallest one covering it, and
no choice at all up to ten shots.
In this stream the aggregate covers the subscribed `window` (and leaves out
`durationsS`), and it also carries what the Stats charts draw, so they match
the averages whatever the sort, filter, or scroll:

- `dens`: the arrival-time density charts for all presets and for the chosen
  preset. Each is `{lo, hi, a, b, shared, n, h}`: the time axis from `lo` to
  `hi` seconds, the on-recipe zone from `a` to `b` (window seconds when
  `shared`, else offsets from a common window), the `[fast, on_recipe, slow]`
  shot counts, and `h`, 121 heights from 0 to 100 sampled evenly from `lo` to
  `hi`, scaled to the curve's own peak. The chosen-preset entry is `null`
  without timed shots of that preset (and always with All) and `true` when it
  equals the first.
- `cons`: the window's timed shots oldest first, for the consistency and
  recipe timing charts: `t`, times to target in tenths of a second, `p`, their
  preset ids (one number when they share one), `g`, present only when a guard
  decided any of their stops: per shot `1` when the fast-shot guard extended
  it, `2` when the slow-shot guard shortened it, `0` otherwise; `f` and `s`,
  each shot's own recipe window, fast before and slow after, in tenths of a
  second (each one number when the shots share it, absent without timed
  shots); and `v`, present only when any shot is not on recipe: per shot its
  timing verdict, `0` on recipe, `1` fast, `2` slow. Clients ignore members
  they do not know, so a header without `f`, `s` and `v` (an older
  controller or companion) still draws every other chart.
- `facets`: the presets (`[id, name]`) and scales (`[key, name]`) the good
  shots of the whole log hold, newest first, up to eight of each, for the
  list filter.
- `preset`: the preset the chosen-preset chart and `cut` follow (`0` All), so
  the page can tell a header built for an earlier choice.
- `cut`: for the cut accuracy chart, absent when the chosen preset (with All,
  any preset) has none: the newest `window` good shots of that preset, or of
  every preset with All, stopped by weight (target, fast-guard or slow-guard
  cut), within `days` when asked, with a settled yield, oldest first, as `t`,
  each shot's own target in tenths of a gram (one number when they share one),
  `p`, their preset ids (one number when they share one), `e`, the settled
  yield minus that shot's target in hundredths of a gram, and `g` as in
  `cons`.

The integration API's stats object stays at ten shots.
Each row retains its own `bootId` and curve arrays; row errors are calculated
from the displayed yield by the browser. Because full curves can exceed one
frame, a page is emitted under an 8 KiB frame budget (a single larger row goes
alone): the first frame ends with `more: true` and a
continuation frame resumes at its `rowBase`; the browser buffers partial
pages and applies them whole when a frame ends with `more: false`. A store
epoch and a fingerprint (window, aggregate, and per-row id, rating, and
curve hashes) suppress pages while nothing changed — rating a shot, saving,
deleting, or clearing moves the epoch, so the standing subscription pushes
the updated page without any browser request. As in History, a standing
refresh sends each row the browser already holds with the same rating and
curve as its bare `id` number, so a new shot sends only its own row and curve
plus the page header; scroll fetches, the export, and snapshots not named by
`tag` always carry whole rows. The export window streams the
requested rows once without touching the subscribed view state. The newest
500 curves are in memory; an older row's curve is read from flash, which is
never done while a shot runs: such a page pauses at that row, sending
nothing, and continues once the shot (and its drip delay) is over. A curve
that storage recycled comes as an empty curve. The server
refreshes its cached records only when the store epoch moves; sort, filter,
and window changes reuse that snapshot, and the header is rebuilt when the
store, the window, or the active preset changes. This preserves chronological
CSV order after browsing by rating without repeated store captures per frame.

## La Marzocco Web API

Micra-compiled firmware exposes `POST /api/v1/machine/la-marzocco` to the
claimed Web UI. It accepts one strict `action`: `connect`, `select`, `save`,
`refresh`, `relist`, `acceptPolicy`, `releaseBluetooth`, `disconnect`, or `power`. `connect` requires only `username` and `password`
and is rejected unless STA is connected and the setup AP is closed. It queues
cloud authentication and account-machine discovery but does not persist or
enable an account. `select` requires a `serial` from the latest discovery plus
the independent `applyTemperature`, `observeState`, and
`recognizeWakeGesture` booleans; it persists the
account credentials, installation key, and chosen machine through the normal
single-writer command path. `select` and `save` also carry the `powerOnWithScale`
and `shutdownWithScale` machine-link booleans with `shutdownGraceSeconds`,
the `scaleOffWithMachine` scale-link boolean, and the standby rules:
`standbyAfterShot` with `standbyAfterShotMinutes` (5, 10, 15, 20 or 30;
default 15) and `standbyWhenIdle` with `standbyIdleMinutes` (30, 45, 60, 90,
120, 180 or 240; default 60). Both rules default to off, each field is
optional, and an omitted one keeps its saved value; any other minute value is
rejected. They accept `bluetoothFallback` too (**Use Bluetooth when the cloud is
down**, default true), stored apart from the other options: it answers `503
LA_MARZOCCO_BUSY` in the first moments after a start, before that record is read. The rules send only standby, are authorized by their own switch
alone, and their commands log as `auto_shot` and `auto_idle`. The paddle's double flick has its own option, the boolean `rinseDoubleFlickStandby` of `POST /api/v1/config` (default false, published as `config.rinseDoubleFlickStandby` on the Settings stream of La Marzocco builds). It sends only standby, needs `rinseEnabled` but not `machinePowerControlEnabled`, and logs as `double_flick`. On a machine with a rinse of its own (Linea Mini R), the boolean `rinseByMachine` of `POST /api/v1/config` leaves a flick's rinse to the machine (default true). Only those builds publish `config.rinseByMachine` and `laMarzocco.machineRinse` on the Settings stream: `state` is `on`, `off`, `unknown` or `checking`, and `durationS` is the rinse time in seconds, 0 unless it is on. Other builds accept the field and ignore it. `select` and `save` optionally accept `connectionType` as exactly `websocket`
or `api`; missing retains the saved preference. Null, wrong types, unknown
values and use with any other action are rejected. WebSocket is the default.
`save` is a patch for an already selected machine: it needs at least one option or `connectionType`, and every option it omits keeps its saved value. `refresh`, `relist`, `acceptPolicy`, `releaseBluetooth`, and `disconnect` accept no additional fields;
`releaseBluetooth` closes the Bluetooth connection to the machine and leaves it
free for 5 minutes;
`relist` requires a selected machine, STA, and a closed setup AP, and lists the
saved account's machines again over the existing session and installation key
without changing the active machine, the published request phase/error, or
persisted settings, so a following `select` can switch machines;
disconnect erases durable credentials/selection and the RAM session. Unknown,
duplicate, or action-inappropriate fields are rejected. Accepted commands
return `202`.

`power` turns the selected machine on (`{"action":"power","on":true}`, the
app's BrewingMode) or into standby (`"on":false`), through the cloud or, while it
is down, over Bluetooth. It takes
exactly `action` and the boolean `on` (`422 LA_MARZOCCO_POWER_FIELDS_REQUIRED`
otherwise, and `on` is refused with any other action). It needs no Admin
unlock: the switch is the owner's consent. It is checked in this order:
**Admin → Machine control** (`403 MACHINE_POWER_DISABLED` while
`machinePowerControlEnabled` is off, the default), a selected machine (`409 LA_MARZOCCO_NOT_READY`), and an
idle controller (`409 MACHINE_POWER_REQUIRES_READY` during a shot, rinse,
backflush or any other active cycle, whatever the unsafe Web UI override
says), and a station connection with the setup AP closed (`409
LA_MARZOCCO_STA_REQUIRED`, so a command never waits offline to run later).
The cloud worker then accepts the command unless a scale automation's power
command is still pending, the cloud already accepted an earlier manual one that
the machine has not confirmed yet, or a shot started meanwhile (`503
LA_MARZOCCO_BUSY`). Otherwise the latest manual command replaces an earlier
manual one, a standby rule's or a double flick's, canceling it if it is being sent.
`202` means queued, not done, and the Home stream's optimistic overlay and
power state report the outcome. A manual command the cloud has not accepted
within 2 minutes is dropped: the power state stays as it was and the Web UI log
records `reason=expired`. The worker checks the same switch on its own,
so a manual command never runs while it is off, and switching it off drops a
manual command still pending. The worker's only Web API entry marks every
request it queues as manual, so no network request can borrow the scale
options. The scale automations (`powerOnWithScale`,
`shutdownWithScale`) are separate: they keep their own options and never
depend on this switch. Every accepted request, and refusals at most once per
10 seconds with their count, leave a line in the Web UI log.
`POST /api/v1/machine/la-marzocco/ble-test` runs one Bluetooth test, like the
**Tests** buttons of **Diagnostic → La Marzocco Bluetooth**. The body is `{"action":"<name>"}` with
one of `connect`, `disconnect`, `on`, `off`, `read` or `setup`; it needs Admin or
the public Diagnostic page. It never uses the cloud and is never retried. An
unknown action answers `422 INVALID_LA_MARZOCCO_CONFIG`; a request during a shot
or another cycle, `409 MACHINE_POWER_REQUIRES_READY`; `on` and `off` with
**Admin → Machine control** off, `403 MACHINE_POWER_DISABLED`; a machine not
yet set up for Bluetooth, `409 LA_MARZOCCO_NOT_READY`; and a test or command
still running, `503 LA_MARZOCCO_BUSY`. `202` means started: `laMarzocco.bleTest`
in the Diagnostic stream reports `action`, `running`, `result` (such as
`not_connected` without an open connection), `durationMs` and the last `power`.
`machinePowerControlEnabled` is an Admin setting of `POST /api/v1/config`:
changing it needs the Admin unlock like the other Admin-only fields, and
`GET /api/v1/status/admin` returns it under `config` once unlocked.

The Web UI streams carry a `laMarzocco` subtree only in Micra firmware. The
Home frame reports whether an account is configured, `observeState`,
`connectionType`, the ON/OFF/UNKNOWN power state, evidence quality,
optimistic-ON and optimistic-OFF provenance, `readiness` (`off`, `warming_up`,
`waiting_for_steam`, `ready`, `needs_water` or `unknown`) and the boiler states,
estimates and brew target (`laMarzocco.boiler.coffee.targetDeciC`, 0 when the
machine reported none), with the range the machine accepts for it
(`targetMinDeciC` and `targetMaxDeciC`, both 0 until a cloud session has read
the machine). The Settings frame adds the saved account `email`, the
selected name and serial, the option flags with `shutdownGraceSeconds`, the
four standby-rule fields above, the
request `phase` and `error`, `machineOffline` (true when the cloud reports that
the machine itself is disconnected), the STA/AP/shot gates (`staConnected`,
`apActive`, `shotPaused`), and the bounded machine list returned while
connecting or after `relist`: `machines`, `machineListing` (true while a
`relist` is queued or running) and `machineListError` (its outcome, with the
same error names). The saved account email is visible in Settings and
Diagnostics; password, installation private key, access token and refresh
token are never returned. `refresh` is read-only and requires a selected
machine; none of these fields authorizes machine actuation.

`laMarzocco.route`, in the Home frame, says where the machine's state comes from:
`cloud`, `waiting` (the cloud was just lost), `bluetooth`, `none` or `released`
(Bluetooth left free for 5 minutes). The Settings frame carries
`laMarzocco.bluetoothFallback`.

While the La Marzocco account has a pending policy, the cloud answers machine
requests with HTTP 403 and code `USER_MUST_ACCEPT_POLICY`. The firmware reports
it as error `policy_required`, keeps the session token, does not retry the
request, and keeps checking at the failure cadence. The Home frame carries
`laMarzocco.accountProblem`: `policy` for `policy_required`, `auth` for
`invalid_auth` (a 401 that a fresh sign-in in the same cycle did not clear),
`access` for a 403 without that code, and an empty string otherwise.
`laMarzocco.standbyUndelivered` is true while a standby rule could not put the
machine in standby. On a Linea Mini R, `laMarzocco.rinseProblem` is `off` or
`unknown` while the machine does the rinse and it is off in the La Marzocco app or
its time can't be read. It is `none` once the cloud says the rinse is on, and an empty
string while the check runs or nothing reads it.
`acceptPolicy` requires a selected machine with `observeState` and sends `PUT /users/policy` with `profilePolicy` and `commercialPolicy` both
`false`, so only the mandatory policy is accepted; on success it reads the
machine state, which clears the error. It never sends a machine command.

The Diagnostic stream adds the raw observed mode, power source, sample age and
freshness, and temperature state. Beyond the cleaning fields Home shows, only
it includes the `laMarzocco.websocket` detail: socket lifecycle/reason/epoch,
subscription and machine connectivity, genuine evidence timestamps, payload
byte counters, fixed 1s/60s rates, retry/stop/publication latency and memory
metrics. It also carries a whole-second `laMarzocco.boiler.sampleAgeMs`, and
`laMarzocco.bluetooth`: the connection's `state`, the last `error` with the
host's `code`, `readAtUtcSec` and `rssi` of the last reading, `token` and
`address` as booleans that say whether each is known, the last `command` with
`commandResult` and `commandAtUtcSec`, and the counters since the start `links`,
`failures`, `cloudUpAttempts` (attempts while the cloud delivered) and
`scaleWaits` (times the scale found the radio taken). The token itself is never
returned.
`cloudCall` remains the last HTTP call. Cleaning never changes control state.
Payload byte totals use 64-bit counters and include positive partial sends.
Rate windows use the 64-bit monotonic clock, independently of millisecond
timestamp rollover; these counters exclude TCP/TLS framing and radio traffic.
Connect/stop free/largest deltas refer to internal heap; retained workspace bytes
refer to PSRAM. Cleaning age/source hints are hidden when observation is disabled
or API is selected.
Generic diagnostic `outboundPause` exposes acquisition generation/reason,
concurrent `scaleSetup`, `bleQuiet`, `shot` and `maintenance` gates, and per-client
applicability and owner completion/latency. `requested` and `completed` refer to
the acquisition generation; completion excludes residual DNS work.
Webhook status distinguishes `lastDispatched` and `lastDeliveryUnknown`.
`lastDispatched` becomes true only once the request headers reached the socket,
so DNS and connection failures report "not sent" rather than an unknown result.
`dropped` counts only subscribed events that could not be queued or delivered;
events the receiver did not select are not counted.

## Webhook version 1

All messages are POSTed as bounded JSON. Common fields are `schemaVersion: 1`,
`event`, `deviceId`, `bootId`, `cycleId`, `uptimeMs`, `timestamp`, and
`sentAtUptimeMs`. `brew_state`, `first_drop`, and `end` contain both `presetId`
and the name captured at cycle start in `presetName`.

`presets_changed` is emitted only after confirmed persistent preset mutation
and contains `activeId`, monotonic `revision`, and the same bounded `items`
array as the presets route. It is disabled for migrated webhook configurations
and enabled explicitly by the native integration.

`quick_settings_changed` is emitted as soon as a session override is live, and
after persistence when a saved change (a Settings save or a preset change)
alters the effective values. Its complete Quick Settings snapshot is flat in
the event envelope:

```json
{
  "schemaVersion": 1,
  "event": "quick_settings_changed",
  "deviceId": "AA:BB:CC:DD:EE:FF",
  "bootId": 123,
  "cycleId": 0,
  "uptimeMs": 930100,
  "timestamp": 1767225619,
  "sentAtUptimeMs": 930110,
  "revision": 20,
  "activePresetId": 2,
  "brewByWeight": true,
  "noScaleBbwMode": "warn_once",
  "autoToManualGuardEnabled": true,
  "slowExtractionGuardEnabled": true,
  "fastExtractionGuardEnabled": false,
  "avoidAccidentalTouchEnabled": true,
  "cupProtectionEnabled": true
}
```

`controller_started` is one best-effort boot hint containing controller identity,
`bootId`, and the current revision; receivers use it to perform one full REST
reconciliation. The existing
`presetChanges` subscription bit gates all integration-state events:
`presets_changed`, `quick_settings_changed`, `controller_started`, and
`integration_history_end`.

`integration_history_end` mirrors the newest activation-history record
(shot, rinse, other, backflush, Full clean, power on, or a no-scale guard
abort) and carries `id`,
`type`, `durationS`, `hasWallTime`, `endedAtUnixSec`, and `endedAtLocalSec` —
the same shape as the snapshot's `lastActivation`. It is emitted only after
the activation record is confirmed in history, including after controller
restart when the persisted `presetChanges` subscription remains enabled. A
receiver that misses it can
recover the value at the next reconciliation.

Receivers deduplicate by `(deviceId, bootId, cycleId, event, uptimeMs)`, reject
older events for the same boot, and refresh the REST snapshot when configuration
or preset revisions skip. Numeric shot fields must be finite and non-negative;
`targetWeightG` is the recipe target in grams quantized to tenths (`36.5`). Supported
shot types are `auto`, `timer_only`, and `manual`; supported stop details are
`normal_target`, `extended_max_weight`, `extended_min_time`, `auto_to_manual`,
`slow_max_time`, `slow_min_weight`, `cup_removed`, `activator`, `web_stop`,
`web_heartbeat`, `physical_override`, `hard_limit`, `wall_limit`,
`relay_safety`, `weight_anomaly`, `touch_weight_fallback`, and `other`. The retired
`prediction` is never sent; receivers treat it as `other`. These stop details, the Quick Settings names, the end
event keys, and the Stats CSV columns are frozen by
`src/tests/fixtures/wire_contracts_v1.json`; a change to any of them updates
that fixture, this reference, and the Home Assistant integration together.
`touch_weight_fallback` identifies a stop after sustained above-threshold
readings while accidental-touch protection blocks the normal cut. REST `lastShot`,
end webhooks and local history preserve this same value. Update strict receivers,
including the Home Assistant integration, before installing firmware that emits
it; older integration versions reject unknown stop details.

The webhook ID protects only the Home Assistant receiving endpoint; it does not
authenticate controller API calls. Do not log or include it in diagnostics.
Removing a Home Assistant entry conditionally clears only a callback whose
exact URL still belongs to that entry.
