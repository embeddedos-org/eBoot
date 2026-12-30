# UART Recovery Protocol

Recovery mode is a UART command loop that lets a host erase, write, verify
and select firmware slots, read the boot log, and factory-reset a device that
cannot boot or has been told to stop in recovery. It is implemented in
[`core/recovery.c`](../core/recovery.c) (`eos_recovery_enter()`), entered from
stage-0 and stage-1, and driven from the host by
[`tools/uart_recovery.py`](../tools/uart_recovery.py).

This page is the wire-level reference. The command table in
[architecture.md](architecture.md#recovery-protocol-uart) is a summary of it.

## Entering Recovery

`eos_recovery_enter()` is called in these cases:

| Caller | Condition |
|--------|-----------|
| Stage-0 (`stage0/jump_stage1.c`) | `ebldr_recovery_triggered()` (`stage0/recovery_entry.c`) is true: the board's recovery pin is asserted (`eos_hal_recovery_pin_asserted()`), or `EOS_FLAG_FORCE_RECOVERY` or `EOS_FLAG_FACTORY_RESET` is set in the boot control block |
| Stage-0 | A pending stage-1 replacement reports `EOS_ERR_NO_IMAGE` (stage-1 may be partial) |
| Stage-0, with `EBLDR_VERIFY_STAGE1` | The embedded stage-1 size is 0, a flash read error while hashing stage-1, or a hash mismatch |
| Stage-0 | The board has no jump op, or the jump returns |
| Stage-1 (`stage1/main.c`) | `EOS_FLAG_FORCE_RECOVERY` or `EOS_FLAG_FACTORY_RESET` is set |
| Stage-1 | No slot can be selected, or the jump to the application returns |

Exhausted boot attempts are not a recovery trigger: they make stage-1 roll
back to the other slot (see [update-flow.md](update-flow.md)). Application
firmware requests recovery with `eos_fw_request_recovery()` or
`eos_fw_factory_reset()`.

On entry `eos_recovery_enter()`:

1. Initializes the UART at 115200 baud (`RCVR_BAUD_RATE`). If `uart_init` is
   missing or fails, the session has no transport.
2. Appends `EOS_LOG_RECOVERY_ENTER` with detail 0, or
   `EOS_RECOVERY_NO_TRANSPORT` (1) without a transport.
3. Clears `EOS_FLAG_FORCE_RECOVERY` and saves the boot control block with the
   current log head. Without a transport it saves only if that clears a
   recovery request that was set.
4. If `EOS_FLAG_FACTORY_RESET` is set, performs the factory reset (see
   [FACTORY](#0x09-factory)); on success the flag is cleared with the rest of
   the block, on failure it stays set and the reset is retried next boot.
5. Resets the authentication state and enters the command loop, which does
   not return.

In the loop the watchdog is fed before each receive. Without a transport it is
not fed and no command is handled, so a board with a watchdog resets and tries
to boot again.

## Framing

Every request starts with an 8-byte packet. The device waits up to 5000 ms
(`RCVR_TIMEOUT_MS`) for it; a timeout or receive error is ignored and the wait
starts again.

| Offset | Size | Field | Meaning |
|-------:|-----:|-------|---------|
| 0 | 1 | `cmd` | Command code |
| 1 | 1 | `slot` | `0` = slot A, `1` = slot B |
| 2 | 2 | `len` | Length (`WRITE`) or entry count (`LOG`) |
| 4 | 4 | `offset` | Byte offset in the slot (`WRITE`) or start index (`LOG`) |

`rcvr_packet_t` is packed and read in the target's byte order;
`tools/uart_recovery.py` packs it little-endian (`struct.pack('<BBHI', ...)`).
Fields a command does not use are ignored.

There is no checksum, sequence number or length prefix on packets or data.
Every reply begins with one status byte:

| Byte | Name | Meaning |
|-----:|------|---------|
| `0xAA` | ACK (`RCVR_ACK`) | Accepted or succeeded |
| `0x55` | NACK (`RCVR_NACK`) | Refused or failed |

The protocol carries no error codes beyond ACK and NACK. The reason for an
authentication failure is recorded in the boot log (see [LOG](#0x07-log)).

## Commands

| Code | Name | Auth | Request | Reply |
|-----:|------|:----:|---------|-------|
| `0x01` | PING | no | packet | 5 bytes: `AA 'E' 'O' 'S' <EOS_BOOTCTL_VERSION>` (currently 2) |
| `0x02` | INFO | no | packet | 22 bytes (below), or NACK if the board has no ops |
| `0x03` | ERASE | yes | packet with `slot` | ACK, or NACK for a bad slot or erase failure |
| `0x04` | WRITE | yes | packet with `slot`, `len`, `offset`; then `len` data bytes | Two status bytes (below) |
| `0x05` | VERIFY | yes | packet with `slot` | ACK if the slot image passes, else NACK |
| `0x06` | BOOT | yes | packet with `slot` | ACK, then the device resets; NACK for a bad slot or save failure |
| `0x07` | LOG | yes | packet with `offset` = start index, `len` = count | Header and entries (below) |
| `0x08` | RESET | no | packet | ACK, then the device resets |
| `0x09` | FACTORY | yes | packet | ACK, or NACK if a step failed |
| `0x10` | AUTH | no | packet (see [Authentication](#authentication)) | Challenge or status |
| other | | | | NACK |

A command marked "yes" sent before authentication is answered with a single
NACK and not executed.

### 0x01 PING

Returns ACK, the ASCII bytes `EOS`, and the boot control format version.

### 0x02 INFO

```text
offset 0   1 byte   0xAA
offset 1   uint32   flash_size
offset 5   uint32   slot_a_addr
offset 9   uint32   slot_a_size
offset 13  uint32   slot_b_addr
offset 17  uint32   slot_b_size
offset 21  1 byte   caps: bit 0 RCVR_CAP_RNG (board has rng_get),
                          bit 1 RCVR_CAP_OTP (board has otp_read)
```

The 32-bit fields are little-endian regardless of the target. INFO is
unauthenticated on purpose, so that a board on which authentication is
impossible (no entropy source) can be identified before trying
([ADR-021](adr/ADR-021-recovery-info-stays-unauthenticated.md)).

### 0x03 ERASE

Erases the whole slot with `eos_slot_erase()`. Only slots A and B are
accepted.

### 0x04 WRITE

1. The device checks `slot` (A or B), `len` (1 to 256, `RCVR_WRITE_CHUNK`) and
   that `offset + len` lies inside the slot without address wrap
   (`eos_recovery_write_in_range()`); a slot the board leaves unmapped
   (address 0) is refused. Failure: NACK, and no data is read.
2. The device sends ACK ("ready").
3. The host sends exactly `len` bytes. The device waits up to 5000 ms; on
   timeout it sends NACK.
4. The device writes them to `slot_addr + offset` with `eos_hal_flash_write()`
   and sends ACK, or NACK if the write fails.

WRITE does not erase. Erase the slot first; on NOR flash, writing over
unerased bytes does not produce the data sent.

### 0x05 VERIFY

Runs the same checks as the boot path, without the anti-rollback check:
`eos_image_parse_header()`, `eos_image_fits_slot()`,
`eos_image_verify_integrity()` and `eos_image_verify_signature()` (Ed25519
only). ACK means all passed.

### 0x06 BOOT

Sets `active_slot` to `slot`, clears `pending_slot`, `boot_attempts`,
`EOS_FLAG_FORCE_RECOVERY` and `EOS_FLAG_FACTORY_RESET`, saves the boot control
block, sends ACK and resets. It does not verify the slot first; send VERIFY
before BOOT. Stage-1 still verifies the image on the next boot.

### 0x07 LOG

`len` is the number of entries wanted (0 means 8; more than 8 is capped at
8, `RCVR_LOG_MAX_ENTRIES`); `offset` is the index of the first one. The device
collects the written entries of the 32-entry ring (`EOS_BOOT_LOG_MAX`),
oldest first, skipping slots whose event word is `0` or `0xFFFFFFFF`.

```text
1 byte    0xAA
uint16    count (little-endian), 0 if offset >= number of entries
count x 16 bytes, each eos_boot_log_entry_t:
          uint32 timestamp, uint32 event, uint32 slot, uint32 detail
```

The entries are sent as raw structs in the target's byte order. If reading
the log fails the reply is a single NACK.

Event codes are the `EOS_LOG_*` values in `include/eos_types.h`. Those written
by recovery itself:

| Event | Value | Detail |
|-------|------:|--------|
| `EOS_LOG_RECOVERY_ENTER` | `0x06` | 0, or `EOS_RECOVERY_NO_TRANSPORT` (1) |
| `EOS_LOG_FACTORY_RESET` | `0x0A` | 0 |
| `EOS_LOG_FACTORY_RESET_FAILED` | `0x0D` | `EOS_FACTORY_RESET_FAIL_ERASE_A` (1), `_ERASE_B` (2), `_SAVE` (3) |
| `EOS_LOG_AUTH_SUCCESS` | `0x20` | 0 |
| `EOS_LOG_AUTH_FAIL` | `0x21` | failure count (wrong response, or OTP unreadable) |
| `EOS_LOG_AUTH_UNPROVISIONED` | `0x22` | failure count (secret all `0x00` or all `0xFF`) |
| `EOS_LOG_AUTH_NO_ENTROPY` | `0x23` | failure count (`rng_get` missing or failed) |

### 0x08 RESET

Sends ACK and calls `eos_hal_system_reset()`. Needs no authentication.

### 0x09 FACTORY

Erases slot A, then slot B, then writes the default boot control block
(`eos_bootctl_init_defaults()`, slot A active), feeding the watchdog before
each step. The first failing step ends the command: NACK, and an
`EOS_LOG_FACTORY_RESET_FAILED` entry naming the step. On success:
`EOS_LOG_FACTORY_RESET` and ACK. The device does not reset afterwards.

## Authentication

ERASE, WRITE, VERIFY, BOOT, LOG and FACTORY require an authenticated session.
Authentication is a challenge-response over a 32-byte shared secret stored in
OTP at offset `0x180`. The response is `SHA-256(challenge || secret)`; despite
the comment in `core/recovery.c`, it is not HMAC.

The exchange takes **two** AUTH packets:

```text
host -> device   AUTH packet (10 00 00 00 00 00 00 00)
device -> host   AA + 32-byte challenge          (state: challenge sent)
host -> device   AUTH packet again
host -> device   32-byte response = SHA-256(challenge || secret)
device -> host   AA (authenticated) or 55
```

The first AUTH asks `eos_hal_rng_get()` for a 32-byte challenge. If the board
has no entropy source or the call fails, the device sends NACK, logs
`EOS_LOG_AUTH_NO_ENTROPY` and counts a failure; there is no fallback
challenge. A second AUTH packet makes the device read the 32-byte response
(timeout 5000 ms, NACK on timeout). It then reads the secret from OTP and
refuses (NACK) if the read fails or the secret is all `0x00` or all `0xFF`
(unprovisioned), compares the response in constant time, and replies ACK or
NACK. Any failure returns the session to the start, so the next attempt needs
a fresh challenge.

Rate limiting: after *n* failures (1 to 5) each further AUTH packet waits
`1000 * 2^(n-1)` ms before it is processed, feeding the watchdog while it
waits. From 5 failures on, every AUTH is answered with NACK after the wait.
The counter and the authenticated state are reset only when recovery is
entered again, that is, after a reset.

Once authenticated, the session stays authenticated for every later command
until the device resets. Commands are not individually authenticated, so
anyone who can send bytes on the UART after a successful AUTH can issue
commands.

## Host Tool

`tools/uart_recovery.py` needs `pyserial` (`requirements.txt`). It opens the
port with a 5 s timeout.

```text
python tools/uart_recovery.py --port PORT [--baud 115200] [--secret-hex HEX] COMMAND
```

| Command | Arguments | Packets sent |
|---------|-----------|--------------|
| `ping` | | PING |
| `info` | | INFO |
| `reset` | | RESET |
| `factory-reset` | | AUTH, FACTORY |
| `erase` | `--slot A\|B` | AUTH, ERASE |
| `upload` | `--slot A\|B --image FILE` | AUTH, ERASE, WRITE in 256-byte chunks, VERIFY |
| `verify` | `--slot A\|B` | AUTH, VERIFY |
| `boot` | `--slot A\|B` | AUTH, BOOT |
| `log` | `[--start N] [--count N]` | AUTH, LOG |

Commands that need authentication take the secret as 64 hex characters from
`--secret-hex` or the `EBOOT_RECOVERY_SECRET_HEX` environment variable. The
process exits 0 on success and 1 on failure. `info` refuses a 24-byte reply,
which is the unpacked layout of firmware older than the 22-byte format.
`log` names known event codes and the factory-reset failure steps.

```bash
python tools/uart_recovery.py --port /dev/ttyUSB0 info
export EBOOT_RECOVERY_SECRET_HEX=<64 hex characters>
python tools/uart_recovery.py --port /dev/ttyUSB0 upload --slot A --image firmware.eimg
python tools/uart_recovery.py --port /dev/ttyUSB0 boot --slot A
```

**Known mismatch.** `RecoveryClient.authenticate()` sends one AUTH packet and
then the 32-byte response, without the second AUTH packet the firmware
expects. The device reads the response as four 8-byte packets and handles
each by its first byte, which is effectively random: usually a NACK (an
unknown code, or a command that needs authentication), but a byte that
happens to be PING, INFO, RESET or AUTH is handled as that command. The
session never becomes authenticated, so with the current firmware the tool's
authenticated commands (`erase`, `upload`, `verify`, `boot`, `log`,
`factory-reset`) fail; `ping`, `info` and `reset` work. Open PR #275 changes
the tool to send the second AUTH packet. `tests/unit/test_uart_recovery.py` pins the tool's one-packet sequence and
`tests/unit/test_recovery.c` pins the firmware's two-packet sequence, so both
suites pass.

## Relation to the XMODEM/YMODEM Transports

The recovery protocol does not use XMODEM or YMODEM. Those are separate
receivers in [`core/fw_transport_uart.c`](../core/fw_transport_uart.c)
(`eos_fw_transport_uart_raw()`, `eos_fw_transport_uart_xmodem()`,
`eos_fw_transport_uart_ymodem()`, declared in
[`include/eos_fw_transport.h`](../include/eos_fw_transport.h)) that feed the
streaming install API through `eos_fw_transport_update()`. Recovery mode does
not call them, and `tools/uart_recovery.py` does not speak them. Their wire
formats are documented in the comments of `core/fw_transport_uart.c`.

## Limitations

- Only slots A and B can be erased, written, verified or booted.
- No integrity check on packets or data; a corrupted byte on the line is
  written as received. VERIFY afterwards catches a damaged image.
- WRITE accepts any bytes and VERIFY does not apply the anti-rollback check;
  stage-1 applies it before booting.
- Authentication protects the session start only, and the secret is a single
  device-wide value in OTP.
