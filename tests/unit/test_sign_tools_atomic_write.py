# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""A signing run that fails while writing must leave the old file as it was.

sign_image.py rewrites the image in place, so a write cut short by a full disk
destroyed the only copy. eos_sign.py also accepted --output equal to --input
and replaced the raw firmware with the signed file.
"""

import os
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
sys.path.insert(0, str(TOOLS))
import eos_sign  # noqa: E402
import imgpack  # noqa: E402
import sign_image  # noqa: E402


def _run(monkeypatch, module, *args):
    """Exit code of the tool's main(); 0 if it returns."""
    monkeypatch.setattr(sys, "argv", [module.__name__, *map(str, args)])
    try:
        module.main()
    except SystemExit as stop:
        return stop.code or 0
    return 0


@pytest.fixture
def work(tmp_path, monkeypatch):
    """fw.bin, fw.eimg packed from it, and the keypair kp_private/kp_public."""
    (tmp_path / "fw.bin").write_bytes(bytes(range(256)) * 4)
    assert _run(monkeypatch, imgpack, "-i", tmp_path / "fw.bin", "-o", tmp_path / "fw.eimg",
                "-v", "1.0.0", "--load-addr", "0", "--entry-addr", "0") == 0
    assert _run(monkeypatch, eos_sign, "keygen", "--output", tmp_path / "kp") == 0
    return tmp_path


def _interrupt_writes(monkeypatch):
    """Make every write of a file fail half-way, as on a full disk."""
    def fail(*args, **kwargs):
        raise OSError(28, "No space left on device")

    def cut_short(self, data):
        with open(self, "wb") as f:
            f.write(data[:len(data) // 2])
        fail()

    monkeypatch.setattr(os, "fsync", fail)
    monkeypatch.setattr(Path, "write_bytes", cut_short)


@pytest.mark.parametrize("method", ["crc32", "sha256", "ed25519"])
def test_sign_image_keeps_the_image_when_the_write_fails(
        work, monkeypatch, capsys, method):
    image = work / "fw.eimg"
    before = image.read_bytes()
    names = sorted(p.name for p in work.iterdir())
    _interrupt_writes(monkeypatch)
    try:
        code = _run(monkeypatch, sign_image, "--image", image, "--method", method,
                    "--key", work / "kp_private.pem")
    except OSError:
        code = "traceback"
    assert image.read_bytes() == before
    assert sorted(p.name for p in work.iterdir()) == names
    assert code == 1
    assert "No space left on device" in capsys.readouterr().err


def test_eos_sign_keeps_the_old_output_when_the_write_fails(work, monkeypatch, capsys):
    output = work / "fw.signed"
    output.write_bytes(b"previous release")
    _interrupt_writes(monkeypatch)
    assert _run(monkeypatch, eos_sign, "sign", "--key", work / "kp_private.pem",
                "--input", work / "fw.bin", "--output", output) == 1
    assert "No space left on device" in capsys.readouterr().err
    assert output.read_bytes() == b"previous release"


def test_eos_sign_refuses_to_write_over_its_input(work, monkeypatch, capsys):
    firmware = work / "fw.bin"
    before = firmware.read_bytes()
    assert _run(monkeypatch, eos_sign, "sign", "--key", work / "kp_private.pem",
                "--input", firmware, "--output", firmware) == 1
    assert "must be different" in capsys.readouterr().err
    assert firmware.read_bytes() == before


def test_a_normal_run_still_signs(work, monkeypatch):
    assert _run(monkeypatch, sign_image, "--image", work / "fw.eimg", "--method", "ed25519",
                "--key", work / "kp_private.pem") == 0
    assert _run(monkeypatch, sign_image, "--image", work / "fw.eimg", "--verify",
                "--key", work / "kp_public.pem") == 0
    assert _run(monkeypatch, eos_sign, "sign", "--key", work / "kp_private.pem",
                "--input", work / "fw.bin", "--output", work / "fw.signed") == 0
    assert _run(monkeypatch, eos_sign, "verify", "--key", work / "kp_public.pem",
                "--input", work / "fw.signed") == 0
