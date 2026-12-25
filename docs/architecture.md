# eBootloader Architecture

## Staged Boot Architecture

```
ROM / Reset Vector
   ↓
eBootloader   (stage-0 / minimal core)
   ↓
E-Boot         (stage-1 boot manager)
   ↓
Application Firmware
   ↕
EoS Firmware Services
```

Stage-0 and stage-1 are two separately linked images. A board build
(`-DEBLDR_BOARD=<board>` with a cross toolchain) produces `ebldr_stage0.elf`
/ `ebldr_stage0.bin` and `eboot_firmware.elf` / `eboot_firmware.bin`
(`CMakeLists.txt`). Each image links the `eboot_core` and `eboot_hal`
static libraries, so the linker pulls in only the core modules that image
references. A host build (`EBLDR_BOARD=none`, the default) builds only the
libraries `eboot_hal`, `eboot_core` and `eboot_stage1`, plus the unit tests
when `EBLDR_BUILD_TESTS=ON`.

The firmware services (`include/eos_fwsvc.h`) are not a call into the
bootloader. They are `core/fw_services.c` linked into the application,
reading and writing the same boot control block in flash.

## Module Map

| Module        | Layer   | Role                                      |
|---------------|---------|-------------------------------------------|
| `stage0/`     | Stage-0 | Reset entry and vector table, minimal HW init (HAL registration, debug lock, bootloader write protection), watchdog, recovery check, stage-1 replacement executor, stage-1 hash check, jump to stage-1 |
| `stage1/`     | Stage-1 | Reset entry and vector table, image scan, boot policy, boot log, pre-jump image checks, jump to application |
| `core/`       | Shared  | Boot control, boot log, image verify, slot management, boot policy, recovery state machine, crypto (SHA-256, SHA-512, Ed25519), keystore, anti-rollback, firmware update and services, and optional platform modules (RTOS boot, MPU, multicore, FDT, storage, and others) |
| `hal/`        | HAL     | Board ops registration and board-agnostic wrappers (`hal/hal_core.c`), bootloader-region write allow-list, board registry (`hal/board_registry.c`) |
| `boards/`     | BSP     | Board-specific register-level implementations and linker scripts |
| `include/`    | API     | All public headers and type definitions |
| `tools/`      | Host    | Image packer, signing tools, stage-1 hash embedder, UART recovery client, flashing tool, build gates |
| `tests/`      | Test    | Host-side unit tests with simulated flash, plus Python test suites |

Stage-0 keeps one private header, `stage0/bootloader_replace.h`, for the
replacement executor and its authorization token; stage-1 and application
code cannot include it.

## Flash Memory Map (STM32F407 Reference)

```
Address Range              Size    Region
─────────────────────────────────────────────────────
0x08000000 - 0x08003FFF    16K     Stage-0 (eBootloader)
0x08004000 - 0x0800FFFF    48K     Stage-1 (E-Boot)
0x08010000 - 0x0801FFFF    64K     Boot log
0x08020000 - 0x0805FFFF    256K    Slot A (active firmware)
0x08060000 - 0x0809FFFF    256K    Slot B (candidate firmware)
0x080A0000 - 0x080BFFFF    128K    Recovery image
0x080C0000 - 0x080DFFFF    128K    Boot control (primary)
0x080E0000 - 0x080FFFFF    128K    Boot control (backup)
```

The F407 erases whole sectors (4 x 16K, 1 x 64K, 7 x 128K), so every
region owns whole sectors and erasing one never touches another.

The STM32F4 port declares stage-0 plus stage-1 (`0x08000000`, 64K) as its
bootloader region (`STM32F4_BOOTLOADER_ADDR` / `STM32F4_BOOTLOADER_SIZE` in
`boards/stm32f4/board_stm32f4.h`). `eos_hal_flash_write()` and
`eos_hal_flash_erase()` refuse any range that touches that region with
`EOS_ERR_WRITE_PROTECTED`. The recovery slot is also the staging slot for a
stage-1 replacement.

## Boot Flow

