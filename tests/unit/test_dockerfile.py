# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""The Dockerfile must not hide a failed build, and its test stage must test.

Both cmake steps ended in `2>/dev/null || true`, so a compile error gave a
successful `docker build` with the message thrown away. The test-runner stage
installed pytest alone, so collection stopped at the first `import yaml`, and
it never built the C tests.
"""

import re
from pathlib import Path

DOCKERFILE = Path(__file__).resolve().parents[2] / "Dockerfile"


def _instructions():
    """Dockerfile instructions with continuation lines joined, no comments."""
    text = DOCKERFILE.read_text(encoding="utf-8").replace("\\\n", " ")
    return [line.strip() for line in text.splitlines()
            if line.strip() and not line.lstrip().startswith("#")]


def _stage(name):
    lines, inside = [], False
    for line in _instructions():
        if line.startswith("FROM "):
            inside = line.endswith(f" AS {name}")
        elif inside:
            lines.append(line)
    assert lines, f"no stage named {name}"
    return lines


def test_no_build_step_hides_its_failure():
    steps = [line for line in _instructions() if line.startswith("RUN ")]
    assert any("cmake" in step for step in steps)
    hidden = [s for s in steps if re.search(r"\|\|\s*(true|:)|2>\s*/dev/null", s)]
    assert hidden == []


def test_test_stage_installs_the_python_requirements():
    assert any("pip3 install" in line and "-r requirements.txt" in line
               for line in _stage("test-runner"))


def test_test_stage_builds_and_runs_the_c_tests():
    stage = _stage("test-runner")
    assert any("-DEBLDR_BUILD_TESTS=ON" in line for line in stage)
    command = next(line for line in stage if line.startswith("CMD "))
    assert "ctest" in command and "--no-tests=error" in command
    assert "pytest" in command
