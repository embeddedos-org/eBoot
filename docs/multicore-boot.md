# Multicore boot

`core/multicore.c` and `include/eos_multicore.h` provide a small,
platform-agnostic layer for starting secondary cores: either running the same
firmware as the primary core (SMP) or a separately signed image from a
firmware slot (AMP). The layer keeps a table of core configurations and
states, checks AMP images before a core may run them, and delegates the
actual core release to callbacks a board port supplies.

Status on `master`:

- `core/multicore.c` is compiled into `eboot_core` (`CMakeLists.txt`).
- No board port in `boards/` provides an `eos_multicore_ops_t`, and nothing
  in stage 0, stage 1 or `core/` calls the API. It is exercised only by
  `tests/unit/test_multicore.c`, with mock ops.
- The start methods listed in the header (PSCI, SBI HSM, SIPI, register
  release, mailbox) are names in an enum. This layer implements none of them;
  a board's `start_core` callback has to.

## Concepts

| Mode (`eos_core_mode_t`) | Meaning in the header | What `core/multicore.c` does differently |
|--------------------------|-----------------------|------------------------------------------|
| `EOS_CORE_SMP` (0) | Same firmware, shared address space | Nothing extra |
| `EOS_CORE_AMP` (1) | Different firmware per core | Verifies the image in `image_slot` first (below) |
| `EOS_CORE_LOCK` (2) | Lockstep | Nothing extra; handled like SMP |

Core 0 is the primary core. It is marked `EOS_CORE_STATE_RUNNING` by
`eos_multicore_init()` and can never be started, stopped or reset through this
API. Core IDs run from 0 to `EOS_MAX_CORES - 1` (`EOS_MAX_CORES` is 8).

## AMP image checks

When `cfg->mode == EOS_CORE_AMP` and `cfg->image_slot != EOS_SLOT_NONE`,
`eos_multicore_start()` checks, in order, before recording the config or
calling the board:

1. `eos_hal_slot_addr(image_slot)` is non-zero, else `EOS_ERR_NO_IMAGE`.
2. `eos_image_parse_header()` succeeds; its error is returned otherwise.
3. `eos_image_verify_integrity()` succeeds (payload SHA-256 or CRC32).
4. `eos_image_verify_signature()` succeeds (Ed25519 with the keystore's
   active key).
5. `cfg->entry_addr` equals the header's `entry_addr`, else `EOS_ERR_INVALID`.

The checks are in `eos_multicore_start()`, not only in the
`eos_multicore_start_amp()` wrapper, so a hand-built config cannot skip them.

Not checked on this path, unlike `stage1/jump_app.c`:

- `eos_image_fits_slot()`: the header's sizes are not bounded by the slot
  size, so the integrity check reads `image_size` bytes from the slot base
  whatever the slot's size.
- The anti-rollback counter (`eos_rollback_read_image_counter()` /
  `eos_rollback_verify()`).

An AMP config with `image_slot == EOS_SLOT_NONE`, and every SMP or lockstep
config, is started without any image check. Note that a zero-initialised
`eos_core_config_t` has `image_slot == EOS_SLOT_A` (value 0), not
`EOS_SLOT_NONE`.

The layer does not copy the image anywhere. `image_load_addr` is stored in
the config and passed to `start_core`; loading the image, if the target needs
it, is the board callback's job.

## Board operations

A board registers its callbacks with `eos_multicore_init()`:

```c
typedef struct {
    int  (*start_core)(const eos_core_config_t *cfg);
    int  (*stop_core)(uint8_t core_id);
    int  (*reset_core)(uint8_t core_id);
    eos_core_state_t (*get_core_state)(uint8_t core_id);
    int  (*send_ipi)(uint8_t core_id, uint32_t message);
    uint8_t (*get_core_count)(void);
    uint8_t (*get_current_core)(void);
} eos_multicore_ops_t;
```

Any callback may be `NULL`; the table below says what happens then.

## API

All functions return `EOS_OK` on success. "Not initialised" means
`eos_multicore_init()` has not succeeded.

