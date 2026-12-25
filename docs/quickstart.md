# eboot Quickstart

Build the eboot bootloader for a board, sign an image for it and flash it.

---

## What is eboot?

eboot is a two-stage bootloader that provides:
- **Staged boot:** Stage-0 (minimal init, Stage-1 hash check) → Stage-1 (boot manager)
- **Secure boot:** Ed25519 signature verification over the image header
- **A/B slot management:** Dual firmware slots for safe OTA updates
- **Anti-rollback:** a security counter checked against a monotonic counter
- **Recovery:** failover to the other slot, and a UART recovery mode

Hardware support is uneven; see the Status section of the
[README](../README.md) and [board-ops-status.md](board-ops-status.md) before
picking a board.

## Prerequisites

```bash
# ARM toolchain (for ARM targets), CMake and Python 3
sudo apt install gcc-arm-none-eabi cmake python3

# Python packages for the host tools (sign_image.py needs cryptography)
python3 -m pip install -r requirements.txt
```

---

## Build

Only two ports ship the linker scripts that a firmware image needs:
`stm32f4` (`toolchains/arm-none-eabi.cmake`) and `cortex_r5`
(`toolchains/arm-none-eabi-r5.cmake`). The example uses `stm32f4`.

```bash
cd eBoot

# Configure for your board. Debug uses the RFC 8032 test key as the trust
# anchor: bring-up only, never ship it. Any other build type needs
# -DEBLDR_PRODUCTION_KEY (see "Signing Firmware Images" below).
cmake -B build -DEBLDR_BOARD=stm32f4 -DCMAKE_BUILD_TYPE=Debug \
      -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake

# Build
cmake --build build
```

This produces, in `build/`:

| File | What it is |
|------|------------|
| `ebldr_stage0.elf`, `ebldr_stage0.bin`, `ebldr_stage0.map` | Stage-0, linked by `boards/stm32f4/stm32f4_stage0.ld` at `0x08000000` |
| `eboot_firmware.elf`, `eboot_firmware.bin` | Stage-1, linked by `boards/stm32f4/stm32f4_stage1.ld` at `0x08004000` |

The build runs `tools/embed_stage1_hash.py` to compile the SHA-256 of
`eboot_firmware.bin` into Stage-0 (`EBLDR_VERIFY_STAGE1`, on by default).

