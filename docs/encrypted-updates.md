# Encrypted Updates

This page describes what eBoot provides for encrypted firmware images: the
AES-256-GCM decryption module, where it takes its key from, how the secure
boot policy treats encrypted images, and what is not implemented yet.

In short: [`core/fw_decrypt.c`](../core/fw_decrypt.c) is a working, tested
streaming AES-256-GCM decryptor, but nothing in the boot, install or recovery
paths calls it, the image format does not define where the nonce and tag are
stored, and no host tool produces an encrypted image. An encrypted image
cannot be booted or installed today.

## Status

| Piece | State |
|-------|-------|
| AES-256-GCM decrypt API (`include/eos_fw_decrypt.h`) | Implemented in software; checked against reference vectors in `tests/unit/test_fw_decrypt.c` |
| Key source | OTP offset `0x200`, 32 bytes, read through `eos_hal_otp_read()` |
| Image flag | `EOS_IMG_FLAG_ENCRYPTED` (`0x0001`) is defined in `include/eos_types.h` |
| Nonce and tag location in the image | Not defined. `EOS_TLV_NONCE` (`0x51`) and `EOS_TLV_ENC_AES256` (`0x60`) exist in `include/eos_image_tlv.h`, but no code reads or writes them |
| Boot path (`stage1/jump_app.c`) | Does not check the flag and does not decrypt |
| `eos_secure_boot()` with `require_encryption` | Refuses every image (see [Secure boot policy](#secure-boot-policy)) |
| Install path (`eos_fw_update_*`) and UART transports | Do not decrypt; they write the bytes as received |
| Recovery mode | Does not decrypt |
| Host tools | No tool encrypts an image. `tools/eos_sign.py` defines `IMG_FLAG_ENCRYPTED` but never sets it; `tools/imgpack.py --flags` can set the bit only as a raw value |
| Hardware AES (`hw_aes_decrypt` board op) | Deliberately not used (see [Hardware AES](#hardware-aes)) |

## Decryption API

Declared in [`include/eos_fw_decrypt.h`](../include/eos_fw_decrypt.h).

| Constant | Value |
|----------|------:|
| `EOS_AES_KEY_SIZE` | 32 |
| `EOS_AES_IV_SIZE` | 12 |
| `EOS_AES_TAG_SIZE` | 16 |
| `EOS_AES_BLOCK_SIZE` | 16 |

| Function | Behavior | Returns |
|----------|----------|---------|
| `eos_fw_decrypt_init(ctx, iv)` | Zeroes `ctx`, reads the 32-byte key from OTP offset `0x200`, rejects an all-zero key, copies the 12-byte IV, computes the GHASH subkey H = AES-K(0^128). | `EOS_OK`; `EOS_ERR_INVALID` for a NULL argument; `EOS_ERR_NOT_SUPPORTED` if the OTP read fails (no `otp_read` op, or the board refuses the range); `EOS_ERR_KEY` if the key is all zeros |
| `eos_fw_decrypt_update(ctx, data, len)` | Feeds the ciphertext into GHASH, then decrypts `data` in place with AES-256-CTR. Chunks may be any length, including lengths that are not multiples of 16; the result does not depend on how the stream is split. | `EOS_OK`; `EOS_ERR_INVALID` for a NULL argument or an uninitialized context |
| `eos_fw_decrypt_final(ctx, expected_tag)` | Completes GHASH with the length block, computes the tag, compares it with `expected_tag` in constant time, then wipes the context. | `EOS_OK` if the tag matches; `EOS_ERR_DECRYPT` if not; `EOS_ERR_INVALID` for a NULL argument or an uninitialized context |
| `eos_fw_decrypt_cleanup(ctx)` | Overwrites the whole context, including the key, with zeros. | none |

`eos_fw_decrypt_ctx_t` holds the key, IV, computed tag, GHASH subkey and
accumulator, a `uint32_t bytes_processed` count, and an `initialized` flag.
The expanded AES key schedule is built on the stack for each call and wiped
before the call returns.

### Usage

```c
#include "eos_fw_decrypt.h"

/* iv and tag come from wherever the caller stores them: the image
 * format does not define a location yet. */
int decrypt_image(uint8_t *buf, size_t len,
                  const uint8_t iv[EOS_AES_IV_SIZE],
                  const uint8_t tag[EOS_AES_TAG_SIZE])
{
    eos_fw_decrypt_ctx_t ctx;
    int rc = eos_fw_decrypt_init(&ctx, iv);
    if (rc != EOS_OK) return rc;

    rc = eos_fw_decrypt_update(&ctx, buf, len);   /* may be called per chunk */
    if (rc != EOS_OK) {
        eos_fw_decrypt_cleanup(&ctx);
        return rc;
    }

    /* Wipes ctx on both outcomes. buf must not be used unless this is EOS_OK. */
    return eos_fw_decrypt_final(&ctx, tag);
}
```

`eos_fw_decrypt_update()` writes plaintext before the tag has been checked.
A caller must treat the decrypted bytes as untrusted, and must not execute or
commit them, until `eos_fw_decrypt_final()` returns `EOS_OK`.

## GCM Parameters

The construction is standard AES-256-GCM with a 96-bit IV and no additional
authenticated data:

| Item | Value |
|------|-------|
| Key | 256 bits from OTP |
| IV | 12 bytes, supplied by the caller |
| Pre-counter block J0 | `IV || 00 00 00 01`; AES-K(J0) masks the tag |
| Data counter | starts at 2: block *n* (from 0) uses `IV || BE32(n + 2)` |
| AAD | none (AAD length 0 in the length block) |
| Length block | `BE64(0) || BE64(ciphertext bits)` |
| Tag | 16 bytes, `GHASH ^ AES-K(J0)`, full length compared |
| Maximum stream | `bytes_processed` is a `uint32_t`, so at most 4 GiB - 1 bytes |

An image encrypted with any AES-256-GCM implementation using these
parameters (for example `cryptography.hazmat.primitives.ciphers.aead.AESGCM`
with a 12-byte nonce and `associated_data=None`) produces ciphertext and a tag
that this module accepts; the reference vectors in
`tests/unit/test_fw_decrypt.c` were produced that way. The returned tag must be
split from the ciphertext: `AESGCM.encrypt()` appends it to the end.

## Key Source

`eos_fw_decrypt_init()` reads the key with
`eos_hal_otp_read(0x200, key, 32)` (`OTP_FW_KEY_OFFSET` in
`core/fw_decrypt.c`). There is no compiled-in or keystore fallback.

- An all-zero key is refused with `EOS_ERR_KEY`, as an unprovisioned key.
  An all-`0xFF` key (erased fuses on some parts) is not refused (open PR
  #352 would refuse it).
- In this repository only `boards/stm32f4` implements `otp_read`, and its OTP
  area is 512 bytes (`STM32F4_OTP_SIZE`). A read of 32 bytes at `0x200` is
  outside that area, so on STM32F4 `eos_fw_decrypt_init()` returns
  `EOS_ERR_NOT_SUPPORTED`. Every other board has no `otp_read` op and returns
  the same.
- The OTP map in [key_lifecycle.md](key_lifecycle.md) does not list this
  field, and no provisioning tool writes it.

## Secure Boot Policy

`eos_secure_boot()` (`core/secure_boot.c`) takes an
`eos_secure_boot_config_t` whose `require_encryption` field asks for encrypted
images only. Step 6 of the chain, after integrity, signature and
anti-rollback checks, applies it:

| `require_encryption` | `EOS_IMG_FLAG_ENCRYPTED` | Result |
|----------------------|--------------------------|--------|
| false | either | Step skipped; the flag is ignored and nothing is decrypted, so a flagged image passes this step |
| true | clear | `EOS_SBOOT_ERR_DECRYPT` (a plaintext image does not satisfy the policy) |
| true | set | `EOS_SBOOT_ERR_DECRYPT` (decryption is not implemented here, so the image cannot be verified) |

Both refusals are recorded in the attestation log. Open PR #273 would also
refuse a flagged image when `require_encryption` is false. Setting
`require_encryption` therefore makes `eos_secure_boot()` fail for every image.
The stage-1 boot path (`stage1/jump_app.c`) does not call `eos_secure_boot()`
and does not look at `EOS_IMG_FLAG_ENCRYPTED`.

The header's `hash` field covers the `image_size` payload bytes as stored in
the slot, and the signature covers the header prefix, which includes `hash`
(see [`include/eos_image.h`](../include/eos_image.h)). For an encrypted
payload those are the ciphertext bytes; the format does not define a hash or
signature over the plaintext.

## Producing an Encrypted Image

Not supported by the tools in this repository. `tools/imgpack.py`,
`tools/sign_image.py` and `tools/eos_sign.py` have no encryption option and do
not write `EOS_TLV_NONCE` or `EOS_TLV_ENC_AES256` entries. None of them sets
`EOS_IMG_FLAG_ENCRYPTED` on its own; `imgpack.py --flags 0x1` sets the bit as a
raw value without encrypting anything. Because no reader for an encrypted image exists
either, there is no defined format to target.

## Hardware AES

`eos_board_ops_t` has a `hw_aes_decrypt` op, `(key, key_len, iv, in, out,
len)`. `eos_fw_decrypt_update()` does not use it: that one-shot signature has
no block-counter position and returns no GHASH state, so a second chunk would
reuse the first chunk's keystream and the tag could not be computed. No
in-tree board implements the op. Using hardware AES needs a hook that takes a
block offset and either exposes the GHASH state or performs the whole GCM
operation including the tag.

## Testing

`tests/unit/test_fw_decrypt.c` (CTest name `test_fw_decrypt`) runs the
decryptor against AES-256-GCM vectors (16, 20 and 32 bytes, 96-bit IV, no AAD)
generated with Python `cryptography`, including streams split on boundaries
that are not multiples of 16, with the key supplied by a simulated `otp_read`.

```bash
cmake -S . -B build -DEBLDR_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build -R test_fw_decrypt --output-on-failure
```

## Limitations

- No boot, install or recovery path decrypts an image.
- No defined on-image location for the IV and tag, and no tool support.
- The key offset `0x200` is outside the only in-tree OTP implementation.
- Plaintext is released before the tag is checked; callers must buffer or
  hold it until `eos_fw_decrypt_final()` succeeds.
- The AES implementation is table-based software and is not written to be
  constant-time with respect to cache timing.
