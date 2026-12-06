# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""Regression test: verify_header rejects files of 24-27 bytes.

The minimum buffer size for verify_header is 28 bytes (struct.unpack_from
reads 20 bytes at offset 8).  The old guard checked ``< 24``, which let
25-27 byte inputs through and triggered a confusing struct.error instead
of the clean ValueError("File too small for image header").
"""

import struct
import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))

from sign_image import EOS_IMG_MAGIC, verify_header


class TestVerifyHeaderMinSize:
    """verify_header must raise ValueError for buffers shorter than 28 bytes."""

    def test_25_bytes_raises_value_error(self):
        """A 25-byte buffer passes the old < 24 check but is too short."""
        buf = struct.pack('<I', EOS_IMG_MAGIC) + b'\x00' * 21  # 25 bytes
        with pytest.raises(ValueError, match="too small"):
            verify_header(buf)

    def test_27_bytes_raises_value_error(self):
        """A 27-byte buffer is the largest that should be rejected."""
        buf = struct.pack('<I', EOS_IMG_MAGIC) + b'\x00' * 23  # 27 bytes
        with pytest.raises(ValueError, match="too small"):
            verify_header(buf)

    def test_28_bytes_accepted(self):
        """A 28-byte buffer with valid magic should parse without error."""
        buf = struct.pack('<I', EOS_IMG_MAGIC) + b'\x00' * 24  # 28 bytes
        result = verify_header(buf)
        assert result['hdr_version'] == 0

    def test_23_bytes_still_rejected(self):
        """Buffers under 24 bytes are still rejected (existing behaviour)."""
        buf = struct.pack('<I', EOS_IMG_MAGIC) + b'\x00' * 19  # 23 bytes
        with pytest.raises(ValueError, match="too small"):
            verify_header(buf)
