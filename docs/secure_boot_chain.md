# Secure Boot Chain — eBootloader

> **Last updated:** 2026-12-24
>
> **Scope:** Complete chain of trust from ROM through application firmware in the eBootloader system.

---

## 1. Chain of Trust Overview

The eBootloader implements a staged chain of trust where each boot stage checks the next before transferring execution. The checks differ per link: stage-0 compares stage-1 against a SHA-256 digest fixed at build time, and stage-1 verifies the application's hash, Ed25519 signature and anti-rollback counter. A failed check enters recovery or halts; it never falls through to the jump.

```text
┌─────────────────────────────────────────────────────────────────────┐
│                        SILICON ROM                                  │
│                  (immutable root of trust)                          │
│                                                                     │
│  • Loads from fixed flash address (0x08000000 on STM32F4)           │
│  • Platform-dependent: may verify stage-0 via eFuse/OTP; eBoot      │
│    does not configure this                                          │
│  • Sets initial stack pointer and jumps to Reset_Handler            │
└────────────────────────┬────────────────────────────────────────────┘
                         │ TB-1: ROM → Stage-0
                         │ Verified by: ROM (SoC-dependent, outside eBoot)
                         ▼
┌─────────────────────────────────────────────────────────────────────┐
│                     STAGE-0 (eBootloader)                           │
│                   16 KB flash region (STM32F4)                      │
│                                                                     │
│  • Reset_Handler: copy .data, zero .bss                             │
│  • ebldr_hw_init_minimal() — board_get_ops(), eos_hal_init(),       │
│    board_early_init(), debug_lock, bootloader write protection      │
│  • ebldr_stage0_main():                                             │
│    • ebldr_watchdog_init()                                          │
│    • eos_bootctl_load(), eos_boot_log_init()                        │
│    • ebldr_recovery_triggered() → eos_recovery_enter()              │
│    • eblr_bootloader_replace_execute() (pending stage-1 replacement)│
│    • ★ SHA-256 of stage-1 vs. build-time digest (EBLDR_VERIFY_STAGE1)│
│    • ops->jump(stage-1 address)                                     │
└────────────────────────┬────────────────────────────────────────────┘
                         │ TB-2: Stage-0 → Stage-1
                         │ Verified by: SHA-256 vs. digest embedded at build
                         ▼
┌─────────────────────────────────────────────────────────────────────┐
│                     STAGE-1 (E-Boot)                                │
│                   48 KB flash region (STM32F4)                      │
│                                                                     │
│  • eos_bootctl_load() — reload boot state                           │
│  • eos_boot_log_init() — initialize boot log                        │
│  • eboot_should_recover() — recovery / factory-reset flag           │
│  • eboot_scan_images() — hash + signature check of slots A and B    │
│  • eboot_select_slot() — boot policy decision                       │
│  • eboot_jump_to_app() — ★ re-verify hash + signature, then         │
│    anti-rollback check (EOS_TLV_MIN_SEC_VER vs. device counter)     │
│    and jump                                                         │
└────────────────────────┬────────────────────────────────────────────┘
                         │ TB-3: Stage-1 → Application
                         │ Verified by: SHA-256 + Ed25519 + anti-rollback
                         ▼
┌─────────────────────────────────────────────────────────────────────┐
│                   APPLICATION FIRMWARE                              │
│                256 KB × 2 slots (A/B, STM32F4)                      │
│                                                                     │
│  • Application entry point (vector table)                           │
│  • Self-test → eos_fw_confirm_running_image()                       │
│  • Runtime firmware services via eos_fwsvc API                      │
│  • OTA update: write to inactive slot + eos_fw_request_upgrade()    │
└─────────────────────────────────────────────────────────────────────┘
```

Region sizes and addresses are the STM32F4 values from `boards/stm32f4/board_stm32f4.h`; other boards define their own.