| Function | Behaviour |
|----------|-----------|
| `eos_multicore_init(ops)` | `EOS_ERR_INVALID` if `ops` is `NULL`. Stores `ops`, clears the core table, marks core 0 running. Can be called again to reset the table. |
| `eos_multicore_count()` | `ops->get_core_count()`, or 1 if not initialised or the callback is missing. |
| `eos_multicore_current()` | `ops->get_current_core()`, or 0 if not initialised or the callback is missing. |
| `eos_multicore_start(cfg)` | `EOS_ERR_INVALID` if `cfg` is `NULL`, not initialised, `core_id` is 0 or `>= EOS_MAX_CORES`, or `entry_addr` is 0. Runs the AMP checks above. Records the config with state `EOS_CORE_STATE_STARTING`, then calls `start_core`. Missing callback: `EOS_ERR_GENERIC` (state left `EOS_CORE_STATE_STARTING`). Callback error: state `EOS_CORE_STATE_ERROR`, error returned. Success: state `EOS_CORE_STATE_RUNNING`. |
| `eos_multicore_stop(core_id)` | `EOS_ERR_INVALID` if not initialised or `core_id` is 0 or out of range. Calls `stop_core` if present and returns its error; otherwise, or on success, sets state `EOS_CORE_STATE_STOPPED`. |
| `eos_multicore_reset(core_id)` | Same argument checks. Returns `reset_core(core_id)` if present; otherwise stops the core and calls `eos_multicore_start()` again with the recorded config. |
| `eos_multicore_get_state(core_id)` | `EOS_CORE_STATE_OFF` if not initialised or out of range. Otherwise `get_core_state(core_id)` if present, else the recorded state. |
| `eos_multicore_send_ipi(core_id, msg)` | `EOS_ERR_INVALID` if not initialised or out of range. Returns `send_ipi()` if present. Otherwise, if the recorded config has a `mailbox_addr`, writes `msg` as one 32-bit word there and calls `eos_boot_memory_barrier()` (`EOS_ERR_INVALID` if the address is not 4-byte aligned). Otherwise `EOS_ERR_GENERIC`. Core 0 is allowed. |
| `eos_multicore_boot_all(configs, count)` | `EOS_ERR_INVALID` if `configs` is `NULL` or `count` is 0. Calls `eos_multicore_start()` for each entry in array order, skipping `core_id` 0, and continues past failures. `EOS_ERR_GENERIC` if any start failed. |
| `eos_multicore_wait_state(core_id, state, timeout_ms)` | Polls `eos_multicore_get_state()` until it equals `state` (`EOS_OK`), is `EOS_CORE_STATE_ERROR` (`EOS_ERR_GENERIC`), or `timeout_ms` has passed by `eos_hal_get_tick_ms()` (`EOS_ERR_TIMEOUT`). Feeds the watchdog on each iteration; does not sleep. |
| `eos_multicore_start_smp(core_id, entry, stack)` | Builds a config: SMP, `EOS_ARCH_SAME_AS_PRIMARY`, `EOS_START_AUTO`, `stack_size` 4096, `image_slot = EOS_SLOT_NONE`; calls `eos_multicore_start()`. |
| `eos_multicore_start_amp(core_id, slot, arch)` | Reads the slot's header (`EOS_ERR_NO_IMAGE` for a slot address of 0, or the parse error) and builds a config: AMP, `EOS_START_AUTO`, `entry_addr` and `image_load_addr` from the header, `stack_addr` 0; calls `eos_multicore_start()`, which runs the full AMP checks. |

### Configuration fields

`eos_core_config_t` fields that the core layer reads: `core_id`, `mode`,
`entry_addr`, `image_slot`, `mailbox_addr`. All other fields (`arch`,
`method`, `stack_addr`, `stack_size`, `image_load_addr`, `mem_base`,
`mem_size`, `mpu_enabled`, `mailbox_size`, `boot_arg`, `platform_data`) are
only stored and passed to the board's `start_core`. The `state` field of the
caller's config is ignored; the layer keeps its own.

## Example

```c
static const eos_multicore_ops_t my_ops = {
    .start_core     = board_start_core,   /* board-specific release */
    .get_core_count = board_core_count,
};

eos_multicore_init(&my_ops);

/* Same firmware on core 1 */
eos_multicore_start_smp(1, 0x08020000, 0x20010000);

/* Signed image from slot B on core 2; refused unless it verifies */
int rc = eos_multicore_start_amp(2, EOS_SLOT_B, EOS_ARCH_ARM_A53);

eos_multicore_wait_state(2, EOS_CORE_STATE_RUNNING, 5000);
```

`board_start_core` and `board_core_count` are placeholders for a board's own
functions; none exist in the tree.

## Limitations

- No board implements `eos_multicore_ops_t`, and the boot flow does not call
  this layer; using it needs board code and a caller.
- AMP images are not checked against the slot size or the anti-rollback
  floor (see above).
- Lockstep mode has no special handling.
- The core table is a single static array with no locking; the API is meant
  to be called from the primary core only.
- The usage comment at the top of `include/eos_multicore.h` starts an AMP core
  with `core_id = 0` and `entry_addr = 0x00000000`; `eos_multicore_start()`
  rejects both. Its comment on `eos_multicore_boot_all()` says cores start
  "in order of core_id"; the code uses array order. Its comment on
  `eos_multicore_start()` says an AMP core "loads" firmware; the layer does
  not load it.
