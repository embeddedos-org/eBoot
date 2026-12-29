# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""A CI step that says it validates platforms must notice when there are none.

`eosim list` exits 0 with zero platforms. `eosim list && eosim doctor` passed
in that state; eosim-sanity.yml counts the platforms instead, and the copy that
runs on every pull request has to do the same.
"""

from pathlib import Path

import yaml

WORKFLOWS = Path(__file__).resolve().parents[2] / ".github" / "workflows"


def validation_steps():
    found = []
    for path in sorted(WORKFLOWS.glob("*.yml")):
        doc = yaml.safe_load(path.read_text(encoding="utf-8"))
        for job_id, job in doc["jobs"].items():
            for step in job.get("steps", []):
                if step.get("name", "").startswith("Validate all platform"):
                    found.append((f"{path.name} job {job_id!r}", step))
    return found


def test_every_platform_validation_step_counts_the_platforms():
    steps = validation_steps()
    assert steps, "no 'Validate all platform...' step found"
    for where, step in steps:
        run = step["run"]
        assert "discover_platforms" in run and "if not found:" in run, (
            f"{where}: passes with zero platforms:\n{run}")