`core/secure_boot.c` also provides `eos_secure_boot()`, a single-call sequence (parse, integrity, signature, OTP key check, anti-rollback, decryption policy, debug lock, attestation log). Neither stage-0 nor stage-1 calls it; the boot path is the code in `stage0/` and `stage1/` described below. See §2.4.

---

## 2. Verification Steps at Each Stage

### 2.1 ROM → Stage-0 (TB-1)

| Step | Operation | API / Mechanism |
|---|---|---|
| 1 | ROM reads stage-0 vector table from the boot address (`0x08000000` on STM32F4) | SoC boot ROM (vendor) |
| 2 | ROM verifies stage-0 against an OTP/eFuse value, if the SoC supports it and it is enabled | SoC-specific (e.g., STM32 Secure Boot, nRF Secure Boot) |
| 3 | ROM sets MSP from vector table entry 0 | Hardware |
| 4 | ROM jumps to `Reset_Handler` (vector table entry 1) | Hardware |

eBoot contains no code for this step; whether stage-0 is verified at all depends on the SoC and on how it is provisioned.

**What is verified (when the ROM supports it):**
- Stage-0 binary integrity (hash match)
- Stage-0 authenticity (if ROM supports signature verification)

**What is NOT verified by ROM:**
- Stage-1 or application images (responsibility of stage-0 and stage-1)
- Boot control block integrity (loaded later by stage-0)

### 2.2 Stage-0 → Stage-1 (TB-2)

Source: `stage0/reset_entry.c`, `stage0/hw_init_minimal.c`, `stage0/jump_stage1.c`.

| Step | Operation | API |
|---|---|---|
| 1 | Copy `.data`, zero `.bss`, fill free RAM with a stack canary | `Reset_Handler()` |
| 2 | Register board HAL | `board_get_ops()` → `eos_hal_init()` |
| 3 | Board clocks and flash latency | `board_early_init()` |
| 4 | Lock debug port (skipped when `EBLDR_DEBUG_BUILD` is defined) | `ops->debug_lock()` |
| 5 | Program bootloader write protection if the board declares a region (skipped when `EBLDR_DEBUG_BUILD` is defined); halt on failure | `eos_bootloader_protect_apply()` |
| 6 | Start watchdog (8000 ms) | `ebldr_watchdog_init()` |
| 7 | Load boot control block, open boot log | `eos_bootctl_load()`, `eos_boot_log_init()` |
| 8 | Check recovery trigger (pin, `EOS_FLAG_FORCE_RECOVERY`, `EOS_FLAG_FACTORY_RESET`) | `ebldr_recovery_triggered()` |
| 9 | Run a pending stage-1 replacement (ADR-022) | `eblr_bootloader_replace_execute()` |
| 10 | Hash `stage1_expected_size` bytes at `flash_base + app_vector_offset` with SHA-256 and compare against `stage1_expected_hash` (only when `EBLDR_VERIFY_STAGE1` is defined) | `eos_sha256_init/update/final()` |
| 11 | Save the boot-log head, disable interrupts, deinit peripherals | `eos_bootctl_save()`, `eos_hal_disable_interrupts()`, `eos_hal_deinit_peripherals()` |
| 12 | Jump to stage-1 | `ops->jump(stage1_addr)` |

**How the stage-1 digest is produced.** Stage-1 is a raw binary, not an image with an `eos_image_header_t`. With `EBLDR_VERIFY_STAGE1=ON` (the CMake default), the build runs `tools/embed_stage1_hash.py` on the linked stage-1 binary and compiles the generated `stage1_expected_hash[32]` and `stage1_expected_size` into stage-0. The script refuses an image smaller than 4096 bytes by default. A board with no stage-1 linker script fails to configure unless `-DEBLDR_VERIFY_STAGE1=OFF` is passed. Stage-0 does **not** check an Ed25519 signature or a version on stage-1: stage-1 is authenticated only by being byte-identical to the stage-1 the stage-0 build was linked against. A stage-1 that differs from the one stage-0 was built with fails this check, including one installed by the ADR-022 replacement flow (§2.5).

