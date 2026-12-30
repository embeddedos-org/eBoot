# core/

Platform-independent boot logic. Every file here is compiled into the
`eboot_core` static library (`CMakeLists.txt`), which links `eboot_hal` and
uses the board mostly through the HAL (`include/eos_hal.h`). These modules
also use inline assembly or access memory or registers directly by address:
`debug_lock.c`, `dram_init.c`, `ecc_scrub.c`, `mpu_boot.c`, `multicore.c`,
`pci_enum.c`, `power_init.c`, `rtos_boot.c` and `runtime_services.c`.

Stage-0 (`ebldr_stage0`) and stage-1 (`eboot_firmware`) both link
`eboot_core` as a static library, so each image contains only the modules it
references. Application firmware can link the same library to use the
firmware services (`fw_services.c`) and other runtime APIs.

## Which stage uses which module

The "Stage" column below comes from resolving the undefined symbols of the
`stage0/*.c` and `stage1/*.c` objects against the `eboot_core` / `eboot_hal`
objects of a host build (MinGW GCC, default options). A board port can
reference further modules, and a cross build can differ. Read it as
"pulled in by the stage sources", not as a link map.

- **S0**: linked into stage-0.
- **S1**: linked into stage-1.
- **lib**: not referenced by either stage. Available to application
  firmware, board ports and tests.

`runtime_services.c` is pulled into both stages only because it defines
`__stack_chk_fail` and `__stack_chk_guard`, which `-fstack-protector-strong`
references when `EBLDR_HARDENING` is `ON` (the default). The same applies to
its appearance in the dependency column below.

## Module map

