# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""Tests for how `eflash.py flash` finds the --image it is given.

resolve_image_path() looked for the named image as given, then under build/
and cmake-build-debug/ -- and, failing that, fell back to build/eboot_firmware.bin
or build/ebldr_stage0.bin whatever --image named. A mistyped or not-yet-built
image therefore flashed a different binary instead of stopping with
"image file not found".
"""

import os
import subprocess
import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[2]
EFLASH = REPO_ROOT / "tools" / "eflash.py"

posix_only = pytest.mark.skipif(
    os.name != "posix", reason="uses a POSIX shell script as the stub tool")


def _run_flash(tmp_path, image):
    """Run `eflash.py flash --board esp32 --dry-run` from tmp_path.

    A stub esptool.py on PATH satisfies the tool check; --dry-run only
    prints the commands.
    """
    bindir = tmp_path / "bin"
    bindir.mkdir(exist_ok=True)
    stub = bindir / "esptool.py"
    stub.write_text("#!/bin/sh\nexit 0\n")
    stub.chmod(0o755)

    env = dict(os.environ)
    env["PATH"] = f"{bindir}{os.pathsep}{env.get('PATH', '')}"
    return subprocess.run(
        [sys.executable, str(EFLASH), "flash", "--board", "esp32",
         "--image", image, "--port", "/dev/ttyUSB1", "--dry-run"],
        capture_output=True, text=True, env=env, cwd=tmp_path, timeout=60,
    )


def _dry_run_lines(stdout):
    return [line.strip() for line in stdout.splitlines()
            if line.strip().startswith("[dry-run]")]


def _build_file(tmp_path, name):
    path = tmp_path / "build" / name
    path.parent.mkdir(exist_ok=True)
    path.write_bytes(b"\xA5" * 64)
    return path


@posix_only
@pytest.mark.parametrize("fallback", ["eboot_firmware.bin", "ebldr_stage0.bin"])
def test_missing_image_is_not_replaced_by_a_build_output(tmp_path, fallback):
    _build_file(tmp_path, fallback)

    proc = _run_flash(tmp_path, "app.eimg")

    assert proc.returncode == 1, proc.stdout + proc.stderr
    assert "image file not found: app.eimg" in proc.stderr
    assert _dry_run_lines(proc.stdout) == [], proc.stdout


@posix_only
def test_missing_image_with_empty_build_dir_fails(tmp_path):
    (tmp_path / "build").mkdir()

    proc = _run_flash(tmp_path, "app.eimg")

    assert proc.returncode == 1, proc.stdout + proc.stderr
    assert "image file not found: app.eimg" in proc.stderr


@posix_only
def test_image_name_is_still_found_under_build(tmp_path):
    _build_file(tmp_path, "eboot_firmware.bin")
    _build_file(tmp_path, "app.eimg")

    proc = _run_flash(tmp_path, "app.eimg")

    assert proc.returncode == 0, proc.stdout + proc.stderr
    lines = _dry_run_lines(proc.stdout)
    assert len(lines) == 1, proc.stdout
    assert " build/app.eimg" in lines[0]
    assert "eboot_firmware.bin" not in lines[0]


@posix_only
def test_existing_image_path_is_used_as_given(tmp_path):
    _build_file(tmp_path, "eboot_firmware.bin")
    image = tmp_path / "out" / "fw.bin"
    image.parent.mkdir()
    image.write_bytes(b"\x5A" * 32)

    proc = _run_flash(tmp_path, str(image))

    assert proc.returncode == 0, proc.stdout + proc.stderr
    lines = _dry_run_lines(proc.stdout)
    assert len(lines) == 1, proc.stdout
    assert str(image) in lines[0]


@posix_only
def test_a_directory_is_not_accepted_as_the_image(tmp_path):
    """Path.exists() is true for a directory, so `--image somedir` passed the
    "image file not found" check, printed the directory's size as the image
    size and handed the directory to the flash tool ("Flash complete.", exit
    0 under --dry-run). It must be refused as no image at all."""
    (tmp_path / "app.eimg").mkdir()

    proc = _run_flash(tmp_path, "app.eimg")

    assert proc.returncode == 1, proc.stdout + proc.stderr
    assert "image file not found: app.eimg" in proc.stderr
    assert _dry_run_lines(proc.stdout) == [], proc.stdout


@posix_only
def test_a_directory_does_not_hide_the_image_under_build(tmp_path):
    """A directory named like the image in the working directory must not
    stop the lookup from finding the real file under build/."""
    (tmp_path / "app.eimg").mkdir()
    _build_file(tmp_path, "app.eimg")

    proc = _run_flash(tmp_path, "app.eimg")

    assert proc.returncode == 0, proc.stdout + proc.stderr
    lines = _dry_run_lines(proc.stdout)
    assert len(lines) == 1 and " build/app.eimg" in lines[0], proc.stdout
