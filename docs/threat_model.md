# Threat Model — eBootloader

> **Methodology:** STRIDE (Spoofing, Tampering, Repudiation, Information Disclosure, Denial of Service, Elevation of Privilege)
>
> **Last updated:** 2026-12-24
>
> **Scope:** eBootloader staged boot system (stage-0, stage-1, recovery, flash storage, firmware update pipeline)
>
> **Status rule:** a mitigation is marked Mitigated or Partial only if the code on `master` implements it; Partial and Planned rows say what is missing. Region sizes are the STM32F4 values from `boards/stm32f4/board_stm32f4.h`.

---

## 1. Assumptions

### 1.1 Physical Access Model

| Assumption | Description |
|---|---|
| **Field deployment** | Devices are deployed in physically accessible locations (edge gateways, industrial controllers, IoT endpoints). An attacker may gain physical access to the device enclosure. |
| **Debug ports** | JTAG/SWD debug headers may be populated on development boards but should be disabled or locked in production builds. |
| **UART access** | The recovery UART is accessible with enclosure removal. Production builds must authenticate recovery sessions. |
| **Chip decapping** | Invasive silicon attacks (decapping, FIB probing) are out of scope for the base threat model. Devices requiring this level of protection should use a discrete secure element. |

### 1.2 Deployment Context

| Parameter | Value |
|---|---|
| Target platforms | Cortex-M0/M3/M4/M7/M33, Cortex-A53/A72, Cortex-R5F, RISC-V RV32/RV64 |
| Connectivity | Devices may be network-connected (OTA updates via application firmware) |
| Lifetime | 5–15 year field deployment |
| Update frequency | Quarterly security patches, ad-hoc critical fixes |
| Regulatory context | ISO/IEC 20243 (supply chain), ISO/IEC/IEEE 15288:2023 (secure lifecycle) |

---

## 2. Trust Boundaries

```text
┌──────────────────────────────────────────────────┐
│                   Silicon ROM                     │
│           (immutable, vendor-provided)            │
├─ ─ ─ ─ ─ ─ TB-1: ROM → Stage-0 ─ ─ ─ ─ ─ ─ ─ ─┤
│              Stage-0 (eBootloader)                │
│      16 KB — minimal HW init, recovery check      │
├─ ─ ─ ─ ─ ─ TB-2: Stage-0 → Stage-1 ─ ─ ─ ─ ─ ─┤
│              Stage-1 (E-Boot)                     │
│    48 KB — image scan, boot policy, boot log      │
├─ ─ ─ ─ ─ ─ TB-3: Stage-1 → Application ─ ─ ─ ─ ┤
│              Application Firmware                 │
│         256 KB × 2 slots (A/B)                    │
└──────────────────────────────────────────────────┘

External boundaries:
  TB-4: UART Recovery Interface (physical)
  TB-5: Flash Storage (internal/external NOR/NAND)
  TB-6: Debug Interface (JTAG/SWD)
  TB-7: Firmware Update Pipeline (OTA → application → slot write)
```

### Boundary Descriptions

| Boundary | From | To | Data Crossing | Protection |
|---|---|---|---|---|
| TB-1 | Silicon ROM | Stage-0 | Execution handoff, vector table | ROM validates stage-0 hash (SoC-dependent) |
| TB-2 | Stage-0 | Stage-1 | Execution handoff, boot control block in flash | Stage-0 compares the SHA-256 of stage-1 with a digest embedded at build time (`EBLDR_VERIFY_STAGE1`); no header, signature or version check |
| TB-3 | Stage-1 | Application | Execution handoff, boot state | Stage-1 verifies application image header, hash, Ed25519 signature and `EOS_TLV_MIN_SEC_VER` security counter |
| TB-4 | External host | Stage-0/Stage-1 | UART packets (PING, ERASE, WRITE, BOOT, etc.) | Packet format validation; challenge-response AUTH required for ERASE, WRITE, VERIFY, BOOT, FACTORY and LOG |
| TB-5 | Flash IC | CPU | Image payloads, boot control block, boot log | CRC32 on the boot control block; SHA-256 (or CRC32) + Ed25519 signature on images; no encryption |
| TB-6 | Debug probe | CPU | Memory read/write, halt, step | Board `debug_lock` op called by stage-0 (STM32F4: RDP level 1); no other board implements it |
| TB-7 | Cloud/server | Application → Flash | Firmware image bytes | Application-layer TLS; bootloader verifies image before activation |

