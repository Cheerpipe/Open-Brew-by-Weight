# Release checklist

Use this list to publish a firmware version. It assumes the
[validation policy](../VALIDATION.md) and the [build guide](BUILD.md).

1. Start from the release commit on `main` with a clean tree, untracked files
   included.
2. Set `VERSION` to the new `MAJOR.MINOR.PATCH`, higher than every published
   version (OTA refuses older images), and add its entry to
   [CHANGELOG](../CHANGELOG.md), turning the `Unreleased` section, if any,
   into that entry. Commit both.
3. Run `./scripts/dev validate --risk R3 --experimental-pairs`. It builds the
   development and the release image of every official pair, checks each
   against its size baseline, and builds the experimental pairs too, because
   the release publishes the Linea Mini R.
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
6. Push the release commit, then package every published machine. Without
   `--confirm` the command only builds and packages, so you can inspect the
   files first:

   ```sh
   ./scripts/dev release --machine la-marzocco-linea-micra \
     --machine rancilio-silvia-pro-x --machine la-marzocco-linea-mini-r
   ```

   It refuses to run unless `main` is clean, untracked files included, and
   matches its upstream, the tag does not exist yet, and `CHANGELOG.md` has
   the version's entry. For each machine it makes a plain `--release` build
   with the machine's compatible hardware, checks that the image reports
   `VERSION+<commit>` with no `-dirty`, and writes to
   `artifacts/release/vX.Y.Z/`:

   - `openbrewbyweight-X.Y.Z-<hardware>--<machine>-ota.bin`, the OTA image
     for updates, and its `-ota.identity.json`;
   - `openbrewbyweight-X.Y.Z-<hardware>--<machine>-full.bin`, the full USB
     image for first installations (see
     [Which file do you need](INSTALL_RELEASE.md#which-file-do-you-need)),
     merged from the build's `flash_args` (bootloader, partition table,
     initial OTA metadata and application);
   - `SHA256SUMS.txt` for every file, and `notes.md` with the CHANGELOG entry
     and its links pinned to the tag.

   Every release includes the Linea Mini R, but not the Linea Mini. Only the
   machines in `TESTED_MACHINES` of `scripts/dev`, today the Linea Micra, ship
   without a mark. Any other gets `-UNTESTED` after the machine in each file
   name, as in `…--rancilio-silvia-pro-x-UNTESTED-ota.bin`, and `notes.md` ends
   with a warning that names it. The command adds both by itself. Add a machine
   to that list only after it has been validated on a real one.

   The matching `.elf` for crash analysis stays in
   `artifacts/firmware/<hardware>--<machine>/<ELF SHA>/`. Remote machine
   control ships only as a separately named, documented opt-in image, which
   this command never builds.
7. Run the same command with `--confirm`. It rebuilds and repackages, creates
   the annotated `vX.Y.Z` tag on the release commit, pushes the tag and
   publishes the GitHub release, marked as the latest, with every file.
