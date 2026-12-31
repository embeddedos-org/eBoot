# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""CHANGELOG.md starts with its preamble and links each released version."""

import re
from pathlib import Path

CHANGELOG = Path(__file__).resolve().parents[2] / "CHANGELOG.md"
#: Versions with a heading and no tag, so there is nothing to link to.
UNTAGGED = {"3.0.2"}


def test_the_preamble_is_before_the_first_version():
    text = CHANGELOG.read_text(encoding="utf-8")
    assert text.index("The format is based on") < text.index("\n## [")


def test_every_version_heading_has_a_link():
    text = CHANGELOG.read_text(encoding="utf-8")
    headings = set(re.findall(r"^## \[([^\]]+)\]", text, re.M))
    links = set(re.findall(r"^\[([^\]]+)\]: http", text, re.M))
    assert headings - links <= UNTAGGED, sorted(headings - links)
