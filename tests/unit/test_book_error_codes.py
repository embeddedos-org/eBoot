# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""The error code table in docs/book/book.md must match include/eos_types.h.

Eleven of its thirteen rows used to give a code the wrong name, so a value
from a boot log led to the wrong cause.
"""

import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
BOOK = (REPO / "docs" / "book" / "book.md").read_text(encoding="utf-8")


def _between(start, end):
    a = BOOK.index(start)
    return BOOK[a:BOOK.index(end, a)]


def test_error_code_table_matches_the_header():
    header = (REPO / "include" / "eos_types.h").read_text(encoding="utf-8")
    defined = [(int(v), n) for n, v in re.findall(
        r"^#define (EOS_OK|EOS_ERR_\w+)\s+(-?\d+)\s*$", header, flags=re.M)]
    assert defined, "no error code found in eos_types.h"

    shown = [(int(v), n) for v, n in re.findall(
        r"^\| (-?\d+) \| (EOS_\w+) \|",
        _between("\n### 22.2 ", "\n---\n"), flags=re.M)]
    assert shown == defined