**Verification flow** (abridged from `ebldr_stage0_main()`):

```c
#ifdef EBLDR_VERIFY_STAGE1
    if (stage1_expected_size == 0) {          /* build embedded nothing */
        eos_boot_log_append(EOS_LOG_BOOT_FAIL, EOS_SLOT_NONE, EBLDR_FAIL_STAGE1_NO_IMAGE);
        eos_recovery_enter(&bctl);
        return;
    }
    /* stream stage-1 through SHA-256 in 256-byte chunks;
     * a failed flash read logs EBLDR_FAIL_STAGE1_READ and enters recovery */
    ...
    /* compare twice, forward and backward, for fault-injection resistance */
    if (match1 || match2) {
        eos_boot_log_append(EOS_LOG_BOOT_FAIL, EOS_SLOT_NONE, EBLDR_FAIL_STAGE1_HASH);
        eos_recovery_enter(&bctl);
        return;
    }
    eos_boot_log_append(EOS_LOG_IMAGE_VALID, EOS_SLOT_NONE, 0);
#endif
```

### 2.3 Stage-1 → Application (TB-3)

Source: `stage1/main.c`, `stage1/boot_scan.c`, `stage1/boot_select.c`, `stage1/jump_app.c`, `core/slot_manager.c`, `core/boot_policy.c`.

| Step | Operation | API |
|---|---|---|
| 1 | Reload boot control block | `eos_bootctl_load()` |
| 2 | Initialize boot log, record reset reason | `eos_boot_log_init()` |
| 3 | Check recovery flags (`EOS_FLAG_FORCE_RECOVERY`, `EOS_FLAG_FACTORY_RESET`) | `eboot_should_recover()` |
| 4 | Scan slots A and B: parse header, bounds check against the slot, integrity, signature | `eboot_scan_images()` → `eos_slot_scan_all()` |
| 5 | Apply boot policy (attempts exceeded, pending test boot, active, alternate) | `eboot_select_slot()` → `eos_boot_policy_select()` |
| 6 | Commit the stage-1 replacement counter, if any (ignored on failure) | `eos_bootloader_replace_commit_counter()` |
| 7 | Parse header of the selected slot and check it fits the slot, including its TLV area | `eos_image_parse_header()`, `eos_image_fits_slot()` |
| 8 | Verify image integrity (SHA-256 if `EOS_IMG_FLAG_HASH_SHA256` is set, else CRC32) | `eos_image_verify_integrity()` |
| 9 | Verify Ed25519 signature over the header prefix (`EOS_IMG_SIGNED_LEN` = 92 bytes) with the keystore's active key | `eos_image_verify_signature()` |
| 10 | Read the image's security counter from the authenticated `EOS_TLV_MIN_SEC_VER` TLV and check it against the device counter | `eos_rollback_read_image_counter()`, `eos_rollback_verify()` |
| 11 | Refuse if the board has no jump op, before changing any state | `eos_hal_has_jump()` |
| 12 | Stage the counter for a later commit, increment boot attempts, save boot control | `eos_rollback_stage()`, `eos_bootctl_increment_attempts()`, `eos_bootctl_save()` |
| 13 | Apply the default MPU layout | `eos_mpu_init()`, `eos_mpu_set_default()`, `eos_mpu_apply()` |
| 14 | Disable interrupts, deinit peripherals, jump to `entry_addr` (falling back to `load_addr`, then to the payload address) | `eos_hal_disable_interrupts()`, `eos_hal_deinit_peripherals()`, `eos_hal_jump()` |

Notes:

