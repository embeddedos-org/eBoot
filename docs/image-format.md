# eBoot Image Format

This page describes the byte layout of an eBoot firmware image: the 156-byte
header, the payload, and the optional TLV area that follows it. It also
describes which parts the signature and hashes cover, and how the host tools
build an image.

The source of truth is [`include/eos_image.h`](../include/eos_image.h), which
pins every field offset and width with static asserts. The TLV area is defined
in [`include/eos_image_tlv.h`](../include/eos_image_tlv.h) and parsed by
[`core/image_tlv.c`](../core/image_tlv.c). Constants such as `EOS_IMG_MAGIC`,
the flags and `eos_sig_type_t` are in [`include/eos_types.h`](../include/eos_types.h).

## Container Layout

```text
offset 0          hdr_size            hdr_size + image_size
│                 │                   │
├─────────────────┼───────────────────┼──────────────────────┤
│ eos_image_      │ payload           │ TLV area (optional)  │
│ header_t        │ image_size bytes  │ tlv_len bytes        │
│ 156 bytes       │                   │                      │
└─────────────────┴───────────────────┴──────────────────────┘
```

The image is stored at the start of a slot. The bootloader reads the payload
at `addr + hdr_size` (`core/image_verify.c`) and the TLV area at
`addr + hdr_size + image_size` (`core/rollback.c`). Every image the tools
produce has `hdr_size` = 156. The complete container must fit the slot:
`eos_image_fits_slot()` (`core/image_slot_bounds.c`) checks
`hdr_size + image_size + tlv_len <= slot_size` without overflow.

All multi-byte fields are little-endian as the tools write them. The
bootloader reads the header as a C struct in the target's native byte order.

## Header

`eos_image_header_t`, 156 bytes, version 2 (`EOS_IMAGE_HDR_VERSION`).

| Offset | Size | Field | Meaning |
|-------:|-----:|-------|---------|
| 0 | 4 | `magic` | `EOS_IMG_MAGIC` = `0x454F5349` ("EOSI" as a little-endian `uint32`; the bytes on disk are `49 53 4F 45`) |
| 4 | 2 | `hdr_version` | Header format version. 2 signs the whole prefix; 1 signed `hash[]` only |
| 6 | 2 | `hdr_size` | Size of the header in bytes; offset of the payload |
| 8 | 4 | `image_size` | Payload size in bytes, excluding header and TLV area |
| 12 | 4 | `load_addr` | Runtime load address; 0 = unset |
| 16 | 4 | `entry_addr` | Entry point |
| 20 | 4 | `image_version` | Firmware version, `EOS_VERSION_MAKE(major, minor, patch)`: major in bits 31-24, minor in 23-16, patch in 15-0 |
| 24 | 4 | `flags` | `EOS_IMG_FLAG_*` (see below) |
| 28 | 32 | `hash` | SHA-256 of the payload when `EOS_IMG_FLAG_HASH_SHA256` is set; otherwise the first 4 bytes hold a little-endian CRC32 of the payload |
| 60 | 1 | `sig_type` | `eos_sig_type_t` (see below) |
| 61 | 1 | `sig_len` | Signature length in bytes; 64 for Ed25519 |
| 62 | 2 | `tlv_len` | Bytes of TLV area after the payload; 0 = none |
| 64 | 28 | `tlv_hash` | First 28 bytes (224 bits) of the SHA-256 of the TLV area (`EOS_IMG_TLV_HASH_LEN`) |
| 92 | 64 | `signature` | Signature over header bytes 0..91 (`EOS_SIG_MAX_SIZE` = 64) |

### Header Checks

`eos_image_parse_header()` (`core/image_verify.c`) rejects a header when:

| Condition | Result |
|-----------|--------|
| Flash read fails | `EOS_ERR_FLASH` |
| `magic != EOS_IMG_MAGIC` | `EOS_ERR_NO_IMAGE` (slot treated as empty) |
| `hdr_version` is 0 or greater than 2 | `EOS_ERR_INVALID` |
| `hdr_size` < 156 or > 4096 | `EOS_ERR_INVALID` |
| `image_size` is 0 or > 16 MiB | `EOS_ERR_INVALID` |
| `load_addr != 0` and `load_addr + image_size` overflows, or `entry_addr` is outside `[load_addr, load_addr + image_size)` | `EOS_ERR_INVALID` |

A version 1 header still parses, but its signature does not verify, because
version 1 signed `hash[]` alone. It has to be re-signed.

