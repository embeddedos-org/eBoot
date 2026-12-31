# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""ci/security_test.sh must fail when it has nothing to run.

It configured without EBLDR_BUILD_TESTS, so no unit test, fuzz target or
Valgrind run existed; ctest exits 0 with no tests, every missing binary was
printed as SKIP, and the script ended with "All security tests passed".

The script runs here with stub tools on PATH, from a copy in a temporary
directory, so nothing is compiled or fuzzed.
"""

import os
import re
import shutil
import subprocess
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "ci" / "security_test.sh"
FUZZ_CMAKE = REPO / "tests" / "fuzz" / "CMakeLists.txt"

pytestmark = pytest.mark.skipif(
    os.name != "posix" or shutil.which("bash") is None,
    reason="runs a bash script with shell stubs")


def _fuzz_targets():
    return re.findall(r"add_executable\((fuzz_\w+)",
                      FUZZ_CMAKE.read_text(encoding="utf-8"))


def _run(tmp_path, built, ctest_exit=0):
    """Run the script; `built` names the fuzz binaries the stub build makes."""
    root = tmp_path / "repo"
    (root / "ci").mkdir(parents=True)
    shutil.copy(SCRIPT, root / "ci" / SCRIPT.name)
    for build in ("build-security", "build-security-valgrind"):
        (root / build / "tests" / "fuzz").mkdir(parents=True)

    log = tmp_path / "calls.log"
    bin_dir = tmp_path / "bin"
    bin_dir.mkdir()

    def stub(path, body):
        path.write_text(f'#!/bin/sh\necho "{path.name} $*" >> "{log}"\n{body}\n')
        path.chmod(0o755)

    stub(bin_dir / "cmake", "exit 0")
    stub(bin_dir / "ctest", f"exit {ctest_exit}")
    stub(bin_dir / "nproc", "echo 1")
    stub(bin_dir / "valgrind", "exit 0")
    for name in built:
        stub(root / "build-security" / "tests" / "fuzz" / name, "exit 0")

    env = dict(os.environ, PATH=f"{bin_dir}{os.pathsep}{os.environ['PATH']}")
    result = subprocess.run(["bash", str(root / "ci" / SCRIPT.name)],
                            capture_output=True, text=True, env=env)
    return result, log.read_text().splitlines()


def test_both_builds_enable_the_unit_tests(tmp_path):
    result, calls = _run(tmp_path, _fuzz_targets())
    assert result.returncode == 0, result.stdout + result.stderr
    configures = [c for c in calls if c.startswith("cmake -B")]
    assert len(configures) == 2
    assert all("-DEBLDR_BUILD_TESTS=ON" in c for c in configures)
    # Valgrind cannot run an AddressSanitizer binary.
    assert "-fsanitize" in configures[0]
    assert "-fsanitize" not in configures[1]


def test_ctest_fails_when_it_finds_no_tests(tmp_path):
    _result, calls = _run(tmp_path, _fuzz_targets())
    ctest = [c for c in calls if c.startswith("ctest")]
    assert len(ctest) == 2
    assert all("--no-tests=error" in c for c in ctest)
    assert "-LE valgrind" in ctest[0]
    assert "-L valgrind" in ctest[1]


def test_every_fuzz_target_in_the_build_is_run(tmp_path):
    _result, calls = _run(tmp_path, _fuzz_targets())
    ran = {c.split()[0] for c in calls if c.startswith("fuzz_")}
    assert ran == set(_fuzz_targets())


def test_a_missing_fuzz_binary_fails_the_script(tmp_path):
    targets = _fuzz_targets()
    result, _calls = _run(tmp_path, targets[:-1])
    assert result.returncode != 0
    assert targets[-1] in result.stderr
    assert "All security tests passed" not in result.stdout


def test_a_ctest_failure_fails_the_script(tmp_path):
    result, _calls = _run(tmp_path, _fuzz_targets(), ctest_exit=8)
    assert result.returncode != 0
    assert "All security tests passed" not in result.stdout
