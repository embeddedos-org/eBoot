# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

#!/usr/bin/env python3
"""
sign_image.py — eBootloader Image Signing Tool

Signs an existing .eimg file with a digital signature.
Supports CRC32, SHA-256, and Ed25519 signing methods.

Usage:
    python sign_image.py --image firmware.eimg --method crc32
    python sign_image.py --image firmware.eimg --method sha256
    python sign_image.py --image firmware.eimg --method ed25519 --key private.pem
    python sign_image.py --image firmware.eimg --verify --key public.pem
    python sign_image.py --genkey --output keys/

Key Generation:
    python sign_image.py --genkey --output keys/
    Creates keys/private.pem and keys/public.pem (Ed25519 keypair)
    Also writes keys/public_key.hex, the value for -DEBLDR_PRODUCTION_KEY.
"""

import argparse
import hashlib
import struct
import sys
import zlib
from pathlib import Path

EOS_IMG_MAGIC = 0x454F5349
EOS_HASH_SIZE = 32
EOS_SIG_MAX_SIZE = 64

# Header layout (must match include/eos_image.h, which static-asserts these).
HDR_VERSION_OFFSET = 4
FLAGS_OFFSET = 24
HASH_OFFSET = 28
SIG_TYPE_OFFSET = 60
SIG_LEN_OFFSET = 61
SIGNATURE_OFFSET = 92
EOS_IMAGE_HDR_VERSION = 2

# Full header size: the 92-byte prefix plus the 64-byte signature field.
# sign_image.py reads/writes sig_type and sig_len at offsets 60-61,
# so any buffer shorter than this is not an image at all, whatever its
# header fields declare. (#240, #241, #242)
HEADER_SIZE = SIGNATURE_OFFSET + EOS_SIG_MAX_SIZE  # 156

# Bytes [0, SIGNED_LEN) of the header are covered by the Ed25519 signature:
# everything except the signature field itself. Signing hash[] alone would
# leave image_size, load_addr, entry_addr and flags unauthenticated.
SIGNED_LEN = SIGNATURE_OFFSET

IMG_FLAG_HASH_SHA256 = (1 << 6)

# The authenticated TLV area after the payload (include/eos_image.h,
# include/eos_image_tlv.h): tlv_len and tlv_hash sit in the signed prefix.
TLV_LEN_OFFSET = 62
TLV_HASH_OFFSET = 64
EOS_IMG_TLV_HASH_LEN = 28
EOS_TLV_INFO_SIZE = 4
EOS_TLV_MAX_SIZE = 512

SIG_NONE = 0
SIG_CRC32 = 1
SIG_SHA256 = 2
SIG_ED25519 = 3


def verify_header(data: bytes) -> dict:
    """Parse and verify an image header, return header fields."""
    # verify_header reads fields through flags at offset 24..28, so a
    # buffer shorter than 28 bytes is not a header at all. The old
    # guard (24) let 24-27 byte buffers through, where unpack_from
    # raised struct.error instead of this clean ValueError. (#234)
    if len(data) < HASH_OFFSET:
        raise ValueError("File too small for image header")

    magic = struct.unpack_from('<I', data, 0)[0]
    if magic != EOS_IMG_MAGIC:
        raise ValueError(f"Bad magic: 0x{magic:08X} (expected 0x{EOS_IMG_MAGIC:08X})")

    hdr_version, hdr_size = struct.unpack_from('<HH', data, 4)
    image_size, load_addr, entry_addr, image_version, flags = \
        struct.unpack_from('<IIIII', data, 8)

    return {
        'hdr_version': hdr_version,
        'hdr_size': hdr_size,
        'image_size': image_size,
        'load_addr': load_addr,
        'entry_addr': entry_addr,
        'image_version': image_version,
        'flags': flags,
    }


def _read_header(data: bytes) -> dict:
    """verify_header(), then insist the buffer holds the whole header.

    The magic and field checks come first, so a short buffer with the
    wrong magic still reports the bad magic.
    """
    hdr = verify_header(data)
    if len(data) < HEADER_SIZE:
        raise ValueError(
            f"File too small for image header (need {HEADER_SIZE} bytes, "
            f"got {len(data)})")
    return hdr


