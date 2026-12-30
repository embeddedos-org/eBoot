# mcuboot Comparison — eBootloader

> **Last updated:** 2026-12-24
>
> **Purpose:** Document the design decisions in eBootloader relative to mcuboot — what was adopted, what was intentionally not adopted, and why.

---

## 1. Overview

[mcuboot](https://www.mcuboot.com/) is the de facto open-source secure bootloader for microcontrollers, originally developed for Apache Mynewt and Zephyr. eBootloader draws inspiration from mcuboot's proven security patterns while making architectural decisions tailored to multi-architecture support, operational recovery, and staged boot.

---

## 2. Patterns Adopted from mcuboot

### 2.1 TLV Metadata

**mcuboot pattern:** Image metadata (hash, signature, key ID, dependencies) is stored as Type-Length-Value (TLV) entries appended after the image payload.

**eBootloader adoption:** The image is `[eos_image_header_t][payload][TLV area]`. The 156-byte fixed-layout header (`include/eos_image.h`, header format version `EOS_IMAGE_HDR_VERSION` 2) carries the payload hash and the signature. The optional TLV area after the payload uses mcuboot-compatible type numbers (`include/eos_image_tlv.h`). Neither the signature nor `hash[]` covers the TLV area directly; the header binds it through `tlv_len` and `tlv_hash` (truncated SHA-256), both inside the signed prefix. `tools/eos_sign.py sign` writes a TLV area with `EOS_TLV_SHA256` and `EOS_TLV_KEYHASH` entries; `tools/sign_image.py` writes no TLVs.

| TLV Type | mcuboot | eBootloader |
|---|---|---|
| SHA-256 hash | `IMAGE_TLV_SHA256` (0x10) | `hash[32]` field in fixed header. `EOS_TLV_SHA256` (0x10) is defined and written by `eos_sign.py`, but the bootloader does not read it |
| Key hash | `IMAGE_TLV_KEYHASH` (0x01) | `EOS_TLV_KEYHASH` (0x01) is defined and written by `eos_sign.py`, but the bootloader does not read it (see 2.3) |
| Ed25519 signature | `IMAGE_TLV_ED25519` (0x24) | `signature[64]` field in fixed header. `EOS_TLV_ED25519` (0x24) is defined but unused |
| Security counter | `IMAGE_TLV_SEC_CNT` (0x50) | `EOS_TLV_MIN_SEC_VER` (0x50), read by `eos_rollback_read_image_counter()` (`core/rollback.c`) only when `tlv_len` is non-zero and the area matches `tlv_hash` |

**Rationale:** A fixed-layout header with known offsets keeps parsing code small and enables constant-time field access. TLV is used for optional/extensible metadata only.

### 2.2 Hash-Then-Verify-Signature

**mcuboot pattern:** First compute the hash of the image payload, then verify the signature over the hash. This separates integrity from authenticity.

**eBootloader adoption:** Same order, with the signature covering the whole signed header prefix rather than the hash alone (`core/image_verify.c`):

```text
Step 1: eos_image_verify_integrity()
  → If EOS_IMG_FLAG_HASH_SHA256 is set: SHA-256 over the payload, else CRC32
  → Compare against the header hash field (computed twice, against fault injection)
  → FAIL → reject image (EOS_ERR_CRC)

Step 2: eos_image_verify_signature()
  → Reject sig_type EOS_SIG_NONE, EOS_SIG_CRC32, EOS_SIG_SHA256
  → Verify Ed25519 over the first EOS_IMG_SIGNED_LEN (92) header bytes:
    sizes, addresses, version, flags, hash[], sig_type, sig_len, tlv_len, tlv_hash
  → FAIL → reject image (EOS_ERR_SIGNATURE)
```

Stage-1 (`stage1/jump_app.c`), the slot manager (`core/slot_manager.c`) and recovery VERIFY run both functions, and `core/fw_update.c` streams SHA-256 over the payload and then calls `eos_image_verify_signature()`; there is no build option that skips the signature check. Because `flags` is signed, a signed image cannot be switched from SHA-256 to CRC32 without breaking its signature.

**Rationale:** This is a well-established pattern that enables:
- Early rejection of corrupted images without expensive signature verification
- Separate integrity and authenticity error reporting

### 2.3 Key Hash in TLV

**mcuboot pattern:** Instead of embedding the full public key in the image, mcuboot stores a SHA-256 hash of the public key in the TLV. The bootloader holds the actual public key and compares hashes to select which key to use for verification.

**eBootloader adoption:** Not used for verification. `EOS_TLV_KEYHASH` is defined, `tools/eos_sign.py` writes it, and `eos_keystore_find_by_hash()` exists in `core/keystore.c`, but `eos_image_verify_signature()` verifies against the single active key from `eos_keystore_get_active_key()`: the first provisioned, non-revoked of the two OTP key slots, or the compiled-in key on a board without OTP.

**Benefit:** Enables efficient multi-key support — the bootloader can determine which of its key slots to use without attempting verification with each key.

### 2.4 Security Counter

**mcuboot pattern:** A monotonic security counter is stored in the image TLV (`IMAGE_TLV_SEC_CNT`). The bootloader compares it against a device-side counter and rejects images with a lower counter.

**eBootloader adoption:** The image's `EOS_TLV_MIN_SEC_VER` value is compared with the board's monotonic counter by `eos_rollback_verify()` before the jump, and the counter is raised by `eos_rollback_commit()` once the image is confirmed (`core/rollback.c`, `core/bootctl.c`). The counter is a board operation (`monotonic_read` / `monotonic_increment`); only `boards/stm32f4` implements it, as an OTP-backed field. On other boards verification fails closed unless the build defines `EBLDR_ALLOW_NO_ROLLBACK_COUNTER`, which CMake refuses for a non-Debug build of a real board. An image without the TLV reads as counter 0. See [Key Lifecycle — §6](key_lifecycle.md#6-key-revocation-via-monotonic-counter).

---

## 3. Patterns Intentionally Not Adopted

### 3.1 Swap-Based Upgrade

**mcuboot approach:** By default, mcuboot uses a swap-based upgrade strategy. When a new image is placed in the secondary slot, mcuboot swaps the primary and secondary slot contents sector-by-sector. This allows automatic revert if the new image fails to boot.

**eBootloader decision: Not adopted.**

**Reasons:**

| Factor | Swap-Based (mcuboot) | Direct-Write A/B (eBootloader) |
|---|---|---|
| Flash wear | 3× write amplification (read A, read B, write A, write B, write scratch) | 1× write (write to inactive slot) |
| Boot time | Slow first boot after upgrade (swap takes seconds) | Instant — no data movement at boot |
| Scratch area | Requires dedicated scratch partition | Not needed |
| Code complexity | Complex swap state machine with resume-on-interrupt | Simple: select slot, verify, jump |
| Anti-tearing | Swap status tracked in dedicated area | Only boot control block needs anti-tearing |
| Flash size | Requires scratch area (~1 sector minimum) | No overhead |
| Recovery | Automatic revert via swap-back | Rollback by switching `active_slot` pointer |

**eBootloader approach:** Direct-write with A/B slot selection. The inactive slot is written through the `eos_fw_update_*` API (`core/fw_update.c`, which refuses to write the active slot) or the recovery WRITE command. A pending upgrade is booted as a test boot (`EOS_FLAG_TEST_BOOT`) by `eos_boot_policy_select()` (`core/boot_policy.c`); the image confirms itself with `eos_bootctl_confirm()`. If `boot_attempts` reaches `max_attempts`, or the active image is invalid, stage-1 switches `active_slot` to the other slot. No data is moved between slots at boot time.

### 3.2 Overwrite-Only Upgrade

**mcuboot approach:** An alternative mode where the secondary slot image is copied to the primary slot, destroying the previous primary image.

**eBootloader decision: Not adopted.**

**Reason:** Overwrite-only eliminates rollback capability. eBootloader always maintains two slot copies for resilience.

### 3.3 Direct-XIP (Execute in Place)

**mcuboot approach:** Each slot holds an image built to execute from that slot's address (images are not position-independent). mcuboot selects the slot to execute from without copying or swapping.

**eBootloader decision: Similar in effect.** Stage-1 does not copy the image: `eboot_jump_to_app()` (`stage1/jump_app.c`) jumps to the signed `entry_addr` (falling back to `load_addr`, then to the payload in the slot), so an image is built for the address it runs from, as in mcuboot direct-XIP. Slot selection is done by `eos_boot_policy_select()` (see 3.1).

---

## 4. Architectural Differences

### 4.1 HAL Abstraction

| Aspect | mcuboot | eBootloader |
|---|---|---|
| Flash interface | `flash_area` API (`flash_area_open`, `flash_area_read`, etc.) | `eos_board_ops_t` vtable with function pointers |
| Registration | Compile-time via `flash_map` configuration | At boot: stage-0 calls `eos_hal_init(board_get_ops())` (`stage0/hw_init_minimal.c`) |
| Multi-board | Board selection via Kconfig/CMake | Compile-time via the `EBLDR_BOARD` CMake option (one board port per build). A runtime registry (`EBOOT_REGISTER_BOARD`, `eos_board_detect()` in `hal/board_registry.c`) exists; two ports (`qemu_arm64`, `stm32mp1`) register with it, and stage-0 does not use it |
| Watchdog | Port hook (`MCUBOOT_WATCHDOG_FEED`) | `eos_board_ops_t.watchdog_init/feed` |
| UART | Not part of mcuboot HAL | `eos_board_ops_t.uart_init/send/recv` for recovery |
| Reset control | Not part of mcuboot HAL | `eos_board_ops_t.system_reset`, `get_reset_reason` |
| Jump/handoff | Direct function call to app entry | `eos_board_ops_t.jump(vector_addr)`; the board sets the stack (for example `stm32f4_jump()` loads MSP from the vector table). `eos_hal_set_msp()` is used by `core/rtos_boot.c` |

**Rationale:** The vtable keeps the core code board-independent, and the registry in `hal/board_registry.c` allows runtime board detection for SoC families with board variants, although in-tree builds select one board at configure time. The HAL also integrates recovery, watchdog, and UART — mcuboot delegates these to the underlying RTOS.

### 4.2 Multi-Architecture Support

`boards/` holds 83 board ports. A port always builds as a library (`board_<name>`); stage-0 and stage-1 firmware images are linked only for boards that ship `<board>_stage0.ld` and `<board>_stage1.ld`, which today are `stm32f4` and `cortex_r5`. The eBootloader column below says which of those applies.

| Architecture | mcuboot | eBootloader |
|---|---|---|
| ARM Cortex-M (M0, M3, M4, M7, M33) | Primary target | Board ports; stage-0/stage-1 images for `stm32f4` (Cortex-M4) |
| ARM Cortex-A (A53, A72) | No | Board ports (for example `imx8m`, `rpi4`, `qemu_arm64`, `cortex_a*`); no stage linker scripts |
| ARM Cortex-R (R5F) | No | Board ports; stage-0/stage-1 images for `cortex_r5` |
| RISC-V (RV32, RV64) | Limited | Board ports (`riscv32`, `riscv64_virt`, `sifive_u`, `esp32c3`); no stage linker scripts |
| x86 / x86_64 | No | Board ports (`x86`, `x86_64_efi`); no stage linker scripts |
| Xtensa | No | Board ports (`esp32`, `esp32s3`, `xtensa_hifi`); no stage linker scripts |
| PowerPC | No | Board ports (`powerpc`, `ppc64`); no stage linker scripts |
| SPARC, M68K, SH4, MIPS, etc. | No | Board ports; no stage linker scripts |

eBootloader's `eos_platform_t` enum in `eos_hal.h` defines 24 platform targets. The `eos_hal_set_msp()` inline function includes architecture-specific assembly for ARM M-profile, R-profile, AArch64, other Armv7-and-earlier cores, and RISC-V; on other targets it does nothing.

### 4.3 Boot Stages

| Aspect | mcuboot | eBootloader |
|---|---|---|
| Stage count | 2 (ROM → mcuboot → app) | 3 (ROM → stage-0 → stage-1 → app) |
| First-stage size | ~32–64 KB typical | `stm32f4`: 16 KB (stage-0) + 48 KB (stage-1); `cortex_r5`: 64 KB ATCM (stage-0) + 48 KB (stage-1) |
| Stage-0 purpose | N/A | Minimal init, debug lock and bootloader write protection, recovery check, pending stage-1 replacement, stage-1 SHA-256 check (`EBLDR_VERIFY_STAGE1`) |
| Recovery | Optional serial recovery (SMP server, mcumgr client) | Built-in UART recovery with a 10-command protocol (see 4.4) |

**Rationale:** The two-stage split (stage-0 + stage-1) keeps the root-of-trust code surface minimal (16 KB on `stm32f4`). Stage-0 can be locked in flash and rarely updated, while stage-1 can be updated more frequently with new boot policies. mcuboot is a single monolithic bootloader.

### 4.4 Recovery Mechanism

| Aspect | mcuboot | eBootloader |
|---|---|---|
| Built-in recovery | Optional serial recovery: an SMP server over a serial interface | UART command protocol (10 commands, `core/recovery.c`) |
| Recovery trigger | N/A | Hardware pin (`recovery_pin_asserted`), or `EOS_FLAG_FORCE_RECOVERY` / `EOS_FLAG_FACTORY_RESET` in the boot control block (`stage0/recovery_entry.c`); stage-1 also enters recovery when no slot is bootable |
| Remote recovery | Depends on app/RTOS | UART: PING, INFO, ERASE, WRITE, VERIFY, BOOT, LOG, RESET, FACTORY, AUTH |
| Brick recovery | External programmer (JTAG/SWD) | UART recovery before JTAG is needed, but ERASE, WRITE, VERIFY, BOOT, FACTORY and LOG require AUTH, and AUTH needs the board's `rng_get` operation, which no board under `boards/` provides. On in-tree boards only PING, INFO and RESET work |

---

## 5. Security Features Comparison

| Security Feature | mcuboot | eBootloader | Notes |
|---|---|---|---|
| **Image integrity** | SHA-256 in TLV | SHA-256 in header when `EOS_IMG_FLAG_HASH_SHA256` is set, otherwise CRC32 | Same algorithm, different metadata format; the flag is covered by the signature |
| **Signature algorithms** | RSA-2048/3072, ECDSA-P256, Ed25519 | Ed25519 only. `EOS_SIG_ECDSA` is a reserved value that `eos_image_verify_signature()` rejects | eBootloader focuses on Ed25519 for size/speed |
| **Key storage** | Compiled-in public key hash | Two OTP key slots on boards with `otp_read` (only `stm32f4`); otherwise one compiled-in key (`EBLDR_PRODUCTION_KEY`, or the RFC 8032 test key in Debug/bring-up builds). No secure-element path in the code | |
| **Multi-key support** | Up to N keys via key hash TLV | Dual-slot (primary + backup) with clear-to-revoke OTP byte | Sufficient for rotation; simpler implementation |
| **Anti-rollback** | Security counter in TLV | `EOS_TLV_MIN_SEC_VER` in TLV against a board monotonic counter (only `stm32f4` implements one; fails closed elsewhere) | Same concept, different storage |
| **Payload encryption** | AES-128/256-CTR; key via RSA-OAEP, AES-KW, ECIES-P256 or ECIES-X25519 | Not in the boot path. `core/fw_decrypt.c` (AES-256-GCM) is built but has no caller outside tests; `eos_secure_boot()` refuses encrypted images | |
| **Swap protection** | Swap status tracking | Not applicable (no swap) | eBootloader avoids swap complexity |
| **Debug lock** | Not managed | Stage-0 calls the board's `debug_lock` operation, except in a Debug build of a real board; only `stm32f4` provides one | Integrated into boot chain |
| **Recovery auth** | Not applicable | Challenge-response over a 32-byte OTP secret, `SHA-256(challenge \|\| secret)`, with exponential back-off; needs `rng_get`, which no in-tree board provides | eBootloader authenticates recovery sessions |
| **Boot logging** | Minimal | 32-entry ring (`EOS_BOOT_LOG_MAX`) of 16-byte entries at the board's `log_addr` | Audit trail of boot decisions |
| **Hardware dependencies** | Port's flash driver behind the `flash_area` API | Bare-metal HAL vtable | eBootloader has no RTOS dependency |

---

## 6. When to Choose Which

| Scenario | Recommended | Reason |
|---|---|---|
| Zephyr/Mynewt project on Cortex-M | mcuboot | Native integration, community support |
| Multi-arch project (ARM + RISC-V + x86) | eBootloader | Board ports for many architectures; stage images link only for `stm32f4` and `cortex_r5` today |
| Bare-metal with no RTOS | eBootloader | No RTOS dependency; self-contained HAL |
| Need a custom UART recovery protocol | eBootloader | 10-command recovery protocol included (mcuboot offers SMP-based serial recovery instead); destructive commands need a board with `rng_get` and a provisioned OTP secret |
| Need swap-based upgrade with scratch | mcuboot | Mature swap implementation |
| Need minimal flash overhead | eBootloader | No scratch partition; A/B direct-write |
| Need boot audit logging | eBootloader | Boot log ring in flash |
| Existing mcuboot deployment | mcuboot | Migration cost outweighs benefits |

---

## References

- [mcuboot Documentation](https://docs.mcuboot.com/)
- [Secure Boot Chain](secure_boot_chain.md)
- [Architecture](architecture.md)
- [Security Model](security.md)
- [Key Lifecycle](key_lifecycle.md)

---

## Upstream CVE watch (2026-10-07)

eBoot audits itself against upstream bootloader components (Mbed TLS,
U-Boot, TF-A, GRUB2), but "we checked the latest" goes stale the day after
release. Standing subscription for the audit-comparison loop:

- **Subscribe**: the monthly dev.to "Open-Source Device CVEs: What to Patch
  by Vertical" series as the bootloader-class upstream baseline. Monthly
  cadence, per-vertical tables; it is the human-readable layer over the
  raw CVE feeds for exactly the component set eBoot tracks.

- **September-2026 datapoint**: U-Boot 2026.07 did not clear the month —
  network-boot fixes landed in **2026.10-rc3..rc5**. Any eBoot audit
  comparison that baselines against 2026.07 is stale on the network-boot
  surface; the comparison must re-baseline against **2026.10 on release**.

- **Tie to ZDS day-1 work**: mine the MCUboot measured-boot patterns from
  the Zephyr Developer Summit day-1 CRA-readiness and secure-boot sessions
  against the UART-recovery-auth findings in the current audit cycle —
  measured boot is the mechanism that turns "we verified the image" into
  "we can prove what booted."
