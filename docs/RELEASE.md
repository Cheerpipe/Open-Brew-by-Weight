# Release checklist

Use this list to publish a firmware version. It assumes the
[validation policy](../VALIDATION.md) and the [build guide](BUILD.md).

Every version is a beta first. When it has proved itself, that same version, with
the same number and the same files, becomes the finished one. Controllers with
**Include beta versions** on are offered it as soon as it's published, and the others
when it's finished. A beta with a problem is never finished: the fix is the next
number.

1. Start from the release commit on `main` with a clean tree, untracked files
   included.
2. Set `VERSION` to the new `MAJOR.MINOR.PATCH`, higher than every published
   version (OTA refuses older images), and add its entry to
   [CHANGELOG](../CHANGELOG.md), turning the `Unreleased` section, if any,
   into that entry. Write it as [good news](UX_WRITING.md#changelog-entries), and try it
   with `./scripts/check_changelog.py X.Y.Z`. Commit both.
3. Run `./scripts/dev validate --risk R3 --experimental-pairs`. It builds the
   development and the release image of every official pair, checks each
   against its size baseline, and builds the experimental pairs too, because
   the release publishes them.
4. Run `./scripts/dev quality --experimental-pairs` on the same clean tree. It adds the full
   Cppcheck, dead-code and preview checks and is the only gate that fails on
   a size overrun. If its only failed check is `budget-verdict` and the
   growth is reviewed, accept it with `./scripts/dev budget update --from
   <run-id>` for that run and commit the budget change, explaining why each
   budget moved; that commit is the one you tag. Any other failure stops the
   release. See [size budgets](../VALIDATION.md#size-budgets-and-parallel-work).
5. Complete the [manual test plan](MANUAL_TEST_PLAN.md) items that apply and
   record the HIL evidence, including one OTA update from the previous
   release.
6. Push the release commit, then package every machine:

   ```sh
   ./scripts/dev release --machine la-marzocco-linea-micra \
     --machine la-marzocco-linea-mini --machine la-marzocco-linea-mini-r \
     --machine rancilio-silvia-pro-x --machine rancilio-silvia-pro-x-reed
   ```

   It refuses to run unless the branch is clean, untracked files included, and
   matches its upstream, the tag does not exist yet, and `CHANGELOG.md` has
   the version's entry, written the way the check asks. The branch is `main`, or `release/X.Y` to
   [fix a finished version](#fix-a-finished-version). For each machine it makes a
   plain `--release` build with the machine's compatible hardware, checks that the
   image reports `VERSION+<commit>` with no `-dirty` and carries this repository, and
   writes to
   `artifacts/release/vX.Y.Z/`:

   - `openbrewbyweight-X.Y.Z-<hardware>--<machine>-ota.bin`, the OTA image
     for updates, and its `-ota.identity.json`;
   - `openbrewbyweight-X.Y.Z-<hardware>--<machine>-full.bin`, the full USB
     image for first installations (see
     [Which file do you need](INSTALL_RELEASE.md#which-file-do-you-need)),
     merged from the build's `flash_args` (bootloader, partition table,
     initial OTA metadata and application);
   - `online-update.json`, the [file controllers read](#online-updatejson);
   - `SHA256SUMS.txt` for every file, and `notes.md` with the CHANGELOG entry
     and its links pinned to the tag.

   Only the machines in `TESTED_MACHINES` of `scripts/dev`, today the Linea Micra
   and the Linea Mini R, ship without a mark. Any other gets `-UNTESTED` after the
   machine in each file name, as in `…--rancilio-silvia-pro-x-UNTESTED-ota.bin`, and `notes.md` ends
   with a warning that names it. The command adds both by itself.

   The matching `.elf` for crash analysis stays in
   `artifacts/firmware/<hardware>--<machine>/<ELF SHA>/`. Remote machine
   control ships only as a separately named, documented opt-in image, which
   this command never builds.
7. Install the packaged image on a real machine with
   [`./scripts/dev ota --release X.Y.Z`](features/ota.md#command-line-cli) and try it.
   Pull a few shots by weight. When the controller confirms that it started, the command
   writes that image's SHA-256 to `artifacts/release/vX.Y.Z.installed`.
8. Run the command of step 6 again with `--tested --confirm`. `--tested` is your word that
   you tried this version. It refuses to publish if none of the packaged images is the
   one in that record, so packaging again means installing again. It doesn't build
   again: it checks that
   the packaged files are complete, unchanged and from this commit, creates the
   annotated `vX.Y.Z` tag on it, pushes the tag, and publishes those files as a
   beta, which GitHub calls a prerelease. If it stops halfway, run it again: it goes on
   when the tag is on this commit and has no release yet. If it says that the tag
   exists, look for an unfinished draft on the releases page, delete it and run it again.
9. When the beta has proved itself, make it the finished version:

   ```sh
   ./scripts/dev release --promote X.Y.Z --confirm
   ```

   It uploads nothing. It refuses a withdrawn version, and one lower than the
   current finished version.

`--promote`, `--withdraw` and `--mark-tested` only say what they would change when
`--confirm` is missing.

Your controller already has the new version when you publish it, so it never downloads that
one from GitHub. To try the download itself, raise `PATCH` without any other change, package
it and publish it with `--force --confirm` instead of `--tested --confirm`. Then update from
the Web UI. `--force` skips the installation and your word that you tried it, and still
checks that the files are complete, unchanged and from this commit. Don't use it for a
version that changes the firmware.

## Withdraw a version that has a problem

1. If it can cause harm with water, heat or the relay, tell people first to turn
   off the machine.
2. Stop offering it:

   ```sh
   ./scripts/dev release --withdraw X.Y.Z --confirm
   ```

   It removes `online-update.json` from the release and puts a warning on top of
   its notes. If the version was finished, the previous finished one takes its
   place. Its files stay, so the evidence isn't lost.
3. Publish the fix with a higher number. Controllers that already have the bad
   version are offered the fix like any other version, and never go back to a
   lower number.
4. Add the test that would have caught the problem.

If online updates themselves stopped working, people install the fix
[from a file](features/ota.md).

## Fix a finished version

When `main` already holds a newer beta, make the fix on a `release/X.Y` branch
started from the tag of the finished version, raise `PATCH`, and release from that
branch. The fix is also a beta first. Bring it to `main` too, or the next version
will have the problem again.

## When someone confirms an untested machine

1. Add the machine to `TESTED_MACHINES` in `scripts/dev` and commit it. From then
   on its new files don't say UNTESTED.
2. Rename its files in a version that is already published:

   ```sh
   ./scripts/dev release --mark-tested <machine> --of X.Y.Z --confirm
   ```

   The images are never built again. Only their names, `online-update.json`,
   `SHA256SUMS.txt` and the warning in the notes change. While it runs, a controller that
   starts updating to that version may say it was replaced, and another try works. If it
   stops halfway, run it again.

## online-update.json

`scripts/internal/online-update` makes it from the packaged images, and
[the controller](ARCHITECTURE.md#online-updates) reads it to learn that a version
exists. It's one line of JSON:

| Field | Content |
| --- | --- |
| `format` | `1`. A controller ignores a file with another number |
| `version` | `X.Y.Z` |
| `released` | The day it was packaged, `YYYY-MM-DD` |
| `notes` | Up to eight entries with a `title` and a `text`, the bold start and the first sentence of each item of the version in `CHANGELOG.md`. The first one also has a `body` with the version's entry, one line for each item, heading or paragraph |
| `more` | The lines that didn't fit in `body`, only when there are some. They take the place of its last line, which says that there's more |
| `builds` | One entry for each image: `arch`, `hardware` and `machine` as the image declares them, `build` with its `X.Y.Z+<commit>`, `size`, the file's `sha256`, the `imageSha256` that ESP-IDF reports for it, `file`, and `untested` |

People read `body` and `more` in the Web UI before they update. Versions before 2.9.10 list
the notes instead, so write the first sentence of each CHANGELOG item to stand on its own.

The entry on GitHub is always whole, and a long one never stops a release or an update:

- **When it's packaged**, the texts are shortened to fit in what every version reads: a
  file of 12 KB with 4 KB of notes. That leaves room for about 10 KB of entry. A longer one
  ends with "There's more in the full list."
- **When it's read**, a controller with 2.9.12 or later offers the version even if its notes
  are missing, broken or too long, and says so in the log. It reads files of up to 32 KB,
  with 24 KB in `more`. The packager can use that room once nobody updates from 2.9.0 to
  2.9.11, which refuse a file that goes over the lower limits.

A version that changes the partition table, the bootloader settings or a
compatibility revision needs a USB installation. The command then says so and leaves
`online-update.json` out, so no controller is offered that version.

For the partition table and the bootloader settings that isn't enough, because anyone can
download the `-ota.bin` and install it by hand. `release` refuses to package that version
while a profile in `config/hardware` keeps the `compatibility_revision` it had in any
published version with the old ones, so raise it in every profile. Then every controller
refuses the file, `--override` included.

The packaged images also carry the GitHub repository they are published in, taken
from the git remote, and look for updates only there. Any other build has none. If
you publish your own version of the project, your releases update from your
repository.

## Firmware downloads badge

The firmware downloads badge in the [README](../README.md) adds up the downloads of every
`.bin` file, over USB and OTA, in all the releases. It counts downloads, not people or
installations: updates, bots and your own tests count too.

`.github/workflows/firmware-downloads.yml` counts them once a day and writes the total to
`firmware-downloads.json` in the `badges` branch, which the badge reads. Each run replaces
that branch's only commit, so don't keep anything else there. To count them now:

```sh
gh workflow run firmware-downloads.yml -R Cheerpipe/Open-Brew-by-Weight
```

If the number stops moving, look at that workflow in the repository's Actions tab. GitHub
turns off scheduled workflows after 60 days without activity in the repository, and they
can be turned on again there.
