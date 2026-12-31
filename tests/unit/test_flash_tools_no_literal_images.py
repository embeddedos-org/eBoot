# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""No flash_tools.yaml command may name an image file of its own.

imx8m's erase command wrote `zero.img` from the working directory. Nothing in
the tree creates that file, so the erase failed, or wrote whatever file of that
name was there. The image a command writes is the one given as {image}.
"""

import re
from pathlib import Path

import pytest

yaml = pytest.importorskip("yaml")

REPO_ROOT = Path(__file__).resolve().parents[2]
BOARDS = yaml.safe_load((REPO_ROOT / "configs" / "flash_tools.yaml").read_text(
    encoding="utf-8"))["boards"]


@pytest.mark.parametrize("board", sorted(BOARDS))
def test_commands_name_no_literal_image(board):
    for key in ("flash_command", "erase_command", "reset_command", "verify_command"):
        command = BOARDS[board].get(key) or ""
        assert not re.findall(r"\S+\.(?:img|bin|eimg|elf|hex)\b", command), key
