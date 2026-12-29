# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""The generated API reference carries the project version and stays out of git."""

import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]


def setting(name):
    text = (REPO / "Doxyfile").read_text(encoding="utf-8")
    return re.search(rf"^{name}\s*=\s*(\S+)", text, re.M).group(1)


def test_the_doxygen_version_is_the_cmake_version():
    cmake = (REPO / "CMakeLists.txt").read_text(encoding="utf-8")
    version = re.search(r"project\([^)]*VERSION\s+([\d.]+)", cmake).group(1)
    assert setting("PROJECT_NUMBER") == version


def test_the_doxygen_output_is_ignored():
    ignored = (REPO / ".gitignore").read_text(encoding="utf-8").splitlines()
    assert setting("OUTPUT_DIRECTORY") + "/" in ignored
