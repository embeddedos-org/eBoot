# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""The API that chapters 8, 19 and 20 of the book show must exist.

These chapters once documented functions, macros and a boot parameter struct
that were never in the tree, so no sample in them compiled. Other chapters
still name functions that do not exist; add a chapter to CHAPTERS when it is
corrected.
"""

import re
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
BOOK = REPO / "docs" / "book" / "book.md"
RTOS_PARAMS = REPO / "core" / "rtos_params.c"

CHAPTERS = (8, 19, 20)
STRUCT = re.compile(r"typedef struct \{((?:(?!typedef).)*?)\} eos_boot_params_t;", re.S)


def _read(path):
    return path.read_text(encoding="utf-8")


def _chapter(number):
    match = re.search(
        rf"^## Chapter {number}:.*?(?=^## Chapter |^# Part |\Z)", _read(BOOK), re.S | re.M
    )
    assert match, f"no chapter {number} in {BOOK}"
    return match.group(0)


def _declared():
    """Every eos_ or EOS_ name in a public header, or in the parameter block."""
    sources = [_read(path) for path in sorted((REPO / "include").glob("*.h"))]
    sources.append(_read(RTOS_PARAMS))
    return set(re.findall(r"\b(?:eos|EOS)_\w+", "\n".join(sources)))


@pytest.mark.parametrize("number", CHAPTERS)
def test_every_name_in_the_chapter_is_declared(number):
    # A header is written with its .h; the rest are identifiers.
    text = re.sub(r"\beos_\w+\.h\b", "", _chapter(number))
    used = set(re.findall(r"\b(?:eos|EOS)_\w+", text))
    assert used, f"chapter {number} names no API"
    missing = sorted(used - _declared())
    assert not missing, f"chapter {number} shows names that do not exist: {missing}"


def _fields(text):
    match = STRUCT.search(text)
    assert match, "no eos_boot_params_t definition"
    body = re.sub(r"/\*.*?\*/|//[^\n]*", "", match.group(1), flags=re.S)
    return [" ".join(field.split()) for field in body.split(";") if field.strip()]


def test_boot_parameter_struct_matches_the_code():
    assert _fields(_chapter(19)) == _fields(_read(RTOS_PARAMS))
