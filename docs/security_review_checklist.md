# Security Review Checklist — eBootloader

> **Purpose:** Mandatory checklist for pull requests that modify eBootloader security-critical code.
>
> **Scope:** All changes to `core/`, `stage0/`, `stage1/`, `hal/`, `include/`, `boards/`, `tools/sign_image.py`, `tools/eos_sign.py`, and any file touching crypto, image verification, boot control, or recovery.

---

## How to Use

Copy this checklist into the PR description. Check each item that applies. Items marked **[REQUIRED]** must be checked for every PR. Items marked **[IF APPLICABLE]** only need to be checked when the PR touches that area.

---

## 1. Cryptographic Operations

- [ ] **[REQUIRED]** All crypto function return codes are checked (no ignored `int` returns from `eos_crypto_*` functions)
- [ ] **[REQUIRED]** No use of `memcmp()` for comparing hashes, signatures, MACs, or other secret-derived values — use constant-time comparison (`eos_crypto_safe_compare()` in `core/crypto_boot.c`, which returns 0 on match; it is not declared in a header, so callers declare it `extern`)
- [ ] **[IF APPLICABLE]** Hash computations use the streaming API (`eos_sha256_init` → `eos_sha256_update` → `eos_sha256_final`) for large data to avoid stack-allocated copies
- [ ] **[IF APPLICABLE]** Signature verification follows hash-then-verify order: `eos_image_verify_integrity()` before `eos_image_verify_signature()`
- [ ] **[IF APPLICABLE]** No custom crypto implementations — use `eos_crypto_boot.h` APIs or approved libraries
- [ ] **[IF APPLICABLE]** Key material is never logged, printed, or transmitted over UART (including in debug builds)

---

## 2. Buffer Safety

- [ ] **[REQUIRED]** All buffer sizes are validated before read/write operations — no unchecked `len` parameters
- [ ] **[REQUIRED]** No stack-based variable-length arrays (VLAs) — all stack allocations use compile-time constants
- [ ] **[REQUIRED]** Array indices are bounds-checked before access
- [ ] **[IF APPLICABLE]** Flash read/write operations validate address ranges against slot boundaries (`eos_hal_slot_addr()` / `eos_hal_slot_size()`; for recovery writes, `eos_recovery_write_in_range()`)
- [ ] **[IF APPLICABLE]** UART receive operations use bounded length from `eos_hal_uart_recv()` — never trust length fields from incoming packets without validation
- [ ] **[IF APPLICABLE]** Image header fields `hdr_size`, `image_size` and `tlv_len` are validated against slot size (`eos_image_fits_slot()`) before any read of the payload or TLV area
- [ ] **[IF APPLICABLE]** String operations use length-bounded variants (`strncpy`, `snprintf`) — no `strcpy`, `sprintf`, `strcat`

---

## 3. Memory and Secret Handling

- [ ] **[REQUIRED]** Secrets (keys, hashes, intermediate crypto state) are zeroed after use with a volatile-qualified or compiler-barrier-protected memset to prevent dead-store elimination
- [ ] **[REQUIRED]** No heap allocation (`malloc`, `calloc`, `realloc`, `free`) — all memory is statically allocated or stack-allocated with fixed sizes
- [ ] **[IF APPLICABLE]** `eos_sha256_ctx_t` structures are zeroed after `eos_sha256_final()` completes
- [ ] **[IF APPLICABLE]** Signature buffers on the stack are zeroed before function return
- [ ] **[IF APPLICABLE]** No sensitive data stored in `eos_bootctl_t` reserved fields

**Recommended pattern for secret zeroing** (there is no shared helper in `include/`; `core/fw_decrypt.c` has a file-local `secure_zero()`, and `core/recovery.c` zeroes its OTP secret through a `volatile` pointer inline):

```c
static inline void eos_secure_zero(void *ptr, size_t len) {
    volatile uint8_t *p = (volatile uint8_t *)ptr;
    while (len--) *p++ = 0;
}
```

---

## 4. HAL Function Pointer Safety

- [ ] **[REQUIRED]** All `eos_board_ops_t` function pointers are NULL-checked before invocation in the `eos_hal_*` wrappers (`hal/hal_core.c`)
- [ ] **[REQUIRED]** `eos_hal_get_ops()` return value is checked for NULL before dereferencing
- [ ] **[IF APPLICABLE]** New HAL functions added to `eos_board_ops_t` have corresponding NULL-safe wrappers in `hal/hal_core.c`, declared in `include/eos_hal.h`
- [ ] **[IF APPLICABLE]** Board implementations (`boards/`) initialize all required function pointers — no uninitialized members in the ops struct

