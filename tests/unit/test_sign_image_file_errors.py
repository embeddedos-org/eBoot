# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""sign_image.py reports a file it cannot use in one line, not a traceback."""

import os
import subprocess
import sys
from pathlib import Path

import pytest

pytest.importorskip("cryptography", reason="signing tools require 'cryptography'")

TOOLS = Path(__file__).resolve().parents[2] / "tools"


def _run(*args):
    return subprocess.run([sys.executable, *map(str, args)],
                          capture_output=True, text=True)


@pytest.fixture
def work(tmp_path):
    (tmp_path / "fw.bin").write_bytes(b"\x5A" * 64)
    packed = _run(TOOLS / "imgpack.py", "--input", tmp_path / "fw.bin",
                  "--output", tmp_path / "fw.eimg",
                  "--load-addr", "0x08010000", "--entry-addr", "0x08010000",
                  "--version", "1.0.0")
    assert packed.returncode == 0, packed.stderr
    keys = _run(TOOLS / "sign_image.py", "--genkey", "--output", tmp_path / "keys")
    assert keys.returncode == 0, keys.stderr
    signed = _run(TOOLS / "sign_image.py", "--image", tmp_path / "fw.eimg",
                  "--method", "ed25519", "--key", tmp_path / "keys" / "private.pem")
    assert signed.returncode == 0, signed.stderr
    (tmp_path / "dir").mkdir()
    return tmp_path


CASES = {
    "verify with a missing key":
        ("--image", "fw.eimg", "--verify", "--key", "missing.pem"),
    "sign with a directory as key":
        ("--image", "fw.eimg", "--method", "ed25519", "--key", "dir"),
    "sign a directory":
        ("--image", "dir", "--method", "sha256"),
    "genkey into a file":
        ("--genkey", "--output", "fw.bin"),
}


def _assert_clean_error(result):
    assert result.returncode == 1
    assert result.stderr.startswith("Error: ")
    assert "Traceback" not in result.stderr


@pytest.mark.parametrize("case", CASES)
def test_unusable_path_is_a_clean_error(work, case):
    args = [a if a.startswith("--") or a in ("ed25519", "sha256") else work / a
            for a in CASES[case]]
    _assert_clean_error(_run(TOOLS / "sign_image.py", *args))


@pytest.mark.skipif(os.name != "posix" or os.geteuid() == 0,
                    reason="needs POSIX permission bits and a non-root user")
def test_read_only_image_is_a_clean_error(work):
    image = work / "fw.eimg"
    before = image.read_bytes()
    image.chmod(0o444)
    _assert_clean_error(_run(TOOLS / "sign_image.py", "--image", image,
                             "--method", "sha256"))
    assert image.read_bytes() == before