| Module | Header | Purpose | Key entry points | Stage |
|--------|--------|---------|------------------|-------|
| `bmc_handoff.c` | `eos_bmc_handoff.h` | Report boot phase and errors to a BMC. Stub: no I2C/IPMI traffic is sent; `init` marks the BMC connected unconditionally | `eos_bmc_handoff_init`, `eos_bmc_handoff_report_phase`, `eos_bmc_handoff_report_error`, `eos_bmc_handoff_check_override` | lib |
| `board_config.c` | `eos_board_config.h` | Apply a declarative board description (clocks, memory, pins, IRQs, peripherals) through board-supplied `eos_board_config_ops_t` callbacks | `eos_board_config_set_ops`, `eos_board_config_apply`, `eos_board_config_find_pin`, `eos_board_config_find_memory` | lib |
| `boot_log.c` | `eos_boot_log.h` | Ring buffer of `EOS_BOOT_LOG_MAX` (32) 16-byte entries at `ops->log_addr`; head is persisted in the boot control block | `eos_boot_log_init`, `eos_boot_log_append`, `eos_boot_log_get_head`, `eos_boot_log_read`, `eos_boot_log_clear` | S0, S1 |
| `boot_menu.c` | `eos_boot_menu.h` | Text menu over the HAL UART; returns the user's choice. Status text is a fixed string ("v0.3.0") | `eos_boot_menu_run`, `eos_boot_menu_print_status` | lib |
| `boot_policy.c` | none (declared `extern` in `stage1/boot_select.c`) | Slot selection: rollback after `max_attempts`, pending test boot, active slot, alternate slot | `eos_boot_policy_select`, `eos_boot_policy_should_recover`, `eos_boot_policy_is_test_boot`, `eos_boot_policy_is_confirmed` | S1 |
| `bootctl.c` | `eos_bootctl.h` | Boot control block load/save with CRC, primary and backup copies, v1 to v2 migration | `eos_bootctl_load`, `eos_bootctl_save`, `eos_bootctl_init_defaults`, `eos_bootctl_confirm`, `eos_bootctl_increment_attempts`, `eos_bootctl_request_recovery` | S0, S1 |
| `bootloader_protect.c` | `eos_bootloader_protect.h` | Program and check hardware write protection of the bootloader region per `EBLDR_BOOTLOADER_PROTECT_POLICY` | `eos_bootloader_protect_apply`, `eos_bootloader_protect_verify` | S0 |
| `bootloader_replace.c` | `eos_bootloader_replace.h` | Stage-1 replacement (ADR-022): request side and the image verification shared with the stage-0 executor | `eos_bootloader_replace_verify_image`, `eos_bootloader_replace_request`, `eos_bootloader_replace_commit_counter` | S0, S1 |
| `clock_init.c` | `eos_clock.h` | Stores a clock configuration and reports its frequencies. Stub: programs no clock hardware | `eos_clock_init`, `eos_clock_get_sysclk`, `eos_clock_get_hclk` | lib |
| `crypto_boot.c` | `eos_crypto_boot.h` | Software SHA-256 (the `hw_sha256` board op is not used), constant-time compare, image hash and signature helpers | `eos_sha256_init/update/final`, `eos_sha256`, `eos_crypto_verify_image`, `eos_crypto_verify_signature`, `eos_crypto_safe_compare` | S0, S1 |
| `debug_lock.c` | `eos_debug_lock.h` | Lock JTAG/SWD per `EBLDR_DEBUG_LOCK_POLICY` and check the lock state | `eos_debug_lock_apply`, `eos_debug_lock_verify`, `eos_debug_is_attached` | lib |
| `device_table.c` | `eos_device_table.h` | Build a CRC-protected memory/peripheral table to hand to an OS | `eos_device_table_init`, `eos_device_table_add_memory`, `eos_device_table_add_peripheral`, `eos_device_table_finalize`, `eos_device_table_validate` | lib |
| `dram_init.c` | `eos_dram.h` | DRAM bring-up hooks. `init` and `train` are stubs that only set flags; `test` writes and reads back the first 4 KiB at `base_addr` | `eos_dram_init`, `eos_dram_train`, `eos_dram_test` | lib |
| `ecc_scrub.c` | `eos_ecc.h` | Read every word of a RAM region so ECC hardware can correct it | `eos_ecc_init`, `eos_ecc_scrub`, `eos_ecc_check_region` | lib |
| `ed25519_verify.c` | `eos_crypto_boot.h` | Verify-only Ed25519 (RFC 8032), no dynamic allocation | `eos_ed25519_verify` | S0, S1 |
| `fdt_loader.c` | `eos_fdt_loader.h` | Validate and copy a flattened device tree and look up a property. `eos_fdt_pass_to_kernel` is a no-op | `eos_fdt_validate`, `eos_fdt_load`, `eos_fdt_get_prop`, `eos_fdt_pass_to_kernel` | lib |
| `fw_decrypt.c` | `eos_fw_decrypt.h` | Streaming AES-256-GCM decryption in software, key from OTP. No other module calls it | `eos_fw_decrypt_init`, `eos_fw_decrypt_update`, `eos_fw_decrypt_final`, `eos_fw_decrypt_cleanup` | lib |
| `fw_services.c` | `eos_fwsvc.h` | Runtime API for application firmware: status, upgrade request, confirm, recovery, factory reset, boot log | `eos_fw_get_status`, `eos_fw_request_upgrade`, `eos_fw_confirm_running_image`, `eos_fw_request_recovery`, `eos_fw_factory_reset` | lib |
| `fw_transport_uart.c` | `eos_fw_transport.h` | Receive an image over the HAL UART (raw, XMODEM, YMODEM) and feed it to `fw_update.c` | `eos_fw_transport_update`, `eos_fw_transport_uart_raw`, `eos_fw_transport_uart_xmodem`, `eos_fw_transport_uart_ymodem` | lib |
| `fw_update.c` | `eos_fw_update.h` | Streamed install into a slot: header check, write, SHA-256, signature and anti-rollback check, then upgrade request | `eos_fw_update_begin`, `eos_fw_update_write`, `eos_fw_update_finalize`, `eos_fw_update_abort`, `eos_fw_update_progress` | lib |
| `image_slot_bounds.c` | `eos_image.h` | Check that header, payload and TLV area fit in a slot | `eos_image_fits_slot` | S0, S1 |
| `image_tlv.c` | `eos_image_tlv.h` | Parse the image TLV area from flash | `eos_tlv_parse`, `eos_tlv_find`, `eos_tlv_read_data` | S0, S1 |
| `image_verify.c` | `eos_image.h` | Image header parse, integrity (SHA-256 or CRC32), Ed25519 signature over the header prefix, CRC32 helpers | `eos_image_parse_header`, `eos_image_verify_integrity`, `eos_image_verify_signature`, `eos_crc32_checked` | S0, S1 |
| `keystore.c` | `eos_keystore.h`, `eos_production_key.h` | Ed25519 public keys from OTP, the `EBLDR_PRODUCTION_KEY` anchor, or the RFC 8032 development key; slot revocation | `eos_keystore_init`, `eos_keystore_get_active_key`, `eos_keystore_find_by_hash`, `eos_keystore_revoke_slot` | S0, S1 |
| `mpu_boot.c` | `eos_mpu_boot.h` | Build and program MPU regions before handoff (register writes on Arm targets only) | `eos_mpu_init`, `eos_mpu_add_region`, `eos_mpu_set_default`, `eos_mpu_apply`, `eos_mpu_disable` | S1 |
| `multicore.c` | `eos_multicore.h` | Start, stop and track secondary cores through board-supplied `eos_multicore_ops_t` | `eos_multicore_init`, `eos_multicore_start`, `eos_multicore_boot_all`, `eos_multicore_start_smp`, `eos_multicore_start_amp` | lib |
| `os_adapter.c` | `eos_os_adapter.h` | Lock, delay, log and atomic primitives; default bare-metal adapter built on the HAL | `eos_boot_os_adapter_init`, `eos_boot_lock`, `eos_boot_delay_ms`, `eos_boot_log` | lib |
| `pci_enum.c` | `eos_pci.h` | Scan PCI configuration space through ECAM | `eos_pci_init`, `eos_pci_enumerate`, `eos_pci_find_device`, `eos_pci_find_class` | lib |
| `power_init.c` | `eos_power.h` | Power context and voltage-rail table. `eos_power_get_reset_cause` is a stub that always returns `EOS_RESET_POWER_ON` | `eos_power_init`, `eos_power_set_rail`, `eos_power_system_reset`, `eos_power_shutdown` | lib |
| `recovery.c` | `eos_recovery.h` | UART recovery command loop with challenge-response authentication | `eos_recovery_enter`, `eos_recovery_write_in_range` | S0, S1 |
| `rollback.c` | `eos_rollback.h` | Anti-rollback: read `EOS_TLV_MIN_SEC_VER`, compare with the monotonic counter, stage and commit | `eos_rollback_read_image_counter`, `eos_rollback_verify`, `eos_rollback_stage`, `eos_rollback_commit` | S0, S1 |
| `rtos_boot.c` | `eos_rtos_boot.h` | Detect an RTOS image by magic at offset 0x200, configure the MPU, store boot parameters, jump | `eos_rtos_detect`, `eos_rtos_configure_mpu`, `eos_rtos_boot`, `eos_rtos_type_name` | lib |
| `rtos_params.c` | none (declared `extern` where used) | Boot parameter block with CRC in a `.shared_params` section | `eos_rtos_params_store`, `eos_rtos_params_validate`, `eos_rtos_params_get` | lib |
| `runtime_services.c` | `eos_runtime_svc.h` | In-RAM variable store, reset, next-boot preference; also the stack-protector handler | `eos_rtsvc_init`, `eos_rtsvc_get_variable`, `eos_rtsvc_set_variable`, `eos_rtsvc_reset_system` | S0, S1 (see above) |
| `secure_boot.c` | `eos_secure_boot.h` | One-call secure boot chain with an attestation log. Key attestation against OTP is not implemented: with `require_signature` set it refuses the image when the OTP read fails or the OTP anchor is provisioned (non-zero); decryption is not implemented: with `require_encryption` set every image is refused, and with it clear the encrypted flag is not checked | `eos_secure_boot`, `eos_secure_boot_get_attestation`, `eos_secure_boot_verify_key`, `eos_secure_boot_lock_debug`, `eos_secure_boot_update_rollback` | lib |
| `sha512.c` | `eos_crypto_boot.h` | SHA-512, used by Ed25519 | `eos_sha512_init/update/final`, `eos_sha512` | S0, S1 |
| `slot_manager.c` | `eos_slot_manager.h` | Scan and verify slots A and B, cache header and state | `eos_slot_scan_all`, `eos_slot_is_valid`, `eos_slot_get_header`, `eos_slot_erase` | S0, S1 |
| `storage.c` | `eos_storage.h` | Bounds-checked dispatch to a block device's `eos_storage_ops_t` | `eos_storage_init`, `eos_storage_read`, `eos_storage_write`, `eos_storage_erase` | lib |

