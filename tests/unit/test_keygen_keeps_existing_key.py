# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""Key generation must not replace a key that is already there.

A second `sign_image.py --genkey` or `eos_sign.py keygen` with the same output
overwrote the private key and exited 0. Devices built with the lost key can no
longer be given signed firmware.
"""

import os
import subprocess
import sys
from pathlib import Path

import pytest

# Same policy as test_eos_sign_payload_offset.py: a missing dependency is a
# hard error in CI and a skip locally.
if os.environ.get("EOS_REQUIRE_SIGNING_TESTS"):
    import cryptography  # noqa: F401  -- ImportError here must fail the job
else:
    pytest.importorskip(
        "cryptography", reason="signing tools require 'cryptography'")

TOOLS = Path(__file__).resolve().parents[2] / "tools"

SIGN_IMAGE = ("sign_image.py", ["--genkey", "--output", "keys"],
              ["keys/private.pem", "keys/public.pem", "keys/public_key.hex"])
EOS_SIGN = ("eos_sign.py", ["keygen", "--output", "kp"],
            ["kp_private.pem", "kp_public.pem", "kp_public.raw"])

both_tools = pytest.mark.parametrize("tool, args, files", [SIGN_IMAGE, EOS_SIGN],
                                     ids=["sign_image", "eos_sign"])


def _run(cwd, tool, args):
    return subprocess.run([sys.executable, str(TOOLS / tool), *args],
                          cwd=cwd, capture_output=True, text=True)


def _contents(cwd, files):
    return [(cwd / name).read_bytes() for name in files]


@both_tools
def test_second_run_is_refused_and_keeps_the_keys(tmp_path, tool, args, files):
    first = _run(tmp_path, tool, args)
    assert first.returncode == 0, first.stdout + first.stderr
    before = _contents(tmp_path, files)

    second = _run(tmp_path, tool, args)
    assert second.returncode == 1
    assert "already exists" in second.stderr
    assert _contents(tmp_path, files) == before


@both_tools
@pytest.mark.parametrize("index", [0, 1, 2])
def test_any_one_existing_file_is_enough(tmp_path, tool, args, files, index):
    existing = tmp_path / files[index]
    existing.parent.mkdir(exist_ok=True)
    existing.write_bytes(b"keep me")
    r = _run(tmp_path, tool, args)
    assert r.returncode == 1
    assert existing.read_bytes() == b"keep me"
    assert [name for name in files if (tmp_path / name).exists()] == [files[index]]


@both_tools
def test_force_replaces_the_keypair(tmp_path, tool, args, files):
    assert _run(tmp_path, tool, args).returncode == 0
    before = _contents(tmp_path, files)
    r = _run(tmp_path, tool, [*args, "--force"])
    assert r.returncode == 0, r.stdout + r.stderr
    assert all(a != b for a, b in zip(before, _contents(tmp_path, files)))
