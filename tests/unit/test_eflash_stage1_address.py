# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""The CMake `flash` target must write stage-1 where stage-1 is linked.

The target flashes eboot_firmware.bin, which is stage-1. It gave eflash.py no
address, so the image went to the board's flash_address: the start of flash,
where stage-0 lives.
"""

import re
import sys
from pathlib import Path

import pytest

pytest.importorskip("yaml")

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
import eflash  # noqa: E402

STAGE1_SCRIPTS = {p.parent.name: p
                  for p in sorted((REPO_ROOT / "boards").glob("*/*_stage1.ld"))}


def _flash_target_args(board, image):
    """What the CMake `flash` target passes to eflash.py."""
    text = (REPO_ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    command = re.search(r"add_custom_target\(flash\s+COMMAND.*?eflash\.py(.*?)"
                        r"WORKING_DIRECTORY", text, flags=re.S).group(1)
    return (command.replace("${EBLDR_BOARD}", board)
            .replace("${CMAKE_CURRENT_BINARY_DIR}/eboot_firmware.bin", str(image))
            .split())


def _flash_origin(script):
    return int(re.search(r"^\s*FLASH\s*\(rx\)\s*:\s*ORIGIN\s*=\s*(0x[0-9A-Fa-f]+)",
                         script.read_text(encoding="utf-8"), flags=re.M).group(1), 16)


def _run(monkeypatch, capsys, args):
    """Exit code, stdout and stderr of a run that only prints its commands."""
    monkeypatch.setattr(eflash, "check_tool_installed", lambda tool_check: True)
    monkeypatch.setattr(sys, "argv", ["eflash.py", *args, "--dry-run"])
    with pytest.raises(SystemExit) as stop:
        eflash.main()
    out, err = capsys.readouterr()
    return stop.value.code, out, err


@pytest.fixture
def image(tmp_path):
    path = tmp_path / "eboot_firmware.bin"
    path.write_bytes(b"\xA5" * 64)
    return path


def test_boards_with_a_stage1_script_are_found():
    assert {"stm32f4", "cortex_r5"} <= set(STAGE1_SCRIPTS)


@pytest.mark.parametrize("board", sorted(STAGE1_SCRIPTS))
def test_flash_target_writes_stage1_at_its_link_address(
        board, image, monkeypatch, capsys):
    code, out, err = _run(monkeypatch, capsys, _flash_target_args(board, image))
    assert code == 0, err
    command = next(line for line in out.splitlines() if "program" in line)
    address = int(re.search(r"exit (0x[0-9A-Fa-f]+)", command).group(1), 16)
    assert address == _flash_origin(STAGE1_SCRIPTS[board])


def test_stage0_still_goes_to_the_start_of_flash(image, monkeypatch, capsys):
    code, out, err = _run(monkeypatch, capsys,
                          ["flash", "-b", "stm32f4", "-i", str(image)])
    assert code == 0, err
    assert "exit 0x08000000" in out


def test_address_overrides_stage(image, monkeypatch, capsys):
    code, out, err = _run(monkeypatch, capsys, [
        "flash", "-b", "stm32f4", "-i", str(image),
        "--stage", "1", "--address", "0x08020000"])
    assert code == 0, err
    assert "exit 0x08020000" in out


def test_stage1_is_refused_where_no_address_is_configured(
        image, monkeypatch, capsys):
    code, out, err = _run(monkeypatch, capsys,
                          ["flash", "-b", "stm32h7", "-i", str(image), "--stage", "1"])
    assert code == 1
    assert "stage1_address" in err
    assert "[dry-run]" not in out
