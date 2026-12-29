# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""The image header table in docs/book/book.md must match include/eos_image.h.

The book used to show a header with other fields, other offsets and a header
CRC. An image packed from it is refused by the bootloader.
"""

import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]


def test_book_header_offsets_match_the_static_asserts():
    header = (REPO / "include" / "eos_image.h").read_text(encoding="utf-8")
    pinned = {
        field: int(offset) for field, offset in re.findall(
            r"offsetof\(eos_image_header_t, (\w+)\) == (\d+)", header)
    }
    assert len(pinned) == 14, f"parsed {len(pinned)} pinned offsets: {pinned}"

    book = (REPO / "docs" / "book" / "book.md").read_text(encoding="utf-8")
    start = book.index("\n### 5.1 ")
    section = book[start:book.index("\n### 5.2 ", start)]
    shown = {
        field: int(offset) for offset, field in re.findall(
            r"^\| (\d+) \| `(\w+)` \|", section, flags=re.M)
    }
    assert shown == pinned
