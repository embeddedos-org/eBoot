# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""The recovery command table in docs/book/book.md must match core/recovery.c.

The book used to describe a text protocol that the firmware does not speak,
and did not mention authentication.
"""

import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
BOOK = (REPO / "docs" / "book" / "book.md").read_text(encoding="utf-8")


def _between(start, end):
    a = BOOK.index(start)
    return BOOK[a:BOOK.index(end, a)]


def test_command_table_matches_the_firmware():
    source = (REPO / "core" / "recovery.c").read_text(encoding="utf-8")
    codes = {name: int(code, 16) for name, code in re.findall(
        r"#define RCVR_CMD_(\w+)\s+(0x[0-9A-Fa-f]+)", source)}
    needs_auth = re.search(
        r"static bool cmd_requires_auth\(.*?return true;", source, re.S).group(0)
    protected = set(re.findall(r"case RCVR_CMD_(\w+):", needs_auth))
    assert codes and protected

    rows = re.findall(r"^\| `(0x\d\d)` \| (\w+) \| (yes|no) \|",
                      _between("\n### 17.2 ", "\n---\n"), flags=re.M)
    assert {name: int(code, 16) for code, name, _ in rows} == codes
    assert {name for _, name, auth in rows if auth == "yes"} == protected
