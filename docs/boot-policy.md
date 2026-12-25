# Boot policy: A/B slots, test boots and rollback

This document describes how eBoot stage 1 chooses which firmware slot to boot,
how a new image is tried and confirmed, and when it falls back to the other
slot or to recovery. It is a reference for the code on `master`:

| Code | Role |
|------|------|
| [core/boot_policy.c](../core/boot_policy.c) | `eos_boot_policy_select()` and the flag helpers. |
| [core/bootctl.c](../core/bootctl.c), [include/eos_bootctl.h](../include/eos_bootctl.h) | The persistent boot control block and its API. |
| [core/slot_manager.c](../core/slot_manager.c), [include/eos_slot_manager.h](../include/eos_slot_manager.h) | Per-boot slot verification and validity. |
| [core/fw_services.c](../core/fw_services.c), [include/eos_fwsvc.h](../include/eos_fwsvc.h) | The API an application uses to request an upgrade or confirm itself. |
| [include/eos_types.h](../include/eos_types.h) | Slot IDs, `EOS_FLAG_*`, `EOS_MAX_BOOT_ATTEMPTS`. |
| [stage1/main.c](../stage1/main.c), [stage1/jump_app.c](../stage1/jump_app.c) | Where the policy is called and the attempt counter is incremented. |

The image checks themselves (header, hash, signature, anti-rollback counter)
are described in
[docs/design/stage1-payload-handoff.md](design/stage1-payload-handoff.md).

## Slots

`eos_slot_t` (`include/eos_types.h`):

| Value | Name | Meaning |
|-------|------|---------|
| 0 | `EOS_SLOT_A` | Application slot A |
| 1 | `EOS_SLOT_B` | Application slot B |
| 2 | `EOS_SLOT_RECOVERY` | Recovery / staging slot; never selected by the boot policy |
| `0xFF` | `EOS_SLOT_NONE` | No slot |

`eos_bootctl_other_slot()` maps A to B and B to A; anything else maps to
`EOS_SLOT_NONE`.

## Persistent data: the boot control block

`eos_bootctl_t` (`include/eos_bootctl.h`) is stored twice in flash, at the
board's `bootctl_addr` and `bootctl_backup_addr`. All fields are `uint32_t`
except the replacement intent record.

| Field | Used by the policy for |
|-------|------------------------|
| `magic` | `EOS_BOOTCTL_MAGIC` (`0x45424354`, "EBCT") |
| `version` | `EOS_BOOTCTL_VERSION` (2) |
| `active_slot` | The slot booted when nothing else applies |
| `pending_slot` | Slot to try once as a test boot |
| `confirmed_slot` | Last slot confirmed by the application (recorded only; the policy does not read it) |
| `boot_attempts` | Boots since the last reset of the counter (see "The attempts counter") |
| `max_attempts` | Rollback threshold; defaults to `EOS_MAX_BOOT_ATTEMPTS` (3) |
| `last_reset_reason` | Set by stage 0 and stage 1 from `eos_hal_get_reset_reason()` |
| `flags` | `EOS_FLAG_*`, below |
| `img_a_version`, `img_b_version` | Image versions written by the stage-1 slot scan |
| `img_a_crc`, `img_b_crc` | First four bytes of each image header's `hash[]`, written by the scan |
| `log_head` | Next boot-log index |
| `boot_count` | Total boots, incremented with `boot_attempts` |
| `replace_intent` | Pending stage-1 replacement (ADR-022); not part of slot selection |
| `crc32` | CRC32 of every byte before this field |

### Flags

| Flag | Bit | Set by | Cleared by |
|------|-----|--------|------------|
| `EOS_FLAG_FORCE_RECOVERY` | 0 | `eos_bootctl_request_recovery()` | `eos_recovery_enter()`, recovery `RCVR_CMD_BOOT` command |
| `EOS_FLAG_TEST_BOOT` | 1 | `eos_fw_request_upgrade(..., EOS_UPGRADE_TEST)`, policy test-boot path | `eos_bootctl_confirm()`, rollback on exhausted attempts, permanent upgrade |
| `EOS_FLAG_CONFIRMED` | 2 | `eos_bootctl_confirm()`, permanent upgrade | Nothing on `master` except a reset to defaults |
| `EOS_FLAG_ROLLBACK` | 3 | Both rollback paths in `eos_boot_policy_select()` | Nothing on `master` except a reset to defaults |
| `EOS_FLAG_FACTORY_RESET` | 4 | `eos_bootctl_request_factory_reset()` | The factory reset in recovery (control block returned to defaults), recovery `RCVR_CMD_BOOT` command |
| `EOS_FLAG_UPGRADE_PENDING` | 5 | `eos_bootctl_set_pending()`, `eos_fw_request_upgrade(..., EOS_UPGRADE_TEST)` | Policy test-boot path, `eos_bootctl_clear_pending()`, permanent upgrade |

