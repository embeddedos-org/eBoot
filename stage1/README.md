# Stage 1

Stage 1 (called "E-Boot" in the source comments) is the boot manager that
stage 0 jumps to. It loads the boot control block, honours recovery and
factory-reset requests, scans the A and B firmware slots, applies the A/B boot
policy, re-checks the chosen image, and hands over to it. If nothing can be
booted it enters UART recovery.

Stage 1 is built in two forms:

- `eboot_stage1`, a static library of `main.c`, `boot_scan.c`,
  `boot_select.c` and `jump_app.c`, linked against `eboot_core`. It is built
  for every configuration, including host builds, and the unit tests link it.
- `eboot_firmware.elf` / `eboot_firmware.bin`, the stage-1 image. It is built
  only for a cross-compiled board that has a `boards/<board>/<board>_stage1.ld`
  linker script (on `origin/master`: `stm32f4` and `cortex_r5`), from
  `main.c` and `reset_entry.c` plus the `eboot_stage1` library. Stage 0 checks
  this binary against a SHA-256 embedded at build time
  (`EBLDR_VERIFY_STAGE1`, `stage0/jump_stage1.c`,
  `tools/embed_stage1_hash.py`).

On `stm32f4`, stage 1 is at `0x08004000` with a 48 KiB flash region
(`boards/stm32f4/stm32f4_stage1.ld`), directly after the 16 KiB stage 0.

## Files

| File | What it does |
|------|--------------|
| `reset_entry.c` | Cortex-M vector table and `Reset_Handler()` for the stage-1 image. |
| `main.c` | `eboot_main()`: the stage-1 boot sequence. |
| `boot_scan.c` | `eboot_scan_images()`: scans slots A and B and records their versions. |
| `boot_select.c` | Thin wrappers over the boot policy in `core/boot_policy.c`. |
| `jump_app.c` | `eboot_jump_to_app()`: re-verifies the chosen image and jumps to it. |

### `reset_entry.c`

Stage 0 enters stage 1 the way the core leaves reset: the board's `jump` op
loads the stack pointer from the first word of the stage-1 image and branches
to the second (on `stm32f4`, `stm32f4_jump()` in
`boards/stm32f4/board_stm32f4.c`). So the image must begin with a vector
table.

- `stage1_vector_table[]` is placed in `.isr_vector` and holds `_estack`,
  `Reset_Handler`, and the system exception vectors through SysTick.
- `Reset_Handler()` copies `.data` from `_sidata` to `_sdata`..`_edata`,
  zeroes `.bss` (`_sbss`..`_ebss`), calls `eboot_main()`, and spins if it
  returns.
- All exception handlers are weak aliases of `default_handler()`, which spins
  forever.

Unlike stage 0, stage 1 does not poison free RAM and keeps the C library's
`memcpy` and `memset`. The file is Cortex-M shaped; it is not part of the
`eboot_stage1` library.

### `main.c`

`eboot_main()` runs the boot sequence below. It returns `EOS_ERR_GENERIC`
only in theory: it ends in a jump, in `eos_recovery_enter()`, or in a loop
that feeds the watchdog.

### `boot_scan.c`

`eboot_scan_images(bctl)` calls `eos_slot_scan_all()`, which fully verifies
slots A and B (header parse, slot fit, integrity, signature) and caches the
result. Then, for each of A and B:

- valid: copies the header's `image_version` into `bctl->img_a_version` /
  `img_b_version`, copies the first four bytes of the header `hash[]` into
  `img_a_crc` / `img_b_crc`, and logs `EOS_LOG_IMAGE_VALID` with the version;
- not valid: zeroes both fields and logs `EOS_LOG_IMAGE_INVALID`.

It always returns `EOS_OK`. The updated fields are persisted with the next
`eos_bootctl_save()`.

### `boot_select.c`

- `eboot_select_slot(bctl, out)` returns `eos_boot_policy_select(bctl, out)`.
- `eboot_should_recover(bctl)` returns `eos_boot_policy_should_recover(bctl)`,
  which is true when `EOS_FLAG_FORCE_RECOVERY` or `EOS_FLAG_FACTORY_RESET` is
  set.

The policy functions have no public header; this file declares them `extern`.

### `jump_app.c`

`eboot_jump_to_app(bctl, slot)` re-runs the image gates on the selected slot
and jumps only if all pass, in this order:

1. `eos_hal_slot_addr(slot)` must be non-zero (else `EOS_ERR_INVALID`).
2. `eos_image_parse_header()`.
3. `eos_image_fits_slot()` against `eos_hal_slot_size(slot)`.
4. `eos_image_verify_integrity()`.
5. `eos_image_verify_signature()`.
6. `eos_rollback_read_image_counter()` reads the authenticated
   `EOS_TLV_MIN_SEC_VER`, and `eos_rollback_verify()` compares it with the
   device monotonic counter.
7. `eos_hal_has_jump()` must be true (else `EOS_ERR_NOT_SUPPORTED`, before any
   state is changed).

Gates 3 to 6 log `EOS_LOG_IMAGE_INVALID` with the error code on failure. After
the gates it calls `eos_rollback_stage()` with the image counter,
`eos_bootctl_increment_attempts()` (which also increments `boot_count` and
saves), stores the boot-log head and saves the control block again, feeds the
watchdog, applies the default MPU configuration (`eos_mpu_init()`,
`eos_mpu_set_default()`, `eos_mpu_apply()`), disables interrupts,
de-initialises peripherals, and calls `eos_hal_jump()`.

