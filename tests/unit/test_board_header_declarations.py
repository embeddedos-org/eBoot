# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""Every function a board header declares is defined by that port.

78 headers declared a board_<name>_early_init() that no file defined, so a
caller compiled and then failed to link.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import board_ops_status as bos  # noqa: E402

DECLARATION = re.compile(r"^[a-z][\w \t]*[ \t*](\w+)\([^;{}()]*\);", re.M)


def text(path):
    return bos.strip_comments(path.read_text(encoding="utf-8"))


def test_every_declared_function_has_a_definition():
    seen, missing = 0, []
    for header in sorted((ROOT / "boards").glob("*/*.h")):
        sources = "\n".join(text(path) for path in header.parent.glob("*.[ch]"))
        for name in DECLARATION.findall(text(header)):
            seen += 1
            if not re.search(r"\b%s\([^;{}()]*\)\s*\{" % name, sources):
                missing.append(f"{header.name}: {name}")
    assert seen >= 80, "the pattern no longer finds the get_ops declarations"
    assert missing == []
