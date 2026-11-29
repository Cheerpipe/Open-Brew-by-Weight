# Release checklist

Use this list to publish a firmware version. It assumes the
[validation policy](../VALIDATION.md) and the [build guide](BUILD.md).

1. Start from the release commit on `main` with a clean tree, untracked files
   included.
2. Set `VERSION` to the new `MAJOR.MINOR.PATCH`, higher than every published
   version (OTA refuses older images), and add its entry to
   [CHANGELOG](../CHANGELOG.md). Commit both.
3. Run `./scripts/dev validate --risk R3`. It builds the development and the
   release image of every official pair and checks each against its size
   baseline.
4. Complete the [manual test plan](MANUAL_TEST_PLAN.md) items that apply and
   record the HIL evidence, including one OTA update from the previous
   release.
5. Push the release commit, then package every published machine. Without
   `--confirm` the command only builds and packages, so you can inspect the
   files first:

   ```sh
   ./scripts/dev release --machine la-marzocco-linea-micra --machine rancilio-silvia-pro-x
   ```

   It refuses to run unless `main` is clean, untracked files included, and
   matches its upstream, the tag does not exist yet, and `CHANGELOG.md` has
   the version's entry. For each machine it makes a plain `--release` build
   with the machine's compatible hardware, checks that the image reports
   `VERSION+<commit>` with no `-dirty`, and writes to
   `artifacts/release/vX.Y.Z/`:

   - `openbrewbyweight-X.Y.Z-<hardware>--<machine>.bin`, the OTA image, and
     its `.identity.json`;
   - `openbrewbyweight-X.Y.Z-<hardware>--<machine>-install.bin`, the full USB
     image that [Install a ready-made release](INSTALL_RELEASE.md) uses,
     merged from the build's `flash_args` (bootloader, partition table,
     initial OTA metadata and application);
   - `SHA256SUMS.txt` for every file, and `notes.md` with the CHANGELOG entry
     and its links pinned to the tag.

   The matching `.elf` for crash analysis stays in
   `artifacts/firmware/<hardware>--<machine>/<ELF SHA>/`. Remote machine
   control ships only as a separately named, documented opt-in image, which
   this command never builds.
6. Run the same command with `--confirm`. It rebuilds and repackages, creates
   the annotated `vX.Y.Z` tag on the release commit, pushes the tag and
   publishes the GitHub release, marked as the latest, with every file.