### Load, save and defaults

- `eos_bootctl_load()` reads the primary copy and returns it if
  `eos_bootctl_validate()` passes (magic and CRC). Otherwise it tries the
  backup. If neither v2 copy is valid, it tries to read each as a version 1
  block (the v2 layout inserted `replace_intent`) and migrates it, keeping all
  v1 fields. If that also fails it fills in defaults and returns
  `EOS_ERR_CRC`.
- `eos_bootctl_save()` recomputes the CRC, then erases and writes the primary
  copy, then erases and writes the backup. It returns `EOS_ERR_FLASH` at the
  first failing step. Because the primary is written completely before the
  backup is erased, a save interrupted at any point leaves at least one valid
  copy (the new primary, or the old backup), provided the two copies are in
  separate erase units on the board.
- `eos_bootctl_init_defaults()`: `active_slot = EOS_SLOT_A`,
  `pending_slot = confirmed_slot = EOS_SLOT_NONE`, `boot_attempts = 0`,
  `max_attempts = EOS_MAX_BOOT_ATTEMPTS`, `flags = 0`, other fields zero.

## Slot validity

At every stage-1 boot, `eboot_scan_images()` calls `eos_slot_scan_all()`,
which runs `verify_slot()` on A and B and caches the result in RAM:

1. `eos_image_parse_header()`; no image magic gives `EOS_SLOT_STATE_EMPTY`,
   any other failure `EOS_SLOT_STATE_INVALID`.
2. `eos_image_fits_slot()` against `eos_hal_slot_size()`.
3. `eos_image_verify_integrity()`.
4. `eos_image_verify_signature()`.

A slot that passes is `EOS_SLOT_STATE_VALID`. `eos_slot_is_valid()` is true for
`EOS_SLOT_STATE_VALID` or `EOS_SLOT_STATE_CONFIRMED`, and false for any slot
other than A or B. The anti-rollback counter is not part of this check; it is
checked only by `eboot_jump_to_app()` just before the jump.

## Slot selection

`eos_boot_policy_select(bctl, &selected)` runs once per boot, after the scan.
It takes the first rule that applies:

| # | Condition | Action | Returns |
|---|-----------|--------|---------|
| 1 | `boot_attempts >= max_attempts` and the other slot is valid | `active_slot` = other slot, `boot_attempts` = 0, set `EOS_FLAG_ROLLBACK`, clear `EOS_FLAG_TEST_BOOT`, `eos_bootctl_clear_pending()` (saves), log `EOS_LOG_ROLLBACK` | other slot |
| 1a | `boot_attempts >= max_attempts` and the other slot is not valid | none | `EOS_ERR_NO_IMAGE` |
| 2 | `pending_slot != EOS_SLOT_NONE`, `EOS_FLAG_UPGRADE_PENDING` set, pending slot valid | `active_slot` = pending, set `EOS_FLAG_TEST_BOOT`, clear `EOS_FLAG_UPGRADE_PENDING`, `pending_slot` = none, log `EOS_LOG_SLOT_SELECTED` (detail 1) | pending slot |
| 2a | as 2 but pending slot not valid | `eos_bootctl_clear_pending()` (saves), log `EOS_LOG_IMAGE_INVALID`, continue to rule 3 | |
| 3 | `active_slot` valid | log `EOS_LOG_SLOT_SELECTED` (detail 0) | active slot |
| 4 | other slot valid | `active_slot` = other slot, set `EOS_FLAG_ROLLBACK`, log `EOS_LOG_ROLLBACK` | other slot |
| 5 | none of the above | log `EOS_LOG_BOOT_FAIL` | `EOS_ERR_NO_IMAGE` |

Rule 1 is checked before the pending slot, so exhausted attempts always win.
Rule 1a does not try the active slot: with attempts exhausted and no valid
alternative, stage 1 goes to recovery even if the active slot is valid.

