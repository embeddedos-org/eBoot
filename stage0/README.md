# Stage 0

Stage 0 is the first eBoot code that runs after a hardware reset. It brings
the core to a known state, applies the board's debug lock and bootloader write
protection, decides whether to enter recovery, runs a pending stage-1
replacement if one is recorded, checks stage 1 against a build-time SHA-256,
and jumps to stage 1. It holds no boot policy: A/B slot selection is stage 1's
job.

Stage 0 is linked as its own image, `ebldr_stage0.elf` / `ebldr_stage0.bin`.
It is built only for a cross-compiled board that has a
`boards/<board>/<board>_stage0.ld` linker script. On `origin/master` two
boards have one: `stm32f4` and `cortex_r5`. Host builds (`EBLDR_BOARD=none`)
do not build stage 0; the unit tests compile individual stage-0 files
directly.

## Files

| File | What it does |
|------|--------------|
| `reset_entry.c` | Cortex-M reset entry and vector table. |
| `hw_init_minimal.c` | Registers the board HAL, runs board early init, debug lock, bootloader write protection. |
| `watchdog.c` | Starts and feeds the watchdog through the HAL. |
| `recovery_entry.c` | Decides whether this boot must enter recovery. |
| `jump_stage1.c` | `ebldr_stage0_main()`: the stage-0 sequence, the stage-1 hash check and the jump. |
| `bootloader_replace.c` / `bootloader_replace.h` | The stage-0 side of a stage-1 replacement (ADR-022). |
| `libc_min.c` | Byte-loop `memcpy` and `memset`, linked into stage 0 only. |

### `reset_entry.c`

- `Reset_Handler()` copies `.data` from flash (`_sidata`) to RAM
  (`_sdata`..`_edata`), zeroes `.bss` (`_sbss`..`_ebss`), then fills the free
  RAM from `_ebss` up to 16 words below the current frame with `0xDEADBEEF`
  for post-mortem stack-depth analysis. It then calls
  `ebldr_hw_init_minimal()` and `ebldr_stage0_main()`, and spins if the
  latter returns.
- `stage0_vector_table[]` is placed in `.isr_vector`. It holds the initial
  stack pointer (`_estack`), `Reset_Handler`, and the system exception
  vectors through SysTick (entry 15). SysTick is included because the
  `stm32f4` `board_early_init()` enables the SysTick interrupt.
- Every exception handler (`NMI_Handler`, `HardFault_Handler`, ...,
  `SysTick_Handler`) is a weak alias of `default_handler()`, which spins
  forever. A board can override any of them.

The file is Cortex-M specific. The `cortex_r5` build uses
`boards/cortex_r5/r5_stage0_startup.S` in its place (selected in
`CMakeLists.txt`), which branches to the same two functions.

### `hw_init_minimal.c`

`ebldr_hw_init_minimal()`:

1. Gets the board operations from `board_get_ops()` and registers them with
   `eos_hal_init()`.
2. Calls `board_early_init()` (clocks, flash latency; board-specific).
3. Unless `EBLDR_DEBUG_BUILD` is defined, calls `ops->debug_lock()` if the
   board provides it.
4. Unless `EBLDR_DEBUG_BUILD` is defined, and only when the board declares a
   bootloader region (`ops->bootloader_size != 0`), calls
   `eos_bootloader_protect_apply()`. Any result other than `EOS_OK` halts the
   core in a loop: the board does not boot believing itself protected when it
   is not. The protection takes effect at the next reset.
5. Reads `ops->debug_status()` if present. The value is currently discarded.

`EBLDR_DEBUG_BUILD` is defined by `CMakeLists.txt` only for a
cross-compiled board build with `CMAKE_BUILD_TYPE=Debug`, so a Debug build of
a real board does not lock debug or program write protection.

### `watchdog.c`

`ebldr_watchdog_init()` calls `eos_hal_watchdog_init(EBLDR_WATCHDOG_TIMEOUT_MS)`
with `EBLDR_WATCHDOG_TIMEOUT_MS` = 8000. `ebldr_watchdog_feed()` calls
`eos_hal_watchdog_feed()`. Both are no-ops on a board whose ops table has no
watchdog functions.

### `recovery_entry.c`

`ebldr_recovery_triggered(bctl)` returns `true` when any of these holds:

- `eos_hal_recovery_pin_asserted()` (the board's recovery pin; `false` if the
  board has no `recovery_pin_asserted` op),
- `EOS_FLAG_FORCE_RECOVERY` is set in `bctl->flags`,
- `EOS_FLAG_FACTORY_RESET` is set in `bctl->flags`.

Exhausted boot attempts are deliberately **not** a trigger here: that is the
condition on which stage 1's `eos_boot_policy_select()` rolls back to the
other slot, and stage 1 enters recovery itself when no slot is bootable.

### `jump_stage1.c`

