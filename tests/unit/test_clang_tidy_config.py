# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""What .clang-tidy names has to exist.

The header filter named four directories that are not in the tree and left out
boards/, and two options set limits for checks that were not enabled.
"""

import fnmatch
import re
from pathlib import Path

import yaml

REPO = Path(__file__).resolve().parents[2]


def config():
    return yaml.safe_load((REPO / ".clang-tidy").read_text(encoding="utf-8"))


def test_the_header_filter_covers_the_source_directories_and_no_others():
    names = re.match(r"\((.+?)\)/", config()["HeaderFilterRegex"]).group(1).split("|")
    dirs = set()
    for name in names:
        m = re.fullmatch(r"(\w+)\[(\d+)\]", name)
        dirs |= {m.group(1) + d for d in m.group(2)} if m else {name}
    assert dirs == {"stage0", "stage1", "core", "hal", "boards", "include"}
    assert all((REPO / d).is_dir() for d in dirs)


def test_every_option_belongs_to_an_enabled_check():
    enabled = [c.strip() for c in config()["Checks"].split(",")
               if c.strip() and not c.strip().startswith("-")]
    for option in config()["CheckOptions"]:
        check = option["key"].split(".")[0]
        assert any(fnmatch.fnmatch(check, pattern) for pattern in enabled), option["key"]
