# eBootloader Security Model

## Phased Security Approach

eBootloader uses an incremental security model. The idea is to start
with a correct, simple system and layer complexity only when needed.

The phases below describe the order in which protections were designed.
Several Phase 2 and Phase 3 items are now in the code; the
[Implementation Status](#implementation-status) tables say which, and how
far each one goes.

## Phase 1: Minimum Viable Protection

Available in the codebase.

### CRC32 Integrity Checks
- An image whose header does not set `EOS_IMG_FLAG_HASH_SHA256` carries a
  CRC32 in the first four bytes of its `hash` field, and
  `eos_image_verify_integrity()` checks it (`core/image_verify.c`)
- CRC32 alone is not enough to boot: every boot and install path also
  requires an Ed25519 signature (Phase 2), and the signature covers `flags`,
  so the SHA-256 flag cannot be cleared to downgrade an image to CRC32
- Boot control blocks carry a CRC32 to detect corruption

### Version Comparison
- Image headers include a version field (`image_version`, built with
  `EOS_VERSION_MAKE`)
- `eos_image_check_version()` compares two versions; the boot path does not
  use it for anti-rollback (see Anti-Rollback Counters below). Only
  `eos_secure_boot()` calls it, when `cfg->min_version` is non-zero
- Firmware services expose version info to the application

### Redundant Metadata
- Boot control block is stored in two independent flash sectors
- If the primary copy is corrupt, the backup is used; if both fail, a
  version-1 copy is migrated if present, otherwise defaults are loaded
- Both copies are written on every metadata update (`eos_bootctl_save()`)

### Anti-Tearing Writes
- Write sequence: compute CRC → erase primary → write primary → erase backup → write backup
- Power loss at any point leaves at least one valid copy

## Phase 2: Production-Grade Protection

Implemented; see the status table for limits.

### SHA-256 Image Hash
- Images with `EOS_IMG_FLAG_HASH_SHA256` carry a SHA-256 of the payload in
  the header `hash` field
- `sign_image.py --method sha256` and `tools/eos_sign.py` generate it
- `eos_crypto_verify_image()` streams the payload from flash, recomputes the
  hash and compares in constant time; a flash read error fails the check

### Ed25519 Signature Verification
- The image header has a 64-byte signature field; `sig_type` selects the
  algorithm, and only `EOS_SIG_ED25519` is accepted (`EOS_SIG_ECDSA` is
  defined but refused)
- The signature covers the first `EOS_IMG_SIGNED_LEN` (92) bytes of the
  header, which include the payload hash, sizes, addresses, flags and the
  TLV length and hash
- The public key comes from `eos_keystore_init()`: OTP key slots on boards
  with OTP (STM32F4), otherwise a key compiled into `eboot_core` — the
  production key from `EBLDR_PRODUCTION_KEY`, or the RFC 8032 test key in
  development builds. See [Key Lifecycle](key_lifecycle.md)
- Signature verification happens in `eos_image_verify_signature()`, which
  every boot, install and recovery-verify path calls. There is no build
  option that turns it off

### Anti-Rollback Counters
- The image declares a security counter in the `EOS_TLV_MIN_SEC_VER` TLV,
  authenticated through `tlv_len`/`tlv_hash` in the signed header prefix
- The device floor is the board's monotonic counter (`monotonic_read` /
  `monotonic_increment`); on STM32F4 it is a 32-step fuse bitmap in OTP
- `eos_rollback_verify()` refuses an image below the floor, and refuses
  every image on a board with no counter unless the build sets
  `EBLDR_ALLOW_NO_ROLLBACK_COUNTER` (allowed only for Debug and host builds)
- The floor is raised by `eos_rollback_commit()` when an image is confirmed,
  not when it is first booted. See [Secure Boot Chain](secure_boot_chain.md) §4

## Phase 3: Advanced Security

