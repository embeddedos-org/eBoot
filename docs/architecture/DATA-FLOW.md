# eBoot: data flow

- Status: Proposed
- Last verified against: master at 37bab41
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Data objects and formats

| Object | Format and identifier | Defined in | Produced by | Consumed by | Contract |
| --- | --- | --- | --- | --- | --- |
| Firmware image | 156-byte header (`eos_image_header_t`, magic `EOSI`, `EOS_IMAGE_HDR_VERSION` 2) + payload + TLV area | [`include/eos_image.h`](../../include/eos_image.h); generated [`configs/image.schema.yaml`](../../configs/image.schema.yaml) | [`tools/eos_sign.py`](../../tools/eos_sign.py), [`tools/sign_image.py`](../../tools/sign_image.py), [`tools/imgpack.py`](../../tools/imgpack.py) (writes version 1) | Stage-1 ([`stage1/jump_app.c`](../../stage1/jump_app.c)), update path ([`core/fw_update.c`](../../core/fw_update.c)); outside: eFirmware parser | EC16 |
| Signed header prefix | First 92 bytes of the header (`EOS_IMG_SIGNED_LEN`), magic through `tlv_hash` | [`include/eos_image.h`](../../include/eos_image.h) | Signing tools | [`core/image_verify.c`](../../core/image_verify.c) | EC16 |
| TLV area | Typed records after the payload: `EOS_TLV_KEYHASH` 0x01, `EOS_TLV_DEPENDENCY` 0x40, `EOS_TLV_TARGET` 0x41 (`<board_id>:stage-1`), `EOS_TLV_MIN_SEC_VER` 0x50, `EOS_TLV_NONCE` 0x51; integrity through the 28-byte `tlv_hash` in the signed prefix | [`include/eos_image_tlv.h`](../../include/eos_image_tlv.h), [`core/image_tlv.c`](../../core/image_tlv.c) | Signing tools | Anti-rollback ([`core/rollback.c`](../../core/rollback.c)), stage-1 replacement ([`core/bootloader_replace.c`](../../core/bootloader_replace.c)) | EC16 |
| Boot-parameter record | `eos_boot_params_t`, magic `EBPA`, version 1: clocks, memory map, heap, RTOS tick and priorities, firmware version, boot count, peripheral flags, CRC32 over all words before the `crc32` field; placed in section `.shared_params` | [`core/rtos_params.c`](../../core/rtos_params.c) | `eos_rtos_params_store()`, called only from `eos_rtos_boot()` in [`core/rtos_boot.c`](../../core/rtos_boot.c), which has no caller | Intended: the payload (eos) | EC15 |
| Payload entry state | Interrupts masked, peripherals de-initialised, MPU default lockdown, watchdog fed once, entry address from the signed header | [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) | [`stage1/jump_app.c`](../../stage1/jump_app.c) | Payload | EC15 (jump-state part) |
| Boot-control block | `eos_bootctl_t`, magic `EBCT`, `EOS_BOOTCTL_VERSION` 2, primary and backup copies with CRC32; embeds the stage-1 replacement intent (magic `RPLC`, version 1, state `PENDING` or `COPYING`, expected SHA-256, counter and size) | [`include/eos_bootctl.h`](../../include/eos_bootctl.h), [`core/bootctl.c`](../../core/bootctl.c) | Stage-0, stage-1, recovery, firmware services, replacement request | Stage-0, stage-1, boot policy | Repository-internal |
| Firmware status | `eos_fw_status_t`: active, confirmed and pending slot, active and previous version, boot count, reset reason, security flags, attempts and maximum | [`include/eos_fwsvc.h`](../../include/eos_fwsvc.h) | `eos_fw_get_status()` in [`core/fw_services.c`](../../core/fw_services.c), from the boot-control block | Payload (application firmware) | None in the contract index |
| Boot log | Ring of `eos_boot_log_entry_t` (timestamp, event, slot, detail; 16 bytes), event codes `EOS_LOG_*`, magic `ELOG` | [`include/eos_types.h`](../../include/eos_types.h), [`include/eos_boot_log.h`](../../include/eos_boot_log.h), [`core/boot_log.c`](../../core/boot_log.c) | All boot stages | Recovery `LOG` command, `eos_fw_read_boot_log()`, [`tools/uart_recovery.py`](../../tools/uart_recovery.py) | Repository-internal |
| Boot attestation log | `eos_attest_log_t`, magic `ATST`, up to 8 `eos_attest_entry_t` (stage, image version, SHA-256 measurement, key hash, result, ticks) and a running chain hash | [`include/eos_secure_boot.h`](../../include/eos_secure_boot.h), [`core/secure_boot.c`](../../core/secure_boot.c) | `eos_secure_boot()`, which only tests call | `eos_secure_boot_get_attestation()`; no consumer in or outside the repository | None |
| Install context | `eos_fw_update_ctx_t` with state `EOS_FW_STATE_IDLE` to `EOS_FW_STATE_ERROR`, header buffer, streaming counters | [`include/eos_fw_update.h`](../../include/eos_fw_update.h) | Recovery, UART transports | [`core/fw_update.c`](../../core/fw_update.c) | Repository-internal (part of EC09) |
| Recovery packets | Header `[cmd:1][slot:1][len:2][offset:4]`; command bytes `0x01` to `0x09` and `0x10` (AUTH); `ACK` 0xAA, `NACK` 0x55; 256-byte write chunks | [`core/recovery.c`](../../core/recovery.c), [`docs/architecture.md`](../architecture.md) "Recovery Protocol" | [`tools/uart_recovery.py`](../../tools/uart_recovery.py) | [`core/recovery.c`](../../core/recovery.c) | EC09 (installation path) |
| Recovery `INFO` reply | 22 bytes packed: `ack`, five little-endian `uint32` (flash size, slot A address and size, slot B address and size), `caps` byte | [`core/recovery.c`](../../core/recovery.c) (`RCVR_INFO_LEN`), local ADR-021 | Device | [`tools/uart_recovery.py`](../../tools/uart_recovery.py) | EC09 (installation path) |
| Boot configuration | YAML: flash layout, policy, image, RTOS parameters | [`configs/boot.schema.yaml`](../../configs/boot.schema.yaml), [`configs/flash_layout.schema.yaml`](../../configs/flash_layout.schema.yaml), example [`configs/example_boot.yaml`](../../configs/example_boot.yaml) | ebuild (per [`configs/README.md`](../../configs/README.md)) | [`scripts/generate_config.py`](../../scripts/generate_config.py) | EC09 is bound to these schemas in the contract index |
| Generated configuration | `eboot_generated_layout.h` (`EBOOT_FLASH_BASE`, `EBOOT_FLASH_SIZE`, per-region defines) and `eboot_generated_memory.ld` | [`scripts/generate_config.py`](../../scripts/generate_config.py) | `generate_config.py` | No build target, source file or linker script in the repository | None |
| Flash tool configuration | YAML board table (26 entries: tool, interface, address, flash and erase command templates) | [`configs/flash_tools.yaml`](../../configs/flash_tools.yaml) | Maintainers | [`tools/eflash.py`](../../tools/eflash.py) | EC09 |
| Stage-1 expected hash | Generated C source `stage1_hash.c` with `stage1_expected_hash[32]` and `stage1_expected_size` | [`tools/embed_stage1_hash.py`](../../tools/embed_stage1_hash.py), [`CMakeLists.txt`](../../CMakeLists.txt) | Build | [`stage0/jump_stage1.c`](../../stage0/jump_stage1.c) | Repository-internal |
| Compiled-in trust anchor | Generated `production_key.c` from the 64-hex-character `EBLDR_PRODUCTION_KEY` | [`cmake/ProductionKey.cmake`](../../cmake/ProductionKey.cmake), [`include/eos_production_key.h`](../../include/eos_production_key.h) | Build | [`core/keystore.c`](../../core/keystore.c) | Repository-internal |
| Board operation status | JSON (`schema` 1, `generated_by`, `source`, `caveat`, `operations`, `boards`, `summary`) and Markdown, generated | [`docs/board-ops-status.json`](../board-ops-status.json), [`docs/board-ops-status.md`](../board-ops-status.md) | [`tools/board_ops_status.py`](../../tools/board_ops_status.py) | Readers; [`tests/unit/test_board_ops_status.py`](../../tests/unit/test_board_ops_status.py) checks freshness | Closest to EC02 |
| Test vectors | Generated C headers: `signed_image_fixture.h`, `bootloader_replace_fixture.h`, `fw_update_test_sigs.h`, `ed25519_contract_vectors.h` | [`tests/vectors/`](../../tests/vectors/) | `tools/gen_*.py` generators | C unit tests | EC16 (image fixtures); Ed25519 contract shared with eos |

