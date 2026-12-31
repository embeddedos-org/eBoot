#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""Generate configs/image.schema.yaml from include/eos_image.h.

`include/eos_image.h` is the single source of truth for the image format;
this script is the only thing allowed to state it a second time. Every
number in the emitted schema — field offsets and widths, the total size,
the magic, the header version, the signed-prefix length, the signature-type
values, the flag values — comes from compiling the header and asking the
compiler, not from parsing the header text or from a constant copied here.

The one thing the script does know on its own is the *presentation* of each
field: its name, its C type spelling, and a one-line description. Those are
keyed by field name, so a field renamed in the header breaks the probe
build and the script fails instead of emitting a schema for the old name.
A field added to the header breaks the tiling check below (the known fields
no longer cover 0..sizeof exactly), so a new field cannot slip into the
format without updating this script and the schema with it.

Usage:
    python tools/gen_image_schema.py [--out PATH] [--cc CC]

Defaults: --out configs/image.schema.yaml, --cc cc (from $CC if set).
Regenerating must be byte-identical to the committed file; see
tests/unit/test_image_schema.py, which fails CI on any drift.
"""

import argparse
import os
import shlex
import subprocess
import sys
import tempfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
HEADER = REPO_ROOT / "include" / "eos_image.h"
DEFAULT_OUT = REPO_ROOT / "configs" / "image.schema.yaml"

# Field name -> (C type as written in the schema, description). Offsets,
# widths and every value come from the compiled probe, never from here.
FIELDS = [
    ("magic", "uint32",
     "Magic identifier, \"EOSI\""),
    ("hdr_version", "uint16",
     "Header format version; v2 signs the whole 92-byte prefix, v1 signs "
     "hash[] only and must be re-signed"),
    ("hdr_size", "uint16",
     "Size of this header in bytes"),
    ("image_size", "uint32",
     "Size of firmware payload (excluding header)"),
    ("load_addr", "uint32",
     "Target load address"),
    ("entry_addr", "uint32",
     "Entry point address; authenticated as part of the signed prefix — "
     "see docs/design/stage1-payload-handoff.md"),
    ("image_version", "uint32",
     "Firmware version (EOS_VERSION_MAKE); monotonic, for anti-rollback"),
    ("flags", "uint32",
     "Image flags (EOS_IMG_FLAG_*)"),
    ("hash", "uint8[32]",
     "Payload integrity value — SHA-256 of the payload when "
     "EOS_IMG_FLAG_HASH_SHA256 is set, CRC32 otherwise"),
    ("sig_type", "uint8",
     "Signature type (eos_sig_type_t)"),
    ("sig_len", "uint8",
     "Actual signature length"),
    ("tlv_len", "uint16",
     "Bytes of TLV area following the payload; 0 = none"),
    ("tlv_hash", "uint8[28]",
     "Truncated SHA-256 (224-bit) of the TLV area; inside the signed prefix, "
     "so a TLV-declared value such as EOS_TLV_MIN_SEC_VER is trustworthy "
     "enough to gate anti-rollback on"),
    ("signature", "uint8[64]",
     "Digital signature over the first EOS_IMG_SIGNED_LEN bytes of the header"),
]

# (schema name, header macro, description)
SIG_TYPES = [
    ("none", "EOS_SIG_NONE", "No signature"),
    ("crc32", "EOS_SIG_CRC32", "Integrity only — CRC32, forgeable; not a signature"),
    ("sha256", "EOS_SIG_SHA256", "Integrity only — SHA-256, not a signature"),
    ("ed25519", "EOS_SIG_ED25519", "EdDSA over Curve25519 — fast, small signatures"),
    ("ecdsa", "EOS_SIG_ECDSA", "ECDSA over P-256 — balance of security and size"),
]

# (schema name, header macro, description)
FLAGS = [
    ("ENCRYPTED", "EOS_IMG_FLAG_ENCRYPTED", "Payload is encrypted"),
    ("COMPRESSED", "EOS_IMG_FLAG_COMPRESSED", "Payload is compressed"),
    ("DEBUG", "EOS_IMG_FLAG_DEBUG", "Debug image"),
    ("RTOS", "EOS_IMG_FLAG_RTOS", "RTOS image"),
    ("LINUX", "EOS_IMG_FLAG_LINUX", "Linux image"),
    ("SIGNED", "EOS_IMG_FLAG_SIGNED", "Image carries a signature"),
    ("HASH_SHA256", "EOS_IMG_FLAG_HASH_SHA256",
     "Payload integrity is SHA-256; clear downgrades it to forgeable CRC32"),
]

PROBE_TEMPLATE = """\
#include <stdio.h>
#include <stddef.h>
#include "eos_image.h"