The jump target is `hdr.entry_addr`, or `hdr.load_addr` if that is 0, or
`slot base + hdr.hdr_size` if both are 0. Stage 1 does not copy the payload
anywhere before jumping. The full handoff contract (gate order, entry-address
rule, machine state at handoff) is in
[docs/design/stage1-payload-handoff.md](../docs/design/stage1-payload-handoff.md).

## Boot sequence

```text
stage 0: ops->jump(stage-1 base)
 └─ Reset_Handler                        (reset_entry.c)
     └─ eboot_main()                     (main.c)
          1. eos_bootctl_load(&bctl)          return value ignored
          2. eos_boot_log_init(bctl.log_head)
          3. bctl.last_reset_reason = eos_hal_get_reset_reason()
             log EOS_LOG_BOOT_START
          4. eos_hal_watchdog_feed()
          5. eboot_should_recover()?  -> eos_recovery_enter()
          6. eboot_scan_images()              (boot_scan.c)
          7. eos_hal_watchdog_feed()
          8. eboot_select_slot()              (boot_select.c -> eos_boot_policy_select)
          9. if a slot was selected:
                log EOS_LOG_SLOT_SELECTED
                eos_bootloader_replace_commit_counter()   result ignored
                eboot_jump_to_app()           (jump_app.c; does not return on success)
                log EOS_LOG_BOOT_FAIL with the error
         10. log EOS_LOG_RECOVERY_ENTER; eos_recovery_enter()
         11. loop feeding the watchdog
```

Notes:

- Stage 1 does not initialise the watchdog; stage 0 started it
  (`ebldr_watchdog_init()`, 8000 ms). Stage 1 only feeds it.
- Step 5: the comment says `eos_recovery_enter()` does not return. If it does,
  `eboot_main()` continues to the slot scan.
- Step 9: `eos_bootloader_replace_commit_counter()` commits the running
  stage-1 image's own security counter once a boot decision has been made
  (ADR-022, [docs/design/bootloader-replacement-entry.md](../docs/design/bootloader-replacement-entry.md)).
- Step 9: `EOS_LOG_SLOT_SELECTED` is logged here and also inside
  `eos_boot_policy_select()` when it picks the pending or active slot, so
  such a boot has two entries (a rollback boot logs `EOS_LOG_ROLLBACK` there
  instead, plus this one).
- The selection made in step 8 (rollback, test boot, active-slot change) is
  written to flash by the saves in `eboot_jump_to_app()`; changes made by
  `eos_boot_policy_select()` that call `eos_bootctl_clear_pending()` are
  saved immediately.

## Boot policy summary

`eos_boot_policy_select()` (`core/boot_policy.c`) decides in this order:

1. If `boot_attempts >= max_attempts`: switch to the other slot if it is valid
   (reset attempts, set `EOS_FLAG_ROLLBACK`, clear `EOS_FLAG_TEST_BOOT` and the
   pending slot, log `EOS_LOG_ROLLBACK`), otherwise return `EOS_ERR_NO_IMAGE`.
2. If a slot is pending (`pending_slot` set and `EOS_FLAG_UPGRADE_PENDING`):
   boot it as a test boot if valid, otherwise clear the pending state.
3. Boot `active_slot` if valid.
4. Otherwise switch to the other slot if valid (set `EOS_FLAG_ROLLBACK`).
5. Otherwise log `EOS_LOG_BOOT_FAIL` and return `EOS_ERR_NO_IMAGE`.

Because `eboot_jump_to_app()` increments `boot_attempts` before every jump and
only `eos_bootctl_confirm()` (called by the application through
`eos_fw_confirm_running_image()`), a rollback, a permanent upgrade, or the
recovery `BOOT` command resets it, an application that never confirms is rolled back after `max_attempts`
boots (default `EOS_MAX_BOOT_ATTEMPTS`, 3).

## Core modules used

| Module | Header | Used for |
|--------|--------|----------|
| `core/bootctl.c` | `include/eos_bootctl.h` | Load/save the dual-copy boot control block, attempts counter, pending slot. |
| `core/boot_policy.c` | none (declared `extern` in `boot_select.c`) | Slot selection and recovery decision. |
| `core/slot_manager.c` | `include/eos_slot_manager.h` | Slot scan, validity and cached headers. |
| `core/image_verify.c`, `core/image_slot_bounds.c` | `include/eos_image.h` | Header parse, slot fit, integrity and signature checks. |
| `core/rollback.c` | `include/eos_rollback.h` | Image security counter, floor check, staging. |
| `core/boot_log.c` | `include/eos_boot_log.h` | Boot log. |
| `core/mpu_boot.c` | `include/eos_mpu_boot.h` | Default MPU configuration before the jump. |
| `core/bootloader_replace.c` | `include/eos_bootloader_replace.h` | Committing the stage-1 security counter. |
| `core/recovery.c` | `include/eos_recovery.h` | UART recovery when nothing boots. |
| `hal/hal_core.c` | `include/eos_hal.h` | Flash, watchdog, reset reason, interrupts, jump. |

## Limitations

- `reset_entry.c` is Cortex-M only.
- `eos_mpu_set_default()` uses fixed STM32-style addresses (flash at
  `0x08000000`, RAM at `0x20000000`), and `eos_mpu_apply()` programs the MPU
  only when compiled for 32-bit Arm (`__ARM_ARCH <= 7`, not AArch64).
- Each slot is verified twice per boot: once by the scan and again by
  `eboot_jump_to_app()`.
- `eos_rollback_stage()` keeps the staged counter in stage-1 RAM. The
  application's confirm call (`eos_bootctl_confirm()` -> `eos_rollback_commit()`)
  runs in the application image, which does not see that RAM value, so the
  floor is raised there only if the application staged a counter itself.
  (Inferred from `core/rollback.c`; not tested on hardware.)
