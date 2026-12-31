# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""`eflash.py erase` must not exit 0 when the erase was not confirmed."""

import sys
from pathlib import Path

import pytest

pytest.importorskip("yaml")

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
import eflash  # noqa: E402


def _erase(monkeypatch, answer):
    """Exit code and the commands run for `erase -b stm32f4` with `answer`
    typed at the prompt; None is end of input, as with </dev/null."""
    commands = []

    def prompt(_):
        if answer is None:
            raise EOFError
        return answer

    monkeypatch.setattr(eflash, "check_tool_installed", lambda tool_check: True)
    monkeypatch.setattr(eflash, "run_command",
                        lambda cmd, dry_run=False: commands.append(cmd) or 0)
    monkeypatch.setattr("builtins.input", prompt)
    monkeypatch.setattr(sys, "argv", ["eflash.py", "erase", "--board", "stm32f4"])
    with pytest.raises(SystemExit) as stop:
        eflash.main()
    return stop.value.code, commands


@pytest.mark.parametrize("answer", [None, "", "n"])
def test_unconfirmed_erase_fails_and_runs_nothing(monkeypatch, answer):
    assert _erase(monkeypatch, answer) == (1, [])


def test_confirmed_erase_runs_and_succeeds(monkeypatch):
    code, commands = _erase(monkeypatch, "y")
    assert code == 0
    assert len(commands) == 1
