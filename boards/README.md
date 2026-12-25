# Board ports

`boards/` holds one directory per board port: the code that fills the
board-agnostic HAL (`eos_board_ops_t` in `include/eos_hal.h`) for one target,
plus, for some ports, the linker scripts and startup code that turn the core
into stage-0 and stage-1 firmware images.

A directory here is a port in the tree, not a supported board. What each
port's ops table provides (real code, stub or absent) is generated into
[docs/board-ops-status.md](../docs/board-ops-status.md); nothing listed there
has been run on hardware.

## Layout

There are 83 port directories. Every one has the same two files:

| File | Contents |
|---|---|
| `boards/<name>/board_<name>.c` | A `static const eos_board_ops_t` table (memory map fields plus function pointers) and the functions it points to |
| `boards/<name>/board_<name>.h` | Memory map constants and the port's entry-point declarations |

A few ports carry more:

| Port | Extra files |
|---|---|
| `stm32f4` | `stm32f4_stage0.ld`, `stm32f4_stage1.ld` |
| `cortex_r5` | `cortex_r5_stage0.ld`, `cortex_r5_stage1.ld`, `r5_stage0_startup.S` |
| `qemu_arm64` | `qemu_arm64_timer.h` |

`stm32f4` and `cortex_r5` are the only ports with linker scripts, so they are
the only ports for which the build links stage-0 and stage-1 executables.

## Selecting a port at build time

The port is chosen with the `EBLDR_BOARD` CMake cache variable (default
`none`). `CMakeLists.txt` maps each name to its source with one
`if`/`elseif(EBLDR_BOARD STREQUAL "<name>")` branch that calls
`eboot_add_board(<name> boards/<name>/board_<name>.c boards/<name>)`. An
unknown name stops configuration with `Unknown board: <name>`.

`eboot_add_board()` builds the port as a static library `board_<name>`, with
`include/` and the port directory on its include path, linked against
`eboot_hal`.

```bash
# Host build: core libraries and tests only, no port
cmake -S . -B build -DEBLDR_BUILD_TESTS=ON

# Cross build of the reference port (Debug: see the key gate below)
cmake -B build/stm32 -DEBLDR_BOARD=stm32f4 -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake
cmake --build build/stm32
```

Toolchain files in `toolchains/`: `arm-none-eabi.cmake` (Cortex-M4F),
`arm-none-eabi-r5.cmake` (Cortex-R5), `aarch64-linux-gnu.cmake`,
`riscv64-linux-gnu.cmake`, `riscv64-unknown-elf.cmake`.

Configure-time gates that apply to any `EBLDR_BOARD` other than `none`:

- Any build type except `Debug` (an unset build type included) needs
  `-DEBLDR_PRODUCTION_KEY=<64 hex characters>` or `-DEBLDR_ALLOW_DEV_KEY=ON`;
  otherwise the build would compile in the RFC 8032 test key.
- `-DEBLDR_ALLOW_NO_ROLLBACK_COUNTER=ON` is refused except in `Debug`.
- When cross-compiling with `EBLDR_VERIFY_STAGE1=ON` (the default), a port
  without `<name>_stage1.ld` stops configuration. Ports without linker scripts
  need `-DEBLDR_VERIFY_STAGE1=OFF`, and then only `board_<name>` and the core
  libraries are built.

When cross-compiling, the build also adds `flash`, `flash_stage0` and
`flash_info` targets that call `tools/eflash.py` with `--board <name>`; the
board's entry in `configs/flash_tools.yaml` supplies the commands.

## What a port implements

### Entry points

Stage-0 (`stage0/hw_init_minimal.c`, `ebldr_hw_init_minimal()`) calls two
unprefixed functions:

```c
const eos_board_ops_t *board_get_ops(void);  /* passed to eos_hal_init() */
void board_early_init(void);                 /* clocks, flash latency, tick */
```

Only `stm32f4` and `cortex_r5` define these names. The other ports export
prefixed names (`board_<name>_get_ops()`, and declare
`board_<name>_early_init()` in their header), which stage-0 does not call.

`qemu_arm64` and `stm32mp1` also use `EBOOT_REGISTER_BOARD()` from
`include/eos_board_registry.h`, a constructor that adds the port to the
runtime registry in `hal/board_registry.c` (`eos_board_find()`,
`eos_board_detect()`, `eos_board_activate()`).

