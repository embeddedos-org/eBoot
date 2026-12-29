# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""The CI job named after Valgrind has to run the suites, and be able to fail.

The weekly job looped over `find build -name "test_*"`. The programs are named
`eboot_test_*`, so the loop body never ran, and `|| true` would have hidden an
error if it had. The report showed "Valgrind | success" either way.
"""

from pathlib import Path

import yaml

REPO = Path(__file__).resolve().parents[2]
WORKFLOWS = REPO / ".github" / "workflows"


def valgrind_jobs():
    """(file, job id, joined run blocks) of each job that installs valgrind."""
    found = []
    for path in sorted(WORKFLOWS.glob("*.yml")):
        doc = yaml.safe_load(path.read_text(encoding="utf-8"))
        for job_id, job in doc["jobs"].items():
            runs = "\n".join(s["run"] for s in job.get("steps", []) if "run" in s)
            if "install" in runs and "valgrind" in runs:
                found.append((path.name, job_id, runs))
    return found


def test_the_valgrind_job_runs_the_registered_suites_and_can_fail():
    jobs = valgrind_jobs()
    assert jobs, "no workflow job installs valgrind"
    for name, job_id, runs in jobs:
        where = f"{name} job {job_id!r}"
        assert "|| true" not in runs, f"{where} discards a failure"
        ctest = [line for line in runs.splitlines() if "ctest" in line]
        assert any("-L valgrind" in c and "--no-tests=error" in c for c in ctest), (
            f"{where} does not run the valgrind-labelled tests with --no-tests=error")


def test_the_label_the_job_selects_is_the_one_cmake_sets():
    cmake = (REPO / "tests" / "CMakeLists.txt").read_text(encoding="utf-8")
    assert 'PROPERTIES LABELS "valgrind"' in cmake
