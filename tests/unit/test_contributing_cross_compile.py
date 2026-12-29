# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""The cross-compile commands in CONTRIBUTING.md have to pass CMake's gates.

All three stopped at configure: none named a build type or a production key,
and two boards have no stage-1 linker script to verify against.
"""

import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]


def board_configures():
    text = (REPO / "CONTRIBUTING.md").read_text(encoding="utf-8")
    joined = text.replace("\\\n", " ")
    return [line for line in joined.splitlines()
            if line.startswith("cmake -B") and "-DEBLDR_BOARD=" in line]


def test_every_board_configure_gets_past_the_gates():
    lines = board_configures()
    assert len(lines) >= 3, lines
    for line in lines:
        board = re.search(r"-DEBLDR_BOARD=(\S+)", line).group(1)
        assert "-DCMAKE_BUILD_TYPE=Debug" in line or "-DEBLDR_PRODUCTION_KEY=" in line, line
        toolchain = re.search(r"-DCMAKE_TOOLCHAIN_FILE=(\S+)", line)
        assert toolchain and (REPO / toolchain.group(1)).is_file(), line
        has_stage1 = (REPO / "boards" / board / f"{board}_stage1.ld").is_file()
        assert has_stage1 != ("-DEBLDR_VERIFY_STAGE1=OFF" in line), line
