# eBoot: component design

- Status: Proposed
- Last verified against: master at 37bab41
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

This file has two layers. The component table, public interfaces and component diagram give the whole repository on one page. The [subsystem sections](#subsystems) then describe every top-level subsystem found by `git ls-files` at `37bab41` (20 subsystems; `core/` is split into ten groups because it holds independent parts), each with its path, responsibility, public interface, internal structure, dependencies and the tests that exist for it. The coverage table in [README.md](README.md#subsystem-coverage) lists where each subsystem is described.

## Component table

Owner: every path falls under the single default rule (`*`) in [`CODEOWNERS`](../../CODEOWNERS), which names four maintainers. Named owners and backups per component are open decision OD-7; no per-component owner is recorded.

| Component | Path | Responsibility |
| --- | --- | --- |
| Stage-0 | [`stage0/`](../../stage0/) | Reset entry and vector table ([`stage0/reset_entry.c`](../../stage0/reset_entry.c)), minimal hardware init ([`stage0/hw_init_minimal.c`](../../stage0/hw_init_minimal.c)), watchdog ([`stage0/watchdog.c`](../../stage0/watchdog.c)), recovery trigger ([`stage0/recovery_entry.c`](../../stage0/recovery_entry.c)), pending stage-1 replacement ([`stage0/bootloader_replace.c`](../../stage0/bootloader_replace.c)), stage-1 hash check and jump ([`stage0/jump_stage1.c`](../../stage0/jump_stage1.c)) |
| Stage-1 boot manager | [`stage1/`](../../stage1/) | `eboot_main()` in [`stage1/main.c`](../../stage1/main.c): load boot state, check recovery, scan slots ([`stage1/boot_scan.c`](../../stage1/boot_scan.c)), select ([`stage1/boot_select.c`](../../stage1/boot_select.c)), pre-jump gates and handoff ([`stage1/jump_app.c`](../../stage1/jump_app.c)) |
| Image format and verification | [`core/image_verify.c`](../../core/image_verify.c), [`core/image_tlv.c`](../../core/image_tlv.c), [`core/image_slot_bounds.c`](../../core/image_slot_bounds.c), [`include/eos_image.h`](../../include/eos_image.h), [`include/eos_image_tlv.h`](../../include/eos_image_tlv.h) | Header parse, slot fit, payload hash, Ed25519 signature over the signed header prefix, TLV area |
| Crypto primitives | [`core/ed25519_verify.c`](../../core/ed25519_verify.c), [`core/sha512.c`](../../core/sha512.c), [`core/crypto_boot.c`](../../core/crypto_boot.c), [`core/fw_decrypt.c`](../../core/fw_decrypt.c) | Verify-only Ed25519 (RFC 8032), SHA-512, SHA-256 and hashing helpers, streaming AES-256-GCM decryption of encrypted updates |
| Secure-boot policy and keys | [`core/secure_boot.c`](../../core/secure_boot.c), [`core/keystore.c`](../../core/keystore.c), [`core/rollback.c`](../../core/rollback.c), [`core/debug_lock.c`](../../core/debug_lock.c), [`core/bootloader_protect.c`](../../core/bootloader_protect.c) | Trust anchor selection (compiled-in or OTP, two key slots), anti-rollback against a monotonic counter, debug lock, bootloader write protection, boot attestation log |
| Slots and boot state | [`core/slot_manager.c`](../../core/slot_manager.c), [`core/bootctl.c`](../../core/bootctl.c), [`core/boot_policy.c`](../../core/boot_policy.c), [`core/boot_menu.c`](../../core/boot_menu.c) | A/B slot validity, boot-control block (primary and backup copies), selection with attempt counting and rollback, boot menu |
| Boot log | [`core/boot_log.c`](../../core/boot_log.c) | Append-only ring of boot events (`EOS_LOG_*` in [`include/eos_types.h`](../../include/eos_types.h)) |
| Recovery | [`core/recovery.c`](../../core/recovery.c) | UART recovery session: PING, INFO, ERASE, WRITE, VERIFY, BOOT, LOG, RESET, FACTORY, AUTH |
| Firmware update | [`core/fw_update.c`](../../core/fw_update.c), [`core/fw_transport_uart.c`](../../core/fw_transport_uart.c), [`core/fw_services.c`](../../core/fw_services.c) | Begin, write, finalize and abort an update into a slot; UART transport with raw, XMODEM and YMODEM; runtime-facing firmware services for the payload |
| Stage-1 replacement | [`core/bootloader_replace.c`](../../core/bootloader_replace.c), [`include/eos_bootloader_replace.h`](../../include/eos_bootloader_replace.h) | In-band stage-1 replacement entry point (local ADR-022) |
| Payload handoff and OS helpers | [`core/rtos_boot.c`](../../core/rtos_boot.c), [`core/rtos_params.c`](../../core/rtos_params.c), [`core/mpu_boot.c`](../../core/mpu_boot.c), [`core/fdt_loader.c`](../../core/fdt_loader.c), [`core/multicore.c`](../../core/multicore.c), [`core/os_adapter.c`](../../core/os_adapter.c), [`core/bmc_handoff.c`](../../core/bmc_handoff.c), [`core/runtime_services.c`](../../core/runtime_services.c) | RTOS boot and boot-parameter record, MPU lockdown before jump, device tree loading, secondary cores, OS adapter, BMC handoff, runtime services |
| Platform init hooks | [`core/clock_init.c`](../../core/clock_init.c), [`core/power_init.c`](../../core/power_init.c), [`core/dram_init.c`](../../core/dram_init.c), [`core/ecc_scrub.c`](../../core/ecc_scrub.c), [`core/pci_enum.c`](../../core/pci_enum.c), [`core/storage.c`](../../core/storage.c), [`core/device_table.c`](../../core/device_table.c), [`core/board_config.c`](../../core/board_config.c) | Clock, power, DRAM, ECC, PCI, storage, device table, board configuration |
| Public headers | [`include/`](../../include/) (37 headers) | Every interface above; types and codes in [`include/eos_types.h`](../../include/eos_types.h) |
| Boot HAL | [`hal/hal_core.c`](../../hal/hal_core.c), [`hal/board_registry.c`](../../hal/board_registry.c), [`include/eos_hal.h`](../../include/eos_hal.h) | Dispatch from `eos_hal_*` calls to the registered `eos_board_ops_t`; bootloader-region allow-list and privileged stage-1 write path; runtime board registry |
| Board ports | [`boards/`](../../boards/) (83 directories) | Per-port operations, memory map, and for `stm32f4` and `cortex_r5` linker scripts |
| Host tools | [`tools/`](../../tools/) | Signing, packing, flashing, UART recovery client, build helpers, key gates, generators for schema and vectors, board checks, EoSim smoke image |
| Config generation | [`scripts/generate_config.py`](../../scripts/generate_config.py), [`scripts/check_board_config.sh`](../../scripts/check_board_config.sh) | Render C headers and linker memory regions from an ebuild-produced `boot.yaml`; board dispatch configure check |
| Configuration schemas | [`configs/`](../../configs/) | Boot, flash-layout and image schemas; example `boot.yaml`; flash-tool table |
| Build system | [`CMakeLists.txt`](../../CMakeLists.txt), [`cmake/`](../../cmake/), [`toolchains/`](../../toolchains/), [`build.yaml`](../../build.yaml) | Libraries, board dispatch, trust-anchor configure gate, cross toolchains, ebuild descriptor |
| Tests | [`tests/`](../../tests/) | 47 C unit tests, 32 Python unit test modules, functional, performance and simulation tests, six fuzz harnesses, generated vectors |
| CI | [`.github/`](../../.github/) | 16 workflow files, CI gate script, pull-request template |
| Other subsystems | [`ci/`](../../ci/), [`docs/`](../), [`build_sim/`](../../build_sim/), `poc/`, [`promo/`](../../promo/), [`.ai/`](../../.ai/), [`skills/`](../../skills/), repository configuration files | See [subsystems 13 to 20](#13-dormant-ci-files-ci) |

## Public interfaces

| Interface | Declared in | Consumers |
| --- | --- | --- |
| Board operations table `eos_board_ops_t` and `eos_hal_*` calls | [`include/eos_hal.h`](../../include/eos_hal.h) | Board ports, all of `core/`, `stage0/`, `stage1/` |
| Board port entry points `board_get_ops()` and `board_early_init()` | Called from [`stage0/hw_init_minimal.c`](../../stage0/hw_init_minimal.c); defined per port (for example [`boards/stm32f4/board_stm32f4.c`](../../boards/stm32f4/board_stm32f4.c)) | Stage-0 |
| Image header `eos_image_header_t` (156 bytes, version 2, 92-byte signed prefix) | [`include/eos_image.h`](../../include/eos_image.h); generated [`configs/image.schema.yaml`](../../configs/image.schema.yaml) | Stage-1, update path, host signing tools; outside the repository: ebuild and eFirmware (EC16) |
| TLV types (`EOS_TLV_KEYHASH`, `EOS_TLV_DEPENDENCY`, `EOS_TLV_TARGET`, `EOS_TLV_MIN_SEC_VER`, `EOS_TLV_NONCE`) and `eos_tlv_parse()`, `eos_tlv_find()`, `eos_tlv_read_data()` | [`include/eos_image_tlv.h`](../../include/eos_image_tlv.h) | Anti-rollback, stage-1 replacement target check |
| Stage-1 to payload jump contract | [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) | Payload authors (eos and others) |
| Boot-parameter record API: `eos_rtos_params_store()`, `eos_rtos_params_validate()`, `eos_rtos_params_get()` | [`core/rtos_params.c`](../../core/rtos_params.c) (the struct is not in a public header) | Called from `eos_rtos_boot()` in [`core/rtos_boot.c`](../../core/rtos_boot.c); intended payload consumer eos (EC15) |
| Firmware services for the payload: `eos_fw_get_status()`, `eos_fw_request_upgrade()`, `eos_fw_confirm_running_image()`, `eos_fw_request_recovery()`, `eos_fw_factory_reset()`, `eos_fw_read_boot_log()`, `eos_fw_get_slot_version()`, `eos_fw_is_test_boot()`, `eos_fw_remaining_attempts()` | [`include/eos_fwsvc.h`](../../include/eos_fwsvc.h) | Application firmware running after the handoff; no row in the contract index (see [Gaps](#gaps)) |
| Update API `eos_fw_update_begin/write/finalize/abort/progress/get_state` | [`include/eos_fw_update.h`](../../include/eos_fw_update.h) | Recovery, UART transports |
| Transport API `eos_fw_transport_update()` with `eos_fw_transport_uart_raw/xmodem/ymodem()` | [`include/eos_fw_transport.h`](../../include/eos_fw_transport.h) | Integrators |
| Recovery wire protocol | [`core/recovery.c`](../../core/recovery.c); client [`tools/uart_recovery.py`](../../tools/uart_recovery.py) | Operator on a UART link |
| Return codes `EOS_OK`, `EOS_ERR_*` | [`include/eos_types.h`](../../include/eos_types.h) | Every module |
| Boot configuration schemas | [`configs/boot.schema.yaml`](../../configs/boot.schema.yaml), [`configs/flash_layout.schema.yaml`](../../configs/flash_layout.schema.yaml) | ebuild produces, eBoot consumes ([`configs/README.md`](../../configs/README.md)) |
| Flash tool CLI `eflash.py list, info, check, doctor, flash, erase` | [`tools/eflash.py`](../../tools/eflash.py), [`docs/eflash.md`](../eflash.md) | Developers, factory or bench operators; CMake targets `flash`, `flash_stage0`, `flash_info` wrap it ([`CMakeLists.txt`](../../CMakeLists.txt)) |
| CMake options `EBLDR_BOARD`, `EBLDR_BUILD_TESTS`, `EBLDR_VERIFY_STAGE1`, `EBLDR_HARDENING`, `EBLDR_SANITIZE`, `EBLDR_BUILD_FUZZ`, `EBLDR_PRODUCTION_KEY`, `EBLDR_ALLOW_DEV_KEY`, `EBLDR_ALLOW_NO_ROLLBACK_COUNTER` | [`CMakeLists.txt`](../../CMakeLists.txt) | Integrators, ebuild |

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

## Subsystems

Reachability in this section was checked with `rg` over the tracked sources (excluding `build_sim/`) at `37bab41`. "No caller on the boot path" means no function in `stage0/` or `stage1/` calls the module, directly or through another `core/` module; the module is still compiled into `eboot_core`.

### 1. Stage-0 (`stage0/`)

- **Path.** [`stage0/`](../../stage0/), eight files; linked as the `ebldr_stage0` executable only for cross builds of a port with a `<port>_stage0.ld` linker script ([`CMakeLists.txt`](../../CMakeLists.txt)).
- **Responsibility.** First code after the reset vector: bring up the minimum hardware, open the boot log, enter recovery when asked, run a pending stage-1 replacement, check stage-1 integrity and jump to it.
- **Public interface.** `Reset_Handler` ([`stage0/reset_entry.c`](../../stage0/reset_entry.c); [`boards/cortex_r5/r5_stage0_startup.S`](../../boards/cortex_r5/r5_stage0_startup.S) replaces it on `cortex_r5`), `ebldr_hw_init_minimal()`, `ebldr_stage0_main()`, `ebldr_watchdog_init()`, `ebldr_watchdog_feed()`, `ebldr_recovery_triggered()`, `eblr_bootloader_replace_execute()` with results `EBLR_REPLACE_PROCEED` and `EBLR_REPLACE_RESET_PENDING` ([`stage0/bootloader_replace.h`](../../stage0/bootloader_replace.h)).
- **Internal structure.** `ebldr_hw_init_minimal()` takes the port table from `board_get_ops()`, registers it with `eos_hal_init()`, calls `board_early_init()` and, outside debug builds, applies bootloader protection ([`stage0/hw_init_minimal.c`](../../stage0/hw_init_minimal.c)). `ebldr_stage0_main()` then runs: watchdog, `eos_bootctl_load()`, `eos_boot_log_init()`, reset reason, `EOS_LOG_BOOT_START`, recovery check, replacement executor, SHA-256 of stage-1 against the build-time `stage1_expected_hash` (when `EBLDR_VERIFY_STAGE1`), log-head save and jump ([`stage0/jump_stage1.c`](../../stage0/jump_stage1.c)). [`stage0/libc_min.c`](../../stage0/libc_min.c) supplies size-bounded `memcpy` and `memset` so the image fits its region; [`tools/check_stage0_size.py`](../../tools/check_stage0_size.py) gates the size in `build.yml`.
- **Dependencies.** `eboot_core` (bootctl, boot log, recovery, SHA-256, replacement verification) and the port library; the build-generated `stage1_hash.c` from [`tools/embed_stage1_hash.py`](../../tools/embed_stage1_hash.py).
- **Tests.** [`tests/unit/test_stage0_boot_log.c`](../../tests/unit/test_stage0_boot_log.c), [`tests/unit/test_stage0_libc_min.c`](../../tests/unit/test_stage0_libc_min.c), [`tests/unit/test_stage0_hal_results.py`](../../tests/unit/test_stage0_hal_results.py), [`tests/unit/test_stage0_reset_entry.py`](../../tests/unit/test_stage0_reset_entry.py), [`tests/unit/test_stage0_size_gate.py`](../../tests/unit/test_stage0_size_gate.py), [`tests/unit/test_stm32f4_bootloader_replace.c`](../../tests/unit/test_stm32f4_bootloader_replace.c). All run on the host.

```mermaid
flowchart TD
  R["Reset_Handler: copy .data, zero .bss"] --> H["ebldr_hw_init_minimal: board_get_ops, eos_hal_init, board_early_init, protection"]
  H --> M["ebldr_stage0_main"]
  M --> W["watchdog init and feed"]
  W --> B["eos_bootctl_load, eos_boot_log_init, BOOT_START"]
  B --> RQ{"ebldr_recovery_triggered?"}
  RQ -->|"yes"| REC["eos_recovery_enter"]
  RQ -->|"no"| RP["eblr_bootloader_replace_execute"]
  RP -->|"RESET_PENDING"| STOP["return: reset requested"]
  RP -->|"NO_IMAGE"| REC
  RP -->|"PROCEED"| HS{"stage-1 SHA-256 matches build-time hash?"}
  HS -->|"no or read failure"| FAIL["log BOOT_FAIL with EBLDR_FAIL_STAGE1_*"] --> REC
  HS -->|"yes"| J["save log head, disable interrupts, deinit, jump to stage-1"]
```

### 2. Stage-1 boot manager (`stage1/`)

- **Path.** [`stage1/`](../../stage1/), five files; built as the `eboot_stage1` static library and, for ports with `<port>_stage1.ld`, the `eboot_firmware` executable.
- **Responsibility.** Choose a slot under the boot policy, verify the image, and hand control to the payload in the state written down in [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md).
- **Public interface.** `eboot_main()` ([`stage1/main.c`](../../stage1/main.c)), `eboot_scan_images()` ([`stage1/boot_scan.c`](../../stage1/boot_scan.c)), `eboot_select_slot()` and `eboot_should_recover()` ([`stage1/boot_select.c`](../../stage1/boot_select.c)), `eboot_jump_to_app()` ([`stage1/jump_app.c`](../../stage1/jump_app.c)).
- **Internal structure.** `eboot_main()` loads the boot-control block, logs `EOS_LOG_BOOT_START`, checks recovery, scans slots, selects through `eos_boot_policy_select()`, commits a pending replacement counter (`eos_bootloader_replace_commit_counter()`), and calls `eboot_jump_to_app()`. The jump runs the gates in order: slot address, `eos_image_parse_header()`, `eos_image_fits_slot()`, `eos_image_verify_integrity()`, `eos_image_verify_signature()`, `eos_rollback_read_image_counter()` and `eos_rollback_verify()`, jump-op pre-flight (`eos_hal_has_jump()`), then stages the counter (`eos_rollback_stage()`), increments attempts, saves the block, feeds the watchdog, applies the MPU default (`eos_mpu_init/set_default/apply`) and jumps. A returning jump is logged as `EOS_LOG_BOOT_FAIL` and the code enters recovery.
- **Dependencies.** `eboot_core`, `eboot_hal`.
- **Tests.** [`tests/unit/test_jump_app.c`](../../tests/unit/test_jump_app.c), [`tests/unit/test_jump_app_bounds.c`](../../tests/unit/test_jump_app_bounds.c), [`tests/unit/test_boot_verify_failclosed.c`](../../tests/unit/test_boot_verify_failclosed.c), [`tests/unit/test_stage1_image_is_verified.py`](../../tests/unit/test_stage1_image_is_verified.py), [`tests/unit/test_watchdog_rollback.c`](../../tests/unit/test_watchdog_rollback.c).

### 3. Core library (`core/`)

[`core/`](../../core/) holds 38 C files (8,061 lines by `wc -l`) compiled into one static library, `eboot_core` ([`CMakeLists.txt`](../../CMakeLists.txt)). It is platform-agnostic: every hardware access goes through `eos_hal_*`. The groups below are independent parts; the diagram shows which groups the boot path reaches.

```mermaid
flowchart LR
  subgraph reached["Reached from stage0/ or stage1/"]
    G1["3.1 image and TLV"]
    G2["3.2 crypto"]
    G3["3.3 keys, rollback, protection"]
    G4["3.4 slots and boot state"]
    G5["3.5 boot log"]
    G6["3.6 recovery"]
    G7["3.7 update install path"]
    G8["3.8 stage-1 replacement"]
    MPUX["3.9 mpu_boot.c only"]
  end
  subgraph library["Library only: no caller on the boot path"]
    G9["3.9 rtos_boot, rtos_params, fdt_loader, multicore, os_adapter, bmc_handoff, runtime_services"]
    G10["3.10 clock, power, dram, ecc, pci, storage, board_config"]
    SB["3.3 secure_boot.c: eos_secure_boot"]
    TR["3.7 fw_transport_uart.c, fw_services.c, fw_decrypt.c"]
  end
  G6 --> G7 --> G1
  G4 --> G1 --> G2
  G1 --> G3
  G8 --> G1
```

#### 3.1 Image format and TLV

- **Paths.** [`core/image_verify.c`](../../core/image_verify.c), [`core/image_tlv.c`](../../core/image_tlv.c), [`core/image_slot_bounds.c`](../../core/image_slot_bounds.c); headers [`include/eos_image.h`](../../include/eos_image.h), [`include/eos_image_tlv.h`](../../include/eos_image_tlv.h).
- **Responsibility.** Parse and check the EC16 image: header fields, slot fit, payload SHA-256, signature dispatch, TLV records.
- **Public interface.** `eos_image_parse_header()`, `eos_image_verify_integrity()`, `eos_image_verify_signature()`, `eos_image_check_version()`, `eos_image_fits_slot()`, `eos_crc32()`, `eos_crc32_checked()`; `eos_tlv_parse()`, `eos_tlv_find()`, `eos_tlv_read_data()`.
- **Internal structure.** The header is `eos_image_header_t` (magic `EOSI`, `hdr_version` 2, `hdr_size`, `image_size`, `load_addr`, `entry_addr`, `image_version`, `flags`, `hash[32]`, `sig_type`, `sig_len`, `tlv_len`, `tlv_hash[28]`, `signature[64]`); `EOS_IMG_SIGNED_LEN` is `offsetof(signature)` = 92 and field offsets are fixed by `_Static_assert` in the header. Signature types on the wire: `EOS_SIG_NONE` 0, `EOS_SIG_CRC32` 1, `EOS_SIG_SHA256` 2, `EOS_SIG_ED25519` 3, `EOS_SIG_ECDSA` 4 ([`include/eos_types.h`](../../include/eos_types.h)). The TLV area follows the payload; its truncated SHA-256 is in the signed prefix.
- **Dependencies.** 3.2 crypto, 3.3 keystore, boot HAL flash reads.
- **Tests.** [`tests/unit/test_image_verify.c`](../../tests/unit/test_image_verify.c), [`tests/unit/test_image_abi.c`](../../tests/unit/test_image_abi.c), [`tests/unit/test_image_schema.py`](../../tests/unit/test_image_schema.py), [`tests/unit/test_tlv_auth.c`](../../tests/unit/test_tlv_auth.c), [`tests/unit/test_slot_size_bounds.c`](../../tests/unit/test_slot_size_bounds.c); fuzz harness [`tests/fuzz/fuzz_image_verify.c`](../../tests/fuzz/fuzz_image_verify.c).

#### 3.2 Crypto primitives

- **Paths.** [`core/ed25519_verify.c`](../../core/ed25519_verify.c), [`core/sha512.c`](../../core/sha512.c), [`core/crypto_boot.c`](../../core/crypto_boot.c), [`core/fw_decrypt.c`](../../core/fw_decrypt.c); headers [`include/eos_crypto_boot.h`](../../include/eos_crypto_boot.h), [`include/eos_fw_decrypt.h`](../../include/eos_fw_decrypt.h).
- **Responsibility.** Hashing and signature verification for boot, and authenticated decryption for encrypted updates. No signing code exists in C ([`docs/adr/ADR-020-install-path-verifies-signature-before-anti-rollback.md`](../adr/ADR-020-install-path-verifies-signature-before-anti-rollback.md), "Consequences").
- **Public interface.** `eos_sha256_init/update/final()`, `eos_sha256()`, `eos_sha512_init/update/final()`, `eos_sha512()`, `eos_ed25519_verify()`, `eos_crypto_hash()`, `eos_crypto_verify_image()`, `eos_crypto_verify_signature()`; `eos_fw_decrypt_init/update/final/cleanup()`.
- **Internal structure.** Self-contained C implementations; optional HAL hooks `hw_sha256` and `hw_aes_decrypt` in `eos_board_ops_t` ([`include/eos_hal.h`](../../include/eos_hal.h)).
- **Dependencies.** None beyond the HAL hooks. Placement against the organisation's crypto-provider rule is an open question (see [Gaps](#gaps)).
- **Tests.** [`tests/unit/test_ed25519.c`](../../tests/unit/test_ed25519.c), [`tests/unit/test_ed25519_contract.c`](../../tests/unit/test_ed25519_contract.c) with [`tests/vectors/ed25519_contract_vectors.h`](../../tests/vectors/ed25519_contract_vectors.h), [`tests/unit/test_crypto.c`](../../tests/unit/test_crypto.c), [`tests/unit/test_fw_decrypt.c`](../../tests/unit/test_fw_decrypt.c); fuzz harness [`tests/fuzz/fuzz_crypto.c`](../../tests/fuzz/fuzz_crypto.c).

#### 3.3 Keys, anti-rollback, protection and secure-boot policy

- **Paths.** [`core/keystore.c`](../../core/keystore.c), [`core/rollback.c`](../../core/rollback.c), [`core/debug_lock.c`](../../core/debug_lock.c), [`core/bootloader_protect.c`](../../core/bootloader_protect.c), [`core/secure_boot.c`](../../core/secure_boot.c); headers [`include/eos_keystore.h`](../../include/eos_keystore.h), [`include/eos_rollback.h`](../../include/eos_rollback.h), [`include/eos_debug_lock.h`](../../include/eos_debug_lock.h), [`include/eos_bootloader_protect.h`](../../include/eos_bootloader_protect.h), [`include/eos_secure_boot.h`](../../include/eos_secure_boot.h), [`include/eos_production_key.h`](../../include/eos_production_key.h).
- **Responsibility.** Select the trust anchor, hold the two key slots and their security version, enforce the anti-rollback floor, lock debug, protect the bootloader region, and run the composite secure-boot sequence with an attestation log.
- **Public interface.** `eos_keystore_init()`, `eos_keystore_get_active_key()`, `eos_keystore_find_by_hash()`, `eos_keystore_check_security_version()`, `eos_keystore_revoke_slot()`, `eos_keystore_key_count()`, `eos_keystore_get/set_security_version()`; `eos_rollback_read_image_counter()`, `eos_rollback_get_device_counter()`, `eos_rollback_verify()`, `eos_rollback_stage()`, `eos_rollback_clear_staged()`, `eos_rollback_commit()`; `eos_debug_lock_apply/verify()`, `eos_debug_is_attached()`; `eos_bootloader_protect_apply/verify()`; `eos_secure_boot()`, `eos_secure_boot_get_attestation()`, `eos_secure_boot_verify_key()`, `eos_secure_boot_lock_debug()`, `eos_secure_boot_update_rollback()`.
- **Internal structure.** The trust anchor is compiled in from `EBLDR_PRODUCTION_KEY` through [`cmake/ProductionKey.cmake`](../../cmake/ProductionKey.cmake) or read from OTP. The anti-rollback counter is the authenticated `EOS_TLV_MIN_SEC_VER` record; `eos_rollback_stage()` holds the new floor until `eos_bootctl_confirm()` commits it. `eos_secure_boot()` returns `eos_secure_boot_result_t` (`EOS_SBOOT_OK` to `EOS_SBOOT_ERR_POLICY`) and fills an `eos_attest_log_t` (magic `ATST`, up to 8 entries of stage, version, image hash, key hash, result, ticks, plus a running chain hash). `eos_secure_boot()` is called only by tests (`test_secure_boot.c`, `test_secure_boot_policy.c`, `test_boot_verify_failclosed.c`); stage-1 runs the same checks itself in [`stage1/jump_app.c`](../../stage1/jump_app.c).
- **Dependencies.** 3.1, 3.2, HAL `otp_*`, `monotonic_*`, `debug_*`, `flash_protect_*`.
- **Tests.** [`tests/unit/test_keystore.c`](../../tests/unit/test_keystore.c), [`tests/unit/test_keystore_production.c`](../../tests/unit/test_keystore_production.c), [`tests/unit/test_rollback.c`](../../tests/unit/test_rollback.c), [`tests/unit/test_rollback_counter_gate.py`](../../tests/unit/test_rollback_counter_gate.py), [`tests/unit/test_bootloader_protect.c`](../../tests/unit/test_bootloader_protect.c), [`tests/unit/test_secure_boot.c`](../../tests/unit/test_secure_boot.c), [`tests/unit/test_secure_boot_policy.c`](../../tests/unit/test_secure_boot_policy.c), and the `stm32f4` port tests listed under subsystem 6.

#### 3.4 Slots, boot-control block, policy and menu

- **Paths.** [`core/slot_manager.c`](../../core/slot_manager.c), [`core/bootctl.c`](../../core/bootctl.c), [`core/boot_policy.c`](../../core/boot_policy.c), [`core/boot_menu.c`](../../core/boot_menu.c); headers [`include/eos_slot_manager.h`](../../include/eos_slot_manager.h), [`include/eos_bootctl.h`](../../include/eos_bootctl.h), [`include/eos_boot_menu.h`](../../include/eos_boot_menu.h).
- **Responsibility.** Persist which slot is active, pending and confirmed; count boot attempts; decide the next slot; roll back.
- **Public interface.** `eos_bootctl_load/save/init_defaults/validate()`, `eos_bootctl_increment_attempts()`, `eos_bootctl_reset_attempts()`, `eos_bootctl_set_pending()`, `eos_bootctl_clear_pending()`, `eos_bootctl_confirm()`, `eos_bootctl_request_recovery()`, `eos_bootctl_request_factory_reset()`, `eos_bootctl_other_slot()`; `eos_slot_scan_all()`, `eos_slot_is_valid()`, `eos_slot_get_version/header/state()`, `eos_slot_erase()`, `eos_slot_mark_booting()`, `eos_slot_confirm()`, `eos_slot_needs_rollback()`, `eos_slot_get_boot_attempts()`; `eos_boot_policy_select()`, `eos_boot_policy_should_recover()`, `eos_boot_policy_is_test_boot()`, `eos_boot_policy_is_confirmed()`; `eos_boot_menu_run()`, `eos_boot_menu_print_status()`.
- **Internal structure.** `eos_bootctl_t` (magic `EBCT`, `EOS_BOOTCTL_VERSION` 2) holds active, pending and confirmed slots, attempts and maximum (`EOS_MAX_BOOT_ATTEMPTS` 3), reset reason, flags (`EOS_FLAG_FORCE_RECOVERY` to `EOS_FLAG_UPGRADE_PENDING`), per-slot version and CRC, log head, boot count, the stage-1 replacement intent (magic `RPLC`) and a CRC32. It is written to a primary and a backup address. [`core/bootctl.c`](../../core/bootctl.c) also carries a version 1 loader and migration (`bootctl_load_v1()`, `bootctl_migrate_v1()`). `eos_boot_menu_run()` has no caller on the boot path.
- **Dependencies.** 3.1, 3.5, HAL flash.
- **Tests.** [`tests/unit/test_bootctl.c`](../../tests/unit/test_bootctl.c), [`tests/unit/test_slot_manager.c`](../../tests/unit/test_slot_manager.c), [`tests/unit/test_watchdog_rollback.c`](../../tests/unit/test_watchdog_rollback.c); fuzz harness [`tests/fuzz/fuzz_bootctl.c`](../../tests/fuzz/fuzz_bootctl.c).

#### 3.5 Boot log

- **Paths.** [`core/boot_log.c`](../../core/boot_log.c), [`include/eos_boot_log.h`](../../include/eos_boot_log.h).
- **Responsibility.** Record one `eos_boot_log_entry_t` (timestamp, event, slot, detail) per boot event in a flash ring at the port's `log_addr`.
- **Public interface.** `eos_boot_log_init()`, `eos_boot_log_append()`, `eos_boot_log_get_head()`, `eos_boot_log_read()`, `eos_boot_log_clear()`.
- **Internal structure.** Entries are addressed by `log_head * sizeof(entry)` from `log_addr`; the head is persisted in the boot-control block. Event codes `EOS_LOG_BOOT_START` (0x01) to `EOS_LOG_FACTORY_RESET_FAILED` (0x0D) and `EOS_LOG_AUTH_SUCCESS` (0x20) to `EOS_LOG_AUTH_NO_ENTROPY` (0x23) are in [`include/eos_types.h`](../../include/eos_types.h).
- **Dependencies.** HAL flash and tick.
- **Tests.** [`tests/unit/test_boot_log.c`](../../tests/unit/test_boot_log.c), [`tests/unit/test_boot_log_event_names.py`](../../tests/unit/test_boot_log_event_names.py), [`tests/unit/test_stage0_boot_log.c`](../../tests/unit/test_stage0_boot_log.c).

#### 3.6 Recovery

- **Paths.** [`core/recovery.c`](../../core/recovery.c) (695 lines, the largest core file), [`include/eos_recovery.h`](../../include/eos_recovery.h).
- **Responsibility.** A UART session that lets an operator inspect, erase, write, verify and boot slots, read the log, reset and factory reset.
- **Public interface.** `eos_recovery_enter()`, `eos_recovery_write_in_range()`; the wire protocol: commands `PING` 0x01, `INFO` 0x02, `ERASE` 0x03, `WRITE` 0x04, `VERIFY` 0x05, `BOOT` 0x06, `LOG` 0x07, `RESET` 0x08, `FACTORY` 0x09, `AUTH` 0x10; replies `ACK` 0xAA and `NACK` 0x55; 115200 baud; 256-byte write chunks; the 22-byte `INFO` reply with the `caps` byte (`RCVR_CAP_RNG`, `RCVR_CAP_OTP`) fixed by local ADR-021.
- **Internal structure.** One handler per command (`recovery_handle_ping()` to `recovery_handle_boot_log()`), an authentication handler with a SHA-256 challenge-response (`SHA-256(challenge || secret)`, not HMAC) (`recovery_handle_auth()`, 32-byte challenge, back-off from `RCVR_BACKOFF_BASE_MS`), and `cmd_requires_auth()` deciding which commands need a session.
- **Dependencies.** 3.4, 3.5, 3.7, HAL UART, RNG and OTP.
- **Tests.** [`tests/unit/test_recovery.c`](../../tests/unit/test_recovery.c); fuzz harness [`tests/fuzz/fuzz_recovery_protocol.c`](../../tests/fuzz/fuzz_recovery_protocol.c); host client tests [`tests/unit/test_uart_recovery.py`](../../tests/unit/test_uart_recovery.py).

#### 3.7 Firmware update, transports and firmware services

- **Paths.** [`core/fw_update.c`](../../core/fw_update.c), [`core/fw_transport_uart.c`](../../core/fw_transport_uart.c), [`core/fw_services.c`](../../core/fw_services.c); headers [`include/eos_fw_update.h`](../../include/eos_fw_update.h), [`include/eos_fw_transport.h`](../../include/eos_fw_transport.h), [`include/eos_fwsvc.h`](../../include/eos_fwsvc.h).
- **Responsibility.** Stream an image into a slot and verify it before it can be booted (install path); receive it over UART; give the running payload a typed view of boot state and the operations to request an upgrade, confirm, recover or factory reset.
- **Public interface.** `eos_fw_update_begin()`, `eos_fw_update_write()`, `eos_fw_update_bytes_wanted()`, `eos_fw_update_finalize()`, `eos_fw_update_abort()`, `eos_fw_update_progress()`, `eos_fw_update_get_state()`; `eos_fw_transport_update()`, `eos_fw_transport_uart_raw()`, `eos_fw_transport_uart_xmodem()`, `eos_fw_transport_uart_ymodem()`; the nine `eos_fw_*` services and `eos_fw_status_t` in [`include/eos_fwsvc.h`](../../include/eos_fwsvc.h).
- **Internal structure.** The install context moves through `EOS_FW_STATE_IDLE`, `HEADER`, `PAYLOAD`, `TLV`, `VERIFY`, `COMPLETE` or `ERROR`; finalize verifies the signature before the anti-rollback check (local ADR-020). The transport enumeration also names `EOS_TRANSPORT_USB_DFU`, `EOS_TRANSPORT_NETWORK` and `EOS_TRANSPORT_SPI_SLAVE`; only the three UART transports have implementations. The transports and firmware services have no caller on the boot path; they are for integrators and for the payload.
- **Dependencies.** 3.1, 3.3, 3.4, HAL flash and UART.
- **Tests.** [`tests/unit/test_fw_update.c`](../../tests/unit/test_fw_update.c), [`tests/unit/test_fw_update_sig.c`](../../tests/unit/test_fw_update_sig.c), [`tests/unit/test_fw_update_test_sigs.py`](../../tests/unit/test_fw_update_test_sigs.py) with [`tests/vectors/fw_update_test_sigs.h`](../../tests/vectors/fw_update_test_sigs.h), [`tests/unit/test_fw_transport.c`](../../tests/unit/test_fw_transport.c); fuzz harness [`tests/fuzz/fuzz_fw_update.c`](../../tests/fuzz/fuzz_fw_update.c). No test file targets `fw_services.c` by name.

#### 3.8 Stage-1 replacement

- **Paths.** [`core/bootloader_replace.c`](../../core/bootloader_replace.c), [`include/eos_bootloader_replace.h`](../../include/eos_bootloader_replace.h); the executor is in [`stage0/bootloader_replace.c`](../../stage0/bootloader_replace.c); privileged HAL entries `eos_hal_flash_write_bootloader()`, `eos_hal_flash_erase_bootloader()`, `eos_hal_bootloader_token_mint()`, `eos_hal_bootloader_token_clear()` in [`hal/hal_core.c`](../../hal/hal_core.c).
- **Responsibility.** Replace stage-1 in the field with a signed, board-targeted image while stage-0 stays fixed (local ADR-022, design note [`docs/design/bootloader-replacement-entry.md`](../design/bootloader-replacement-entry.md)).
- **Public interface.** `eos_bootloader_replace_verify_image()`, `eos_bootloader_replace_request()`, `eos_bootloader_replace_commit_counter()`.
- **Internal structure.** Stage-1 verifies the staged image in the recovery slot (structure, `EOS_TLV_TARGET` value `<board_id>:stage-1`, SHA-256, Ed25519, anti-rollback counter), writes a `PENDING` intent into the boot-control block and resets; stage-0 copies under a one-shot RAM token (`COPYING` state), re-applies protection and proceeds.
- **Dependencies.** 3.1, 3.3, 3.4, HAL protection operations, `board_id` and `bootloader_protect_needs_reset` in the port table.
- **Tests.** [`tests/unit/test_bootloader_replace.c`](../../tests/unit/test_bootloader_replace.c), [`tests/unit/test_stm32f4_bootloader_replace.c`](../../tests/unit/test_stm32f4_bootloader_replace.c), fixture [`tests/vectors/bootloader_replace_fixture.h`](../../tests/vectors/bootloader_replace_fixture.h) from [`tools/gen_bootloader_replace_fixture.py`](../../tools/gen_bootloader_replace_fixture.py).

#### 3.9 Payload handoff and OS helpers

- **Paths.** [`core/mpu_boot.c`](../../core/mpu_boot.c), [`core/rtos_boot.c`](../../core/rtos_boot.c), [`core/rtos_params.c`](../../core/rtos_params.c), [`core/fdt_loader.c`](../../core/fdt_loader.c), [`core/multicore.c`](../../core/multicore.c), [`core/os_adapter.c`](../../core/os_adapter.c), [`core/bmc_handoff.c`](../../core/bmc_handoff.c), [`core/runtime_services.c`](../../core/runtime_services.c), with headers of the same names in [`include/`](../../include/).
- **Responsibility.** Prepare the CPU and memory state the payload starts in and pass it boot parameters; helpers for RTOS detection, device trees, secondary cores, a BMC, and runtime variables.
- **Public interface.** `eos_mpu_init/add_region/set_default/apply/disable/dump()`; `eos_rtos_detect()`, `eos_rtos_configure_mpu()`, `eos_rtos_boot()`, `eos_rtos_type_name()`; `eos_rtos_params_store/validate/get()`; `eos_fdt_validate()`, `eos_fdt_load()`, `eos_fdt_get_prop()`, `eos_fdt_pass_to_kernel()`; `eos_multicore_init()` to `eos_multicore_start_amp()`; `eos_boot_os_adapter_init()` and the `eos_boot_*` adapter calls; `eos_bmc_handoff_init()` to `eos_bmc_handoff_dump()`; `eos_rtsvc_init()` to `eos_rtsvc_set_next_boot()`.
- **Internal structure.** Only `mpu_boot.c` is on the boot path (from [`stage1/jump_app.c`](../../stage1/jump_app.c)). `eos_rtos_boot()`, which calls `eos_rtos_params_store()` to write the `EBPA` record, has no caller in the repository; the RTOS identifiers are `EOS_RTOS_NONE`, `FREERTOS`, `ZEPHYR`, `NUTTX`, `RTTHREAD` and `CUSTOM` ([`include/eos_rtos_boot.h`](../../include/eos_rtos_boot.h)). `eos_multicore_*` covers SMP, AMP and lockstep modes and PSCI, SBI HSM, SIPI, register and mailbox start methods ([`include/eos_multicore.h`](../../include/eos_multicore.h)).
- **Dependencies.** HAL; `fdt_loader.c` and `multicore.c` read images through the HAL.
- **Tests.** [`tests/unit/test_fdt_loader.c`](../../tests/unit/test_fdt_loader.c), [`tests/unit/test_multicore.c`](../../tests/unit/test_multicore.c), [`tests/unit/test_runtime_svc.c`](../../tests/unit/test_runtime_svc.c); fuzz harness [`tests/fuzz/fuzz_fdt.c`](../../tests/fuzz/fuzz_fdt.c). No test under `tests/` names `mpu_boot`, `rtos_boot`, `rtos_params`, `os_adapter` or `bmc_handoff`.

#### 3.10 Platform init hooks

- **Paths.** [`core/clock_init.c`](../../core/clock_init.c), [`core/power_init.c`](../../core/power_init.c), [`core/dram_init.c`](../../core/dram_init.c), [`core/ecc_scrub.c`](../../core/ecc_scrub.c), [`core/pci_enum.c`](../../core/pci_enum.c), [`core/storage.c`](../../core/storage.c), [`core/device_table.c`](../../core/device_table.c), [`core/board_config.c`](../../core/board_config.c), with headers in [`include/`](../../include/).
- **Responsibility.** Generic hooks for clock trees, power rails, DRAM training and test, ECC scrubbing, PCI enumeration, storage devices, a device table and board configuration.
- **Public interface.** `eos_clock_init()` and getters; `eos_power_init()`, `eos_power_set_rail()`, `eos_power_get_reset_cause()`; `eos_dram_init/train/test()`; `eos_ecc_init/scrub/check_region()`; `eos_pci_init/enumerate/find_device/find_class()`; `eos_storage_init/read/write/erase()`; `eos_device_table_init/add_memory/add_peripheral/finalize/validate()`; `eos_board_config_apply/get/find_pin/find_memory/find_periph/set_ops()`.
- **Internal structure.** Each file is a table-driven helper with a `*_dump()` printer. Board ports call `eos_device_table_init()` and `eos_device_table_add_memory()` (`rg` finds calls in most `boards/*/board_*.c` files); none of the other hooks has a caller on the boot path.
- **Dependencies.** HAL.
- **Tests.** [`tests/unit/test_device_table.c`](../../tests/unit/test_device_table.c), [`tests/unit/test_ecc.c`](../../tests/unit/test_ecc.c), [`tests/unit/test_storage.c`](../../tests/unit/test_storage.c), [`tests/unit/test_storage_dump.c`](../../tests/unit/test_storage_dump.c), [`tests/unit/test_board_config.c`](../../tests/unit/test_board_config.c).
- **Design placement.** ADR-206 decision 3 and the hardware engineering reference §11 ownership table place BSP, storage, HAL and drivers in eos; capability register HW04 (clock, reset, power) and HW08 (DRAM init) name hardware, eos and BSP owners. The design gives these eBoot modules no home (see [Gaps](#gaps)).

### 4. Public headers (`include/`)

- **Path.** [`include/`](../../include/), 37 headers; the include directory of all three libraries (`EBLDR_INCLUDE_DIR` in [`CMakeLists.txt`](../../CMakeLists.txt)).
- **Responsibility.** Every cross-module interface listed under subsystem 3, the HAL table, the image and TLV formats, and the shared types and codes in [`include/eos_types.h`](../../include/eos_types.h) (status codes, slot and state enums, flags, log events, `EBLDR_FAIL_*` stage-0 detail codes, magic numbers `EBCT`, `EOSI`, `ELOG`).
- **Internal structure.** One header per core module; `eos_types.h` is included by all. `eos_production_key.h` declares the compiled-in anchor that [`cmake/ProductionKey.cmake`](../../cmake/ProductionKey.cmake) generates.
- **Dependencies.** None.
- **Tests.** [`tests/unit/test_image_abi.c`](../../tests/unit/test_image_abi.c) pins the image header layout; [`tests/unit/test_image_schema.py`](../../tests/unit/test_image_schema.py) pins it to [`configs/image.schema.yaml`](../../configs/image.schema.yaml).

### 5. Boot HAL (`hal/`)

- **Path.** [`hal/hal_core.c`](../../hal/hal_core.c) (393 lines), [`hal/board_registry.c`](../../hal/board_registry.c); built as `eboot_hal`.
- **Responsibility.** One registered `eos_board_ops_t` and thin `eos_hal_*` wrappers over it; the bootloader-region allow-list on flash write and erase; the privileged stage-1 write path for ADR-022; slot address and size lookup.
- **Public interface.** `eos_hal_init()`, `eos_hal_get_ops()`, `eos_hal_flash_read/write/erase()`, `eos_hal_watchdog_init/feed()`, `eos_hal_get_reset_reason()`, `eos_hal_system_reset()`, `eos_hal_recovery_pin_asserted()`, `eos_hal_has_jump()`, `eos_hal_jump()`, `eos_hal_uart_init/send/recv()`, `eos_hal_get_tick_ms()`, `eos_hal_disable/enable_interrupts()`, `eos_hal_deinit_peripherals()`, `eos_hal_slot_addr()`, `eos_hal_slot_size()`, `eos_hal_otp_read/write()`, `eos_hal_rng_get()`, `eos_hal_debug_lock/status()`, `eos_hal_monotonic_read/increment()`, `eos_hal_flash_protect_bootloader/status()`, `eos_hal_flash_unprotect_bootloader()`, the four privileged bootloader entries; registry `eos_board_register/find/detect/count/get/activate/activate_auto()` ([`include/eos_board_registry.h`](../../include/eos_board_registry.h)).
- **Internal structure.** `eos_board_ops_t` has a memory map (flash base and size, slot A, B and recovery, two boot-control addresses, log address, vector offset, bootloader region), `board_id`, `bootloader_protect_needs_reset`, required operations (flash, watchdog, reset, recovery pin, jump, UART, tick, interrupts, deinit) and optional ones (OTP, RNG, debug lock, monotonic counter, protection, hardware SHA-256 and AES). The runtime registry is used only by [`tests/unit/test_board_registry.c`](../../tests/unit/test_board_registry.c); stage-0 registers the port table directly.
- **Dependencies.** None; ports depend on it.
- **Tests.** [`tests/unit/test_board_registry.c`](../../tests/unit/test_board_registry.c), [`tests/unit/test_x86_flash_range.c`](../../tests/unit/test_x86_flash_range.c), and the HAL paths exercised by every core test through simulated flash.
- **Design placement.** EI23 lists eBoot as a co-owner of the HAL v2 migration, so the design accepts a boot HAL here; its rules (explicit status, bounded timeout, EC17 codes) are not yet met (see [Gaps](#gaps)).

### 6. Board ports (`boards/`)

- **Path.** [`boards/`](../../boards/), 83 directories, 172 tracked files; each port is `board_<port>.c` and `board_<port>.h`, selected by one of 83 `eboot_add_board()` branches in [`CMakeLists.txt`](../../CMakeLists.txt).
- **Responsibility.** Supply `board_get_ops()`, `board_early_init()` and the port's memory map; for `stm32f4` and `cortex_r5`, the stage-0 and stage-1 linker scripts; for `cortex_r5`, an assembly stage-0 startup; for `qemu_arm64`, a timer header.
- **Internal structure.** Port maturity is recorded by [`tools/board_ops_status.py`](../../tools/board_ops_status.py) in [`docs/board-ops-status.json`](../board-ops-status.json): 13 ports have code for `jump` (am64x, cortex_r5, esp32, imx8m, qemu_arm64, riscv64_virt, rpi4, samd51, sifive_u, stm32f4, stm32mp1, x86, x86_64_efi) and 3 for `flash_write` (riscv64_virt, stm32f4, x86). The file's own caveat says "code" is not a statement that the code is correct or has run on hardware. Only `stm32f4` and `cortex_r5` can link both stage images.
- **Dependencies.** `eboot_hal`; cross toolchains in [`toolchains/`](../../toolchains/).
- **Tests.** [`tests/unit/test_stm32f4_bootloader_protect.c`](../../tests/unit/test_stm32f4_bootloader_protect.c), [`tests/unit/test_stm32f4_debug_lock.c`](../../tests/unit/test_stm32f4_debug_lock.c), [`tests/unit/test_stm32f4_flash_layout.c`](../../tests/unit/test_stm32f4_flash_layout.c), [`tests/unit/test_stm32f4_keystore_revoke.c`](../../tests/unit/test_stm32f4_keystore_revoke.c), [`tests/unit/test_stm32f4_otp_counter.c`](../../tests/unit/test_stm32f4_otp_counter.c), [`tests/unit/test_qemu_arm64_timer.c`](../../tests/unit/test_qemu_arm64_timer.c), [`tests/unit/test_x86_uart_send_bounded.c`](../../tests/unit/test_x86_uart_send_bounded.c), [`tests/unit/test_cmake_board_dispatch.py`](../../tests/unit/test_cmake_board_dispatch.py), [`tests/unit/test_board_memory_map.py`](../../tests/unit/test_board_memory_map.py), [`tests/unit/test_board_ops_status.py`](../../tests/unit/test_board_ops_status.py). No port has a hardware run record ([`README.md`](../../README.md) "Status").
- **Design placement.** ADR-206 decision 1: board descriptors are to be derived from ePhysicalAI-PCB-Hardware-Designs and carry its board ID (EI34). The design names eBoot a candidate only for stm32f4-class targets (EI05).

```mermaid
flowchart LR
  CM["CMakeLists.txt: EBLDR_BOARD dispatch, 83 branches"] --> LIB["board_PORT static library"]
  LIB --> OPS["board_get_ops: eos_board_ops_t"]
  LIB --> EI["board_early_init"]
  OPS --> HAL["hal/hal_core.c: eos_hal_init"]
  LD["PORT_stage0.ld and PORT_stage1.ld: stm32f4, cortex_r5 only"] --> IMG["ebldr_stage0.elf and eboot_firmware.elf"]
  LIB --> IMG
  STATUS["tools/board_ops_status.py"] -->|"scans"| LIB
  STATUS --> JSON["docs/board-ops-status.json and .md"]
  MAP["tools/board_memory_map.py --check"] -->|"checks constants"| LIB
```

### 7. Host tools (`tools/`)

- **Path.** [`tools/`](../../tools/), 16 Python scripts and the [`tools/eosim-smoke/`](../../tools/eosim-smoke/) directory.
- **Responsibility and public interface.**

| Group | Tool and CLI | Role |
| --- | --- | --- |
| Image creation | [`tools/eos_sign.py`](../../tools/eos_sign.py) `keygen`, `sign --key --input --output --version --entry --load`, `verify --key --input` | v2 header, TLV area and Ed25519 signature |
| Image creation | [`tools/sign_image.py`](../../tools/sign_image.py) `--image --method --key --verify --genkey --extract-pubkey --output` | Second signer and verifier, v2 header |
| Image creation | [`tools/imgpack.py`](../../tools/imgpack.py) `--input --output --version --load-addr --entry-addr --flags` | Packer; writes `EOS_IMAGE_HDR_VERSION = 1` |
| Programming | [`tools/eflash.py`](../../tools/eflash.py) `list`, `info --board`, `check --board`, `doctor`, `flash --board --image --address --port --device --mount --verify --reset --dry-run`, `erase --board --port --yes --dry-run` | Wraps the vendor tool named for the board in [`configs/flash_tools.yaml`](../../configs/flash_tools.yaml) (26 board entries) |
| Recovery client | [`tools/uart_recovery.py`](../../tools/uart_recovery.py) `--port --baud` with `ping`, `info`, `reset`, `factory-reset`, `erase --slot`, `upload --slot --image`, `verify --slot`, `boot --slot`, `log --start --count` | Host side of the recovery protocol (subsystem 3.6) |
| Build helpers | [`tools/embed_stage1_hash.py`](../../tools/embed_stage1_hash.py), [`tools/check_stage0_size.py`](../../tools/check_stage0_size.py) `--elf --explain-overflow --size --nm --budget --min-free --top` | Stage-1 hash for stage-0; stage-0 size gate |
| Key gates | [`tools/check_production_key.py`](../../tools/check_production_key.py), [`tools/check_no_dev_anchor.py`](../../tools/check_no_dev_anchor.py) | Release-lane checks of the configured public key and of built artifacts |
| Generators | [`tools/gen_image_schema.py`](../../tools/gen_image_schema.py) `--out --cc`, [`tools/gen_signed_image_fixture.py`](../../tools/gen_signed_image_fixture.py), [`tools/gen_bootloader_replace_fixture.py`](../../tools/gen_bootloader_replace_fixture.py), [`tools/gen_fw_update_test_sigs.py`](../../tools/gen_fw_update_test_sigs.py), [`tools/gen_ed25519_contract_vectors.py`](../../tools/gen_ed25519_contract_vectors.py) | Schema from the C header; committed vectors in [`tests/vectors/`](../../tests/vectors/) |
| Board checks | [`tools/board_ops_status.py`](../../tools/board_ops_status.py) `--check`, [`tools/board_memory_map.py`](../../tools/board_memory_map.py) `--check` | Port operation inventory; memory-map consistency |
| Simulation | [`tools/eosim-smoke/smoke.s`](../../tools/eosim-smoke/smoke.s), [`tools/eosim-smoke/README.md`](../../tools/eosim-smoke/README.md) | 16-byte smoke image for EoSim jobs; not eBoot firmware |

- **Internal structure.** Each tool is a standalone script with `argparse`; `eos_sign.py` uses `cryptography`, `uart_recovery.py` uses `pyserial`, `eflash.py` and the generators use `pyyaml` ([`requirements.txt`](../../requirements.txt)). No workflow invokes `eos_sign.py`, `sign_image.py` or `imgpack.py` (checked with `rg` over [`.github/workflows/`](../../.github/workflows/)).
- **Dependencies.** Python packages in [`requirements.txt`](../../requirements.txt); vendor flash tools on the host.
- **Tests.** [`tests/unit/test_eos_sign_payload_offset.py`](../../tests/unit/test_eos_sign_payload_offset.py), [`tests/unit/test_eos_sign_boot_path.c`](../../tests/unit/test_eos_sign_boot_path.c), [`tests/unit/test_sign_image.py`](../../tests/unit/test_sign_image.py), [`tests/unit/test_imgpack.py`](../../tests/unit/test_imgpack.py), [`tests/unit/test_eflash_image_path.py`](../../tests/unit/test_eflash_image_path.py), [`tests/unit/test_eflash_templates.py`](../../tests/unit/test_eflash_templates.py), [`tests/unit/test_uart_recovery.py`](../../tests/unit/test_uart_recovery.py), [`tests/unit/test_check_production_key.py`](../../tests/unit/test_check_production_key.py), [`tests/unit/test_stage0_size_gate.py`](../../tests/unit/test_stage0_size_gate.py), [`tests/unit/test_board_ops_status.py`](../../tests/unit/test_board_ops_status.py), [`tests/unit/test_board_memory_map.py`](../../tests/unit/test_board_memory_map.py), [`tests/unit/test_fw_update_test_sigs.py`](../../tests/unit/test_fw_update_test_sigs.py).

```mermaid
flowchart LR
  BIN["payload.bin"] --> SIGN["eos_sign.py sign or sign_image.py"]
  BIN --> PACK["imgpack.py: header v1"]
  SIGN --> IMG["signed image v2"]
  IMG --> EF["eflash.py flash"] --> VT["vendor tool from configs/flash_tools.yaml"]
  IMG --> UR["uart_recovery.py upload"] --> DEV["device recovery session"]
  HDR["include/eos_image.h"] --> GEN["gen_image_schema.py"] --> SCH["configs/image.schema.yaml"]
  GENV["gen_*_fixture.py, gen_*_sigs.py, gen_*_vectors.py"] --> VEC["tests/vectors/*.h"]
  S1BIN["eboot_firmware.bin"] --> EMB["embed_stage1_hash.py"] --> S0["stage0 build"]
```

### 8. Config generation (`scripts/`)

- **Path.** [`scripts/generate_config.py`](../../scripts/generate_config.py), [`scripts/check_board_config.sh`](../../scripts/check_board_config.sh).
- **Responsibility.** `generate_config.py boot.yaml [output_dir]` renders `eboot_generated_layout.h` (`EBOOT_FLASH_BASE`, `EBOOT_FLASH_SIZE` and one define pair per layout region) and `eboot_generated_memory.ld` from an ebuild-produced `boot.yaml`. `check_board_config.sh` configures every port with `-DEBLDR_BOARD=<name>` and checks that an unknown name is refused.
- **Internal structure.** Pure template rendering with `pyyaml` (`generate_flash_layout_h()`, `generate_linker_defs()`, `main()`). No CMake target, source file or linker script in the repository includes the two generated files (checked with `rg`); port memory maps come from the port sources.
- **Dependencies.** `pyyaml`; input shaped by [`configs/boot.schema.yaml`](../../configs/boot.schema.yaml).
- **Tests.** [`tests/unit/test_example_boot_config.py`](../../tests/unit/test_example_boot_config.py) runs the generator on [`configs/example_boot.yaml`](../../configs/example_boot.yaml); the `config-generation` job in [`.github/workflows/nightly.yml`](../../.github/workflows/nightly.yml).

### 9. Configuration schemas (`configs/`)

- **Path.** [`configs/`](../../configs/), six files.
- **Responsibility.** [`configs/boot.schema.yaml`](../../configs/boot.schema.yaml) (layout, policy, image, RTOS parameters), [`configs/flash_layout.schema.yaml`](../../configs/flash_layout.schema.yaml) (partitioning constraints and three typical layouts), [`configs/image.schema.yaml`](../../configs/image.schema.yaml) (generated from `include/eos_image.h`), [`configs/example_boot.yaml`](../../configs/example_boot.yaml), [`configs/flash_tools.yaml`](../../configs/flash_tools.yaml), and [`configs/README.md`](../../configs/README.md), which states that ebuild generates and eBoot consumes these configs.
- **Internal structure.** YAML. No eBoot code validates a document against `boot.schema.yaml` or `flash_layout.schema.yaml` (no reader found with `rg`); the contract index binds EC09 to `configs/*.schema.yaml`.
- **Dependencies.** None.
- **Tests.** [`tests/unit/test_image_schema.py`](../../tests/unit/test_image_schema.py), [`tests/unit/test_example_boot_config.py`](../../tests/unit/test_example_boot_config.py), [`tests/unit/test_eflash_templates.py`](../../tests/unit/test_eflash_templates.py).

### 10. Build system (`CMakeLists.txt`, `cmake/`, `toolchains/`, `build.yaml`)

- **Paths.** [`CMakeLists.txt`](../../CMakeLists.txt) (608 lines), [`cmake/ProductionKey.cmake`](../../cmake/ProductionKey.cmake), [`cmake/security_checks.cmake`](../../cmake/security_checks.cmake), [`toolchains/`](../../toolchains/) (`arm-none-eabi.cmake`, `arm-none-eabi-r5.cmake`, `aarch64-linux-gnu.cmake`, `riscv64-linux-gnu.cmake`, `riscv64-unknown-elf.cmake`), [`build.yaml`](../../build.yaml).
- **Responsibility.** Project `eBootloader` version 3.0.2, C11. Targets: `eboot_hal`, `eboot_core`, `eboot_stage1` static libraries; for cross builds of a board, `board_<port>`, `ebldr_stage0` (`.elf`, `.bin`, `.map`) and `eboot_firmware` (`.elf`, `.bin`); custom targets `flash`, `flash_stage0`, `flash_info`; `tests/` when `EBLDR_BUILD_TESTS` is on for a native build.
- **Internal structure.** Configure-time gates: a release-shaped (non-Debug) build of a real board refuses to configure without `EBLDR_PRODUCTION_KEY` unless `EBLDR_ALLOW_DEV_KEY` is set, and refuses `EBLDR_ALLOW_NO_ROLLBACK_COUNTER`; `EBLDR_VERIFY_STAGE1` without a stage-1 linker script stops configure; `EBLDR_DEBUG_BUILD` is defined only for Debug cross builds. `cmake/security_checks.cmake` is not included by `CMakeLists.txt` (only `cmake/ProductionKey.cmake` is; see [`tests/unit/test_build_options_are_read.py`](../../tests/unit/test_build_options_are_read.py)). `build.yaml` declares `name: eboot`, `version: "3.0.2"`, `backend: cmake` for ebuild.
- **Dependencies.** CMake 3.15 or newer, Python 3 for the stage-1 hash step, the toolchains.
- **Tests.** [`tests/unit/test_cmake_board_dispatch.py`](../../tests/unit/test_cmake_board_dispatch.py), [`tests/unit/test_cmake_core_sources.py`](../../tests/unit/test_cmake_core_sources.py), [`tests/unit/test_cmake_test_registration.py`](../../tests/unit/test_cmake_test_registration.py), [`tests/unit/test_production_key_gate.py`](../../tests/unit/test_production_key_gate.py), [`tests/unit/test_build_options_are_read.py`](../../tests/unit/test_build_options_are_read.py), [`scripts/check_board_config.sh`](../../scripts/check_board_config.sh).

### 11. Tests (`tests/`)

- **Path.** [`tests/`](../../tests/), 105 tracked files.
- **Responsibility.** Host verification of every subsystem above.
- **Internal structure.** [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt) registers the 47 C unit tests in [`tests/unit/`](../../tests/unit/) with CTest (simulated flash, no hardware) and adds [`tests/fuzz/`](../../tests/fuzz/) when `EBLDR_BUILD_FUZZ` is on (six libFuzzer harnesses: `fuzz_bootctl`, `fuzz_crypto`, `fuzz_fdt`, `fuzz_fw_update`, `fuzz_image_verify`, `fuzz_recovery_protocol`). pytest collects the 32 Python modules in `tests/unit/` and [`tests/functional/test_functional_e2e.py`](../../tests/functional/test_functional_e2e.py), [`tests/performance/test_performance_benchmarks.py`](../../tests/performance/test_performance_benchmarks.py), [`tests/simulation/test_emulation_simulation.py`](../../tests/simulation/test_emulation_simulation.py). [`tests/vectors/`](../../tests/vectors/) holds four generated headers. The C files [`tests/test_emulation_simulation.c`](../../tests/test_emulation_simulation.c) and [`tests/test_performance_benchmarks.c`](../../tests/test_performance_benchmarks.c) are not registered in [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt); the runners [`tests/production_test_suite.py`](../../tests/production_test_suite.py), [`tests/run_comprehensive_tests.py`](../../tests/run_comprehensive_tests.py), [`tests/run_extended_tests.py`](../../tests/run_extended_tests.py) and [`tests/simulate_tests.py`](../../tests/simulate_tests.py) are separate scripts, and [`run_all_tests.py`](../../run_all_tests.py) at the root drives pytest.
- **Dependencies.** CTest, pytest, `pyyaml`, `cryptography`, `pyserial`.
- **Tests of the tests.** [`tests/unit/test_cmake_test_registration.py`](../../tests/unit/test_cmake_test_registration.py), [`tests/unit/test_fuzz_harnesses.py`](../../tests/unit/test_fuzz_harnesses.py), [`tests/unit/test_suite_bookkeeping.py`](../../tests/unit/test_suite_bookkeeping.py), [`tests/unit/test_run_all_tests.py`](../../tests/unit/test_run_all_tests.py), [`tests/unit/test_requirements.py`](../../tests/unit/test_requirements.py).

### 12. CI (`.github/`)

- **Path.** [`.github/workflows/`](../../.github/workflows/) (16 files), [`.github/scripts/ci-gate-check.sh`](../../.github/scripts/ci-gate-check.sh), [`.github/PULL_REQUEST_TEMPLATE.md`](../../.github/PULL_REQUEST_TEMPLATE.md).
- **Responsibility.** Build, test, analyse and release; the job list and allowlist status are in [EXECUTION-FLOW.md](EXECUTION-FLOW.md#build-test-and-release-flow).
- **Internal structure.** `ci.yml` aggregates its jobs in `ci-gate`, which runs `ci-gate-check.sh`; `simulation-test.yml` and `eosim-sanity.yml` have their own `sanity-gate` jobs.
- **Dependencies.** GitHub-hosted Ubuntu runners; `embeddedos-org/.github` reusable workflow and `install-eosim` action.
- **Tests.** [`tests/unit/test_ci_gate.py`](../../tests/unit/test_ci_gate.py), [`tests/unit/test_static_analysis_paths.py`](../../tests/unit/test_static_analysis_paths.py), [`tests/unit/test_release_workflow_production_key.py`](../../tests/unit/test_release_workflow_production_key.py), [`tests/unit/test_build_options_are_read.py`](../../tests/unit/test_build_options_are_read.py).

### 13. Dormant CI files (`ci/`)

- **Path.** [`ci/ci_security.yml`](../../ci/ci_security.yml), [`ci/security_test.sh`](../../ci/security_test.sh).
- **Responsibility.** A workflow definition named "Security CI" and a script that builds with sanitizers, runs the unit tests and fuzz targets.
- **Internal structure.** `ci/ci_security.yml` is outside `.github/workflows/`, so GitHub does not run it ([`tests/unit/test_build_options_are_read.py`](../../tests/unit/test_build_options_are_read.py) records the same); no workflow calls `ci/security_test.sh` (checked with `rg`). The sanitizer and fuzz jobs that do run are in `ci.yml`, `nightly.yml` and `weekly.yml`.
- **Dependencies and tests.** None run.

### 14. Design document collection (`docs/` design files and `docs/adr/`)

- **Paths.** [`docs/architecture.md`](../architecture.md), [`docs/design/`](../design/), [`docs/adr/`](../adr/), [`docs/memory-map.md`](../memory-map.md), [`docs/update-flow.md`](../update-flow.md), [`docs/secure_boot_chain.md`](../secure_boot_chain.md), [`docs/key_lifecycle.md`](../key_lifecycle.md), [`docs/threat_model.md`](../threat_model.md), [`docs/security.md`](../security.md), [`docs/security_review_checklist.md`](../security_review_checklist.md), [`docs/mcuboot_comparison.md`](../mcuboot_comparison.md), [`docs/board-ops-status.md`](../board-ops-status.md) and `.json`, and this directory.
- **Responsibility.** Design notes, local ADRs and generated port status. Each document is reconciled with this set in [README.md](README.md#in-repository-design-documents-reconciled).

### 15. Publication and claims collection (rest of `docs/`)

- **Paths.** [`docs/book/`](../book/) (book source, images, bibliography; built by `book-build.yml`), [`docs/site/`](../site/) (static page, a React Native file [`docs/site/mobile/App.tsx`](../site/mobile/App.tsx), a browser-extension manifest [`docs/site/extension/manifest.json`](../site/extension/manifest.json); deployed by `deploy-pages.yml`), [`docs/wiki/`](../wiki/), [`docs/screenshots/`](../screenshots/), [`docs/videos/`](../videos/), [`docs/compliance/`](../compliance/), [`docs/qms/`](../qms/), [`docs/PRODUCTION_TESTING_REPORT.md`](../PRODUCTION_TESTING_REPORT.md), [`docs/manifest.json`](../manifest.json), user guides [`docs/quickstart.md`](../quickstart.md), [`docs/installation_usage.md`](../installation_usage.md), [`docs/eflash.md`](../eflash.md).
- **Responsibility.** Publication, marketing and user documentation. None of it is used as evidence in this set. The companion-app and extension files declare "Production Ready v3.0.1" and "Production-ready companion extension"; no app or extension build exists in the repository.
- **Design placement.** Diagram 02 places portals in eApps, docs and portals; the design gives a boot repository no app, extension or video subsystem (see [Gaps](#gaps)).

### 16. Committed build tree (`build_sim/`)

- **Path.** [`build_sim/`](../../build_sim/), 81 generated CMake files (for example `build_sim/CMakeCache.txt`). Not a source subsystem; tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280).

### 17. Standalone demonstration program (`poc/`)

- **Path.** `poc/` (a README and one host C file).
- **Responsibility and placement.** A standalone host program kept outside every CMake target, test suite and workflow; it is not part of the boot image or the host tools, and nothing in the repository depends on it. Whether it stays, moves under `tests/` or is removed is a maintainer decision.

### 18. Promotional media generator (`promo/`)

- **Path.** [`promo/promo_scene.py`](../../promo/promo_scene.py) (a `manim` scene), [`promo/generate_audio.py`](../../promo/generate_audio.py); used by `video-build.yml`. Not part of any firmware or tool build; no design placement (see subsystem 15).

### 19. Agent and process scaffolding

- **Paths.** [`.ai/`](../../.ai/) (ten role files marked "generated: eos-ai-scaffold"), [`skills/eboot-fw-update/`](../../skills/eboot-fw-update/) (an agent skill and a pinned reference of the install API), root files [`AGENTS.md`](../../AGENTS.md), [`CLAUDE.md`](../../CLAUDE.md), [`ORCHESTRATION.md`](../../ORCHESTRATION.md), [`MODES.md`](../../MODES.md), [`MEMORY.md`](../../MEMORY.md), [`HANDOFF.md`](../../HANDOFF.md), [`TASKS.md`](../../TASKS.md), [`PR_DESCRIPTION.md`](../../PR_DESCRIPTION.md), [`PROPOSAL.md`](../../PROPOSAL.md), [`QUALITY.md`](../../QUALITY.md), [`TESTING.md`](../../TESTING.md), [`VERIFY.md`](../../VERIFY.md), [`RUN.md`](../../RUN.md), [`SECURITY-STANDARDS.md`](../../SECURITY-STANDARDS.md), [`llms.txt`](../../llms.txt), [`llms-full.txt`](../../llms-full.txt).
- **Responsibility.** Instructions and records for coding agents and contributors. Capability register V1034 places engineering-agent release authority (no self-approval, no production signing) with EoStudio, `.github` and ebuild; these files are not design records of the firmware.
- **Design placement.** [architecture.md](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/architecture.md) §14 says `.github` holds the one canonical standards set and each repository keeps only its own AGENTS, MEMORY and TASKS files. The generated files here (`CLAUDE.md`, `MODES.md`, `ORCHESTRATION.md`, `HANDOFF.md`, `QUALITY.md`, `TESTING.md`, `VERIFY.md`, `SECURITY-STANDARDS.md` and the ten `.ai/` files, each marked "generated: eos-ai-scaffold") are copies of that set, so they conflict with §14; no backlog item carries the consolidation (see [Gaps](#gaps)).

### 20. Repository configuration

- **Paths.** [`Dockerfile`](../../Dockerfile) (stages `builder`, `test-runner`, `production` on `ubuntu:22.04`; no workflow builds it), [`Doxyfile`](../../Doxyfile), [`codecov.yml`](../../codecov.yml), [`.coveragerc`](../../.coveragerc), [`.clang-tidy`](../../.clang-tidy), [`.reuse/dep5`](../../.reuse/dep5), [`requirements.txt`](../../requirements.txt), [`run_all_tests.py`](../../run_all_tests.py), [`CITATION.cff`](../../CITATION.cff) (version 3.0.2).
- **Responsibility.** Container build, API documentation, coverage, lint and licence metadata. Covered in [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md) and [ERROR-HANDLING.md](ERROR-HANDLING.md).

## Extension points

- **New board port.** Add `boards/<port>/` with `board_get_ops()` and `board_early_init()`, then a branch in the `EBLDR_BOARD` dispatch in [`CMakeLists.txt`](../../CMakeLists.txt). [`tools/board_ops_status.py`](../../tools/board_ops_status.py) regenerates [`docs/board-ops-status.md`](../board-ops-status.md), and [`tests/unit/test_cmake_board_dispatch.py`](../../tests/unit/test_cmake_board_dispatch.py) checks the dispatch.
- **Optional HAL operations.** OTP, RNG, debug lock, monotonic counter, bootloader protection, hardware SHA-256 and AES are optional entries in `eos_board_ops_t` ([`include/eos_hal.h`](../../include/eos_hal.h)).
- **TLV types.** New TLV identifiers go in [`include/eos_image_tlv.h`](../../include/eos_image_tlv.h).
- **Transports.** `eos_fw_transport_ops_t` in [`include/eos_fw_transport.h`](../../include/eos_fw_transport.h) takes a new transport; only UART transports exist.
- **Flash tools.** A board's vendor tool is configured in [`configs/flash_tools.yaml`](../../configs/flash_tools.yaml).
- **Trust anchor.** `EBLDR_PRODUCTION_KEY` at configure time ([`cmake/ProductionKey.cmake`](../../cmake/ProductionKey.cmake)) or OTP on ports that implement `otp_read`.

## Current state

- The core is one static library with 38 source files ([`CMakeLists.txt`](../../CMakeLists.txt), `add_library(eboot_core ...)`); board ports are compiled only for cross builds.
- Of the 38 core files, the boot path reaches groups 3.1 to 3.8 (except `secure_boot.c`, the transports, `fw_services.c` and `fw_decrypt.c`) and `mpu_boot.c`; the other handoff helpers (3.9) and the platform init hooks (3.10) other than the device table have no caller on the boot path and run only in host tests where tests exist.
- The boot HAL declares its own operations table ([`include/eos_hal.h`](../../include/eos_hal.h)). Several operations return `void` or `bool` (for example `watchdog_feed`, `system_reset`, `jump`, `recovery_pin_asserted`), and the flash operations take no timeout argument.
- Board identity is a per-port string, `board_id` in `eos_board_ops_t` ([`include/eos_hal.h`](../../include/eos_hal.h)), used as the board half of the `EOS_TLV_TARGET` value ([`include/eos_image_tlv.h`](../../include/eos_image_tlv.h)). It does not reference the hardware repository.
- Three host tools write image headers: [`tools/eos_sign.py`](../../tools/eos_sign.py) and [`tools/sign_image.py`](../../tools/sign_image.py) use header version 2, and [`tools/imgpack.py`](../../tools/imgpack.py) uses header version 1 (`EOS_IMAGE_HDR_VERSION = 1`).
- The boot-parameter record struct is file-local to [`core/rtos_params.c`](../../core/rtos_params.c), and its writer `eos_rtos_boot()` has no caller.

## Target state (v10.2.1)

- Boot HAL calls return an explicit status with stated capacity, bounded timeout, calling context, ownership and reset behaviour, using EC17 status codes (EI23).
- Board descriptors name a board ID that resolves in ePhysicalAI-PCB-Hardware-Designs at a pinned commit, checked in `ci.yml` (ADR-206 verification table, EI34).
- One image-header writer and parser authority (EC16) and one boot-handoff authority (EC15), named by the EI05 ADR, each with a published struct and shared vectors (EI05).
- `tools/eflash.py` is either the single programming owner or a thin wrapper over it (EI21, ADR-205 decision 6).
- Secure-boot code that EI20 moves out of eAI lands in eBoot behind the existing verification path (EI20, ADR-207 decision 4).
- Every subsystem has a home in the organisation design or is retired (ADR-206; architecture template rule 9).

## Gaps

| Gap | Evidence | Design reference | Tracked by |
| --- | --- | --- | --- |
| Boot HAL is not on the HAL v2 rules or EC17 status codes | [`include/eos_hal.h`](../../include/eos_hal.h) operations table; [`include/eos_types.h`](../../include/eos_types.h) `EOS_ERR_*` | EI23, EC17 | EI23 |
| Board descriptors do not carry a hardware-repository board ID | `board_id` in [`include/eos_hal.h`](../../include/eos_hal.h); no reference to ePhysicalAI-PCB-Hardware-Designs under [`boards/`](../../boards/) | ADR-206 decision 1 | EI34 |
| Host tools in this repository write two different header versions | [`tools/imgpack.py`](../../tools/imgpack.py) (version 1); [`tools/eos_sign.py`](../../tools/eos_sign.py), [`tools/sign_image.py`](../../tools/sign_image.py) (version 2) | EC16, EI05 | EI05 |
| Boot-parameter record has no public header and its writer `eos_rtos_boot()` is not called from the stage-1 handoff | [`core/rtos_params.c`](../../core/rtos_params.c), [`core/rtos_boot.c`](../../core/rtos_boot.c), [`stage1/jump_app.c`](../../stage1/jump_app.c) | EC15, EI05 | EI05 |
| No receiving design for the secure-boot code that EI20 moves from eAI to eBoot; the design does not say which code or interface | Backlog EI20 acceptance criteria; no eAI reference under [`core/`](../../core/) or [`include/`](../../include/) | EI20, ADR-207 decision 4 | EI20 |
| One programming owner not chosen; `tools/eflash.py` is one of three paths | [`tools/eflash.py`](../../tools/eflash.py) | EI21, ADR-205 decision 6 | EI21 |
| Platform init hooks (3.10) and OS helpers other than the MPU (3.9) have no home in the design and no caller on the boot path | Subsystems 3.9 and 3.10 above | ADR-206 decision 3; hardware engineering reference §11; register HW04, HW08 | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| The organisation crypto-provider rule (register C10, eos ADR-012) does not say whether eBoot's verify-only primitives are in its scope | Subsystem 3.2 above | Register C10; ADR-207 related list (eos ADR-012) | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| The payload-facing firmware-services API has no contract-index row | [`include/eos_fwsvc.h`](../../include/eos_fwsvc.h) | Contract index; diagram 07 | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| Publication subsystems (`docs/site/` app and extension files, `promo/`, `docs/videos/`) have no home in the design | Subsystems 15 and 18 | Diagram 02 (portals in eApps, docs and portals) | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| Dormant build and CI files: `ci/ci_security.yml`, `ci/security_test.sh`, `cmake/security_checks.cmake` | Subsystems 10 and 13 | EI18 | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| Generated agent standards files duplicate the `.github` standards set, against architecture.md §14; no backlog item carries the consolidation | Subsystem 19 | architecture.md §14 | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) (same design gap as embeddedos-org ORG-GAP-22) |