Any other port under `boards/` configures, but builds only static libraries;
cross compiled, it needs `-DEBLDR_VERIFY_STAGE1=OFF` because there is no
Stage-1 image to hash. Every option is listed in the README's
[Build options](../README.md#build-options) table.

## Flash

The cross build adds three targets when Python 3 is found. They call
`tools/eflash.py`, which runs the vendor tool configured for the board in
`configs/flash_tools.yaml` (OpenOCD with an ST-Link for `stm32f4`):

```bash
cmake --build build --target flash_info    # eflash.py info  --board stm32f4
cmake --build build --target flash_stage0  # eflash.py flash --board stm32f4 --image build/ebldr_stage0.bin
cmake --build build --target flash         # eflash.py flash --board stm32f4 --image build/eboot_firmware.bin --verify --reset
```

Neither `flash` nor `flash_stage0` passes `--address`, so `eflash.py` uses the board's
`flash_address` from `configs/flash_tools.yaml` (`0x08000000` for
`stm32f4`) for both images. Stage-1 is linked at `0x08004000`, so flash it
by hand with the address instead:

```bash
python3 tools/eflash.py flash --board stm32f4 \
    --image build/eboot_firmware.bin --address 0x08004000 --verify --reset
```

`python3 tools/eflash.py list` shows the boards and tools `eflash.py` knows,
and `python3 tools/eflash.py doctor` reports which tools are installed.

## Supported Boards

`EBLDR_BOARD` accepts all 83 directory names under `boards/`. These are the
two that link firmware images today:

| Board | Architecture | Toolchain file | Flash tool (`configs/flash_tools.yaml`) |
|-------|-------------|----------------|------------------------------------------|
| `stm32f4` | ARM Cortex-M4F | `arm-none-eabi.cmake` | OpenOCD / ST-Link |
| `cortex_r5` | ARM Cortex-R5 | `arm-none-eabi-r5.cmake` | OpenOCD / J-Link |

`stm32f4` is the most complete port and the only one with OTP, a monotonic
counter, debug lock and bootloader write protection.

---

## Flash Layout

Each port defines its layout in `boards/<board>/board_<board>.h`. For
`stm32f4` (1 MB of flash, `boards/stm32f4/board_stm32f4.h`):

```
Address      Size     Region
----------   ------   ------------------------------
0x08000000    16 KB   Stage-0
0x08004000    48 KB   Stage-1
0x08010000    64 KB   Boot log
0x08020000   256 KB   Slot A (primary firmware)
0x08060000   256 KB   Slot B (update slot)
0x080A0000   128 KB   Recovery image
0x080C0000   128 KB   Boot control (primary)
0x080E0000   128 KB   Boot control (backup)
```

Other ports use different addresses and sizes; the constants of every port
are checked for consistency by `python3 tools/board_memory_map.py --check`.

## Generating Flash Layout Headers

```bash
python3 scripts/generate_config.py configs/example_boot.yaml _generated
```

This reads a `boot.yaml` in the format of `configs/boot.schema.yaml` and
produces:
- `eboot_generated_layout.h` — C header with flash region addresses and sizes
- `eboot_generated_memory.ld` — linker `MEMORY` definitions for the regions

`configs/example_boot.yaml` describes the `stm32f4` layout above. The CMake
build does not include these generated files; the board headers above are
what the build uses.

## Signing Firmware Images

```bash
cd eBoot/tools

# Generate an Ed25519 keypair (first time only).
# Writes keys/private.pem, keys/public.pem and keys/public_key.hex -- the
# 64-hex-character value the bootloader build takes as its trust anchor.
python3 sign_image.py --genkey --output keys/

# Build the bootloader with THAT key as its trust anchor. Without
# EBLDR_PRODUCTION_KEY a board build keeps the RFC 8032 test key, whose
# private half is public -- and a release-shaped build refuses to configure
# rather than let that happen silently. Full lifecycle: docs/key_lifecycle.md.
cmake -B build -DEBLDR_BOARD=<board> -DCMAKE_BUILD_TYPE=Release \
      -DEBLDR_PRODUCTION_KEY=$(cat keys/public_key.hex)

# Pack a raw firmware binary into an .eimg container. imgpack refuses what
# the bootloader refuses (core/image_verify.c): an input that is empty or
# over 16 MiB (16777216 bytes), checked before it is read; addresses or
# flags that do not fit 32 bits; and, when --load-addr is non-zero, a load
# address + size past 0xFFFFFFFF or an --entry-addr outside
# [load-addr, load-addr + size). --load-addr 0 means "unset" and skips the
# entry check, as the bootloader does.
python3 imgpack.py --input firmware.bin --output firmware.eimg \
    --load-addr 0x08020000 --entry-addr 0x08020100 --version 1.0.0

# Sign it. This also sets the SHA-256 flag and marks the header as v2.
python3 sign_image.py --image firmware.eimg --method ed25519 \
    --key keys/private.pem

# Verify before flashing: recomputes the payload hash and checks the
# signature over the header prefix.
python3 sign_image.py --image firmware.eimg --verify --key keys/public.pem
```

Run the `cmake` line from the repository root, with the toolchain file for
the board added; from there the key file is `tools/keys/public_key.hex`. The
configure checks the key with `tools/check_production_key.py` and fails
without Python 3.

The signature covers the first 92 bytes of the header — every field the
bootloader acts on, including `load_addr`, `entry_addr`, `image_size` and
`flags` — not just the payload hash. Editing any of them invalidates it.
Images signed under the v1 format (signature over `hash[]` alone) must be
re-signed.

## Boot Flow

```
Power On
   |
   v
Stage-0 (stage0/)
   |-- Register board HAL, board early init (clocks, flash latency)
   |-- Lock debug and program bootloader write protection
   |   (boards that provide them; skipped in a Debug board build)
   |-- Start watchdog, load boot control block, open boot log
   |-- Enter recovery if requested
   |-- Run a pending Stage-1 replacement, if any
   |-- Verify Stage-1 SHA-256 against the build-time hash
   |-- Jump to Stage-1
   v
Stage-1 (stage1/)
   |-- Load boot control block, open boot log
   |-- Enter recovery if requested
   |-- Scan slots A and B
   |-- Select the boot slot (boot policy, failover)
   |-- Verify payload SHA-256 and Ed25519 signature, check anti-rollback
   |-- Jump to application
   |-- Enter recovery if no slot boots
   v
Application (Slot A or B)
   |-- Your firmware runs here
```

## Next Steps

- [Security Documentation](security.md) — key management, chain of trust
- [Key Lifecycle](key_lifecycle.md) — generating, storing and rotating keys
- [Memory Map](memory-map.md) — detailed flash and RAM layout
- [Update Flow](update-flow.md) — OTA update sequence
- [eFlash](eflash.md) — the flashing wrapper
