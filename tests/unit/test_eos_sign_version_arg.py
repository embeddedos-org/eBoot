# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""eos_sign.py --version takes the same major.minor.patch as imgpack.py.

It took the encoded integer only, so 1.2.3 was refused, and it never showed
which version it had put in the header.
"""

import os
import struct
import subprocess
import sys
from pathlib import Path

import pytest

EOS_SIGN = Path(__file__).resolve().parents[2] / "tools" / "eos_sign.py"
IMAGE_VERSION_OFFSET = 20

# Same policy as test_eos_sign_payload_offset.py: a missing dependency is a
# hard error in CI and a skip locally.
if os.environ.get("EOS_REQUIRE_SIGNING_TESTS"):
    import cryptography  # noqa: F401  -- ImportError here must fail the job
else:
    pytest.importorskip(
        "cryptography", reason="signing tools require 'cryptography'")


def _run(*args):
    return subprocess.run([sys.executable, str(EOS_SIGN), *map(str, args)],
                          capture_output=True, text=True)


@pytest.fixture(scope="module")
def work(tmp_path_factory):
    d = tmp_path_factory.mktemp("eos_sign_version")
    r = _run("keygen", "--output", d / "kp")
    assert r.returncode == 0, r.stderr
    (d / "fw.bin").write_bytes(b"\x5A" * 512)
    return d


def _sign(work, out, *extra):
    return _run("sign", "--key", work / "kp_private.pem",
                "--input", work / "fw.bin", "--output", out, *extra)


@pytest.mark.parametrize("extra,encoded,shown", [
    (("--version", "1.2.3"), 0x01020003, "1.2.3"),
    (("--version", "0x01020003"), 0x01020003, "1.2.3"),
    (("--version", "255.255.65535"), 0xFFFFFFFF, "255.255.65535"),
    ((), 0x00010000, "0.1.0"),
])
def test_version_is_encoded_and_shown(work, tmp_path, extra, encoded, shown):
    out = tmp_path / "fw.signed"
    result = _sign(work, out, *extra)
    assert result.returncode == 0, result.stderr
    assert struct.unpack_from("<I", out.read_bytes(),
                              IMAGE_VERSION_OFFSET)[0] == encoded
    assert f"{shown} (0x{encoded:08X})" in result.stdout


@pytest.mark.parametrize("version", [
    "1.256.0", "1.2", "1.2.65536", "one.two.three", "0x100000000"])
def test_a_version_that_cannot_be_encoded_is_refused(work, tmp_path, version):
    out = tmp_path / "fw.signed"
    result = _sign(work, out, "--version", version)
    assert result.returncode == 2
    assert "argument --version" in result.stderr
    assert not out.exists()
