# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""eos_sign.py must not sign, or call VERIFIED, an image the bootloader refuses.

core/image_verify.c eos_image_parse_header() rejects an empty or over-16-MiB
payload, an entry point outside [load, load + size), and an unknown
hdr_version; eos_image_verify_integrity() reads hash[] as a CRC32 unless
HASH_SHA256 is set; eos_image_verify_signature() wants Ed25519 with a 64-byte
signature. `eos_sign.py sign` applied none of the layout rules, and
`eos_sign.py verify` applied none of these checks, so both could report
success for an image that never boots.
"""

import os
import struct
import subprocess
import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[2]
EOS_SIGN = REPO_ROOT / "tools" / "eos_sign.py"

# Same policy as test_eos_sign_payload_offset.py: a missing dependency is a
# hard error in CI and a skip locally.
if os.environ.get("EOS_REQUIRE_SIGNING_TESTS"):
    import cryptography  # noqa: F401  -- ImportError here must fail the job
else:
    pytest.importorskip(
        "cryptography", reason="signing tools require 'cryptography'")

from cryptography.hazmat.primitives import serialization  # noqa: E402

HDR_VERSION_OFFSET = 4
ENTRY_OFFSET = 16
FLAGS_OFFSET = 24
SIG_TYPE_OFFSET = 60
SIGNED_LEN = 92
SIGNATURE_OFFSET = 92
IMG_FLAG_HASH_SHA256 = 1 << 6


def _run(*args):
    return subprocess.run([sys.executable, str(EOS_SIGN), *args],
                          capture_output=True, text=True)


@pytest.fixture(scope="module")
def keys(tmp_path_factory):
    work = tmp_path_factory.mktemp("eos_sign_layout")
    r = _run("keygen", "--output", str(work / "kp"))
    assert r.returncode == 0, r.stdout + r.stderr
    return work


def _sign(keys, tmp_path, payload, *extra):
    src = tmp_path / "fw.bin"
    src.write_bytes(payload)
    out = tmp_path / "fw.signed"
    r = _run("sign", "--key", str(keys / "kp_private.pem"),
             "--input", str(src), "--output", str(out), *extra)
    return r, out


def _verify(keys, image_path):
    return _run("verify", "--key", str(keys / "kp_public.pem"),
                "--input", str(image_path))


def _resign(keys, image, mutate):
    """Apply `mutate` to the header, then sign the prefix again with the real
    key, so the signature is valid and only the new check can reject it."""
    with open(keys / "kp_private.pem", "rb") as f:
        key = serialization.load_pem_private_key(f.read(), password=None)
    hdr = bytearray(image)
    mutate(hdr)
    hdr[SIGNATURE_OFFSET:SIGNATURE_OFFSET + 64] = key.sign(bytes(hdr[:SIGNED_LEN]))
    return bytes(hdr)


def test_sign_refuses_an_empty_payload(keys, tmp_path):
    r, out = _sign(keys, tmp_path, b"")
    assert r.returncode != 0, r.stdout
    assert not out.exists()


def test_sign_refuses_an_entry_outside_the_image(keys, tmp_path):
    r, out = _sign(keys, tmp_path, b"\xA5" * 256, "--entry", "0x0")
    assert r.returncode != 0, r.stdout
    assert not out.exists()


def test_sign_and_verify_accept_a_well_formed_image(keys, tmp_path):
    r, out = _sign(keys, tmp_path, b"\xA5" * 256)
    assert r.returncode == 0, r.stdout + r.stderr
    v = _verify(keys, out)
    assert v.returncode == 0, v.stdout + v.stderr
    assert "VERIFIED" in v.stdout


@pytest.mark.parametrize("mutate", [
    pytest.param(lambda h: struct.pack_into("<I", h, FLAGS_OFFSET,
                                            struct.unpack_from("<I", h, FLAGS_OFFSET)[0]
                                            & ~IMG_FLAG_HASH_SHA256),
                 id="hash-flag-clear"),
    pytest.param(lambda h: struct.pack_into("<H", h, HDR_VERSION_OFFSET, 3),
                 id="unknown-hdr-version"),
    pytest.param(lambda h: struct.pack_into("<I", h, ENTRY_OFFSET, 0),
                 id="entry-outside-image"),
    pytest.param(lambda h: h.__setitem__(SIG_TYPE_OFFSET, 2),
                 id="not-ed25519"),
])
def test_verify_refuses_what_the_bootloader_refuses(keys, tmp_path, mutate):
    r, out = _sign(keys, tmp_path, b"\xA5" * 256)
    assert r.returncode == 0, r.stdout + r.stderr

    bad = tmp_path / "bad.signed"
    bad.write_bytes(_resign(keys, out.read_bytes(), mutate))
    v = _verify(keys, bad)
    assert v.returncode != 0, v.stdout
    assert "VERIFIED" not in v.stdout
    assert "FAIL" in v.stdout