def sign_crc32(image_path: Path):
    """Update the CRC32 in the image header hash field."""
    data = bytearray(image_path.read_bytes())
    hdr = _read_header(data)
    hdr_size = hdr['hdr_size']
    image_size = hdr['image_size']

    payload = data[hdr_size:hdr_size + image_size]
    crc = zlib.crc32(bytes(payload)) & 0xFFFFFFFF

    struct.pack_into('<I', data, HASH_OFFSET, crc)

    data[SIG_TYPE_OFFSET] = SIG_CRC32
    data[SIG_LEN_OFFSET] = 0

    image_path.write_bytes(bytes(data))
    print(f"CRC32 signature applied: 0x{crc:08X}")


def sign_sha256(image_path: Path):
    """Compute SHA-256 hash and store in the header."""
    data = bytearray(image_path.read_bytes())
    hdr = _read_header(data)
    hdr_size = hdr['hdr_size']
    image_size = hdr['image_size']

    payload = data[hdr_size:hdr_size + image_size]
    sha = hashlib.sha256(bytes(payload)).digest()

    data[HASH_OFFSET:HASH_OFFSET + EOS_HASH_SIZE] = sha

    data[SIG_TYPE_OFFSET] = SIG_SHA256
    data[SIG_LEN_OFFSET] = 0

    flags = struct.unpack_from('<I', data, FLAGS_OFFSET)[0]
    flags |= IMG_FLAG_HASH_SHA256
    struct.pack_into('<I', data, FLAGS_OFFSET, flags)

    image_path.write_bytes(bytes(data))
    print(f"SHA-256 hash applied: {sha.hex()}")


def sign_ed25519(image_path: Path, key_path: Path):
    """Sign the image with Ed25519 using the provided private key."""
    try:
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
        from cryptography.hazmat.primitives import serialization
    except ImportError:
        print("Error: 'cryptography' package required for Ed25519 signing.", file=sys.stderr)
        print("Install with: pip install cryptography", file=sys.stderr)
        sys.exit(1)

    # Load private key
    key_data = key_path.read_bytes()
    try:
        private_key = serialization.load_pem_private_key(key_data, password=None)
    except Exception as e:
        print(f"Error loading private key: {e}", file=sys.stderr)
        sys.exit(1)

    if not isinstance(private_key, Ed25519PrivateKey):
        print("Error: key is not an Ed25519 private key", file=sys.stderr)
        sys.exit(1)

    data = bytearray(image_path.read_bytes())
    hdr = _read_header(data)
    hdr_size = hdr['hdr_size']
    image_size = hdr['image_size']

    # Compute SHA-256 hash of payload
    payload = data[hdr_size:hdr_size + image_size]
    sha = hashlib.sha256(bytes(payload)).digest()

    # Store SHA-256 hash in header
    data[HASH_OFFSET:HASH_OFFSET + EOS_HASH_SIZE] = sha

    # Set flags to indicate SHA-256 hash
    flags = struct.unpack_from('<I', data, FLAGS_OFFSET)[0]
    flags |= IMG_FLAG_HASH_SHA256
    struct.pack_into('<I', data, FLAGS_OFFSET, flags)

    # This header format signs the whole prefix.
    struct.pack_into('<H', data, HDR_VERSION_OFFSET, EOS_IMAGE_HDR_VERSION)

    # sig_type and sig_len are themselves inside the signed region, so they
    # have to be final before the signature is computed. Ed25519 signatures
    # are always 64 bytes, so sig_len is known up front.
    data[SIG_TYPE_OFFSET] = SIG_ED25519
    data[SIG_LEN_OFFSET] = EOS_SIG_MAX_SIZE

    # Sign the header prefix: everything except signature[] itself. This binds
    # image_size, load_addr, entry_addr, flags and the payload hash together,
    # so none of them can be changed without invalidating the signature.
    signature = private_key.sign(bytes(data[:SIGNED_LEN]))
    assert len(signature) == EOS_SIG_MAX_SIZE

    data[SIGNATURE_OFFSET:SIGNATURE_OFFSET + len(signature)] = signature

    image_path.write_bytes(bytes(data))
    print(f"Ed25519 signature applied:")
    print(f"  SHA-256: {sha.hex()}")
    print(f"  Signature: {signature.hex()}")


