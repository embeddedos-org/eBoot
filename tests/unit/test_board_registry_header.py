# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""The comments in eos_board_registry.h agree with the macro and the ports.

The usage text called EBOOT_REGISTER_BOARD with two arguments where the macro
takes five, and looked up a board that never registers.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import board_ops_status as bos  # noqa: E402

HEADER = (ROOT / "include/eos_board_registry.h").read_text(encoding="utf-8")
CALL = re.compile(r"EBOOT_REGISTER_BOARD\(([^()]+)\);")


def arguments(text):
    return [arg.strip() for arg in re.sub(r"\n \*", " ", text).split(",")]


def registered_names():
    names = set()
    for path in (ROOT / "boards").glob("*/board_*.c"):
        for call in CALL.findall(bos.strip_comments(
                path.read_text(encoding="utf-8"), literals=False)):
            names.add(arguments(call)[0].strip('"'))
    return names


def test_every_example_passes_as_many_arguments_as_the_macro_takes():
    parameters = arguments(re.search(
        r"#define EBOOT_REGISTER_BOARD\(([^()]+)\)", HEADER).group(1))
    examples = CALL.findall(HEADER)
    assert len(examples) == 2
    for example in examples:
        assert len(arguments(example)) == len(parameters), example
        assert arguments(example)[0].startswith('"')


def test_the_usage_text_names_only_boards_that_register():
    usage = HEADER[HEADER.index("Usage:"):HEADER.index("*/")]
    named = re.findall(r'eos_board_(?:find|activate)\("([^"]+)"\)', usage)
    named += [arguments(call)[0].strip('"') for call in CALL.findall(usage)]
    assert named
    assert set(named) <= registered_names()