### Payload Encryption
- `core/fw_decrypt.c` implements streaming AES-256-GCM decryption, with the
  key read from OTP offset `0x200`
- No boot or update path calls it. `eos_secure_boot()` with
  `require_encryption` refuses every image, encrypted or not
- `EOS_IMG_FLAG_ENCRYPTED` flag in the image header

### Recovery Authorization
- The recovery commands ERASE, WRITE, VERIFY, BOOT, FACTORY and LOG require
  a successful AUTH first (`core/recovery.c`)
- AUTH sends a 32-byte challenge from the board's `rng_get` op and expects
  SHA-256(challenge || secret), where the secret is 32 bytes at OTP offset
  `0x180`. This is a keyed hash, not HMAC
- A board without `rng_get`, an unreadable secret, or an unprovisioned
  (all-zero or all-`0xFF`) secret fails authentication. No board under
  `boards/` implements `rng_get` today, so the protected commands cannot be
  unlocked on any in-tree board
- Failed attempts back off exponentially from 1 s; after 5 failures AUTH is
  refused for the rest of the session. Auth outcomes are written to the boot
  log

### Secure Boot Chain
- Stage-0 checks stage-1 against a SHA-256 digest embedded at build time
  (`EBLDR_VERIFY_STAGE1`, default ON); it does not check a signature
- Stage-1 verifies the application's hash, Ed25519 signature and security
  counter before jumping
- The ROM → stage-0 link depends on the SoC and is not configured by eBoot.
  See [Secure Boot Chain](secure_boot_chain.md)

## Design Rules

1. **Do not start with maximum complexity.** A correct CRC-based boot
   path is better than a broken signature implementation.

2. **Security features should be additive.** Phase 1 code should work
   unchanged when Phase 2 features are added.

3. **Never store secrets in flash alongside firmware.** Use hardware
   secure storage (OTP, eFuse, secure enclave) for keys.

4. **Recovery mode is a security boundary.** Physical access to UART
   should require authentication in production builds.

---

## Implementation Status

### Phase 2 Feature Status

| Feature | Module | API | Status | Acceptance Criteria |
|---|---|---|---|---|
| SHA-256 image hash | `core/crypto_boot.c` | `eos_crypto_hash()`, `eos_crypto_verify_image()` | Implemented (FIPS 180-4) | Hash matches NIST CAVP test vectors; image verification rejects single-bit payload corruption |
| Ed25519 signature verification | `core/ed25519_verify.c` | `eos_ed25519_verify()`, via `eos_crypto_verify_signature()` | Implemented (RFC 8032) | RFC 8032 §7.1 vectors 1–3 accepted; every single-bit flip of a valid signature (512 cases) rejected; wrong key, tampered message, all-zero key/signature and non-canonical S (S+L) rejected — all asserted in `tests/unit/test_ed25519.c`. Scalar multiplication is branch-free; **timing has not been measured**, and verification handles only public inputs. |
| Image signature check | `core/image_verify.c` | `eos_image_verify_signature()` | Implemented | Valid signatures accepted; invalid rejected with `EOS_ERR_SIGNATURE`; no usable key returns `EOS_ERR_KEY` |
| Key hash in TLV | `include/eos_image_tlv.h` | `EOS_TLV_KEYHASH` | Partial | `tools/eos_sign.py` writes the TLV; nothing on the boot path reads it, and the `eos_secure_boot()` OTP key check is not implemented (fails closed on a provisioned device) |
| Anti-rollback counter | `core/rollback.c` | `eos_rollback_verify()`, `eos_rollback_commit()` | Implemented (STM32F4 counter only) | Images with a lower counter rejected; floor raised only on confirm; boards without a counter fail closed |
| Security counter in image | `include/eos_image_tlv.h` | `EOS_TLV_MIN_SEC_VER` TLV, read by `eos_rollback_read_image_counter()` | Implemented | Counter read from the TLV area after checking it against the signed `tlv_hash`; no signing tool has an option to write it yet (only test fixture generators do) |
| Dual key slots | `core/keystore.c` | `eos_keystore_init()`, `eos_keystore_revoke_slot()` | Implemented (OTP boards) | Two OTP slots; revoked slots skipped. Only one slot (the first valid, non-revoked one) verifies at a time; compiled-in builds have one key |