def _load_public_key(key_path: Path):
    """Load a verification key from either a public or a private PEM."""
    from cryptography.hazmat.primitives import serialization
    from cryptography.hazmat.primitives.asymmetric.ed25519 import (
        Ed25519PrivateKey,
    )

    key_data = key_path.read_bytes()
    try:
        return serialization.load_pem_public_key(key_data)
    except Exception:
        pass
    key = serialization.load_pem_private_key(key_data, password=None)
    if not isinstance(key, Ed25519PrivateKey):
        raise ValueError("key is not an Ed25519 key")
    return key.public_key()


def verify_image(image_path: Path, key_path: Path) -> int:
    """Verify an image's payload hash and Ed25519 signature.

    Returns a process exit code: 0 if the image verifies, 1 otherwise.
    """
    try:
        from cryptography.exceptions import InvalidSignature
    except ImportError:
        print("Error: 'cryptography' package required for verification.", file=sys.stderr)
        return 1

    data = image_path.read_bytes()
    hdr = _read_header(data)
    hdr_size = hdr['hdr_size']
    image_size = hdr['image_size']

    if len(data) < hdr_size + image_size:
        print(f"FAIL: file is {len(data)} bytes, header declares "
              f"{hdr_size + image_size}", file=sys.stderr)
        return 1

    print(f"Header version: {hdr['hdr_version']}")
    print(f"Payload:        {image_size} bytes at offset {hdr_size}")

    sig_type = data[SIG_TYPE_OFFSET]
    sig_len = data[SIG_LEN_OFFSET]
    stored_hash = data[HASH_OFFSET:HASH_OFFSET + EOS_HASH_SIZE]
    payload = data[hdr_size:hdr_size + image_size]

    # 1. Integrity — recompute whatever the flags say was used.
    if hdr['flags'] & IMG_FLAG_HASH_SHA256:
        computed = hashlib.sha256(payload).digest()
        if computed != stored_hash:
            print(f"FAIL: SHA-256 mismatch\n  stored:   {stored_hash.hex()}\n"
                  f"  computed: {computed.hex()}", file=sys.stderr)
            return 1
        print(f"SHA-256:        OK ({computed.hex()})")
    else:
        computed = zlib.crc32(payload) & 0xFFFFFFFF
        stored = struct.unpack_from('<I', data, HASH_OFFSET)[0]
        if computed != stored:
            print(f"FAIL: CRC32 mismatch (stored 0x{stored:08X}, "
                  f"computed 0x{computed:08X})", file=sys.stderr)
            return 1
        print(f"CRC32:          OK (0x{computed:08X})")

    # The TLV area carries the anti-rollback counter and nothing but tlv_hash
    # binds it to the signature, so the bootloader refuses an image whose area
    # does not match (core/rollback.c, eos_rollback_read_image_counter). Apply
    # the same rule; tlv_len == 0 means the image claims no area.
    tlv_len = struct.unpack_from('<H', data, TLV_LEN_OFFSET)[0]
    if tlv_len:
        tlv_offset = hdr_size + image_size
        tlv = data[tlv_offset:tlv_offset + tlv_len]
        if not EOS_TLV_INFO_SIZE <= tlv_len <= EOS_TLV_MAX_SIZE:
            print(f"FAIL: TLV area length {tlv_len} is outside "
                  f"[{EOS_TLV_INFO_SIZE}, {EOS_TLV_MAX_SIZE}]", file=sys.stderr)
            return 1
        if len(tlv) != tlv_len:
            print(f"FAIL: header declares a {tlv_len}-byte TLV area but the "
                  f"file holds {len(tlv)} bytes after the payload", file=sys.stderr)
            return 1
        stored_tlv_hash = data[TLV_HASH_OFFSET:TLV_HASH_OFFSET + EOS_IMG_TLV_HASH_LEN]
        if hashlib.sha256(tlv).digest()[:EOS_IMG_TLV_HASH_LEN] != stored_tlv_hash:
            print("FAIL: TLV area does not match tlv_hash in the header",
                  file=sys.stderr)
            return 1
        print(f"TLV area:       OK ({tlv_len} bytes)")

    # 2. Signature.
    #
    # Passing --key means "prove this image is signed by this key". Reporting
    # success for an image whose sig_type says CRC32 would let a downgraded
    # header pass the tool, so an unsigned image is a failure once a key is
    # supplied. (The bootloader rejects sig_type CRC32/SHA256/NONE outright in
    # eos_image_verify_signature(); this keeps the tool consistent with it.)
    if sig_type != SIG_ED25519:
        if key_path is None:
            print(f"Signature:      none (sig_type={sig_type}) — integrity only")
            return 0
        print(f"FAIL: expected an Ed25519 signature but sig_type is {sig_type}",
              file=sys.stderr)
        return 1

    if key_path is None:
        print("FAIL: image is Ed25519-signed but no --key was given", file=sys.stderr)
        return 1
    if sig_len != EOS_SIG_MAX_SIZE:
        print(f"FAIL: sig_len is {sig_len}, expected {EOS_SIG_MAX_SIZE}", file=sys.stderr)
        return 1
    if hdr['hdr_version'] < 2:
        print(f"FAIL: header version {hdr['hdr_version']} signs hash[] only; "
              f"re-sign to v{EOS_IMAGE_HDR_VERSION}", file=sys.stderr)
        return 1

    public_key = _load_public_key(key_path)
    signature = data[SIGNATURE_OFFSET:SIGNATURE_OFFSET + EOS_SIG_MAX_SIZE]

    try:
        public_key.verify(signature, data[:SIGNED_LEN])
    except InvalidSignature:
        print("FAIL: Ed25519 signature does not verify over the header prefix "
              f"(bytes 0..{SIGNED_LEN})", file=sys.stderr)
        return 1

    print(f"Ed25519:        OK (over header bytes 0..{SIGNED_LEN})")
    return 0