---

## 3. Attack Surfaces

### 3.1 UART Recovery Protocol

- **Interface:** `eos_hal_uart_send()` / `eos_hal_uart_recv()` via `eos_board_ops_t` function pointers
- **Packet format:** `[cmd:1][slot:1][len:2][offset:4]` — 8-byte header
- **Commands exposed:** PING, INFO, ERASE, WRITE, VERIFY, BOOT, LOG, RESET, FACTORY, AUTH (`core/recovery.c`)
- **Attack vector:** Malformed packets, unauthorized firmware replacement, command injection

### 3.2 Flash Contents

- **Regions:** Slot A (256 KB), Slot B (256 KB), Recovery (128 KB), Boot control primary (128 KB), Boot control backup (128 KB), Boot log (64 KB) -- one or more whole flash sectors each
- **Attack vector:** Direct flash modification (physical), corrupted OTA writes, bit-flip attacks

### 3.3 JTAG/SWD Debug Interface

- **Attack vector:** Memory extraction, firmware dumping, runtime state manipulation, bypassing boot verification
- **Notes:** Debug lock mechanism is platform-dependent (e.g., STM32 RDP level, nRF APPROTECT). Only `boards/stm32f4` implements the `debug_lock` op

### 3.4 Firmware Update Pipeline

- **Flow:** Cloud → Application (TLS download) → `eos_fw_update_begin()` / `eos_fw_update_write()` / `eos_fw_update_finalize()` to the inactive slot (finalize verifies hash, signature and security counter) → `eos_fw_request_upgrade()` → reboot → Stage-1 verification
- **Attack vector:** Man-in-the-middle on OTA channel, supply chain compromise, malicious update server

### 3.5 Boot Control Block

- **Structure:** `eos_bootctl_t` — 160 bytes (15 32-bit fields, the 68-byte ADR-022 `replace_intent` record, 7 reserved words and a CRC32), stored twice
- **Fields at risk:** `active_slot`, `pending_slot`, `boot_attempts`, `max_attempts`, `flags`
- **Attack vector:** Corrupt control block to force boot to attacker-controlled slot, reset boot attempts to prevent rollback, set factory reset flag

---

## 4. Threat Matrix

### TB-1: ROM → Stage-0

| ID | STRIDE | Threat | Likelihood | Impact | Risk | Mitigation | Status |
|---|---|---|---|---|---|---|---|
| T-101 | Tampering | Attacker modifies stage-0 binary in flash | Low | Critical | High | ROM hash verification (SoC-dependent); debug lock; HAL allow-list + STM32F4 WRP for the bootloader region | Partial |
| T-102 | Elevation of Privilege | Stage-0 contains vulnerability allowing arbitrary code execution | Low | Critical | High | Minimal code surface (16 KB region; `tools/check_stage0_size.py`); no `malloc`/`free` in `core/`, `stage0/`, `stage1/` or `hal/`; free RAM filled with a canary pattern at reset (post-mortem only, no runtime stack check). Stage-0 also links the UART recovery protocol | Partial |
| T-103 | Information Disclosure | Stage-0 leaks key material or secrets via UART during early init | Low | High | Medium | No secrets processed during stage-0 init; UART output limited to recovery mode. Recovery (reachable from stage-0) reads the OTP recovery secret for AUTH and zeroes it after use | Mitigated |

### TB-2: Stage-0 → Stage-1