```
Reset_Handler()                                   stage0/reset_entry.c
  ├── Copy .data, zero .bss, fill free RAM with 0xDEADBEEF (stack canary)
  ├── ebldr_hw_init_minimal()                     stage0/hw_init_minimal.c
  │   ├── board_get_ops() → eos_hal_init()        register HAL
  │   ├── board_early_init()                      clocks, flash latency
  │   ├── ops->debug_lock()                       if provided, not in EBLDR_DEBUG_BUILD
  │   ├── eos_bootloader_protect_apply()          if bootloader_size != 0, not in
  │   │                                           EBLDR_DEBUG_BUILD; halts on failure
  │   └── ops->debug_status()                     if provided; result unused
  └── ebldr_stage0_main()                         stage0/jump_stage1.c
      ├── ebldr_watchdog_init()                   8000 ms timeout
      ├── eos_bootctl_load() → load boot state    defaults if both copies corrupt
      ├── eos_boot_log_init(bctl.log_head)
      ├── record reset reason, log BOOT_START
      ├── ebldr_recovery_triggered()?             recovery pin, FORCE_RECOVERY
      │   │                                       or FACTORY_RESET flag
      │   └── YES → eos_recovery_enter() → UART command loop
      ├── eblr_bootloader_replace_execute()       pending stage-1 replacement (ADR-022)
      │   ├── RESET_PENDING → return (no jump)
      │   ├── EOS_ERR_NO_IMAGE → eos_recovery_enter()
      │   └── other error → halt
      ├── [EBLDR_VERIFY_STAGE1] SHA-256 of stage-1 vs build-time hash
      │   └── mismatch / read error / size 0 → log BOOT_FAIL → eos_recovery_enter()
      ├── save bctl.log_head → eos_bootctl_save()
      └── disable IRQs, deinit peripherals, ops->jump(flash_base + app_vector_offset)
          │
          Reset_Handler()                         stage1/reset_entry.c
          └── eboot_main()                        stage1/main.c
              ├── eos_bootctl_load()
              ├── eos_boot_log_init()
              ├── record reset reason, log BOOT_START
              ├── eboot_should_recover()?         FORCE_RECOVERY or FACTORY_RESET flag
              │   └── YES → eos_recovery_enter()
              ├── eboot_scan_images() → verify both slots
              ├── eboot_select_slot() → eos_boot_policy_select()
              │   ├── boot_attempts >= max_attempts → roll back to the other slot
              │   ├── UPGRADE_PENDING → test boot the pending slot
              │   ├── Try active slot
              │   └── Fallback to alternate slot
              ├── eos_bootloader_replace_commit_counter()
              └── eboot_jump_to_app()             stage1/jump_app.c
                  ├── Parse header, check image fits slot
                  ├── eos_image_verify_integrity(), eos_image_verify_signature()
                  ├── eos_rollback_read_image_counter() + eos_rollback_verify()
                  ├── eos_hal_has_jump() pre-flight
                  ├── eos_rollback_stage()
                  ├── Increment boot attempts, save log head (eos_bootctl_save)
                  ├── MPU default regions (eos_mpu_set_default / eos_mpu_apply)
                  ├── Disable interrupts, deinit peripherals
                  └── eos_hal_jump(entry_addr, else load_addr, else payload)
              If no slot is selected or the jump returns:
              log BOOT_FAIL / RECOVERY_ENTER → eos_recovery_enter()
```

Exhausted boot attempts are not a stage-0 recovery trigger
(`stage0/recovery_entry.c`): they are handled by the stage-1 rollback above,
and stage-1 enters recovery only when there is no valid slot to roll back to.

The stage-1 half of the flow above is the intended sequence. Read from the
code, not run on hardware: nothing in stage-1 calls `eos_hal_init()` (only
`stage0/hw_init_minimal.c` does), and stage-1's `Reset_Handler` zeroes its
own `.bss`, so stage-1's HAL ops pointer starts NULL and its HAL calls fail
or do nothing.

The stage1→payload handoff — pre-jump gates, entry-address rule, and the
state the payload starts in — is contracted in
[`docs/design/stage1-payload-handoff.md`](design/stage1-payload-handoff.md);
the image format it hands off is `include/eos_image.h`, mirrored as generated
`configs/image.schema.yaml`. The stage-1 replacement flow is described in
[`docs/design/bootloader-replacement-entry.md`](design/bootloader-replacement-entry.md)
and [ADR-022](adr/ADR-022-bootloader-replacement-entry-point.md).

## Rollback Sequence

