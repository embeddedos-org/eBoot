# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""An address eflash.py programs must lie in the flash the board port declares."""

import sys
from pathlib import Path

import pytest

yaml = pytest.importorskip("yaml")

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
import board_memory_map as bmm  # noqa: E402

BOARDS = yaml.safe_load((REPO_ROOT / "configs" / "flash_tools.yaml").read_text(
    encoding="utf-8"))["boards"]

# These ports give the physical flash address and the flash command uses its
# uncached alias (MIPS KSEG1, SH-4 P2): same bytes, top three bits set to 101.
UNCACHED_ALIAS = {"mips", "sh4"}


def _port_flash(board):
    """(base, size) from the board's ops table, or None without a port."""
    source = REPO_ROOT / "boards" / board / f"board_{board}.c"
    if not source.is_file():
        return None
    text = bmm.bos.strip_comments(source.read_text(encoding="utf-8"))
    _, fields = bmm.bos.ops_table(text)
    defined = bmm.board_macros(source)
    return tuple(bmm.evaluate(fields[name], defined) if name in fields else 0
                 for name in ("flash_base", "flash_size"))


def _checked_boards():
    """Boards whose command uses {address} and whose port has mapped flash."""
    return [name for name, cfg in sorted(BOARDS.items())
            if "{address}" in cfg["flash_command"] and (_port_flash(name) or (0, 0))[1]]


def test_the_check_covers_boards():
    assert {"stm32f4", "m68k", "mips"} <= set(_checked_boards())


@pytest.mark.parametrize("board", _checked_boards())
def test_flash_address_is_inside_the_ports_flash(board):
    base, size = _port_flash(board)
    address = int(BOARDS[board]["flash_address"], 16)
    if board in UNCACHED_ALIAS:
        assert address >> 29 == 0b101
        address &= 0x1FFFFFFF
    assert base <= address < base + size, (
        f"{address:#010x} is not in [{base:#010x}, {base + size:#010x})")