## Flow diagram

```mermaid
flowchart LR
  BIN["payload binary"] --> SIGN["tools/eos_sign.py or sign_image.py"]
  KEY["Ed25519 private key (offline)"] --> SIGN
  SIGN --> IMG["signed image: header v2 + payload + TLV"]
  IMG -->|"tools/eflash.py via vendor tool"| FLASH[("device flash: slot A, slot B, recovery")]
  IMG -->|"tools/uart_recovery.py WRITE"| REC["core/recovery.c"]
  REC --> UPD["core/fw_update.c"] --> FLASH
  FLASH --> VER["stage1/jump_app.c gates: parse, fit, hash, signature, anti-rollback"]
  CNT[("monotonic counter (HAL)")] --> VER
  ANCHOR[("trust anchor: compiled-in or OTP")] --> VER
  VER --> BCTL[("boot-control block: primary and backup")]
  VER --> LOG[("boot log ring")]
  BCTL --> SVC["core/fw_services.c: eos_fw_status_t"]
  SVC -->|"no contract"| APP["payload: confirm, request upgrade"]
  APP -->|"eos_fw_confirm_running_image"| BCTL
  PAR["core/rtos_params.c: EBPA record in .shared_params"] -.->|"EC15 (writer not called; eos reader not implemented)"| EOS["payload: eos"]
  VER -->|"jump"| EOS
```

