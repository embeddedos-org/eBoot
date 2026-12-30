# Firmware Services API

Reference for the runtime services that eBoot exposes to application
firmware and operating systems:

- **Firmware services** (`include/eos_fwsvc.h`, `core/fw_services.c`):
  boot status, upgrade requests, image confirmation, recovery and factory
  reset requests, boot log access.
- **Runtime services** (`include/eos_runtime_svc.h`,
  `core/runtime_services.c`): a small in-RAM variable store, system reset,
  uptime and a next-boot preference.

## How the services are reached

There is no call gate, service table or system call into the bootloader.
Both modules are ordinary C functions in the `eboot_core` static library. An
application that uses them links `eboot_core` (and `eboot_hal`) into its own
image, and the functions run inside the application.

The firmware services work on the bootloader's persistent state directly:
they read and write the boot control block (`eos_bootctl_t`,
`include/eos_bootctl.h`) and read the boot log through the HAL. So the
application must register a board HAL first:

```c
#include "eos_hal.h"
#include "eos_fwsvc.h"

extern const eos_board_ops_t *board_get_ops(void);   /* from the board port */

void app_init(void)
{
    eos_hal_init(board_get_ops());
    /* eos_fw_* calls are usable from here on */
}
```

Without a registered HAL, `eos_bootctl_load()` returns `EOS_ERR_GENERIC`,
and every `eos_fw_*` function that loads state returns that error.
`eos_fw_read_boot_log()` returns `EOS_ERR_GENERIC` too, and the two `bool` /
count queries return `false` / `0`.

The runtime services need no HAL. Their state lives only in the
application's RAM.

## Firmware services

### State caching

`core/fw_services.c` keeps one RAM copy of the boot control block. The first
`eos_fw_*` call that needs it loads it with `eos_bootctl_load()`; later
calls reuse the copy and never re-read flash. Calls that change state modify
the copy and write it back with `eos_bootctl_save()`.

- If both flash copies are corrupt, `eos_bootctl_load()` fills the copy with
  defaults and returns `EOS_ERR_CRC`. The services treat that as loaded, so
  queries report the defaults, and the next state-changing call saves those
  defaults (plus its own change) to flash.
- Changes made to the boot control block by anything else after the first
  load (for example by another task through `eos_bootctl_*`) are not seen,
  and are overwritten by the next save.
- There is no locking. Calls from more than one thread or interrupt context
  must be serialized by the caller.

### Status structure

```c
typedef struct {
    eos_slot_t active;            /* active_slot */
    eos_slot_t confirmed;         /* confirmed_slot */
    eos_slot_t pending;           /* pending_slot */
    uint32_t   active_version;    /* img_a_version if active is A, else img_b_version */
    uint32_t   previous_version;  /* version recorded for the other slot */
    uint32_t   boot_count;        /* total boots since defaults */
    uint32_t   reset_reason;      /* eos_reset_reason_t of the last reset */
    uint32_t   security_flags;    /* always 0 */
    uint32_t   boot_attempts;     /* attempts since the last confirm */
    uint32_t   max_attempts;      /* rollback threshold, default 3 */
} eos_fw_status_t;
```

The image versions come from the boot control block. Stage-1 records them
when it scans the slots (`stage1/boot_scan.c`) and saves them before it
jumps. A slot that failed verification is recorded as version 0.

### Functions

| Function | Returns |
|----------|---------|
| `int eos_fw_get_status(eos_fw_status_t *out)` | Status code |
| `int eos_fw_request_upgrade(eos_slot_t slot, eos_upgrade_mode_t mode)` | Status code |
| `int eos_fw_confirm_running_image(void)` | Status code |
| `int eos_fw_request_recovery(void)` | Status code |
| `int eos_fw_factory_reset(void)` | Status code |
| `int eos_fw_read_boot_log(void *buf, size_t len)` | Status code (see below) |
| `int eos_fw_get_slot_version(eos_slot_t slot, uint32_t *version)` | Status code |
| `bool eos_fw_is_test_boot(void)` | Flag |
| `uint32_t eos_fw_remaining_attempts(void)` | Count |