### Phase 3 Feature Status

| Feature | Module | API | Status | Acceptance Criteria |
|---|---|---|---|---|
| AES-256-GCM payload encryption | `core/fw_decrypt.c` | `eos_fw_decrypt.h` | Partial | Module and `tests/unit/test_fw_decrypt.c` exist; not called by any boot or update path |
| Recovery authentication | `core/recovery.c` | `RCVR_CMD_AUTH` | Implemented (fails closed) | Unauthenticated destructive commands rejected; exponential backoff and 5-attempt limit; needs a board `rng_get` op and an OTP secret, which no in-tree board provides |
| Debug lock at boot | `stage0/hw_init_minimal.c`, board `debug_lock` op | `eos_hal_debug_lock()`, `eos_secure_boot_lock_debug()` | Implemented (STM32F4 only) | Stage-0 calls `debug_lock` right after `board_early_init()` in board builds without `EBLDR_DEBUG_BUILD`; STM32F4 programs RDP level 1, effective at the next reset. Stage-0 does not check the result |
| MPU isolation between stages | `core/mpu_boot.c` | `eos_mpu_boot.h` | Partial | Stage-1 applies `eos_mpu_set_default()` before jumping: a fixed map with flash read/execute at `0x08000000` and RAM read/write, no-execute at `0x20000000`. `eos_mpu_apply()` programs registers only when `__ARM_ARCH <= 7` and not AArch64; elsewhere it does nothing. Its Cortex-R branch is unreachable (the first branch also matches ARMv7-R), and it encodes the region size as log2(size) where PMSAv7 expects log2(size) - 1. No separation between stage-0 and stage-1, and no MPU fault logging |
| Flash write protection | HAL + `core/bootloader_protect.c` | `eos_bootloader_protect.h`, `eos_hal_flash_protect_bootloader()` | Implemented (STM32F4 only) | Bootloader region refused by the HAL write/erase allow-list on boards that declare it; STM32F4 programs WRP (nWRP, sectors 0–3) with read-back verification, applied from stage-0 init after the debug-lock block (a non-EOS_OK result halts the boot) and effective at the next reset; other boards declare no region and are gated out |
| Recovery audit logging | `core/recovery.c` | `eos_boot_log_append()` | Partial | Recovery entry, auth success/failure and factory reset are logged and readable via LOG; other commands are not logged |

### Status Legend

| Status | Meaning |
|---|---|
| Implemented | In the code and covered by unit tests |
| Partial | Some of the feature exists, or it exists but is not wired into the boot path |
| Not started | No code |

---

## Cross-References

| Document | Description |
|---|---|
| [Threat Model](threat_model.md) | STRIDE-based threat analysis with risk ratings for each trust boundary |
| [Key Lifecycle](key_lifecycle.md) | Ed25519 key generation, dual-slot support, rotation, revocation, and emergency response |
| [Secure Boot Chain](secure_boot_chain.md) | Complete chain of trust from ROM → stage-0 → stage-1 → application with verification steps |
| [mcuboot Comparison](mcuboot_comparison.md) | Design decisions relative to mcuboot — adopted patterns, intentional divergences |
| [Security Review Checklist](security_review_checklist.md) | PR review checklist for security-critical code changes |
| [Architecture](architecture.md) | Staged boot architecture, module map, flash memory map, boot flow |
| [Update Flow](update-flow.md) | OTA update sequence, rollback triggers, anti-tearing protection |
| [Risk Register](compliance/risk_register.md) | Project-wide risk register with likelihood, impact, and mitigation status |
