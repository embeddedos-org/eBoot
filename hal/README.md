# hal/

The hardware abstraction layer. Core and stage code reach the board mainly
through `eos_hal_*` wrappers, and the wrappers dispatch to a table of
function pointers that the board port provides. Some core modules also
access registers directly (for example `core/mpu_boot.c`,
`core/debug_lock.c`, `core/runtime_services.c`).

| File | Role |
|------|------|
| `include/eos_hal.h` | `eos_board_ops_t`, the wrapper prototypes, slot helpers, `eos_platform_t` |
| `hal/hal_core.c` | Holds the registered ops table, implements every wrapper, enforces the bootloader-region allow-list, gates the privileged stage-1 write path |
| `include/eos_board_registry.h` | `eos_board_info_t`, registry API, `EBOOT_REGISTER_BOARD()` |
| `hal/board_registry.c` | Fixed-size table of registered boards; lookup by name or detection |

Both `.c` files build into the `eboot_hal` static library (`CMakeLists.txt`),
which `eboot_core` and every board library link.

## Registration and lookup

```c
void eos_hal_init(const eos_board_ops_t *ops);   /* store ops; no copy is made */
const eos_board_ops_t *eos_hal_get_ops(void);    /* NULL until eos_hal_init() */
```

`hal/hal_core.c` keeps one file-scope pointer, `g_ops`. `eos_hal_init()`
stores the pointer it is given; it does not validate or copy the table, so
the table must stay valid for as long as the HAL is used (in practice a
`static const` in the board file). Calling it again replaces the board.

In stage-0, `ebldr_hw_init_minimal()` (`stage0/hw_init_minimal.c`) calls the
board's `board_get_ops()` and passes the result to `eos_hal_init()` before
anything else, then calls `board_early_init()`. Both functions are provided
by the board port (for example `boards/stm32f4/board_stm32f4.c`). Outside
the tests and `poc/`, the only other callers of `eos_hal_init()` are
`eos_board_activate()` and `eos_board_activate_auto()` in
`hal/board_registry.c`, which nothing on the boot path calls.

### Board registry

The registry is an optional layer for binaries that carry more than one
board port and pick one at run time.

| Function | Behavior | Returns |
|----------|----------|---------|
| `eos_board_register(info)` | Append `info` to the table | `EOS_OK`; `EOS_ERR_INVALID` if `info`, `info->name` or `info->get_ops` is NULL, or the name is already registered; `EOS_ERR_FULL` past `EOS_MAX_BOARDS` (16) |
| `eos_board_find(name)` | Exact `strcmp` match | The entry, or NULL |
| `eos_board_detect()` | First board whose `detect()` returns true | That entry; if none matches, the first registered board; NULL only when the table is empty |
| `eos_board_count()` | | Number of registered boards |
| `eos_board_get(index)` | | Entry at `index`, or NULL if out of range |
| `eos_board_activate(name)` | `eos_board_find()`, then `eos_hal_init(info->get_ops())` | `EOS_OK`; `EOS_ERR_NO_IMAGE` if the name is unknown; `EOS_ERR_GENERIC` if `get_ops()` returns NULL |
| `eos_board_activate_auto()` | `eos_board_detect()`, then `eos_hal_init()` | Same codes as `eos_board_activate()` |

The registry stores the pointer, not a copy, so `info` must stay valid.

`EBOOT_REGISTER_BOARD(name_str, plat, id, ops_fn, detect_fn)` defines a
static `eos_board_info_t` and, under GCC or Clang, a `constructor` function
that calls `eos_board_register()` before `main()`. With other compilers the
macro only defines the struct and the board must be registered by hand.
`detect_fn` may be NULL. In the tree, `boards/qemu_arm64` and
`boards/stm32mp1` use the macro; the stage-0 boot path does not use the
registry.

## The ops struct