| ID | STRIDE | Threat | Likelihood | Impact | Risk | Mitigation | Status |
|---|---|---|---|---|---|---|---|
| T-201 | Tampering | Attacker replaces stage-1 binary with malicious code | Medium | Critical | High | Stage-0 compares the SHA-256 of stage-1 with a digest embedded at build time (`stage0/jump_stage1.c`, `EBLDR_VERIFY_STAGE1`, default ON) and enters recovery on mismatch; HAL allow-list + STM32F4 WRP for the bootloader region. No signature check: an attacker who can rewrite stage-0 too is not stopped | Partial |
| T-202 | Spoofing | Attacker presents old stage-1 version to exploit known vulnerability | Medium | High | High | The build-time digest admits only the stage-1 that stage-0 was built with, so an older stage-1 alone fails the check. The ADR-022 replacement path checks the staged image's `EOS_TLV_MIN_SEC_VER` with `eos_rollback_verify()` and commits it with `eos_bootloader_replace_commit_counter()` (boards with a monotonic counter). An old stage-0 + stage-1 pair written together (probe access) is not stopped | Mitigated |
| T-203 | Denial of Service | Corrupt stage-1 image prevents boot | Low | High | Medium | Recovery mode fallback; redundant boot control block | Mitigated |
| T-204 | Elevation of Privilege | Stage-1 runs with same privilege as stage-0 (no isolation) | Medium | High | Medium | MPU configuration at stage boundary (Phase 3); `eos_mpu_boot.h`. Not at the stage-0/stage-1 boundary: the only MPU programming is `eos_mpu_set_default()` in `stage1/jump_app.c` before the application jump | Planned |

### TB-3: Stage-1 → Application

| ID | STRIDE | Threat | Likelihood | Impact | Risk | Mitigation | Status |
|---|---|---|---|---|---|---|---|
| T-301 | Tampering | Attacker modifies application firmware in flash | Medium | Critical | High | Payload SHA-256 (or CRC32 when `EOS_IMG_FLAG_HASH_SHA256` is clear) plus an Ed25519 signature over the header prefix, checked by `eos_slot_scan_all()` and again by `eboot_jump_to_app()`; no build option skips the signature | Mitigated |
| T-302 | Spoofing | Rollback to older firmware version with known vulnerabilities | Medium | High | High | Image security counter in the signed-header-authenticated `EOS_TLV_MIN_SEC_VER` TLV, checked against the device monotonic counter by `eos_rollback_verify()` at install and boot; boards without a counter fail closed unless built with `EBLDR_ALLOW_NO_ROLLBACK_COUNTER` (Debug/host only). `eos_image_check_version()` is not used for this. Only `boards/stm32f4` has a counter, and no signing tool writes the TLV yet | Partial |
| T-303 | Information Disclosure | Unencrypted firmware reveals intellectual property | Medium | Medium | Medium | AES-256-GCM payload encryption (Phase 3); `EOS_IMG_FLAG_ENCRYPTED`. `core/fw_decrypt.c` exists but no boot or update path calls it | Planned |
| T-304 | Denial of Service | Both slots contain invalid images, device is bricked | Low | Critical | Medium | Stage-1 enters UART recovery when no slot is bootable; recovery can write and boot slot A or B, but only after AUTH, which no in-tree board can complete (no `rng_get`, see T-401). No recovery image is booted from the recovery partition (it is the ADR-022 staging area) | Partial |
| T-305 | Repudiation | No audit trail of which firmware version was booted | Low | Medium | Low | Boot log records slot, version, verification result, reset reason | Mitigated |
| T-306 | Elevation of Privilege | Application gains ability to overwrite bootloader regions | Low | Critical | Medium | HAL flash write/erase allow-list refusing the bootloader region on boards that declare it, plus STM32F4 WRP (nWRP, sectors 0–3) via `eos_bootloader_protect.h`; other boards gated (no primitive) | Partial |
| T-307 | Tampering | Attacker edits image header metadata (entry point, load address, integrity flags) while keeping a valid signature | Medium | Critical | High | Signature covers `EOS_IMG_SIGNED_LEN` bytes of the header, not `hash[]` alone (image header v2) | Mitigated |

### TB-4: UART Recovery Interface

