# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""gen_image_schema.py accepts a compiler command, not only a program name.

CC="ccache gcc" is an ordinary setting. The whole string was run as one
program name, and that and a missing compiler both ended in a traceback.
"""

import os
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
GENERATOR = REPO / "tools" / "gen_image_schema.py"
SCHEMA = REPO / "configs" / "image.schema.yaml"


def _generate(out, *args, **env):
    return subprocess.run([sys.executable, str(GENERATOR), "--out", str(out), *args],
                          capture_output=True, text=True,
                          env=dict(os.environ, **env))


@pytest.mark.skipif(shutil.which("env") is None, reason="needs env(1)")
def test_a_compiler_with_arguments_from_the_environment(tmp_path):
    out = tmp_path / "schema.yaml"
    result = _generate(out, CC="env " + os.environ.get("CC", "cc"))
    assert result.returncode == 0, result.stderr
    assert out.read_bytes() == SCHEMA.read_bytes()


@pytest.mark.parametrize("cc", ["no-such-compiler", ""])
def test_an_unusable_compiler_is_a_clean_error(tmp_path, cc):
    out = tmp_path / "schema.yaml"
    result = _generate(out, f"--cc={cc}")
    assert result.returncode != 0
    assert "error: " in result.stderr
    assert "Traceback" not in result.stderr
    assert not out.exists()
