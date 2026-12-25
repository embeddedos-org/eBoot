# FAQ

## What is `eBoot`?

A two-stage verified bootloader in C11 (CMake project `eBootloader`, version
3.0.2) with Ed25519 image signatures, A/B slots, anti-rollback and UART
recovery, built on a board HAL (`include/eos_hal.h`). Stage-0 (`stage0/`) does
minimal init and, with `EBLDR_VERIFY_STAGE1=ON` (the default), checks the
stage-1 hash before jumping to it; stage-1 (`stage1/`) selects a slot,
verifies the image and jumps to the payload. The README labels the project
experimental.

## Which branch does this wiki describe?

This page was checked against `master` at
[`9e34e24`](https://github.com/embeddedos-org/eBoot/commit/9e34e24).

## Where are setup instructions?

Start with the [README](https://github.com/embeddedos-org/eBoot/blob/master/README.md), then use [Getting Started](Getting-Started) for prerequisites and the native and cross-compile build commands.

## Which boards are supported?

There are 83 port directories under `boards/`, and `cmake -DEBLDR_BOARD=<name>`
accepts each of them, but a port in the tree is not a supported board. Most
ports provide a memory map and no operations.
[`docs/board-ops-status.md`](https://github.com/embeddedos-org/eBoot/blob/master/docs/board-ops-status.md)
lists what each port implements; nothing in it has been run on hardware.
`stm32f4` is the most complete port and the only one with OTP, a monotonic
counter, debug lock and bootloader write protection. Only `stm32f4` and
`cortex_r5` have linker scripts, so only they produce stage-0 and stage-1
images.

## Why does my board build fail to configure?

The usual causes, all in `CMakeLists.txt`:

- `EBLDR_PRODUCTION_KEY is not set`: any build type other than `Debug` (an
  unset build type included) needs `-DEBLDR_PRODUCTION_KEY=<64 hex characters>`
  or, for a build that never reaches a device, `-DEBLDR_ALLOW_DEV_KEY=ON`.
- `EBLDR_ALLOW_NO_ROLLBACK_COUNTER=ON` is refused for anything but `Debug`.
- `EBLDR_VERIFY_STAGE1 is ON but board <name> has no stage-1 linker script`:
  pass `-DEBLDR_VERIFY_STAGE1=OFF` for ports without `<name>_stage1.ld`.
- `EBLDR_REQUIRE_SIGNATURES=OFF` or `EBLDR_RECOVERY_AUTH=OFF`: these options
  were removed; drop the flag.
- `Unknown board: <name>`: the name is not in the `EBLDR_BOARD` dispatch chain.

## Can I turn off signature verification?

No. There is no build option that skips signature verification or recovery
authentication. Passing `EBLDR_REQUIRE_SIGNATURES=OFF` or
`EBLDR_RECOVERY_AUTH=OFF` stops the configure with an error.

## Which signature algorithms are supported?

Ed25519 only (`core/ed25519_verify.c`). The image header can name ECDSA
(`EOS_SIG_ECDSA`), but `core/image_verify.c` has no ECDSA verification path,
so such an image fails verification. RSA signatures do not fit the 64-byte
signature field. The image header is 156 bytes (v2); the signature covers the
first 92 bytes (`EOS_IMG_SIGNED_LEN`), not only the payload hash. The format
is in `include/eos_image.h` and the generated
[`configs/image.schema.yaml`](https://github.com/embeddedos-org/eBoot/blob/master/configs/image.schema.yaml).

## How do I sign an image?

With `tools/eos_sign.py` (needs the `cryptography` package):

```bash
python3 tools/eos_sign.py keygen --output mykey
# writes mykey_private.pem, mykey_public.pem and mykey_public.raw (32 bytes)
python3 tools/eos_sign.py sign --key mykey_private.pem --input app.bin \
  --output app.eimg --version 0x00010000 --entry 0x08020000 --load 0x08020000
python3 tools/eos_sign.py verify --key mykey_public.pem --input app.eimg
```

`--version`, `--entry` and `--load` default to `0x00010000`, `0x08020000`
(slot A on `stm32f4`) and `0x08020000`.

The matching public key must be the device trust anchor: OTP on boards that
implement `otp_read` (only `stm32f4`), otherwise the key compiled in with
`EBLDR_PRODUCTION_KEY`.

## What happens on a board without a monotonic counter?

`eos_rollback_verify()` fails closed, so images are not booted or installed,
unless the build sets `EBLDR_ALLOW_NO_ROLLBACK_COUNTER=ON`, which disables
anti-rollback and is only accepted for `Debug` board builds. Only `stm32f4`
implements `monotonic_read`.

## How do I enter recovery mode and use it?

Stage-0 treats the recovery pin (`recovery_pin_asserted`), or the
`EOS_FLAG_FORCE_RECOVERY` / `EOS_FLAG_FACTORY_RESET` flags in the boot control
block, as a recovery trigger; stage-1 also enters recovery when either flag is
set. The host client is `tools/uart_recovery.py` (needs `pyserial`):

```bash
python3 tools/uart_recovery.py --port /dev/ttyUSB0 info
python3 tools/uart_recovery.py --port /dev/ttyUSB0 \
  --secret-hex <64 hex characters> upload --slot A --image app.eimg
```

Commands: `ping`, `info`, `reset`, `factory-reset`, `erase`, `upload`,
`verify`, `boot`, `log`. `erase`, write (upload), `verify`, `boot`,
`factory-reset` and `log` need authentication: the device sends a challenge
from `rng_get` and checks SHA-256 of the challenge followed by a 32-byte
secret read from OTP offset `0x180`. On the host, `uart_recovery.py` takes
that secret from `--secret-hex` or the `EBOOT_RECOVERY_SECRET_HEX`
environment variable. A board without `rng_get`, or with an
unreadable or unprovisioned (all zeros or all ones) secret, refuses
authentication; no port in the tree implements `rng_get` today.

## How do I flash a board?

`tools/eflash.py` wraps the vendor tools listed per board in
`configs/flash_tools.yaml` (subcommands `list`, `info`, `check`, `doctor`,
`flash`, `erase`). A cross build also has `flash`, `flash_stage0` and
`flash_info` targets that call it. See
[`docs/eflash.md`](https://github.com/embeddedos-org/eBoot/blob/master/docs/eflash.md).

## How do I contribute?

Use the [CONTRIBUTING](https://github.com/embeddedos-org/eBoot/blob/master/CONTRIBUTING.md) guide and the build and test commands on [Development](Development). Pull requests are checked by the `Linked issue policy` workflow, so reference a closing issue.

## How do I run tests?

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DEBLDR_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
python3 -m pip install -r requirements.txt
python3 run_all_tests.py
```

Unit tests build only for native (not cross-compiled) builds. [Development](Development) lists the test locations, fuzz targets and CI jobs.

## How do I report a security issue?

Follow [Security](Security) and the repository's
[SECURITY](https://github.com/embeddedos-org/eBoot/blob/master/SECURITY.md)
policy; do not open a public issue.

## Is the wiki authoritative?

No. The [embeddedos-org/eBoot source tree](https://github.com/embeddedos-org/eBoot) is authoritative. The wiki is a repository-specific guide to that source.