`eos_board_ops_t` has three parts: a memory map, board properties, and
function pointers. Every pointer may be NULL; what happens then is listed in
[Error handling](#error-handling).

### Memory map and board properties

| Field | Meaning |
|-------|---------|
| `flash_base` | Base address of flash. With `app_vector_offset` it gives the stage-1 address |
| `flash_size` | Reported in the recovery `INFO` reply only. Nothing in `hal/` or `core/` bounds a region by it. 0 on ports whose storage is not one memory-mapped range |
| `slot_a_addr`, `slot_a_size`, `slot_b_addr`, `slot_b_size` | Application slots. `eos_hal_slot_addr()` / `eos_hal_slot_size()` return these |
| `recovery_addr`, `recovery_size` | Recovery slot (`EOS_SLOT_RECOVERY`), also the staging slot for a stage-1 replacement |
| `bootctl_addr`, `bootctl_backup_addr` | Primary and backup boot control block |
| `log_addr` | Boot log ring buffer |
| `app_vector_offset` | Offset of stage-1 from `flash_base`. Stage-0 jumps to `flash_base + app_vector_offset` |
| `bootloader_addr`, `bootloader_size` | Bootloader region (stage-0 and stage-1). `bootloader_size == 0` means "not declared": no allow-list, no write protection |
| `board_id` | String for the stage-1 replacement target check (`"<board_id>:stage-1"`). NULL refuses every replacement on the board |
| `bootloader_protect_needs_reset` | True when protection changes take effect only after a reset (STM32F4 option bytes) |

### Function pointers

| Group | Ops | Wrappers |
|-------|-----|----------|
| Flash | `flash_read`, `flash_write`, `flash_erase` | `eos_hal_flash_read/write/erase` |
| Watchdog | `watchdog_init`, `watchdog_feed` | `eos_hal_watchdog_init/feed` |
| Reset | `get_reset_reason`, `system_reset` | `eos_hal_get_reset_reason`, `eos_hal_system_reset` |
| Recovery pin | `recovery_pin_asserted` | `eos_hal_recovery_pin_asserted` |
| Handoff | `jump` | `eos_hal_has_jump`, `eos_hal_jump` |
| UART | `uart_init`, `uart_send`, `uart_recv` | `eos_hal_uart_init/send/recv` |
| Timing | `get_tick_ms` | `eos_hal_get_tick_ms` |
| Interrupts | `disable_interrupts`, `enable_interrupts`, `deinit_peripherals` | `eos_hal_disable_interrupts`, `eos_hal_enable_interrupts`, `eos_hal_deinit_peripherals` |
| OTP | `otp_read`, `otp_write` | `eos_hal_otp_read/write` |
| RNG | `rng_get` | `eos_hal_rng_get` |
| Debug | `debug_lock`, `debug_status` | `eos_hal_debug_lock/status` |
| Anti-rollback | `monotonic_read`, `monotonic_increment` | `eos_hal_monotonic_read/increment` |
| Self-protection | `flash_protect_bootloader`, `flash_protect_status`, `flash_unprotect_bootloader` | `eos_hal_flash_protect_bootloader/status`, `eos_hal_flash_unprotect_bootloader` |
| Crypto | `hw_sha256` | No wrapper and no caller: the header says software is the fallback when NULL, but `core/crypto_boot.c` always uses its software SHA-256 |
| Reserved | `hw_aes_decrypt` | No caller. The header explains why its signature cannot express streaming AES-GCM; do not add one |

`eos_hal.h` also defines compatibility macros (`eos_hal_uart_write`,
`eos_hal_uart_read`, `eos_hal_disable_irqs`, `eos_hal_enable_irqs`) and an
inline `eos_hal_set_msp()` that sets the stack pointer on Arm and RISC-V and
does nothing elsewhere.

## What a board must provide

A board port supplies `board_get_ops()` and `board_early_init()` for
stage-0, plus the `eos_board_ops_t` table. What the boot path needs from the
table:

| Needed for | Ops and fields |
|------------|----------------|
| Any boot | `flash_read`, `flash_write`, `flash_erase`; `bootctl_addr`, `bootctl_backup_addr`, `log_addr`; slot addresses and sizes; `flash_base`, `app_vector_offset`; `jump` |
| A watchdog-backed rollback | `watchdog_init`, `watchdog_feed`, `get_reset_reason`, `system_reset` |
| Recovery mode | `uart_init`, `uart_send`, `uart_recv`, `get_tick_ms`; `rng_get` and `otp_read` for authentication (recovery commands other than `PING`, `INFO`, `AUTH` and `RESET` need it) |
| Anti-rollback | `monotonic_read`, `monotonic_increment`. Without them `eos_rollback_verify()` refuses every image unless the build defines `EBLDR_ALLOW_NO_ROLLBACK_COUNTER` |
| A provisioned trust anchor | `otp_read`. Without it `core/keystore.c` uses the compiled-in key (`EBLDR_PRODUCTION_KEY`, else the RFC 8032 development key) |
| Bootloader write protection | `bootloader_addr`, `bootloader_size`, `flash_protect_bootloader`, `flash_protect_status` |
| Stage-1 replacement | The above plus `board_id`, `flash_unprotect_bootloader`, `bootloader_protect_needs_reset` |
| Clean handoff | `disable_interrupts`, `deinit_peripherals` |

If a board declares a bootloader region (`bootloader_size != 0`) but has no
`flash_protect_bootloader`, `eos_bootloader_protect_apply()` returns
`EOS_ERR_NOT_SUPPORTED`. With the default `EBLDR_BOOTLOADER_PROTECT_POLICY`, stage-0 then halts in every build except a Debug
build of a real board (`EBLDR_DEBUG_BUILD`). Which ops each port implements
is tabulated in [`docs/board-ops-status.md`](../docs/board-ops-status.md).

## Bootloader-region allow-list

When `bootloader_size != 0`, `eos_hal_flash_write()` and
`eos_hal_flash_erase()` refuse with `EOS_ERR_WRITE_PROTECTED`, before
calling the board, any range that intersects
`[bootloader_addr, bootloader_addr + bootloader_size)`. The check is done in
64-bit arithmetic. A range that wraps past 2^32 is also checked from address
0, and a length of 2^32 or more always hits. Reads are not restricted. A
board that declares no region gets no check.

The only way past the allow-list is the privileged pair
`eos_hal_flash_write_bootloader()` / `eos_hal_flash_erase_bootloader()`. They
are used by the stage-0 replacement executor and are gated in this order:

1. The board op exists, else `EOS_ERR_GENERIC`.
2. A RAM token minted by `eos_hal_bootloader_token_mint()` is present, else
   `EOS_ERR_WRITE_PROTECTED`. The mint and clear functions are declared only
   in `stage0/bootloader_replace.h`; the token lives in `.bss`, so a reset
   clears it.
3. The range lies wholly inside the stage-1 part of the bootloader region,
   `[flash_base + app_vector_offset, bootloader_addr + bootloader_size)`,
   else `EOS_ERR_INVALID`. Stage-0 is never writable through this path. If
   the derived stage-1 base is not strictly inside the declared region,
   every range is refused.

## Error handling

The wrappers never dereference a NULL table or a NULL op. What they do
instead:

| Wrapper | No board registered, or op is NULL |
|---------|------------------------------------|
| `eos_hal_flash_read/write/erase` | `EOS_ERR_GENERIC` |
| `eos_hal_uart_init/send/recv` | `EOS_ERR_GENERIC` |
| `eos_hal_flash_write_bootloader/erase_bootloader` | `EOS_ERR_GENERIC` |
| `eos_hal_jump` | `EOS_ERR_NOT_SUPPORTED`; `eos_hal_has_jump()` returns false |
| `eos_hal_otp_read/write`, `eos_hal_rng_get`, `eos_hal_debug_lock/status`, `eos_hal_monotonic_read/increment`, `eos_hal_flash_protect_bootloader/status`, `eos_hal_flash_unprotect_bootloader` | `EOS_ERR_NOT_SUPPORTED` (`eos_hal_flash_protect_status` returns `EOS_ERR_INVALID` first if `status` is NULL) |
| `eos_hal_watchdog_init/feed`, `eos_hal_disable_interrupts`, `eos_hal_enable_interrupts`, `eos_hal_deinit_peripherals` | Do nothing |
| `eos_hal_get_reset_reason` | `EOS_RESET_UNKNOWN` |
| `eos_hal_recovery_pin_asserted` | `false` |
| `eos_hal_get_tick_ms` | `0` |
| `eos_hal_system_reset` | Halts in a `while (1)` loop. It also loops if the board op returns |
| `eos_hal_slot_addr/size` | `0` for no board or a slot other than A, B or recovery |

When the op exists, the wrapper returns whatever the op returns; the HAL does
not translate board error codes. `eos_hal_jump()` returns `EOS_OK` if the
board's `jump` op returns, which happens only on host and simulator builds.

Callers that tear the machine down before a jump (`stage1/jump_app.c`,
`core/rtos_boot.c`) call `eos_hal_has_jump()` first, so a board without a
`jump` op fails before interrupts are disabled and peripherals deinitialized.

## Limitations

- One board is active per image: `g_ops` is a single global, and nothing
  locks it.
- On the boot path, `eos_hal_init()` is called only from stage-0. Stage-1
  is a separately linked image with its own, zero-initialized `g_ops`, and
  no stage-1 source calls `eos_hal_init()` or the registry.
- The UART API has no port argument; the board picks the UART.
- `get_tick_ms` returning a constant (or being NULL) makes any busy-wait on
  it unbounded, including the recovery authentication back-off in
  `core/recovery.c`.
