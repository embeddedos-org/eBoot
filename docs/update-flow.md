# eBootloader Update Flow

## Overview

eBootloader has three ways to put a new image into a slot:

| Path | Entry point | Where it runs |
|------|-------------|---------------|
| Streaming install API | `eos_fw_update_begin()` / `eos_fw_update_write()` / `eos_fw_update_finalize()` (`core/fw_update.c`) | Application firmware, or any code that has the image bytes |
| UART transport wrapper | `eos_fw_transport_update()` with `eos_fw_transport_uart_raw()`, `eos_fw_transport_uart_xmodem()` or `eos_fw_transport_uart_ymodem()` (`core/fw_transport_uart.c`) | Any code that owns the UART; it drives the streaming install API |
| Recovery mode | `eos_recovery_enter()` (`core/recovery.c`) | Stage-0 or stage-1, when no image boots or recovery is requested |

This document describes the recommended OTA workflow: the firmware owns the
download and the install, and the bootloader owns activation (test boot,
confirmation and rollback). Recovery mode writes raw bytes to a slot with its
own command protocol and does not use the streaming install API.

## OTA Update Sequence

```text
┌─────────────┐     ┌─────────────┐     ┌─────────────┐
│   Cloud /   │     │ Application │     │  E-Boot     │
│   Server    │     │  Firmware   │     │  (Stage-1)  │
└──────┬──────┘     └──────┬──────┘     └──────┬──────┘
       │                   │                   │
       │  1. New version   │                   │
       │    available      │                   │
       │ ─────────────────>│                   │
       │                   │                   │
       │  2. Download      │                   │
       │    image chunks   │                   │
       │ ─────────────────>│                   │
       │                   │                   │
       │                   │ 3. Stream into    │
       │                   │    inactive slot  │
       │                   │    eos_fw_update_ │
       │                   │    begin/write    │
       │                   │                   │
       │                   │ 4. Verify and     │
       │                   │    request test   │
       │                   │    boot           │
       │                   │    eos_fw_update_ │
       │                   │    finalize(TEST) │
       │                   │                   │
       │                   │ 5. Reboot         │
       │                   │ ─────────────────>│
       │                   │                   │
       │                   │                   │ 6. Scan and verify
       │                   │                   │    both slots
       │                   │                   │
       │                   │                   │ 7. Boot pending
       │                   │                   │    slot (test mode)
       │                   │                   │
       │                   │ 8. Self-test      │
       │                   │<──────────────────│
       │                   │                   │
       │                   │ 9. eos_fw_confirm_│
       │                   │    running_image()│
       │                   │                   │
       │                   │    ── OR ──       │
       │                   │                   │
       │                   │ 9b. No confirm:   │
       │                   │     crash, reset  │
       │                   │     or watchdog   │
       │                   │     → attempts    │
       │                   │     run out →     │
       │                   │     rollback      │
       │                   │                   │
```

## Streaming Install API

Declared in `include/eos_fw_update.h`. The caller allocates an
`eos_fw_update_ctx_t` and feeds it the image container
`[header][payload][TLV area]` in chunks of any size.