Functions defined here with no public prototype: `eos_boot_policy_*`
(`boot_policy.c`), `eos_crypto_safe_compare` (`crypto_boot.c`),
`eos_mpu_set_bootloader` and `eos_mpu_set_lockdown` (`mpu_boot.c`), and
`eos_rtos_params_*` (`rtos_params.c`). Callers declare them `extern`:
`stage1/boot_select.c` (policy), `core/fw_update.c`, `core/image_verify.c`
and `core/recovery.c` (`eos_crypto_safe_compare`), `core/rtos_boot.c` (`eos_rtos_params_store`).
`eos_mpu_set_bootloader`, `eos_mpu_set_lockdown`, `eos_rtos_params_validate`
and `eos_rtos_params_get` have no caller in the tree outside their own file.

## Dependencies between modules

Derived from the same host objects: a module depends on another when it
calls a function the other defines. Every module that calls a HAL wrapper
also depends on `hal/hal_core.c`, which is not listed. The
`runtime_services.c` edges that exist only for the stack protector are left
out.

| Module | Depends on (core) |
|--------|-------------------|
| `boot_policy.c` | `boot_log.c`, `bootctl.c`, `slot_manager.c` |
| `bootctl.c` | `rollback.c` (`eos_bootctl_confirm` calls `eos_rollback_commit`) |
| `bootloader_replace.c` | `bootctl.c`, `crypto_boot.c`, `image_verify.c`, `rollback.c` |
| `crypto_boot.c` | `ed25519_verify.c` |
| `ed25519_verify.c` | `sha512.c` |
| `fw_services.c` | `bootctl.c` |
| `fw_transport_uart.c` | `fw_update.c` |
| `fw_update.c` | `bootctl.c`, `crypto_boot.c`, `fw_services.c`, `image_verify.c`, `rollback.c` |
| `image_verify.c` | `crypto_boot.c`, `keystore.c` |
| `keystore.c` | `crypto_boot.c` |
| `multicore.c` | `image_verify.c`, `os_adapter.c` |
| `recovery.c` | `boot_log.c`, `bootctl.c`, `crypto_boot.c`, `image_slot_bounds.c`, `image_verify.c`, `slot_manager.c` |
| `rollback.c` | `crypto_boot.c`, `image_tlv.c`, `image_verify.c` |
| `rtos_boot.c` | `mpu_boot.c`, `rtos_params.c` |
| `secure_boot.c` | `crypto_boot.c`, `image_verify.c`, `rollback.c` |
| `slot_manager.c` | `image_slot_bounds.c`, `image_verify.c` |