### The ops table

`eos_board_ops_t` (`include/eos_hal.h`) has memory map fields and function
pointers. The HAL wrappers in `hal/hal_core.c` check each pointer for `NULL`
before calling it; what a missing op returns differs per wrapper.

Memory map fields:

| Field | Meaning |
|---|---|
| `flash_base`, `flash_size` | Flash range. Ports whose storage is not one memory-mapped range store `flash_size = 0` (rpi4, x86_64_efi, stm32mp1) |
| `slot_a_addr`, `slot_a_size`, `slot_b_addr`, `slot_b_size` | Application slots A and B |
| `recovery_addr`, `recovery_size` | Recovery image |
| `bootctl_addr`, `bootctl_backup_addr` | Boot control block and its backup |
| `log_addr` | Boot log |
| `app_vector_offset` | Offset of the stage-1 vector table from `flash_base`; stage-0 jumps to `flash_base + app_vector_offset` |
| `bootloader_addr`, `bootloader_size` | Stage-0 + stage-1 region. When `bootloader_size` is non-zero, `eos_hal_flash_write()` and `eos_hal_flash_erase()` refuse any range that intersects it, and stage-0 applies hardware write protection (not in Debug builds) |
| `board_id` | Identity string matched against the `EOS_TLV_TARGET` value of a bootloader replacement image; `NULL` refuses replacement |
| `bootloader_protect_needs_reset` | `true` when protect/unprotect only takes effect at the next reset |

Function pointers:

| Group | Ops |
|---|---|
| Flash | `flash_read`, `flash_write`, `flash_erase` |
| Watchdog | `watchdog_init`, `watchdog_feed` |
| Reset | `get_reset_reason`, `system_reset` |
| Recovery pin | `recovery_pin_asserted` |
| Handoff | `jump` |
| UART (recovery transport) | `uart_init`, `uart_send`, `uart_recv` |
| Timing | `get_tick_ms` |
| Interrupts | `disable_interrupts`, `enable_interrupts`, `deinit_peripherals` |
| OTP / eFuse | `otp_read`, `otp_write` |
| RNG | `rng_get` |
| Debug interface | `debug_lock`, `debug_status` |
| Anti-rollback counter | `monotonic_read`, `monotonic_increment` |
| Bootloader self-protection | `flash_protect_bootloader`, `flash_protect_status`, `flash_unprotect_bootloader` |
| Crypto acceleration | `hw_sha256`, `hw_aes_decrypt` (nothing in the tree calls either; SHA-256 and AES run in software) |