## Flow-matrix participation

The baseline [flow matrix](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/baseline/flow-matrix.csv) is default-deny. These are the rows in which eBoot is the source, the destination or the component that must refuse; end-to-end stage 11 names flows F18 to F21 and F30 for this stage.

| Flow | Source to destination | Required authority or constraint (flow matrix) | Negative acceptance (flow matrix) | eBoot mechanism today | Status |
| --- | --- | --- | --- | --- | --- |
| flow F20 | Z4 updated to Z0 boot/update path, maintenance, "qualified install protocol" | Independent verification, compatible safe maintenance state | Interruption, denied mode, wrong board | Independent verification: `eos_fw_update_finalize()` checks signature, then anti-rollback ([`core/fw_update.c`](../../core/fw_update.c), local ADR-020); stage-1 re-verifies at every boot ([`stage1/jump_app.c`](../../stage1/jump_app.c)). No maintenance-mode input and no `updated` sender (EI19). Interruption and wrong-board negative tests on hardware: none (EI05) | Partial |
| flow F21 | Z0 boot/update path to Z4 updated, result | Actual slot, version and health trial result | Restart or failure, reconcile then recover | `eos_fw_status_t` from `eos_fw_get_status()` and the boot log; trial state from `eos_fw_is_test_boot()` and `eos_fw_remaining_attempts()` ([`include/eos_fwsvc.h`](../../include/eos_fwsvc.h)). No contract and no transport to `updated` | Partial |
| flow F18 | Z1 authorised operator to Z4 updated, maintenance approval | Exact manifest, maintenance role and mode, expiry | Ordinary workflow or agent cannot activate | None in eBoot; ends at `updated` (eFirmware, EI19) | Not applicable |
| flow F19 | Z6 artifact service to Z4 updated, artifact | Verified metadata and digest, size, trust epoch | Wrong signer, corrupt or expired package | None in eBoot; eBoot re-verifies the image on install and boot | Not applicable |
| flow F24 | Z5 CI to Z5 independent signer, candidate and evidence | Source digest, tests, role separation | Unapproved candidate rejected; no key export | [`.github/workflows/release.yml`](../../.github/workflows/release.yml) builds candidates with checksums and SBOMs; no reviewed intake to a separate signer | Partial |
| flow F25 | Z5 independent signer to Z6 artifact service, release | Signed manifest and actual artifact digest | Consumer verification failure | No verified release from this lane (eBoot#279) | Not implemented |
| flow F27 | Z4 factory role to Z1 enrolment, provision | Device identity, approved lifecycle state, audit | Duplicate or unauthorised enrolment | eBoot programs before enrolment ([`tools/eflash.py`](../../tools/eflash.py)); enrolment is eSec | Not applicable |
| flow F30 | Z2 ordinary or Z3 any to Z4 activation or slot write, forbidden | DENY | No maintenance access without separate role | Required control; see [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md#forbidden-flows-to-deny) | Required |
| flow F31 | Z5 coding agent or CI identity to Z5 production signing key, forbidden | DENY | Self-sign or self-approve rejected | Required control for the release lane; see [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md#forbidden-flows-to-deny) | Required |

No other flow-matrix row (F01 to F17, F22, F23, F26, F28, F29, F32 to F34) has eBoot as source or destination; the forbidden rows that still constrain the boot path are listed in SECURITY-ARCHITECTURE.

## Persistence

| Store | Location | Written by | Notes |
| --- | --- | --- | --- |
| Image slots A, B and recovery | Flash addresses from the board port (`eos_hal_slot_addr()`, `eos_hal_slot_size()` in [`include/eos_hal.h`](../../include/eos_hal.h)) | Update path, recovery, external programmer | Consistency of every port's constants is checked by [`tools/board_memory_map.py`](../../tools/board_memory_map.py); a clean report does not mean the numbers match a real board ([`README.md`](../../README.md)) |
| Boot-control block | `bootctl_addr` and `bootctl_backup_addr` in the board ops ([`include/eos_hal.h`](../../include/eos_hal.h)) | [`core/bootctl.c`](../../core/bootctl.c) | Load falls back to the backup copy and then to defaults; a version 1 copy is migrated (`bootctl_migrate_v1()`) |
| Boot log | `log_addr` region declared by the port | [`core/boot_log.c`](../../core/boot_log.c) | Readable over recovery and through `eos_fw_read_boot_log()` |
| Stage-1 replacement intent | Inside the boot-control block | [`core/bootloader_replace.c`](../../core/bootloader_replace.c), [`stage0/bootloader_replace.c`](../../stage0/bootloader_replace.c) | Survives the reset between staging and copy (local ADR-022) |
| Monotonic counter, OTP keys | HAL `monotonic_*`, `otp_*` operations | [`core/rollback.c`](../../core/rollback.c), [`core/keystore.c`](../../core/keystore.c) | Optional HAL operations; per-port availability is recorded in [`docs/board-ops-status.md`](../board-ops-status.md) |
| Boot-parameter record | RAM section `.shared_params` | [`core/rtos_params.c`](../../core/rtos_params.c) | No linker script in this repository places `.shared_params` (checked: the four `.ld` files under [`boards/stm32f4/`](../../boards/stm32f4/) and [`boards/cortex_r5/`](../../boards/cortex_r5/)) |
| Attestation log | RAM, file-static in [`core/secure_boot.c`](../../core/secure_boot.c) | `eos_secure_boot()` | Not persisted, not exported |

## Provenance and evidence records produced

- **Image digests and signatures.** Every image carries a payload hash and an Ed25519 signature over the signed prefix ([`include/eos_image.h`](../../include/eos_image.h)). This is artifact integrity, not an ADR-208 evidence record.
- **Release checksums, SBOM and signatures.** [`.github/workflows/release.yml`](../../.github/workflows/release.yml) defines `SHA256SUMS.txt`, CycloneDX and SPDX SBOMs and cosign keyless signatures in its `release` job. Release runs on the last six tags (v1.1.0 to v1.5.0) completed with failure (`gh run list --workflow release.yml`, read 2026-12-15), so no release produced by this lane is verified.
- **Boot log.** On-device events per boot ([`core/boot_log.c`](../../core/boot_log.c)); not exported as a typed evidence record.
- **Boot attestation log.** Measurements with a chain hash ([`include/eos_secure_boot.h`](../../include/eos_secure_boot.h)); produced only by `eos_secure_boot()`, which the boot path does not call; no design flow consumes device boot measurements.
- **CI results.** CTest and pytest output and a Codecov upload in [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml). These are not typed per target, operation and artifact as ADR-208 requires.

## Current state

- EC16: the boot side accepts the v2 layout from [`include/eos_image.h`](../../include/eos_image.h); [`tests/unit/test_image_schema.py`](../../tests/unit/test_image_schema.py) fails when the generated schema drifts from the header, and [`tests/unit/test_image_abi.c`](../../tests/unit/test_image_abi.c) pins field offsets. Image fixtures in [`tests/vectors/signed_image_fixture.h`](../../tests/vectors/signed_image_fixture.h) and [`tests/vectors/bootloader_replace_fixture.h`](../../tests/vectors/bootloader_replace_fixture.h) are version 2.
- EC15: the `EBPA` record is defined in [`core/rtos_params.c`](../../core/rtos_params.c). `eos_rtos_params_store()` sets magic, version, RTOS type, tick rate, priority count, heap start and heap size; the clock, memory-map, boot-metadata and peripheral fields are left zero. Its only caller, `eos_rtos_boot()`, is not called by stage-1 or anything else in the repository. The RTOS identifiers (`EOS_RTOS_NONE`, `FREERTOS`, `ZEPHYR`, `NUTTX`, `RTTHREAD`, `CUSTOM` in [`include/eos_rtos_boot.h`](../../include/eos_rtos_boot.h)) have no value for eos. No test under [`tests/`](../../tests/) references the record, and [`tests/vectors/`](../../tests/vectors/) holds no boot-parameter vectors.
- The handoff document [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) covers the image layout, pre-jump gates and CPU state at entry. It does not describe the `EBPA` record. Its §3 and §4 wording is the subject of open issue [eBoot#229](https://github.com/embeddedos-org/eBoot/issues/229).
- An Ed25519 contract vector file shared with eos exists: [`tests/vectors/ed25519_contract_vectors.h`](../../tests/vectors/ed25519_contract_vectors.h), driven by [`tests/unit/test_ed25519_contract.c`](../../tests/unit/test_ed25519_contract.c).
- The payload talks back to eBoot through the firmware-services API and the boot-control block ([`include/eos_fwsvc.h`](../../include/eos_fwsvc.h)); this is the device-side half of the trial-confirm loop in diagram 07 and of flow F21, and no contract describes it.

## Target state (v10.2.1)

- EC15: one versioned boot-handoff record with magic, version, length, integrity check, field layout, placement and lifetime; a payload-side conformance test in eos `ci.yml` against the eBoot commit eos CI pins; good and bad vectors for wrong magic, version, length, integrity check and missing placement (contract index EC15; EI05).
- EC16: one image-header authority named by the EI05 ADR, with shared v1 and v2 good and bad vectors run in eBoot and eFirmware `ci.yml` (ADR-205 verification table; EI05).
- EC09: a programming request and installation transaction with exact target and artifact, operation, maintenance authorisation, compatibility, trial and recovery, and target-ID readback (contract index EC09).
- EC02: a target capability record with exact board revision, host and tool digest, supported operation, flags, tool licence and evidence (contract index EC02).
- flow F20 and flow F21: the install request carries maintenance authority from `updated`, and the trial result returns to it with actual slot, version and health (flow matrix; EI19).
- ADR-205 and ADR-208: typed evidence per target, operation and artifact, where a timeout or a stub is never a pass.

## Gaps

| Gap | Evidence | Design reference | Tracked by |
| --- | --- | --- | --- |
| The contract index cites `stage1-payload-handoff.md` and `tests/vectors` as the EC15 binding, but neither covers the `EBPA` boot-parameter record; EC15 has no vectors | [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md); [`tests/vectors/`](../../tests/vectors/) (image, signature and replacement fixtures only); [`core/rtos_params.c`](../../core/rtos_params.c) | EC15, EI05 | EI05 |
| The `EBPA` writer is not on the handoff path, and no RTOS identifier names eos | [`core/rtos_boot.c`](../../core/rtos_boot.c) has no caller; [`include/eos_rtos_boot.h`](../../include/eos_rtos_boot.h) | EC15, EI05 | EI05 |
| No linker placement for `.shared_params` | No match for `shared_params` in the `.ld` files under [`boards/`](../../boards/) | EC15, ADR-207 ratification row for eBoot ("linker placement per target") | EI05 |
| `EBPA` record fields other than the RTOS ones are not populated | [`core/rtos_params.c`](../../core/rtos_params.c), `eos_rtos_params_store()` | EC15 minimum semantics | EI05 |
| No shared v1 and v2 good and bad image vectors with eFirmware | [`tests/vectors/`](../../tests/vectors/) holds version 2 fixtures only | EC16, ADR-205 verification table | EI05 |
| EC09 is bound to `configs/*.schema.yaml`, but those schemas describe boot configuration, flash layout and image header, not a programming request or installation transaction | [`configs/boot.schema.yaml`](../../configs/boot.schema.yaml), [`configs/flash_layout.schema.yaml`](../../configs/flash_layout.schema.yaml), [`configs/image.schema.yaml`](../../configs/image.schema.yaml) | EC09 | EI05 |
| No EC02 target capability record; the board-ops status file lacks board revision, host and tool digest, tool licence and evidence fields | [`docs/board-ops-status.json`](../board-ops-status.json) keys: `schema`, `generated_by`, `source`, `caveat`, `operations`, `boards`, `summary` | EC02 | EI02 |
| CI results are not typed evidence records | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) | ADR-208 | EI04 |
| The firmware-services API, firmware status and boot log that the payload reads have no contract-index row; flow F21 has no contract | [`include/eos_fwsvc.h`](../../include/eos_fwsvc.h) | Contract index; flow F21; diagram 07 | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| No maintenance-mode input on the flow F20 path and no `updated` sender | [`core/fw_update.c`](../../core/fw_update.c) | flow F20; EI19 | EI19 |
| The ebuild-to-eBoot configuration flow is not closed: generated outputs are not consumed and the schemas are not validated by eBoot | [`scripts/generate_config.py`](../../scripts/generate_config.py), [`configs/README.md`](../../configs/README.md) | Diagram 05 (HSI and board bindings to firmware build); EC09 binding | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
