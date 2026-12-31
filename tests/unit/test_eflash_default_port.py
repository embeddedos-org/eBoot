# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""The serial port eflash.py uses when --port is not given.

flash_tools.yaml lists a default per platform for esp32, but eflash.py used
/dev/ttyUSB0 on Linux and COM3 everywhere else, macOS included.
"""

import sys
from pathlib import Path

import pytest

pytest.importorskip("yaml")

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
import eflash  # noqa: E402

DEFAULTS = [("Linux", "/dev/ttyUSB0"),
            ("Darwin", "/dev/cu.usbserial-0001"),
            ("Windows", "COM3")]


def _run(monkeypatch, capsys, tmp_path, command, system, *extra):
    """`eflash.py <command> --board esp32 --dry-run` as if on `system`."""
    args = [command, "--board", "esp32", "--dry-run", *extra]
    if command == "flash":
        image = tmp_path / "fw.bin"
        image.write_bytes(b"\xA5" * 64)
        args += ["--image", str(image)]
    else:
        args.append("--yes")
    monkeypatch.setattr(eflash, "check_tool_installed", lambda tool_check: True)
    monkeypatch.setattr(eflash.platform, "system", lambda: system)
    monkeypatch.setattr(sys, "argv", ["eflash.py", *args])
    with pytest.raises(SystemExit) as stop:
        eflash.main()
    out, err = capsys.readouterr()
    return stop.value.code, out, err


@pytest.mark.parametrize("command", ["flash", "erase"])
@pytest.mark.parametrize("system, port", DEFAULTS)
def test_default_port_is_the_one_configured_for_the_platform(
        monkeypatch, capsys, tmp_path, command, system, port):
    code, out, err = _run(monkeypatch, capsys, tmp_path, command, system)
    assert code == 0, err
    assert f"[dry-run] esptool.py --chip esp32 --port {port} " in out


@pytest.mark.parametrize("command", ["flash", "erase"])
def test_port_is_required_on_a_platform_without_a_default(
        monkeypatch, capsys, tmp_path, command):
    code, out, err = _run(monkeypatch, capsys, tmp_path, command, "FreeBSD")
    assert code == 1
    assert "--port is required" in err
    assert "[dry-run]" not in out


@pytest.mark.parametrize("command", ["flash", "erase"])
def test_given_port_is_used(monkeypatch, capsys, tmp_path, command):
    code, out, err = _run(monkeypatch, capsys, tmp_path, command, "FreeBSD",
                          "--port", "/dev/cuaU0")
    assert code == 0, err
    assert "--port /dev/cuaU0 " in out
