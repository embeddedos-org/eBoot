# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""A port whose storage is a block device must not read it with memcpy().

flash_size 0 marks storage that is not mapped into the address space (see the
field in include/eos_hal.h). A slot address is then an offset into the device.
stm32mp1 copied from that offset as if it were a CPU address and returned
success, so its caller got bytes that never came from the eMMC, or a fault.
"""

import re
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import board_memory_map as bmm  # noqa: E402
import board_ops_status as bos  # noqa: E402


def _block_storage_boards():
    found = {}
    for path in sorted((ROOT / "boards").glob("*/board_*.c")):
        text = bos.strip_comments(path.read_text(encoding="utf-8",
                                                 errors="replace"))
        _, table = bos.ops_table(text)
        if "flash_size" not in table:
            continue
        if bmm.evaluate(table["flash_size"], bmm.board_macros(path)) == 0:
            found[path.parent.name] = (text, table)
    return found


BOARDS = _block_storage_boards()


def test_the_known_block_storage_ports_are_covered():
    assert {"rpi4", "stm32mp1", "x86_64_efi"} <= set(BOARDS)


@pytest.mark.parametrize("board", sorted(BOARDS))
def test_flash_read_does_not_dereference_a_storage_offset(board):
    text, table = BOARDS[board]
    reader = table.get("flash_read", "NULL").strip()
    if reader == "NULL":
        return
    body = re.search(r"\b%s\s*\([^)]*\)\s*\{(.*?)^\}" % re.escape(reader), text,
                     re.S | re.M)
    assert body, f"{board}: no definition of {reader}"
    assert not re.search(r"\(\s*uintptr_t\s*\)\s*addr", body.group(1)), (
        f"{board}: {reader}() uses a block device offset as a CPU address")


def test_stm32mp1_reports_no_flash_read():
    _, table = BOARDS["stm32mp1"]
    assert table.get("flash_read", "NULL").strip() == "NULL"