def generate_keypair(output_dir: Path):
    """Generate an Ed25519 keypair and save to files."""
    try:
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
        from cryptography.hazmat.primitives import serialization
    except ImportError:
        print("Error: 'cryptography' package required for key generation.", file=sys.stderr)
        print("Install with: pip install cryptography", file=sys.stderr)
        sys.exit(1)

    output_dir.mkdir(parents=True, exist_ok=True)

    # Generate keypair
    private_key = Ed25519PrivateKey.generate()
    public_key = private_key.public_key()

    # Save private key
    priv_path = output_dir / "private.pem"
    priv_pem = private_key.private_bytes(
        encoding=serialization.Encoding.PEM,
        format=serialization.PrivateFormat.PKCS8,
        encryption_algorithm=serialization.NoEncryption()
    )
    priv_path.write_bytes(priv_pem)
    print(f"Private key saved: {priv_path}")

    # Save public key
    pub_path = output_dir / "public.pem"
    pub_pem = public_key.public_bytes(
        encoding=serialization.Encoding.PEM,
        format=serialization.PublicFormat.SubjectPublicKeyInfo
    )
    pub_path.write_bytes(pub_pem)
    print(f"Public key saved: {pub_path}")

    # Extract raw public key bytes
    pub_raw = public_key.public_bytes(
        encoding=serialization.Encoding.Raw,
        format=serialization.PublicFormat.Raw
    )

    # The one artefact the build consumes. This used to write public_key.h
    # defining ebldr_default_pubkey[] -- a symbol nothing includes or links,
    # so a developer who followed the quickstart built firmware whose trust
    # anchor was still the RFC 8032 test key, with no error to say so. The
    # bootloader takes its anchor from -DEBLDR_PRODUCTION_KEY=<64 hex> at
    # configure time (cmake/ProductionKey.cmake, docs/key_lifecycle.md), and
    # that is what is written here.
    write_public_key_hex(pub_raw, output_dir / "public_key.hex")


