# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""Tests for `eflash.py flash --address`.

On a board whose flash command has no {address}, the option was printed as
"Address: ..." and then dropped. Elsewhere any text was put into the vendor
command unchecked.
"""

import sys
from pathlib import Path

import pytest

pytest.importorskip("yaml")

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
import eflash  # noqa: E402


def _flash(monkeypatch, capsys, tmp_path, board, *extra):
    image = tmp_path / "fw.bin"
    image.write_bytes(b"\xA5" * 64)
    monkeypatch.setattr(eflash, "check_tool_installed", lambda tool_check: True)
    monkeypatch.setattr(sys, "argv", ["eflash.py", "flash", "--board", board,
                                      "--image", str(image), "--dry-run", *extra])
    with pytest.raises(SystemExit) as stop:
        eflash.main()
    out, err = capsys.readouterr()
    return stop.value.code, out, err


@pytest.mark.parametrize("board", ["nrf52", "sparc", "rpi4", "qemu_arm64"])
def test_address_is_refused_where_the_command_takes_none(
        monkeypatch, capsys, tmp_path, board):
    code, out, err = _flash(monkeypatch, capsys, tmp_path, board,
                            "--address", "0x10000")
    assert code == 1
    assert "--address is not supported" in err
    assert "[dry-run]" not in out


@pytest.mark.parametrize("address", ["zz not hex", "0x", "-0x10", "0x1_000",
                                     "0x100000000", "0x0; shutdown"])
def test_address_that_is_not_a_hex_uint32_is_refused(
        monkeypatch, capsys, tmp_path, address):
    code, out, err = _flash(monkeypatch, capsys, tmp_path, "stm32f4",
                            f"--address={address}")
    assert code == 1
    assert "is not a 32-bit hex address" in err
    assert "[dry-run]" not in out


@pytest.mark.parametrize("address", ["0x08004000", "08004000", "0X8004000"])
def test_valid_address_reaches_the_command(monkeypatch, capsys, tmp_path, address):
    code, out, err = _flash(monkeypatch, capsys, tmp_path, "stm32f4",
                            "--address", address)
    assert code == 0, err
    assert "verify reset exit 0x08004000" in out


def test_board_without_an_address_still_flashes(monkeypatch, capsys, tmp_path):
    code, out, err = _flash(monkeypatch, capsys, tmp_path, "nrf52")
    assert code == 0, err
    assert "[dry-run] nrfjprog --program" in out
