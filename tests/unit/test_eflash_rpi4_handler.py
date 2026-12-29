# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""Tests for eflash.py's rpi4 handler, which copies the image to an SD card."""

import sys
from pathlib import Path
from types import SimpleNamespace

import pytest

pytest.importorskip("yaml")

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
import eflash  # noqa: E402

IMAGE = b"\xA5" * 64


@pytest.fixture
def image(tmp_path):
    path = tmp_path / "fw.bin"
    path.write_bytes(IMAGE)
    return str(path)


@pytest.fixture
def card(tmp_path):
    path = tmp_path / "boot"
    path.mkdir()
    return path


def _flash(image, mount):
    return eflash.handle_rpi4({}, image, SimpleNamespace(mount=str(mount), dry_run=False))


def test_empty_card_gets_the_image_and_a_config(image, card):
    assert _flash(image, card) == 0
    assert (card / "eboot_firmware.bin").read_bytes() == IMAGE
    assert "kernel=eboot_firmware.bin" in (card / "config.txt").read_text()


def test_mount_that_is_a_file_is_refused(image, tmp_path, capsys):
    mount = tmp_path / "not-a-dir"
    mount.write_text("x")
    assert _flash(image, mount) == 1
    assert "not a directory" in capsys.readouterr().err


def test_copy_error_is_reported(image, card, monkeypatch, capsys):
    def full(src, dst):
        raise OSError(28, "No space left on device")
    monkeypatch.setattr(eflash.shutil, "copy2", full)
    assert _flash(image, card) == 1
    assert "No space left on device" in capsys.readouterr().err


def test_config_with_a_non_utf8_byte_is_read(image, card, capsys):
    (card / "config.txt").write_bytes(b"# caf\xe9\nkernel=eboot_firmware.bin\n")
    assert _flash(image, card) == 0
    assert "Warning" not in capsys.readouterr().out


@pytest.mark.parametrize("config", [
    "# kernel=eboot_firmware.bin\nkernel=kernel8.img\n",
    "#kernel=eboot_firmware.bin\n",
    "kernel=old_eboot_firmware.bin\n",
    "arm_64bit=1\n",
])
def test_config_that_does_not_boot_the_image_gets_a_warning(
        image, card, capsys, config):
    (card / "config.txt").write_text(config)
    assert _flash(image, card) == 0
    assert "Warning" in capsys.readouterr().out
    assert (card / "config.txt").read_text() == config


@pytest.mark.parametrize("config", [
    b"arm_64bit=1\nkernel=eboot_firmware.bin\n",
    b"kernel=eboot_firmware.bin\r\narm_64bit=1\r\n",
    b"kernel = eboot_firmware.bin",
])
def test_config_that_boots_the_image_gets_none(image, card, capsys, config):
    (card / "config.txt").write_bytes(config)
    assert _flash(image, card) == 0
    assert "Warning" not in capsys.readouterr().out