None of the functions resets the device. A requested change takes effect
when the application resets it (for example with `eos_hal_system_reset()`).

#### `eos_fw_get_status`

Copies the cached boot state into `*out`.

| Return | When |
|--------|------|
| `EOS_OK` | `*out` filled |
| `EOS_ERR_INVALID` | `out` is NULL |
| `EOS_ERR_GENERIC` | No HAL registered |

#### `eos_fw_request_upgrade`

Asks stage-1 to boot `slot` on the next boot. `slot` must be `EOS_SLOT_A`
or `EOS_SLOT_B` and must not be the active slot.

- `EOS_UPGRADE_TEST`: sets `pending_slot = slot` and sets
  `EOS_FLAG_UPGRADE_PENDING` and `EOS_FLAG_TEST_BOOT`. On the next boot
  stage-1 makes the pending slot active if its image verifies, and the image
  then has until `boot_attempts` reaches `max_attempts` to call
  `eos_fw_confirm_running_image()` before stage-1 rolls back to the other
  slot. This function does not reset `boot_attempts`, so the test image gets
  the full `max_attempts` boots only if the count was 0 when the request was
  made (for example because the running image confirmed on this boot). If the
  pending image does not verify, stage-1 clears `pending_slot` and
  `EOS_FLAG_UPGRADE_PENDING` (not `EOS_FLAG_TEST_BOOT`) and boots the active
  slot.
- `EOS_UPGRADE_PERMANENT` (and any other `mode` value): sets
  `active_slot = confirmed_slot = slot`, clears `pending_slot`, sets
  `EOS_FLAG_CONFIRMED`, clears `EOS_FLAG_TEST_BOOT` and
  `EOS_FLAG_UPGRADE_PENDING`, and sets `boot_attempts = 0`. If that image
  does not verify at the next boot, stage-1 falls back to the other slot.

The function does not read or verify the image in `slot`. Stage-1 verifies
it at boot (header, slot bounds, integrity, signature, anti-rollback
counter). Write the image first, for example with the streamed installer in
`include/eos_fw_update.h`, whose `eos_fw_update_finalize()` verifies the
image and then calls this function.

| Return | When |
|--------|------|
| `EOS_OK` | Request saved to both boot control copies |
| `EOS_ERR_INVALID` | `slot` is not A or B, or is the active slot |
| `EOS_ERR_FLASH` | Erase or write of a boot control copy failed |
| `EOS_ERR_GENERIC` | No HAL registered |

A save that fails part-way can leave the new state in the primary copy only;
`eos_bootctl_load()` reads the primary copy first.

#### `eos_fw_confirm_running_image`

Marks the running image good: calls `eos_bootctl_confirm()`, which sets
`confirmed_slot = active_slot`, sets `EOS_FLAG_CONFIRMED`, clears
`EOS_FLAG_TEST_BOOT`, sets `boot_attempts = 0` and saves. It then calls
`eos_rollback_commit()` and ignores the result.

Stage-1 increments `boot_attempts` on every boot, and its rollback check
(`core/boot_policy.c`) does not look at `EOS_FLAG_CONFIRMED`. Firmware that
should keep booting from its slot must call this function on every boot, not
only after a test boot.

`eos_rollback_commit()` raises the anti-rollback floor only if a counter was
staged with `eos_rollback_stage()` in the same image's RAM. Stage-1 stages
the counter in its own RAM before it jumps, and that RAM state does not
carry over to a separately linked application. Read from the code (not run
on hardware): the commit called from here therefore finds nothing staged and
leaves the device counter unchanged.

| Return | When |
|--------|------|
| `EOS_OK` | Confirmation saved |
| `EOS_ERR_FLASH` | Save failed |
| `EOS_ERR_GENERIC` | No HAL registered |

#### `eos_fw_request_recovery`

Sets `EOS_FLAG_FORCE_RECOVERY` and saves. On the next boot stage-0 enters
the UART recovery loop (`core/recovery.c`), which clears the flag.

Returns `EOS_OK`, `EOS_ERR_FLASH` or `EOS_ERR_GENERIC` as above.

