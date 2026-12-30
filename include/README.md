# include/

Public headers for eBoot. `CMakeLists.txt` sets `EBLDR_INCLUDE_DIR` to this
directory and adds it as a `PUBLIC` include directory of `eboot_hal`,
`eboot_core` and `eboot_stage1`, so anything that links one of those
libraries can include these headers by file name (`#include "eos_hal.h"`).

Stage-0 has one private header outside this directory,
`stage0/bootloader_replace.h`, for the stage-1 replacement executor and its
authorization token. It is kept out of `include/` on purpose so stage-1 and
application code cannot call the executor.

## Header index

| Header | Declares | Implemented in |
|--------|----------|----------------|
| `eos_types.h` | Return codes, magic numbers, `eos_slot_t`, `eos_upgrade_mode_t`, boot flags `EOS_FLAG_*`, `eos_reset_reason_t`, image flags `EOS_IMG_FLAG_*`, `eos_sig_type_t`, version macros, `eos_slot_state_t`, `eos_boot_log_entry_t` and `EOS_LOG_*` events, limits, stage-0 and recovery log detail values, `eos_boot_mode_t` | No source (types and constants only) |
| `eos_hal.h` | `eos_board_ops_t` (memory map, bootloader region, board ops), HAL wrappers `eos_hal_*`, privileged bootloader-region write/erase, slot address/size helpers, `eos_hal_set_msp()` (inline), `eos_platform_t` | `hal/hal_core.c`; each board port supplies an `eos_board_ops_t` |
| `eos_board_registry.h` | `eos_board_info_t`, `EOS_MAX_BOARDS`, `eos_board_register/find/detect/count/get/activate/activate_auto`, `EBOOT_REGISTER_BOARD()` | `hal/board_registry.c` |
| `eos_bootctl.h` | `eos_bootctl_t` (persistent boot control block), `EOS_BOOTCTL_VERSION`, stage-1 replacement intent record, `eos_bootctl_*` load/save/flag helpers | `core/bootctl.c` |
| `eos_boot_log.h` | `eos_boot_log_init/append/get_head/read/clear` | `core/boot_log.c` |
| `eos_image.h` | `eos_image_header_t` (156-byte v2 header, layout pinned with static asserts), `EOS_IMAGE_HDR_VERSION`, `EOS_IMG_SIGNED_LEN`, header parse, integrity and signature checks, `eos_image_fits_slot`, CRC32 helpers | `core/image_verify.c`, `core/image_slot_bounds.c` |
| `eos_image_tlv.h` | TLV types `EOS_TLV_*` (key hash, SHA-256, Ed25519, dependency, target, minimum security version, nonce, AES-256), `eos_tlv_ctx_t`, `eos_tlv_parse/find/read_data` | `core/image_tlv.c` |
| `eos_slot_manager.h` | `eos_slot_scan_all`, `eos_slot_is_valid`, `eos_slot_get_header/version/state`, `eos_slot_erase`, per-slot attempt tracking | `core/slot_manager.c` |
| `eos_crypto_boot.h` | `eos_sha256_ctx_t`, `eos_sha512_ctx_t`, SHA-256 and SHA-512 functions, `eos_ed25519_verify`, `eos_crypto_hash`, `eos_crypto_verify_image`, `eos_crypto_verify_signature` | `core/crypto_boot.c`, `core/sha512.c`, `core/ed25519_verify.c` |
| `eos_crc32_buf.h` | `eos_crc32_buf()`, CRC-32 of a RAM buffer | Header-only `static inline` |
| `eos_keystore.h` | `eos_keystore_t`, key slots and sources, `EOS_ED25519_PUB_KEY_SIZE`, `EOS_KEY_SLOTS`, `eos_keystore_*` | `core/keystore.c` |
| `eos_production_key.h` | `ebldr_production_key[]`, the compiled-in trust anchor | Defined in a source file that `cmake/ProductionKey.cmake` generates from `EBLDR_PRODUCTION_KEY` (only when that option is set) |
| `eos_rollback.h` | `EOS_ROLLBACK_MAX_STEP`, `eos_rollback_read_image_counter/get_device_counter/verify/stage/clear_staged/commit` | `core/rollback.c` |
| `eos_secure_boot.h` | `eos_secure_boot_config_t`, `eos_secure_boot_result_t` (`EOS_SBOOT_*`), attestation log types, `eos_secure_boot*` | `core/secure_boot.c` |
| `eos_debug_lock.h` | `eos_debug_lock_policy_t`, `EOS_DEBUG_STATUS_*`, `eos_debug_lock_apply/verify`, `eos_debug_is_attached` | `core/debug_lock.c` |
| `eos_bootloader_protect.h` | `eos_bootloader_protect_policy_t`, `EOS_BOOTLOADER_PROTECT_*` status values, `eos_bootloader_protect_apply/verify` | `core/bootloader_protect.c` |
| `eos_bootloader_replace.h` | Stage-1 replacement request side (ADR-022): `eos_bootloader_replace_verify_image/request/commit_counter` | `core/bootloader_replace.c` (executor: `stage0/bootloader_replace.c`) |
| `eos_recovery.h` | `eos_recovery_enter`, `eos_recovery_write_in_range` | `core/recovery.c` |
| `eos_fwsvc.h` | `eos_fw_status_t`, firmware services `eos_fw_*` for application firmware | `core/fw_services.c` |
| `eos_runtime_svc.h` | `eos_reset_type_t`, `eos_runtime_var_t`, variable limits, `eos_rtsvc_*` | `core/runtime_services.c` |
| `eos_fw_update.h` | `eos_fw_update_state_t`, `eos_fw_update_ctx_t`, `eos_fw_update_*` streamed install | `core/fw_update.c` |
| `eos_fw_transport.h` | `eos_transport_type_t`, `eos_fw_transport_ops_t`, `eos_fw_transport_update`, UART raw/XMODEM/YMODEM ops getters | `core/fw_transport_uart.c` |
| `eos_fw_decrypt.h` | `eos_fw_decrypt_ctx_t`, AES sizes, `eos_fw_decrypt_init/update/final/cleanup` | `core/fw_decrypt.c` |
| `eos_mpu_boot.h` | `eos_mpu_access_t`, `eos_mpu_region_t`, `eos_mpu_ctx_t`, `EOS_MPU_MAX_REGIONS`, `eos_mpu_*` | `core/mpu_boot.c` |
| `eos_rtos_boot.h` | `eos_rtos_type_t`, `eos_mpu_mode_t`, `eos_rtos_boot_config_t`, `eos_rtos_detect/configure_mpu/boot/type_name` | `core/rtos_boot.c` (parameter block: `core/rtos_params.c`) |
| `eos_os_adapter.h` | `eos_boot_os_adapter_t`, `eos_boot_os_adapter_init/get`, lock, delay, tick, log, barrier, atomic and interrupt helpers | `core/os_adapter.c` |
| `eos_multicore.h` | Core architecture, mode, state and start-method enums, `eos_core_config_t`, `eos_multicore_ops_t`, `EOS_MAX_CORES`, `eos_multicore_*` | `core/multicore.c` |
| `eos_board_config.h` | Pin, memory, IRQ, clock and peripheral description types, `eos_board_config_t`, `eos_board_config_ops_t`, helper macros (`EOS_PIN_*`, `EOS_MEM_*`, `EOS_IRQ*`), `eos_board_config_*` | `core/board_config.c` |
| `eos_device_table.h` | `eos_device_table_t` and its memory/peripheral entries, `EOS_DEVTABLE_*`, `eos_device_table_*` | `core/device_table.c` |
| `eos_fdt_loader.h` | `fdt_header_t`, `FDT_*` tokens, `eos_fdt_validate/load/get_prop/pass_to_kernel` | `core/fdt_loader.c` |
| `eos_storage.h` | `eos_storage_type_t`, `eos_storage_ops_t`, `eos_storage_dev_t`, `eos_storage_*` | `core/storage.c` |
| `eos_boot_menu.h` | `eos_menu_choice_t`, `eos_boot_menu_config_t`, `eos_boot_menu_run`, `eos_boot_menu_print_status` | `core/boot_menu.c` |
| `eos_clock.h` | `eos_clk_source_t`, `eos_clock_config_t`, `eos_clock_init`, frequency getters | `core/clock_init.c` |
| `eos_dram.h` | `eos_dram_type_t`, `eos_dram_config_t`, `eos_dram_training_t`, `eos_dram_init/train/test/dump` | `core/dram_init.c` |
| `eos_ecc.h` | `eos_ecc_ctx_t`, `eos_ecc_init/scrub/check_region/dump` | `core/ecc_scrub.c` |
| `eos_power.h` | `eos_power_state_t`, `eos_power_rail_t`, `eos_power_ctx_t`, `EOS_MAX_POWER_RAILS`, `eos_power_*` | `core/power_init.c` |
| `eos_pci.h` | `eos_pci_device_t`, `eos_pci_bus_t`, PCI limits, `eos_pci_*` | `core/pci_enum.c` |
| `eos_bmc_handoff.h` | `eos_bmc_boot_phase_t`, `eos_bmc_handoff_t`, `eos_bmc_handoff_*` | `core/bmc_handoff.c` |

