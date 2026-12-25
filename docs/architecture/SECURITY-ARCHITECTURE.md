# eBoot: security architecture

- Status: Proposed
- Last verified against: master at 37bab41
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

This file describes assets, trust boundaries, zones, keys and signing, and the controls that exist or that the design requires. Open security findings are tracked through private security advisories (backlog item EI15); this document does not describe them. Vulnerability reporting follows [`SECURITY.md`](../../SECURITY.md).

## Assets

| Asset | Where it lives | Why it matters |
| --- | --- | --- |
| Trust anchor (Ed25519 public key) | Compiled in from `EBLDR_PRODUCTION_KEY` ([`cmake/ProductionKey.cmake`](../../cmake/ProductionKey.cmake)) or read from OTP key slots ([`core/keystore.c`](../../core/keystore.c)) | Decides which images the device runs |
| Image signing key (Ed25519 private key) | Off-device, with the release signer; not in the repository and not used by any workflow | Authorises firmware for the fleet |
| Firmware images in slots A, B and recovery | Device flash | Code the device executes |
| Stage-0 and stage-1 | Protected bootloader region of flash (`bootloader_addr`, `bootloader_size` in [`include/eos_hal.h`](../../include/eos_hal.h)) | Root of the boot chain on the device |
| Monotonic security counter | HAL `monotonic_*` operations | Anti-rollback floor |
| Boot-control block and boot log | Flash regions declared by the board port | Slot selection state and boot history |
| Update decryption key | OTP, read through the HAL ([`include/eos_fw_decrypt.h`](../../include/eos_fw_decrypt.h)) | Confidentiality of encrypted updates |
| Recovery authentication secret | Device-provisioned; used for a challenge-response computed as SHA-256 over the challenge followed by the secret (not HMAC) ([`core/recovery.c`](../../core/recovery.c)) | Authorises recovery operations |
| Boot-handoff record | RAM section `.shared_params` ([`core/rtos_params.c`](../../core/rtos_params.c)) | Parameters the payload trusts at start |
| Release artifacts, SBOMs, signatures | GitHub releases, produced by [`.github/workflows/release.yml`](../../.github/workflows/release.yml) | Supply chain for integrators |

## Trust boundaries and zones

ADR-207 defines seven trust zones: Z0 device controller and protection, Z1 trust and audit, Z2 restricted local services, Z3 inference, agents and third-party code, Z4 maintenance, factory and repair, Z5 engineering and CI, Z6 site, fleet and cloud administration. The design places device-side installation and update in Z4 and signing in Z5 (ADR-205 decision 1). It does not name a zone for the stage-0 and stage-1 boot path; EI30 asks for one. **Assumption:** this file treats the boot path as part of the device's Z0 protection domain, because it runs before any runtime service and owns the hardware at reset.

| eBoot part | Zone | Basis | Diagram node |
| --- | --- | --- | --- |
| Stage-0, stage-1, boot policy, verification ([`stage0/`](../../stage0/), [`stage1/`](../../stage1/), [`core/`](../../core/)) | Z0 (assumption) | Not assigned by the design (EI30) | [`diagrams/06-runtime.mmd`](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/diagrams/06-runtime.mmd): target of the edge UPD "eos-updated: maintenance Z4" to C "Deterministic controller Z0" ("authorized update"); eBoot itself is not drawn |
| Install path and recovery session ([`core/fw_update.c`](../../core/fw_update.c), [`core/recovery.c`](../../core/recovery.c)) | Z4 when used for field installation | ADR-205 decision 1: "Device-side eBoot and eFirmware (Z4)" | Diagram 06 node UPD |
| Programming and recovery clients ([`tools/eflash.py`](../../tools/eflash.py), [`tools/uart_recovery.py`](../../tools/uart_recovery.py)) | Z4 factory and repair | ADR-205 decision 1: factory role (Z4), EC09 | [`diagrams/04-hardware-authorization.mmd`](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/diagrams/04-hardware-authorization.mmd) node PKG "Signed release manifest; separate factory or flash approval" |
| Signing tools ([`tools/eos_sign.py`](../../tools/eos_sign.py), [`tools/sign_image.py`](../../tools/sign_image.py)) | Z5, run by the release signer only | ADR-205 decision 1 (release signer, policy owner OD-11) | Diagram 04 node SIGN |
| CI and release workflows ([`.github/workflows/`](../../.github/workflows/)) | Z5 | ADR-205 decision 8 | [`diagrams/05-build-dag.mmd`](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/diagrams/05-build-dag.mmd) nodes VERIFY and REL |