#### `eos_fw_factory_reset`

Sets `EOS_FLAG_FACTORY_RESET` and saves. On the next boot stage-0 enters
recovery, which erases slot A, then slot B, then saves a default boot
control block (clearing the flag), and then waits for recovery commands. If
a step fails, the flag stays set and the reset is retried on the following
boot.

This erases both application slots. There is no confirmation step.

Returns `EOS_OK`, `EOS_ERR_FLASH` or `EOS_ERR_GENERIC` as above.

#### `eos_fw_read_boot_log`

Copies raw boot log bytes from flash at `ops->log_addr` into `buf`. It reads
`min(len, EOS_BOOT_LOG_MAX * sizeof(eos_boot_log_entry_t))` bytes, at most
512 (32 entries of 16 bytes). It does not use the cached boot control block.

| Return | When |
|--------|------|
| `EOS_OK` (0) | Bytes copied |
| `EOS_ERR_INVALID` | `buf` is NULL or `len` is 0 |
| `EOS_ERR_GENERIC` | No HAL registered, or the board has no `flash_read` |
| Board error | Whatever the board's `flash_read` returns |

The header comment says the function returns the number of bytes read. The
code returns the flash read status, so success is 0, not a byte count. The
caller knows how many bytes were copied from `len` and the 512-byte cap.

Each entry is an `eos_boot_log_entry_t` (`timestamp`, `event`, `slot`,
`detail`, all `uint32_t`; events `EOS_LOG_*` in `include/eos_types.h`). The
bytes are in ring-slot order, not time order, and slots never written read
as erased flash (`0xFFFFFFFF` on NOR). The ring head is `log_head` in the boot control
block, and this API does not expose it.

#### `eos_fw_get_slot_version`

Writes the version recorded for `slot` to `*version`.

| Return | When |
|--------|------|
| `EOS_OK` | `*version` is non-zero |
| `EOS_ERR_NO_IMAGE` | Recorded version is 0 (empty or invalid slot, or never scanned). `*version` is set to 0 |
| `EOS_ERR_INVALID` | `version` is NULL, or `slot` is not A or B |
| `EOS_ERR_GENERIC` | No HAL registered |

#### `eos_fw_is_test_boot`

Returns `true` when `EOS_FLAG_TEST_BOOT` is set in the cached state, `false`
otherwise or when the state cannot be loaded. `eos_fw_request_upgrade(...,
EOS_UPGRADE_TEST)` sets the flag in the cache immediately, so this returns
`true` from then on in the current boot too.

#### `eos_fw_remaining_attempts`

Returns `max_attempts - boot_attempts` when `EOS_FLAG_TEST_BOOT` is set and
`boot_attempts < max_attempts`; otherwise 0 (also when the state cannot be
loaded). Stage-1 has already counted the current boot in `boot_attempts`.

## Runtime services

`core/runtime_services.c` implements a UEFI-style interface in RAM only.
Nothing is written to flash, nothing is shared with stage-0 or stage-1, and
everything is lost on reset.

### Limits

| Macro | Value | Meaning |
|-------|-------|---------|
| `EOS_RTSVC_MAX_VAR_NAME` | 32 | Name buffer size; names are 1 to 31 characters |
| `EOS_RTSVC_MAX_VAR_SIZE` | 256 | Maximum value size in bytes |
| `EOS_RTSVC_MAX_VARS` | 16 | Maximum number of variables |

Variables are stored in a static array of `eos_runtime_var_t`. The
`attributes` field exists but is never set or read.

### Functions

#### `int eos_rtsvc_init(void)`

Clears the variable store, resets the uptime to 0 and the next-boot
preference to `EOS_SLOT_NONE`. Always returns `EOS_OK`. Must be called
before `eos_rtsvc_get_variable()` and `eos_rtsvc_set_variable()`.

#### `int eos_rtsvc_get_variable(const char *name, void *data, uint32_t *size)`

On input `*size` is the capacity of `data`; on success it is set to the
value's size.

