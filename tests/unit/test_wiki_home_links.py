# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""The wiki home and security pages have no invisible links or old commit pins."""

import re
from pathlib import Path

WIKI = Path(__file__).resolve().parents[2] / "docs" / "wiki"


def test_links_have_text_and_no_page_names_an_inspected_commit():
    for name in ("Home.md", "Security.md"):
        text = (WIKI / name).read_text(encoding="utf-8")
        assert "[](" not in text, f"{name}: a link with no text shows as nothing"
        assert not re.search(r"/commit/[0-9a-f]{40}", text), f"{name}: pinned to an old commit"
