# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""A cross build defines the macro that keeps printf() out of the firmware.

Three dump functions in core/ print unless EOS_BARE_METAL is defined, and
nothing defined it, so the firmware libraries referenced printf().
"""

import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]


def _cross_build_block():
    text = (REPO / "CMakeLists.txt").read_text(encoding="utf-8")
    match = re.search(r"^if\(CMAKE_CROSSCOMPILING\)\n(.*?)^else", text, re.S | re.M)
    assert match, "the cross-compilation flags block was not found"
    return match.group(1)


def test_core_still_uses_the_guard():
    users = [p.name for p in sorted((REPO / "core").glob("*.c"))
             if "defined(EOS_BARE_METAL)" in p.read_text(encoding="utf-8")]
    assert users, "no core file uses EOS_BARE_METAL; drop the definition and this test"


def test_cross_build_defines_the_guard():
    assert re.search(r"add_compile_definitions\(\s*EOS_BARE_METAL\s*\)", _cross_build_block()), (
        "CMakeLists.txt must define EOS_BARE_METAL for cross builds"
    )