Some functions defined in `core/` have no prototype here and are declared
`extern` by their callers: `eos_boot_policy_*` (`core/boot_policy.c`),
`eos_crypto_safe_compare` (`core/crypto_boot.c`), `eos_mpu_set_bootloader`
and `eos_mpu_set_lockdown` (`core/mpu_boot.c`), and `eos_rtos_params_*`
(`core/rtos_params.c`).

## Conventions

### Names

| Prefix | Used for |
|--------|----------|
| `eos_` | Public functions and types (`eos_hal_flash_read`, `eos_bootctl_t`) |
| `EOS_` | Public macros, enum values and limits (`EOS_OK`, `EOS_SLOT_A`, `EOS_FLAG_TEST_BOOT`) |
| `_t` suffix | Every typedef (`eos_slot_t`, `eos_board_ops_t`) |
| `EBLDR_` | Build options and the stage-0 boot-log detail values (`EBLDR_VERIFY_STAGE1`, `EBLDR_FAIL_STAGE1_HASH`) |
| `ebldr_` | Stage-0 functions and build-generated symbols (`ebldr_stage0_main`, `ebldr_production_key`) |
| `eblr_` / `EBLR_` | The stage-0 replacement executor (`stage0/bootloader_replace.h`) |
| `eboot_` / `EBOOT_` | Stage-1 functions (`eboot_main`) and `EBOOT_REGISTER_BOARD()` |
| `FDT_` / `fdt_` | Flattened device tree format constants and header type |

