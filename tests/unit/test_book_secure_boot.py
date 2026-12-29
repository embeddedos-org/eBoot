# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""Chapter 12 of docs/book/book.md must name tools and options that exist.

It used to give commands for three signing tools that are not in tools/ and
C macros that no source file reads.
"""

import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
BOOK = (REPO / "docs" / "book" / "book.md").read_text(encoding="utf-8")


def _between(start, end):
    a = BOOK.index(start)
    return BOOK[a:BOOK.index(end, a)]


CHAPTER = _between("\n## Chapter 12:", "\n## Chapter 13:")


def test_tools_exist():
    tools = sorted(set(re.findall(r"\btools/\w+\.py\b", CHAPTER)))
    assert tools, "chapter 12 names no tool"
    missing = [t for t in tools if not (REPO / t).is_file()]
    assert not missing, f"not in the tree: {missing}"


def test_build_options_exist():
    cmake = (REPO / "CMakeLists.txt").read_text(encoding="utf-8")
    options = sorted(set(re.findall(r"\bEB(?:LDR|OOT)_[A-Z0-9_]+\b", CHAPTER)))
    assert options, "chapter 12 names no build option"
    missing = [o for o in options
               if not re.search(rf"\b(?:option|set)\({o}\b", cmake)]
    assert not missing, f"not defined in CMakeLists.txt: {missing}"