| Function | Behavior |
|----------|----------|
| `eos_fw_update_begin(ctx, slot)` | Accepts only `EOS_SLOT_A` or `EOS_SLOT_B`. Loads the boot control block and refuses (`EOS_ERR_INVALID`) the slot it names as active; when neither copy is valid the factory default (Slot A active) is used, and any other load error is returned. Erases the whole target slot. Only the active slot is protected: during a test boot the other slot holds the confirmed fallback image and is still erased (open PR #264 refuses it). |
| `eos_fw_update_write(ctx, data, len)` | Collects the 156-byte `eos_image_header_t`, checks `magic` (`EOS_ERR_NO_IMAGE`), then checks that `image_size` is not 0 and that header + `image_size` + `tlv_len` fit the slot (`EOS_ERR_FULL`) and that `tlv_len` is at most `EOS_TLV_MAX_SIZE` (`EOS_ERR_INVALID`). Writes the header, then `image_size` payload bytes (hashed with SHA-256 and CRC32 as they pass), then exactly `tlv_len` TLV bytes. Bytes past the container are rejected with `EOS_ERR_INVALID`, not discarded. |
| `eos_fw_update_bytes_wanted(ctx)` | Container bytes still accepted. While the header is arriving only the header remainder is known, so ask again after each write. Returns 0 when the container is complete, or the context is idle or failed. |
| `eos_fw_update_finalize(ctx, mode)` | Only valid in `EOS_FW_STATE_VERIFY`. Runs the checks below, then calls `eos_fw_request_upgrade(target_slot, mode)`. |
| `eos_fw_update_abort(ctx)` | Zeroes the context and returns it to `EOS_FW_STATE_IDLE`. The slot is not erased again. |
| `eos_fw_update_progress(ctx)` | 0 to 100, counting header, payload and TLV bytes. |
| `eos_fw_update_get_state(ctx)` | `EOS_FW_STATE_IDLE`, `HEADER`, `PAYLOAD`, `TLV`, `VERIFY`, `COMPLETE` or `ERROR`. |

`eos_fw_update_finalize()` checks, in this order (signature before
anti-rollback, see
[ADR-020](adr/ADR-020-install-path-verifies-signature-before-anti-rollback.md)):

1. All `tlv_len` TLV bytes were received (`EOS_ERR_INVALID`).
2. Payload integrity: SHA-256 against `hash[]` when `EOS_IMG_FLAG_HASH_SHA256`
   is set, otherwise CRC32 against the first four bytes of `hash[]`
   (`EOS_ERR_CRC`).
3. Signature: `eos_image_verify_signature()` on every image, whatever
   `sig_type` the header declares. Only a valid Ed25519 signature over the
   92-byte signed header prefix passes (`EOS_ERR_SIGNATURE`, or `EOS_ERR_KEY`
   with no usable key).
4. Anti-rollback: `eos_rollback_read_image_counter()` reads the
   `EOS_TLV_MIN_SEC_VER` counter from the slot (after checking the TLV area
   against `tlv_hash`), and `eos_rollback_verify()` compares it with the device
   floor (`EOS_ERR_ANTI_ROLLBACK`). An image with `tlv_len` 0, or with no
   `EOS_TLV_MIN_SEC_VER` entry, reads as counter 0. A board without a monotonic counter fails
   here with `EOS_ERR_NOT_SUPPORTED` unless the build defines
   `EBLDR_ALLOW_NO_ROLLBACK_COUNTER`. Finalize does not stage or raise the
   floor.
5. `eos_fw_request_upgrade()` records the slot in the boot control block.

Any failure leaves the context in `EOS_FW_STATE_ERROR` with the code in
`ctx->last_error`.

## UART Transports

`eos_fw_transport_update(tp, slot, mode)` runs `ops->init`,
`eos_fw_update_begin()`, `ops->receive`, then `eos_fw_update_finalize()`, and
calls `ops->deinit` on every exit after a successful `ops->init`. A receive
error aborts the update context. Set `tp->ops` to the pointer returned by one
of the `eos_fw_transport_uart_*()` functions below.
Each built-in transport initializes the UART at `tp->baudrate` (115200 when 0).
A transport returns `EOS_OK` only when `eos_fw_update_bytes_wanted()` is 0, so
a transfer that ends inside the container is an error even when the protocol
itself completed. The final ACK only means the bytes were received: finalize
runs after it, so the sender cannot tell from the ACK whether the image was
accepted. The default timeouts below apply when `tp->timeout_ms` is 0.

| Transport | Wire format | Default timeout |
|-----------|-------------|-----------------|
| `eos_fw_transport_uart_raw()` | 4-byte little-endian length, then that many bytes, read in 256-byte chunks. A length of 0 or larger than the slot is answered with NAK (`0x15`) and `EOS_ERR_FULL`. Ends with ACK (`0x06`) or NAK. | 30000 ms per read |
| `eos_fw_transport_uart_xmodem()` | Receiver sends `C`; 128-byte `SOH` blocks with CRC-16; `EOT` ends. Padding in the last block is dropped. A bad block number or CRC is NAK'd, including a retransmission of the previous block (open PRs #267 and #239 ACK it instead); a whole block after the container is complete, or a write error, is answered with `CAN` (`0x18`). | 60000 ms per read |
| `eos_fw_transport_uart_ymodem()` | Receiver sends `C`; block 0 carries the file name and decimal size (required: a missing or zero size is cancelled); data in 128-byte `SOH` or 1024-byte `STX` blocks with CRC-16. A retransmitted previous block is ACK'd but not written again. | 60000 ms per read |

`eos_transport_type_t` also lists `EOS_TRANSPORT_USB_DFU`,
`EOS_TRANSPORT_NETWORK` and `EOS_TRANSPORT_SPI_SLAVE`; no implementation of
those ships in this repository. A custom transport implements
`eos_fw_transport_ops_t` (`include/eos_fw_transport.h`).

## Application Code Example

### Requesting an Update

```c
#include "eos_fw_update.h"
#include "eos_hal.h"

int do_ota_update(const uint8_t *image, size_t image_len)
{
    eos_fw_update_ctx_t ctx;

    /* Erases the target slot; refused if it is the active slot. */
    int rc = eos_fw_update_begin(&ctx, EOS_SLOT_B);
    if (rc != EOS_OK) return rc;

    /* Chunks may be any size; a real download writes them as they arrive. */
    rc = eos_fw_update_write(&ctx, image, image_len);
    if (rc != EOS_OK) {
        eos_fw_update_abort(&ctx);
        return rc;
    }

    /* Integrity, signature and anti-rollback checks, then test boot. */
    rc = eos_fw_update_finalize(&ctx, EOS_UPGRADE_TEST);
    if (rc != EOS_OK) return rc;

    /* Reboot to apply */
    eos_hal_system_reset();
    return EOS_OK; /* unreachable on target */
}
```

Writing the slot directly with `eos_hal_flash_erase()` and
`eos_hal_flash_write()` and then calling `eos_fw_request_upgrade()` also
works, but it skips the install-time checks: `eos_fw_request_upgrade()` only
updates the boot control block. The image is still verified at boot.

### Confirming After Self-Test

```c
#include "eos_fwsvc.h"

int app_startup(void)
{
    if (self_test_passed()) {
        /* Clears EOS_FLAG_TEST_BOOT and resets boot_attempts. */
        eos_fw_confirm_running_image();
    }
    /* Not confirming leaves the slot to roll back once its
     * boot attempts run out (see Rollback Triggers). */
    return 0;
}
```

Stage-1 increments `boot_attempts` before every jump to an application, not
only on test boots. It is reset only by `eos_fw_confirm_running_image()`, a
permanent upgrade request, a rollback, a factory reset, or a recovery `BOOT` command. An application that confirms only when
`eos_fw_is_test_boot()` is true is rolled back after `max_attempts` further
boots. Call `eos_fw_request_recovery()` and reset instead if the image should
stop at recovery mode rather than roll back.

### Firmware Services

Declared in `include/eos_fwsvc.h`. The first call loads the boot control block
and later calls use that cached copy.

| Function | Effect |
|----------|--------|
| `eos_fw_request_upgrade(slot, EOS_UPGRADE_TEST)` | Sets `pending_slot`, `EOS_FLAG_UPGRADE_PENDING` and `EOS_FLAG_TEST_BOOT`. Refuses the active slot. |
| `eos_fw_request_upgrade(slot, EOS_UPGRADE_PERMANENT)` | Makes `slot` active and confirmed, clears the pending and test flags, resets `boot_attempts`. |
| `eos_fw_confirm_running_image()` | `eos_bootctl_confirm()`: confirmed slot = active slot, sets `EOS_FLAG_CONFIRMED`, clears `EOS_FLAG_TEST_BOOT`, resets `boot_attempts`, then calls `eos_rollback_commit()` and ignores its result. |
| `eos_fw_request_recovery()` | Sets `EOS_FLAG_FORCE_RECOVERY`. |
| `eos_fw_factory_reset()` | Sets `EOS_FLAG_FACTORY_RESET`; recovery mode erases both slots and restores the default boot control block on the next boot. |
| `eos_fw_is_test_boot()` / `eos_fw_remaining_attempts()` | Read `EOS_FLAG_TEST_BOOT` and `max_attempts - boot_attempts` (0 outside a test boot). |
| `eos_fw_get_status()` / `eos_fw_get_slot_version()` | Report the cached boot control fields. |

## Boot-Time Activation

On each boot stage-1 (`stage1/main.c`) loads the boot control block, enters
recovery if `EOS_FLAG_FORCE_RECOVERY` or `EOS_FLAG_FACTORY_RESET` is set, scans
both slots (`eos_slot_scan_all()`: header, slot bounds, integrity and
signature), and calls `eos_boot_policy_select()` (`core/boot_policy.c`):

1. If `boot_attempts >= max_attempts`, switch to the other slot if it is
   valid, set `EOS_FLAG_ROLLBACK`, clear `EOS_FLAG_TEST_BOOT` and the pending
   request. If the other slot is not valid, select nothing.
2. Otherwise, if an upgrade is pending and the pending slot is valid, make it
   active, set `EOS_FLAG_TEST_BOOT` and clear the request. `boot_attempts` is
   not reset, so the test boot inherits the count left by earlier boots (open
   PR #274 resets it). An invalid pending slot is cleared and logged.
3. Otherwise boot the active slot if valid, else the other slot (setting
   `EOS_FLAG_ROLLBACK`).
4. With no valid slot, enter recovery.

Before jumping, `eboot_jump_to_app()` (`stage1/jump_app.c`) re-checks slot
bounds, integrity, signature and the anti-rollback counter, stages the counter
with `eos_rollback_stage()`, increments `boot_attempts` and saves the boot
control block. If a check fails, stage-1 enters recovery; it does not try the
other slot.

`max_attempts` defaults to `EOS_MAX_BOOT_ATTEMPTS` (3).

## Rollback Triggers

| Trigger                          | Result                         |
|----------------------------------|--------------------------------|
| Any boot that reaches the application | `boot_attempts` incremented before the jump |
| Reset, crash or watchdog reset before `eos_fw_confirm_running_image()` | Attempt stays counted |
| `boot_attempts` ≥ `max_attempts` | Rollback to the other slot, if it is valid |
| `boot_attempts` ≥ `max_attempts` and other slot invalid | Enter recovery mode |
| Pending slot fails verification  | Request cleared; active slot boots |
| No valid image in active slot    | Fallback to the other slot     |
| No valid image in either slot    | Enter recovery mode            |

## Anti-Tearing Protection

The boot control block (`eos_bootctl_t`, `include/eos_bootctl.h`) is written
to **two separate flash locations** (`bootctl_addr` and `bootctl_backup_addr`
in the board ops). `eos_bootctl_save()` runs:

1. Compute CRC32 of the block (every byte before `crc32`)
2. Erase primary sector
3. Write primary sector
4. Erase backup sector
5. Write backup sector

`eos_bootctl_load()` uses the primary copy if its magic and CRC are valid, then
the backup. If neither is a valid version 2 block, it migrates a valid
version 1 block from either location. If nothing is valid it returns the
defaults (`eos_bootctl_init_defaults()`, Slot A active) with `EOS_ERR_CRC`.
Because the two copies are never erased at the same time, a power loss during
a save leaves at least one valid copy, either the old block or the new one.

## Limitations

- The install path assumes a 156-byte header: the payload is written directly
  after `sizeof(eos_image_header_t)`, and `hdr_size` is not checked while
  streaming. The boot path reads the payload at `hdr_size`. An image with a
  larger `hdr_size` and `tlv_len` 0 installs but does not verify at boot; with
  a TLV area, finalize fails because `eos_rollback_read_image_counter()` looks
  for the area at `hdr_size`.
- Finalize uses the header received over the stream for integrity and
  signature checks; the TLV area is checked against `tlv_hash` only through
  `eos_rollback_read_image_counter()`, which reads it back from flash.
- Encrypted images (`EOS_IMG_FLAG_ENCRYPTED`) are not decrypted by the
  install API or the transports.
