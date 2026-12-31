# OTA image identity contract

The firmware, browser, and developer scripts use this contract to decide
whether an ESP32-S3 application image belongs to Open Brew by Weight and targets the
same architecture, assembled hardware, and coffee machine as the running
controller.

For update steps, use [OTA](ota.md). This page is for firmware/browser/CLI
implementers; these checks do not replace the controller's verification.

## Container checks

- ESP image magic: `0xE9` at byte 0.
- ESP chip ID: `0x0009` (ESP32-S3), little-endian, at bytes 12–13.
- `esp_app_desc_t` magic: `0xABCD5432`, little-endian, at byte 32.
- Project name at byte 80, capacity 32 bytes: `openbrewbyweight`.
- `hash_appended` at byte 23 must be 1. The last 32 bytes are the SHA-256 of
  every preceding byte in the application image.

## Open Brew by Weight tag

The image contains one generated ASCII tag:

```text
OPENBREWBYWEIGHT_FW_TAG_V2|arch=<arch>|hw=<hardware>|machine=<machine>|ver=<version>|packed=<uint32>|END
```

- The tag may occur at any byte offset. Its position is linker-dependent and
  is never a compatibility condition.
- `arch` contains 1–15 lowercase ASCII letters or digits and cannot be
  `unknown`.
- `hw` and `machine` are `<id>-r<compatibility_revision>`, for example
  `la-marzocco-linea-mini-r-r1`: the machine `la-marzocco-linea-mini-r`, revision
  1. Each value contains 1–63 lowercase ASCII letters, digits, or hyphens.
- The firmware composes both from the resolved build profile
  (`OpenBrewByWeightBuildProfile.h`). `gen_version.sh` takes no names, and a build
  whose names disagree with its profile doesn't compile.
- `ver` contains 1–47 ASCII letters, digits, `.`, `+`, `-`, or `_`.
- `packed` is an unsigned decimal 32-bit integer with at most 10 digits.
- The parser body, including `|END`, is limited to 256 bytes.
- Unknown fields are ignored. A malformed candidate does not hide a later
  valid candidate.
- Parsers must handle the prefix, fields, and terminator across arbitrary
  stream boundaries using bounded memory.

## Session identity

The immutable image identity is:

```text
size + SHA-256(entire OTA .bin) + arch + hardware + machine + version
```

`transferId` identifies an upload session. A client reconnecting with the same
image adopts the server's existing `transferId` and continues from the
validated `nextOffset`. A different image must explicitly discard the old
session before it can create a new one.

The session JSON contains only those six identity fields, `transferId` and, when
someone accepts a file that doesn't match, `override`.
Parser metadata (`packed`, `tagOffset`, `projectName`, `imageSha256`) is local
and must not be copied into this strict request body.

For post-boot verification, `imageSha256` is the appended digest of the image
content, excluding its final 32 bytes. It is different from session `sha256`,
which covers the entire `.bin`. Match it to `running.imageSha256`, require a
new `bootId`, and then require `confirmed` before declaring OTA success.

## When the names don't match

An image installs only when `arch`, `hw` and `machine` equal the running ones.
The controller, the Web UI and the CLI tell the cases apart by comparing the names
without their final `-r<digits>`:

| Difference | Result | What the person does |
| --- | --- | --- |
| Another machine, board or `arch` | `ARCH_MISMATCH` | Choose the file for theirs |
| Same machine and board, another or no revision | `REVISION_MISMATCH` | Install once over USB |

The Web UI and the CLI compare first and name every difference at once. They also refuse a
lower `packed`, which the controller answers with `DOWNGRADE`, and a `-full.bin`.

`override: true` in the session lets the machine, its revision and a lower `packed`
differ. `arch` and the whole `hw`, revision included, must always be equal: they stand for
the pins and the storage layout. The controller also compares the tag's `hw`, `machine`
and `ver` with the session's, so what the person accepted is what gets installed.

A `-full.bin` starts with the bootloader, so byte 32 doesn't carry the `esp_app_desc_t`
magic, and it has a partition table at `0x8000`. The Web UI (`otaAppImage`) and the CLI
(`fullImageApp`) read the first `ota_0` entry there and send only the application in it.
Sent whole, the controller refuses it.

The Web UI log names the file's board and machine for every refused session, and
the running ones at each start. It also names the file of every session accepted with
`override`.

The controller remains authoritative: local validation is a fast preflight,
while the controller repeats the header, tag, architecture, hardware profile,
machine profile, version, complete SHA-256, and ESP image verification before
staging or changing the boot slot.