The ops from `otp_read` onward are documented as nullable ("not supported by
this board"). Consequences of leaving them out:

- No `rng_get`: `core/recovery.c` refuses to issue a recovery
  authentication challenge and NACKs. No port implements `rng_get` today.
- No `otp_read`: `core/keystore.c` falls back to the compiled-in key
  (`EBLDR_PRODUCTION_KEY`, or the RFC 8032 test key).
- No `monotonic_read`: `eos_rollback_verify()` fails closed unless the build
  sets `EBLDR_ALLOW_NO_ROLLBACK_COUNTER` (Debug only on a real board).
- No `flash_unprotect_bootloader` or no `board_id`: bootloader replacement is
  refused.
- No `jump`: `eos_hal_jump()` returns `EOS_ERR_NOT_SUPPORTED`, and
  `eos_hal_has_jump()` lets callers fail before tearing the machine down.

## Linker scripts

When cross-compiling, `CMakeLists.txt` looks for
`boards/<name>/<name>_stage0.ld` and `boards/<name>/<name>_stage1.ld`:

| Script | Target | Sources | Output |
|---|---|---|---|
| `<name>_stage0.ld` | `ebldr_stage0` | `stage0/reset_entry.c` (or `boards/cortex_r5/r5_stage0_startup.S` on `cortex_r5`), `stage0/hw_init_minimal.c`, `stage0/watchdog.c`, `stage0/recovery_entry.c`, `stage0/jump_stage1.c`, `stage0/bootloader_replace.c`, `stage0/libc_min.c`, and the generated `stage1_hash.c` | `ebldr_stage0.elf`, `ebldr_stage0.bin`, `ebldr_stage0.map` |
| `<name>_stage1.ld` | `eboot_firmware` | `stage1/main.c`, `stage1/reset_entry.c` | `eboot_firmware.elf`, `eboot_firmware.bin` |

Both are linked with `-T<script> -nostartfiles`. With
`EBLDR_VERIFY_STAGE1=ON`, `tools/embed_stage1_hash.py` hashes
`eboot_firmware.bin` into `stage1_hash.c`, which defines the expected stage-1
hash and size that `stage0/jump_stage1.c` checks before jumping.

What a script must provide, from the startup code that uses it:

- An `.isr_vector` output section kept with `KEEP` (Cortex-M startup in
  `stage0/reset_entry.c` and `stage1/reset_entry.c`; the R5 startup uses
  `.vectors`).
- `_estack`, `_sidata`, `_sdata`, `_edata`, `_sbss`, `_ebss` for the `.data`
  copy and `.bss` zeroing.
- `ENTRY(Reset_Handler)` in the stage-1 script.

`stm32f4_stage1.ld` has both. `cortex_r5_stage1.ld` has neither an
`ENTRY` nor a kept vector section.
- Flash origins that match the port header: on `stm32f4`, stage-0 is
  `FLASH ORIGIN = 0x08000000, LENGTH = 16K` and stage-1 is
  `ORIGIN = 0x08004000, LENGTH = 48K`, the same as `STM32F4_STAGE0_*` and
  `STM32F4_STAGE1_*` in `board_stm32f4.h`.

## Reference port: stm32f4

`boards/stm32f4/` (STM32F407, 1 MB flash, 128 KB SRAM) is the port with the
most ops implemented; `.github/workflows/build.yml` and
`.github/workflows/ci.yml` cross-compile it. It is the only port that
implements `otp_read`/`otp_write`, `debug_lock`/`debug_status`,
`monotonic_read`/`monotonic_increment` and the three bootloader-protection
ops.

Memory map (`board_stm32f4.h`):

| Region | Address | Size |
|---|---|---|
| Stage-0 | `0x08000000` | 16 KB |
| Stage-1 | `0x08004000` | 48 KB |
| Boot log | `0x08010000` | 64 KB |
| Slot A | `0x08020000` | 256 KB |
| Slot B | `0x08060000` | 256 KB |
| Recovery | `0x080A0000` | 128 KB |
| Boot control | `0x080C0000` | 128 KB |
| Boot control backup | `0x080E0000` | 128 KB |

Other details: `bootloader_addr`/`bootloader_size` cover stage-0 + stage-1,
`board_id` is `"stm32f4"`, `bootloader_protect_needs_reset` is `true` (option
bytes reload on reset), the recovery UART is USART2 (PA2/PA3), the recovery
pin is PC13, and the monotonic counter is a field of OTP bits at
`STM32F4_OTP_COUNTER_OFFSET`. `board_early_init()` sets flash latency for the
16 MHz HSI, enables the GPIOA/GPIOC clocks and starts a 1 ms SysTick.
`configs/example_boot.yaml` describes the same layout.

## Porting checklist

1. Create `boards/<name>/board_<name>.h` with the memory map constants.
2. Create `boards/<name>/board_<name>.c` with a `static const eos_board_ops_t`
   table and the functions it names. Leave an op `NULL` rather than adding a
   stub that reports success.
3. To link stage-0, define `board_get_ops()` and `board_early_init()`.
4. Add an `elseif(EBLDR_BOARD STREQUAL "<name>")` branch calling
   `eboot_add_board()` to the dispatch chain in `CMakeLists.txt`, and add the
   name to the `EBLDR_BOARD` help string.
5. Optionally add `<name>_stage0.ld` and `<name>_stage1.ld` (see
   [Linker scripts](#linker-scripts)); add a startup file if the core is not
   Cortex-M shaped, as `cortex_r5` does.
6. Optionally add a `boards:` entry to `configs/flash_tools.yaml` for
   `tools/eflash.py`.
7. Regenerate the ops status files and commit them:
   `python tools/board_ops_status.py` (`--check` to test).
8. Check the memory map: `python tools/board_memory_map.py --check`.
9. Run `pytest tests/unit/test_cmake_board_dispatch.py
   tests/unit/test_board_ops_status.py tests/unit/test_board_memory_map.py`.

The same steps, in shorter form, are in `CONTRIBUTING.md` under "Adding a New
Board Port".