def write_public_key_hex(pub_raw: bytes, path: Path):
    """Write the raw Ed25519 public key as 64 lowercase hex characters -- the
    exact value EBLDR_PRODUCTION_KEY takes -- and print the configure flag."""
    hex_key = pub_raw.hex()
    assert len(hex_key) == 64, len(hex_key)
    path.write_text(hex_key + "\n")
    print(f"Public key (hex) saved: {path}")
    print(f"Public key (hex): {hex_key}")
    print("Build the bootloader with this key as its trust anchor:")
    print("  cmake -B build -DEBLDR_BOARD=<board> -DCMAKE_BUILD_TYPE=Release \\")
    print(f"        -DEBLDR_PRODUCTION_KEY=$(cat {path})")
    print("See docs/key_lifecycle.md; compare this value against the .pub before storing it.")


def extract_pubkey(key_path: Path, output_path: Path):
    """Extract public key from a private key and generate C header."""
    try:
        from cryptography.hazmat.primitives import serialization
    except ImportError:
        print("Error: 'cryptography' package required.", file=sys.stderr)
        sys.exit(1)

    key_data = key_path.read_bytes()
    private_key = serialization.load_pem_private_key(key_data, password=None)
    public_key = private_key.public_key()

    pub_raw = public_key.public_bytes(
        encoding=serialization.Encoding.Raw,
        format=serialization.PublicFormat.Raw
    )

    write_public_key_hex(pub_raw, output_path)


def main():
    parser = argparse.ArgumentParser(description='eBootloader Image Signing Tool')
    parser.add_argument('--image', '-i', help='Image file (.eimg)')
    parser.add_argument('--method', '-m',
                        choices=['crc32', 'sha256', 'ed25519'],
                        help='Signing method')
    parser.add_argument('--key', '-k', help='Private key file (for ed25519)')
    parser.add_argument('--verify', action='store_true', help='Verify instead of sign')
    parser.add_argument('--genkey', action='store_true', help='Generate Ed25519 keypair')
    parser.add_argument('--extract-pubkey', help='Extract public key from private key')
    parser.add_argument('--output', '-o', help='Output directory (for --genkey) or file')

    args = parser.parse_args()

    if args.genkey:
        output_dir = Path(args.output) if args.output else Path('keys')
        generate_keypair(output_dir)
        return

    if args.extract_pubkey:
        key_path = Path(args.extract_pubkey)
        output_path = Path(args.output) if args.output else Path('public_key.hex')
        extract_pubkey(key_path, output_path)
        return

    if not args.image or not (args.method or args.verify):
        parser.print_help()
        sys.exit(1)

    image_path = Path(args.image)
    if not image_path.exists():
        print(f"Error: image not found: {args.image}", file=sys.stderr)
        sys.exit(1)

    try:
        if args.verify:
            sys.exit(verify_image(image_path, Path(args.key) if args.key else None))

        if args.method == 'crc32':
            sign_crc32(image_path)
        elif args.method == 'sha256':
            sign_sha256(image_path)
        elif args.method == 'ed25519':
            if not args.key:
                print("Error: --key required for ed25519 signing", file=sys.stderr)
                sys.exit(1)
            key_path = Path(args.key)
            if not key_path.exists():
                print(f"Error: key file not found: {args.key}", file=sys.stderr)
                sys.exit(1)
            sign_ed25519(image_path, key_path)
    except ValueError as e:
        # A short or corrupt image raises ValueError from verify_header
        # or the HEADER_SIZE check; report it cleanly, not as a
        # traceback. (#240)
        print(f"Error: {e}", file=sys.stderr)
        sys.exit(1)


if __name__ == '__main__':
    main()
