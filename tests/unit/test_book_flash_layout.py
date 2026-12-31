# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""The flash layout in docs/book/book.md must match the stm32f4 port.

It used to show a layout that no board has. On the STM32F407 its slot A
shared an erase sector with stage-1.
"""

import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
BOOK = (REPO / "docs" / "book" / "book.md").read_text(encoding="utf-8")


def _between(start, end):
    a = BOOK.index(start)
    return BOOK[a:BOOK.index(end, a)]


def _macros(text):
    """{name: value} of the STM32F4_*_ADDR and _SIZE macros defined in text."""
    out = {}
    for name, value in re.findall(
            r"^#define STM32F4_(\w+_(?:ADDR|SIZE))\s+(0x\w+|\(\d+ \* 1024\))",
            text, flags=re.M):
        k = re.match(r"\((\d+) \* 1024\)", value)
        out[name] = int(k.group(1)) * 1024 if k else int(value, 16)
    return out


PORT = _macros((REPO / "boards" / "stm32f4" / "board_stm32f4.h").read_text(encoding="utf-8"))


def test_header_example_matches_the_port():
    shown = _macros(_between("\n### 11.3 ", "\n### 11.4 "))
    assert "SLOT_A_ADDR" in shown
    assert shown == {name: PORT.get(name) for name in shown}


def test_layout_table_matches_the_port():
    rows = re.findall(r"^\| (\w+) \| (0x\w+) \| (\d+) KB \|",
                      _between("\n### 23.1 ", "\n---\n"), flags=re.M)
    assert len(rows) == 8, rows
    for region, addr, size in rows:
        assert int(addr, 16) == PORT[f"{region}_ADDR"], region
        assert int(size) * 1024 == PORT[f"{region}_SIZE"], region