- `eos_image_verify_signature()` refuses `EOS_SIG_NONE`, `EOS_SIG_CRC32` and `EOS_SIG_SHA256`, and accepts only `EOS_SIG_ED25519` with `sig_len == 64`. There is no build option that skips signature verification: passing `EBLDR_REQUIRE_SIGNATURES=OFF` or `EBLDR_RECOVERY_AUTH=OFF` fails the CMake configure.
- The signed prefix includes `hash[]`, `image_size`, `load_addr`, `entry_addr`, `flags`, `tlv_len` and `tlv_hash`, so none of those can be edited without invalidating the signature. Header format v2 (`EOS_IMAGE_HDR_VERSION`) is required for this; a v1 image parses but does not verify.
- The SHA-256 integrity check and the signature check are each run twice and both results must pass (fault-injection hardening). The CRC32 integrity path runs once.
- The image version (`image_version`) is not compared against anything on the stage-1 path; only the TLV security counter is.

### 2.4 `eos_secure_boot()` (library sequence, not on the boot path)

`eos_secure_boot(const eos_secure_boot_config_t *cfg, uint32_t *entry_out)` in `core/secure_boot.c` runs, in order:

| Step | Check | Failure result |
|---|---|---|
| 1 | `eos_image_parse_header()` | `EOS_SBOOT_ERR_BAD_HEADER` |
| 2 | `eos_image_verify_integrity()` | `EOS_SBOOT_ERR_INTEGRITY` |
| 3 | `eos_image_verify_signature()` (only if `require_signature`) | `EOS_SBOOT_ERR_SIGNATURE` |
| 4 | OTP key check (only if `require_signature`): reads 32 bytes at OTP `0x100`. A read error, or any non-zero value, fails. The comparison against the image's key hash is not implemented, so a provisioned device fails closed here. | `EOS_SBOOT_ERR_SIGNATURE` |
| 5a | `eos_image_check_version(image_version, min_version)` (only if `min_version > 0`) | `EOS_SBOOT_ERR_ROLLBACK` |
| 5b | `eos_rollback_read_image_counter()`, `eos_rollback_verify()`, then `eos_rollback_stage()` | `EOS_SBOOT_ERR_BAD_HEADER` / `EOS_SBOOT_ERR_ROLLBACK` |
| 6 | If `require_encryption`: refuses an image without `EOS_IMG_FLAG_ENCRYPTED`, and refuses an encrypted one too (decryption is not implemented). Without `require_encryption` the flag is not checked, so an image marked encrypted passes this step | `EOS_SBOOT_ERR_DECRYPT` |
| 7 | If `lock_debug`: `eos_secure_boot_lock_debug()` (lock, then read back through `debug_status`) | `EOS_SBOOT_ERR_POLICY` |
| 8–9 | Record attestation entry, return `hdr.entry_addr` | — |

The counter is staged at step 5b, before steps 6 and 7 can still refuse the image, so a refused image's counter stays staged for the next `eos_rollback_commit()`. Stage-1 stages only after every check (§2.3 step 12).

Each step records an entry in an in-RAM attestation log (`eos_secure_boot_get_attestation()`, up to `EOS_ATTEST_MAX_ENTRIES` = 8 entries, with a running SHA-256 chain hash). `timestamp_ticks` is always 0 and `key_hash` is never filled in. `enable_attestation` is not read.

### 2.5 Stage-1 replacement (ADR-022)

Stage-1 can be replaced in the field only through stage-0. `eos_bootloader_replace_verify_image()` checks a staged image with the same header parse, integrity, signature and anti-rollback calls as above, plus bounds checks against the bootloader region; stage-0 then performs the copy in `eblr_bootloader_replace_execute()` before step 10 of §2.2. Only boards that declare a bootloader region (`bootloader_size != 0`, today STM32F4) support it. ADR-022 records that the prerequisite is not implemented: while stage-0 pins stage-1 by the build-time digest (`EBLDR_VERIFY_STAGE1`), a replaced stage-1 fails that check on the next boot and the device enters recovery. See [ADR-022](adr/ADR-022-bootloader-replacement-entry-point.md).

---

## 3. Failure Modes and Recovery Paths

### 3.1 Failure Mode Summary