| Return | When |
|--------|------|
| `EOS_OK` | Value copied |
| `EOS_ERR_INVALID` | `name`, `data` or `size` is NULL |
| `EOS_ERR_GENERIC` | `eos_rtsvc_init()` not called |
| `EOS_ERR_NOT_FOUND` | No variable with that name |
| `EOS_ERR_FULL` | `*size` is smaller than the value; `*size` is set to the required size and nothing is copied |

#### `int eos_rtsvc_set_variable(const char *name, const void *data, uint32_t size)`

Creates the variable or replaces its value.

| Return | When |
|--------|------|
| `EOS_OK` | Stored |
| `EOS_ERR_INVALID` | `name` or `data` is NULL, `size` is 0, or the name is empty or 32 characters or longer |
| `EOS_ERR_GENERIC` | `eos_rtsvc_init()` not called |
| `EOS_ERR_FULL` | `size` is over 256, or 16 variables already exist and the name is new |

#### `int eos_rtsvc_delete_variable(const char *name)`

Removes the variable and compacts the store.

| Return | When |
|--------|------|
| `EOS_OK` | Deleted |
| `EOS_ERR_INVALID` | `name` is NULL |
| `EOS_ERR_NOT_FOUND` | No variable with that name (also before `eos_rtsvc_init()`) |

#### `void eos_rtsvc_reset_system(eos_reset_type_t type)`

Does not return. `type` (`EOS_RESET_COLD`, `EOS_RESET_WARM`,
`EOS_RESET_HALT`) is ignored. On targets where `__ARM_ARCH <= 7` and not
AArch64 it writes `0x05FA0004` to `0xE000ED0C` (the Cortex-M AIRCR
`SYSRESETREQ` request), then spins. That test also matches Armv7-A/R
cores, where the address is not AIRCR. On every other target it only spins, so
a reset happens only if a watchdog fires. Use `eos_hal_system_reset()` for
a board-specific reset.

#### `uint32_t eos_rtsvc_get_time(void)`

Returns the uptime counter. Nothing in the tree increments it, so it reads
0.

#### `eos_slot_t eos_rtsvc_get_next_boot(void)` / `int eos_rtsvc_set_next_boot(eos_slot_t slot)`

Store and return a next-boot slot preference in RAM. `set` accepts
`EOS_SLOT_A`, `EOS_SLOT_B`, `EOS_SLOT_RECOVERY` and `EOS_SLOT_NONE` and
returns `EOS_OK`, otherwise `EOS_ERR_INVALID`. The boot policy does not read
this value. To change which slot boots, use `eos_fw_request_upgrade()`.

### Stack protector handler

`core/runtime_services.c` also defines `__stack_chk_fail()` and
`__stack_chk_guard` (GCC and Clang) for `-fstack-protector-strong`, which
`EBLDR_HARDENING` enables by default. A detected stack overflow calls
`eos_rtsvc_reset_system(EOS_RESET_COLD)`.

## Return codes

All codes are defined in `include/eos_types.h`.

| Code | Value | Returned by |
|------|-------|-------------|
| `EOS_OK` | 0 | All, on success |
| `EOS_ERR_GENERIC` | -1 | `eos_fw_*` with no HAL; `eos_rtsvc_get_variable`, `eos_rtsvc_set_variable` before init |
| `EOS_ERR_INVALID` | -2 | Bad arguments |
| `EOS_ERR_NO_IMAGE` | -5 | `eos_fw_get_slot_version` |
| `EOS_ERR_FLASH` | -6 | `eos_fw_*` calls that save state |
| `EOS_ERR_FULL` | -11 | `eos_rtsvc_get_variable`, `eos_rtsvc_set_variable` |
| `EOS_ERR_NOT_FOUND` | -12 | `eos_rtsvc_get_variable`, `eos_rtsvc_delete_variable` |

`eos_fw_read_boot_log()` can also pass through any error code from the
board's `flash_read`.

## Related

- [`docs/architecture.md`](architecture.md): boot flow and rollback sequence.
- [`docs/update-flow.md`](update-flow.md): update and confirm flow from the
  application side.
- [`include/eos_bootctl.h`](../include/eos_bootctl.h): the boot control block
  these services read and write.