Changes made in rules 2 and 4 are only in RAM until something saves the
block: normally the saves in `eboot_jump_to_app()`. If the jump is refused
before those saves (a failed gate), `eboot_main()` enters recovery, and
`eos_recovery_enter()` saves the block when the board has a UART transport, so
the changes may be persisted there instead.

## The attempts counter

`eboot_jump_to_app()` calls `eos_bootctl_increment_attempts()` (which also
increments `boot_count` and saves) after all image gates pass and just before
the jump. It is reset to 0 only by:

- `eos_bootctl_confirm()` / `eos_bootctl_reset_attempts()`,
- rule 1 (rollback on exhausted attempts),
- `eos_fw_request_upgrade(..., EOS_UPGRADE_PERMANENT)`,
- the recovery `RCVR_CMD_BOOT` command,
- a reset to defaults.

The increment does not depend on `EOS_FLAG_TEST_BOOT`. An application that
does not confirm on every boot, including a long-confirmed one, reaches
`max_attempts` after that many boots and is switched to the other slot by
rule 1 if that slot holds a valid image (Inferred from the code; no test pins
the confirmed-image case).

## Upgrade, confirm and fallback flow

```text
running image in A (confirmed)
  application writes new image to B
  eos_fw_request_upgrade(EOS_SLOT_B, EOS_UPGRADE_TEST)
      pending_slot = B, UPGRADE_PENDING | TEST_BOOT, save
  reset
stage 1, boot 1: rule 2 -> active_slot = B, TEST_BOOT, pending cleared
                 jump: boot_attempts = 1, save
  new image calls eos_fw_confirm_running_image()
      -> eos_bootctl_confirm(): confirmed_slot = B, CONFIRMED, TEST_BOOT cleared,
         boot_attempts = 0, save, eos_rollback_commit()
  or new image hangs; the watchdog resets
stage 1, boot 2..: rule 3 -> B again, boot_attempts = 2, 3
stage 1, boot 4:   rule 1 -> boot_attempts (3) >= max_attempts (3)
                   active_slot = A, ROLLBACK, TEST_BOOT cleared, boot_attempts = 0
```

So a test image gets `max_attempts` boots to confirm itself. Stage 0 does not
treat exhausted attempts as a recovery trigger, so this rollback is reached
(`stage0/recovery_entry.c`, pinned by `tests/unit/test_watchdog_rollback.c`).

`EOS_UPGRADE_PERMANENT` switches immediately: `active_slot` and
`confirmed_slot` become the new slot, `EOS_FLAG_CONFIRMED` is set,
`EOS_FLAG_TEST_BOOT` and `EOS_FLAG_UPGRADE_PENDING` are cleared,
`boot_attempts` is 0, and the block is saved. It does not call
`eos_rollback_commit()`.

## Recovery decisions

- Stage 0 enters recovery if the recovery pin is asserted, or
  `EOS_FLAG_FORCE_RECOVERY` or `EOS_FLAG_FACTORY_RESET` is set.
- Stage 1 checks `eos_boot_policy_should_recover()` (the same two flags)
  before scanning.
- Stage 1 enters recovery when `eos_boot_policy_select()` returns an error or
  `eboot_jump_to_app()` returns.

In recovery, the `RCVR_CMD_BOOT` command sets `active_slot`, clears `pending_slot`,
`boot_attempts`, `EOS_FLAG_FORCE_RECOVERY` and `EOS_FLAG_FACTORY_RESET`, saves
and resets (`core/recovery.c`, `recovery_handle_boot()`).

## API

### Boot control (`include/eos_bootctl.h`)

All functions that change state save the block and return the
`eos_bootctl_save()` result (`EOS_OK`, `EOS_ERR_FLASH`, or `EOS_ERR_GENERIC`
when no HAL ops are registered) unless noted.

