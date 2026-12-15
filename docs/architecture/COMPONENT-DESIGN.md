# eBoot: component design

- Status: Proposed
- Last verified against: master at 37bab41
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Component table

Owner: every path falls under the single default rule (`*`) in [`CODEOWNERS`](../../CODEOWNERS). Named owners and backups per repository are open decision OD-7; no per-component owner is recorded.

| Component | Path | Responsibility |
| --- | --- | --- |
| Stage-0 | [`stage0/`](../../stage0/) | Reset entry and vector table ([`stage0/reset_entry.c`](../../stage0/reset_entry.c)), minimal hardware init ([`stage0/hw_init_minimal.c`](../../stage0/hw_init_minimal.c)), watchdog ([`stage0/watchdog.c`](../../stage0/watchdog.c)), recovery trigger ([`stage0/recovery_entry.c`](../../stage0/recovery_entry.c)), pending stage-1 replacement ([`stage0/bootloader_replace.c`](../../stage0/bootloader_replace.c)), stage-1 hash check and jump ([`stage0/jump_stage1.c`](../../stage0/jump_stage1.c)) |
| Stage-1 boot manager | [`stage1/`](../../stage1/) | `eboot_main()` in [`stage1/main.c`](../../stage1/main.c): load boot state, check recovery, scan slots ([`stage1/boot_scan.c`](../../stage1/boot_scan.c)), select ([`stage1/boot_select.c`](../../stage1/boot_select.c)), pre-jump gates and handoff ([`stage1/jump_app.c`](../../stage1/jump_app.c)) |
| Image format and verification | [`core/image_verify.c`](../../core/image_verify.c), [`core/image_tlv.c`](../../core/image_tlv.c), [`core/image_slot_bounds.c`](../../core/image_slot_bounds.c), [`include/eos_image.h`](../../include/eos_image.h), [`include/eos_image_tlv.h`](../../include/eos_image_tlv.h) | Header parse, slot fit, payload hash, Ed25519 signature over the signed header prefix, TLV area |
| Crypto primitives | [`core/ed25519_verify.c`](../../core/ed25519_verify.c), [`core/sha512.c`](../../core/sha512.c), [`core/crypto_boot.c`](../../core/crypto_boot.c), [`core/fw_decrypt.c`](../../core/fw_decrypt.c) | Verify-only Ed25519 (RFC 8032), SHA-512, hashing helpers, streaming AES-256-GCM decryption of encrypted updates |
| Secure-boot policy and keys | [`core/secure_boot.c`](../../core/secure_boot.c), [`core/keystore.c`](../../core/keystore.c), [`core/rollback.c`](../../core/rollback.c), [`core/debug_lock.c`](../../core/debug_lock.c), [`core/bootloader_protect.c`](../../core/bootloader_protect.c) | Trust anchor selection (compiled-in or OTP, two key slots), anti-rollback against a monotonic counter, debug lock, bootloader write protection |
| Slots and boot state | [`core/slot_manager.c`](../../core/slot_manager.c), [`core/bootctl.c`](../../core/bootctl.c), [`core/boot_policy.c`](../../core/boot_policy.c), [`core/boot_menu.c`](../../core/boot_menu.c) | A/B slot validity, boot-control block (primary and backup copies), selection with attempt counting and rollback, boot menu |
| Boot log | [`core/boot_log.c`](../../core/boot_log.c) | Append-only ring of boot events (`EOS_LOG_*` in [`include/eos_types.h`](../../include/eos_types.h)) |
| Recovery | [`core/recovery.c`](../../core/recovery.c) | UART recovery session: PING, INFO, ERASE, WRITE, VERIFY, BOOT, LOG, RESET, FACTORY, AUTH |
| Firmware update | [`core/fw_update.c`](../../core/fw_update.c), [`core/fw_transport_uart.c`](../../core/fw_transport_uart.c), [`core/fw_services.c`](../../core/fw_services.c) | Begin, write, finalize and abort an update into a slot; UART transport with raw, XMODEM and YMODEM |
| Stage-1 replacement | [`core/bootloader_replace.c`](../../core/bootloader_replace.c), [`include/eos_bootloader_replace.h`](../../include/eos_bootloader_replace.h) | In-band stage-1 replacement entry point (local ADR-022) |
| Payload handoff and platform helpers | [`core/rtos_boot.c`](../../core/rtos_boot.c), [`core/rtos_params.c`](../../core/rtos_params.c), [`core/mpu_boot.c`](../../core/mpu_boot.c), [`core/fdt_loader.c`](../../core/fdt_loader.c), [`core/multicore.c`](../../core/multicore.c), [`core/os_adapter.c`](../../core/os_adapter.c), [`core/bmc_handoff.c`](../../core/bmc_handoff.c) | RTOS boot and boot-parameter record, MPU lockdown before jump, device tree loading, secondary cores, OS adapter, BMC handoff |
| Platform init hooks | [`core/clock_init.c`](../../core/clock_init.c), [`core/power_init.c`](../../core/power_init.c), [`core/dram_init.c`](../../core/dram_init.c), [`core/ecc_scrub.c`](../../core/ecc_scrub.c), [`core/pci_enum.c`](../../core/pci_enum.c), [`core/storage.c`](../../core/storage.c), [`core/device_table.c`](../../core/device_table.c), [`core/board_config.c`](../../core/board_config.c), [`core/runtime_services.c`](../../core/runtime_services.c) | Clock, power, DRAM, ECC, PCI, storage, device table, board configuration, runtime services |
| Boot HAL | [`hal/hal_core.c`](../../hal/hal_core.c), [`hal/board_registry.c`](../../hal/board_registry.c), [`include/eos_hal.h`](../../include/eos_hal.h) | Dispatch from `eos_hal_*` calls to the registered `eos_board_ops_t`; runtime board registry |
| Board ports | [`boards/`](../../boards/) (83 directories) | Per-port operations, memory map, and for `stm32f4` and `cortex_r5` linker scripts |
| Host tools | [`tools/`](../../tools/) | Signing ([`tools/eos_sign.py`](../../tools/eos_sign.py), [`tools/sign_image.py`](../../tools/sign_image.py)), packing ([`tools/imgpack.py`](../../tools/imgpack.py)), flashing ([`tools/eflash.py`](../../tools/eflash.py)), UART recovery client ([`tools/uart_recovery.py`](../../tools/uart_recovery.py)), build helpers ([`tools/embed_stage1_hash.py`](../../tools/embed_stage1_hash.py), [`tools/check_stage0_size.py`](../../tools/check_stage0_size.py)), key gates ([`tools/check_production_key.py`](../../tools/check_production_key.py), [`tools/check_no_dev_anchor.py`](../../tools/check_no_dev_anchor.py)), generators for schema and vectors, board checks ([`tools/board_ops_status.py`](../../tools/board_ops_status.py), [`tools/board_memory_map.py`](../../tools/board_memory_map.py)) |
| Config generation | [`scripts/generate_config.py`](../../scripts/generate_config.py), [`configs/`](../../configs/) | Render C headers and linker memory regions from an ebuild-produced `boot.yaml` |
| Build system | [`CMakeLists.txt`](../../CMakeLists.txt), [`cmake/ProductionKey.cmake`](../../cmake/ProductionKey.cmake), [`toolchains/`](../../toolchains/) | Libraries, board dispatch, trust-anchor configure gate, cross toolchains |
| Tests | [`tests/`](../../tests/) | C unit tests, Python unit, functional, performance and simulation tests, fuzz harnesses, generated vectors in [`tests/vectors/`](../../tests/vectors/) |