```
1. Application writes new image → Slot B
2. eos_fw_request_upgrade(EOS_SLOT_B, EOS_UPGRADE_TEST)
   → pending_slot = B, flags |= UPGRADE_PENDING | TEST_BOOT, saved
3. system reset
4. E-Boot sees pending_slot = B with UPGRADE_PENDING set
5. Slot B image valid → active_slot = B, UPGRADE_PENDING cleared → boots Slot B
6. boot_attempts++ (eboot_jump_to_app, before the jump)
7. New firmware runs self-test
8. eos_fw_confirm_running_image() → confirmed_slot = active,
   CONFIRMED set, TEST_BOOT cleared, boot_attempts = 0
   OR
   Firmware crashes / fails self-test
   → Watchdog resets → boot_attempts++ on each boot
   → boot_attempts >= max_attempts → E-Boot rolls back to Slot A
     (ROLLBACK set, TEST_BOOT and pending cleared, boot_attempts = 0)
```

`max_attempts` defaults to `EOS_MAX_BOOT_ATTEMPTS` (3). The attempt check in
`core/boot_policy.c` does not look at `EOS_FLAG_CONFIRMED`: stage-1
increments `boot_attempts` on every boot, and only a confirm (or a rollback,
a permanent upgrade, or a recovery `BOOT` command) clears it. Firmware that
should keep booting from its slot therefore has to call
`eos_fw_confirm_running_image()` on every boot, not only after the first
test boot.

## Recovery Protocol (UART)

Recovery (`core/recovery.c`) runs at 115200 baud. Every request starts with
an 8-byte packed header, `[cmd:1][slot:1][len:2][offset:4]`, sent
little-endian by `tools/uart_recovery.py` (the device reads it as a packed
struct in its own byte order). Replies start with `0xAA` (ACK) or are the
single byte `0x55` (NACK).

| Command   | Code | Auth | Description                     |
|-----------|------|------|---------------------------------|
| PING      | 0x01 | No   | Identity check — returns ACK, `"EOS"`, and `EOS_BOOTCTL_VERSION` (5 bytes) |
| INFO      | 0x02 | No   | Flash layout, slot addresses and capabilities. Unauthenticated (ADR-021). Response: 22 bytes packed -- `ack`, `flash_size`, `slot_a_addr`, `slot_a_size`, `slot_b_addr`, `slot_b_size` (LE `uint32`), `caps` (bit 0 RNG, bit 1 OTP) |
| ERASE     | 0x03 | Yes  | Erase target slot (A or B)      |
| WRITE     | 0x04 | Yes  | Write `len` bytes (at most 256) at `offset` in the slot: ACK, then the data, then ACK/NACK. Writes outside the slot are refused |
| VERIFY    | 0x05 | Yes  | Verify slot image: header, fits slot, integrity, signature |
| BOOT      | 0x06 | Yes  | Set active slot, clear pending slot, attempts and recovery/factory flags, save, ACK, reset |
| LOG       | 0x07 | Yes  | Boot log entries, oldest first: `offset` is the start index, `len` the count (0 or more than 8 means 8). Response: ACK, `uint16` count, then 16-byte entries |
| RESET     | 0x08 | No   | System reset                    |
| FACTORY   | 0x09 | Yes  | Erase both slots, save default boot control |
| AUTH      | 0x10 | No   | Challenge-response authentication (below) |

Packet format: `[cmd:1][slot:1][len:2][offset:4]`

Authentication: the first `AUTH` returns ACK plus a 32-byte challenge from
the board RNG (`eos_hal_rng_get()`). The client then sends a second `AUTH`
header followed by 32 bytes, `SHA-256(challenge || secret)`, where `secret`
is 32 bytes read from OTP offset `0x180`. The code computes plain SHA-256 of
the concatenation, not HMAC. Authentication fails closed when the board has
no RNG, the OTP read fails, or the secret reads as all zeros or all ones.
Failures add an exponential delay (1 s doubling, capped at 30 s) before the
next attempt; after 5 failures `AUTH` is refused for the rest of the session.
Each outcome is written to the boot log (`EOS_LOG_AUTH_*`).

If `eos_hal_uart_init()` fails, recovery logs
`EOS_LOG_RECOVERY_ENTER` with detail `EOS_RECOVERY_NO_TRANSPORT`, handles no
command and stops feeding the watchdog, so a board with a watchdog resets and
tries to boot again. A factory reset requested with `eos_fw_factory_reset()`
is carried out when recovery is entered.