| Stage | Failure | Detection | Recovery |
|---|---|---|---|
| ROM → Stage-0 | Stage-0 hash mismatch | ROM verification (if enabled) | Device-specific (JTAG/SWD reflash, ROM recovery mode) |
| ROM → Stage-0 | Stage-0 corrupted | ROM verification or crash | JTAG/SWD reflash |
| Stage-0 init | Bootloader write protection cannot be applied | `eos_bootloader_protect_apply()` returns non-`EOS_OK` | Halt (infinite loop) |
| Stage-0 → Stage-1 | Build embedded no stage-1 (`stage1_expected_size == 0`) | Size check | Log `EBLDR_FAIL_STAGE1_NO_IMAGE`, enter recovery |
| Stage-0 → Stage-1 | Stage-1 flash read fails | `eos_hal_flash_read()` returns error | Log `EBLDR_FAIL_STAGE1_READ`, enter recovery |
| Stage-0 → Stage-1 | Stage-1 bytes differ from the build | SHA-256 mismatch | Log `EBLDR_FAIL_STAGE1_HASH`, enter recovery |
| Stage-0 → Stage-1 | Interrupted stage-1 replacement | `eblr_bootloader_replace_execute()` returns `EOS_ERR_NO_IMAGE` | Enter recovery |
| Stage-0 → Stage-1 | Replacement WRP lift, copy or re-apply fails | Other non-proceed result | Halt (infinite loop) |
| Stage-0 → Stage-1 | Board has no jump op, or jump returns | `ops->jump` missing | Enter recovery |
| Stage-1 scan | Slot header invalid, does not fit, hash/CRC mismatch, or signature invalid | `eos_slot_scan_all()` marks the slot invalid | Boot policy uses the other slot |
| Stage-1 scan | Payload unreadable | `eos_image_verify_integrity()` returns `EOS_ERR_CRC` (SHA-256 path) or `EOS_ERR_FLASH` (CRC32 path) | Slot marked invalid |
| Stage-1 scan | Header edited after signing | `eos_image_verify_signature()` returns `EOS_ERR_SIGNATURE` (the signature covers the header prefix) | Slot marked invalid |
| Stage-1 scan | No usable key (OTP read error, all slots revoked) | `eos_image_verify_signature()` returns `EOS_ERR_KEY` | Slot marked invalid |
| Stage-1 → App | Both slots invalid | `eos_boot_policy_select()` returns `EOS_ERR_NO_IMAGE` | Enter UART recovery mode |
| Stage-1 → App | Selected image below the anti-rollback floor | `eos_rollback_verify()` returns `EOS_ERR_ANTI_ROLLBACK` | Log `EOS_LOG_BOOT_FAIL`, enter recovery (the other slot is not tried) |
| Stage-1 → App | Board has no monotonic counter | `eos_rollback_verify()` returns `EOS_ERR_NOT_SUPPORTED` (unless built with `EBLDR_ALLOW_NO_ROLLBACK_COUNTER`) | Enter recovery |
| Stage-1 → App | TLV area does not match `tlv_hash` | `eos_rollback_read_image_counter()` returns error | Enter recovery |
| Stage-1 → App | Boot attempts exceeded | `boot_attempts >= max_attempts` | Switch to the other slot if valid, set `EOS_FLAG_ROLLBACK`; else recovery |
| Stage-1 → App | Application crashes on test boot | Watchdog reset; `boot_attempts` incremented on each boot | After `max_attempts`: switch slot |
| Stage-1 → App | Application requests recovery | App calls `eos_fw_request_recovery()` (sets `EOS_FLAG_FORCE_RECOVERY`) | Recovery mode on next boot |
| Any stage | Boot control block corrupt | `eos_bootctl_validate()` returns false | Use backup copy; then try a v1 copy; if all fail, init defaults |

### 3.2 Recovery Decision Tree

