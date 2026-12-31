#!/usr/bin/env python3
"""Golden contracts for the developer facade."""

from __future__ import annotations

import hashlib
import json
import subprocess
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager, redirect_stderr
from pathlib import Path
import os
import re
import csv
import io
import runpy
import shutil
from tempfile import mkdtemp
import sys
import tempfile
from unittest.mock import patch

if not __debug__:
    raise SystemExit("assertions are disabled (PYTHONOPTIMIZE); these checks would not run")

ROOT = Path(__file__).resolve().parents[2]
DEV = ROOT / "scripts/dev"
INTERNAL = ROOT / "scripts/internal"


# Check rendered-document targets without depending on the working tree's docs.
dev_module = runpy.run_path(str(DEV))
doc_check = dev_module["markdown_errors"]
with tempfile.TemporaryDirectory(prefix="openbrewbyweight-docs-") as temporary:
    fixture = Path(temporary)
    (fixture / "docs").mkdir()
    (fixture / "libraries/EspressoScaleBLE").mkdir(parents=True)
    (fixture / "docs/guide.md").write_text(
        '# Guide\n## Repeated\n## Repeated\n<a id="old-section"></a>\n')
    (fixture / "docs/photo.png").write_bytes(b"test fixture")
    (fixture / "docs/with space.md").write_text('# Spaced\n')
    (fixture / "README.md").write_text(
        '# Home\n[wrapped\nlink](docs/guide.md#repeated-1)\n'
        '[alias](docs/guide.md#old-section)\n[space](<docs/with space.md#spaced>)\n'
        '![photo](docs/photo.png)\n[local](#home)\n'
        '[external](https://example.org/missing#ignored)\n'
        '```md\n[example](missing-example.md)\n```\n')
    for directory in ("temp/ai_temp_check", "docs/plans", "docs/audits/nested"):
        local = fixture / directory
        local.mkdir(parents=True)
        (local / "review.md").write_text('# Local record\n[broken](missing.md)\n')
    with patch.dict(doc_check.__globals__, ROOT=fixture, AREAS={}):
        assert doc_check() == [], doc_check()
        canonical = fixture / "docs/audits-guide.md"
        canonical.write_text('# Canonical guide\n[broken](missing.md)\n')
        errors = doc_check()
        assert len(errors) == 1 and 'docs/audits-guide.md:' in errors[0], errors
        canonical.write_text('# Canonical guide\n')
        (fixture / "libraries/EspressoScaleBLE/README.md").write_text(
            '# Library\n[bad](../../docs/guide.md#missing)\n'
            '[ref]: ../../docs/absent.md\n<img src="missing.png">\n')
        errors = doc_check()
        assert len(errors) == 3, errors
        assert any('missing anchor' in error for error in errors), errors
        assert all('libraries/EspressoScaleBLE/README.md:' in error for error in errors)


# The writing check reads the whole README, and in a guide only what changed.
writing = runpy.run_path(str(ROOT / "scripts/check_writing.py"))
assert writing["problems"]("Couldn't save the preset. Try again after a power cycle.") == []
for bad in ("Busy; nothing was saved.", "On: keeps a copy. Off: it doesn't.", "Could not save.",
            "It must be at least (", "Wait for the cycle to end.", "Enter the device password.",
            "word " * 31, "One. Two. Three. Four. Five. Six.",
            "Not tared. Lift it. Put it back.", "The 60 s limit still applies."):
    assert writing["problems"](bad), bad
assert writing["screen_problems"]("Turn this off if you swap cups during a shot.") == []
assert writing["screen_problems"]("a" * 251)
with tempfile.TemporaryDirectory(prefix="openbrewbyweight-writing-") as temporary:
    fixture = Path(temporary).resolve()
    (fixture / "docs").mkdir()
    readme, guide, developer = (fixture / name for name in
                                ("README.md", "docs/guide.md", "docs/developer.md"))
    readme.write_text("# Home\n[guide](docs/guide.md#top)\n```sh\na; b\n```\n"
                      "## Development\nOld; text. [more](docs/developer.md)\n")
    guide.write_text("# Top\nAn old; paragraph.\n")
    developer.write_text("Not; a guide.\n")
    for git_args in (["init", "-q"], ["add", "."],
                     ["-c", "user.name=t", "-c", "user.email=t@example.org",
                      "-c", "commit.gpgsign=false", "commit", "-qm", "base"]):
        subprocess.run(["git", *git_args], cwd=fixture, check=True)
    check = writing["guide_problems"]
    with patch.dict(check.__globals__, ROOT=fixture):
        assert check() == [], check()
        developer.write_text("Still; not a guide.\n")
        guide.write_text("# Top\nAn old;\nparagraph.\n\n- A new; `x; y` item.\n\n"
                         "| `a;b` | A cell; here. |\n")
        assert [error.split(": ")[0] for error in check()] == [
            "docs/guide.md:5", "docs/guide.md:7"], check()
        readme.write_text(readme.read_text().replace("# Home", "# Home; sweet"))
        assert check()[0].startswith("README.md:1: has a semicolon"), check()

# A changelog entry welcomes people, talks to them and doesn't shut doors.
with patch.object(sys, "path", [str(ROOT / "scripts"), *sys.path]):
    changelog_check = runpy.run_path(str(ROOT / "scripts/check_changelog.py"))
welcoming = ("\nYour first shot just got easier. Pick a preset and enjoy it.\n\n"
             "- **A quicker start.** You can pull a shot right away. The rest works as before.\n"
             "- **Your scale stays awake.** It waits for the next shot.\n  - It's off at first.\n")
assert changelog_check["entry_problems"](welcoming) == []
for old, new, why in (
        ("Your first shot just got easier. Pick a preset and enjoy it.", "", "needs an opening"),
        ("Your first shot just got easier. Pick a preset and enjoy it.", "Faster starts.", "needs an opening"),
        ("You can pull a shot", "The controller pulls a shot", 'needs "you"'),
        ("**A quicker start.** You", "You", "needs a title"),
        ("A quicker start.", "A quicker start:", "needs a title"),
        ("A quicker start", "Faster", "two to eight words"),
        ("A quicker start", "A much quicker start for each of your shots", "two to eight words"),
        ("A quicker start", "Fixed the start", "about our work"),
        ("The rest works as before.", "Other files are refused.", "sounds hostile"),
        ("It's off at first.", "You must turn it on.", "sounds hostile"),
        ("The rest works as before.", "Great; really.", "semicolon"),
        ("easier. Pick a preset and enjoy it.", "easier! Enjoy it!", "exclamation")):
    assert old in welcoming
    found = changelog_check["entry_problems"](welcoming.replace(old, new))
    assert any(why in problem for problem in found), (why, found)