Defines `ebldr_stage0_main()`, described in [Boot sequence](#boot-sequence)
below.

### `bootloader_replace.c` and `bootloader_replace.h`

`eblr_bootloader_replace_execute(bctl)` runs a stage-1 replacement that
stage 1 recorded in `bctl->replace_intent`. If the intent magic is not
`EOS_BTLDR_REPLACE_MAGIC` it returns `EBLR_REPLACE_PROCEED` at once.
Otherwise it re-verifies the staged image in the recovery slot with
`eos_bootloader_replace_verify_image()`, cross-checks it against the intent
record, and drives the `EOS_BTLDR_REPLACE_PENDING` -> `EOS_BTLDR_REPLACE_COPYING`
transaction: lift write protection, erase the stage-1 sectors, copy the staged
payload, re-hash the written bytes, re-apply protection, clear the record and
reset.

Return values:

| Value | Meaning | What `ebldr_stage0_main()` does |
|-------|---------|---------------------------------|
| `EBLR_REPLACE_PROCEED` (0) | Nothing to do, refused, or already finished | Continues to the stage-1 check |
| `EBLR_REPLACE_RESET_PENDING` (1) | The transaction advanced and a reset was requested | Returns without jumping |
| `EOS_ERR_NO_IMAGE` | Record is `COPYING` and the staged image no longer verifies, so stage 1 may be partial | Enters recovery |
| any other negative `EOS_ERR_*` | Write-protection lift, copy, re-hash of the written bytes, or re-apply failed (also `EOS_ERR_GENERIC` with no HAL ops) | Halts in a loop |

Refusals append `EOS_LOG_BOOT_FAIL` with detail `EBLDR_FAIL_BTLDR_REPLACE`.
The header is stage-0 local: stage 1 and applications cannot include it. It
also declares `eos_hal_bootloader_token_mint()` and
`eos_hal_bootloader_token_clear()`, the one-shot RAM token that gates the
privileged HAL erase/write entries (defined in `hal/hal_core.c`). The request
side is the public API in `include/eos_bootloader_replace.h`.

The full design is in
[docs/design/bootloader-replacement-entry.md](../docs/design/bootloader-replacement-entry.md)
and
[ADR-022](../docs/adr/ADR-022-bootloader-replacement-entry-point.md).

### `libc_min.c`

Byte-at-a-time `memcpy()` and `memset()`. The `eboot_core` code that stage 0
links calls both; defining them in one of stage 0's own objects keeps the
linker from pulling in newlib's speed-tuned versions, which the file records
as 308 and 162 bytes against 28 and 16 (arm-none-eabi-gcc 13.2.1,
newlib 4.4.0). Each function carries an attribute that stops the compiler
from turning its loop back into a call to itself, and the whole stage-0
target is built with `-fno-tree-loop-distribute-patterns`. Stage 1 keeps the
C library's versions.

## Boot sequence

```text
reset
 └─ Reset_Handler                       (reset_entry.c, or r5_stage0_startup.S)
     ├─ copy .data, zero .bss, poison free RAM (poisoning: reset_entry.c only)
     ├─ ebldr_hw_init_minimal()         (hw_init_minimal.c)
     │    HAL init, board_early_init, debug lock, write protection
     └─ ebldr_stage0_main()             (jump_stage1.c)
          1. ebldr_watchdog_init(), ebldr_watchdog_feed()
          2. eos_bootctl_load(&bctl)        defaults if both copies are corrupt
          3. eos_boot_log_init(bctl.log_head)
          4. bctl.last_reset_reason = eos_hal_get_reset_reason()
             log EOS_LOG_BOOT_START
          5. ebldr_recovery_triggered()?  -> eos_recovery_enter(), return
          6. ebldr_watchdog_feed()
          7. eblr_bootloader_replace_execute()
                RESET_PENDING -> return
                EOS_ERR_NO_IMAGE -> eos_recovery_enter(), return
                other error -> halt
          8. if the board has ops->jump:
                stage1_addr = ops->flash_base + ops->app_vector_offset
                [EBLDR_VERIFY_STAGE1] hash check (below); log EOS_LOG_IMAGE_VALID
                bctl.log_head = eos_boot_log_get_head(); eos_bootctl_save()
                eos_hal_disable_interrupts(), eos_hal_deinit_peripherals()
                ops->jump(stage1_addr)
          9. eos_recovery_enter()           only reached if there is no jump op
                                            or the jump returns
```

Notes:

- The return value of `eos_bootctl_load()` is ignored; the control block
  holds defaults when both copies are corrupt.
- `eos_boot_log_append()` is a no-op until `eos_boot_log_init()` runs, so the
  log is opened before the first entry.
- Before the jump, stage 0 saves the control block so the persisted log head
  is past stage 0's entries; stage 1 re-opens the log from that head. A failed
  save does not stop the jump.
- Stage 1 is expected immediately after stage 0 in flash. On `stm32f4` stage
  0 is `0x08000000`, 16 KiB, and stage 1 is `0x08004000`, 48 KiB
  (`boards/stm32f4/stm32f4_stage0.ld`, `boards/stm32f4/stm32f4_stage1.ld`).

## Stage-1 hash check

With `EBLDR_VERIFY_STAGE1` defined (CMake option `EBLDR_VERIFY_STAGE1`,
default `ON`), `ebldr_stage0_main()` checks stage 1 before the jump against
two constants that the build generates:

```c
extern const uint8_t  stage1_expected_hash[32];
extern const uint32_t stage1_expected_size;
```

The check:

1. If `stage1_expected_size` is 0, log `EOS_LOG_BOOT_FAIL` with
   `EBLDR_FAIL_STAGE1_NO_IMAGE` (`0xBAD3`) and enter recovery.
2. Read `stage1_expected_size` bytes from `stage1_addr` in 256-byte chunks
   with `eos_hal_flash_read()` and feed them to SHA-256. A failed read logs
   `EBLDR_FAIL_STAGE1_READ` (`0xBAD2`) and enters recovery.
3. Compare the digest with `stage1_expected_hash` twice, forward and in
   reverse, into two `volatile` flags (a fault-injection hardening measure).
   A mismatch in either logs `EBLDR_FAIL_STAGE1_HASH` (`0xBAD1`) and enters
   recovery.
4. On a match, log `EOS_LOG_IMAGE_VALID`.

In each failure case `ebldr_stage0_main()` returns after
`eos_recovery_enter()`; it never falls through to the jump.

### `tools/embed_stage1_hash.py`

The constants come from
[tools/embed_stage1_hash.py](../tools/embed_stage1_hash.py), which reads the
stage-1 binary and writes a C file defining `stage1_expected_hash` and
`stage1_expected_size` with external linkage.

```sh
python tools/embed_stage1_hash.py --input eboot_firmware.bin --output stage1_hash.c
```

| Flag | Meaning |
|------|---------|
| `--input` | Stage-1 binary (required). |
| `--output` | C source to write (required). Parent directories are created. |
| `--min-size` | Smallest image accepted, in bytes (default 4096). |

The script exits 1 if the input is missing, empty, or smaller than
`--min-size`, so the build cannot embed the hash of an image that was not
produced.

In a cross-compiled board build, `CMakeLists.txt` runs the script after
`eboot_firmware` (stage 1) is linked and converted to
`eboot_firmware.bin`, writes `${CMAKE_CURRENT_BINARY_DIR}/stage1_hash.c`, and adds it
to `ebldr_stage0`. If `EBLDR_VERIFY_STAGE1` is `ON` and the board has no
stage-1 linker script, configuration fails with a message that says to set
`-DEBLDR_VERIFY_STAGE1=OFF`. With the option `OFF`, stage 0 jumps to stage 1
without checking it.

## Size budget

On `stm32f4` stage 0 links into a 16 KiB flash region
(`boards/stm32f4/stm32f4_stage0.ld`, `LENGTH = 16K`) and has very little
headroom. [tools/check_stage0_size.py](../tools/check_stage0_size.py) gates
it:

```sh
python3 tools/check_stage0_size.py --elf build-arm/ebldr_stage0.elf --min-free 16
```

- Flash use is `text + data` from `arm-none-eabi-size` (`--size` selects
  another tool); the budget is
  `--budget` (default 16384) and the minimum spare is `--min-free`
  (default 16).
- Exit status: 0 when the image fits with at least `--min-free` bytes spare;
  1 when it is under the minimum or over the budget; 2 on a usage or tool
  error. On success it also lists the `--top` (default 10) largest symbols
  using `--nm` (default `arm-none-eabi-nm`).
- `--explain-overflow BUILD_LOG` reads a build log instead of an ELF. If the
  log contains the linker's `region ... overflowed by N bytes` error, it
  prints the budget and how many bytes must come out. It always exits 0: the
  failed build is what fails the job.

The Cross-compile STM32F4 job in `.github/workflows/build.yml` runs the gate
after the build and runs `--explain-overflow` as an `if: failure()` step. The
stage-0 link also writes `ebldr_stage0.map`. The script's docstring states the
policy: do not lower `--min-free` to make a change fit.

The size pressure explains several choices in the stage-0 code: `libc_min.c`,
the `-fno-tree-loop-distribute-patterns` flag, and the constant-time loop in
`bootloader_replace.c` used in place of `memcmp`, which is otherwise
unreferenced in stage 0.

## Limitations

- The stage-1 check is a SHA-256 against a hash fixed at build time, not a
  signature check. A stage 1 installed by a replacement (ADR-022) does not
  match the hash embedded in an existing stage 0, so with
  `EBLDR_VERIFY_STAGE1` on, stage 0 would refuse it. The design note records
  this as a prerequisite for field replacement; see
  [docs/design/bootloader-replacement-entry.md](../docs/design/bootloader-replacement-entry.md).
- `reset_entry.c` and its vector table are Cortex-M only.
- `ebldr_hw_init_minimal()` reads `debug_status` but does not record it.
- All fault handlers spin; there is no fault logging in stage 0.