### Flags

| Bit | Macro | Value | Used by |
|----:|-------|------:|---------|
| 0 | `EOS_IMG_FLAG_ENCRYPTED` | `0x0001` | `eos_secure_boot()` when `require_encryption` is set (see [Encrypted images](#encrypted-images)) |
| 1 | `EOS_IMG_FLAG_COMPRESSED` | `0x0002` | Defined; no reader in `core/`, `stage0/` or `stage1/` |
| 2 | `EOS_IMG_FLAG_DEBUG` | `0x0004` | Defined; no reader |
| 3 | `EOS_IMG_FLAG_RTOS` | `0x0008` | Defined; no reader |
| 4 | `EOS_IMG_FLAG_LINUX` | `0x0010` | Defined; no reader |
| 5 | `EOS_IMG_FLAG_SIGNED` | `0x0020` | Set by `tools/eos_sign.py`; the bootloader does not read it |
| 6 | `EOS_IMG_FLAG_HASH_SHA256` | `0x0040` | Selects SHA-256 instead of CRC32 for `hash[]` |

`flags` is inside the signed prefix, so `EOS_IMG_FLAG_HASH_SHA256` cannot be
cleared on a signed image to downgrade integrity checking to CRC32 without
breaking the signature.

### Signature Types

| Value | Name | Accepted by `eos_image_verify_signature()` |
|------:|------|---------------------------------------------|
| 0 | `EOS_SIG_NONE` | No (`EOS_ERR_SIGNATURE`) |
| 1 | `EOS_SIG_CRC32` | No; integrity only |
| 2 | `EOS_SIG_SHA256` | No; integrity only |
| 3 | `EOS_SIG_ED25519` | Yes, when `sig_len` is 64 and the signature verifies |
| 4 | `EOS_SIG_ECDSA` | No; there is no ECDSA verification path |

## What Is Covered by What

| Bytes | Covered by |
|-------|------------|
| Header 0..91 (`magic` through `tlv_hash`) | Ed25519 signature (`EOS_IMG_SIGNED_LEN` = 92) |
| Header 92..155 (`signature`) | Nothing; it is the signature |
| Payload | `hash[]`, which is inside the signed prefix |
| TLV area | `tlv_hash` over `tlv_len` bytes, which is inside the signed prefix |

The chain is: the signature authenticates the prefix, the prefix carries
`hash[]` and `tlv_hash`, and those two cover the payload and TLV area.

Verification order on the boot path (`stage1/jump_app.c`, also
`core/slot_manager.c` and recovery `VERIFY`):

1. `eos_image_parse_header()`.
2. `eos_image_fits_slot()` against the slot size.
3. `eos_image_verify_integrity()`: SHA-256 (computed twice) or CRC32 over
   `image_size` bytes at `addr + hdr_size`.
4. `eos_image_verify_signature()`: rejects types 0, 1, 2, 4 and unknown
   values; for Ed25519 takes the active key from the keystore
   (`EOS_ERR_KEY` if none) and verifies the 92-byte prefix twice.
5. `eos_rollback_read_image_counter()` and `eos_rollback_verify()`: the
   anti-rollback counter from the TLV area against the device floor
   (`stage1/jump_app.c`, `eos_secure_boot()` and the install path; not the
   slot scan or recovery `VERIFY`).

## TLV Area

```text
┌──────────────┬──────────────────────┬──────────────────────┬───
│ eos_tlv_info │ entry 0              │ entry 1              │ ...
│ magic  0x6907│ type  len  value pad │ type  len  value pad │
│ total_len    │ u16   u16  len  0-3  │                      │
└──────────────┴──────────────────────┴──────────────────────┴───
```

- `eos_tlv_info_t` (4 bytes): `magic` (`uint16`, `EOS_TLV_INFO_MAGIC` =
  `0x6907`) and `tlv_total_len` (`uint16`, bytes of the whole area including
  this header).
- `eos_tlv_entry_hdr_t` (4 bytes): `type` and `len`, both `uint16`, followed
  by `len` bytes of value.
- After each entry the parser rounds the offset up to a multiple of 4, so a
  value whose length is not a multiple of 4 must be followed by padding.
- An entry with `type` = 0 and `len` = 0 ends the list.

`eos_tlv_parse()` returns `EOS_ERR_NOT_FOUND` when the magic is absent (no TLV
area), `EOS_ERR_INVALID` when `tlv_total_len` is less than 4 or more than
`EOS_TLV_MAX_SIZE` (512), and stops at a truncated entry or after
`EOS_TLV_MAX_ENTRIES` (16) entries. `eos_tlv_find()` returns the first entry of
a type; `eos_tlv_read_data()` copies its value (`EOS_ERR_FULL` if the buffer is
too small).

### TLV Types

| Type | Macro | Value format | Read by the bootloader |
|-----:|-------|--------------|------------------------|
| `0x01` | `EOS_TLV_KEYHASH` | SHA-256 of the raw signing public key | No |
| `0x10` | `EOS_TLV_SHA256` | SHA-256 of the payload | No |
| `0x24` | `EOS_TLV_ED25519` | Defined; not produced by the tools | No |
| `0x40` | `EOS_TLV_DEPENDENCY` | Defined | No |
| `0x41` | `EOS_TLV_TARGET` | ASCII `<board_id>:stage-1`, no NUL | Bootloader-replacement images only (`core/bootloader_replace.c`) |
| `0x50` | `EOS_TLV_MIN_SEC_VER` | `uint32` security counter (exactly 4 bytes) | Anti-rollback (`core/rollback.c`, `core/bootloader_replace.c`) |
| `0x51` | `EOS_TLV_NONCE` | Defined | No |
| `0x60` | `EOS_TLV_ENC_AES256` | Defined | No |

### Anti-Rollback Counter

`eos_rollback_read_image_counter()` (`core/rollback.c`) returns the
`EOS_TLV_MIN_SEC_VER` value. It is not `image_version`: the two are different
scales, and only the TLV counter is compared with the device's monotonic
counter.

- `tlv_len` = 0: the image makes no claim; the counter is 0 and the TLV area is
  not read.
- `tlv_len` < 4 or > 512: `EOS_ERR_INVALID`.
- The SHA-256 of `tlv_len` bytes at the TLV address must match `tlv_hash`
  (constant-time compare); otherwise `EOS_ERR_INVALID`.
- No TLV magic, or no `EOS_TLV_MIN_SEC_VER` entry: counter 0.
- An `EOS_TLV_MIN_SEC_VER` entry whose `len` is not 4: `EOS_ERR_INVALID`.

The hash covers `tlv_len` bytes, but `eos_tlv_parse()` walks entries up to the
info header's own `tlv_total_len`; on master nothing in `core/rollback.c`
requires the two to be equal. The tools always write them equal. (Open PR #354
adds that check.)

## Building Images With the Tools

Three tools in `tools/` write this format. None of them writes an
`EOS_TLV_MIN_SEC_VER` entry, so images they produce carry an anti-rollback
counter of 0.

| Tool | Output | `hdr_version` | Integrity | Signature | TLV area |
|------|--------|--------------:|-----------|-----------|----------|
| `imgpack.py` | `[header][payload]` | 1 | CRC32 | none (`sig_type` 1) | none (`tlv_len` 0) |
| `sign_image.py --method crc32` | rewrites in place | unchanged | CRC32 | `sig_type` 1, `sig_len` 0 | unchanged |
| `sign_image.py --method sha256` | rewrites in place | unchanged | SHA-256, sets `HASH_SHA256` | `sig_type` 2, `sig_len` 0 | unchanged |
| `sign_image.py --method ed25519` | rewrites in place | set to 2 | SHA-256, sets `HASH_SHA256` | Ed25519 over bytes 0..91 | unchanged |
| `eos_sign.py sign` | `[header][payload][TLV]` | 2 | SHA-256 | Ed25519 over bytes 0..91 | `SHA256` and `KEYHASH` entries, bound by `tlv_len`/`tlv_hash` |

Only images with an Ed25519 signature boot or install. An image from
`imgpack.py` alone, or signed with `--method crc32` or `--method sha256`, is
rejected by `eos_image_verify_signature()`.

### imgpack.py and sign_image.py

`imgpack.py` packs a raw binary and computes its CRC32:

```bash
python tools/imgpack.py --input firmware.bin --output firmware.eimg \
    --version 1.0.0 --load-addr 0x08010000 --entry-addr 0x08010000 [--flags 0]
```

It enforces the same input rules as `eos_image_parse_header()`: 1 byte to
16 MiB, hexadecimal addresses that fit 32 bits, and an entry address inside
`[load_addr, load_addr + size)` when `load_addr` is not 0. `--version` must be
`major.minor.patch` with major and minor 0-255 and patch 0-65535. The output is
written atomically (temporary file, then rename). `--flags` is copied into the
header as given; `imgpack.py` always stores a CRC32 in `hash[]`, so setting
`EOS_IMG_FLAG_HASH_SHA256` (`0x40`) here produces an image that fails the
integrity check (open PR #278 makes `imgpack.py` refuse that bit).

`sign_image.py` then signs that file in place:

```bash
python tools/sign_image.py --genkey --output keys/           # private.pem, public.pem, public_key.hex
python tools/sign_image.py --image firmware.eimg --method ed25519 --key keys/private.pem
python tools/sign_image.py --image firmware.eimg --verify --key keys/public.pem
python tools/sign_image.py --extract-pubkey keys/private.pem --output public_key.hex
```

For Ed25519 it recomputes the SHA-256 of the payload, sets
`EOS_IMG_FLAG_HASH_SHA256`, sets `hdr_version` to 2, writes `sig_type` 3 and
`sig_len` 64 (both are inside the signed prefix, so they are written first),
then signs bytes 0..91. It does not create or change a TLV area or
`tlv_len`/`tlv_hash`. `--verify` checks the integrity value; with `--key` it
requires an Ed25519 signature over the prefix, and an Ed25519-signed image
without `--key` fails. It does not check the TLV area against
`tlv_len`/`tlv_hash` (open PR #348 adds that). `public_key.hex` is the
value for `-DEBLDR_PRODUCTION_KEY` (see [key_lifecycle.md](key_lifecycle.md)).
Signing and key generation need the `cryptography` package.

### eos_sign.py

`eos_sign.py` builds a signed image from a raw binary in one step:

```bash
python tools/eos_sign.py keygen --output eos_key        # eos_key_private.pem, _public.pem, _public.raw
python tools/eos_sign.py sign --key eos_key_private.pem --input firmware.bin \
    --output firmware.signed.bin [--version 0x00010000] [--entry 0x08020000] [--load 0x08020000]
python tools/eos_sign.py verify --key eos_key_public.pem --input firmware.signed.bin
```

`sign` builds the TLV area first (`SHA256` entry with the payload hash and
`KEYHASH` entry with the SHA-256 of the raw public key), stores its length and
truncated SHA-256 in `tlv_len` and `tlv_hash`, sets `EOS_IMG_FLAG_HASH_SHA256`
and `EOS_IMG_FLAG_SIGNED`, signs header bytes 0..91, and writes
`[header][payload][TLV]`. `--version`, `--entry` and `--load` accept any
integer literal (`int(x, 0)`) and are not range-checked against the payload as
`imgpack.py` does. `verify` requires `hdr_size` = 156 and checks the TLV area
against `tlv_hash`, the payload hash and the signature; it does not check
`hdr_version`, the size and entry rules, `flags` or `sig_type`/`sig_len` (open
PR #276 adds those checks to `sign` and `verify`).

## Schema File

[`configs/image.schema.yaml`](../configs/image.schema.yaml) is a generated,
machine-readable copy of the header layout, flags, signature types and
verification flow, for external packers. It is produced from
`include/eos_image.h` by `tools/gen_image_schema.py`, which compiles a probe
against the header and takes every offset, size and constant from the
compiler, and `tests/unit/test_image_schema.py` fails if it drifts. Do not
edit it by hand; change the header and regenerate:

```bash
python tools/gen_image_schema.py [--out configs/image.schema.yaml] [--cc gcc]
```

`--cc` defaults to `$CC`, or `cc` when that is unset.

eBoot itself does not read the schema.

## Encrypted Images

`EOS_IMG_FLAG_ENCRYPTED` and `EOS_TLV_ENC_AES256` are defined, but no tool sets
them and no boot path decrypts an image (`core/fw_decrypt.c` exists, but only
its unit test calls it). With `require_encryption` set, `eos_secure_boot()`
(`core/secure_boot.c`) refuses an image without the flag, and also refuses one
with the flag, because decryption is not implemented there. With
`require_encryption` clear, the flag is not checked at all, so an image that
carries it is verified and booted as if it were plaintext (open PR #273 makes
`eos_secure_boot()` refuse it).

## Related

- [Update flow](update-flow.md) — how an image is installed and activated.
- [Secure boot chain](secure_boot_chain.md).
- [Stage-1 to payload handoff](design/stage1-payload-handoff.md) — entry
  address rule and pre-jump gates.
