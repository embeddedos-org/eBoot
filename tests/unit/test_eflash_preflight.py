# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""Tests for the image check `eflash.py flash` makes before it writes (#249).

flash handed whatever bytes sat at --image to the vendor tool: a truncated
.eimg, an empty file, or an ELF where the board takes raw bytes.
"""

import os
import struct
import subprocess
import sys
from pathlib import Path

import pytest

pytest.importorskip("yaml")

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
import eflash  # noqa: E402

RAW_BOARD = {"flash_command": "tool {image} {address}"}
MAGIC = 0x454F5349


def _image(magic=MAGIC, version=2, hdr_size=156, payload=64, present=None,
           load=0, entry=0, tlv=0):
    """An image whose header declares `payload` bytes and holds `present`."""
    head = struct.pack("<IHHIIIII", magic, version, hdr_size, payload,
                       load, entry, 1, 0).ljust(62, b"\0") + struct.pack("<H", tlv)
    present = payload if present is None else present
    return head.ljust(max(hdr_size, 156), b"\0") + b"\xA5" * present


def _write(tmp_path, name, data):
    path = tmp_path / name
    path.write_bytes(data)
    return str(path)


@pytest.mark.parametrize("name", ["app.eimg", "app.bin"])
@pytest.mark.parametrize("version", [1, 2])
def test_whole_image_passes(tmp_path, name, version):
    path = _write(tmp_path, name, _image(version=version))
    assert "header OK" in eflash.check_image(path, RAW_BOARD)


@pytest.mark.parametrize("fields", [
    {"hdr_size": 4096},
    {"payload": 16 * 1024 * 1024},
    {"load": 0x08020000, "entry": 0x08020000},
    {"load": 0x08020000, "entry": 0x0802003F},
    {"load": 0, "entry": 0xDEADBEEF},
    {"tlv": 512, "present": 64 + 512},
])
def test_limits_the_bootloader_accepts_pass(tmp_path, fields):
    path = _write(tmp_path, "app.eimg", _image(**fields))
    assert "header OK" in eflash.check_image(path, RAW_BOARD)


def test_padding_after_the_payload_passes(tmp_path):
    path = _write(tmp_path, "app.eimg", _image() + b"\xFF" * 100)
    assert "header OK" in eflash.check_image(path, RAW_BOARD)


@pytest.mark.parametrize("data, reason", [
    (b"", "empty"),
    (_image(present=63), "truncated"),
    (_image()[:100], "truncated"),
    (_image(hdr_size=512, present=63), "truncated"),
    (_image(tlv=12, present=64 + 11), "truncated"),
    (_image(tlv=513, present=64 + 513), "TLV size 513"),
    (_image(load=0x08020000, entry=0x0801FFFF), "entry address"),
    (_image(load=0x08020000, entry=0x08020040), "entry address"),
    (_image(load=0xFFFFFFC0, entry=0xFFFFFFC0), "entry address"),
    (_image()[:20], "too small"),
    (_image(version=0), "header version 0"),
    (_image(version=3), "header version 3"),
    (_image(hdr_size=155), "header size 155"),
    (_image(hdr_size=4097), "header size 4097"),
    (_image(payload=0), "payload size 0"),
    (_image(payload=16 * 1024 * 1024 + 1, present=0), "payload size 16777217"),
])
@pytest.mark.parametrize("name", ["app.eimg", "app.bin"])
def test_broken_image_is_refused_whatever_its_name(tmp_path, name, data, reason):
    with pytest.raises(ValueError, match=f"(?i){reason}"):
        eflash.check_image(_write(tmp_path, name, data), RAW_BOARD)


def test_eimg_without_the_magic_is_refused(tmp_path):
    path = _write(tmp_path, "APP.EIMG", _image(magic=0x12345678))
    with pytest.raises(ValueError, match="Bad magic"):
        eflash.check_image(path, RAW_BOARD)


def test_bootloader_binary_passes_and_is_reported_as_unchecked(tmp_path):
    path = _write(tmp_path, "eboot_firmware.bin", b"\x00\x00\x02\x20" * 16)
    assert "not checked" in eflash.check_image(path, RAW_BOARD)


def test_elf_is_refused_only_where_it_would_be_misplaced(tmp_path):
    path = _write(tmp_path, "eboot_firmware.elf", b"\x7fELF" + b"\0" * 60)
    refused, accepted = set(), set()
    for name, cfg in eflash.load_board_configs().items():
        try:
            eflash.check_image(path, cfg, cfg.get("flash_address", ""))
            accepted.add(name)
        except ValueError:
            refused.add(name)
    assert {"stm32f4", "esp32", "imx8m", "x86", "x86_64_efi", "rpi4"} <= refused
    # No address, or address 0: the ELF's own load addresses stand.
    assert {"qemu_arm64", "riscv64_virt", "frv", "h8300", "mn103",
            "samd51", "m68k"} <= accepted


@pytest.mark.parametrize("board", ["esp32", "imx8m"])
def test_elf_is_refused_at_address_0_by_a_tool_that_writes_it_as_it_is(
        tmp_path, board):
    path = _write(tmp_path, "a.elf", b"\x7fELF" + b"\0" * 60)
    with pytest.raises(ValueError, match="objcopy"):
        eflash.check_image(path, eflash.load_board_configs()[board], "0x0")


def test_a_bad_address_is_reported_as_the_address(tmp_path):
    path = _write(tmp_path, "a.elf", b"\x7fELF" + b"\0" * 60)
    with pytest.raises(ValueError, match="flash address '08000000'"):
        eflash.check_image(path, RAW_BOARD, "08000000")


@pytest.mark.parametrize("name", ["app.eimg", "app.bin"])
def test_a_file_shorter_than_the_header_is_refused(tmp_path, name):
    path = _write(tmp_path, name, _image()[:100])
    with pytest.raises(ValueError, match="inside its header"):
        eflash.check_image(path, RAW_BOARD)


def test_an_elf_named_eimg_is_refused_on_every_board(tmp_path):
    path = _write(tmp_path, "app.eimg", b"\x7fELF" + b"\0" * 60)
    with pytest.raises(ValueError, match="Bad magic"):
        eflash.check_image(path, eflash.load_board_configs()["qemu_arm64"])


@pytest.mark.parametrize("extra, code", [((), 1), (("--address", "0"), 0)])
def test_elf_check_uses_the_address_given(tmp_path, monkeypatch, extra, code):
    image = _write(tmp_path, "fw.elf", b"\x7fELF" + b"\0" * 60)
    monkeypatch.setattr(eflash, "check_tool_installed", lambda check: True)
    monkeypatch.setattr(sys, "argv", [
        "eflash.py", "flash", "--board", "stm32f4", "--image", image,
        "--dry-run", *extra])
    with pytest.raises(SystemExit) as done:
        eflash.main()
    assert done.value.code == code


def _flash(image, *extra):
    # rpi4 needs no vendor tool, so this runs on every host.
    mount = Path(image).parent / "sd"
    mount.mkdir(exist_ok=True)
    proc = subprocess.run(
        [sys.executable, str(REPO_ROOT / "tools" / "eflash.py"), "flash",
         "--board", "rpi4", "--image", image, "--mount", str(mount), *extra],
        capture_output=True, text=True, timeout=60)
    return proc, mount / "eboot_firmware.bin"


@pytest.mark.parametrize("extra", [(), ("--dry-run",)])
def test_flash_writes_nothing_when_the_check_fails(tmp_path, extra):
    image = _write(tmp_path, "app.eimg", _image(present=10))
    proc, written = _flash(image, *extra)
    assert proc.returncode == 1, proc.stdout + proc.stderr
    assert "refusing to flash" in proc.stderr
    assert "--force" in proc.stderr
    assert "cp " not in proc.stdout
    assert not written.exists()


def test_force_flashes_it_and_says_so(tmp_path):
    data = _image(present=10)
    proc, written = _flash(_write(tmp_path, "app.eimg", data), "--force")
    assert proc.returncode == 0, proc.stdout + proc.stderr
    assert "truncated" in proc.stderr
    assert written.read_bytes() == data


def test_a_directory_is_refused_without_a_traceback(tmp_path):
    image = tmp_path / "out"
    image.mkdir()
    proc, written = _flash(str(image))
    assert proc.returncode == 1
    assert "not a regular file" in proc.stderr
    assert "Traceback" not in proc.stderr
    assert not written.exists()


@pytest.mark.skipif(not hasattr(os, "mkfifo"), reason="needs a named pipe")
def test_a_pipe_is_refused_also_with_force(tmp_path):
    pipe = tmp_path / "pipe.bin"
    os.mkfifo(pipe)  # no writer: opening it would block
    proc, written = _flash(str(pipe), "--force")
    assert proc.returncode == 1
    assert "not a regular file" in proc.stderr
    assert not written.exists()


def _flash_openocd_board(monkeypatch, image, *extra, **config):
    cfg = {**eflash.load_board_configs()["stm32f4"], **config}
    ran = []
    monkeypatch.setattr(eflash, "load_board_configs", lambda: {"stm32f4": cfg})
    monkeypatch.setattr(eflash, "check_tool_installed", lambda check: True)
    monkeypatch.setattr(eflash, "run_command",
                        lambda cmd, dry_run=False: ran.append(cmd) or 0)
    monkeypatch.setattr(sys, "argv", [
        "eflash.py", "flash", "--board", "stm32f4", "--image", image, *extra])
    with pytest.raises(SystemExit) as done:
        eflash.main()
    return done.value.code, ran


@pytest.mark.parametrize("force", [(), ("--force",)])
def test_a_bad_address_stops_a_raw_binary_too(tmp_path, monkeypatch, capsys, force):
    image = _write(tmp_path, "fw.bin", b"\x00\x20" * 100)
    code, ran = _flash_openocd_board(
        monkeypatch, image, "--address", "08000000", *force)
    assert (code, ran) == (1, [])
    err = capsys.readouterr().err
    assert "flash address '08000000'" in err
    assert "--force" not in err


@pytest.mark.parametrize("text, stops", [
    ("01000000", True),   # YAML reads this as octal 0x40000
    ("0x08000000", True),
    ("0", True),
    ('"0x08000000"', False),
])
def test_an_unquoted_yaml_address_is_refused(tmp_path, monkeypatch, capsys,
                                             text, stops):
    image = _write(tmp_path, "fw.bin", b"\x00\x20" * 100)
    code, ran = _flash_openocd_board(
        monkeypatch, image, flash_address=eflash.yaml.safe_load(text))
    assert (code, bool(ran)) == ((1, False) if stops else (0, True))
    assert ("must be quoted" in capsys.readouterr().err) is stops