```mermaid
flowchart LR
  subgraph Z5["Z5 engineering, CI, offline signing"]
    SIGNER["Release signer: Ed25519 private key"]
    CI["CI: ci.yml, release.yml (public anchor only)"]
    TOOLS["tools/eos_sign.py, sign_image.py"]
  end
  subgraph Z4["Z4 maintenance, factory programming"]
    EFLASH["tools/eflash.py + vendor tool"]
    UREC["tools/uart_recovery.py"]
    UPDD["eos-updated (EI19, not implemented)"]
  end
  subgraph DEV["Device"]
    subgraph Z0["Z0 boot path (assumption)"]
      S0["Stage-0: stage-1 hash check"]
      S1["Stage-1: image gates"]
      KS[("trust anchor, counter, OTP")]
    end
    PAY["Payload: eos or RTOS"]
  end
  SIGNER --> TOOLS -->|"signed image"| EFLASH
  TOOLS -->|"signed image"| UREC
  EFLASH -->|"debug or ROM programming link"| DEV
  UREC -->|"UART recovery protocol, AUTH"| S1
  UPDD -.->|"flow F20 (target)"| S1
  S1 -.->|"flow F21 (target)"| UPDD
  S0 --> S1
  KS --> S1
  S1 -->|"verified jump, MPU lockdown, EC15 record"| PAY
```

