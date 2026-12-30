# tools/

Host-side scripts for building, signing, flashing, recovering and checking
eBoot. All are Python 3 except the EoSim smoke image. Run them from the
repository root; paths below are relative to it.

Third-party packages come from `requirements.txt`:

| Package | Needed by |
|---|---|
| `cryptography` | `sign_image.py` (Ed25519 signing, `--genkey`, `--extract-pubkey`, `--verify`), `eos_sign.py` (all subcommands), `gen_signed_image_fixture.py`, `gen_bootloader_replace_fixture.py`, `gen_fw_update_test_sigs.py` |
| `pyyaml` | `eflash.py` |
| `pyserial` | `uart_recovery.py` |

Every other script uses the standard library only. `gen_image_schema.py` also
needs a host C compiler.

## Index

| Script | Purpose | Used by |
|---|---|---|
| [`imgpack.py`](#imgpackpy) | Wrap a raw binary in an unsigned 156-byte eBoot image header | `tests/unit/test_imgpack.py`, `tests/unit/test_sign_image.py` |
| [`sign_image.py`](#sign_imagepy) | Stamp CRC32, SHA-256 or Ed25519 into an `.eimg` in place; generate keys | `tests/unit/test_sign_image.py` |
| [`eos_sign.py`](#eos_signpy) | Build a signed image with a TLV area from a raw binary | `tests/unit/test_eos_sign_payload_offset.py`; its output is replayed by `tests/unit/test_eos_sign_boot_path.c` |
| [`embed_stage1_hash.py`](#embed_stage1_hashpy) | Emit the stage-1 SHA-256 and size that stage-0 checks | `CMakeLists.txt` (board builds with `EBLDR_VERIFY_STAGE1=ON`); `tests/unit/test_stage1_image_is_verified.py` |
| [`check_stage0_size.py`](#check_stage0_sizepy) | Gate the stm32f4 stage-0 flash headroom | `.github/workflows/build.yml` (Cross-compile STM32F4); `tests/unit/test_stage0_size_gate.py` |
| [`check_production_key.py`](#check_production_keypy) | Refuse an `EBLDR_PRODUCTION_KEY` the verifier could not use | `cmake/ProductionKey.cmake`, `.github/workflows/release.yml`; `tests/unit/test_check_production_key.py` |
| [`check_no_dev_anchor.py`](#check_no_dev_anchorpy) | Refuse release artifacts that embed the RFC 8032 development key | `.github/workflows/release.yml` (every `firmware-*` job); `tests/unit/test_release_workflow_production_key.py` |
| [`eflash.py`](#eflashpy) | One CLI over the board vendors' flashing tools | `CMakeLists.txt` targets `flash`, `flash_stage0`, `flash_info`; `tests/unit/test_eflash_*.py` |
| [`uart_recovery.py`](#uart_recoverypy) | Host client for the stage-1 UART recovery protocol | `tests/unit/test_uart_recovery.py`, `tests/unit/test_boot_log_event_names.py` |
| [`board_ops_status.py`](#board_ops_statuspy) | Report which `eos_board_ops_t` operations each port provides | `tests/unit/test_board_ops_status.py` |
| [`board_memory_map.py`](#board_memory_mappy) | Check each port's memory-map constants for overlaps and range errors | `tests/unit/test_board_memory_map.py` |
| [`gen_image_schema.py`](#gen_image_schemapy) | Generate `configs/image.schema.yaml` from `include/eos_image.h` | `tests/unit/test_image_schema.py` |
| [`gen_ed25519_contract_vectors.py`](#gen_ed25519_contract_vectorspy) | Generate the Ed25519 contract vectors shared with embeddedos-org/eos | Regenerates `tests/vectors/ed25519_contract_vectors.h` (`test_ed25519_contract`) |
| [`gen_signed_image_fixture.py`](#gen_signed_image_fixturepy) | Generate signed application-image fixtures | Regenerates `tests/vectors/signed_image_fixture.h` (`test_eos_sign_boot_path.c`) |
| [`gen_bootloader_replace_fixture.py`](#gen_bootloader_replace_fixturepy) | Generate signed stage-1 replacement fixtures | Regenerates `tests/vectors/bootloader_replace_fixture.h` (`test_bootloader_replace.c`) |
| [`gen_fw_update_test_sigs.py`](#gen_fw_update_test_sigspy) | Sign the header prefixes used by the firmware-update tests | Regenerates `tests/vectors/fw_update_test_sigs.h`; `tests/unit/test_fw_update_test_sigs.py` checks for drift |
| [`eosim-smoke/`](eosim-smoke/README.md) | 16-byte ARM32 image for the EoSim native engine | `.github/workflows/eosim-sanity.yml` (`real-firmware` job) |

The Python tests under `tests/unit/` run in CI through `python3 -m pytest tests/`
in the "Build & Test (Linux x86_64)" job of `.github/workflows/ci.yml`; the C
tests run through `ctest` in the same job and in `.github/workflows/build.yml`.

## Image creation and signing

### imgpack.py

Packs a raw firmware binary into an `.eimg`: the 156-byte `eos_image_header_t`
followed by the payload. The header carries the magic, version
(`EOS_VERSION_MAKE` encoding: 8-bit major, 8-bit minor, 16-bit patch), load and
entry addresses, flags, and a CRC32 of the payload in `hash[]`. It is not
signed; sign it with `sign_image.py`.

```bash
python tools/imgpack.py --input firmware.bin --output firmware.eimg \
    --version 1.0.0 --load-addr 0x08010000 --entry-addr 0x08010000 [--flags 0]
```

| Flag | Meaning |
|---|---|
| `-i`, `--input` | Raw firmware binary (required); 1 byte to 16 MiB |
| `-o`, `--output` | Output `.eimg` (required); written to a temporary file, then renamed |
| `-v`, `--version` | `major.minor.patch` (required); out-of-range components are an error |
| `--load-addr` | Load address, hex (required); 0 means unset |
| `--entry-addr` | Entry address, hex (required); must lie inside `[load, load + size)` when load is non-zero |
| `--flags` | Header flags, hex (default `0`) |

### sign_image.py

Works on an existing `.eimg` and rewrites it in place. It writes no TLV area.

```bash
python tools/sign_image.py --image firmware.eimg --method crc32
python tools/sign_image.py --image firmware.eimg --method sha256
python tools/sign_image.py --image firmware.eimg --method ed25519 --key keys/private.pem
python tools/sign_image.py --image firmware.eimg --verify [--key keys/public.pem]
python tools/sign_image.py --genkey --output keys/
python tools/sign_image.py --extract-pubkey keys/private.pem --output public_key.hex
```

| Flag | Meaning |
|---|---|
| `-i`, `--image` | Image to sign or verify |
| `-m`, `--method` | `crc32`, `sha256` or `ed25519`. `sha256` and `ed25519` set `EOS_IMG_FLAG_HASH_SHA256`; `ed25519` signs the first 92 header bytes (`EOS_IMG_SIGNED_LEN`) |
| `-k`, `--key` | Ed25519 private key (PEM) for signing, public key for `--verify` |
| `--verify` | Verify instead of sign; needs `cryptography` even for an unsigned image |
| `--genkey` | Write `private.pem`, `public.pem` and `public_key.hex` (the value for `-DEBLDR_PRODUCTION_KEY`) to `--output` (default `keys`) |
| `--extract-pubkey` | Write the raw public key of a private key as hex to `--output` (default `public_key.hex`) |
| `-o`, `--output` | Output directory for `--genkey`, output file for `--extract-pubkey` |

The bootloader accepts only `EOS_SIG_ED25519` images (`eos_image_verify_signature()`
in `core/image_verify.c` rejects `crc32` and `sha256` signature types), so the
first two methods produce images that pass integrity checks but are not
bootable.

### eos_sign.py

Builds `[eos_image_header_t][payload][TLV area]` from a raw binary in one step.
The header's `hdr_size` is always 156; `tlv_len` and `tlv_hash` bind the TLV
area inside the signed prefix. The TLV area holds `EOS_TLV_SHA256` and
`EOS_TLV_KEYHASH` entries; it does not write `EOS_TLV_MIN_SEC_VER`, so the
bootloader reads such an image's anti-rollback counter as 0.

```bash
python tools/eos_sign.py keygen [--output eos_key]
python tools/eos_sign.py sign --key private.pem --input firmware.bin --output firmware.signed.bin \
    [--version 0x00010000] [--entry 0x08020000] [--load 0x08020000]
python tools/eos_sign.py verify --key public.pem --input firmware.signed.bin
```

| Subcommand | Flags |
|---|---|
| `keygen` | `--output` key file prefix (default `eos_key`) |
| `sign` | `--key` private key PEM, `--input` binary, `--output` image (all required); `--version`, `--entry`, `--load` as integers (Python `int(x, 0)`, so `0x` prefixes work; defaults `0x00010000`, `0x08020000`, `0x08020000`) |
| `verify` | `--key` public key PEM, `--input` image (both required) |

## Build-time helpers

### embed_stage1_hash.py

Hashes the stage-1 binary and writes a C file defining
`stage1_expected_hash[32]` and `stage1_expected_size`, which
`stage0/jump_stage1.c` compares against before jumping. `CMakeLists.txt` runs it
after `eboot_firmware.bin` is linked, for cross-compiled board builds that have
a stage-1 linker script and `EBLDR_VERIFY_STAGE1=ON`.

```bash
python tools/embed_stage1_hash.py --input build/eboot_firmware.bin --output build/stage1_hash.c [--min-size 4096]
```

| Flag | Meaning |
|---|---|
| `--input` | Stage-1 binary (required) |
| `--output` | C source to write (required) |
| `--min-size` | Smallest image accepted, bytes (default 4096); an empty image is always refused |

### check_stage0_size.py

Measures `text + data` of the stm32f4 stage-0 ELF with `arm-none-eabi-size` and
fails when free space in the 16 KiB region drops below the minimum.
`--explain-overflow` reads a build log instead and, if the linker reported a
region overflow, prints the budget and policy.

```bash
python3 tools/check_stage0_size.py --elf build-arm/ebldr_stage0.elf --min-free 16
python3 tools/check_stage0_size.py --explain-overflow build-arm.log --min-free 16
```

| Flag | Meaning |
|---|---|
| `--elf` | Stage-0 ELF (required unless `--explain-overflow`) |
| `--explain-overflow LOG` | Explain a linker region overflow from a build log |
| `--size`, `--nm` | Tools to use (defaults `arm-none-eabi-size`, `arm-none-eabi-nm`) |
| `--budget` | Region size in bytes (default 16384) |
| `--min-free` | Minimum free bytes (default 16) |
| `--top` | Largest symbols to list, 0 to skip (default 10) |

Exit status: 0 fits with the minimum spare, 1 under the minimum or does not
fit, 2 usage or tool error. `--explain-overflow` always exits 0, whether or not
it finds an overflow; the failed build step is what fails the job.

### check_production_key.py

Checks that a 64-hex-character key decodes to an edwards25519 point in the
prime-order subgroup and is not the RFC 8032 development key, using the same
rule as `core/ed25519_verify.c`. `cmake/ProductionKey.cmake` runs it when
`EBLDR_PRODUCTION_KEY` is set; `release.yml` runs it on the release secret.

```bash
python3 tools/check_production_key.py <64 hex chars>
```

Takes exactly one positional argument and has no `--help`. Exit status: 0
accepted, 1 refused (reason on stderr), 2 wrong number of arguments.

### check_no_dev_anchor.py

Scans files with suffixes `.a .bin .efi .elf .hex .o .obj .uf2` under the given
directories (default `build`) for the 32 bytes of the development public key.
Intel HEX and UF2 files are decoded before searching. Prints one
`::error file=...` line per hit or undecodable file.

```bash
python3 tools/check_no_dev_anchor.py [BUILD_DIR ...]
```

Positional arguments only; there is no `--help` (an argument such as `--help`
is taken as a directory name). Exit status: 0 clean, 1 any hit or undecodable
file. A directory that does not exist is scanned as empty and reports clean.

## Flashing and recovery

### eflash.py

Wraps vendor flash tools (OpenOCD, esptool, uuu, UniFlash and others) behind one
CLI. Board definitions and command templates come from
`configs/flash_tools.yaml`. See also [docs/eflash.md](../docs/eflash.md).

```bash
python tools/eflash.py list
python tools/eflash.py info --board stm32f4
python tools/eflash.py check --board esp32
python tools/eflash.py doctor
python tools/eflash.py flash --board stm32f4 --image build/eboot_firmware.bin --verify --reset
python tools/eflash.py erase --board stm32f4 --yes
```

| Subcommand | Flags |
|---|---|
| `list` | none; prints board, architecture, flash tool and interface |
| `info` | `-b`, `--board` (required) |
| `check` | `-b`, `--board` (required); is the board's tool installed |
| `doctor` | none; checks every tool |
| `flash` | `-i`, `--image` (required); `-b`, `--board` (auto-detected from `build/` if omitted); `-a`, `--address` hex override; `-p`, `--port` serial port; `-d`, `--device` disk device; `-m`, `--mount` SD card mount (RPi4); `--verify`; `--reset`; `--dry-run` |
| `erase` | `-b`, `--board` (required); `-p`, `--port`; `-y`, `--yes` skip the prompt; `--dry-run` |

### uart_recovery.py

Talks to a device in stage-1 recovery mode (`core/recovery.c`) over a serial
port.

```bash
python tools/uart_recovery.py --port COM3 ping
python tools/uart_recovery.py --port /dev/ttyUSB0 --secret-hex <64 hex> upload --slot A --image firmware.eimg
```

| Option | Meaning |
|---|---|
| `-p`, `--port` | Serial port (required) |
| `-b`, `--baud` | Baud rate (default 115200) |
| `--secret-hex` | 32-byte recovery secret as hex (default: `EBOOT_RECOVERY_SECRET_HEX`) |

| Command | Flags | Notes |
|---|---|---|
| `ping`, `info`, `reset` | none | No authentication |
| `erase`, `verify`, `boot` | `-s`, `--slot` `A` or `B` (required) | Authenticate first |
| `upload` | `-s`, `--slot`, `-i`, `--image` (required) | Authenticate, erase, write, verify |
| `factory-reset` | none | Authenticate first |
| `log` | `--start` (default 0), `--count` (default 8) | Authenticate first |

For the authenticated commands the client answers the device's AUTH challenge
with `SHA-256(challenge || secret)` and exits 1 without a secret. The device
issues a challenge only if the board provides `rng_get`, and no board under
`boards/` does today, so those commands fail on in-tree boards.

## Board port reports

### board_ops_status.py

Reads the operation list from `include/eos_hal.h` and every
`boards/*/board_*.c` ops table, classifies each (board, operation) pair as
`absent`, `code`, `ok-stub`, `err-stub`, `no-op`, `const` or `extern`, and
writes `docs/board-ops-status.json` and `docs/board-ops-status.md`. "code" means
the port has a function body that is not a recognised stub, not that it works.

```bash
python3 tools/board_ops_status.py            # rewrite the two docs files
python3 tools/board_ops_status.py --check    # exit 1 if they are out of date
```

### board_memory_map.py

Evaluates the memory-map fields of every port's ops table (flash, slots,
recovery, boot control, log, bootloader) and reports `unevaluated`,
`truncated`, `flash-wraps`, `outside-flash`, `overlap` and `inside` findings.
Known findings are listed in the script's `KNOWN` table (empty on master).

```bash
python3 tools/board_memory_map.py            # print findings
python3 tools/board_memory_map.py --check    # exit 1 unless findings equal KNOWN
```

## Generators for committed files

Each writes a file that is committed; rerunning on an unchanged format
reproduces it byte for byte.

### gen_image_schema.py

Compiles a probe against `include/eos_image.h` and writes
`configs/image.schema.yaml` from the offsets, sizes and constants the compiler
reports. `tests/unit/test_image_schema.py` fails on drift.

```bash
python tools/gen_image_schema.py [--out configs/image.schema.yaml] [--cc gcc]
```

`--cc` defaults to `$CC`, then `cc`.

### gen_ed25519_contract_vectors.py

Emits the 76 Ed25519 accept/reject vectors shared with embeddedos-org/eos.
`tests/unit/test_ed25519_contract.c` recomputes their digest and compares it with
a pinned value.

```bash
python3 tools/gen_ed25519_contract_vectors.py -o tests/vectors/ed25519_contract_vectors.h
```

Takes only `-o`/`--output FILE`; without it, writes to stdout.

### gen_signed_image_fixture.py

Emits signed application images built with `eos_sign.py`'s layout (and the old,
refused TLV-before-payload layout) for `tests/unit/test_eos_sign_boot_path.c`.

```bash
python3 tools/gen_signed_image_fixture.py > tests/vectors/signed_image_fixture.h
```

### gen_bootloader_replace_fixture.py

Emits signed stage-1 images for the bootloader-replacement tests: `GOOD`,
`CRC_ONLY` and `WRONG_BOARD` variants, with `EOS_TLV_MIN_SEC_VER` and
`EOS_TLV_TARGET` TLVs.

```bash
python3 tools/gen_bootloader_replace_fixture.py > tests/vectors/bootloader_replace_fixture.h
```

### gen_fw_update_test_sigs.py

Signs the header prefixes that `tests/unit/test_fw_update.c` and
`tests/unit/test_fw_transport.c` stream through `eos_fw_update_finalize()`.

```bash
python3 tools/gen_fw_update_test_sigs.py > tests/vectors/fw_update_test_sigs.h
```

The three fixture generators take no arguments and sign with fixed, published
keys: `gen_bootloader_replace_fixture.py` and `gen_fw_update_test_sigs.py` use
the RFC 8032 section 7.1 TEST 1 key, and `gen_signed_image_fixture.py` uses the
seed `bytes(range(32))`. The fixtures test the verification logic, never a
production key.

## EoSim smoke image

[`eosim-smoke/`](eosim-smoke/README.md) holds `smoke.s`, four ARM32 instructions
that the EoSim native engine runs to a clean halt. Build and run steps are in
its README.