```text
Stage-0:
  ├── Recovery pin / FORCE_RECOVERY / FACTORY_RESET → recovery
  ├── Pending stage-1 replacement → run it (reset, recovery or halt on failure)
  ├── SHA-256 of stage-1 matches build digest → jump to stage-1
  └── Mismatch, read error, or no embedded image → recovery

Stage-1:
  ├── FORCE_RECOVERY / FACTORY_RESET → recovery
  ├── Scan slots A and B (hash + signature)
  ├── boot_attempts >= max_attempts
  │   ├── Other slot valid → boot other slot (ROLLBACK flag)
  │   └── Otherwise → recovery
  ├── Pending upgrade and pending slot valid → test boot (TEST_BOOT flag)
  ├── Active slot valid → boot active slot
  ├── Alternate slot valid → boot alternate (ROLLBACK flag)
  ├── Nothing valid → recovery
  └── eboot_jump_to_app() fails (re-verify, anti-rollback, no jump op) → recovery
```

`eos_recovery_enter()` does not return on a device. Stage-0 still `return`s after every call so that a returning implementation cannot fall through into the jump. Stage-1 does not: after `eboot_should_recover()` → `eos_recovery_enter()` in `eboot_main()` there is no `return`, so a returning implementation would continue into the slot scan and boot.

### 3.3 Unrecoverable Conditions

| Condition | Cause | Resolution |
|---|---|---|
| ROM verification fails (if enabled) | Corrupted stage-0 in flash | JTAG/SWD reflash required |
| All OTP key slots revoked | Incorrect key revocation sequence | `eos_keystore_get_active_key()` returns `EOS_ERR_KEY` for every image; OTP revocation cannot be undone — hardware replacement |
| Anti-rollback counter exhausted | All 32 STM32F4 counter fuses burned | Floor can no longer rise; images at or above it still boot |
| Flash hardware failure | Physical damage, wear-out | Hardware replacement |
| Debug interface locked + no valid firmware | Debug lock prevents reflash | Contact manufacturer for unlock (if supported) |

---

## 4. Anti-Rollback Mechanism

### 4.1 Monotonic Security Counter

Each firmware image can carry a security counter in an `EOS_TLV_MIN_SEC_VER` (`0x50`) TLV, a 4-byte value in the TLV area that follows the payload. It is not a header field. The TLV area is authenticated indirectly: the signed header prefix holds `tlv_len` and `tlv_hash` (a 28-byte truncated SHA-256 of the area), and `eos_rollback_read_image_counter()` hashes the area and refuses it on mismatch. An image with `tlv_len == 0`, or without the TLV, reads as counter 0. The device maintains a monotonic counter in persistent storage that can only increase.

```text
┌──────────────────┐        ┌─────────────────┐
│ Image TLV area   │        │ Device Storage   │
│                  │        │                  │
│ EOS_TLV_MIN_     │───────>│ monotonic        │
│ SEC_VER: N       │ compare│ counter: M       │
│                  │        │                  │
└──────────────────┘        └─────────────────┘

  If N >= M → ACCEPT (M is *not* raised yet — see below)
  If N <  M → REJECT (rollback attempt, EOS_ERR_ANTI_ROLLBACK)
```

Acceptance and raising the floor are deliberately separate steps.

Raising `M` at verification time — the moment a new image is accepted — would
make every older image unbootable while the new one is still unproven. If it
then failed to run, the device would have no bootable fallback: an
unrecoverable brick caused by the security control itself.

`M` is therefore raised only once the booted image has been **confirmed**:

| Step | Function | Effect on `M` |
|---|---|---|
| Image verified during boot | `eos_rollback_verify()` then `eos_rollback_stage()` | unchanged; `N` remembered |
| Image runs and proves itself | `eos_bootctl_confirm()` → `eos_rollback_commit()` | raised to `N` |
| Image fails its trial boot | slot rolled back by boot policy | unchanged |

The staged value is held in a RAM variable in `core/rollback.c` (`g_staged_counter`); `eos_rollback_commit()` does nothing when no value is staged in the calling image. `eos_bootctl_confirm()` ignores the commit result; the outcome is observable with `eos_rollback_get_device_counter()`.

The device is protected throughout: between verification and confirmation the
previous image can still boot, but nothing below the *existing* floor can.