| Function | Effect |
|----------|--------|
| `eos_bootctl_load(bctl)` | Load as described above. `EOS_OK`, `EOS_ERR_CRC` (defaults filled in), or `EOS_ERR_GENERIC` (no HAL ops). |
| `eos_bootctl_save(bctl)` | Write both copies. |
| `eos_bootctl_init_defaults(bctl)` | Fill defaults; does not save. |
| `eos_bootctl_validate(bctl)` | Magic and CRC check. |
| `eos_bootctl_increment_attempts(bctl)` | `boot_attempts++`, `boot_count++`, save. |
| `eos_bootctl_reset_attempts(bctl)` | `boot_attempts = 0`, save. |
| `eos_bootctl_set_pending(bctl, slot)` | `pending_slot = slot`, set `EOS_FLAG_UPGRADE_PENDING`, save. Does not validate `slot`. |
| `eos_bootctl_clear_pending(bctl)` | `pending_slot = EOS_SLOT_NONE`, clear `EOS_FLAG_UPGRADE_PENDING`, save. |
| `eos_bootctl_confirm(bctl)` | `confirmed_slot = active_slot`, set `EOS_FLAG_CONFIRMED`, clear `EOS_FLAG_TEST_BOOT`, `boot_attempts = 0`, save; then `eos_rollback_commit()`, whose result is ignored. |
| `eos_bootctl_request_recovery(bctl)` | Set `EOS_FLAG_FORCE_RECOVERY`, save. |
| `eos_bootctl_request_factory_reset(bctl)` | Set `EOS_FLAG_FACTORY_RESET`, save. |
| `eos_bootctl_other_slot(slot)` | A <-> B, else `EOS_SLOT_NONE`. |

### Boot policy (`core/boot_policy.c`)

There is no public header; `stage1/boot_select.c` declares these `extern`.

| Function | Effect |
|----------|--------|
| `eos_boot_policy_select(bctl, &slot)` | The selection table above. |
| `eos_boot_policy_should_recover(bctl)` | `EOS_FLAG_FORCE_RECOVERY` or `EOS_FLAG_FACTORY_RESET` set. |
| `eos_boot_policy_is_test_boot(bctl)` | `EOS_FLAG_TEST_BOOT` set. |
| `eos_boot_policy_is_confirmed(bctl)` | `EOS_FLAG_CONFIRMED` set. |

### Application side (`include/eos_fwsvc.h`)

These load the control block once into a static copy (`ensure_loaded()`; a
load that returns `EOS_ERR_CRC` is accepted with defaults) and work on that
copy.

| Function | Effect |
|----------|--------|
| `eos_fw_get_status(&st)` | Active, confirmed and pending slot, versions, `boot_count`, reset reason, `boot_attempts`, `max_attempts`. `security_flags` is always 0. |
| `eos_fw_request_upgrade(slot, mode)` | `slot` must be A or B and not the active slot (else `EOS_ERR_INVALID`). `EOS_UPGRADE_TEST` or `EOS_UPGRADE_PERMANENT` as described above. Does not check that the slot holds a valid image. |
| `eos_fw_confirm_running_image()` | `eos_bootctl_confirm()`. |
| `eos_fw_request_recovery()` | `eos_bootctl_request_recovery()`. |
| `eos_fw_factory_reset()` | `eos_bootctl_request_factory_reset()`; the erase happens in recovery on the next boot. |
| `eos_fw_is_test_boot()` | `EOS_FLAG_TEST_BOOT` set. |
| `eos_fw_remaining_attempts()` | `max_attempts - boot_attempts` during a test boot, else 0. |

### Slot manager (`include/eos_slot_manager.h`)

`eos_slot_scan_all()`, `eos_slot_is_valid()` and `eos_slot_get_header()` are
used by stage 1, and `eos_slot_erase()` by recovery; `eos_slot_get_state()` and
`eos_slot_get_version()` are called only from the unit tests. `eos_slot_mark_booting()`, `eos_slot_confirm()`,
`eos_slot_needs_rollback()` and `eos_slot_get_boot_attempts()` keep a per-slot
attempt counter and confirmed state in RAM only; nothing outside the unit
tests calls them, and the boot policy uses the control block's
`boot_attempts` instead.

## Limitations

- `confirmed_slot` is recorded but not used: rollback goes to the other slot,
  whatever was last confirmed.
- `EOS_FLAG_CONFIRMED` and `EOS_FLAG_ROLLBACK` are never cleared once set
  (except by a reset to defaults), so `eos_boot_policy_is_confirmed()` stays
  true during a later test boot of a new image.
- `eos_fw_request_upgrade(..., EOS_UPGRADE_TEST)` sets `EOS_FLAG_TEST_BOOT`
  before the reset, so `eos_fw_is_test_boot()` reports a test boot in the
  still-running old image.
- `eos_bootctl_confirm()` calls `eos_rollback_commit()`, which commits only a
  counter staged with `eos_rollback_stage()` in the same image. Stage 1 stages
  the counter in its own RAM before jumping, which the application does not
  share (Inferred from `core/rollback.c`).
- The control block has no sequence number: the primary copy wins whenever it
  is valid.
