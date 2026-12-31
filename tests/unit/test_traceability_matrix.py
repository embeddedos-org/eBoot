# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""Every file and suite docs/compliance/traceability_matrix.md names exists.

Most of its rows named files and tests of another repository.
"""

import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]


def test_every_named_file_and_suite_exists():
    matrix = (REPO / "docs" / "compliance" / "traceability_matrix.md").read_text(encoding="utf-8")
    cmake = (REPO / "tests" / "CMakeLists.txt").read_text(encoding="utf-8")
    suites = set(re.findall(r"add_test\(NAME (\w+)", cmake))
    rows = [[cell.strip() for cell in line.strip("|").split("|")]
            for line in matrix.splitlines() if re.match(r"\| [A-Z]+-\d+ \|", line)]
    assert rows
    for req, _, design, source, tests in (row[:5] for row in rows):
        files = re.findall(r"`([^`]+)`", design) + re.findall(r"`([^`]+)`", source)
        assert len(files) >= 2, f"{req}: no design document or source file"
        missing = [f for f in files if not (REPO / f).is_file()]
        assert not missing, f"{req}: no such file: {missing}"
        named = re.findall(r"`([^`]+)`", tests)
        assert named, f"{req}: no test"
        assert set(named) <= suites, f"{req}: not registered: {sorted(set(named) - suites)}"