| ID | STRIDE | Threat | Likelihood | Impact | Risk | Mitigation | Status |
|---|---|---|---|---|---|---|---|
| T-401 | Spoofing | Unauthorized party connects to UART and replaces firmware | Medium | Critical | High | ERASE, WRITE, VERIFY, BOOT, FACTORY and LOG require AUTH: a 32-byte challenge from the board `rng_get` op, answered with SHA-256(challenge \|\| OTP secret at `0x180`); exponential backoff, 5-failure limit; no entropy or unprovisioned secret fails. Images written are still signature-checked before boot. No in-tree board implements `rng_get`, so these commands cannot be unlocked today | Mitigated (fails closed) |
| T-402 | Tampering | Malformed UART packets corrupt flash or boot state | Medium | High | High | Packet validation; length bounds checking; writes limited to slot A/B ranges (`eos_recovery_write_in_range()`); no per-packet CRC on write data | Partial |
| T-403 | Denial of Service | Flood UART with garbage to prevent legitimate recovery | Low | Medium | Low | Command timeout; watchdog feed during recovery while a UART transport is present (not fed, and no command handled, when `uart_init` is missing or fails); AUTH backoff only, no general rate limiting | Partial |
| T-404 | Information Disclosure | INFO discloses flash geometry and, since #139, a capability byte (`caps`: has RNG, has OTP); LOG discloses boot history | Low | Medium | Low | LOG requires AUTH (`cmd_requires_auth()`). INFO is deliberately unauthenticated per ADR-021: everything it discloses an attacker learns by trying, and the integrator needs it before AUTH to diagnose a board with no entropy source | Mitigated (INFO accepted per ADR-021) |
| T-405 | Repudiation | Recovery operations not logged | Medium | Medium | Medium | Boot log records recovery entry, AUTH success/failure/no-entropy/unprovisioned, and factory reset. Other commands and the exit reason are not logged | Partial |
| T-406 | Elevation of Privilege | FACTORY command erases all data without authorization | Medium | Critical | High | FACTORY requires AUTH; no separate confirmation sequence | Mitigated |

### TB-5: Flash Storage

| ID | STRIDE | Threat | Likelihood | Impact | Risk | Mitigation | Status |
|---|---|---|---|---|---|---|---|
| T-501 | Tampering | Direct flash modification via physical access or glitch attack | Low | Critical | Medium | SHA-256 + signature verification at boot; STM32F4 flash write protection (WRP) for the bootloader region | Partial |
| T-502 | Tampering | Power loss during boot control block write corrupts metadata | Medium | High | High | Anti-tearing dual-write (primary + backup); CRC32 validation on load | Mitigated |
| T-503 | Information Disclosure | Flash contents readable via chip-off or debug interface | Low | High | Medium | Debug lock (STM32F4 RDP level 1 blocks debug-port flash reads); payload encryption (Phase 3) not wired; chip-off not addressed | Partial |
| T-504 | Denial of Service | Flash wear-out from excessive erase/write cycles | Low | High | Low | Proposed: wear-leveling for boot control region; write coalescing. Not implemented — `eos_bootctl_save()` erases and rewrites both copies on every save | Monitored |

### TB-6: Debug Interface (JTAG/SWD)

| ID | STRIDE | Threat | Likelihood | Impact | Risk | Mitigation | Status |
|---|---|---|---|---|---|---|---|
| T-601 | Information Disclosure | Firmware and secrets extracted via debug probe | Medium | Critical | High | Stage-0 calls the board `debug_lock` op in every board build except Debug (`EBLDR_DEBUG_BUILD`); STM32F4 programs RDP level 1 (never level 2), effective at the next reset. Stage-0 does not check the result, and no other board (e.g. nRF APPROTECT) implements the op | Partial |
| T-602 | Tampering | Runtime memory modified to bypass signature checks | Medium | Critical | High | Debug lock (as T-601); the SHA-256 integrity check and the signature check are each computed twice and both must pass, and the stage-1 digest is computed once and compared twice (fault-injection hardening; the CRC32 integrity path runs once). No glitch detector | Partial |
| T-603 | Elevation of Privilege | Debug interface used to execute arbitrary code | Medium | Critical | High | Debug lock (as T-601). No conditional compilation removes debug hooks; `EBLDR_DEBUG_BUILD` only skips the lock and write protection | Partial |

### TB-7: Firmware Update Pipeline

