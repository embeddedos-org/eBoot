# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""scripts/check_board_config.sh must test the board dispatch.

It configured with no build type, so the production-key check refused every
board, and the unknown board was refused by that check too and still reported
as "rejected as expected". The script runs here with a stub cmake on PATH.
"""

import os
import shutil
import subprocess
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "scripts" / "check_board_config.sh"

pytestmark = pytest.mark.skipif(
    os.name != "posix" or shutil.which("bash") is None,
    reason="runs a bash script with a shell stub")

# Like the real configure: anything but Debug is refused before the dispatch.
STUB = """#!/bin/sh
echo "$*" >> "{log}"
case "$*" in
    *-DCMAKE_BUILD_TYPE=Debug*) ;;
    *) echo "EBLDR_PRODUCTION_KEY is not set"; exit 1 ;;
esac
case "$*" in
    *-DEBLDR_BOARD=no_such_board*) echo "{unknown_message}"; exit {unknown_exit} ;;
esac
exit 0
"""


def _run(tmp_path, unknown_message="Unknown board: no_such_board", unknown_exit=1):
    log = tmp_path / "calls.log"
    bin_dir = tmp_path / "bin"
    bin_dir.mkdir()
    cmake = bin_dir / "cmake"
    cmake.write_text(STUB.format(log=log, unknown_message=unknown_message,
                                 unknown_exit=unknown_exit))
    cmake.chmod(0o755)
    env = dict(os.environ, PATH=f"{bin_dir}{os.pathsep}{os.environ['PATH']}")
    result = subprocess.run(["bash", str(SCRIPT)],
                            capture_output=True, text=True, env=env)
    return result, log.read_text().splitlines()


def test_every_board_configures_past_the_key_check(tmp_path):
    result, calls = _run(tmp_path)
    assert result.returncode == 0, result.stdout + result.stderr
    assert "RESULT: PASS" in result.stdout
    boards = [d.name for d in (REPO / "boards").iterdir() if d.is_dir()]
    assert len(calls) == len(boards) + 1          # and the unknown one


def test_unknown_board_refused_for_another_reason_fails(tmp_path):
    result, _calls = _run(tmp_path, unknown_message="some other configure error")
    assert result.returncode == 1
    assert "rejected for another reason" in result.stdout


def test_unknown_board_accepted_fails(tmp_path):
    result, _calls = _run(tmp_path, unknown_exit=0)
    assert result.returncode == 1
    assert "configure unexpectedly succeeded" in result.stdout