---

## 5. Flash and Metadata Integrity

- [ ] **[REQUIRED]** Boot control block writes use the anti-tearing sequence in `eos_bootctl_save()` (`core/bootctl.c`): compute CRC → erase primary → write primary → erase backup → write backup, returning `EOS_ERR_FLASH` on the first failed step
- [ ] **[REQUIRED]** `eos_bootctl_save()` is used instead of raw flash writes for boot control updates
- [ ] **[IF APPLICABLE]** New persistent metadata fields include CRC coverage — `eos_bootctl_t.crc32` is recomputed after any field modification
- [ ] **[IF APPLICABLE]** Flash erase operations validate the target address is within the intended region (not overlapping bootloader or other protected regions)
- [ ] **[IF APPLICABLE]** Image write operations do not span slot boundaries
- [ ] **[IF APPLICABLE]** Power-loss safety is documented for any new multi-step flash update sequence

---

## 6. Image Header and Verification

- [ ] **[IF APPLICABLE]** `eos_image_parse_header()` validates magic number, header version, and header size before populating the output structure
- [ ] **[IF APPLICABLE]** Image verification follows the order used in `stage1/jump_app.c`: parse header (`eos_image_parse_header()`) → bounds (`eos_image_fits_slot()`) → integrity (`eos_image_verify_integrity()`) → signature (`eos_image_verify_signature()`) → anti-rollback (`eos_rollback_read_image_counter()`, `eos_rollback_verify()`)
- [ ] **[REQUIRED]** Verification fails closed on I/O error — a flash read that fails is propagated as an error, never folded into a computed digest or CRC. Use `eos_crc32_checked()`, not `eos_crc32()`, anywhere the result decides whether an image is intact
- [ ] **[IF APPLICABLE]** The anti-rollback check (`eos_rollback_verify()` against the image's authenticated `EOS_TLV_MIN_SEC_VER`, `core/rollback.c`) is not bypassed for any boot or install path, and still fails closed on a board without a monotonic counter unless `EBLDR_ALLOW_NO_ROLLBACK_COUNTER` is defined. `eos_image_check_version()` compares `image_version` only and is not the anti-rollback check
- [ ] **[REQUIRED]** Any header field the bootloader acts on lies inside the signed prefix (`EOS_IMG_SIGNED_LEN`). Adding a field after `signature[]` leaves it unauthenticated
- [ ] **[REQUIRED]** Signature verification covers the header prefix, not `hash[]` alone — signing only the payload hash leaves `flags`, `load_addr`, `entry_addr` and `image_size` free to edit
- [ ] **[IF APPLICABLE]** The image header layout is not changed silently: `eos_image_header_t` has no reserved bytes left (`tlv_len` and `tlv_hash` took them), every offset and size is pinned by `EOS_IMG_STATIC_ASSERT` in `include/eos_image.h` and by `tests/unit/test_image_abi.c`, and a layout change needs a new `EOS_IMAGE_HDR_VERSION` plus matching changes in the signing tools
- [ ] **[IF APPLICABLE]** `sign_image.py` changes are tested with its `--verify` flag against known-good test vectors (`tests/unit/test_sign_image.py`); `eos_sign.py` changes are tested with `eos_sign.py verify` and `tests/unit/test_eos_sign_payload_offset.py`

---

## 7. Recovery Protocol

- [ ] **[IF APPLICABLE]** New UART commands validate all packet fields (cmd, slot, len, offset) before processing
- [ ] **[IF APPLICABLE]** WRITE command validates offset + length does not exceed slot size (`eos_recovery_write_in_range()`, also called by `tests/unit/test_recovery.c`)
- [ ] **[IF APPLICABLE]** ERASE and WRITE accept only `EOS_SLOT_A` and `EOS_SLOT_B`
- [ ] **[IF APPLICABLE]** Destructive commands (ERASE, WRITE, VERIFY, BOOT, FACTORY, LOG) stay in `cmd_requires_auth()` so they run only after AUTH succeeds. FACTORY (0x09) currently executes on a single authenticated packet; there is no separate confirmation sequence
- [ ] **[IF APPLICABLE]** Recovery operations are logged to the boot log (today: recovery entry, AUTH results and FACTORY results are logged; ERASE and WRITE are not)

---

## 8. Compliance and Headers

- [ ] **[REQUIRED]** All new source files (`.c`, `.h`) include the SPDX license header:
  ```c
  // SPDX-License-Identifier: MIT
  // Copyright (c) 2026 EoS Project
  ```
- [ ] **[REQUIRED]** All new header files include the ISO compliance comment:
  ```c
  // ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
  ```
- [ ] **[REQUIRED]** Include guards use the `EOS_<FILENAME>_H` pattern matching existing headers

---

## 9. Testing

- [ ] **[REQUIRED]** New code has corresponding unit tests in `tests/`
- [ ] **[REQUIRED]** Security-critical code paths have both positive (valid input) and negative (invalid input, boundary conditions) test cases
- [ ] **[IF APPLICABLE]** Crypto functions are tested against known-answer test vectors (e.g., NIST CAVP for SHA-256, RFC 8032 for Ed25519)
- [ ] **[IF APPLICABLE]** Flash operations are tested with simulated flash (mock HAL) including error injection (read failure, write failure, erase failure)
- [ ] **[IF APPLICABLE]** Boot control state machine changes are tested with all valid state transitions
- [ ] **[IF APPLICABLE]** Image verification is tested with corrupted headers, truncated payloads, wrong signatures, and version rollback attempts

---

## 10. Build and Toolchain

- [ ] **[REQUIRED]** No new compiler warnings introduced under `-Wall -Wextra` (set in `CMakeLists.txt`; no build sets `-Werror`, apart from `-Werror=format` on the test executables in `tests/CMakeLists.txt`)
- [ ] **[REQUIRED]** Code compiles cleanly on all CI targets: host Linux x86_64 with tests (`ci.yml`, `build.yml`), STM32F4 / Cortex-M4 cross build (`ci.yml`, `build.yml`), Cortex-R5 stage-0 startup assembly linked against stubs, no C sources (`build.yml`), and the nightly aarch64, riscv64 and arm-none-eabi core-library cross builds (`nightly.yml`)
- [ ] **[IF APPLICABLE]** No new dependencies introduced without security review
- [ ] **[IF APPLICABLE]** `CMakeLists.txt` changes do not weaken compiler security flags (`EBLDR_HARDENING`: `-fstack-protector-strong -D_FORTIFY_SOURCE=2`) or the release gates (`EBLDR_PRODUCTION_KEY`, `EBLDR_ALLOW_DEV_KEY`, `EBLDR_ALLOW_NO_ROLLBACK_COUNTER`)
- [ ] **[IF APPLICABLE]** Static analysis passes without new warnings: cppcheck runs in `ci.yml` (`--enable=all --error-exitcode=1`) and `build.yml`. `ci.yml` installs clang-tidy but runs no clang-tidy step

---

## 11. Documentation

- [ ] **[IF APPLICABLE]** New security-relevant APIs have Doxygen `@brief`, `@param`, and `@return` documentation
- [ ] **[IF APPLICABLE]** Security design decisions are documented in `docs/security.md` or relevant doc
- [ ] **[IF APPLICABLE]** Threat model (`docs/threat_model.md`) is updated if new attack surfaces are introduced
- [ ] **[IF APPLICABLE]** Architecture diagram (`docs/architecture.md`) is updated if boot flow changes

---

## Quick Reference: Common Mistakes

| Mistake | Correct Pattern |
|---|---|
| `if (memcmp(hash_a, hash_b, 32) == 0)` | `if (eos_crypto_safe_compare(hash_a, hash_b, 32) == 0)` |
| `memset(ctx, 0, sizeof(*ctx))` (may be optimized out) | `eos_secure_zero(ctx, sizeof(*ctx))` (the pattern in section 3) |
| `uint8_t buf[len]` (VLA on stack) | `uint8_t buf[MAX_BUF_SIZE]` (fixed-size) |
| `ops->flash_write(addr, data, len)` (no NULL check) | `if (ops && ops->flash_write) ops->flash_write(...)` |
| `eos_image_verify_signature(&hdr)` (return ignored) | `rc = eos_image_verify_signature(&hdr); if (rc != EOS_OK) return rc;` |
| `crc = eos_crc32(addr, len)` (read failure becomes `0`) | `if (eos_crc32_checked(addr, len, &crc) != EOS_OK) return EOS_ERR_FLASH;` |
| `verify_signature(hdr->hash, 32, ...)` (metadata unsigned) | `verify_signature((const uint8_t *)hdr, EOS_IMG_SIGNED_LEN, ...)` |
| `sprintf(buf, "version: %d", ver)` | `snprintf(buf, sizeof(buf), "version: %d", ver)` |

---

## References

- [Security Model](security.md)
- [Threat Model](threat_model.md)
- [Architecture](architecture.md)
- [Key Lifecycle](key_lifecycle.md)
