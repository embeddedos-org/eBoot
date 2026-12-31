# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""The book's version and repository tree must match the repository.

The title page used to give versions 1.0.0 and 0.1.0, and the tree listed six
source files that do not exist.
"""

import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
BOOK = (REPO / "docs" / "book" / "book.md").read_text(encoding="utf-8")


def _between(start, end):
    a = BOOK.index(start)
    return BOOK[a:BOOK.index(end, a)]


def test_version_is_the_project_version():
    cmake = (REPO / "CMakeLists.txt").read_text(encoding="utf-8")
    version = re.search(r"project\([^)]*?VERSION (\d+\.\d+\.\d+)", cmake).group(1)
    title = BOOK[:BOOK.index("\n## Preface")]
    shown = re.findall(r"[Vv]ersion:?\s+\"?v?(\d+\.\d+\.\d+)", title)
    assert shown and set(shown) == {version}, shown


def test_every_path_in_the_repository_tree_exists():
    tree = _between("\n### 2.2 ", "\n### 2.3 ")
    parent, paths = None, []
    for line in tree.splitlines():
        top = re.match(r"[├└]── (\w+)/", line)
        sub = re.match(r"│   [├└]── ([\w.]+)/?\s", line)
        if top:
            parent = top.group(1)
            paths.append(parent)
        elif sub and sub.group(1) != "...":
            paths.append(f"{parent}/{sub.group(1)}")
    assert len(paths) > 20, paths
    missing = [p for p in paths if not (REPO / p).exists()]
    assert not missing, f"in the tree of section 2.2, not in the repository: {missing}"
