# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""Tests for `eflash.py flash --verify`.

--verify runs the board's verify_command. Only nrf52 defines one; on every
other board the flag was parsed and dropped, and the run still ended with
"Flash complete.", so a caller who asked for verification could not tell
that none happened. A board without a verify_command now refuses the flag.
"""

import os
import subprocess
import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[2]
EFLASH = REPO_ROOT / "tools" / "eflash.py"

posix_only = pytest.mark.skipif(
    os.name != "posix", reason="uses a POSIX shell script as the stub tool")


def _run_flash(tmp_path, board, tool, *extra):
    """Run `eflash.py flash --dry-run` with a stub `tool` on PATH.

    The stub only satisfies the tool_check lookup; --dry-run means no
    command is executed, only printed.
    """
    bindir = tmp_path / "bin"
    bindir.mkdir()
    stub = bindir / tool
    stub.write_text("#!/bin/sh\nexit 0\n")
    stub.chmod(0o755)
    image = tmp_path / "fw.bin"
    image.write_bytes(b"\xA5" * 64)

    env = dict(os.environ)
    env["PATH"] = f"{bindir}{os.pathsep}{env.get('PATH', '')}"
    return subprocess.run(
        [sys.executable, str(EFLASH), "flash", "--board", board,
         "--image", str(image), "--dry-run", *extra],
        capture_output=True, text=True, env=env, cwd=tmp_path, timeout=60,
    )


@posix_only
def test_verify_is_refused_on_a_board_without_a_verify_command(tmp_path):
    proc = _run_flash(tmp_path, "stm32f4", "openocd", "--verify")

    assert proc.returncode != 0, proc.stdout + proc.stderr
    assert "--verify is not supported" in proc.stderr
    assert "Flash complete." not in proc.stdout
    # Refused before anything was flashed.
    assert "[dry-run]" not in proc.stdout


@posix_only
def test_verify_runs_the_verify_command_where_one_exists(tmp_path):
    proc = _run_flash(tmp_path, "nrf52", "nrfjprog", "--verify")

    assert proc.returncode == 0, proc.stdout + proc.stderr
    lines = [line.strip() for line in proc.stdout.splitlines()
             if line.strip().startswith("[dry-run]")]
    assert len(lines) == 2, proc.stdout
    assert lines[1].startswith("[dry-run] nrfjprog --verify ")


@posix_only
def test_flash_without_verify_is_unchanged(tmp_path):
    proc = _run_flash(tmp_path, "stm32f4", "openocd")

    assert proc.returncode == 0, proc.stdout + proc.stderr
    assert "Flash complete." in proc.stdout