def run(*args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run([str(DEV), "--verbosity", "compact", *args],
                          cwd=ROOT, text=True, capture_output=True)


golden = {
    ".gitignore": "R0",
    ".git-blame-ignore-revs": "R0",
    "README.md": "R0",
    "src/web/app.js": "R1",
    "scripts/dev": "R1",
    "libraries/EspressoScaleBLE/src/ScaleProtocol.h": "R2",
    "src/OpenBrewByWeightNetwork.cpp": "R2",
    "src/OpenBrewByWeightOta.cpp": "R2",
    "src/OpenBrewByWeightMachineRelay.h": "R3",
    "idf/partitions-n16r8.csv": "R3",
    "unknown/new.file": "R3",
}
for path, expected in golden.items():
    result = run("classify", path)
    assert result.returncode == 0, result.stderr
    assert f"risk={expected}" in result.stdout, (path, result.stdout)

lower = run("validate", "--risk", "R0", "src/OpenBrewByWeightMachineRelay.h")
assert lower.returncode == 2 and "cannot lower" in lower.stderr

# Several paths in one argument (an unsplit zsh variable) classified by
# substring below their real risk and scoped Cppcheck to no unit while the
# gate passed; validate refuses any path that is neither in the tree nor git.
joined = run("validate", "src/OpenBrewByWeightNetwork.cpp src/OpenBrewByWeightMachineRelay.h")
assert joined.returncode == 2 and "path not in the tree or git" in joined.stderr, joined.stderr
typo = run("validate", "--risk", "R3", "src/OpenBrewByWeightNoSuchFile.cpp")
assert typo.returncode == 2 and "OpenBrewByWeightNoSuchFile.cpp" in typo.stderr, typo.stderr
assert dev_module["missing_paths"](["src/web/app.js", "./scripts/dev", "docs/", "."]) == []

unsafe = run("flash")
assert unsafe.returncode == 2 and "requires --confirm" in unsafe.stderr
secret = run("ota", "--confirm", "--password", "do-not-log")
assert secret.returncode == 2 and "never argv" in secret.stderr
obsolete = run("ota", "--confirm", "--force")
assert obsolete.returncode == 2 and "was removed" in obsolete.stderr
for invalid in (("build", "monitor"), ("build", "flash", "ota", "--confirm"),
                ("monitor", "--host", "controller.local"),
                ("build", "flash", "--confirm", "--image", "firmware.bin")):
    result = run(*invalid)
    assert result.returncode == 2, (invalid, result.stdout, result.stderr)


def captured_firmware(*args: str, stdin: str = "") -> dict:
    captured = {}

    def capture(command, risk, steps, verbosity, manual=None, prelude=None,
                interactive=False, env_extra=None):
        captured.update(command=command, risk=risk, steps=steps, manual=manual,
                        interactive=interactive, env_extra=env_extra or {})
        return 0

    main = dev_module["main"]
    with patch.dict(main.__globals__, execute=capture), \
            patch.object(sys, "argv", [str(DEV), *args]), \
            patch.object(sys, "stdin", io.StringIO(stdin)):
        assert main() == 0
    return captured


for pipeline in (("build",), ("flash",), ("monitor",),
                 ("build", "flash"),
                 ("flash", "monitor"),
                 ("build", "flash", "monitor"),
                 ):
    invocation = list(pipeline)
    if {"flash", "ota"}.intersection(pipeline):
        invocation.append("--confirm")
    captured = captured_firmware(*invocation)
    child = captured["steps"][0][1]
    assert child[:len(pipeline) + 1] == [
        "./scripts/internal/firmware-idf", *pipeline], (pipeline, child)
    assert "--confirm" not in child
    assert "--flags=" not in child

jtag_forwarded = captured_firmware("build", "--jtag")
assert jtag_forwarded["steps"][0][1][-2:] == ["--", "--jtag"]
jtag_rejected = run("monitor", "--jtag")
assert jtag_rejected.returncode == 2 and "does not apply" in jtag_rejected.stderr
flash_jtag_rejected = run("flash", "monitor", "--jtag")
assert flash_jtag_rejected.returncode == 2 and "does not apply" in flash_jtag_rejected.stderr
# A file that doesn't match goes in over Wi-Fi only: USB has its own checks.
flash_override_rejected = run("flash", "--confirm", "--override")
assert flash_override_rejected.returncode == 2 and "does not apply" in flash_override_rejected.stderr
assert "--override" in captured_firmware("ota", "--confirm", "--override")["steps"][0][1]
opt_forwarded = captured_firmware("build", "--os")
assert opt_forwarded["steps"][0][1][-2:] == ["--", "--os"]
force_forwarded = captured_firmware("build", "--force-sdkconfig-regenerate")
assert force_forwarded["steps"][0][1][-2:] == ["--", "--force-sdkconfig-regenerate"]

# `ota --release X.Y.Z` uploads the packaged image of exactly that pair, so the
# file that is tried is the one that gets published. With build it stays the profile.
with tempfile.TemporaryDirectory() as packaged_root:
    packages = Path(packaged_root) / "artifacts/release/v2.9.0"
    packages.mkdir(parents=True)
    for package in ("mini-r-UNTESTED-ota", "micra-ota", "micra-full", "silvia-UNTESTED-full"):
        (packages / f"openbrewbyweight-2.9.0-relay--{package}.bin").touch()
    with patch.dict(dev_module["main"].__globals__, ROOT=Path(packaged_root)):
        for machine, package in (("micra", "micra-ota"), ("mini-r", "mini-r-UNTESTED-ota")):
            child = captured_firmware("ota", "--confirm", "--release", "2.9.0", "--hardware",
                                      "relay", f"--machine={machine}")["steps"][0][1]
            assert child[-3:] == ["--wait-for-confirmation", "--image", str(
                packages / f"openbrewbyweight-2.9.0-relay--{package}.bin")], child
            assert "--release" not in child
        for extra in (("2.9.0", "--machine", "mini"), ("2.9.0", "--machine", "silvia"),
                      ("2.8.0", "--machine", "micra"), ("../v2.9.0", "--machine", "micra"),
                      ("2.9.0",), ("2.9.0", "--machine", "micra", "--image", "other.bin")):
            with patch.object(sys, "argv", [str(DEV), "ota", "--confirm", "--hardware", "relay",
                                            "--release", *extra]), \
                    redirect_stderr(io.StringIO()) as refused:
                assert dev_module["main"]() == 2, extra
            assert "--release" in refused.getvalue() or "dev release" in refused.getvalue(), extra
assert "--release" in captured_firmware("build", "ota", "--confirm", "--release")["steps"][0][1]

# The Web UI design preview server is official tooling dispatched by the facade.
preview_captured = captured_firmware("preview", "--port", "4174")
assert preview_captured["steps"][0][1] == ["node", "scripts/webui-preview/server.js"]
assert preview_captured["env_extra"] == {"PORT": "4174"}, preview_captured
assert captured_firmware("preview")["env_extra"] == {}
assert captured_firmware("preview", "--language", "en-xa")["env_extra"] == {
    "PREVIEW_LANGUAGE": "en-xa"}
assert (ROOT / "scripts/webui-preview/server.js").is_file()
# Its reference pages and preview scripts must render from the current sources.
preview_scripts = subprocess.run(["node", str(ROOT / "src/tests/webui_preview_test.js")],
                                 cwd=ROOT, text=True, capture_output=True)
assert preview_scripts.returncode == 0, preview_scripts.stderr
for invalid_preview in (("preview", "extra"), ("preview", "--port", "0"),
                        ("preview", "--port", "70000")):
    rejected_preview = run(*invalid_preview)
    assert rejected_preview.returncode == 2, (invalid_preview, rejected_preview.stderr)
for stage in ("flash", "ota", "monitor"):
    rejected = run(stage, "--force-sdkconfig-regenerate")
    assert rejected.returncode == 2 and "does not apply" in rejected.stderr
# The repository default optimization level is -O2/PERF: sdkconfig.defaults
# selects it and every script fallback agrees.
defaults_text = (ROOT / "idf" / "sdkconfig.defaults").read_text()
assert "CONFIG_COMPILER_OPTIMIZATION_PERF=y" in defaults_text
assert "CONFIG_COMPILER_OPTIMIZATION_SIZE=y" not in defaults_text
internal_build = (INTERNAL / "build-idf").read_text()
assert internal_build.count("OBBW_IDF_OPT_LEVEL_KCONFIG=CONFIG_COMPILER_OPTIMIZATION_PERF") == 2
assert "OBBW_IDF_OPT_LEVEL_KCONFIG=CONFIG_COMPILER_OPTIMIZATION_SIZE" in internal_build
firmware_dispatcher = (INTERNAL / "firmware-idf").read_text()
assert 'Build output folder: %s\\n' in firmware_dispatcher
assert 'Flash-ready firmware: %s/openbrewbyweight.bin\\n' in firmware_dispatcher
idf_helper = (INTERNAL / ".." / "openbrewbyweight_idf.sh").resolve().read_text()
assert idf_helper.count("-CONFIG_COMPILER_OPTIMIZATION_PERF}") == 2
assert idf_helper.count("-CONFIG_COMPILER_OPTIMIZATION_SIZE}") == 0

# Selected defaults are content-sensitive and refresh only the locked variant.
(ROOT / "temp").mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(prefix="ai_temp_sdkconfig_", dir=ROOT / "temp") as temporary:
    fixture = Path(temporary)
    project = fixture / "idf"
    (project / "main").mkdir(parents=True)
    shared = project / "sdkconfig.defaults"
    overlay = fixture / "optlevel"
    kconfig = project / "main/Kconfig.projbuild"
    shared.write_text("CONFIG_TEST_A=y\n")
    overlay.write_text("CONFIG_COMPILER_OPTIMIZATION_PERF=y\n")
    kconfig.write_text("config TEST_A\n    default y\n")

    def config_helper(variant: str, action: str, fingerprint: str = "", force: bool = False):
        build = fixture / "build-idf" / variant
        build.mkdir(parents=True, exist_ok=True)
        env = {**os.environ, "IDF_PROJECT": str(project),
               "IDF_SDKCONFIG_DEFAULTS": f"{shared};{overlay}",
               "IDF_BUILD_DIR": str(build), "IDF_SDKCONFIG": str(build / "sdkconfig"),
               "OPENBREWBYWEIGHT_ARCH": "n16r8", "OPENBREWBYWEIGHT_VARIANT": variant,
               "OPENBREWBYWEIGHT_MACHINE_INTEGRATION": "none",
               "OPENBREWBYWEIGHT_EXTRA_FLAGS": "", "OBBW_CLI_FORCE_SDKCONFIG_REGENERATE": str(int(force))}
        return subprocess.run(
            ["bash", "-c", f'source "{ROOT / "scripts/openbrewbyweight_idf.sh"}"; '
             '"$1" "$2"', "sdkconfig-test", action, fingerprint],
            cwd=ROOT, env=env, text=True, capture_output=True)

    def digest(variant="pair-a"):
        result = config_helper(variant, "obbw_idf_config_fingerprint")
        assert result.returncode == 0, result.stderr
        return result.stdout.strip()

    baseline = digest()
    assert baseline != digest("pair-b")
    for variant in ("pair-a", "pair-b"):
        build = fixture / "build-idf" / variant
        (build / "sdkconfig").write_text("CONFIG_TEST_A=y\n")
        (build / "CMakeCache.txt").write_text("IDF_TARGET:STRING=esp32s3\n")
        (build / "sdkconfig.inputs.sha256").write_text(digest(variant) + "\n")
    a = fixture / "build-idf/pair-a"
    b = fixture / "build-idf/pair-b"
    assert config_helper("pair-a", "obbw_idf_refresh_config", baseline).returncode == 0
    assert (a / "sdkconfig").exists() and (a / "CMakeCache.txt").exists()
    shared.write_text("CONFIG_TEST_A=y\nCONFIG_TEST_B=y\n")
    added = digest()
    assert added != baseline
    refreshed = config_helper("pair-a", "obbw_idf_refresh_config", added)
    assert "local menuconfig choices will be discarded" in refreshed.stdout
    assert not (a / "sdkconfig").exists() and not (a / "CMakeCache.txt").exists()
    assert (b / "sdkconfig").exists() and (b / "CMakeCache.txt").exists()
    shared.write_text("CONFIG_TEST_B=y\n")
    removed = digest()
    assert removed != added  # Removing a managed default also changes the input set.
    overlay.write_text("CONFIG_COMPILER_OPTIMIZATION_SIZE=y\n")
    changed_overlay = digest()
    assert changed_overlay != removed
    kconfig.write_text("config TEST_A\n    default n\n")
    assert digest() != changed_overlay
    (a / "sdkconfig").write_text("CONFIG_TEST_A=y\n")
    (a / "CMakeCache.txt").write_text("IDF_TARGET:STRING=esp32s3\n")
    (a / "sdkconfig.inputs.sha256").unlink()
    assert "no configuration fingerprint" in config_helper(
        "pair-a", "obbw_idf_refresh_config", digest()).stdout
    assert not (a / "sdkconfig").exists()
    (b / "sdkconfig").write_text("CONFIG_TEST_A=y\n")
    assert "requested by" in config_helper(
        "pair-b", "obbw_idf_refresh_config", digest("pair-b"), force=True).stdout
    assert not (b / "sdkconfig").exists()

assert internal_build.index('obbw_idf_verify_firmware') < internal_build.index(
    'printf \'%s\\n\' "$config_fingerprint" > "$fingerprint_file"')

# The resource verifier must validate measurements at every optimization level.
(ROOT / "temp").mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(prefix="ai_temp_size_check_", dir=ROOT / "temp") as temporary:
    build = Path(temporary)
    image = build / "openbrewbyweight.bin"
    image.write_bytes(b"x")
    (build / "openbrewbyweight.map").write_text(
        "0x3c000000 _ext_ram_bss_start\n0x3c000010 _ext_ram_bss_end\n"
        "0x3c000010 _ext_ram_noinit_start\n0x3c000020 _ext_ram_noinit_end\n"
        "0x3fc80000 localBuzzer\n0x3fc80010 taskProfiler\n"
        "0x3fc80020 publishedControlStatus\n0x3fc80030 controlStatusMutex\n"
        "0x3fc80040 publishedControlGate\n0x3fc80050 controlGateMutex\n"
        "0x3c000004 publishedControlCurve\n0x3c000008 taskProfilerReport\n")
    size = build / "size.json"
    metrics = {"total_size": 1, "used_diram": 1, "flash_code": 1, "flash_rodata": 1}
    size.write_text(json.dumps(metrics))
    sdkconfig = build / "sdkconfig"

    def check_size(arch="n16r8", development=False, env=None):
        args = ["node", str(ROOT / "src/tests/check_firmware_size.js"),
                str(image), "--arch", arch,
                "--development" if development else "--release"]
        return subprocess.run(args, cwd=ROOT, env={**os.environ, **(env or {})},
                              text=True, capture_output=True)

    sdkconfig.write_text("CONFIG_COMPILER_OPTIMIZATION_PERF=y\n")
    release_profile = check_size()
    assert release_profile.returncode == 0
    assert "budget evidence requires a --development build" in release_profile.stdout
    memory_map = build / "openbrewbyweight.map"
    valid_map = memory_map.read_text()
    memory_map.write_text(valid_map.replace("0x3c000004 publishedControlCurve",
                                           "0x3fc80100 publishedControlCurve"))
    assert "publishedControlCurve must reside in external BSS" in check_size().stderr
    memory_map.write_text(valid_map.replace("0x3fc80020 publishedControlStatus",
                                           "0x3c000008 publishedControlStatus"))
    assert "publishedControlStatus must remain in internal SRAM" in check_size().stderr
    memory_map.write_text(valid_map)
    size.write_text("{}")
    invalid = check_size()
    assert invalid.returncode != 0 and "total_size is missing or invalid" in invalid.stderr
    size.write_text(json.dumps(metrics))
    sdkconfig.write_text("CONFIG_COMPILER_OPTIMIZATION_UNKNOWN=y\n")
    assert "must select one supported level" in check_size().stderr
    sdkconfig.write_text("CONFIG_COMPILER_OPTIMIZATION_PERF=y\n")
    size.write_text(json.dumps({**metrics, "total_size": 3_000_000}))
    assert check_size().returncode == 0
    assert "total_size 3000000 > baseline budget" in check_size(development=True).stderr
    # A deferring gate records the overrun for its final verdict instead.
    with tempfile.TemporaryDirectory(prefix="openbrewbyweight-budget-run-") as run_dir:
        deferred = check_size(development=True, env={
            "OPENBREWBYWEIGHT_BUDGET_DEFER": "1", "OPENBREWBYWEIGHT_RUN_DIR": run_dir})
        assert deferred.returncode == 0 and "BUDGET EXCEEDED total_size: 3000000" in deferred.stdout
        recorded = json.loads(next(Path(run_dir, "budgets").glob(
            "firmware-development-*.json")).read_text())
        assert recorded["target"] == "targets.n16r8" and {
            "metric": "total_size", "value": 3_000_000,
            "baseline": json.loads((ROOT / "config/resource-baselines.json").read_text())
            ["targets"]["n16r8"]["total_size"]} in recorded["rows"], recorded
    sdkconfig.write_text("CONFIG_COMPILER_OPTIMIZATION_SIZE=y\n")
    assert check_size().returncode == 0
    assert check_size(development=True).returncode == 0
    image.write_bytes(b"x" * 3_670_017)
    assert "image 3670017 > OTA slot 3670016" in check_size().stderr
    # A flag-free release build of an official pair compares its own baseline.
    with tempfile.TemporaryDirectory(prefix="ai_temp_release_size_", dir=ROOT / "temp") as other:
        image.write_bytes(b"x")
        sdkconfig.write_text("CONFIG_COMPILER_OPTIMIZATION_PERF=y\n")
        size.write_text(json.dumps({**metrics, "total_size": 3_000_000}))
        official = Path(other) / "esp32-s3-relay-x1-speaker--rancilio-silvia-pro-x"
        image = shutil.copytree(build, official) / image.name
        assert "total_size 3000000 > baseline budget" in check_size().stderr
        (image.parent / "size.json").write_text(json.dumps(metrics))
        assert "within versioned budgets" in check_size().stdout

for level in ("--o0", "--og", "--o2", "--os"):
    rejected = run("flash", level)
    assert rejected.returncode == 2 and "does not apply" in rejected.stderr, level

for area in ("safety", "control", "machine", "scale", "ble", "network",
             "ota", "persistence", "web", "build", "tests"):
    result = run("context", area)
    assert result.returncode == 0 and area in result.stdout, (area, result.stderr)

dry_run = run("clean", "--dry-run")
assert dry_run.returncode == 0 and "build-host" in dry_run.stdout

# Release arguments are refused before any Git, network, or build work.
for args, message in ((("release",), "at least one --machine"),
                      (("release", "--machine"), "--machine needs an ID"),
                      (("release", "--tag", "v9"), "unknown release option")):
    refused = run(*args)
    assert refused.returncode != 0 and message in refused.stdout + refused.stderr, refused
# A machine nobody has tested is published only with UNTESTED in its files and
# notes, so the packager refuses to run without the list of the tested ones.
unmarked = subprocess.run([str(INTERNAL / "release"), "--machine", "la-marzocco-linea-mini-r"],
                          cwd=ROOT, text=True, capture_output=True,
                          env={k: v for k, v in os.environ.items()
                               if k != "OPENBREWBYWEIGHT_TESTED_MACHINES"})
assert unmarked.returncode == 2 and "names the tested machines" in unmarked.stderr, unmarked
release_text = (INTERNAL / "release").read_text()
assert dev_module["TESTED_MACHINES"] == ("la-marzocco-linea-micra", "la-marzocco-linea-mini-r"), \
    "add a machine only after someone confirms it on a real one"
assert 'name+="-UNTESTED"' in release_text and "**UNTESTED: $untested.**" in release_text
# The warning and --mark-tested tell machines apart by the profile's own name.
assert 'display_name() { jq -r .display_name "config/machines/$1.json"; }' in release_text
machine_names = [json.loads(path.read_text())["display_name"]
                 for path in (ROOT / "config/machines").glob("*.json")]
assert len(set(machine_names)) == len(machine_names)

# A release is published as a beta and only from the files already tried. The
# later actions never build: they run here against a fake GitHub.
for args, message in ((("release", "--promote"), "use one of"),
                      (("release", "--promote", "2.9"), "needs the X.Y.Z"),
                      (("release", "--mark-tested", "la-marzocco-linea-mini"), "--of"),
                      (("release", "--promote", "2.9.0", "--withdraw", "2.9.0"), "use one of")):
    refused = run(*args)
    assert refused.returncode != 0 and message in refused.stdout + refused.stderr, refused
assert "--prerelease \\\n" in release_text and "--verify-tag --latest" not in release_text
with tempfile.TemporaryDirectory(prefix="ai_temp_release_", dir=ROOT / "temp") as temporary:
    base = Path(temporary)
    files = base / "files"
    files.mkdir()
    online = str(INTERNAL / "online-update")
    mini, mini_r = "la-marzocco-linea-mini", "la-marzocco-linea-mini-r"
    for machine in (mini, mini_r):
        stem = f"openbrewbyweight-2.9.0-hw--{machine}-UNTESTED-ota"
        (files / f"{stem}.bin").write_bytes(machine.encode())
        (files / f"{stem}.identity.json").write_text(json.dumps({
            "arch": "n16r8", "hardware": "hw-r1", "machine": f"{machine}-r1",
            "version": "2.9.0+0123456", "sizeBytes": len(machine), "imageSha256": "0" * 64}))
    changelog = base / "CHANGELOG.md"
    changelog.write_text("# Changelog\n\n## 2.9.0 — 2027-01-12\n\n- **New `thing`.** It's [here](x.md)\n"
                         "  now: look. More text.\n  - A detail.\n- **Old:** it's fine.\n- Second, plain.\n\n## 2.8.2 — x\n\n- Old\n")

    def online_update(*args):
        return subprocess.run([online, *map(str, args)], text=True, capture_output=True)

    def write_sums(directory):
        (directory / "SHA256SUMS.txt").write_text("".join(
            f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n"
            for p in sorted(directory.iterdir()) if p.suffix in (".bin", ".json")))

    made = online_update("make", files, "2.9.0", "2027-01-12", changelog)
    assert made.returncode == 0, made
    document = json.loads((files / "online-update.json").read_text())
    assert document["notes"][0].pop("body").startswith("- **New thing.** It's here now: look. More text.\n- A detail.")
    assert document["notes"] == [{"title": "New thing", "text": "It's here now: look."},
                                 {"title": "Old", "text": "it's fine."},
                                 {"title": "", "text": "Second, plain."}], document["notes"]
    assert [(b["machine"], b["untested"]) for b in document["builds"]] == [
        (f"{mini}-r1", True), (f"{mini_r}-r1", True)], document["builds"]
    # The first note carries the whole entry, whatever it's made of. Older versions ignore
    # that field and list the notes, eight at most.
    notes_of = runpy.run_path(str(online), run_name="packager")["changelog_notes"]
    entry = "## 2.9.0 — x\n\nHello\n**you**.\n\n### More\n{}\nAlso:\n\n1. One\n\n- Last.\n\nBye.\n\n## 2.8.0 — x\n\n- Old.\n"
    item = "- **Item {}.** You see it.\n  [Not](x) this.\n  - Nor this.\n"
    notes, rest = notes_of(entry.format(item.format(0)), "2.9.0")
    assert not rest, rest
    assert notes[0].pop("body").split("\n") == [
        "Hello **you**.", "### More", "- **Item 0.** You see it. Not this.", "- Nor this.",
        "Also:", "1. One", "- Last.", "Bye."], notes
    assert notes == [{"title": "Item 0", "text": "You see it."}, {"title": "", "text": "Last."}], notes
    # No structure is taken for granted: only text, other bullets, numbers and quotes.
    for text, body, first in (
            ("Just\na note. For you.\n\nBye.", "Just a note. For you.\nBye.", "Just a note."),
            ("Hi.\n* **A.** One.\n+ B\n\nMid.\n\n1. C\n2. D\n> E", "Hi.\n- **A.** One.\n- B\nMid.\n1. C\n2. D\n> E", "One.")):
        notes, _ = notes_of(f"## 2.9.0 — x\n\n{text}\n\n## 2.8.0 — x\n", "2.9.0")
        assert (notes[0]["body"], notes[0]["text"]) == (body, first), notes
    # What doesn't fit goes on in `more`, by whole lines, and the file says when it's cut.
    def size(value):
        return len(json.dumps(value, ensure_ascii=False, separators=(",", ":")).encode())
    for items, text, too_long in ((40, "ñ", False), (400, "ñ", False), (1500, "ñ", True),
                                  (20, "🎭" * 200, True), (9, '"' * 200, False), (2, "word " * 5000, True)):
        big = "".join(f"- **{text[:80]} {i}.** {text}\n" for i in range(items))
        notes, rest = notes_of(entry.format(big), "2.9.0")
        assert len(notes) <= 8 and size(notes) <= 4032, (items, size(notes))
        assert notes[0]["body"].endswith("There's more in the full list.") == bool(rest)
        changelog.write_text(entry.format(big))
        for name in ("SHA256SUMS.txt", "online-update.json"):
            (files / name).unlink(missing_ok=True)
        assert online_update("make", files, "2.9.0", "2027-01-12", changelog).returncode == 0, items
        large = json.loads((files / "online-update.json").read_text())
        assert (files / "online-update.json").stat().st_size <= 12288 and len(large["builds"]) == 2
        shown = notes[0]["body"].split("\n")[:-1] + large["more"].split("\n") if rest else notes[0]["body"].split("\n")
        cut = shown[-1] == "There's more in the full list."
        assert cut == too_long and (cut or shown[-1] == "Bye."), (items, shown[-2:])
    assert all(b["sha256"] == hashlib.sha256((files / b["file"]).read_bytes()).hexdigest()
               for b in document["builds"])
    write_sums(files)
    commit = "0123456789"
    assert online_update("check", files, "2.9.0", commit, mini, mini_r).returncode == 0
    for args, message in (((("2.9.0", "ffff"), (mini, mini_r)), "not this commit"),
                          ((("2.9.0", commit), (mini,)), "packaged machines are")):
        refused = online_update("check", files, *args[0], *args[1])
        assert refused.returncode != 0 and message in refused.stderr, refused
    image = next(files.glob("*mini-r*.bin"))
    original = image.read_bytes()
    image.write_bytes(b"changed")
    refused = online_update("check", files, "2.9.0", commit, mini, mini_r)
    assert refused.returncode != 0 and "changed after" in refused.stderr, refused
    image.write_bytes(original)

    # The fake GitHub answers from a file and records what it's asked to change.
    warning = "\n> [!WARNING]\n> **UNTESTED: La Marzocco Linea Mini, La Marzocco Linea Mini R.** The files\n> x.\n"
    (base / "bin").mkdir()
    fake = base / "bin/gh"
    fake.write_text("""#!/usr/bin/env bash
set -euo pipefail
if [[ -f "$FAKE/fail" && "$*" == *"$(cat "$FAKE/fail")"* ]]; then
  rm "$FAKE/fail"
  exit 1
fi
case "$1 $2" in
  "release view") jq -ce --arg t "$3" '.[$t]' "$FAKE/state.json" ;;
  "release list") jq -r 'to_entries[] | select(.value.isPrerelease | not) | .key' "$FAKE/state.json" ;;
  "release download")
    while [[ $# -gt 0 ]]; do
      case "$1" in --dir) dir="$2" ;; --pattern) cp "$FAKE/files/$2" "$dir/" ;; esac
      shift
    done ;;
  "release upload") echo "$*" | sed -E 's#/[^ ]*/##g' >>"$FAKE/log"; cp "${@:7}" "$FAKE/files/" ;;
  "api -X")
    [[ "$3" == PATCH && -n "$4" ]] || exit 1
    echo "$*" >>"$FAKE/log"
    jq --arg url "$4" --arg name "${6#name=}" \
      '(.[].assets[] | select(.apiUrl == $url)).name = $name' "$FAKE/state.json" >"$FAKE/next"
    mv "$FAKE/next" "$FAKE/state.json" ;;
  *)
    echo "$*" | sed -E 's#/tmp[^ ]*/|/var[^ ]*/##g' >>"$FAKE/log"
    [[ "$*" != *"--notes-file -"* ]] || cat >"$FAKE/notes" ;;
esac
""")
    fake.chmod(0o755)
    fake_git = base / "bin/git"
    fake_git.write_text(f"""#!/usr/bin/env bash
case "$1" in
  fetch) ;;
  push) echo "git $*" >>"$FAKE/log" ;;
  *) exec "{shutil.which('git')}" -c user.name=t -c user.email=t@t "$@" ;;
esac
""")
    fake_git.chmod(0o755)
    repo = base / "repo"
    subprocess.run(["git", "init", "-q", "-b", "main", repo], check=True)
    for path in ("scripts/internal/release", "scripts/internal/online-update", "scripts/check_changelog.py",
                 "scripts/openbrewbyweight_idf.sh", f"config/machines/{mini}.json"):
        (repo / path).parent.mkdir(parents=True, exist_ok=True)
        (repo / path).symlink_to(ROOT / path)
    # The script finds its own folder, so it must be a real file here.
    (repo / "scripts/internal/release").unlink()
    (repo / "scripts/internal/release").write_text(release_text)
    (repo / "scripts/internal/release").chmod(0o755)
    git = ["git", "-C", str(repo), "-c", "user.name=t", "-c", "user.email=t@t"]
    (repo / "VERSION").write_text("2.9.0\n")
    entry = "# Changelog\n\n## 2.9.0 — 2027-01-12\n" + welcoming
    (repo / "CHANGELOG.md").write_text(entry)
    (repo / ".gitignore").write_text("artifacts/\n")
    subprocess.run([*git, "add", "-A"], check=True)
    subprocess.run([*git, "commit", "-q", "-m", "x"], check=True)
    subprocess.run([*git, "remote", "add", "origin", "https://github.com/o/r.git"], check=True)
    subprocess.run([*git, "update-ref", "refs/remotes/origin/main", "HEAD"], check=True)
    subprocess.run([*git, "branch", "-q", "--set-upstream-to=origin/main"], check=True)

    def release(*args, tested=mini):
        (base / "log").write_text("")
        done = subprocess.run([str(repo / "scripts/internal/release"), *args], text=True,
                              capture_output=True, env={
                                  **os.environ, "PATH": f"{base / 'bin'}:{os.environ['PATH']}",
                                  "FAKE": str(base), "OPENBREWBYWEIGHT_TESTED_MACHINES": tested})
        return done, (base / "log").read_text().splitlines()

    def published(beta, offered=True):
        assets = [{"name": p.name, "apiUrl": f"api/{i}"} for i, p in enumerate(sorted(files.iterdir()))
                  if offered or p.name != "online-update.json"]
        return {"isPrerelease": beta, "assets": assets, "body": "Notes\n" + warning}

    def state(**tags):
        (base / "state.json").write_text(json.dumps(
            {f"v{tag[1:].replace('_', '.')}": value for tag, value in tags.items()}))

    state(v2_10_0=published(True), v2_9_0=published(False), v2_8_2=published(False, False))
    done, log = release("--promote", "2.10.0")
    assert done.returncode == 0 and not log and "Nothing changed" in done.stdout, (done, log)
    done, log = release("--promote", "2.10.0", "--confirm")
    assert log == ["release edit v2.10.0 -R o/r --prerelease=false --latest"], (done, log)
    # A finished or withdrawn version, and one older than the finished one.
    assert release("--promote", "2.9.0", "--confirm")[0].returncode == 1
    state(v2_10_0=published(True, False), v2_9_0=published(False))
    assert release("--promote", "2.10.0", "--confirm")[0].returncode == 1
    state(v2_10_0=published(False), v2_9_0=published(True))
    done, log = release("--promote", "2.9.0", "--confirm")
    assert done.returncode == 1 and not log and "older than" in done.stderr, (done, log)

    # Withdrawing a beta only stops offering it; a finished one gives way too.
    state(v2_10_0=published(True), v2_9_0=published(False))
    done, log = release("--withdraw", "2.10.0", "--confirm")
    assert log == ["release delete-asset v2.10.0 online-update.json -R o/r --yes",
                   "release edit v2.10.0 -R o/r --notes-file -"], (done, log)
    assert "**Withdrawn.**" in (base / "notes").read_text()
    state(v2_10_0=published(False), v2_9_0=published(False), v2_8_2=published(False, False))
    done, log = release("--withdraw", "2.10.0", "--confirm")
    assert log[1:3] == ["release edit v2.9.0 -R o/r --latest",
                        "release edit v2.10.0 -R o/r --prerelease"], (done, log)
    # The only finished version has none to give way to, and says so.
    state(v2_10_0=published(True), v2_9_0=published(False))
    done, log = release("--withdraw", "2.9.0", "--confirm")
    assert done.returncode == 1 and not log and "no earlier finished" in done.stderr, (done, log)

    # Publishing sends the packaged files, and goes on after stopping halfway.
    head = subprocess.run([*git, "rev-parse", "HEAD"], check=True, text=True,
                          capture_output=True).stdout.strip()
    package = repo / "artifacts/release/v2.9.0"
    shutil.copytree(files, package)
    for path in package.glob("*.identity.json"):
        path.write_text(path.read_text().replace("2.9.0+0123456", f"2.9.0+{head[:7]}"))
    assert online_update("make", package, "2.9.0", "2027-01-12", changelog).returncode == 0
    write_sums(package)
    (package / "notes.md").write_text("Notes\n")
    publish = ("--machine", mini, "--machine", mini_r, "--tested", "--confirm")
    state(v2_8_2=published(False, False))
    # Nothing leaves before the owner says it's tested and that very file has started
    # on a controller: another build of the same version doesn't count.
    installed = package.with_name("v2.9.0.installed")
    for args in (publish[:-1], (*publish[:-2], "--confirm"), (*publish[:-2], "--force"),
                 (*publish, "--force"), ("--promote", "2.9.0", "--force", "--confirm")):
        done, log = release(*args)
        assert done.returncode == 2 and not log and "--tested --confirm" in done.stderr, (done, log)
    for digest in (None, "", "0" * 64):
        if digest is not None:
            installed.write_text(digest + "\n")
        done, log = release(*publish)
        assert done.returncode == 1 and not log and "nobody has installed" in done.stderr, (done, log)
    # --force only skips that: the files must still be whole and unchanged.
    forced = (*publish[:-2], "--force", "--confirm")
    image = next(package.glob("*-ota.bin"))
    original = image.read_bytes()
    image.write_bytes(b"changed")
    done, log = release(*forced)
    assert done.returncode != 0 and not log and "changed after" in done.stderr, (done, log)
    image.write_bytes(original)
    (base / "fail").write_text("release create")
    done, log = release(*forced)
    assert log == ["git push -q origin refs/tags/v2.9.0"], (done, log)
    installed.write_text(hashlib.sha256(next(package.glob("*-ota.bin")).read_bytes()).hexdigest() + "\n")
    (base / "fail").write_text("release create")
    done, log = release(*publish)
    assert done.returncode != 0 and log == ["git push -q origin refs/tags/v2.9.0"], (done, log)
    done, log = release(*publish)
    assert done.returncode == 0 and log[0] == "git push -q origin refs/tags/v2.9.0", (done, log)
    assert log[1].startswith("release create v2.9.0 -R o/r --verify-tag --prerelease"), log
    assert all(p.name in log[1] for p in package.iterdir()), log
    state(v2_9_0=published(True))
    done, log = release(*publish)
    assert done.returncode == 1 and not log and "already exists" in done.stderr, (done, log)
    state(v2_8_2=published(False, False))
    subprocess.run([*git, "tag", "-f", "v2.9.0", "HEAD^{tree}"], check=True, capture_output=True)
    done, log = release(*publish)
    assert done.returncode == 1 and not log and "already exists" in done.stderr, (done, log)

    # A changed partition table or bootloader isn't packaged until the board says so with
    # another revision. Packaging itself stops at ESP-IDF, which isn't here.
    subprocess.run([*git, "tag", "-d", "v2.9.0"], check=True, capture_output=True)
    (repo / "scripts/openbrewbyweight_idf.sh").unlink()
    (repo / "scripts/openbrewbyweight_idf.sh").write_text(
        "obbw_idf_source() { echo 'would build' >&2; exit 3; }\n")
    layout = {"idf/partitions-n16r8.csv": "app0\n", "idf/sdkconfig.defaults": "CONFIG_BOOTLOADER_X=y\n",
              "idf/sdkconfig.defaults.n16r8": "CONFIG_OTHER=1\n",
              "config/hardware/relay.json": '{"compatibility_revision": 1}'}

    def packaged(message, tag=None, **changes):
        for path, text in {**layout, **changes}.items():
            (repo / path).parent.mkdir(parents=True, exist_ok=True)
            (repo / path).write_text(text)
        subprocess.run([*git, "add", "-A"], check=True)
        subprocess.run([*git, "commit", "-q", "--allow-empty", "-m", "x"], check=True)
        subprocess.run([*git, "update-ref", "refs/remotes/origin/main", "HEAD"], check=True)
        if tag:
            subprocess.run([*git, "tag", "-f", tag], check=True, capture_output=True)
        done, log = release("--machine", mini)
        assert done.returncode != 0 and not log and message in done.stderr, (changes, done)

    packaged("would build", tag="v2.8.2")
    packaged("needs an opening", **{"CHANGELOG.md": "## 2.9.0 — x\n\n- **For you.** Yours.\n"})
    packaged("CHANGELOG.md 2.9.0: has no entry", **{"CHANGELOG.md": "# Changelog\n"})
    (repo / "CHANGELOG.md").write_text(entry)
    packaged("would build", **{"idf/sdkconfig.defaults.n16r8": "CONFIG_OTHER=2\n"})
    raised = {"config/hardware/relay.json": '{"compatibility_revision": 2}'}
    for change in ({"idf/partitions-n16r8.csv": "app0 bigger\n"},
                   {"idf/sdkconfig.defaults": "CONFIG_BOOTLOADER_X=n\n"}):
        packaged("raise compatibility_revision in config/hardware/relay.json", **change)
        packaged("would build", **change, **raised)
    # Any published version counts, not only the first: a board that came later, and a
    # second change. A comment, or a fix for the version before the change, stays free.
    bigger = {"idf/partitions-n16r8.csv": "app0 bigger\n"}
    biggest = {"idf/partitions-n16r8.csv": "app0 biggest\n"}
    new, new_raised = ({"config/hardware/new.json": '{"compatibility_revision": %d}' % n} for n in (1, 2))
    packaged("would build", **bigger, **raised, **new)
    packaged("would build", tag="v2.8.3", **new)
    packaged("raise compatibility_revision in config/hardware/new.json", **bigger, **raised, **new)
    packaged("would build", tag="v2.8.4", **bigger, **raised, **new_raised)
    packaged("raise compatibility_revision in config/hardware/relay.json", **biggest, **raised,
             **{"config/hardware/new.json": '{"compatibility_revision": 3}'})
    packaged("would build", **{"idf/partitions-n16r8.csv": "# note\napp0\n"}, **new)

    # The Linea Mini loses the mark; the Mini R, whose name starts the same, keeps it.
    unmarked_files = {p.name: p.read_bytes() for p in files.iterdir()}
    state(v2_9_0=published(True))
    assert release("--mark-tested", mini, "--of", "2.9.0", "--confirm", tested="other")[0].returncode == 1
    done, log = release("--mark-tested", mini, "--of", "2.9.0", "--confirm")
    assert done.returncode == 0, done
    renamed = [line.split("name=")[1].split()[0] for line in log if "PATCH" in line]
    assert renamed == [f"openbrewbyweight-2.9.0-hw--{mini}-ota{end}" for end in (".bin", ".identity.json")], log
    after = json.loads((files / "online-update.json").read_text())
    assert {b["machine"]: (b["untested"], "UNTESTED" in b["file"]) for b in after["builds"]} == {
        f"{mini}-r1": (False, False), f"{mini_r}-r1": (True, True)}, after
    assert {b["sha256"] for b in after["builds"]} == {b["sha256"] for b in document["builds"]}
    marked = {p.name: p.read_bytes() for p in files.iterdir() if p.suffix not in (".bin",)}
    # Wherever it stops, running it again finishes the same change.
    for step in ("identity.json --silent", "/online-update.json", "--notes-file", "/SHA256SUMS.txt"):
        for name, data in unmarked_files.items():
            (files / name).write_bytes(data)
        state(v2_9_0=published(True))
        (base / "fail").write_text(step)
        assert release("--mark-tested", mini, "--of", "2.9.0", "--confirm")[0].returncode != 0, step
        assert not (base / "fail").exists(), step
        done, log = release("--mark-tested", mini, "--of", "2.9.0", "--confirm")
        assert done.returncode == 0, (step, done)
        assert {p.name: p.read_bytes() for p in files.iterdir() if p.suffix not in (".bin",)} == marked, step
        names = {a["name"] for a in json.loads((base / "state.json").read_text())["v2.9.0"]["assets"]}
        assert {b["file"] for b in after["builds"]} <= names, (step, names)

# Parallel-agent hardening: gates must name changed paths outside an explicit
# scope instead of silently classifying only what was passed.
assert dev_module["uncovered_changes"]([]) == []
assert dev_module["uncovered_changes"](["."]) == []
assert (dev_module["uncovered_changes"](["./scripts/dev"])
        == dev_module["uncovered_changes"](["scripts/dev"]))

# Compact-mode failure hint: a failed gate must summarize the failing check
# and the likeliest cause instead of making the reader dig through the tail.
failed_line = dev_module["failed_check_line"]
# In lane mode the hint stays in the failed step's own block.
lane_hint = failed_line(
    [{"name": "test-normal", "status": "failed"}],
    ["==> test-normal: ctest", "\t46 - corridor_host_test (Failed)                       host",
     "==> idf-pair: build", "[767/1595] Building C object mbedtls/library/error.c.obj"],
    "failed")
assert "corridor_host_test" in lane_hint and "error.c.obj" not in lane_hint, lane_hint
hint = failed_line([{"name": "build-normal", "status": "failed"}],
                   ["==> build-normal: cmake --build build-host",
                    "src/X.h:37:15: error: something broke"], "failed")
assert hint == ("failed check: build-normal — src/X.h:37:15: error: "
                "something broke"), hint
assert "cmake: MISSING" in failed_line(
    [{"name": "doctor", "status": "failed"}], ["cmake: MISSING"],
    "missing_dependency")

# Build serialization: build-idf must re-exec through with-flock holding its
# tree's lock, CMake configures take turns per checkout, the Web contracts hold
# their own header lock, and the helper must be the portable fcntl holder.
with_flock = INTERNAL / "with-flock"
assert with_flock.is_file() and with_flock.stat().st_mode & 0o111
assert "fcntl.flock" in with_flock.read_text()
assert "set_inheritable" in with_flock.read_text(), (
    "PEP 446 close-on-exec would release the lock before the build starts")
assert "OBBW_BUILD_LOCKED" in internal_build and "with-flock" in internal_build
assert '"$OBBW_IDF_BUILD_ROOT/.locks/$OPENBREWBYWEIGHT_VARIANT.lock"' in internal_build
assert "file(LOCK" in (ROOT / "idf/CMakeLists.txt").read_text()
assert '--output "$OPENBREWBYWEIGHT_GENERATED_DIR/OpenBrewByWeightWebAssetsGzip.h"' \
    in internal_build, "each IDF tree must generate its own Web UI header"
assert dev_module["WEB_CONTRACTS_STEP"][1][:3] == [
    "python3", "scripts/internal/with-flock", "build-idf/.locks/web-ui-header.lock"]

# Serialization actually blocks: a held lock must delay a second holder.
import time as _time
with tempfile.TemporaryDirectory(prefix="openbrewbyweight-flock-probe-") as flock_dir:
    lock_path = Path(flock_dir) / "probe.lock"
    first = subprocess.Popen(
        [sys.executable, str(with_flock), str(lock_path), "sleep", "2"])
    _time.sleep(0.5)
    started = _time.monotonic()
    second = subprocess.run(
        [sys.executable, str(with_flock), str(lock_path), "true"])
    elapsed = _time.monotonic() - started
    first.wait()
    assert first.returncode == 0 and second.returncode == 0
    assert elapsed >= 1.0, f"lock did not serialize (waited {elapsed:.2f}s)"


@contextmanager
def idf_doctor_fixture(with_install: bool, with_venv: bool):
    """Create a sandbox HOME with an optional ESP-IDF checkout and python_env."""
    with tempfile.TemporaryDirectory(prefix="openbrewbyweight-doctor-idf-") as temporary:
        root = Path(temporary)
        fallback = root / "esp/esp-idf-v6.1.1"
        installed_env = root / ".espressif/python_env/idf6.1_py3.14_env"
        missing_env = root / ".espressif/python_env/idf6.1_py3.11_env"
        if with_install:
            (fallback / "components/esp_common/include").mkdir(parents=True)
            (fallback / "export.sh").write_text("#!/bin/sh\n")
            (fallback / "components/esp_common/include/esp_idf_version.h").write_text(
                "#define ESP_IDF_VERSION_MAJOR 6\n"
                "#define ESP_IDF_VERSION_MINOR 1\n")
        if with_venv:
            (installed_env / "bin").mkdir(parents=True, exist_ok=True)
            (installed_env / "bin/python").write_text("#!/bin/sh\nexit 0\n")
            (installed_env / "bin/python").chmod(0o755)
            (installed_env / "idf_version.txt").write_text("6.1")
        missing_env.mkdir(parents=True, exist_ok=True)
        yield root, fallback, installed_env, missing_env


def idf_environment_probe(root: Path, extra_env: dict[str, str] | None = None):
    env = os.environ.copy()
    env.update(HOME=str(root), OBBW_CLI_ROOT=str(root))
    for name in ("IDF_PATH", "IDF_PYTHON_ENV_PATH", "ESP_PYTHON",
                 "ESP_IDF_VERSION", "IDF_DEACTIVATE_FILE_PATH"):
        env.pop(name, None)
    env.update(extra_env or {})
    command = (
        f'source "{ROOT / "scripts/openbrewbyweight_board.sh"}"; '
        f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; '
        f'source "{ROOT / "scripts/openbrewbyweight_idf.sh"}"; '
        'obbw_idf_environment_report')
    return subprocess.run(["bash", "-c", command], env=env, cwd=ROOT,
                          capture_output=True, text=True)


def doctor_with_probe_stdout(probe_stdout: str) -> list[str]:
    """Render doctor output for a canned environment probe result."""
    captured = {}

    def capture(command, risk, verbosity, lines, code=0, check="contract"):
        captured.update(lines=list(lines))
        return 0

    class FakeSubprocess:
        @staticmethod
        def run(*args, **kwargs):
            return subprocess.CompletedProcess(args=[], returncode=0,
                                               stdout=probe_stdout, stderr="")

    main = dev_module["main"]
    with patch.dict(main.__globals__, {"subprocess": FakeSubprocess,
                                       "record": capture}), \
            patch.object(sys, "argv", [str(DEV), "doctor"]):
        assert main() == 0
    return captured["lines"]


for with_install, with_venv, extra, expected_idf, expected_venv, mismatched in (
        (True, True, None, True, "auto-selected installed venv", False),
        (True, True, {"IDF_PYTHON_ENV_PATH": "ACTIVE"}, True, "active environment", False),
        (True, False, None, True, "resolved by export.sh at build time", False),
        (True, True, {"IDF_PYTHON_ENV_PATH": "STALE"}, True,
         "auto-selected installed venv", True),
        (False, True, None, False, None, False)):
    with idf_doctor_fixture(with_install, with_venv) as (root, fallback,
                                                         installed_env,
                                                         missing_env):
        extra_env = {name: (str(installed_env) if value == "ACTIVE" else
                            str(missing_env) if value == "STALE" else value)
                     for name, value in (extra or {}).items()}
        probe = idf_environment_probe(root, extra_env)
        assert (probe.returncode == 0) == expected_idf, probe.stderr
        lines = doctor_with_probe_stdout(probe.stdout)
        if expected_idf:
            assert any(line == f"ESP-IDF: {fallback}" +
                       (" (venv mismatch)" if mismatched else "")
                       for line in lines), lines
            assert any(expected_venv in line and
                       line.startswith("IDF Python environment: ")
                       for line in lines), lines
            assert any("venv mismatch" in line for line in lines) == mismatched, lines
        else:
            assert "ESP-IDF: not found; install 6.1.x per docs/BUILD.md" in lines, lines

live_doctor = run("doctor")
assert live_doctor.returncode == 0 and "ESP-IDF:" in live_doctor.stdout, \
    live_doctor.stderr

for script in (ROOT / "scripts").rglob("*"):
    if not script.is_file() or script.suffix == ".js":
        continue
    first = script.read_text(errors="replace").splitlines()[0]
    if first.startswith("#!") and "sh" in first:
        checked = subprocess.run(["bash", "-n", str(script)], capture_output=True)
        assert checked.returncode == 0, f"shell syntax: {script.name}"


def partition_rows(name: str) -> dict[str, tuple[int, int]]:
    with (ROOT / "idf" / name).open(newline="") as handle:
        rows = {}
        for row in csv.reader(line for line in handle if not line.startswith("#")):
            if not row:
                continue
            rows[row[0].strip()] = (int(row[3].strip(), 0),
                                    int(row[4].strip(), 0))
        return rows


partition_contracts = {
    "partitions-n16r8.csv": {
        "flash": 0x1000000,
        "rows": {"nvs": (0x9000, 0x65000), "otadata": (0x6E000, 0x2000),
                 "app0": (0x70000, 0x380000), "app1": (0x3F0000, 0x380000),
                 "history": (0x770000, 0x8000),
                 "scaleprof": (0x778000, 0x41000),
                 "auditlog": (0x7B9000, 0x10000),
                 "shotlog": (0x7C9000, 0xFC000),
                 "shotcurve": (0x8C5000, 0x3EC000),
                 "reserved": (0xCB1000, 0x14F000),
                 "coredump": (0xE00000, 0xA0000),
                 "crashhist": (0xEA0000, 0x160000)},
    },
}
for filename, contract in partition_contracts.items():
    rows = partition_rows(filename)
    text = (ROOT / "idf" / filename).read_text()
    assert rows == contract["rows"], (filename, rows)
    assert "shotcurve,data, 0x40" in text, "dedicated curve subtype changed"
    assert "scaleprof,data, 0x40" in text, "dedicated scale-profile subtype changed"
    ordered = sorted(rows.items(), key=lambda item: item[1][0])
    for (_, (offset, size)), (_, (next_offset, _)) in zip(ordered, ordered[1:]):
        assert offset + size == next_offset, f"partition gap or overlap in {filename}"
    last_offset, last_size = ordered[-1][1]
    assert last_offset + last_size == contract["flash"]
    assert rows["shotcurve"][1] == 4016 * 1024, "shot-curve partition changed"
    assert rows["shotlog"][1] == 1008 * 1024, "shot-log partition changed"
    assert rows["history"][1] == 32 * 1024, "activation-history partition changed"
    assert rows["scaleprof"][1] == 0x41000, "scale-profile partition changed"

flash_idf = (INTERNAL / "flash-idf").read_text()
for required in ("read-flash 0x8000 0x1000", "installed_layout=blank",
                 'current_csv="$IDF_PROJECT/partitions-$OPENBREWBYWEIGHT_ARCH.csv"',
                 "erase-flash",
                 '"$installed_app0_offset" "$image"'):
    assert required in flash_idf, f"flash-idf erase-all contract missing: {required}"
assert '0x10000 "$image"' not in flash_idf, \
    "external app offset must be dynamic"
parsed_erase = subprocess.run(
    ["bash", "-c",
     f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; '
     'obbw_cli_parse --erase-all; test "$OBBW_CLI_ERASE_ALL" = 1'],
    cwd=ROOT, capture_output=True, text=True)
assert parsed_erase.returncode == 0, parsed_erase.stderr
for controls, expected in (((), "0|0|"), (("--yes",), "1|0|--yes"),
                           (("--override",), "0|0|--override"),
                           (("--wait-for-confirmation",),
                            "0|1|--wait-for-confirmation"),
                           (("--yes", "--wait-for-confirmation"),
                            "1|1|--yes --wait-for-confirmation")):
    parsed_ota_controls = subprocess.run(
        ["bash", "-c", 'source "$1"; shift; obbw_cli_parse "$@"; '
         'obbw_cli_flags_for yes wait_for_confirmation override; '
         'printf "%s|%s|%s" "$OBBW_CLI_YES" "$OBBW_CLI_WAIT_FOR_CONFIRMATION" '
         '"${OBBW_CLI_FORWARD[*]}"', "ota-controls",
         str(ROOT / "scripts/openbrewbyweight_cli.sh"), *controls],
        cwd=ROOT, capture_output=True, text=True)
    assert parsed_ota_controls.returncode == 0 and \
        parsed_ota_controls.stdout == expected
removed_force = subprocess.run(
    ["bash", "-c",
     f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; obbw_cli_parse --force'],
    cwd=ROOT, capture_output=True, text=True)
assert removed_force.returncode == 2 and "--wait-for-confirmation" in \
    removed_force.stderr
profile_cli = subprocess.run(
    ["bash", "-c",
     f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; '
     'obbw_cli_parse --hardware esp32-s3-relay-x1-speaker '
     '--machine rancilio-silvia-pro-x --development --flags=-DCUSTOM=1; '
     'obbw_cli_flags_for hardware_config machine_config development; '
     'printf "%s|%s|%s" "$(obbw_get hardware_config)" '
     '"$(obbw_get machine_config)" "${OBBW_CLI_FORWARD[*]}"'],
    cwd=ROOT, capture_output=True, text=True)
assert profile_cli.returncode == 0, profile_cli.stderr
assert profile_cli.stdout == (
    "esp32-s3-relay-x1-speaker|rancilio-silvia-pro-x|"
    "--hardware esp32-s3-relay-x1-speaker --machine rancilio-silvia-pro-x "
    "--development")
removed_profile_cli = subprocess.run(
    ["bash", "-c",
     f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; '
     'obbw_cli_parse --hardware-config old-hardware.json'],
    cwd=ROOT, capture_output=True, text=True)
assert removed_profile_cli.returncode == 2 and \
    "Unknown option: --hardware-config" in removed_profile_cli.stderr


def static_paths_probe(*args: str, output_dir: str | None = None,
                       build_dir: str | None = None,
                       databases: tuple[str, ...] = (),
                       empty_variants: tuple[str, ...] = ()) -> subprocess.CompletedProcess[str]:
    """Resolve the shared static-analysis path set in a sandboxed CLI root."""
    with tempfile.TemporaryDirectory(prefix="openbrewbyweight-static-paths-") as temporary:
        root = Path(temporary)
        env = os.environ.copy()
        env.update(OBBW_CLI_ROOT=str(root), OPENBREWBYWEIGHT_NONINTERACTIVE="1",
                   HOME=str(root))
        for name in ("IDF_PATH", "IDF_PYTHON_ENV_PATH"):
            env.pop(name, None)
        flags = ["--arch", "n16r8"]
        if build_dir is not None:
            flags += ["--build-dir", build_dir]
        if output_dir is not None:
            flags += ["--output-dir", output_dir]
        for database, stamp in databases:
            target = root / database
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text("[]")
            os.utime(target, (stamp, stamp))
        for variant in empty_variants:
            (root / variant).mkdir(parents=True, exist_ok=True)
        command = (
            f'source "{ROOT / "scripts/openbrewbyweight_board.sh"}"; '
            f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; '
            f'source "{ROOT / "scripts/openbrewbyweight_idf.sh"}"; '
            'obbw_cli_parse "$@" || exit $?; '
            'OPENBREWBYWEIGHT_ARCH="$(openbrewbyweight_resolve_board "$(obbw_get arch)")" || exit 2; '
            'obbw_idf_static_paths reports/static-tidy || exit $?; '
            'printf "build_dir=%s\\nbuild_path=%s\\noutput_dir=%s\\n" '
            '"$build_dir" "$build_path" "$output_dir"')
        return subprocess.run(["bash", "-c", command, "probe", *flags, *args],
                              env=env, cwd=ROOT, capture_output=True, text=True)


discovered = static_paths_probe(
    databases=(("build-idf/n16r8/compile_commands.json", 1000.0),))
assert discovered.returncode == 0, (discovered.returncode, discovered.stdout,
                                    discovered.stderr)
fields = dict(line.split("=", 1) for line in discovered.stdout.splitlines())
assert fields["build_dir"].endswith("build-idf/n16r8"), discovered.stdout
assert fields["build_path"].endswith("build-idf/n16r8"), discovered.stdout

newer = static_paths_probe(
    databases=(("build-idf/older--pair/compile_commands.json", 1000.0),
               ("build-idf/newer--pair/compile_commands.json", 2000.0)))
fields = dict(line.split("=", 1) for line in newer.stdout.splitlines())
assert newer.returncode == 0 and \
    fields["build_dir"].endswith("build-idf/newer--pair"), newer.stdout
spaced = static_paths_probe(
    databases=(("build-idf/my variant--pair/compile_commands.json", 3000.0),))
fields = dict(line.split("=", 1) for line in spaced.stdout.splitlines())
assert spaced.returncode == 0 and \
    fields["build_dir"].endswith("build-idf/my variant--pair"), spaced.stdout
ignored_empty = static_paths_probe(
    databases=(("build-idf/older--pair/compile_commands.json", 1000.0),),
    empty_variants=("build-idf/empty--pair",))
fields = dict(line.split("=", 1) for line in ignored_empty.stdout.splitlines())
assert ignored_empty.returncode == 0 and \
    fields["build_dir"].endswith("build-idf/older--pair"), ignored_empty.stdout
explicit = static_paths_probe(
    build_dir="build-idf/older--pair", output_dir="reports/custom",
    databases=(("build-idf/older--pair/compile_commands.json", 1000.0),
               ("build-idf/newer--pair/compile_commands.json", 2000.0)))
assert explicit.returncode == 0, (explicit.returncode, explicit.stdout, explicit.stderr)
fields = dict(line.split("=", 1) for line in explicit.stdout.splitlines())
assert fields["build_dir"] == "build-idf/older--pair", explicit.stdout
assert fields["build_path"].endswith("build-idf/older--pair"), explicit.stdout
assert fields["output_dir"] == "reports/custom", explicit.stdout

missing = static_paths_probe()
assert missing.returncode == 1, (missing.returncode, missing.stdout, missing.stderr)
assert "build-idf/n16r8/compile_commands.json does not exist." in missing.stderr, \
    missing.stderr

for unsafe in ("/tmp/escape", "reports/../.."):
    rejected = static_paths_probe(output_dir=unsafe)
    assert rejected.returncode == 2, (unsafe, rejected.returncode,
                                      rejected.stdout, rejected.stderr)
    assert "relative path inside the repository" in rejected.stderr, rejected.stderr


def fake_database_sandbox() -> tuple[Path, Path, tempfile.TemporaryDirectory]:
    """Sandbox holding a fake compile database mirroring the project manifest."""
    sandbox = tempfile.TemporaryDirectory(prefix="openbrewbyweight-static-idf-")
    root = Path(sandbox.name)
    build = root / "build-idf" / "n16r8"
    (build / "generated").mkdir(parents=True)
    (build / "generated" / "build-profile.json").write_text(
        '{"machine_integration": "none"}\n')
    # The real audit enumerates the manifest for the integration the
    # build profile selects; mirror that selection for "none".
    expected = []
    for raw in (ROOT / "scripts/project-translation-units.txt").read_text().splitlines():
        entry = raw.strip()
        if not entry or entry.startswith("#"):
            continue
        relative, separator, selector = entry.partition("|")
        if separator and selector.strip().partition("=")[2] != "none":
            continue
        expected.append(relative.strip())
    (build / "compile_commands.json").write_text(json.dumps(
        [{"directory": str(ROOT), "file": str(ROOT / relative),
          "arguments": ["cc", relative]} for relative in expected]))
    tools = root / "tools"
    tools.mkdir()
    return root, tools, sandbox


def static_idf_run(*extra: str, env_extra: dict[str, str] | None = None,
                   deps: str = "") -> tuple[subprocess.CompletedProcess[str], Path,
                                            tempfile.TemporaryDirectory]:
    """Run static-idf end to end over a sandboxed fake compile database."""
    root, tools, sandbox = fake_database_sandbox()
    stub = tools / "cppcheck"
    stub.write_text("#!/bin/sh\nif [ \"$1\" = --version ]; then\n"
                    "  printf 'Cppcheck 9.9.9-stub\\n'\nelse\n"
                    "  printf 'cppcheck-stub %s\\n' \"$*\"\nfi\n")
    stub.chmod(0o755)
    (tools / "deps.txt").write_text(deps)
    (tools / "ninja").write_text(f"#!/bin/sh\ncat {tools / 'deps.txt'}\n")
    (tools / "ninja").chmod(0o755)
    env = os.environ.copy()
    env.update(OBBW_CLI_ROOT=str(root), OPENBREWBYWEIGHT_NONINTERACTIVE="1",
               PATH=f"{tools}:{os.environ['PATH']}", **(env_extra or {}))
    result = subprocess.run(
        ["bash", str(ROOT / "scripts/static-idf"), "--arch", "n16r8",
         "--build-dir", str(root / "build-idf" / "n16r8"), *extra],
        cwd=ROOT, env=env, capture_output=True, text=True)
    return result, root / "reports" / "static-idf-golden", sandbox


static_idf_result, static_idf_report, static_idf_sandbox = static_idf_run(
    "--output-dir", "reports/static-idf-golden")
try:
    assert static_idf_result.returncode == 0, (
        static_idf_result.returncode, static_idf_result.stdout,
        static_idf_result.stderr)
    assert re.search(r"translation-unit coverage: (\d+)/\1 production C\+\+ "
                     "files for integration=none", static_idf_result.stdout), \
        static_idf_result.stdout
    assert "Reports saved under reports/static-idf-golden/" in static_idf_result.stdout
    static_idf_output = (static_idf_report / "cppcheck.txt").read_text()
    assert "cppcheck-stub" in static_idf_output and "--inconclusive" in static_idf_output
    assert "--enable=warning,performance,portability,style" in static_idf_output
    static_idf_readme = (static_idf_report / "README.txt").read_text()
    assert "Cppcheck exit status: 0" in static_idf_readme
    assert "Build database: " in static_idf_readme
finally:
    static_idf_sandbox.cleanup()

# Risk gates check only the warning category over the units a change reaches
# through ninja dependencies; configuration changes reach every unit.
def static_idf_risk(changed: str) -> tuple[subprocess.CompletedProcess[str], list[str], str]:
    units = [path for path in (ROOT / "scripts/project-translation-units.txt").read_text()
             .splitlines() if path.strip() and not path.startswith("#")][:2]
    first, second = (str(ROOT / unit.partition("|")[0].strip()) for unit in units)
    deps = (f"a.obj: #deps 2, deps mtime 1 (VALID)\n    {first}\n    {ROOT}/src/Shared.h\n\n"
            f"b.obj: #deps 1, deps mtime 1 (VALID)\n    {second}\n\n")
    result, report, sandbox = static_idf_run(
        "--output-dir", "reports/static-idf-golden", deps=deps,
        env_extra={"OPENBREWBYWEIGHT_CPPCHECK_RISK": "1",
                   "OPENBREWBYWEIGHT_CPPCHECK_CHANGED": changed})
    try:
        database = report / "compile_commands.json"
        files = [entry["file"] for entry in json.loads(database.read_text())] \
            if database.exists() else []
        return result, files, (report / "cppcheck.txt").read_text()
    finally:
        sandbox.cleanup()


risk_result, risk_files, risk_output = static_idf_risk("docs/README.md:src/Shared.h")
assert risk_result.returncode == 0, risk_result.stderr
assert len(risk_files) == 1 and "--enable=warning " in risk_output, (risk_files, risk_output)
assert "--inconclusive" not in risk_output, risk_output
risk_result, risk_files, risk_output = static_idf_risk("docs/README.md")
assert risk_result.returncode == 0 and "Cppcheck skipped" in risk_output, risk_output
risk_result, risk_files, risk_output = static_idf_risk("idf/CMakeLists.txt")
assert risk_result.returncode == 0 and len(risk_files) > 2, risk_files

with tempfile.TemporaryDirectory(prefix="openbrewbyweight-version-") as temporary:
    fake_git = Path(temporary) / "git"
    fake_git.write_text("#!/bin/sh\nexit 1\n")
    fake_git.chmod(0o755)
    output = Path(temporary) / "version.h"
    env = dict(os.environ, PATH=f"{temporary}:{os.environ['PATH']}")
    command = ["sh", str(ROOT / "scripts/gen_version.sh"), "n16r8", str(output)]
    assert subprocess.run(command, env=env, capture_output=True).returncode == 0
    release = (ROOT / "VERSION").read_text().strip()
    assert f'{release}+unknown' in output.read_text()
    # The board and machine names come from the profile alone: the old arguments
    # are refused, and a header that carries typed names can't compile.
    typed = subprocess.run([*command[:3], "board", "machine", str(output), "split"],
                           env=env, capture_output=True, text=True)
    assert typed.returncode == 1 and "./scripts/dev build" in typed.stderr, typed
    identity = Path(temporary) / "identity"
    identity.mkdir()
    (identity / "OpenBrewByWeightBuildProfileGenerated.h").write_text("\n".join(
        f"#define OPEN_BREW_BY_WEIGHT_{kind}_{name} {value}" for kind, name, value in (
            ("HARDWARE", "PROFILE_ID", '"board"'), ("MACHINE", "PROFILE_ID", '"mini-r"'),
            ("HARDWARE", "COMPATIBILITY_REVISION", 1),
            ("MACHINE", "COMPATIBILITY_REVISION", 12))) + "\n")
    derived = output.read_text()
    for header, compiles in (
            (derived, True),
            (derived.replace(" OPEN_BREW_BY_WEIGHT_MACHINE_COMPAT\n", ' "mini-r"\n'), False)):
        (identity / "OpenBrewByWeightVersion.h").write_text(header)
        built = subprocess.run(
            ["c++", "-std=gnu++26", "-fsyntax-only", f"-I{identity}", f"-I{ROOT / 'src'}",
             str(ROOT / "src/tests/ota_transfer_host_test.cpp")], text=True, capture_output=True)
        assert (built.returncode == 0) == compiles, built.stderr
        assert compiles or "Build with ./scripts/dev build" in built.stderr, built.stderr
    # VERSION is strict MAJOR.MINOR.PATCH; untracked files mark the build dirty.
    version_root = Path(temporary) / "repo"
    (version_root / "scripts").mkdir(parents=True)
    shutil.copy2(ROOT / "scripts/gen_version.sh", version_root / "scripts")
    version_command = ["sh", str(version_root / "scripts/gen_version.sh"), "n16r8", str(output)]
    for invalid in ("1", "1.0", "1.0.0.0", "01.0.0", "1.0.0-rc1", "v1.0.0"):
        (version_root / "VERSION").write_text(invalid + "\n")
        assert subprocess.run(version_command, env=env, capture_output=True).returncode == 1, \
            invalid
    (version_root / "VERSION").write_text("1.2.3\n")
    git = ["git", "-C", str(version_root), "-c", "user.name=t", "-c", "user.email=t@t"]
    subprocess.run([*git, "init", "-q"], check=True)
    subprocess.run([*git, "add", "."], check=True)
    subprocess.run([*git, "commit", "-qm", "v"], check=True)
    subprocess.run(version_command, check=True, capture_output=True)
    assert "1.2.3+" in output.read_text() and "-dirty" not in output.read_text()
    # Parallel preset configures run it against one header at once.
    def write_version(_: int) -> int:
        return subprocess.run(version_command, capture_output=True).returncode
    with ThreadPoolExecutor(6) as pool:
        assert not any(pool.map(write_version, range(60))), "concurrent gen_version.sh failed"
    assert not list(output.parent.glob(output.name + ".tmp*"))
    # A firmware build splits the identity into a source beside a stable header,
    # with the OTA marker text and the host header's field order unchanged.
    host_tag = output.read_text()
    assert "FW_IMAGE_TAG_STRING" in host_tag and 'constexpr char FW_VERSION[]' in host_tag
    assert "constexpr uint32_t FW_BUILD_EPOCH = 0;" in host_tag
    assert '"OPENBREWBYWEIGHT_FW_TAG_V2|arch=" FW_BOARD_ARCH_STRING "|hw="' in host_tag, host_tag
    assert "\\" not in host_tag, host_tag
    subprocess.run([*version_command, "split"], check=True, capture_output=True)
    split_source = output.with_suffix(".cpp").read_text()
    assert "1.2.3+" not in output.read_text() and "FW_IMAGE_TAG_STRING" not in output.read_text()
    assert "extern const char FW_VERSION[];" in output.read_text()
    assert "extern const uint32_t FW_BUILD_EPOCH;" in output.read_text()
    assert re.search(r"FW_BUILD_EPOCH = [1-9][0-9]*U;", split_source), split_source
    assert 'extern "C" const char OPEN_BREW_BY_WEIGHT_FW_IMAGE_TAG[];' in output.read_text()
    assert "1.2.3+" in split_source
    assert 'OPEN_BREW_BY_WEIGHT_FW_IMAGE_TAG[] = FW_IMAGE_TAG_STRING;' in split_source
    assert host_tag[host_tag.index('#define FW_IMAGE_TAG_STRING'):host_tag.index('namespace')].strip() \
        == split_source[split_source.index('#define FW_IMAGE_TAG_STRING'):
                        split_source.index('namespace')].strip()
    (version_root / "new.txt").write_text("x")
    subprocess.run(version_command, check=True, capture_output=True)
    assert '-dirty"' in output.read_text()


def iwyu_idf_run(*extra: str) -> tuple[subprocess.CompletedProcess[str], Path,
                                       tempfile.TemporaryDirectory]:
    """Run iwyu-idf end to end over a sandboxed fake compile database."""
    root, tools, sandbox = fake_database_sandbox()
    stub = tools / "include-what-you-use"
    stub.write_text(
        "#!/bin/sh\n"
        "if [ \"$1\" = \"--version\" ]; then\n"
        "  printf 'include-what-you-use 0.23-stub\\n'\n"
        "  exit 0\n"
        "fi\n"
        "printf 'iwyu-stub suggestion\\n'\n")
    stub.chmod(0o755)
    env = os.environ.copy()
    env.update(OBBW_CLI_ROOT=str(root), OPENBREWBYWEIGHT_NONINTERACTIVE="1",
               PATH=f"{tools}:{os.environ['PATH']}")
    result = subprocess.run(
        ["bash", str(ROOT / "scripts/iwyu-idf"), "--arch", "n16r8",
         "--build-dir", str(root / "build-idf" / "n16r8"), *extra],
        cwd=ROOT, env=env, capture_output=True, text=True)
    return result, root / "reports" / "iwyu-golden", sandbox


iwyu_result, iwyu_report, iwyu_sandbox = iwyu_idf_run(
    "--output-dir", "reports/iwyu-golden")
try:
    assert iwyu_result.returncode == 0, (
        iwyu_result.returncode, iwyu_result.stdout, iwyu_result.stderr)
    # The shared translation-unit audit now also gates the IWYU run.
    assert re.search(r"translation-unit coverage: (\d+)/\1 production C\+\+ "
                     "files for integration=none", iwyu_result.stdout), \
        iwyu_result.stdout
    parsed = re.search(r"Parsed (\d+) of (\d+) translation units", iwyu_result.stdout)
    assert parsed and parsed.group(1) == parsed.group(2), iwyu_result.stdout
    assert "iwyu-stub suggestion" in (iwyu_report / "iwyu.txt").read_text()
    iwyu_readme = (iwyu_report / "README.txt").read_text()
    assert "Tool: include-what-you-use 0.23-stub" in iwyu_readme
    assert "Build database: " in iwyu_readme and "Mappings: " in iwyu_readme
finally:
    iwyu_sandbox.cleanup()


def cli_probe(*args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        ["bash", "-c",
         f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; '
         'obbw_cli_parse "$@" || exit $?; obbw_cli_effective_flags',
         "probe", *args],
        cwd=ROOT, capture_output=True, text=True)


jtag_append = cli_probe("--jtag", "--flags=-DCUSTOM=1")
assert jtag_append.returncode == 0 and \
    jtag_append.stdout == "-DCUSTOM=1 -DOPEN_BREW_BY_WEIGHT_ENABLE_JTAG=1"
jtag_existing = cli_probe("--jtag", "--flags=-DOPEN_BREW_BY_WEIGHT_ENABLE_JTAG=1")
assert jtag_existing.returncode == 0 and \
    jtag_existing.stdout == "-DOPEN_BREW_BY_WEIGHT_ENABLE_JTAG=1"
jtag_with_dev = cli_probe("--jtag", "--development")
assert jtag_with_dev.returncode == 0 and jtag_with_dev.stdout == \
    "-DOPEN_BREW_BY_WEIGHT_ENABLE_JTAG=1 -DOPEN_BREW_BY_WEIGHT_DEVELOPMENT=1"


def cli_profile(*args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        ["bash", "-c",
         f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; '
         'obbw_cli_parse "$@" || exit $?; obbw_cli_flags_for development release '
         'no_auth_admin jtag; '
         'printf "%s|%s" "$(obbw_cli_effective_flags)" '
         '"${OBBW_CLI_FORWARD[*]:-}"', "probe", *args],
        cwd=ROOT, capture_output=True, text=True)


release_profile = cli_profile("--release")
assert release_profile.returncode == 0 and release_profile.stdout == "|--release"
no_profile = cli_profile()
assert no_profile.returncode == 0 and no_profile.stdout == "|", no_profile.stdout
release_jtag = cli_profile("--release", "--jtag")
assert release_jtag.returncode == 0 and \
    release_jtag.stdout == "-DOPEN_BREW_BY_WEIGHT_ENABLE_JTAG=1|--release --jtag"
admin_unlock = cli_profile("--no-auth-admin")
assert admin_unlock.returncode == 0 and \
    admin_unlock.stdout == "-DOPEN_BREW_BY_WEIGHT_DEVELOPMENT=1|--no-auth-admin"
dev_profile = cli_profile("--development")
assert dev_profile.returncode == 0 and dev_profile.stdout == (
    "-DOPEN_BREW_BY_WEIGHT_ENABLE_JTAG=1 -DOPEN_BREW_BY_WEIGHT_DEVELOPMENT=1"
    "|--development --no-auth-admin --jtag")
release_wins = cli_profile("--release", "--no-auth-admin")
assert release_wins.returncode == 0 and release_wins.stdout == (
    "-DOPEN_BREW_BY_WEIGHT_DEVELOPMENT=1|--release --no-auth-admin")
profile_conflict = cli_profile("--development", "--release")
assert profile_conflict.returncode == 2 and \
    "mutually exclusive" in profile_conflict.stderr
admin_conflict = cli_probe("--no-auth-admin", "--flags=-DOPEN_BREW_BY_WEIGHT_DEVELOPMENT=0")
assert admin_conflict.returncode == 2 and \
    "--no-auth-admin conflicts with OPEN_BREW_BY_WEIGHT_DEVELOPMENT=0" in admin_conflict.stderr

for define, switch in (("-DOPEN_BREW_BY_WEIGHT_DEVELOPMENT=1", "--no-auth-admin"),
                       ("OPEN_BREW_BY_WEIGHT_ENABLE_JTAG=1", "--jtag")):
    release_define = cli_probe(f"--flags={define}")
    assert release_define.returncode == 2 and switch in release_define.stderr, define
for define in ("-DOPEN_BREW_BY_WEIGHT_DEVELOPMENT", "-DOPEN_BREW_BY_WEIGHT_ENABLE_JTAG=2",
               "-DOPEN_BREW_BY_WEIGHT_ENABLE_REMOTE_MACHINE_CONTROL"):
    odd_value = cli_probe("--development", f"--flags={define}")
    assert odd_value.returncode == 2 and "=0 or =1" in odd_value.stderr, define
remote_define = "-DOPEN_BREW_BY_WEIGHT_ENABLE_REMOTE_MACHINE_CONTROL=1"
remote_cli_flags = cli_probe(f"--flags={remote_define}")
assert remote_cli_flags.returncode == 0 and remote_cli_flags.stdout == remote_define
remote_env = subprocess.run(
    ["bash", "-c",
     f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; '
     'obbw_cli_parse || exit $?; obbw_cli_apply_env; obbw_cli_effective_flags'],
    cwd=ROOT, env={**os.environ, "OPENBREWBYWEIGHT_FLAGS": remote_define},
    capture_output=True, text=True)
assert remote_env.returncode == 2 and "per-build opt-in" in remote_env.stderr

jtag_off_untouched = cli_probe("--flags=-DOPEN_BREW_BY_WEIGHT_ENABLE_JTAG=0")
assert jtag_off_untouched.returncode == 0 and \
    jtag_off_untouched.stdout == "-DOPEN_BREW_BY_WEIGHT_ENABLE_JTAG=0"
jtag_conflict = cli_probe("--jtag", "--flags=-DOPEN_BREW_BY_WEIGHT_ENABLE_JTAG=0")
assert jtag_conflict.returncode == 2 and \
    "conflicts with OPEN_BREW_BY_WEIGHT_ENABLE_JTAG=0" in jtag_conflict.stderr
jtag_valued = cli_probe("--jtag=1")
assert jtag_valued.returncode == 2 and "does not take a value" in jtag_valued.stderr
jtag_forward = subprocess.run(
    ["bash", "-c",
     f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; '
     'obbw_cli_parse "$@" || exit $?; obbw_cli_flags_for development jtag; '
     'printf "%s" "${OBBW_CLI_FORWARD[*]}"', "probe", "--jtag"],
    cwd=ROOT, capture_output=True, text=True)
assert jtag_forward.returncode == 0 and jtag_forward.stdout == "--jtag"


def cli_opt_level(*args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        ["bash", "-c",
         f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; '
         'obbw_cli_parse "$@" || exit $?; obbw_cli_flags_for opt_level; '
         'printf "%s" "${OBBW_CLI_FORWARD[*]:-}"', "probe", *args],
        cwd=ROOT, capture_output=True, text=True)


for level in ("--o0", "--og", "--o2", "--os"):
    forwarded = cli_opt_level(level)
    assert forwarded.returncode == 0 and forwarded.stdout == level, level
opt_none = cli_opt_level()
assert opt_none.returncode == 0 and opt_none.stdout == ""
opt_exclusive = cli_opt_level("--o2", "--os")
assert opt_exclusive.returncode == 2 and "exclusive" in opt_exclusive.stderr
opt_repeat = cli_opt_level("--o2", "--o2")
assert opt_repeat.returncode == 0 and opt_repeat.stdout == "--o2"
for level in ("--o1", "--o3", "--o1=1", "--oz", "--Ofast"):
    rejected = cli_opt_level(level)
    assert rejected.returncode == 2 and "not an ESP-IDF Kconfig" in rejected.stderr, level
opt_not_stored = subprocess.run(
    ["bash", "-c",
     f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; '
     'obbw_cli_parse "$@" || exit $?; obbw_cli_save; cat "$OBBW_CLI_STORE"',
     "probe", "--os", "--flags=-DCUSTOM=1"],
    cwd=ROOT, env={**os.environ, "OBBW_CLI_ROOT": str(Path(mkdtemp()))},
    capture_output=True, text=True)
assert opt_not_stored.returncode == 0 and \
    "opt_level" not in opt_not_stored.stdout and \
    "--os" not in opt_not_stored.stdout
with tempfile.TemporaryDirectory(prefix="openbrewbyweight-jtag-store-") as temporary:
    jtag_saved = subprocess.run(
        ["bash", "-c",
         f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; '
         'obbw_cli_parse "$@" || exit $?; obbw_cli_save; cat "$OBBW_CLI_STORE"',
         "probe", "--jtag", "--flags=-DCUSTOM=1"],
        cwd=ROOT, env={**os.environ, "OBBW_CLI_ROOT": temporary},
        capture_output=True, text=True)
    assert jtag_saved.returncode == 0 and \
        "flags=" not in jtag_saved.stdout and \
        "jtag" not in jtag_saved.stdout
development_conflict = subprocess.run(
    ["bash", "-c",
     f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; '
     'obbw_cli_parse --development --release || exit $?; obbw_cli_effective_flags'],
    cwd=ROOT, capture_output=True, text=True)
assert development_conflict.returncode == 2 and \
    "mutually exclusive" in development_conflict.stderr

with tempfile.TemporaryDirectory(prefix="openbrewbyweight-defaults-") as temporary:
    defaults_root = Path(temporary)
    store = defaults_root / ".openbrewbyweight"
    store.write_text("host=stored.local\nspeed=115200\nport=/missing/device\n")
    defaults_env = {**os.environ, "OBBW_CLI_ROOT": str(defaults_root),
                    "OPENBREWBYWEIGHT_NONINTERACTIVE": "1",
                    "OPENBREWBYWEIGHT_HOST": "environment.local",
                    "OPENBREWBYWEIGHT_DEVICE_PASSWORD": "environment-secret"}
    resolved = subprocess.run(
        ["bash", "-c",
         f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; '
         'obbw_cli_parse --host cli.local; '
         'obbw_cli_resolve "host speed password"; '
         'printf "RESULT:%s|%s|%s" "$(obbw_get host)" "$(obbw_get speed)" '
         '"$(obbw_origin password)"'],
        cwd=ROOT, env=defaults_env, capture_output=True, text=True)
    assert resolved.returncode == 0 and \
        "RESULT:cli.local|115200|env" in resolved.stdout
    saved = store.read_text()
    assert "host=cli.local" in saved and "speed=115200" in saved
    assert "\npassword=" not in saved and "environment-secret" not in saved
    stale = subprocess.run(
        ["bash", "-c",
         f'source "{ROOT / "scripts/openbrewbyweight_board.sh"}"; '
         f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; '
         'obbw_cli_resolve "port"'], cwd=ROOT, env=defaults_env,
        capture_output=True, text=True)
    assert stale.returncode == 2 and "does not exist" in stale.stderr
    detected = subprocess.run(
        ["bash", "-c",
         f'source "{ROOT / "scripts/openbrewbyweight_board.sh"}"; '
         f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; '
         'openbrewbyweight_detect_ports(){ printf "/dev/null\\n"; }; '
         'obbw_prompt_suggestion port'], cwd=ROOT, env=defaults_env,
        capture_output=True, text=True)
    assert detected.returncode == 0 and detected.stdout == "/dev/null"

missing_profiles = subprocess.run(
    [str(INTERNAL / "build-idf"), "--flags="], cwd=ROOT,
    env={**os.environ, "OPENBREWBYWEIGHT_NONINTERACTIVE": "1",
         "OPENBREWBYWEIGHT_HARDWARE": "", "OPENBREWBYWEIGHT_MACHINE": ""},
    capture_output=True, text=True)
assert missing_profiles.returncode == 2
assert "hardware_config machine_config" in missing_profiles.stderr
# An explicit --release refuses a tree with untracked files before any build work.
with tempfile.TemporaryDirectory(prefix="openbrewbyweight-release-tree-") as temporary:
    subprocess.run(["git", "init", "-q", temporary], check=True)
    (Path(temporary) / "untracked.txt").write_text("x")
    dirty_release = subprocess.run(
        [str(INTERNAL / "build-idf"), "--release", "--flags=", "--hardware", "hw",
         "--machine", "machine"], cwd=ROOT, capture_output=True, text=True,
        env={**os.environ, "OPENBREWBYWEIGHT_NONINTERACTIVE": "1", "OBBW_CLI_ROOT": temporary})
    assert dirty_release.returncode == 2 and "clean Git tree" in dirty_release.stderr, \
        dirty_release.stderr
erase_image = subprocess.run(
    [str(INTERNAL / "flash-idf"), "--erase-all", "--image", "external.bin"],
    cwd=ROOT, capture_output=True, text=True)
assert erase_image.returncode == 2 and "cannot be combined" in erase_image.stderr


def language_cli(*args: str, environment: str | None = None):
    with tempfile.TemporaryDirectory(prefix="openbrewbyweight-language-") as temporary:
        root = Path(temporary)
        (root / ".openbrewbyweight").write_text("webui_language=fr\n")
        env = os.environ.copy()
        env.update(OBBW_CLI_ROOT=str(root), OPENBREWBYWEIGHT_NONINTERACTIVE="1")
        if environment is None:
            env.pop("OPENBREWBYWEIGHT_WEBUI_LANGUAGE", None)
        else:
            env["OPENBREWBYWEIGHT_WEBUI_LANGUAGE"] = environment
        command = (
            f'source "{ROOT / "scripts/openbrewbyweight_cli.sh"}"; '
            'obbw_cli_parse "$@" || exit $?; obbw_cli_resolve "webui_language" || exit $?; '
            'obbw_cli_flags_for webui_language; '
            'printf "RESULT:%s|%s|%s\n" "$(obbw_get webui_language)" '
            '"$(obbw_origin webui_language)" "${OBBW_CLI_FORWARD[*]}"')
        result = subprocess.run(["bash", "-c", command, "probe", *args],
                                env=env, capture_output=True, text=True)
        stored = (root / ".openbrewbyweight").read_text()
        return result, stored


default_language, default_store = language_cli()
assert default_language.returncode == 0 and \
    "RESULT:every|default|--webui-language every" in default_language.stdout
assert "Defaults:" in default_language.stdout and "webui_language=" not in default_store
env_language, env_store = language_cli(environment="EN_us")
assert "RESULT:en-us|env|--webui-language en-us" in env_language.stdout
assert "webui_language=" not in env_store
flag_language, flag_store = language_cli("--webui-language=En_GB", environment="fr")
assert "RESULT:en-gb|cli|--webui-language en-gb" in flag_language.stdout
assert "webui_language=" not in flag_store
several_languages, _ = language_cli("--webui-language", "EN, es_CL")
assert "RESULT:en,es-cl|cli|--webui-language en,es-cl" in several_languages.stdout
for invalid in ("../en", "en,", "en;es", "english"):
    invalid_language, _ = language_cli("--webui-language", invalid)
    assert invalid_language.returncode == 2 and "Invalid WebUI language" in invalid_language.stderr


def validate_language_steps(args: list[str], environment: str | None = None,
                            risk: str = "R3", lanes: bool = False, verb: str = "validate"):
    captured = {}

    def capture(command, risk, steps, verbosity, manual=None, prelude=None,
                lanes=None, **options):
        assert lanes is None or steps == [s for lane in lanes for s in lane]
        captured.update(command=command, risk=risk, steps=steps, lanes=lanes, **options)
        return 0

    main = dev_module["main"]
    with patch.dict(main.__globals__, execute=capture, markdown_errors=lambda: []), \
            patch.object(sys, "argv", [str(DEV), verb,
                                       *(["--risk", risk] if verb == "validate" else []),
                                       *args]), \
            patch.dict(os.environ, {}, clear=False):
        if environment is None:
            os.environ.pop("OPENBREWBYWEIGHT_WEBUI_LANGUAGE", None)
        else:
            os.environ["OPENBREWBYWEIGHT_WEBUI_LANGUAGE"] = environment
        assert main() == 0
    validate_language_steps.captured = captured
    return captured["lanes"] if lanes else captured["steps"]


for validate_args, environment, expected in (
        (["src/web/app.js"], None, "every"),
        (["src/web/app.js"], "EN_us", "en-us"),
        (["--webui-language=FR_ca,EN", "src/web/app.js"], "en", "fr-ca,en")):
    validate_steps = validate_language_steps(validate_args, environment)
    build_steps = [argv for name, argv in validate_steps if name.startswith("idf-")]
    assert len(build_steps) == len(dev_module["BUILD_PROFILES"])
    assert all(argv.count("--webui-language") == 1 and
               argv[argv.index("--webui-language") + 1] == expected
               for argv in build_steps), build_steps
    assert all("--development" in argv and "--jtag" not in argv
               for argv in build_steps), build_steps

# R2 shares the firmware budget builds: every profile pair is compiled with
# --development so the versioned size baselines are always compared.
r2_steps = validate_language_steps(["src/web/app.js"], risk="R2")
r2_builds = [argv for name, argv in r2_steps if name.startswith("idf-")]
assert len(r2_builds) == len(dev_module["BUILD_PROFILES"]), r2_builds
assert all("--development" in argv for argv in r2_builds), r2_builds
assert all(argv[:2] == ["env", f"OPENBREWBYWEIGHT_IDF_BUILD_ROOT={ROOT}/build-gate"]
           for argv in r2_builds), r2_builds
# Gates never touch build-idf/, the trees manual builds, flash, and OTA use.
for risk_steps in (r2_steps, validate_language_steps(["src/web/app.js"]),
                   validate_language_steps([], verb="quality")):
    for name, argv in risk_steps:
        if name.startswith(("idf-", "release-", "stack-", "cppcheck-", "thread-safety-")):
            assert not any("build-idf/" in arg for arg in argv if "scripts/" not in arg), argv
# The shipped (flag-free release) image of every pair builds in its own tree
# and compares its own versioned baseline.
r2_release = [argv for name, argv in r2_steps if name.startswith("release-")]
assert len(r2_release) == len(dev_module["BUILD_PROFILES"]) and all(
    argv[:2] == ["env", f"OPENBREWBYWEIGHT_IDF_BUILD_ROOT={ROOT}/build-gate/release"] and
    argv[-1] == "--flags=" and "--development" not in argv and "--jtag" not in argv
    for argv in r2_release), r2_release

# Each host preset, the Web and OTA checks, and each build tree run as parallel lanes:
# route capacity before Web contracts, and per tree its build before the stack
# and Cppcheck steps that read it.
host_lane, asan_lane, tsan_lane, web_lane, ota_lane, *pair_lanes, dead_code_lane = validate_language_steps(
    ["src/web/app.js"], lanes=True)
assert [name for name, _ in host_lane] == [
    f"{stage}-normal" for stage in ("configure", "build", "test")] + ["architecture"], host_lane
for preset, lane in (("asan-ubsan", asan_lane), ("tsan", tsan_lane)):
    assert [name for name, _ in lane] == [
        f"{stage}-{preset}" for stage in ("configure", "build", "test")], lane
# A label that selects no test must fail the profile, not pass it.
assert "--no-tests=error" in dev_module["cmake_steps"]("normal", "ota")[-1][1]
assert [name for name, _ in web_lane] == ["http-route-capacity", "web-locales", "web-budgets",
                                          "web-contracts"], web_lane
assert [name for name, _ in ota_lane] == ["ota-cli", "ota-web"], ota_lane
assert [[name for name, _ in lane] for lane in pair_lanes] == [
    [f"{kind}-{hardware}--{machine}" for kind in kinds]
    for hardware, machine in dev_module["BUILD_PROFILES"]
    for kinds in (("idf", "stack", "thread-safety", "cppcheck"),
                  ("release", "stack-release"))], pair_lanes
# Every development tree also gets the esp-clang thread-safety pass.
assert all(argv[:3] == ["env", "OPENBREWBYWEIGHT_TIDY_THREAD_SAFETY=1",
                        "./scripts/static-tidy-idf"] and
           argv[argv.index("--build-dir") + 1] == f"build-gate/{name[14:]}"
           for lane in pair_lanes for name, argv in lane
           if name.startswith("thread-safety-")), pair_lanes
assert all("OPENBREWBYWEIGHT_CPPCHECK_RISK=1" in argv and
           "OPENBREWBYWEIGHT_CPPCHECK_CHANGED=src/web/app.js" in argv
           for lane in pair_lanes for name, argv in lane if name.startswith("cppcheck-"))
assert all(argv[-2:] == ["-j", str(os.cpu_count() or 1)]
           for lane in (host_lane, asan_lane, tsan_lane)
           for name, argv in lane if name.startswith("test-")), host_lane
# R3 also compiles the reference pair without inlining, as the quality gate's
# dead-code build does; R2 does not.
assert dead_code_lane == [("dead-code-compile", [
    "env", "OPENBREWBYWEIGHT_DEAD_CODE_COMPILE_ONLY=1", "./scripts/dead-code-idf",
    "--hardware", dev_module["BUILD_PROFILES"][0][0], "--machine",
    dev_module["BUILD_PROFILES"][0][1], "--webui-language", "every"])], dead_code_lane
assert not any(name == "dead-code-compile" for name, _ in r2_steps), r2_steps
assert validate_language_steps(["src/web/app.js"], risk="R1", lanes=True) is None

# doctor warns when ccache is nearly full: evictions silently turn builds cold.
fill_warning = dev_module["ccache_fill_warning"]
assert fill_warning("  Cache size (GB):     7.6 /    25.0 (30.23%)") == []
assert "99.98% full" in fill_warning("  Cache size (GiB):     5.0 /     5.0 (99.98%)")[0]
assert fill_warning("no statistics") == []
build_idf_source = (INTERNAL / "build-idf").read_text()
assert 'grep -aqF "$local_path" "$IDF_IMAGE"' in build_idf_source
assert '"$root" "$HOME" ../src/ ../idf/ ../libraries/' in build_idf_source
idf_cmake = (ROOT / "idf/CMakeLists.txt").read_text()
assert idf_cmake.index('-fmacro-prefix-map=${_obbw_relative_root}/=') < \
    idf_cmake.index('-fmacro-prefix-map=${_obbw_relative_root}/idf=.')

# Risk gates only report budget overruns; the quality gate is the one
# budget evidence, and it alone runs the non-functional checks.
validate_language_steps(["src/web/app.js"], risk="R2")
report_gate = validate_language_steps.captured
assert report_gate["env_extra"] == {
    "OPENBREWBYWEIGHT_BUDGET_DEFER": "1",
    "IDF_PY_BUILD_JOBS": str(max(2, (os.cpu_count() or 6) // 6))}, report_gate
assert report_gate["final"] == [("budget-verdict", ["python3", "scripts/internal/budgets",
                                                    "verdict", "--report"])]
assert report_gate["summary_extra"]["budget"]["evidence"] is False
quality_web, quality_dead_code, *quality_pairs = validate_language_steps(
    [], verb="quality", lanes=True)
gate = validate_language_steps.captured
assert [name for name, _ in quality_web] == ["web-budgets", "web-preview"], quality_web
assert [name for name, _ in quality_dead_code] == ["dead-code"], quality_dead_code
assert [[name for name, _ in lane] for lane in quality_pairs] == [
    [f"{kind}-{hardware}--{machine}" for kind in kinds]
    for hardware, machine in dev_module["BUILD_PROFILES"]
    for kinds in (("idf", "cppcheck"), ("release",))], quality_pairs
assert not any("OPENBREWBYWEIGHT_CPPCHECK_RISK=1" in argv
               for lane in quality_pairs for _, argv in lane)
assert gate["final"] == [("budget-verdict", ["python3", "scripts/internal/budgets", "verdict"])]
assert gate["summary_extra"]["budget"]["evidence"] is True
assert gate["summary_extra"]["budget"]["firmware"] is True
assert set(gate["summary_extra"]["budget"]["tree"]) == {"head", "worktree", "budgetFiles"}
for path in dev_module["BUDGET_FILES"]:
    assert dev_module["path_risk"](path) == "R1", path

# The budget helper judges every recorded overrun at once and raises only the
# exceeded limits, each by its file's update headroom.
with tempfile.TemporaryDirectory(prefix="openbrewbyweight-budgets-") as temporary:
    root = Path(temporary)
    (root / "scripts/internal").mkdir(parents=True)
    (root / "config").mkdir()
    shutil.copy2(INTERNAL / "budgets", root / "scripts/internal/budgets")
    web_file, firmware_file = root / "config/web-asset-budgets.json", root / "config/resource-baselines.json"
    web_file.write_text(json.dumps({"updateHeadroomBytes": {"gzip": 32, "source": 0},
                                    "limits": {"gzip.css": 100, "source.js": 50}}))
    firmware_file.write_text(json.dumps({
        "allowedGrowthBytes": {"image": 10}, "updateHeadroomBytes": 64,
        "targets": {"n16r8": {"image": 1000}}, "releaseTargets": {"pair": {"image": 2000}}}))
    run_dir = root / "artifacts/runs/r"
    (run_dir / "budgets").mkdir(parents=True)
    (run_dir / "budgets/web.json").write_text(json.dumps({"kind": "web", "rows": [
        {"name": "gzip.css", "actual": 120, "limit": 100},
        {"name": "source.js", "actual": 40, "limit": 50}]}))
    for profile, target, value in (("development", "targets.n16r8", 1030),
                                   ("release", "releaseTargets.pair", 2050)):
        (run_dir / f"budgets/firmware-{profile}-pair.json").write_text(json.dumps({
            "kind": "firmware", "target": target,
            "rows": [{"metric": "image", "value": value, "baseline": 0}]}))

    def helper(*args: str) -> subprocess.CompletedProcess[str]:
        return subprocess.run(["python3", str(root / "scripts/internal/budgets"), *args],
                              env={**os.environ, "OPENBREWBYWEIGHT_RUN_DIR": str(run_dir)},
                              text=True, capture_output=True)

    judged = helper("verdict")
    assert judged.returncode == 1 and "source.js" not in judged.stdout, judged.stdout
    assert "BUDGET EXCEEDED gzip.css: 120 > 100 (+20)" in judged.stdout, judged.stdout
    assert "BUDGET EXCEEDED targets.n16r8.image: 1030 > 1010 (+20)" in judged.stdout
    assert "BUDGET EXCEEDED releaseTargets.pair.image: 2050 > 2010 (+40)" in judged.stdout
    reported = helper("verdict", "--report")
    assert reported.returncode == 0 and "not budget evidence" in reported.stdout
    updated = helper("update", str(run_dir))
    assert updated.returncode == 0, updated.stderr
    assert json.loads(web_file.read_text())["limits"] == {"gzip.css": 152, "source.js": 50}
    assert json.loads(firmware_file.read_text())["allowedGrowthBytes"] == {"image": 114}
    assert helper("verdict").returncode == 0
    assert "nothing changed" in helper("update", str(run_dir)).stdout

# `budget update` accepts only a complete, non-report run of this exact tree
# whose only failure is the budget verdict.
update_problems = dev_module["budget_update_problems"]
with tempfile.TemporaryDirectory(prefix="openbrewbyweight-budget-runs-") as temporary:
    tree = {"head": "a", "worktree": "b", "budgetFiles": {"config/x.json": "c"}}
    run_dir = Path(temporary) / "artifacts/runs/r"
    (run_dir / "budgets").mkdir(parents=True)

    def problems_for(checks, firmware=False, evidence=True, recorded=tree):
        (run_dir / "summary.json").write_text(json.dumps({"checks": checks, "budget": {
            "evidence": evidence, "firmware": firmware, "tree": recorded}}))
        with patch.dict(update_problems.__globals__, ROOT=Path(temporary),
                        tree_state=lambda: dict(tree)):
            return " | ".join(update_problems("r"))

    verdict_failed = [{"name": "web-budgets", "status": "passed"},
                      {"name": "budget-verdict", "status": "failed"}]
    assert problems_for(verdict_failed) == ""
    assert "only `./scripts/dev quality` runs are" in problems_for(verdict_failed, evidence=False)
    assert "check web-contracts failed" in problems_for(
        [{"name": "web-contracts", "status": "failed"}, *verdict_failed])
    assert "stopped before its budget verdict" in problems_for(verdict_failed[:1])
    assert "lacks a development or release measurement" in problems_for(
        verdict_failed, firmware=True)
    assert "is stale: head" in problems_for(verdict_failed, recorded={**tree, "head": "old"})
    assert "is stale: worktree, budgetFiles" in problems_for(
        verdict_failed, recorded={**tree, "worktree": "x", "budgetFiles": {}})
    (run_dir / "summary.json").unlink()
    with patch.dict(update_problems.__globals__, ROOT=Path(temporary)):
        assert "recorded no budget measurements" in update_problems("r")[0]

# A failing lane stops every lane from starting another step, while the step
# already running finishes and its whole output stays one contiguous block.
with tempfile.TemporaryDirectory(prefix="openbrewbyweight-lanes-") as temporary:
    marker = Path(temporary) / "late"
    recorded_checks: list = []
    with patch.dict(dev_module["execute"].__globals__, ROOT=Path(temporary),
                    write_summary=lambda *a: recorded_checks.extend(a[4]) or
                    Path(temporary) / "s.json"), \
            patch("builtins.print"):
        (Path(temporary) / "artifacts/runs").mkdir(parents=True)
        slow = ("slow", ["sh", "-c", "echo one; sleep 1; echo two"])
        late = ("late", ["sh", "-c", f"touch {marker}"])
        fail = ("fail", ["sh", "-c", "echo broken; exit 3"])
        code = dev_module["execute"](["x"], "R2", [], "compact",
                                     lanes=[[slow, late], [fail]])
    assert code == 1 and not marker.exists()
    log = next(Path(temporary).glob("artifacts/runs/*/run.log")).read_text()
    assert "==> slow: sh -c echo one; sleep 1; echo two\none\ntwo\n" in log, log
    # Every check records its lane, start offset, and duration for gate profiling.
    timed = {check["name"]: check for check in recorded_checks}
    assert timed["slow"]["lane"] == "0" and timed["fail"]["lane"] == "1", timed
    assert timed["slow"]["durationSeconds"] >= 1 > timed["fail"]["durationSeconds"], timed
    assert all(check["startedSeconds"] >= 0 for check in recorded_checks), timed


FAKE_RESOLVER = (
    "print('arch=n16r8')\n"
    "print('variant=esp32-s3-relay-x1-speaker--rancilio-silvia-pro-x')\n"
    "print('hardware_compat=esp32-s3-relay-x1-speaker')\n"
    "print('machine_compat=rancilio-silvia-pro-x')\n"
    "print('machine_integration=none')\n"
    "print('psram_ecc=disabled')\n"
    "print('generated_dir=build-idf/generated')\n")


def dispatched(stages: tuple[str, ...], args: list[str], fail: str = "",
               store: str | None = None) -> tuple[subprocess.CompletedProcess[str], list[str]]:
    with tempfile.TemporaryDirectory(prefix="openbrewbyweight-wrapper-") as temporary:
        root = Path(temporary)
        scripts = root / "scripts"
        internal = scripts / "internal"
        internal.mkdir(parents=True)
        for name in ("openbrewbyweight_cli.sh", "openbrewbyweight_board.sh"):
            shutil.copy2(ROOT / "scripts" / name, scripts / name)
        shutil.copy2(INTERNAL / "firmware-idf", internal / "firmware-idf")
        (scripts / "resolve_build_profiles.py").write_text(FAKE_RESOLVER)
        if store is not None:
            (root / ".openbrewbyweight").write_text(store)
        log = root / "children.log"
        for child in ("build-idf", "flash-idf", "ota-idf", "monitor-idf"):
            target = internal / child
            target.write_text(
                f'#!/bin/sh\nprintf "%s:%s\\n" "${{0##*/}}" "$*" >>"{log}"\n'
                + ("exit 9\n" if child == fail else ""))
            target.chmod(0o755)
        env = os.environ.copy()
        env.update(OBBW_CLI_ROOT=str(root), OPENBREWBYWEIGHT_NONINTERACTIVE="1",
                   OPENBREWBYWEIGHT_DEVICE_PASSWORD="test-only")
        env.pop("OPENBREWBYWEIGHT_FLAGS", None)
        result = subprocess.run(
            [str(internal / "firmware-idf"), *stages, "--", *args],
            cwd=root, env=env, capture_output=True, text=True)
        children = log.read_text().splitlines() if log.exists() else []
        return result, children


def stubbed_dispatcher(stages: tuple[str, ...], args: list[str], fail: str = "",
                       expected: int = 0, store: str | None = None) -> list[str]:
    result, children = dispatched(stages, args, fail, store)
    assert result.returncode == expected, (stages, result.stdout, result.stderr)
    return children


profile_args = ["--hardware", "esp32-s3-relay-x1-speaker",
                "--machine", "rancilio-silvia-pro-x"]
flash_monitor = stubbed_dispatcher(
    ("build", "flash", "monitor"),
    [*profile_args, "--port", "/dev/null", "--speed", "115200",
     "--webui-language", "EN_us", "--erase-all", "--jtag"])
assert [line.split(":", 1)[0] for line in flash_monitor] == [
    "build-idf", "flash-idf", "monitor-idf"]
assert "--webui-language en-us" in flash_monitor[0]
assert "--jtag" in flash_monitor[0]
assert "--erase-all" in flash_monitor[1]
assert "--speed 115200" in flash_monitor[2]

legacy_jtag, legacy_jtag_children = dispatched(
    ("build", "flash", "monitor"),
    [*profile_args, "--port", "/dev/null", "--speed", "115200",
     "--webui-language", "EN_us", "--flags", "-DOPEN_BREW_BY_WEIGHT_ENABLE_JTAG=1"])
assert legacy_jtag.returncode == 2 and "--jtag" in legacy_jtag.stderr and \
    not legacy_jtag_children, legacy_jtag.stderr
legacy_admin, legacy_admin_children = dispatched(
    ("build",), [*profile_args, "--flags", "-DOPEN_BREW_BY_WEIGHT_DEVELOPMENT=1"])
assert legacy_admin.returncode == 2 and "--no-auth-admin" in legacy_admin.stderr and \
    not legacy_admin_children, legacy_admin.stderr

blocked, blocked_children = dispatched(("build", "flash", "monitor"), [])
assert blocked.returncode == 2 and "--jtag" in blocked.stderr and \
    not blocked_children, (blocked.returncode, blocked.stderr)
build_only = stubbed_dispatcher(("build",), [*profile_args, "--webui-language", "EN_us"])
assert [line.split(":", 1)[0] for line in build_only] == ["build-idf"]
build_result, _ = dispatched(("build",), [*profile_args, "--webui-language", "EN_us"])
assert re.search(r"Build output folder: /.+/build-idf/esp32-s3-relay-x1-speaker--rancilio-silvia-pro-x$",
                 build_result.stdout, re.M)
assert re.search(r"Flash-ready firmware: /.+/openbrewbyweight\.bin$", build_result.stdout, re.M)
flash_monitor_only = stubbed_dispatcher(
    ("flash", "monitor"),
    [*profile_args, "--port", "/dev/null", "--speed", "115200"])
assert [line.split(":", 1)[0] for line in flash_monitor_only] == [
    "flash-idf", "monitor-idf"]
assert all("--hardware esp32-s3-relay-x1-speaker" in line for line in flash_monitor_only)
for stage in ("flash", "ota"):
    arch_only, arch_children = dispatched(
        (stage,), ["--arch", "n16r8", "--port", "/dev/null", "--host", "127.0.0.1",
                   "--yes"])
    assert arch_only.returncode == 2 and "hardware_config" in arch_only.stderr and \
        not arch_children, (stage, arch_only.stderr)

# Stored compile flags are never reloaded, so a leftover define cannot reach a
# later (release) build or satisfy the console requirement of build+monitor.
for stored in ("-DOPEN_BREW_BY_WEIGHT_ENABLE_JTAG=1",
               "-DOPEN_BREW_BY_WEIGHT_ENABLE_REMOTE_MACHINE_CONTROL=1"):
    store_blocked, store_children = dispatched(
        ("build", "flash", "monitor"),
        [*profile_args, "--port", "/dev/null", "--speed", "115200"],
        store=f"flags={stored}\n")
    assert store_blocked.returncode == 2 and "--jtag" in store_blocked.stderr and \
        not store_children, (store_blocked.returncode, store_blocked.stderr)
    store_build = stubbed_dispatcher(("build",), profile_args, store=f"flags={stored}\n")
    assert stored not in store_build[0], store_build
remote_cli = stubbed_dispatcher(
    ("build",), [*profile_args, "--flags",
                 "-DOPEN_BREW_BY_WEIGHT_ENABLE_REMOTE_MACHINE_CONTROL=1"])
assert "-DOPEN_BREW_BY_WEIGHT_ENABLE_REMOTE_MACHINE_CONTROL=1" in remote_cli[0]

ota_monitor = stubbed_dispatcher(
    ("build", "ota", "monitor"),
    [*profile_args, "--host", "127.0.0.1", "--port", "/dev/null",
     "--speed", "115200", "--yes", "--wait-for-confirmation", "--jtag"])
assert [line.split(":", 1)[0] for line in ota_monitor] == [
    "build-idf", "ota-idf", "monitor-idf"]
assert "--yes --wait-for-confirmation" in ota_monitor[1]
assert "--jtag" in ota_monitor[0]
assert "test-only" not in "\n".join(ota_monitor)

build_opt = stubbed_dispatcher(
    ("build",), [*profile_args, "--webui-language", "EN_us", "--o0"])
assert build_opt == [] or "--o0" in build_opt[0]
assert len(build_opt) == 1
build_force = stubbed_dispatcher(
    ("build",), [*profile_args, "--force-sdkconfig-regenerate"])
assert len(build_force) == 1 and "--force-sdkconfig-regenerate" in build_force[0]

stopped = stubbed_dispatcher(
    ("build", "flash"), [*profile_args, "--port", "/dev/null"],
    fail="build-idf", expected=9)
assert [line.split(":", 1)[0] for line in stopped] == ["build-idf"]

no_yes = subprocess.run(
    [str(INTERNAL / "firmware-idf"), "ota", "--", *profile_args],
    cwd=ROOT, env={**os.environ, "OPENBREWBYWEIGHT_NONINTERACTIVE": "1"},
    capture_output=True, text=True)
assert no_yes.returncode == 2 and "requires --yes" in no_yes.stderr

for removed in ("b-idf", "f-idf", "m-idf", "o-idf", "s-idf", "bf-idf",
                "bfm-idf", "bo-idf", "bsfm-idf", "build-idf", "flash-idf",
                "monitor-idf", "ota-idf"):
    assert not (ROOT / "scripts" / removed).exists(), \
        f"obsolete public script remains: {removed}"


def idf_activation(active_version: str | None, active_python: bool = True):
    with tempfile.TemporaryDirectory(prefix="openbrewbyweight-idf-") as temporary:
        root = Path(temporary)
        active = root / "active"
        fallback = root / "esp/esp-idf-v6.1.1"
        active_env = root / "active-python"
        fallback_env = root / "fallback-python"
        for idf, env, version in ((active, active_env, active_version),
                                  (fallback, fallback_env, "6.1.1")):
            (idf / "tools").mkdir(parents=True)
            (env / "bin").mkdir(parents=True)
            (env / "bin/python").write_text("#!/bin/sh\nexit 0\n")
            (env / "bin/python").chmod(0o755)
            (env / "idf_version.txt").write_text(
                "6.1" if version is not None else "\n")
            (idf / "tools/idf.py").write_text(
                f"#!/bin/sh\necho 'ESP-IDF v{version}'\n")
            (idf / "tools/idf.py").chmod(0o755)
            (idf / "components/esp_common/include").mkdir(parents=True,
                                                          exist_ok=True)
            (idf / "components/esp_common/include/esp_idf_version.h").write_text(
                "#define ESP_IDF_VERSION_MAJOR 6\n"
                "#define ESP_IDF_VERSION_MINOR 1\n")
        (active / "export.sh").write_text("return 99\n")
        (fallback / "export.sh").write_text(
            f'export IDF_PATH="{fallback}"\n'
            'if [ -n "${IDF_PYTHON_ENV_PATH:-}" ] && '
            '[ -x "${IDF_PYTHON_ENV_PATH}/bin/python" ]; then\n'
            '  :\n'
            'else\n'
            f'  export IDF_PYTHON_ENV_PATH="{fallback_env}"\n'
            'fi\n'
            f'export PATH="{fallback}/tools:$PATH"\n')
        if not active_python:
            (active_env / "bin/python").unlink()
        env = os.environ.copy()
        env.update(HOME=str(root), PATH="/usr/bin:/bin")
        for name in ("IDF_PATH", "IDF_PYTHON_ENV_PATH", "ESP_PYTHON",
                     "ESP_IDF_VERSION", "IDF_DEACTIVATE_FILE_PATH"):
            env.pop(name, None)
        if active_version is not None:
            env.update(PATH=f"{active}/tools:{env['PATH']}", IDF_PATH=str(active),
                       IDF_PYTHON_ENV_PATH=str(active_env))
        command = (
            f'source "{ROOT / "scripts/openbrewbyweight_idf.sh"}"; '
            'OBBW_IDF_QUIET=1; obbw_idf_source; '
            'printf "%s|%s|%s" "$IDF_PATH" "$IDF_PYTHON_ENV_PATH" '
            '"$(command -v idf.py)"')
        return subprocess.run(["bash", "-c", command], env=env,
                              capture_output=True, text=True), active, fallback


active_idf, active_root, _ = idf_activation("6.1.1")
active_values = active_idf.stdout.split("|")
assert active_idf.returncode == 0 and active_values == [
    str(active_root), str(active_root.parent / "active-python"),
    str(active_root / "tools/idf.py")], active_idf.stderr
for version, has_python in (("6.1", True), ("6.1.1", False)):
    fallback_idf, _, fallback_root = idf_activation(version, has_python)
    fallback_values = fallback_idf.stdout.split("|")
    assert fallback_idf.returncode == 0 and fallback_values == [
        str(fallback_root), str(fallback_root.parent.parent / "fallback-python"),
        str(fallback_root / "tools/idf.py")], fallback_idf.stderr
legacy_idf, _, fallback_root = idf_activation(None)
legacy_values = legacy_idf.stdout.split("|")
assert legacy_idf.returncode == 0 and legacy_values == [
    str(fallback_root), str(fallback_root.parent.parent / "fallback-python"),
    str(fallback_root / "tools/idf.py")], legacy_idf.stderr


def idf_python_env_selection(python_env: str | None, home_leaf: str = "home"):
    """Run the fallback path with an optional installed python_env layout."""
    with tempfile.TemporaryDirectory(prefix="openbrewbyweight-idf-env-") as temporary:
        root = Path(temporary)
        home = root / home_leaf
        fallback = home / "esp/esp-idf-v6.1.1"
        missing_env = home / ".espressif/python_env/idf6.1_py3.11_env"
        installed_env = home / ".espressif/python_env/idf6.1_py3.14_env"
        for directory in (fallback / "tools",
                          fallback / "components/esp_common/include",
                          missing_env / "bin", installed_env / "bin"):
            directory.mkdir(parents=True)
        (fallback / "tools/idf.py").write_text("#!/bin/sh\necho 'ESP-IDF v6.1.1'\n")
        (fallback / "tools/idf.py").chmod(0o755)
        (fallback / "components/esp_common/include/esp_idf_version.h").write_text(
            "#define ESP_IDF_VERSION_MAJOR   6\n"
            "#define ESP_IDF_VERSION_MINOR   1\n")
        if python_env == "installed":
            (installed_env / "bin/python").write_text("#!/bin/sh\nexit 0\n")
            (installed_env / "bin/python").chmod(0o755)
            (installed_env / "idf_version.txt").write_text("6.1")
        (fallback / "export.sh").write_text(
            f'export IDF_PATH="{fallback}"\n'
            'if [ -n "${IDF_PYTHON_ENV_PATH:-}" ] && '
            '[ -x "${IDF_PYTHON_ENV_PATH}/bin/python" ]; then\n'
            '  :\n'
            'else\n'
            f'  export IDF_PYTHON_ENV_PATH="{missing_env}"\n'
            'fi\n'
            f'export PATH="{fallback}/tools:$PATH"\n')
        env = os.environ.copy()
        env.update(HOME=str(home), PATH="/usr/bin:/bin")
        for name in ("IDF_PATH", "IDF_PYTHON_ENV_PATH", "ESP_PYTHON",
                     "ESP_IDF_VERSION", "IDF_DEACTIVATE_FILE_PATH"):
            env.pop(name, None)
        expected = (str(installed_env) if python_env == "installed"
                    else str(missing_env))
        command = (
            f'source "{ROOT / "scripts/openbrewbyweight_idf.sh"}"; '
            'OBBW_IDF_QUIET=1; obbw_idf_source; '
            'printf "%s|%s" "$IDF_PATH" "$IDF_PYTHON_ENV_PATH"')
        result = subprocess.run(["bash", "-c", command], env=env,
                                capture_output=True, text=True)
        return result, fallback, installed_env, missing_env, expected


selection, fallback_root, installed_env, missing_env, expected = \
    idf_python_env_selection("installed")
assert selection.returncode == 0 and selection.stdout == (
    f"{fallback_root}|{expected}"), selection.stderr
selection, fallback_root, _, _, expected = idf_python_env_selection("missing")
assert selection.returncode == 0 and selection.stdout == (
    f"{fallback_root}|{expected}"), selection.stderr
# A HOME containing spaces must not break the environment scan.
selection, fallback_root, _, _, expected = \
    idf_python_env_selection("installed", home_leaf="my esp home")
assert selection.returncode == 0 and selection.stdout == (
    f"{fallback_root}|{expected}"), selection.stderr


def flash_command(layout: str, *extra: str, arch: str = "n16r8"):
    with tempfile.TemporaryDirectory(prefix="openbrewbyweight-flash-") as temporary:
        root = Path(temporary)
        idf = root / "fake-idf"
        tools = idf / "tools"
        python_env = root / "python-env/bin"
        build = root / "build-idf/esp32-s3-relay-x1-speaker--rancilio-silvia-pro-x"
        partition_tool = idf / "components/partition_table/gen_esp32part.py"
        for directory in (tools, python_env, build, partition_tool.parent,
                          root / "idf"):
            directory.mkdir(parents=True, exist_ok=True)
        log = root / "commands.log"
        image = root / "external.bin"
        image.write_bytes(b"external")
        (build / "openbrewbyweight.bin").write_bytes(b"project")
        (build / "flash_args").write_text("0x0 bootloader.bin\n")
        (idf / "export.sh").write_text("return 99\n")
        (python_env / "python").write_text("#!/bin/sh\nexit 0\n")
        (python_env / "python").chmod(0o755)
        # Emits the current layout the way gen_esp32part prints it (decimal
        # subtypes, K sizes), or a current-layout mutation.
        partition_tool.write_text(
            "from pathlib import Path\nimport os,sys\n"
            "arch, layout = os.environ['EXPECTED_ARCH'], os.environ['FLASH_LAYOUT']\n"
            "source = Path('idf', f'partitions-{arch}.csv')\n"
            "rows = [[cell.strip() for cell in line.split(',')][:5] for line in "
            "source.read_text().splitlines() if line and not line.startswith('#')]\n"
            "edits = {'wrong': (6, 3, '0x69F000'), 'type': (6, 1, 'app'), "
            "'subtype': (6, 2, '0x41'), 'size': (6, 4, '0xE000'), 'nvs': (0, 4, '0x5000')}\n"
            "if layout in edits: row, column, value = edits[layout]; rows[row][column] = value\n"
            "drop = {'missing': 'shotcurve', 'loose': 'auditlog'}.get(layout)\n"
            "rows = [row for row in rows if row[0] != drop]\n"
            "fmt = lambda value: str(int(value, 0)) if value.startswith('0x') else value\n"
            "Path(sys.argv[-1]).write_text(''.join(f'{n},{ty},{fmt(st)},{o},{int(sz, 0) // 1024}K\\n' "
            "for n, ty, st, o, sz in rows))\n")
        shutil.copy(ROOT / f"idf/partitions-{arch}.csv", root / "idf")
        (root / "scripts").mkdir()
        (root / "scripts/resolve_build_profiles.py").write_text(FAKE_RESOLVER)
        (tools / "idf.py").write_text(
            "#!/bin/sh\n"
            f'printf "idf:%s\\n" "$*" >>"{log}"\n'
            "case \" $* \" in *' --version '*) echo 'ESP-IDF v6.1.1';; esac\n")
        (tools / "node").write_text("#!/bin/sh\nexit 0\n")
        (tools / "python").write_text(f'#!/bin/sh\nexec "{sys.executable}" "$@"\n')
        (tools / "esptool").write_text(
            "#!/usr/bin/env python3\nimport os, pathlib, sys\n"
            f"open({str(log)!r}, 'a').write('esptool:' + ' '.join(sys.argv[1:]) + '\\n')\n"
            "if 'read-flash' in sys.argv:\n"
            "    if os.environ['FLASH_LAYOUT'] == 'unknown': sys.exit(1)\n"
            "    fill = 255 if os.environ['FLASH_LAYOUT'] == 'blank' else 0\n"
            "    pathlib.Path(sys.argv[-1]).write_bytes(bytes([fill]) * 4096)\n")
        shutil.copy2(tools / "python", tools / "python3")
        for executable in (tools / "idf.py", tools / "node", tools / "python",
                           tools / "python3", tools / "esptool"):
            executable.chmod(0o755)
        env = os.environ.copy()
        env.update(OBBW_CLI_ROOT=str(root), OPENBREWBYWEIGHT_NONINTERACTIVE="1",
                   IDF_PATH=str(idf), IDF_PYTHON_ENV_PATH=str(python_env.parent),
                   FLASH_LAYOUT=layout, EXPECTED_ARCH=arch, TMPDIR=str(root),
                   PATH=f"{tools}:/usr/bin:/bin")
        args = [str(INTERNAL / "flash-idf"), "--port", "/dev/null",
                "--hardware", "esp32-s3-relay-x1-speaker",
                "--machine", "rancilio-silvia-pro-x", *extra]
        if "--image" in extra:
            args[args.index("--image") + 1] = str(image)
        result = subprocess.run(args, env=env, cwd=ROOT, capture_output=True, text=True)
        return result, log.read_text().splitlines()


blank_result, blank_flash = flash_command("blank")
assert blank_result.returncode == 0 and \
    any("write-flash @flash_args" in line for line in blank_flash), blank_result.stderr
erased_result, erased_flash = flash_command("missing", "--erase-all")
assert erased_result.returncode == 0 and \
    any("erase-flash" in line for line in erased_flash) and \
    any("write-flash @flash_args" in line for line in erased_flash), erased_flash
present_result, present_flash = flash_command("present")
assert present_result.returncode == 0 and \
    any("write-flash @flash_args" in line for line in present_flash) and \
    not any(" flash" in line for line in present_flash if line.startswith("idf:")), present_flash
unchecked_result, unchecked_flash = flash_command("present", "--no-check")
assert unchecked_result.returncode == 0 and \
    any("write-flash @flash_args" in line for line in unchecked_flash) and \
    not any(" flash" in line for line in unchecked_flash if line.startswith("idf:")), \
    unchecked_flash
external_result, external_flash = flash_command("present", "--image", "placeholder")
assert external_result.returncode == 0 and \
    any("write-flash 0x70000" in line for line in external_flash) and \
    not any(" flash" in line for line in external_flash if line.startswith("idf:")), \
    external_flash
for incompatible_layout in ("missing", "wrong", "type", "subtype", "size", "nvs", "loose"):
    for extra in ((), ("--image", "placeholder")):
        rejected, commands = flash_command(incompatible_layout, *extra)
        assert rejected.returncode == 1 and \
            "not the current n16r8 project layout" in rejected.stderr and \
            "--erase-all" in rejected.stderr, (incompatible_layout, extra, rejected.stderr)
        assert not any("write-flash" in line or "erase" in line for line in commands), commands
flash_language = subprocess.run(
    [str(INTERNAL / "flash-idf"), "--webui-language", "en"],
    cwd=ROOT, capture_output=True, text=True)
assert flash_language.returncode == 2 and "build-only" in flash_language.stderr

scripts_text = "\n".join(
    path.read_text(errors="replace") for path in (ROOT / "scripts").rglob("*")
    if path.is_file())
idf_helpers = (ROOT / "scripts/openbrewbyweight_idf.sh").read_text()
assert 'IDF_DEFAULT_HOME="${HOME}/esp/esp-idf-v6.1.1"' in idf_helpers, \
    "official SDK discovery must use the versioned ESP-IDF 6.1.1 checkout"
assert "python@3.12" not in idf_helpers, \
    "ESP-IDF 6.1 must activate the Python environment created by its installer"
assert '. "${idf_root}/export.sh" >/dev/null' in idf_helpers, \
    "non-interactive builds must not print ESP-IDF shell-completion warnings"


def verify_production_profile(arch: str, selectors: list[str], integration: str = "none",
                              extra_flags: str = "", psram_ecc: str = "disabled"):
    with tempfile.NamedTemporaryFile(mode="w", prefix="openbrewbyweight-sdkconfig-",
                                     delete=False) as fixture:
        fixture.write("\n".join(selectors) + "\n")
        fixture_path = fixture.name
    try:
        return subprocess.run(
            ["bash", "-c",
             f'source "{ROOT / "scripts/openbrewbyweight_idf.sh"}"; '
             'obbw_idf_verify_production_profile "$1" "$2"',
             "profile-test", arch, fixture_path],
            cwd=ROOT, env={**os.environ, "OPENBREWBYWEIGHT_MACHINE_INTEGRATION": integration,
                           "OPENBREWBYWEIGHT_EXTRA_FLAGS": extra_flags,
                           "OPENBREWBYWEIGHT_PSRAM_ECC": psram_ecc},
            text=True, capture_output=True)
    finally:
        Path(fixture_path).unlink()


profile_common = [
    'CONFIG_PARTITION_TABLE_CUSTOM=y',
    'CONFIG_ESPTOOLPY_FLASHMODE_QIO=y',
    'CONFIG_ESPTOOLPY_FLASHMODE="dio"',
    'CONFIG_ESPTOOLPY_FLASHMODE_VAL=1',
    'CONFIG_ESPTOOLPY_FLASHFREQ_80M=y',
    'CONFIG_ESPTOOLPY_FLASHFREQ="80m"',
    'CONFIG_SPIRAM_SPEED_80M=y',
    'CONFIG_SPIRAM_SPEED=80',
    'CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL=32768',
    'CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=2048',
    'CONFIG_MMU_PAGE_SIZE_64KB=y',
    'CONFIG_MMU_PAGE_SIZE=0x10000',
    'CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y',
    'CONFIG_BOOTLOADER_WDT_ENABLE=y',
    'CONFIG_BOOTLOADER_WDT_TIME_MS=9000',
    'CONFIG_ESP_INT_WDT=y',
    'CONFIG_ESP_INT_WDT_TIMEOUT_MS=800',
    'CONFIG_ESP_TASK_WDT_EN=y',
    'CONFIG_ESP_TASK_WDT_INIT=y',
    'CONFIG_ESP_TASK_WDT_PANIC=y',
    'CONFIG_ESP_TASK_WDT_TIMEOUT_S=5',
    'CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0=y',
    'CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU1=y',
    'CONFIG_ESP_SYSTEM_PANIC_PRINT_REBOOT=y',
    'CONFIG_ESP_SYSTEM_PANIC_REBOOT_DELAY_SECONDS=0',
    'CONFIG_GPTIMER_ISR_HANDLER_IN_IRAM=y',
    '# CONFIG_RMT_TX_ISR_HANDLER_IN_IRAM is not set',
    '# CONFIG_RMT_RX_ISR_HANDLER_IN_IRAM is not set',
    '# CONFIG_RMT_ENCODER_FUNC_IN_IRAM is not set',
    '# CONFIG_SPI_MASTER_ISR_IN_IRAM is not set',
    '# CONFIG_SPI_SLAVE_ISR_IN_IRAM is not set',
    '# CONFIG_GDMA_CTRL_FUNC_IN_IRAM is not set',
    '# CONFIG_GDMA_ISR_HANDLER_IN_IRAM is not set',
    '# CONFIG_HTTPD_ENABLE_EVENTS is not set',
    'CONFIG_LWIP_IPV6=y',
    'CONFIG_LWIP_MAX_SOCKETS=18',
    'CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y',
    'CONFIG_MBEDTLS_DYNAMIC_BUFFER=y',
    'CONFIG_ESP_WIFI_STATIC_RX_BUFFER_NUM=8',
    'CONFIG_ESP_WIFI_DYNAMIC_RX_BUFFER_NUM=32',
    'CONFIG_ESP_WIFI_RX_BA_WIN=16',
    'CONFIG_ESP_WIFI_STATIC_TX_BUFFER_NUM=16',
    'CONFIG_ESP_WIFI_CACHE_TX_BUFFER_NUM=32',
    'CONFIG_LWIP_TCP_SND_BUF_DEFAULT=16384',
    'CONFIG_LWIP_TCP_WND_DEFAULT=16384',
    'CONFIG_LWIP_TCP_RECVMBOX_SIZE=16',
    'CONFIG_MDNS_MAX_INTERFACES=2',
    'CONFIG_MDNS_MEMORY_ALLOC_SPIRAM=y',
    'CONFIG_BT_CTRL_MODEM_SLEEP=y',
    'CONFIG_BT_CTRL_LPCLK_SEL_MAIN_XTAL=y',
    '# CONFIG_OPEN_BREW_BY_WEIGHT_DEVELOPMENT is not set',
    '# CONFIG_OPEN_BREW_BY_WEIGHT_ENABLE_REMOTE_MACHINE_CONTROL is not set',
    'CONFIG_OPEN_BREW_BY_WEIGHT_ENABLE_JTAG=0',
    'CONFIG_ESP_CONSOLE_NONE=y',
    '# CONFIG_SPIRAM_ECC_ENABLE is not set',
]
profile_arch = {
    "n16r8": ['CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y',
              'CONFIG_ESPTOOLPY_FLASHSIZE="16MB"',
              'CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions-n16r8.csv"',
              'CONFIG_PARTITION_TABLE_FILENAME="partitions-n16r8.csv"',
              'CONFIG_SPIRAM_MODE_OCT=y',
              'CONFIG_SPIRAM_XIP_FROM_PSRAM=y',
              'CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH=y',
              'CONFIG_APP_RETRIEVE_LEN_ELF_SHA=64',
              'CONFIG_MDNS_TASK_CREATE_FROM_INTERNAL=y'],
}
for arch, arch_selectors in profile_arch.items():
    selectors = profile_common + arch_selectors
    assert verify_production_profile(arch, selectors).returncode == 0
    for selector in selectors:
        result = verify_production_profile(
            arch, [item for item in selectors if item != selector])
        assert result.returncode == 1 and "Production profile mismatch" in result.stderr
    assert verify_production_profile(
        arch, selectors + ["CONFIG_SPIRAM_MODE_QUAD=y"]).returncode == 1
    micra = selectors + ["CONFIG_WS_BUFFER_SIZE=4096", "CONFIG_ESP_WS_CLIENT_ALLOC_IN_EXT_RAM=y",
                         "CONFIG_ESP_WS_CLIENT_BUFFERS_IN_EXT_RAM=y"]
    assert verify_production_profile(arch, micra, "la_marzocco_cloud").returncode == 0
    assert "CONFIG_WS_BUFFER_SIZE=4096" in verify_production_profile(
        arch, selectors, "la_marzocco_cloud").stderr
    jtag_define = "-DOPEN_BREW_BY_WEIGHT_ENABLE_JTAG=1"
    jtag_selectors = [item for item in selectors if item not in {
        "CONFIG_OPEN_BREW_BY_WEIGHT_ENABLE_JTAG=0", "CONFIG_ESP_CONSOLE_NONE=y"}] + [
        "CONFIG_OPEN_BREW_BY_WEIGHT_ENABLE_JTAG=1", "CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y"]
    assert verify_production_profile(
        arch, jtag_selectors, extra_flags=jtag_define).returncode == 0
    assert verify_production_profile(arch, jtag_selectors).returncode == 1
    assert verify_production_profile(arch, selectors, extra_flags=jtag_define).returncode == 1
    # The hardware profile's target.psram_ecc must match the built sdkconfig both ways.
    ecc_selectors = [item for item in selectors if item != "# CONFIG_SPIRAM_ECC_ENABLE is not set"] + [
        "CONFIG_SPIRAM_ECC_ENABLE=y"]
    assert verify_production_profile(arch, ecc_selectors, psram_ecc="enabled").returncode == 0
    assert "expected CONFIG_SPIRAM_ECC_ENABLE=y" in verify_production_profile(
        arch, selectors, psram_ecc="enabled").stderr
    assert "CONFIG_SPIRAM_ECC_ENABLE is not set" in verify_production_profile(
        arch, ecc_selectors).stderr

durable_stores = (ROOT / "src/OpenBrewByWeightDurableStores.h").read_text()
network_reset = durable_stores.split("bool resetPersistedNetworkAccess", 1)[1].split(
    "bool resetAllDurableStores", 1)[0]
assert re.findall(r"^\s+PersistedSettings\s+(\w+);", network_reset, re.MULTILINE) == []
scale_worker = (ROOT / "src/OpenBrewByWeightScaleWorker.cpp").read_text()
cleanup = scale_worker.split("if (!runtimeReady) {", 1)[1].split(
    "scaleWorkerStartupFinished.store", 1)[0]
cleanup_order = [cleanup.index(token) for token in (
    "feedCurrentTaskWatchdog()", "openBrewByWeightBleRuntimeStop(BLE_STACK_STOP_WAIT_MS)",
    "esp_task_wdt_delete(nullptr)", "scaleWorkerTaskHandle.store(nullptr")]
assert cleanup_order == sorted(cleanup_order)
assert "vQueueDelete" not in cleanup
assert "std::atomic<TaskHandle_t> scaleWorkerTaskHandle" in scale_worker
assert "TaskLockGuard lock(scaleWorkerTaskHandleMutex)" in cleanup
reset_history = (ROOT / "src/OpenBrewByWeightResetHistoryStore.h").read_text()
checkpoint = reset_history.split("bool persistResetUptimeCheckpoint", 1)[1].split(
    "bool clearPersistedResetHistory", 1)[0]
assert checkpoint.count("resetHistoryStoreLastCheckpointMs.load") == 2
assert checkpoint.index("resetHistoryStoreLastCheckpointMs.load") < checkpoint.index(
    "tryLockFlashIo")
buzzer = (ROOT / "src/OpenBrewByWeightBuzzer.h").read_text()
assert "TaskMutex mutex" in buzzer and "portMUX" not in buzzer
network_header = (ROOT / "src/OpenBrewByWeightNetwork.h").read_text()
assert "std::atomic<uint32_t> lastTaskProgressAtMs_" in network_header
nimble_client = (ROOT / "libraries/EspressoScaleBLE/src/EspressoScaleBLENimble.cpp").read_text()
for capacity in ("kRxFrameCount", "kCriticalEventCount", "kEventCount"):
    assert f"drained < {capacity}" in nimble_client
# Curves live in the shot pool: a failed append never reuses its cursor, and
# a failed recovery or clear retries with a bounded back-off.
shot_pool = (ROOT / "src/OpenBrewByWeightShotTracePool.h").read_text()
assert "fresh_ = true;  // Until the commit lands, the cursor is not reusable." in shot_pool
pool_service = (ROOT / "src/persistence/OpenBrewByWeightShotTracePersistence.inc").read_text()
assert "SHOT_TRACE_POOL_RETRY_MAX_MS" in pool_service
persistence_runtime = (ROOT / "src/persistence/OpenBrewByWeightCommandPersistence.inc").read_text()
checkpoint = persistence_runtime.split("SETTINGS_PERSIST_IDLE_WAIT_MS", 1)[1].split(
    "yieldSettingsNvs", 1)[0]
assert "shotStoreWorkerWriteAllowed(maintenance)" in checkpoint
worker_gate = persistence_runtime.split("bool shotStoreWorkerWriteAllowed(bool &maintenance) {", 1)[1]
worker_gate = worker_gate.split("\n}\n", 1)[0]
for gate in ("copyControlGate(control)", "control.maintenanceLeaseActive",
             "controlDefersDurableWrites(control)", "link.connecting"):
    assert gate in worker_gate
defers = (ROOT / "src/OpenBrewByWeightDomain.h").read_text().split(
    "inline bool controlDefersDurableWrites", 1)[1].split("\n}\n", 1)[0]
for gate in ("control.activeCycle", "control.relayClosed", "control.machineRunning",
             "control.physicalActivatorOn", "StopperState::REQUIRES_OFF"):
    assert gate in defers
assert checkpoint.index("feedOrTripCurrentTaskWatchdog()") < checkpoint.index(
    "persistResetUptimeCheckpoint")
ota_service = (ROOT / "src/network/OpenBrewByWeightNetworkOta.inc").read_text()
assert "control.bootState == BootState::READY && startupComplete_" in ota_service
ota_boot_call = ota_service.split("ota.serviceBoot", 1)[1].split(
    "OTA_CONFIRM_MIN_UPTIME_MS", 1)[0]
for gate in ("control.activeCycle", "control.machineRunning",
             "control.physicalActivatorOn"):
    assert gate in ota_boot_call
control_gate = (ROOT / "src/diagnostics/OpenBrewByWeightDiagnostics.inc").read_text().split(
    "void publishControlGate()", 1)[1].split("void publishControlStatus()", 1)[0]
for source in ("bootCapabilities", "criticalTaskWatchdogFaulted()",
               "RelaySafetyState::LOCKOUT"):
    assert source in control_gate
assert "next.bootState = effectiveBoot.state()" in control_gate
assert "constexpr uint32_t FLASH_IO_LOCK_TIMEOUT_MS = 3000" in \
    (ROOT / "src/OpenBrewByWeightFlashIoScratch.h").read_text()
assert r"component_validation\.cmake" in idf_helpers and \
    'idf "esp_wifi/"' in idf_helpers and 'idf "wpa_supplicant/"' in idf_helpers, \
    "only the known ESP-IDF 6.1 Wi-Fi component warnings may be filtered"
assert 'build 2>&1 | obbw_idf_filter_output' in \
    (INTERNAL / "build-idf").read_text(), \
    "the firmware build must use the scoped external-warning filter"
for removed_alias in ("b", "bf", "bfm", "bo", "bsfm", "build", "f", "flash",
                      "iwyu", "m", "monitor", "o", "ota", "s", "static",
                      "static-tidy", "warnings"):
    assert not (ROOT / "scripts" / removed_alias).exists(), \
        f"legacy Arduino-era alias remains: {removed_alias}"
assert not re.search(r"--(?:token|password)\s+['\"]", scripts_text), \
    "credentials must not be forwarded in argv"
analyzer_text = (ROOT / "scripts/gcc_analyzer").read_text()
assert "./scripts/internal/build-idf" in analyzer_text
# Profile defines reach the build only through the forwarded switches.
assert "obbw_cli_flags_for development release no_auth_admin jtag" in analyzer_text
dead_code_text = (ROOT / "scripts/dead-code-idf").read_text()
analysis_flags = re.search(r'ANALYSIS_FLAGS="([^"]+)"', dead_code_text)[1].split()
project_only = re.search(r'_opt MATCHES "\^-f\(([^)]+)\)\$"',
                         (ROOT / "idf/CMakeLists.txt").read_text())[1].split("|")
assert {flag.removeprefix("-f") for flag in analysis_flags} <= set(project_only), \
    "dead-code analysis flags must reach only the project components"
assert 'BUILD_ROOT="$ROOT/build-gate/dead-code"' in dead_code_text and \
    'OPENBREWBYWEIGHT_IDF_BUILD_ROOT="$BUILD_ROOT/$profile"' in dead_code_text and \
    "OPENBREWBYWEIGHT_IDF_LINK_INPUTS_ONLY=1" in dead_code_text, \
    "the dead-code builds must use their own trees and never link the image"
dead_code_help = subprocess.run([str(ROOT / "scripts/dead-code-idf"), "--help"],
                                cwd=ROOT, text=True, capture_output=True)
assert dead_code_help.returncode == 0 and "reports/dead-code" in dead_code_help.stdout
cppcheck_suppressions = (ROOT / "scripts/cppcheck-suppressions.txt").read_text()
assert "**" not in cppcheck_suppressions, \
    "Cppcheck suppression globs must use a single '*' wildcard"
assert "*:*/esp-idf*/components/*" in cppcheck_suppressions, \
    "Cppcheck must suppress dependencies from versioned ESP-IDF checkouts"
assert "--enable=warning,performance,portability,style" in \
    (ROOT / "scripts/static-idf").read_text(), "Cppcheck must keep the style category enabled"
tests_text = "\n".join(path.read_text(errors="replace")
                       for path in (ROOT / "src/tests").iterdir() if path.is_file())
assert "npm" + " install" not in tests_text and "npm" + " ci" not in tests_text, \
    "tests must not install dependencies"

cppcheck_help = subprocess.run([str(ROOT / "scripts/static-idf"), "--help"],
                              cwd=ROOT, text=True, capture_output=True)
assert cppcheck_help.returncode == 0 and "`unusedFunction`" in cppcheck_help.stdout and \
    "./scripts/dead-code-idf" in cppcheck_help.stdout
assert "--arch" in cppcheck_help.stdout and "command not found" not in cppcheck_help.stderr
resolver = runpy.run_path(str(ROOT / "scripts/resolve_build_profiles.py"))
hardware = [resolver["validate_hardware"](json.loads(path.read_text()))
            for path in (ROOT / "config/hardware").glob("*.json")]
machines = [resolver["validate_machine"](json.loads(path.read_text()))
            for path in (ROOT / "config/machines").glob("*.json")]
supported_pairs = set()
for hardware_profile in hardware:
    for machine_profile in machines:
        try:
            resolver["resolve"](hardware_profile, machine_profile, "")
        except resolver["ProfileError"]:
            continue
        supported_pairs.add((hardware_profile["id"], machine_profile["id"]))
local_pairs = dev_module["BUILD_PROFILES"]
experimental_pairs = dev_module["EXPERIMENTAL_BUILD_PROFILES"]
every_pair = local_pairs + experimental_pairs
assert len(every_pair) == len(supported_pairs) and set(every_pair) == supported_pairs, \
    "every buildable profile pair is validated by default or on request, exactly once"
assert dev_module["validation_pairs"](False) == local_pairs
assert dev_module["validation_pairs"](True) == every_pair
# Experimental pairs build only when asked, in both gates, and the quality
# gate hands the same choice to its dead-code step.
default_builds = {name for name, _ in validate_language_steps(["src/web/app.js"], risk="R2")
                  if name.startswith(("idf-", "release-"))}
assert default_builds == {f"{kind}-{hardware}--{machine}"
                          for hardware, machine in local_pairs for kind in ("idf", "release")}
for verb, arguments in (("validate", ["--experimental-pairs", "src/web/app.js"]),
                        ("quality", ["--experimental-pairs"])):
    requested = {name for name, _ in validate_language_steps(arguments, verb=verb)
                 if name.startswith(("idf-", "release-"))}
    assert requested == {f"{kind}-{hardware}--{machine}"
                         for hardware, machine in every_pair for kind in ("idf", "release")}, verb
    environment = validate_language_steps.captured["env_extra"]
    assert environment["OPENBREWBYWEIGHT_EXPERIMENTAL_PAIRS"] == "1", verb
    assert environment["IDF_PY_BUILD_JOBS"] == str(
        max(2, (os.cpu_count() or 6) // (2 * len(every_pair)))), verb
assert "OPENBREWBYWEIGHT_EXPERIMENTAL_PAIRS" not in report_gate["env_extra"]
release_baselines = json.loads((ROOT / "config/resource-baselines.json").read_text())
assert set(release_baselines["releaseTargets"]) == {
    f"{hardware}--{machine}" for hardware, machine in local_pairs}, \
    "every default pair needs its own release-image baseline; experimental pairs carry none"
# The opt-in Web UI lint profile never installs: absent linters fail with 127.
assert "test [normal|asan|tsan|web|budgets|ble|ota|tooling|lint|fuzz]" in dev_module["help_text"]()
# The fuzz profile needs a Clang with libFuzzer and never installs one.
fuzz_main = runpy.run_path(str(DEV))["main"]
with patch.dict(fuzz_main.__globals__, {"fuzz_compiler": lambda: None}), \
        patch.object(sys, "argv", ["dev", "--verbosity", "compact", "test", "fuzz", "json"]):
    assert fuzz_main() == 127, "a missing libFuzzer toolchain must exit 127"
with tempfile.TemporaryDirectory(prefix="openbrewbyweight-lint-") as temporary:
    lint_main = runpy.run_path(str(DEV))["main"]
    with patch.dict(lint_main.__globals__, {"ROOT": Path(temporary)}), \
            patch.object(sys, "argv", ["dev", "--verbosity", "compact", "test", "lint"]):
        assert lint_main() == 127, "missing Web UI linters must exit 127"
template = (ROOT / ".github/PULL_REQUEST_TEMPLATE.md").read_text()
for field in ("Risk", "Safety invariants", "Validation", "HIL/manual evidence"):
    assert field in template, f"PR template field missing: {field}"

# Stack-depth gate: only the entry-to-root chain counts, below the root every
# call is bounded (reserves for pointers and externals), and gaps fail loudly.
stack = runpy.run_path(str(ROOT / "scripts/check_stack_depth.py"))
Gate, kernel = stack["Gate"], stack["KERNEL_RESERVE"]


def stack_graph(frames: dict[str, int], edges: list[tuple[str, str]]):
    graph = stack["Graph"]()
    graph.add([f'node: {{ title: "{t}" label: "{t}()\\nfile.cpp:1:1\\n{n} bytes (static)" }}'
               for t, n in frames.items()] +
              [f'edge: {{ sourcename: "{a}" targetname: "{b}" }}' for a, b in edges])
    return graph


def stack_eval(graph, budget=4096, indirect=None):
    gate = Gate("t", lambda _: budget, r"\bentry\(", (r"\broot\(",), indirect or {})
    return stack["evaluate"](graph, gate, budget)


chain = stack_graph({"entry": 32, "setup": 1000, "root": 100, "leaf": 200,
                     "other": 5000, "__assert_func": 4000},
                    [("entry", "setup"), ("entry", "other"), ("setup", "root"),
                     ("root", "leaf"), ("leaf", "memcpy"), ("leaf", "__assert_func")])
result = stack_eval(chain)
assert result.depth == 32 + 1000 + 100 + 200 + stack["EXTERNAL_RESERVE"] + kernel
assert [name for _, name in result.path] == ["entry()", "setup()", "root()", "leaf()"]
assert not result.errors
pointer = stack_graph({"entry": 32, "root": 100, "ptr": 64},
                      [("entry", "root"), ("root", "ptr"), ("ptr", "__indirect_call")])
assert stack_eval(pointer).depth == 32 + 100 + 64 + stack["INDIRECT_RESERVE"] + kernel
hidden = stack_graph({"entry": 32, "dispatch": 48, "root": 100},
                     [("entry", "dispatch"), ("dispatch", "__indirect_call")])
assert "entry does not reach any root; declare the indirect edge" in stack_eval(hidden).errors
declared = stack_eval(hidden, indirect={r"\bdispatch\(": (r"\broot\(",)})
assert declared.depth == 32 + 48 + 100 + kernel and not declared.errors
loop = stack_graph({"entry": 32, "root": 100, "a": 64}, [("entry", "root"), ("root", "a"),
                                                          ("a", "root")])
assert "unbounded recursion through a(), root()" in stack_eval(loop).errors
# lwip_send <-> lwip_sendto is a declared two-level recursion: charged twice.
bounded = stack_graph({"entry": 32, "root": 100, "lwip_send": 64, "lwip_sendto": 80},
                      [("entry", "root"), ("root", "lwip_send"),
                       ("lwip_send", "lwip_sendto"), ("lwip_sendto", "lwip_send")])
bounded_result = stack_eval(bounded)
assert bounded_result.depth == 32 + 100 + 2 * (64 + 80) + kernel, bounded_result
assert not bounded_result.errors
assert any("recursion x2 over 2 functions" in name for _, name in bounded_result.path)
assert stack_eval(chain, budget=1000).depth > 1000
with tempfile.TemporaryDirectory(prefix="openbrewbyweight-stack-") as temporary:
    (Path(temporary) / "sdkconfig").write_text("CONFIG_ESP_SYSTEM_EVENT_TASK_STACK_SIZE=4096\n")
    assert stack["sdkconfig_value"](Path(temporary),
                                    "CONFIG_ESP_SYSTEM_EVENT_TASK_STACK_SIZE") == 4096
assert "CONFIG_ESP_SYSTEM_EVENT_TASK_STACK_SIZE=4096" in (
    ROOT / "idf/sdkconfig.defaults").read_text().splitlines()
assert stack["source_constant"]("src/openBrewByWeight.cpp", "CONTROL_TASK_STACK_SIZE") == 8192
assert stack["source_constant"]("src/OpenBrewByWeightNetwork.cpp",
                                "NETWORK_MANAGER_TASK_STACK_SIZE") > 0
assert '"scripts/check_stack_depth.py"' in DEV.read_text(), "R2/R3 must run the stack gate"
print(f"developer facade: {len(golden)} risk cases, 11 context areas, and script contracts passed")