| ID | STRIDE | Threat | Likelihood | Impact | Risk | Mitigation | Status |
|---|---|---|---|---|---|---|---|
| T-701 | Tampering | Man-in-the-middle modifies firmware image during OTA download | Medium | Critical | High | Application-layer TLS (application's responsibility); `eos_fw_update_finalize()` verifies the signature before marking a slot bootable (ADR-020), and stage-1 verifies it again before boot | Mitigated |
| T-702 | Spoofing | Attacker impersonates update server | Medium | High | High | Image signed with the Ed25519 key is required at install and boot, so a spoofed server cannot supply a bootable image without the signing key; certificate pinning is the application's responsibility | Mitigated (bootloader side) |
| T-703 | Repudiation | No record of who authorized a firmware update | Low | Medium | Low | Boot log records update source, version, timestamp | Planned |
| T-704 | Denial of Service | Repeated invalid update attempts exhaust flash erase cycles | Low | Medium | Low | Proposed: rate limiting on update requests; validate header before erase. Not implemented — `eos_fw_update_begin()` erases the target slot before any header byte is received | Monitored |

**External evidence — CVE-2026-86326 (Moxa, Oct 2026).** Moxa MGate
MB3000/EIP3000/5000 gateways do not verify firmware authenticity
(CVSSv4 8.6, MPSA-269540) — and **no firmware fix shipped at disclosure**;
customers were given a compensating-controls playbook only. This is the
exact flaw class the #162 Ed25519 envelope answers, and the "no fix
shipped" detail is why eBoot's verify-before-boot must be fail-closed
(boot refuses unsigned firmware) rather than advisory: when the vendor
never patches, the device's only protection is the one baked into the
boot chain.

**External evidence — CVE-2026-84411 (MikroTik RouterOS, Oct 2026).**
Unauthenticated RCE via integer underflow in the RouterOS HTTP login
(CVSS 9.8, CISA advisory) — a single crafted request, all RouterOS <7.24.
Patched in 7.24, but field adoption is ~zero as of Oct 5: the patch exists
and the fleet is still vulnerable. The "patch-available-but-not-deployed"
class — the device's own boot chain cannot rely on the vendor's update
cadence reaching it in time.

**External evidence — CVE-2026-105484 (TOTOLINK X6000R, Oct 2026).**
Unauthenticated RCE (CVSS 10.0) with **no patched firmware confirmed at
disclosure** — a second "no firmware fix at disclosure" case alongside the
Moxa row above. When neither a patch nor a timeline exists, fail-closed
verify-before-boot is the only control the device actually has.

---

## 5. Risk Summary

Counts are of the Risk column in §4 (the rating before mitigation), 31 threats in total.

| Risk Level | Count | Threats |
|---|---|---|
| **Critical** | 0 | — |
| **High** | 16 | T-101, T-102, T-201, T-202, T-301, T-302, T-307, T-401, T-402, T-406, T-502, T-601, T-602, T-603, T-701, T-702 |
| **Medium** | 9 | T-103, T-203, T-204, T-303, T-304, T-306, T-405, T-501, T-503 |
| **Low** | 6 | T-305, T-403, T-404, T-504, T-703, T-704 |

By status: 12 Mitigated (including qualified entries T-401, T-404, T-702), 14 Partial, 3 Planned (T-204, T-303, T-703), 2 Monitored (T-504, T-704).

> **Note:** No risks are rated Critical overall. Residual risk stays High for the High-rated threats whose status is Partial — mainly the debug interface (T-601 to T-603, STM32F4 only and unchecked) and anti-rollback on boards without a monotonic counter (T-302).

---

## 6. Mitigation Roadmap

### Implemented

| Control | Threats Addressed |
|---|---|
| Payload SHA-256 (CRC32 fallback) on images; CRC32 on boot control block | T-301, T-501 |
| Ed25519 signature over the header prefix, required on boot, install and recovery-verify paths | T-301, T-307, T-701, T-702 |
| Stage-1 SHA-256 checked by stage-0 against a build-time digest | T-201 (partial), T-202 |
| Anti-rollback: `EOS_TLV_MIN_SEC_VER` vs. board monotonic counter (STM32F4 only; others fail closed) | T-202, T-302 (partial) |
| Dual boot control block with CRC, anti-tearing write order | T-502, T-203 |
| Boot log with reset reason, slot and version | T-305 |
| Recovery mode with packet validation and slot-range checks | T-304 (partial), T-402 (partial) |
| Recovery challenge-response AUTH (needs board `rng_get` + OTP secret) | T-401, T-404, T-406, T-405 (partial) |
| Stage-0 debug lock through the board op (STM32F4 RDP level 1) | T-601, T-602, T-603 (all partial), T-503 (partial) |
| Bootloader self-protection (HAL allow-list + STM32F4 WRP) | T-101 (partial), T-306 (partial), T-501 |

### Planned or incomplete

| Control | Threats Addressed | State |
|---|---|---|
| Stage-0 verifying stage-1 by signature instead of build-time digest | T-201 | Not implemented; prerequisite for usable ADR-022 replacement |
| Key hash in image TLV checked at boot | T-701, T-702 | `tools/eos_sign.py` writes `EOS_TLV_KEYHASH`; nothing verifies it |
| Signing tool support for `EOS_TLV_MIN_SEC_VER` | T-302 | Only test fixture generators write it |
| Monotonic counter on boards other than STM32F4 | T-302 | Not implemented |
| AES-256-GCM payload encryption | T-303, T-503 | `core/fw_decrypt.c` exists, not wired |
| MPU isolation between stages | T-204, T-306 | Only a default layout before the application jump |
| Checked debug lock and support on other boards | T-601, T-602, T-603 | Result ignored in stage-0; STM32F4 only |
| Flash write protection on other boards | T-101, T-306 | STM32F4 only |
| Recovery logging of every command | T-405 | Auth events, entry and factory reset only |
| Boot-control wear management, header check before erase | T-504, T-704 | Not implemented |
| Board `rng_get` implementations | T-401 | None in-tree; recovery AUTH cannot succeed |

### Watch items — external dependencies

| Item | Detail | eBoot impact | Status |
|---|---|---|---|
| ESP-IDF v6.1 disables ECDSA Secure Boot V2 on ESP32-H2/C5/P4 | Disabled "due to a security vulnerability found in the ECDSA based Secure Boot flow"; details promised in chip errata. 192-bit curve removed. | If eBoot's ESP32 trust path assumes the ECDSA-SBv2 flow, it inherits the vulnerability. Verify the assumption and plan the migration to the v6.1-supported flow. | Monitored |
| ESP-IDF v6.1: ESP32-P4 default silicon rev v3.0 | Images must target the revision they ship for. | eBoot ESP32-P4 bring-up docs must name the rev. | Monitored |
| ESP-IDF v6.1 fixes LP-SPI MISO bug (v6.0-6.0.3) |  | Relevant to SPI flash attach on affected parts. | Monitored |

---

## 7. Risk Assessment Method

Consistent with [risk_register.md](compliance/risk_register.md):

- **Likelihood:** Low / Medium / High
- **Impact:** Low / Medium / High / Critical
- **Overall Risk:** Derived from likelihood × impact matrix:

| | Low Impact | Medium Impact | High Impact | Critical Impact |
|---|---|---|---|---|
| **High Likelihood** | Medium | High | High | Critical |
| **Medium Likelihood** | Low | Medium | High | High |
| **Low Likelihood** | Low | Low | Medium | Medium |

- **Status:** Open / Monitored / Partial / Planned / Mitigated / Closed

---

## 8. Review Schedule

| Activity | Frequency | Owner |
|---|---|---|
| Threat model review | Every major release | Security lead |
| Risk rating update | Quarterly | Project lead |
| New attack surface assessment | On architecture change | Development team |
| Penetration test (UART, flash) | Annually | External assessor |

---

## References

- [Security Model](security.md)
- [Risk Register](compliance/risk_register.md)
- [Architecture](architecture.md)
- [Key Lifecycle](key_lifecycle.md)
- [Secure Boot Chain](secure_boot_chain.md)
