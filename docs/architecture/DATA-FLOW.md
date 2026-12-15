# eBoot: data flow

- Status: Proposed
- Last verified against: master at 37bab41
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Data objects and formats

| Object | Format and identifier | Defined in | Produced by | Consumed by | Contract |
| --- | --- | --- | --- | --- | --- |
| Firmware image | 156-byte header (`eos_image_header_t`, magic `EOSI`, `EOS_IMAGE_HDR_VERSION` 2) + payload + TLV area | [`include/eos_image.h`](../../include/eos_image.h); generated [`configs/image.schema.yaml`](../../configs/image.schema.yaml) | [`tools/eos_sign.py`](../../tools/eos_sign.py), [`tools/sign_image.py`](../../tools/sign_image.py), [`tools/imgpack.py`](../../tools/imgpack.py) | Stage-1 ([`stage1/jump_app.c`](../../stage1/jump_app.c)), update path ([`core/fw_update.c`](../../core/fw_update.c)); outside: eFirmware parser | EC16 |
| Signed header prefix | First 92 bytes of the header (`EOS_IMG_SIGNED_LEN`), magic through `tlv_hash` | [`include/eos_image.h`](../../include/eos_image.h) | Signing tools | [`core/image_verify.c`](../../core/image_verify.c) | EC16 |
| TLV area | Typed records after the payload: key hash, dependency, target (`<board_id>:stage-1`), minimum security version, nonce | [`include/eos_image_tlv.h`](../../include/eos_image_tlv.h), [`core/image_tlv.c`](../../core/image_tlv.c) | Signing tools | Anti-rollback ([`core/rollback.c`](../../core/rollback.c)), stage-1 replacement ([`core/bootloader_replace.c`](../../core/bootloader_replace.c)) | EC16 |
| Boot-parameter record | `eos_boot_params_t`, magic `EBPA`, version 1, CRC32 over all words before the `crc32` field, placed in section `.shared_params` | [`core/rtos_params.c`](../../core/rtos_params.c) | `eos_rtos_params_store()` called from [`core/rtos_boot.c`](../../core/rtos_boot.c) | Intended: the payload (eos) | EC15 |
| Payload entry state | Interrupts masked, peripherals de-initialised, MPU default lockdown, watchdog fed once, entry address from the signed header | [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) | [`stage1/jump_app.c`](../../stage1/jump_app.c) | Payload | EC15 (jump-state part) |
| Boot-control block | `eos_bootctl_t`, magic `EBCT`, `EOS_BOOTCTL_VERSION` 2, primary and backup copies with CRC | [`include/eos_bootctl.h`](../../include/eos_bootctl.h), [`core/bootctl.c`](../../core/bootctl.c) | Stage-0, stage-1, recovery, payload confirm | Stage-0, stage-1, boot policy | Repository-internal |
| Boot log | Ring of entries (magic `ELOG`), event codes `EOS_LOG_*` | [`include/eos_types.h`](../../include/eos_types.h), [`include/eos_boot_log.h`](../../include/eos_boot_log.h), [`core/boot_log.c`](../../core/boot_log.c) | All boot stages | Recovery `LOG` command, [`tools/uart_recovery.py`](../../tools/uart_recovery.py) | Repository-internal |
| Recovery packets | Command bytes `0x01` to `0x09` and `0x10` (AUTH) over UART | [`core/recovery.c`](../../core/recovery.c) | [`tools/uart_recovery.py`](../../tools/uart_recovery.py) | [`core/recovery.c`](../../core/recovery.c) | EC09 (installation path) |
| Boot configuration | YAML: flash layout, policy, image, RTOS parameters | [`configs/boot.schema.yaml`](../../configs/boot.schema.yaml), [`configs/flash_layout.schema.yaml`](../../configs/flash_layout.schema.yaml), example [`configs/example_boot.yaml`](../../configs/example_boot.yaml) | ebuild (per [`configs/README.md`](../../configs/README.md)) | [`scripts/generate_config.py`](../../scripts/generate_config.py) | EC09 is bound to these schemas in the contract index |
| Flash tool configuration | YAML board table | [`configs/flash_tools.yaml`](../../configs/flash_tools.yaml) | Maintainers | [`tools/eflash.py`](../../tools/eflash.py) | EC09 |
| Board operation status | JSON and Markdown, generated | [`docs/board-ops-status.json`](../board-ops-status.json), [`docs/board-ops-status.md`](../board-ops-status.md) | [`tools/board_ops_status.py`](../../tools/board_ops_status.py) | Readers; [`tests/unit/test_board_ops_status.py`](../../tests/unit/test_board_ops_status.py) checks freshness | Closest to EC02 |
| Test vectors | Generated C headers | [`tests/vectors/`](../../tests/vectors/) | `tools/gen_*.py` generators | C unit tests | EC16 (image fixtures); Ed25519 contract shared with eos |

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
  VER --> PAR["core/rtos_params.c: EBPA record in .shared_params"]
  PAR -.->|"EC15 (eos reader not implemented, per architecture.md §4.3)"| EOS["payload: eos"]
  VER -->|"jump"| EOS