All other modules depend on no other core module. `bootctl.c`,
`device_table.c` and `rtos_params.c` also use the header-only
`eos_crc32_buf()` from `include/eos_crc32_buf.h`.

## Conventions

- Most modules return `EOS_OK` (0) or a negative `EOS_ERR_*` code from
  `include/eos_types.h`. Some platform modules (`bmc_handoff.c`,
  `clock_init.c`, `ecc_scrub.c`, `pci_enum.c`, `power_init.c`,
  `storage.c`, `mpu_boot.c`) return a bare `0` / `-1` instead; `-1` has the
  same value as `EOS_ERR_GENERIC`.
- Module state is file-scope `static` data in RAM. It is per image: stage-0,
  stage-1 and an application that links `eboot_core` each have their own
  copy, and nothing in RAM survives the jump between them. Persistent state
  goes through the boot control block (`bootctl.c`) or the boot log.
- `*_dump()` functions print only when `EBOOT_ENABLE_PRINTF` is defined.

## Related

- [`docs/architecture.md`](../docs/architecture.md): boot flow across stage-0, stage-1 and core.
- [`include/eos_types.h`](../include/eos_types.h): return codes, slot identifiers, flags.
- [`include/eos_hal.h`](../include/eos_hal.h): the board interface every module uses.