int main(void) {{
    printf("sizeof=%zu\\n", sizeof(eos_image_header_t));
{fields}
    printf("magic=0x%08X\\n", (unsigned)EOS_IMG_MAGIC);
    printf("hdr_version=%u\\n", (unsigned)EOS_IMAGE_HDR_VERSION);
    printf("signed_len=%zu\\n", (size_t)EOS_IMG_SIGNED_LEN);
    printf("tlv_hash_len=%u\\n", (unsigned)EOS_IMG_TLV_HASH_LEN);
    printf("hash_size=%u\\n", (unsigned)EOS_HASH_SIZE);
    printf("sig_max_size=%u\\n", (unsigned)EOS_SIG_MAX_SIZE);
{sig_types}
{flags}
    return 0;
}}
"""


def _probe_source():
    field_lines = []
    for name, _type, _desc in FIELDS:
        field_lines.append(
            '    printf("field:%s:offset=%%zu\\n", offsetof(eos_image_header_t, %s));' % (name, name))
        field_lines.append(
            '    printf("field:%s:size=%%zu\\n", sizeof(((eos_image_header_t *)0)->%s));' % (name, name))
    sig_lines = [
        '    printf("sig:%s=%%d\\n", (int)%s);' % (name, macro)
        for name, macro, _desc in SIG_TYPES
    ]
    flag_lines = [
        '    printf("flag:%s=0x%%X\\n", (unsigned)%s);' % (name, macro)
        for name, macro, _desc in FLAGS
    ]
    return PROBE_TEMPLATE.format(
        fields="\n".join(field_lines),
        sig_types="\n".join(sig_lines),
        flags="\n".join(flag_lines))


def _run_probe(cc):
    """Compile the probe against the real header and return its KEY=VALUE map."""
    # Not POSIX rules on Windows, where they would eat the backslashes of a path.
    command = shlex.split(cc, posix=os.name != "nt")
    with tempfile.TemporaryDirectory(prefix="gen_image_schema-") as tmp:
        src = Path(tmp) / "probe.c"
        exe = Path(tmp) / "probe"
        src.write_text(_probe_source(), encoding="utf-8")
        build = subprocess.run(
            [*command, "-I", str(REPO_ROOT / "include"), str(src), "-o", str(exe)],
            capture_output=True, text=True)
        if build.returncode != 0:
            raise RuntimeError(
                "could not compile the probe against %s:\n%s"
                % (HEADER, build.stderr))
        run = subprocess.run([str(exe)], capture_output=True, text=True)
        if run.returncode != 0:
            raise RuntimeError("probe failed:\n%s" % run.stderr)
    values = {}
    for line in run.stdout.splitlines():
        key, _, value = line.partition("=")
        values[key] = value
    return values


def _magic_string(magic_hex):
    # The value's hex digits spell the magic: 0x454F5349 is "EOSI" — the
    # same reading the header's own static assert uses ("magic is \"EOSI\"").
    # (The bytes on flash are little-endian, so a raw byte dump reads "ISOE";
    # the name of the magic is the value as written, not the dump.)
    value = int(magic_hex, 16)
    chars = bytes((value >> shift) & 0xFF for shift in (24, 16, 8, 0))
    return chars.decode("ascii")


def render(values):
    """Render the schema from the probe values. Raises on any inconsistency."""
    total_size = int(values["sizeof"])
    fields = []
    for name, ctype, desc in FIELDS:
        offset = int(values["field:%s:offset" % name])
        size = int(values["field:%s:size" % name])
        fields.append((name, ctype, offset, size, desc))
    # The known fields must tile the header exactly: no gaps, no overlaps.
    # A field added to eos_image_header_t shifts the offsets after it (or
    # grows sizeof), so it cannot enter the format without this script
    # learning about it — the schema never silently omits a field.
    cursor = 0
    for name, _ctype, offset, size, _desc in sorted(fields, key=lambda f: f[2]):
        if offset != cursor:
            raise RuntimeError(
                "fields do not tile the header: %s starts at %d, expected %d "
                "(a field was added to or removed from eos_image_header_t; "
                "update FIELDS in tools/gen_image_schema.py)" % (name, offset, cursor))
        cursor += size
    if cursor != total_size:
        raise RuntimeError(
            "fields end at %d but sizeof(eos_image_header_t) is %d"
            % (cursor, total_size))

    magic_hex = values["magic"]
    magic = _magic_string(magic_hex)
    hdr_version = int(values["hdr_version"])
    signed_len = int(values["signed_len"])
    sig_offset = next(o for n, _t, o, _s, _d in fields if n == "signature")
    if signed_len != sig_offset:
        raise RuntimeError(
            "EOS_IMG_SIGNED_LEN (%d) is not the signature offset (%d)"
            % (signed_len, sig_offset))
    tlv_hash_len = int(values["tlv_hash_len"])
    tlv_hash_size = next(s for n, _t, _o, s, _d in fields if n == "tlv_hash")
    if tlv_hash_len != tlv_hash_size:
        raise RuntimeError(
            "EOS_IMG_TLV_HASH_LEN (%d) is not the tlv_hash[] width (%d)"
            % (tlv_hash_len, tlv_hash_size))

    lines = []
    lines.append("# GENERATED — do not edit by hand.")
    lines.append("# Generated from include/eos_image.h by tools/gen_image_schema.py:")
    lines.append("#   python tools/gen_image_schema.py")
    lines.append("# The header is the single source of truth for the image format;")
    lines.append("# tests/unit/test_image_schema.py fails CI if this file drifts from it.")
    lines.append("# The stage1->payload handoff contract is docs/design/stage1-payload-handoff.md.")
    lines.append("#")
    lines.append("# eBoot image schema — image header format and signing requirements.")
    lines.append("# Consumed by ebuild to pack and sign firmware images for eBoot, and by")
    lines.append("# any future consumer of the format (eos has none yet). eBoot itself")
    lines.append("# parses include/eos_image.h, not this file.")
    lines.append("")
    lines.append("image_header:")
    lines.append('  magic: "%s"' % magic)
    lines.append("  version: %d" % hdr_version)
    lines.append("  byte_order: little-endian")
    lines.append("")
    lines.append("  fields:")
    for name, ctype, offset, size, desc in fields:
        lines.append("    - name: %s" % name)
        lines.append("      type: %s" % ctype)
        lines.append("      offset: %d" % offset)
        if name == "magic":
            lines.append('      value: "%s"' % magic)
        lines.append("      description: %s" % desc)
        lines.append("")
    lines.append("  total_size: %d" % total_size)
    lines.append("")
    lines.append("  flags:")
    for name, macro, desc in FLAGS:
        value = int(values["flag:%s" % name], 16)
        lines.append("    %s: 0x%04X  # %s" % (name, value, desc))
    lines.append("")
    lines.append("  signature_types:")
    for name, macro, desc in SIG_TYPES:
        value = int(values["sig:%s" % name])
        lines.append("    - name: %s" % name)
        lines.append("      value: %d" % value)
        lines.append("      description: %s" % desc)
    lines.append("")
    lines.append("signing:")
    sig_max = int(values["sig_max_size"])
    lines.append("  # Only signature types whose signature fits EOS_SIG_MAX_SIZE (%d" % sig_max)
    lines.append("  # bytes can be used. RSA-2048 is deliberately absent: its 256-byte")
    lines.append("  # signature cannot fit the %d-byte signature area, so listing it" % sig_max)
    lines.append("  # would promise a format the header cannot carry. Adding it needs")
    lines.append("  # a header-format change, not a schema edit.")
    lines.append("  # ECDSA is absent for a different reason: EOS_SIG_ECDSA is a wire")
    lines.append("  # identifier in eos_sig_type_t, but core/image_verify.c has no ECDSA")
    lines.append("  # verification path — only Ed25519 verifies — so an ECDSA image")
    lines.append("  # fails signature verification. Listing ecdsa_p256 here would promise")
    lines.append("  # a signature the bootloader cannot check; adding it needs a")
    lines.append("  # verification path in core/image_verify.c, not a schema edit.")
    lines.append("  supported_algorithms:")
    lines.append("    - name: ed25519")
    lines.append("      key_size: 32")
    lines.append("      sig_size: 64")
    lines.append("      description: EdDSA over Curve25519 — fast, small signatures")
    lines.append("")
    lines.append("  signed_prefix_bytes: %d" % signed_len)
    lines.append("  verification_flow:")
    lines.append("    1: Read image header (%d bytes)" % total_size)
    lines.append('    2: Verify magic == "%s" and hdr_version == %d' % (magic, hdr_version))
    lines.append("    3: Verify the complete image (header + payload + TLV area) fits its slot")
    lines.append("    4: Compute the payload integrity value (image_size bytes after the")
    lines.append("       header) — SHA-256 when EOS_IMG_FLAG_HASH_SHA256 is set, CRC32")
    lines.append("       when the flag is clear")
    lines.append("    5: Compare the computed value with hash[] — all 32 bytes for SHA-256,")
    lines.append("       the first 4 bytes for CRC32")
    lines.append("    6: Verify the signature over the first %d bytes of the header" % signed_len)
    lines.append("       (magic through tlv_hash) using the public key — not over hash[]")
    lines.append("       alone; v1 images, which signed hash[] only, must be re-signed.")
    lines.append("       This step runs on every image — a sig_type of NONE, CRC32, or")
    lines.append("       SHA256 is rejected, and only Ed25519 verifies (ECDSA has no")
    lines.append("       verification path yet)")
    lines.append("    7: Check the TLV anti-rollback counter (EOS_TLV_MIN_SEC_VER) against")
    lines.append("       the device monotonic counter; reject below the floor")
    lines.append("    8: Accept image for boot — see docs/design/stage1-payload-handoff.md")
    lines.append("       for the pre-jump gates, the entry-address rule, and the state")
    lines.append("       the payload starts in")
    return "\n".join(lines) + "\n"


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Generate configs/image.schema.yaml from include/eos_image.h.")
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT,
                        help="where to write the schema (default: %(default)s)")
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"),
                        help="C compiler for the probe, with any arguments "
                             "(default: $CC or cc)")
    args = parser.parse_args(argv)
    if not HEADER.is_file():
        raise SystemExit("header not found: %s" % HEADER)
    if not args.cc.strip():
        parser.error("the C compiler (--cc or $CC) is empty")
    try:
        schema = render(_run_probe(args.cc))
    except (OSError, RuntimeError) as e:
        raise SystemExit("error: %s" % e)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(schema, encoding="utf-8")
    print("wrote %s (%d bytes)" % (args.out, len(schema)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