| Boundary | Crosses | Control at the boundary |
| --- | --- | --- |
| Signer to image | Z5 to artifact | Ed25519 signature over the 92-byte signed header prefix ([`include/eos_image.h`](../../include/eos_image.h)) |
| Host to device, recovery | Z4 to device | Recovery session with SHA-256 challenge-response (not HMAC) and exponential back-off ([`core/recovery.c`](../../core/recovery.c)); image checks before boot |
| Host to device, programming | Z4 to device | Vendor tools via [`tools/eflash.py`](../../tools/eflash.py); EC09 controls are a design requirement (below) |
| Maintenance to boot path | Z4 to Z0 (flow F20, F21) | Install-path verification ([`core/fw_update.c`](../../core/fw_update.c)); the maintenance-role side is a design requirement (below) |
| Stage-0 to stage-1 | Inside the boot path | SHA-256 of stage-1 against a build-time hash (`EBLDR_VERIFY_STAGE1`, default ON) ([`stage0/jump_stage1.c`](../../stage0/jump_stage1.c), [`tools/embed_stage1_hash.py`](../../tools/embed_stage1_hash.py)) |
| Stage-1 to payload | Boot path to runtime | Pre-jump gates and MPU lockdown ([`stage1/jump_app.c`](../../stage1/jump_app.c), [`core/mpu_boot.c`](../../core/mpu_boot.c)); entry address from the signed header ([`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) §3) |

The repository's own threat model ([`docs/threat_model.md`](../threat_model.md)) names boundaries TB-1 to TB-7; they map onto the rows above (ROM to stage-0, stage-0 to stage-1, stage-1 to application, UART recovery, flash storage, debug interface, update pipeline).

## Identities, keys and signing

- **Signature scheme.** Ed25519 (RFC 8032), verify-only on the device ([`core/ed25519_verify.c`](../../core/ed25519_verify.c)). Only Ed25519 has a verification path; other signature type identifiers fail the signature gate ([`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) §2 step 4).
- **Key slots and rotation.** Two key slots holding 32-byte public keys with `valid`, `revoked` and `security_version` fields; sources are compiled-in or OTP ([`include/eos_keystore.h`](../../include/eos_keystore.h)). The key lifecycle is described in [`docs/key_lifecycle.md`](../key_lifecycle.md).
- **Trust anchor at build time.** Board builds other than `Debug` refuse to configure without `EBLDR_PRODUCTION_KEY` unless `EBLDR_ALLOW_DEV_KEY` is set explicitly ([`CMakeLists.txt`](../../CMakeLists.txt), [`cmake/ProductionKey.cmake`](../../cmake/ProductionKey.cmake)); the release workflow validates the configured public key with [`tools/check_production_key.py`](../../tools/check_production_key.py) and scans artifacts with [`tools/check_no_dev_anchor.py`](../../tools/check_no_dev_anchor.py).
- **Stage-1 replacement.** A replacement stage-1 must be signed and carry an `EOS_TLV_TARGET` value naming the board ([`include/eos_image_tlv.h`](../../include/eos_image_tlv.h), [`core/bootloader_replace.c`](../../core/bootloader_replace.c), local ADR-022).
- **Release signing.** `release.yml` defines cosign keyless signing of release archives and optional GPG signing ([`.github/workflows/release.yml`](../../.github/workflows/release.yml)). No successful run of this lane exists for recent tags (see [EXECUTION-FLOW.md](EXECUTION-FLOW.md#current-state)).
- **Separation of authorities.** ADR-205 separates drafting, evidence, protected generation, signing, manufacturing and field execution. In this repository, signing tools run on the host, no workflow signs firmware images, and the device only verifies.

## Supply-chain controls

| Control | Path |
| --- | --- |
| CodeQL scanning | [`.github/workflows/codeql.yml`](../../.github/workflows/codeql.yml) |
| OSSF Scorecard | [`.github/workflows/scorecard.yml`](../../.github/workflows/scorecard.yml) |
| cppcheck and clang-tidy on pull requests | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) job `static-analysis`; [`.clang-tidy`](../../.clang-tidy) |
| Fuzz harnesses for boot-control, crypto, device tree, update, image verification and recovery protocol | [`tests/fuzz/`](../../tests/fuzz/); built and smoke-run in `ci.yml` job `fuzz-build` |
| Sanitizer and Valgrind runs | [`.github/workflows/nightly.yml`](../../.github/workflows/nightly.yml) job `sanitizers`, [`.github/workflows/weekly.yml`](../../.github/workflows/weekly.yml) job `valgrind` |
| Checksums and CycloneDX and SPDX SBOMs for releases | [`.github/workflows/release.yml`](../../.github/workflows/release.yml) |
| Code owner review on every path | [`CODEOWNERS`](../../CODEOWNERS) |
| Licence and copyright metadata | [`LICENSE`](../../LICENSE), [`.reuse/dep5`](../../.reuse/dep5) |
| Commit-pinned reusable workflow from `embeddedos-org/.github` | [`.github/workflows/linked-issue.yml`](../../.github/workflows/linked-issue.yml) |

## Controls present today

| Control | Implementation | Test evidence in the repository |
| --- | --- | --- |
| Signature verification on every boot, no unsigned path | [`core/image_verify.c`](../../core/image_verify.c), [`stage1/jump_app.c`](../../stage1/jump_app.c) | [`tests/unit/test_image_verify.c`](../../tests/unit/test_image_verify.c), [`tests/unit/test_boot_verify_failclosed.c`](../../tests/unit/test_boot_verify_failclosed.c), [`tests/unit/test_stage1_image_is_verified.py`](../../tests/unit/test_stage1_image_is_verified.py) |
| Image must fit the slot before verification reads | [`core/image_slot_bounds.c`](../../core/image_slot_bounds.c) | [`tests/unit/test_slot_size_bounds.c`](../../tests/unit/test_slot_size_bounds.c), [`tests/unit/test_jump_app_bounds.c`](../../tests/unit/test_jump_app_bounds.c) |
| Anti-rollback on an authenticated TLV security counter | [`core/rollback.c`](../../core/rollback.c), [`core/image_tlv.c`](../../core/image_tlv.c) | [`tests/unit/test_rollback.c`](../../tests/unit/test_rollback.c), [`tests/unit/test_tlv_auth.c`](../../tests/unit/test_tlv_auth.c), [`tests/unit/test_rollback_counter_gate.py`](../../tests/unit/test_rollback_counter_gate.py) |
| Install path verifies the signature before anti-rollback (local ADR-020) | [`core/fw_update.c`](../../core/fw_update.c) | [`tests/unit/test_fw_update_sig.c`](../../tests/unit/test_fw_update_sig.c) |
| Key slots and revocation | [`core/keystore.c`](../../core/keystore.c) | [`tests/unit/test_keystore.c`](../../tests/unit/test_keystore.c), [`tests/unit/test_keystore_production.c`](../../tests/unit/test_keystore_production.c), [`tests/unit/test_stm32f4_keystore_revoke.c`](../../tests/unit/test_stm32f4_keystore_revoke.c) |
| Trust-anchor configure gate and release scan | [`cmake/ProductionKey.cmake`](../../cmake/ProductionKey.cmake), [`tools/check_no_dev_anchor.py`](../../tools/check_no_dev_anchor.py) | [`tests/unit/test_production_key_gate.py`](../../tests/unit/test_production_key_gate.py), [`tests/unit/test_check_production_key.py`](../../tests/unit/test_check_production_key.py), [`tests/unit/test_release_workflow_production_key.py`](../../tests/unit/test_release_workflow_production_key.py) |
| Stage-1 integrity check in stage-0 | [`stage0/jump_stage1.c`](../../stage0/jump_stage1.c) | [`tests/unit/test_stage0_boot_log.c`](../../tests/unit/test_stage0_boot_log.c) |
| Bootloader region write protection and HAL allow-list | [`core/bootloader_protect.c`](../../core/bootloader_protect.c), [`hal/hal_core.c`](../../hal/hal_core.c), HAL `flash_protect_bootloader` | [`tests/unit/test_bootloader_protect.c`](../../tests/unit/test_bootloader_protect.c), [`tests/unit/test_stm32f4_bootloader_protect.c`](../../tests/unit/test_stm32f4_bootloader_protect.c) |
| Signed, board-targeted stage-1 replacement | [`core/bootloader_replace.c`](../../core/bootloader_replace.c) | [`tests/unit/test_bootloader_replace.c`](../../tests/unit/test_bootloader_replace.c), [`tests/vectors/bootloader_replace_fixture.h`](../../tests/vectors/bootloader_replace_fixture.h) |
| Debug lock | [`core/debug_lock.c`](../../core/debug_lock.c) | [`tests/unit/test_stm32f4_debug_lock.c`](../../tests/unit/test_stm32f4_debug_lock.c) |
| MPU lockdown before the jump | [`core/mpu_boot.c`](../../core/mpu_boot.c) | No dedicated test found under `tests/` |
| Recovery authentication | [`core/recovery.c`](../../core/recovery.c) | [`tests/unit/test_recovery.c`](../../tests/unit/test_recovery.c) |
| Authenticated decryption of encrypted updates (AES-256-GCM) | [`core/fw_decrypt.c`](../../core/fw_decrypt.c) | [`tests/unit/test_fw_decrypt.c`](../../tests/unit/test_fw_decrypt.c) |
| Compiler hardening (`-fstack-protector-strong`, `_FORTIFY_SOURCE=2`), default ON | `EBLDR_HARDENING` in [`CMakeLists.txt`](../../CMakeLists.txt) | Build option; no dedicated test found under `tests/` |
| Ed25519 behaviour shared with eos through common vectors | [`tests/vectors/ed25519_contract_vectors.h`](../../tests/vectors/ed25519_contract_vectors.h) | [`tests/unit/test_ed25519_contract.c`](../../tests/unit/test_ed25519_contract.c) |

The tests listed run on the host. None of these controls has been exercised on hardware ([`README.md`](../../README.md) "Status"). Which optional security HAL operations each port implements is recorded in [`docs/board-ops-status.md`](../board-ops-status.md).

## Forbidden flows to deny

The flow matrix rows F28 to F34 are forbidden flows (authority "DENY"). This table states, as required controls, how each applies to eBoot. It lists controls that exist and controls the design requires; it does not assess them.

| Flow | Forbidden path (flow matrix) | Negative acceptance (flow matrix) | Applies to eBoot | Required control | Existing related control |
| --- | --- | --- | --- | --- | --- |
| flow F30 | Z2 ordinary or Z3 any to Z4 activation or slot write | No maintenance access without separate role | Yes: eBoot owns slot activation and the boot-control block | Slot writes and activation requests reach the boot path only through the maintenance role (ADR-205 decision 1; end-to-end stage 11 "Do not"); a negative test shows an ordinary caller cannot activate a slot | Every image is verified at install and again at every boot ([`core/fw_update.c`](../../core/fw_update.c), [`stage1/jump_app.c`](../../stage1/jump_app.c)); authenticated recovery session ([`core/recovery.c`](../../core/recovery.c)); bootloader-region allow-list ([`hal/hal_core.c`](../../hal/hal_core.c)) |
| flow F31 | Z5 coding agent or CI identity to Z5 production signing key | Self-sign or self-approve rejected | Yes: eBoot's release lane | No workflow or agent holds the image-signing private key; release signing by an independent signer under OD-11 (ADR-205 decisions 1, 8 and 9; register HW32, V1034) | Workflows receive only the public anchor (`EBLDR_PRODUCTION_KEY_HEX` in [`.github/workflows/release.yml`](../../.github/workflows/release.yml)); no workflow invokes an image signer |
| flow F29 | Z3 any to Z1 key export or audit delete | No raw keys or audit deletion | Partly: device keys and boot history | No interface exports private or symmetric key material; boot history is cleared only by an authorised maintenance action | Key slots hold public keys ([`include/eos_keystore.h`](../../include/eos_keystore.h)); the update key is read through the HAL by [`core/fw_decrypt.c`](../../core/fw_decrypt.c) |
| flow F28 | Z3 any to Z0 output or driver | Direct access negative test | Indirectly: the boot path hands the machine to the payload | The handoff starts only the verified payload, in the documented state, with the MPU default applied | [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) §4, [`core/mpu_boot.c`](../../core/mpu_boot.c) |
| flow F32 | Z6 cloud or fleet to Z0 actuator | Remote command bypass fails | Indirectly: a remote artifact must not reach the boot path except through Z4 | Artifacts from Z6 reach eBoot only through `updated` (flows F19, F20) | eBoot has no network transport (`EOS_TRANSPORT_NETWORK` has no implementation, [`include/eos_fw_transport.h`](../../include/eos_fw_transport.h)) |
| flow F33 | Z3 model worker to arbitrary network or device node | Sandbox negative test | No | None for eBoot | Not applicable |
| flow F34 | MQTT any topic to Z0 raw actuation | Broker ACK or retained command is not permission | No | None for eBoot | eBoot has no MQTT client |

## Controls the design requires

- **Image format freeze (ADR-205 decision 7).** Keep the current image header frozen, with shared good and bad vectors for every header version, until the EI05 ADR names the image-header authority (EC16).
- **Boot-handoff freeze (ADR-207 decision 7).** Keep the boot-handoff record frozen with shared vectors and a per-target linker placement until the EI05 ADR names the handoff authority (EC15).
- **Programming controls (ADR-205 decision 6, EC09).** Every programming path reads back the target ID, checks a pinned artifact digest and requires operator confirmation; wrong board, revoked signature, power loss, replay and unavailable lease are negative tests. One programming owner is chosen under EI21.
- **No autonomous irreversible operations (ADR-205 decision 9; architecture.md §4.3).** No agent invokes programming, fuse, erase or signing; no automatic OTP, eFuse or irreversible debug actions.
- **Field installation authority (ADR-205 decision 1).** Authenticated manifest, compatibility, rollback floor and maintenance mode, executed by device-side eBoot and eFirmware in Z4.
- **Signing separation (ADR-205 decision 8).** Signing runs only in `release.yml`, `scheduled.yml` or `ci.yml` under the allowlist and approval gate, and signing identities are not available to pull-request CI.
- **Forbidden flows (flow matrix F28 to F34; register V1003).** As in the table above.
- **Supply chain (architecture.md §6.1, EB:B13).** Action references pinned by commit SHA, hashed lock files, and reuse of `reusable-sbom` and `reusable-kev-scan`.
- **Isolation evidence (ADR-207 decision 10).** Isolation claims need MPU, MMU, IOMMU or equivalent enforcement plus tests.
- **Profile admission (ADR-207 decision 9, EI15).** A component with open private P0 or P1 security findings cannot enter a profile until they are fixed or owner-accepted; G3 and G4 need Beta maturity for update components (architecture.md §11).

## Current state

- The controls in the table above exist in code and have host tests. Hardware evidence does not exist.
- Release-lane controls (checksums, SBOM, cosign) are defined in `release.yml` but have no successful recent run.
- The boot path has no zone assigned by the design; this file uses Z0 as an assumption.
- Threat model and review checklist pages exist ([`docs/threat_model.md`](../threat_model.md), [`docs/security_review_checklist.md`](../security_review_checklist.md), [`docs/secure_boot_chain.md`](../secure_boot_chain.md)); they predate parts of the code, and the repository README states that the code wins where they disagree.

## Target state (v10.2.1)

- eBoot ratifies ADR-205 (decision 7) and ADR-207 (decision 7) with records in `docs/adr/`.
- EC15 and EC16 each have one authority, shared vectors and negative tests (EI05).
- Programming and installation meet EC09 through a single owner (EI21, EI10).
- Release artifacts are signed in an allowlisted, approval-gated `release.yml` lane that completes on a tag (ADR-205, EB:B13, EI27).
- The boot path has a zone named in architecture.md §5.3 or ADR-207 (EI30), and the forbidden flows above have negative tests in `ci.yml` where they apply (register V1003).
- eBoot reaches the Beta maturity needed for G3 and G4 update components and meets the profile-admission rule above (architecture.md §11).

## Gaps that are not security findings

| Gap | Evidence | Design reference | Tracked by |
| --- | --- | --- | --- |
| No ratification records for ADR-205 (decision 7) and ADR-207 (decision 7) | [`docs/adr/`](../adr/) | ADR-205, ADR-207 ratification tables | [eBoot#263](https://github.com/embeddedos-org/eBoot/issues/263) |
| The design names no trust zone for the boot path | ADR-205 decision table; architecture.md §5.3 | ADR-207 | EI30 ([.github#62](https://github.com/embeddedos-org/.github/issues/62)); also in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| The release signing lane has no successful run on recent tags | [`.github/workflows/release.yml`](../../.github/workflows/release.yml); `gh run list` output | ADR-205 decision 8, EB:B13, EI27 | [eBoot#279](https://github.com/embeddedos-org/eBoot/issues/279) |
| `SECURITY.md` lists supported version 0.1.x while the project version is 3.0.2 | [`SECURITY.md`](../../SECURITY.md), [`CMakeLists.txt`](../../CMakeLists.txt) | EI16, EI35 (one version source) | EI16 |
| Compliance documents that the Phase 1 audit marked false (EBOOT-001, EBOOT-002) are still present and are not evidence for any control here | [`docs/PRODUCTION_TESTING_REPORT.md`](../PRODUCTION_TESTING_REPORT.md), [`docs/compliance/`](../compliance/), [`docs/qms/`](../qms/) | EI16 | EI16 |
| The in-repository update design conflicts with the field-installation authority the forbidden flow F30 protects, so no flow F30 negative test can be written against it yet | [`docs/update-flow.md`](../update-flow.md); no flow-matrix negative test under [`tests/`](../../tests/) | ADR-205 decision 1; flows F18 to F20, F30; register V1003 | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) (see [README.md](README.md#gaps)) |