## Public interfaces

| Interface | Declared in | Consumers |
| --- | --- | --- |
| Board operations table `eos_board_ops_t` and `eos_hal_*` calls | [`include/eos_hal.h`](../../include/eos_hal.h) | Board ports, all of `core/`, `stage0/`, `stage1/` |
| Image header `eos_image_header_t` (156 bytes, version 2, 92-byte signed prefix) | [`include/eos_image.h`](../../include/eos_image.h); generated [`configs/image.schema.yaml`](../../configs/image.schema.yaml) | Stage-1, update path, host signing tools; outside the repository: ebuild and eFirmware (EC16) |
| TLV types (`EOS_TLV_KEYHASH`, `EOS_TLV_DEPENDENCY`, `EOS_TLV_TARGET`, `EOS_TLV_MIN_SEC_VER`, `EOS_TLV_NONCE`) | [`include/eos_image_tlv.h`](../../include/eos_image_tlv.h) | Anti-rollback, stage-1 replacement target check |
| Stage-1 to payload jump contract | [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) | Payload authors (eos and others) |
| Boot-parameter record API: `eos_rtos_params_store()`, `eos_rtos_params_validate()`, `eos_rtos_params_get()` | [`core/rtos_params.c`](../../core/rtos_params.c) (the struct is not in a public header) | Called from [`core/rtos_boot.c`](../../core/rtos_boot.c); intended payload consumer eos (EC15) |
| Update API `eos_fw_update_begin/write/finalize/abort` | [`include/eos_fw_update.h`](../../include/eos_fw_update.h) | Recovery and transports |
| Recovery wire protocol | [`core/recovery.c`](../../core/recovery.c); client [`tools/uart_recovery.py`](../../tools/uart_recovery.py) | Operator on a UART link |
| Return codes `EOS_OK`, `EOS_ERR_*` | [`include/eos_types.h`](../../include/eos_types.h) | Every module |
| Boot configuration schemas | [`configs/boot.schema.yaml`](../../configs/boot.schema.yaml), [`configs/flash_layout.schema.yaml`](../../configs/flash_layout.schema.yaml) | ebuild produces, eBoot consumes ([`configs/README.md`](../../configs/README.md)) |
| Flash tool CLI `eflash.py flash, list, info, check, doctor, erase` | [`tools/eflash.py`](../../tools/eflash.py), [`docs/eflash.md`](../eflash.md) | Developers, factory or bench operators |
| CMake options `EBLDR_*` | [`CMakeLists.txt`](../../CMakeLists.txt) | Integrators, ebuild |

