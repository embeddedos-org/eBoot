# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""Chapters 3 and 4 of docs/book/book.md must describe the real boot control API.

They used to show a control block with another magic number and field widths,
and ten functions that do not exist. A host tool written from that layout
reads wrong values, and nothing compared the text with the headers.
"""

import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
BOOK = (REPO / "docs" / "book" / "book.md").read_text(encoding="utf-8")


def _chapters_3_and_4():
    start = BOOK.index("\n## Chapter 3:")
    return BOOK[start:BOOK.index("\n## Chapter 5:", start)]


def _bootctl_fields(text):
    """(type, declarator) of each member of eos_bootctl_t defined in `text`."""
    body = re.search(r"typedef struct \{([^{}]*)\} eos_bootctl_t;", text).group(1)
    body = re.sub(r"/\*.*?\*/", "", body, flags=re.S)
    return [tuple(m.split()) for m in body.split(";") if m.strip()]


def test_the_control_block_shown_is_the_one_in_the_header():
    header = (REPO / "include" / "eos_bootctl.h").read_text(encoding="utf-8")
    assert _bootctl_fields(_chapters_3_and_4()) == _bootctl_fields(header)


def test_every_function_named_is_in_the_code():
    code = "\n".join(
        p.read_text(encoding="utf-8")
        for d in ("include", "core") for p in sorted((REPO / d).glob("*.[ch]"))
    )
    named = set(re.findall(r"\b(eos_\w+)\(", _chapters_3_and_4()))
    assert named, "no eos_*() name found in chapters 3 and 4"
    missing = sorted(n for n in named if not re.search(rf"\b{n}\(", code))
    assert not missing, f"not in include/ or core/: {missing}"