Because the counter is backed by one-time-programmable storage,
`eos_rollback_commit()` also:

- **never lowers `M`** — confirming an older-but-acceptable image burns nothing;
- **is idempotent** — re-confirming the same image consumes no further fuses;
- **refuses advances larger than `EOS_ROLLBACK_MAX_STEP` (16)** — a build
  mistake or hostile image requesting a huge jump would exhaust the fuse bank
  and permanently end the device's ability to accept future counter bumps;
- **reads the counter back** after incrementing, because a fuse burn can fail
  without reporting an error, and a counter that silently did not move would
  leave the device believing it is protected when it is not.

STM32F4 is the first board with a counter: `boards/stm32f4` implements
`monotonic_read`/`monotonic_increment` on the STM32F407 OTP array, as a
unary fuse bitmap in the `security_version` field (OTP offset `0x144`,
`docs/key_lifecycle.md` §3.2) — the counter is the number of cleared bits
in those four bytes, so the floor can only rise, and each increment burns
exactly one fuse and reads the count back to prove it moved. Four bytes
hold 32 steps; when all 32 are burned `monotonic_increment` reports
`EOS_ERR_FULL` and the floor can no longer rise (images at or above the
floor still verify). The field is the counter's own: it never overlaps the
recovery secret at `0x180` (#159, #160).

Boards whose `eos_board_ops_t` provides no `monotonic_read`/
`monotonic_increment` report `EOS_ERR_NOT_SUPPORTED`, and verification
fails closed on them — `eos_rollback_verify()` refuses rather than
assuming the image is current. The permissive behaviour survives only as
the explicit build-time opt-in `EBLDR_ALLOW_NO_ROLLBACK_COUNTER`, for
builds with no counter by design (host tests, sim, bring-up); CMake refuses
it for any non-Debug build of a real board (`EBLDR_BOARD` other than
`none`). Detect the
no-counter case at provisioning time with
`eos_rollback_get_device_counter()` rather than relying on boot-time
enforcement.

### 4.2 Counter Storage Options

The counter is reached through the board ops `monotonic_read` and `monotonic_increment`; the storage behind them is the board's choice. Only the OTP option is implemented in this repository (STM32F4); the other rows are options a board port could implement.

| Method | Storage | Properties |
|---|---|---|
| OTP/eFuse bits | One-time programmable fuses | Irreversible; limited counter range (depends on fuse count) |
| Flash sector | Dedicated flash sector with anti-tearing | Reversible with physical access; unlimited range |
| Secure element | SE-managed counter | Irreversible; high counter range; tamper-resistant |

### 4.3 Version vs. Security Counter

| Field | Purpose | Comparison |
|---|---|---|
| `image_version` (header) | Firmware version (`EOS_VERSION_MAKE`) | Not compared on the stage-1 boot path; stored in the boot control block (`img_a_version`/`img_b_version`) and logged. `eos_secure_boot()` compares it against `cfg->min_version` when that is non-zero. |
| `EOS_TLV_MIN_SEC_VER` (TLV) | Anti-rollback enforcement | Compared against device monotonic counter by `eos_rollback_verify()` |

The security counter is incremented independently of `image_version`. A minor patch may not increment the security counter, while a critical security fix always does.

---

## 5. Comparison with mcuboot's Approach

| Aspect | eBootloader | mcuboot |
|---|---|---|
| Boot stages | 3-stage (ROM → stage-0 → stage-1 → app) | 2-stage (ROM → mcuboot → app) |
| Upgrade strategy | Direct-write A/B slots | Swap-based (default), overwrite, or direct-XIP |
| Image verification | Payload SHA-256 in the header; Ed25519 signature over the 92-byte header prefix that contains it | Hash-then-verify-signature |
| Anti-rollback | Security counter in a signed-header-authenticated TLV, compared against a board monotonic counter (implemented on STM32F4 OTP) | Security counter in image TLV |
| HAL abstraction | `eos_board_ops_t` vtable (function pointers) | `flash_area` API |
| Multi-arch | Board directories for many architectures under `boards/`; stage-0/stage-1 linker scripts exist for `stm32f4` and `cortex_r5` | Primarily ARM Cortex-M |
| Recovery | Dedicated UART recovery protocol | No built-in recovery; depends on external tools |
| Metadata format | Fixed-layout image header + optional TLV | TLV-based metadata after image |

See [mcuboot Comparison](mcuboot_comparison.md) for a detailed analysis.

---

## 6. Debug Interface State at Each Boot Stage

The debug interface (JTAG/SWD) state transitions through the boot chain to balance development needs with production security.

### 6.1 Debug State Matrix

"Debug build" below means a build where `EBLDR_DEBUG_BUILD` is defined: CMake defines it only for a `CMAKE_BUILD_TYPE=Debug`, cross-compiled build of a real board (`EBLDR_BOARD` other than `none`). Every other board build requests the lock.

| Boot Stage | Debug build | Any other build |
|---|---|---|
| ROM | Enabled (default) | Enabled (ROM cannot change) |
| Stage-0 entry | Enabled | Enabled (not yet configured) |
| Stage-0 after `board_early_init()` | Enabled | Lock requested through `ops->debug_lock()` in `ebldr_hw_init_minimal()` |
| Stage-1 | Enabled | Inherits whatever state stage-0 left |
| Application | Enabled | Inherits whatever state stage-0 left |

### 6.2 Debug Lock Implementation

```c
void ebldr_hw_init_minimal(void)
{
    const eos_board_ops_t *ops = board_get_ops();
    eos_hal_init(ops);
    board_early_init();

#ifndef EBLDR_DEBUG_BUILD
    if (ops->debug_lock) {
        ops->debug_lock();          /* return value not checked */
    }
#endif
    /* ... bootloader write protection, debug_status read ... */
}
```

Only STM32F4 provides `debug_lock` today (`stm32f4_debug_lock()` in `boards/stm32f4/board_stm32f4.c`). It programs RDP level 1 in the option bytes if the device is at level 0, and never programs level 2. The new RDP level takes effect at the next reset (RM0090 §3.9). On a board without `debug_lock` the step is skipped silently. `ebldr_hw_init_minimal()` discards the `debug_lock` result and the `debug_status` value it reads, so a failed lock does not stop the boot.

`eos_secure_boot_lock_debug()` is the checked variant: it calls the lock and then requires `debug_status` to report `EOS_DEBUG_STATUS_LOCKED` or `EOS_DEBUG_STATUS_PERMANENT`. It is used by `eos_secure_boot()` step 7, which is not on the boot path. `eos_debug_lock_apply()` in `core/debug_lock.c` (policy selected by `EBLDR_DEBUG_LOCK_POLICY`, default `EOS_DEBUG_LOCK_PRODUCTION`) is likewise not called by stage-0 or stage-1.

### 6.3 Debug Lock Policy

| Build | Debug port | Signing key |
|---|---|---|
| Debug build of a real board | Not locked by stage-0 | RFC 8032 test key unless `EBLDR_PRODUCTION_KEY` is set |
| Any other build of a real board | Lock requested at stage-0 (board-dependent) | `EBLDR_PRODUCTION_KEY` required, unless `EBLDR_ALLOW_DEV_KEY=ON` |
| Host / test build (`EBLDR_BOARD=none`) | Not applicable | RFC 8032 test key unless `EBLDR_PRODUCTION_KEY` is set |

There is no separate staging configuration. Unlocking an RDP level 1 STM32F4 is a vendor procedure (regressing to level 0 mass-erases flash); eBoot provides no unlock path.

---

## References

- [Architecture](architecture.md)
- [Key Lifecycle](key_lifecycle.md)
- [Threat Model](threat_model.md)
- [Security Model](security.md)
- [mcuboot Comparison](mcuboot_comparison.md)
- [Update Flow](update-flow.md)
