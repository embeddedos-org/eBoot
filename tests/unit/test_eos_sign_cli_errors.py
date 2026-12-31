# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""eos_sign.py reports bad keys, files and numbers in one line.

They ended in a traceback, except an RSA public key, which `verify` reported
as "Signature: FAILED", as if the image and not the key were at fault.
"""

import os
import subprocess
import sys
from pathlib import Path

import pytest

EOS_SIGN = Path(__file__).resolve().parents[2] / "tools" / "eos_sign.py"

# Same policy as test_eos_sign_payload_offset.py: a missing dependency is a
# hard error in CI and a skip locally.
if os.environ.get("EOS_REQUIRE_SIGNING_TESTS"):
    import cryptography  # noqa: F401  -- ImportError here must fail the job
else:
    pytest.importorskip(
        "cryptography", reason="signing tools require 'cryptography'")

from cryptography.hazmat.primitives import serialization  # noqa: E402
from cryptography.hazmat.primitives.asymmetric import (  # noqa: E402
    ed25519, rsa, x25519)


def _run(*args):
    return subprocess.run([sys.executable, str(EOS_SIGN), *map(str, args)],
                          capture_output=True, text=True)


def _write_pair(directory, name, key, encryption=serialization.NoEncryption()):
    pem = serialization.Encoding.PEM
    (directory / f"{name}_private.pem").write_bytes(key.private_bytes(
        pem, serialization.PrivateFormat.PKCS8, encryption))
    (directory / f"{name}_public.pem").write_bytes(key.public_key().public_bytes(
        pem, serialization.PublicFormat.SubjectPublicKeyInfo))


@pytest.fixture(scope="module")
def work(tmp_path_factory):
    d = tmp_path_factory.mktemp("eos_sign_cli")
    _write_pair(d, "good", ed25519.Ed25519PrivateKey.generate())
    _write_pair(d, "rsa", rsa.generate_private_key(65537, 2048))
    _write_pair(d, "x25519", x25519.X25519PrivateKey.generate())
    _write_pair(d, "locked", ed25519.Ed25519PrivateKey.generate(),
                serialization.BestAvailableEncryption(b"password"))
    (d / "garbage.pem").write_bytes(b"not a key\n")
    (d / "fw.bin").write_bytes(b"\x5A" * 512)
    r = _run("sign", "--key", d / "good_private.pem",
             "--input", d / "fw.bin", "--output", d / "fw.signed")
    assert r.returncode == 0, r.stderr
    r = _run("verify", "--key", d / "good_public.pem", "--input", d / "fw.signed")
    assert r.returncode == 0, r.stdout + r.stderr
    return d


def _assert_clean_error(result, code=1):
    assert result.returncode == code
    assert "Traceback" not in result.stderr
    assert "rror: " in result.stderr
    assert "Signature: FAILED" not in result.stdout


@pytest.mark.parametrize("key", [
    "missing.pem", "garbage.pem", "good_public.pem", "locked_private.pem",
    "rsa_private.pem", "x25519_private.pem"])
def test_sign_refuses_an_unusable_key(work, tmp_path, key):
    out = tmp_path / "out"
    _assert_clean_error(_run("sign", "--key", work / key,
                             "--input", work / "fw.bin", "--output", out))
    assert not out.exists()


@pytest.mark.parametrize("key", [
    "missing.pem", "garbage.pem", "good_private.pem",
    "rsa_public.pem", "x25519_public.pem"])
def test_verify_refuses_an_unusable_key(work, key):
    _assert_clean_error(_run("verify", "--key", work / key,
                             "--input", work / "fw.signed"))


def test_missing_files_and_directories(work, tmp_path):
    key = work / "good_private.pem"
    _assert_clean_error(_run("sign", "--key", key, "--input", work / "nope",
                             "--output", tmp_path / "out"))
    _assert_clean_error(_run("sign", "--key", key, "--input", work / "fw.bin",
                             "--output", tmp_path / "nodir" / "out"))
    _assert_clean_error(_run("verify", "--key", work / "good_public.pem",
                             "--input", work / "nope"))
    _assert_clean_error(_run("keygen", "--output", tmp_path / "nodir" / "kp"))


@pytest.mark.parametrize("option", ["--version", "--entry", "--load"])
@pytest.mark.parametrize("value", ["0x100000000", "-1"])
def test_numbers_outside_uint32_are_usage_errors(work, tmp_path, option, value):
    out = tmp_path / "out"
    result = _run("sign", "--key", work / "good_private.pem",
                  "--input", work / "fw.bin", "--output", out,
                  f"{option}={value}")
    _assert_clean_error(result, code=2)
    assert option in result.stderr
    assert not out.exists()
