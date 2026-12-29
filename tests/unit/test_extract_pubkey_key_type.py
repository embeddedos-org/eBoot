# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""sign_image.py --extract-pubkey writes a trust anchor, so only from Ed25519.

An X25519 private key has a 32-byte raw public half too. The tool wrote it as
hex and exited 0, and a build with that value as EBLDR_PRODUCTION_KEY has an
anchor that is not an Ed25519 key. Any other unusable file was a traceback.
"""

import subprocess
import sys
from pathlib import Path

import pytest

pytest.importorskip("cryptography", reason="signing tools require 'cryptography'")

from cryptography.hazmat.primitives import serialization  # noqa: E402
from cryptography.hazmat.primitives.asymmetric import (  # noqa: E402
    ec, ed25519, rsa, x25519)

TOOL = Path(__file__).resolve().parents[2] / "tools" / "sign_image.py"
PEM = serialization.Encoding.PEM


def _private_pem(key, encryption=serialization.NoEncryption()):
    return key.private_bytes(PEM, serialization.PrivateFormat.PKCS8, encryption)


UNUSABLE = {
    "x25519": lambda: _private_pem(x25519.X25519PrivateKey.generate()),
    "rsa": lambda: _private_pem(rsa.generate_private_key(65537, 2048)),
    "ec": lambda: _private_pem(ec.generate_private_key(ec.SECP256R1())),
    "encrypted": lambda: _private_pem(
        ed25519.Ed25519PrivateKey.generate(),
        serialization.BestAvailableEncryption(b"password")),
    "public": lambda: ed25519.Ed25519PrivateKey.generate().public_key().public_bytes(
        PEM, serialization.PublicFormat.SubjectPublicKeyInfo),
    "garbage": lambda: b"not a key\n",
    "missing": None,
}


def _extract(key_path, out):
    return subprocess.run(
        [sys.executable, str(TOOL), "--extract-pubkey", str(key_path),
         "--output", str(out)], capture_output=True, text=True)


@pytest.mark.parametrize("kind", UNUSABLE)
def test_anything_but_an_ed25519_private_key_is_refused(tmp_path, kind):
    key_path = tmp_path / "key.pem"
    if UNUSABLE[kind] is not None:
        key_path.write_bytes(UNUSABLE[kind]())
    out = tmp_path / "public_key.hex"
    result = _extract(key_path, out)
    assert result.returncode == 1
    assert result.stderr.startswith("Error: ")
    assert "Traceback" not in result.stderr
    assert not out.exists()


def test_an_ed25519_private_key_is_accepted(tmp_path):
    key = ed25519.Ed25519PrivateKey.generate()
    key_path = tmp_path / "key.pem"
    key_path.write_bytes(_private_pem(key))
    out = tmp_path / "public_key.hex"
    result = _extract(key_path, out)
    assert result.returncode == 0, result.stderr
    raw = key.public_key().public_bytes(
        serialization.Encoding.Raw, serialization.PublicFormat.Raw)
    assert out.read_text().strip() == raw.hex()
