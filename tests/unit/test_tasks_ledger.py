# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""Task ids in TASKS.md are unique, so "T-007" names one task."""

import re
from pathlib import Path

TASKS = Path(__file__).resolve().parents[2] / "TASKS.md"


def test_each_task_id_has_one_table_row():
    ids = re.findall(r"^\| (T-\d+) \|", TASKS.read_text(encoding="utf-8"), re.M)
    assert ids
    repeated = sorted({i for i in ids if ids.count(i) > 1})
    assert not repeated, f"used for more than one task: {repeated}"