## Component diagram

```mermaid
flowchart TB
  subgraph stage0["stage0/"]
    RST["reset_entry.c"] --> HWI["hw_init_minimal.c"] --> S0M["jump_stage1.c: ebldr_stage0_main"]
    S0M --> REPL["bootloader_replace.c"]
    S0M --> RCE["recovery_entry.c"]
  end
  subgraph stage1["stage1/"]
    S1M["main.c: eboot_main"] --> SCAN["boot_scan.c"]
    S1M --> SEL["boot_select.c"]
    S1M --> JMP["jump_app.c"]
  end
  subgraph core["core/ (eboot_core)"]
    BCTL["bootctl.c"]
    POL["boot_policy.c"]
    SLOT["slot_manager.c"]
    IMG["image_verify.c + image_tlv.c"]
    CRY["ed25519_verify.c + sha512.c"]
    KS["keystore.c"]
    RB["rollback.c"]
    LOG["boot_log.c"]
    REC["recovery.c"]
    UPD["fw_update.c + fw_transport_uart.c"]
    PAR["rtos_params.c"]
    MPU["mpu_boot.c"]
  end
  subgraph hal["hal/ (eboot_hal)"]
    HALC["hal_core.c"]
  end
  BOARDS["boards/PORT: eos_board_ops_t"]
  S0M --> BCTL
  S0M --> REC
  SEL --> POL --> SLOT --> IMG
  JMP --> IMG
  IMG --> CRY
  IMG --> KS
  JMP --> RB
  JMP --> MPU
  REC --> UPD --> IMG
  S1M --> LOG
  core --> HALC --> BOARDS
```

## Extension points