Each header has an `EOS_<NAME>_H` include guard (`eos_os_adapter.h` uses
`EOS_BOOT_OS_ADAPTER_H`, `eos_power.h` uses `EOS_BOOT_POWER_H`). Every header
except `eos_bmc_handoff.h` and `eos_ecc.h` wraps its declarations in
`extern "C"` for C++ callers.

### Return codes

Functions that can fail return `int`: `EOS_OK` (0) on success or a negative
code from `eos_types.h`.

| Code | Value | Code | Value |
|------|-------|------|-------|
| `EOS_OK` | 0 | `EOS_ERR_VERSION` | -10 |
| `EOS_ERR_GENERIC` | -1 | `EOS_ERR_FULL` | -11 |
| `EOS_ERR_INVALID` | -2 | `EOS_ERR_NOT_FOUND` | -12 |
| `EOS_ERR_CRC` | -3 | `EOS_ERR_NOT_SUPPORTED` | -13 |
| `EOS_ERR_SIGNATURE` | -4 | `EOS_ERR_ANTI_ROLLBACK` | -14 |
| `EOS_ERR_NO_IMAGE` | -5 | `EOS_ERR_REPLAY` | -15 |
| `EOS_ERR_FLASH` | -6 | `EOS_ERR_DECRYPT` | -16 |
| `EOS_ERR_TIMEOUT` | -7 | `EOS_ERR_KEY` | -17 |
| `EOS_ERR_BUSY` | -8 | `EOS_ERR_DEBUG_LOCKED` | -18 |
| `EOS_ERR_AUTH` | -9 | `EOS_ERR_WRITE_PROTECTED` | -19 |

Exceptions to watch for:

- `eos_secure_boot()` returns an `eos_secure_boot_result_t` (`EOS_SBOOT_*`,
  0 to -9). Those values overlap numerically with `EOS_ERR_*` but mean
  different things (for example -4 is `EOS_SBOOT_ERR_INTEGRITY`, not
  `EOS_ERR_SIGNATURE`).
- The platform modules behind `eos_bmc_handoff.h`, `eos_clock.h`,
  `eos_ecc.h`, `eos_pci.h`, `eos_power.h`, `eos_storage.h` and
  `eos_mpu_boot.h` return bare `0` / `-1`.
- Wrappers for optional board ops in `eos_hal.h` return
  `EOS_ERR_NOT_SUPPORTED` when the op is missing (OTP, RNG, debug,
  monotonic counter, bootloader protection, jump), while the core flash and
  UART wrappers return `EOS_ERR_GENERIC` (`hal/hal_core.c`).

### Types

- Fixed-width integers from `<stdint.h>`, `size_t` from `<stddef.h>` and
  `bool` from `<stdbool.h>`; `eos_types.h` includes all three.
- Flash addresses and sizes are `uint32_t`.
- Slots are `eos_slot_t`: `EOS_SLOT_A` (0), `EOS_SLOT_B` (1),
  `EOS_SLOT_RECOVERY` (2), `EOS_SLOT_NONE` (0xFF). Persistent structures
  store them in `uint32_t` fields.
- Versions are packed with `EOS_VERSION_MAKE(major, minor, patch)`: major in
  bits 31-24, minor in 23-16, patch in 15-0.
- On-flash and on-wire structures (`eos_bootctl_t`, `eos_image_header_t`,
  `eos_boot_log_entry_t`) have fixed layouts; `eos_image.h` pins every field
  offset with static asserts.
