# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""Each license .reuse/dep5 names has its text in LICENSES/.

The REUSE specification requires it, and `reuse lint` failed without
LICENSES/MIT.txt. The bundled citation style is CC BY-SA 3.0, not MIT.
"""

import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
DEP5 = REPO / ".reuse" / "dep5"


def stanzas():
    """{Files pattern: license} from the dep5 file."""
    out = {}
    for block in DEP5.read_text(encoding="utf-8").split("\n\n"):
        files = re.search(r"^Files: (.+)$", block, re.M)
        if files:
            out[files.group(1)] = re.search(r"^License: (.+)$", block, re.M).group(1)
    return out


def test_every_license_named_has_its_text():
    for pattern, name in stanzas().items():
        assert (REPO / "LICENSES" / f"{name}.txt").is_file(), f"{pattern}: {name}"


def test_the_citation_style_keeps_its_own_license():
    csl = (REPO / "docs" / "book" / "ieee.csl").read_text(encoding="utf-8")
    assert "creativecommons.org/licenses/by-sa/3.0/" in csl
    assert stanzas().get("docs/book/ieee.csl") == "CC-BY-SA-3.0"
