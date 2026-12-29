# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""The pull request template has to be readable and ask for what is checked.

Its type names had lost their first letters: the file held form feed, carriage
return, tab and backspace where "f", "r", "t" and "b" belonged. It also lacked
the "Validation" and "Risk and rollout" sections of the organisation template.
"""

import re
from pathlib import Path

TEMPLATE = Path(__file__).resolve().parents[2] / ".github" / "PULL_REQUEST_TEMPLATE.md"


def test_the_template_has_no_control_characters():
    data = TEMPLATE.read_bytes().replace(b"\r\n", b"\n")
    bad = sorted({b for b in data if b < 0x20 and b != 0x0A})
    assert not bad, f"control characters {[hex(b) for b in bad]}"


def test_the_template_has_the_organisation_sections():
    headings = re.findall(r"^## (.+)$", TEMPLATE.read_text(encoding="utf-8"), re.M)
    assert headings == ["Closing issue", "Summary", "Validation", "Risk and rollout"]
