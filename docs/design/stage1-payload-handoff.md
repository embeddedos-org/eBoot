# Stage-1 → payload handoff contract

Contract version: tied to `EOS_IMAGE_HDR_VERSION` **2** (`include/eos_image.h`).
Source of truth for the image format: `include/eos_image.h`, mirrored as
generated `configs/image.schema.yaml` (regenerate with
`python tools/gen_image_schema.py`; `tests/unit/test_image_schema.py` fails
CI on drift). Implementation: `stage1/jump_app.c` (`eboot_jump_to_app()`).
Architecture overview: `docs/architecture.md` ("Boot Flow").

Before this document existed, the handoff lived only implicitly in the
control flow of `jump_app.c`, and eos — the payload — had no consumer of the
image header at all. A payload author had nothing to build against except
reverse-engineering the bootloader. This document is the contract; if the
code and this document ever disagree, the code is what ships, and the
disagreement is a bug to file, not a reading to argue about.

## 1. Image layout on flash

An image in a slot is laid out contiguously from the slot base address:

```
slot base
  ├── 156-byte header  (eos_image_header_t; EOS_IMAGE_HDR_VERSION 2)
  ├── payload          (image_size bytes, starting at base + hdr_size)
  └── TLV area         (tlv_len bytes, following the payload; 0 = none)
```

`hdr_size` is 156. The signature covers the first 92 bytes of the header
(`EOS_IMG_SIGNED_LEN`) — magic through `tlv_hash` — not `hash[]` alone.
`hash[]` is the SHA-256 of exactly `image_size` payload bytes. `tlv_hash[]`
is the truncated SHA-256 (224-bit) of the TLV area and sits inside the signed
prefix, so a TLV-declared value such as `EOS_TLV_MIN_SEC_VER` is
trustworthy enough to gate anti-rollback on. v1 images, which signed
`hash[]` only, do not verify under v2 and must be re-signed.

## 2. Pre-jump gates, in order

`eboot_jump_to_app()` jumps only after every gate below passes, in this
order. Any failure returns an error and no jump happens (see §5).

1. **Parse** — `eos_image_parse_header(slot_base, &hdr)` reads the header.
   A slot with no parseable header is not an image.
2. **Fit** — `eos_image_fits_slot(&hdr, slot_size)` proves the header +
   payload + TLV area fit completely inside the slot, before any
   verification reads beyond the slot.
3. **Integrity** — `eos_image_verify_integrity(&hdr, slot_base)` checks the
   payload hash (SHA-256 when `EOS_IMG_FLAG_HASH_SHA256` is set; clearing
   that flag downgrades integrity checking to forgeable CRC32).
4. **Signature** — `eos_image_verify_signature(&hdr)` verifies the Ed25519
   (or ECDSA) signature over the 92-byte signed prefix.
5. **Anti-rollback** — `eos_rollback_read_image_counter()` reads the
   authenticated TLV counter (`EOS_TLV_MIN_SEC_VER`, *not* `image_version`:
   firmware versions and OTP security counters are different scales), and
   `eos_rollback_verify()` compares it against the device monotonic
   counter. Below the floor is rejected.
6. **Stage** — `eos_rollback_stage()` raises the staged counter, once the
   image is confirmed good and not before.
7. **Bookkeeping** — boot attempts are incremented
   (`eos_bootctl_increment_attempts()`), the boot-log head is copied into
   the boot-control block, and the boot-control block is saved
   (`eos_bootctl_save()`). A failed save is a failed handoff, not a jump.
8. **Watchdog** — `eos_hal_watchdog_feed()`.
9. **MPU lockdown** — the MPU is initialised, set to the default locked-down
   configuration, and applied (`eos_mpu_init()` / `eos_mpu_set_default()` /
   `eos_mpu_apply()`), restricting bootloader memory before the jump.

## 3. Entry-address rule

The jump target is the first non-zero of:

1. `hdr.entry_addr` — the entry point, authenticated as part of the signed
   prefix;
2. `hdr.load_addr` — the load address;
3. `slot_base + hdr.hdr_size` — the on-flash payload.

Copy-to-RAM images may enter at an offset inside the loaded image: the
entry point is where execution starts, not necessarily where the image was
loaded. Whatever the target, it comes from the signed header (or from the
slot layout in case 3) — never from an unsigned source.

## 4. State at handoff

When the payload's entry point starts executing, stage-1 guarantees:

- **Interrupts are disabled** and pending IRQs are cleared
  (`eos_hal_disable_interrupts()`).
- **Peripherals are de-initialised** (`eos_hal_deinit_peripherals()`). The
  payload must not assume any peripheral state left by the bootloader.
- **The HAL jump has established the payload stack pointer and branched to
  its reset vector** (`eos_hal_jump()`): the payload starts at its reset
  handler, with its own vector table and stack.
- **The MPU default lockdown from §2 step 9 is applied.** Bootloader memory
  is restricted; the payload runs under that configuration until it sets up
  its own.
- **Boot attempts have already been incremented and the boot-control block
  saved**, with the current boot-log head recorded. The payload's own
  confirm-or-rollback decision (see `docs/architecture.md`, "Rollback
  Sequence") is what stops a later rollback, not the jump itself.
- **The watchdog has been fed once, immediately before the jump.** The
  payload owns watchdog servicing from its first instruction.

What stage-1 does **not** guarantee: any clock, peripheral, or memory
configuration beyond the above; any register contents; or that the image
will still be there later — the payload must not assume the slot contents
are immutable after boot (a firmware update may target the other slot, and
the payload's own slot is its to manage through the update path).

## 5. Failure semantics

If any gate in §2 fails, stage-1:

- appends `EOS_LOG_IMAGE_INVALID` with the failing return code to the boot
  log,
- returns the error to the stage-1 boot policy **without jumping**.

No partial handoff exists: there is no state in which the payload has
started but the gates did not all pass. What happens next — trying the
other slot, rolling back, or entering recovery — is the boot policy's
decision, not part of this contract.

## 6. Versioning and change rules

- The contract version is the header format version. A change to
  `eos_image_header_t` is a contract change: it requires regenerating
  `configs/image.schema.yaml`, updating this document, and a
  `Contract-change: yes` note in the pull request.
- The signed prefix (`EOS_IMG_SIGNED_LEN` = 92) and the field offsets are
  pinned by `_Static_assert`s in `include/eos_image.h` and by
  `tests/unit/test_image_abi.c`; the schema is pinned to the header by
  `tests/unit/test_image_schema.py`. A change that moves a field, renames
  a signature type, or changes a flag value turns the test suite red on
  purpose.
- The ebuild vendored copy of this repo is pinned by the ebuild plan's
  de-vendor program item; this contract is what it pins to. eos has no
  consumer of the image header yet — when one lands, it consumes this
  contract, not a second copy of it.

## 7. Explicitly not covered

- **TLV semantics beyond the anti-rollback counter.** The TLV area's
  contents are defined by the TLV types; only the counter's role in the
  handoff is contracted here.
- **The stage-0 → stage-1 handoff.** That jump (reset vector → stage-1
  entry) is a separate contract and is not described here.
- **The recovery and firmware-update transports.** How an image arrives in
  a slot is the update path's business; this contract starts at a slot
  that already holds an image.