- **New board port.** Add `boards/<port>/` with an `eos_board_ops_t`, then a branch in the `EBLDR_BOARD` dispatch in [`CMakeLists.txt`](../../CMakeLists.txt). [`tools/board_ops_status.py`](../../tools/board_ops_status.py) regenerates [`docs/board-ops-status.md`](../board-ops-status.md), and [`tests/unit/test_cmake_board_dispatch.py`](../../tests/unit/test_cmake_board_dispatch.py) checks the dispatch.
- **Optional HAL operations.** OTP, RNG, debug lock, monotonic counter, bootloader protection, hardware SHA-256 and AES are optional entries in `eos_board_ops_t` ([`include/eos_hal.h`](../../include/eos_hal.h)).
- **TLV types.** New TLV identifiers go in [`include/eos_image_tlv.h`](../../include/eos_image_tlv.h).
- **Flash tools.** A board's vendor tool is configured in [`configs/flash_tools.yaml`](../../configs/flash_tools.yaml).
- **Trust anchor.** `EBLDR_PRODUCTION_KEY` at configure time ([`cmake/ProductionKey.cmake`](../../cmake/ProductionKey.cmake)) or OTP on ports that implement `otp_read`.

## Current state

- The core is one static library with 38 source files ([`CMakeLists.txt`](../../CMakeLists.txt), `add_library(eboot_core ...)`); board ports are compiled only for cross builds.
- The boot HAL declares its own operations table ([`include/eos_hal.h`](../../include/eos_hal.h)). Several operations return `void` or `bool` (for example `watchdog_feed`, `system_reset`, `jump`, `recovery_pin_asserted`), and the flash operations take no timeout argument.
- Board identity is a per-port string, `board_id` in `eos_board_ops_t` ([`include/eos_hal.h`](../../include/eos_hal.h)), used as the board half of the `EOS_TLV_TARGET` value ([`include/eos_image_tlv.h`](../../include/eos_image_tlv.h)). It does not reference the hardware repository.
- Three host tools write image headers: [`tools/eos_sign.py`](../../tools/eos_sign.py) and [`tools/sign_image.py`](../../tools/sign_image.py) use header version 2, and [`tools/imgpack.py`](../../tools/imgpack.py) uses header version 1 (`EOS_IMAGE_HDR_VERSION = 1`).
- The boot-parameter record struct is file-local to [`core/rtos_params.c`](../../core/rtos_params.c).

## Target state (v10.2.1)

- Boot HAL calls return an explicit status with stated capacity, bounded timeout, calling context, ownership and reset behaviour, using EC17 status codes (EI23).
- Board descriptors name a board ID that resolves in ePhysicalAI-PCB-Hardware-Designs at a pinned commit, checked in `ci.yml` (ADR-206 verification table).
- One image-header writer and parser authority (EC16) and one boot-handoff authority (EC15), named by the EI05 ADR, each with a published struct and shared vectors (EI05).
- `tools/eflash.py` is either the single programming owner or a thin wrapper over it (EI21).
- Secure-boot code that EI20 moves out of eAI lands in eBoot behind the existing verification path (EI20, ADR-207 clause 4).

## Gaps

| Gap | Evidence | Design reference | Tracked by |
| --- | --- | --- | --- |
| Boot HAL is not on the HAL v2 rules or EC17 status codes | [`include/eos_hal.h`](../../include/eos_hal.h) operations table; [`include/eos_types.h`](../../include/eos_types.h) `EOS_ERR_*` | EI23, EC17 | EI23 |
| Board descriptors do not carry a hardware-repository board ID | `board_id` in [`include/eos_hal.h`](../../include/eos_hal.h); no reference to ePhysicalAI-PCB-Hardware-Designs under [`boards/`](../../boards/) | ADR-206 | EI13 |
| Host tools in this repository write two different header versions | [`tools/imgpack.py`](../../tools/imgpack.py) (version 1); [`tools/eos_sign.py`](../../tools/eos_sign.py), [`tools/sign_image.py`](../../tools/sign_image.py) (version 2) | EC16, EI05 | EI05 |
| Boot-parameter record has no public header for a payload to build against | [`core/rtos_params.c`](../../core/rtos_params.c) | EC15, EI05 | EI05 |
| No receiving design for the secure-boot code that EI20 moves from eAI to eBoot; the design does not say which code or interface | Backlog EI20 acceptance criteria; no eAI reference under [`core/`](../../core/) or [`include/`](../../include/) | EI20, ADR-207 clause 4 | EI20 |
| One programming owner not chosen; `tools/eflash.py` is one of three paths | [`tools/eflash.py`](../../tools/eflash.py) | EI21, ADR-205 clause 6 | EI21 |