```

## Persistence

| Store | Location | Written by | Notes |
| --- | --- | --- | --- |
| Image slots A, B and recovery | Flash addresses from the board port (`eos_hal_slot_addr()`, `eos_hal_slot_size()` in [`include/eos_hal.h`](../../include/eos_hal.h)) | Update path, recovery, external programmer | Consistency of every port's constants is checked by [`tools/board_memory_map.py`](../../tools/board_memory_map.py); a clean report does not mean the numbers match a real board ([`README.md`](../../README.md)) |
| Boot-control block | `bootctl_addr` and `bootctl_backup_addr` in the board ops ([`include/eos_hal.h`](../../include/eos_hal.h)) | [`core/bootctl.c`](../../core/bootctl.c) | Load falls back to the backup copy and then to defaults |
| Boot log | Flash region declared by the port | [`core/boot_log.c`](../../core/boot_log.c) | Readable over recovery |
| Monotonic counter, OTP keys | HAL `monotonic_*`, `otp_*` operations | [`core/rollback.c`](../../core/rollback.c), [`core/keystore.c`](../../core/keystore.c) | Optional HAL operations; per-port availability is recorded in [`docs/board-ops-status.md`](../board-ops-status.md) |
| Boot-parameter record | RAM section `.shared_params` | [`core/rtos_params.c`](../../core/rtos_params.c) | No linker script in this repository places `.shared_params` (checked: the four `.ld` files under [`boards/stm32f4/`](../../boards/stm32f4/) and [`boards/cortex_r5/`](../../boards/cortex_r5/)) |

## Provenance and evidence records produced

- **Image digests and signatures.** Every image carries a payload hash and an Ed25519 signature over the signed prefix ([`include/eos_image.h`](../../include/eos_image.h)). This is artifact integrity, not an ADR-208 evidence record.
- **Release checksums, SBOM and signatures.** [`.github/workflows/release.yml`](../../.github/workflows/release.yml) defines `SHA256SUMS.txt`, CycloneDX and SPDX SBOMs and cosign keyless signatures in its `release` job. Release runs on the last six tags (v1.1.0 to v1.5.0) completed with failure (`gh run list --workflow release.yml`, read 2026-12-15), so no release produced by this lane is verified.
- **Boot log.** On-device events per boot ([`core/boot_log.c`](../../core/boot_log.c)); not exported as a typed evidence record.
- **CI results.** CTest and pytest output and a Codecov upload in [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml). These are not typed per target, operation and artifact as ADR-208 requires.

## Current state

- EC16: the boot side accepts the v2 layout from [`include/eos_image.h`](../../include/eos_image.h); [`tests/unit/test_image_schema.py`](../../tests/unit/test_image_schema.py) fails when the generated schema drifts from the header, and [`tests/unit/test_image_abi.c`](../../tests/unit/test_image_abi.c) pins field offsets. Image fixtures in [`tests/vectors/signed_image_fixture.h`](../../tests/vectors/signed_image_fixture.h) and [`tests/vectors/bootloader_replace_fixture.h`](../../tests/vectors/bootloader_replace_fixture.h) are version 2.
- EC15: the `EBPA` record is defined in [`core/rtos_params.c`](../../core/rtos_params.c). `eos_rtos_params_store()` sets magic, version, RTOS type, tick rate, priority count, heap start and heap size; the clock, memory-map, boot-metadata and peripheral fields are left zero. No test under [`tests/`](../../tests/) references the record, and [`tests/vectors/`](../../tests/vectors/) holds no boot-parameter vectors.
- The handoff document [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) covers the image layout, pre-jump gates and CPU state at entry. It does not describe the `EBPA` record. Its §3 and §4 wording is the subject of open issue [eBoot#229](https://github.com/embeddedos-org/eBoot/issues/229).
- An Ed25519 contract vector file shared with eos exists: [`tests/vectors/ed25519_contract_vectors.h`](../../tests/vectors/ed25519_contract_vectors.h), driven by [`tests/unit/test_ed25519_contract.c`](../../tests/unit/test_ed25519_contract.c).

## Target state (v10.2.1)

- EC15: one versioned boot-handoff record with magic, version, length, integrity check, field layout, placement and lifetime; a payload-side conformance test in eos `ci.yml` against the eBoot commit eos CI pins; good and bad vectors for wrong magic, version, length, integrity check and missing placement (contract index EC15; EI05).
- EC16: one image-header authority named by the EI05 ADR, with shared v1 and v2 good and bad vectors run in eBoot and eFirmware `ci.yml` (ADR-205 verification table; EI05).
- EC09: a programming request and installation transaction with exact target and artifact, operation, maintenance authorisation, compatibility, trial and recovery, and target-ID readback (contract index EC09).
- EC02: a target capability record with exact board revision, host and tool digest, supported operation, flags, tool licence and evidence (contract index EC02).
- ADR-205 and ADR-208: typed evidence per target, operation and artifact, where a timeout or a stub is never a pass.

## Gaps

| Gap | Evidence | Design reference | Tracked by |
| --- | --- | --- | --- |
| The contract index cites `stage1-payload-handoff.md` and `tests/vectors` as the EC15 binding, but neither covers the `EBPA` boot-parameter record; EC15 has no vectors | [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md); [`tests/vectors/`](../../tests/vectors/) (image, signature and replacement fixtures only); [`core/rtos_params.c`](../../core/rtos_params.c) | EC15, EI05 | EI05 |
| No linker placement for `.shared_params` | No match for `shared_params` in the `.ld` files under [`boards/`](../../boards/) | EC15, ADR-207 ratification row for eBoot ("linker placement per target") | EI05 |
| `EBPA` record fields other than the RTOS ones are not populated | [`core/rtos_params.c`](../../core/rtos_params.c), `eos_rtos_params_store()` | EC15 minimum semantics | EI05 |
| No shared v1 and v2 good and bad image vectors with eFirmware | [`tests/vectors/`](../../tests/vectors/) holds version 2 fixtures only | EC16, ADR-205 verification table | EI05 |
| EC09 is bound to `configs/*.schema.yaml`, but those schemas describe boot configuration, flash layout and image header, not a programming request or installation transaction | [`configs/boot.schema.yaml`](../../configs/boot.schema.yaml), [`configs/flash_layout.schema.yaml`](../../configs/flash_layout.schema.yaml), [`configs/image.schema.yaml`](../../configs/image.schema.yaml) | EC09 | EI05 |
| No EC02 target capability record; the board-ops status file lacks board revision, host and tool digest, tool licence and evidence fields | [`docs/board-ops-status.json`](../board-ops-status.json) keys: `schema`, `generated_by`, `source`, `caveat`, `operations`, `boards`, `summary` | EC02 | EI02 |
| CI results are not typed evidence records | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) | ADR-208 | EI04 |
