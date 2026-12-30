# eBoot — Secure Bootloader

[![CI](https://github.com/embeddedos-org/eBoot/actions/workflows/ci.yml/badge.svg)](https://github.com/embeddedos-org/eBoot/actions/workflows/ci.yml)
[![CodeQL](https://github.com/embeddedos-org/eBoot/actions/workflows/codeql.yml/badge.svg)](https://github.com/embeddedos-org/eBoot/actions/workflows/codeql.yml)
[![Scorecard](https://github.com/embeddedos-org/eBoot/actions/workflows/scorecard.yml/badge.svg)](https://github.com/embeddedos-org/eBoot/actions/workflows/scorecard.yml)
[![Release](https://github.com/embeddedos-org/eBoot/actions/workflows/release.yml/badge.svg)](https://github.com/embeddedos-org/eBoot/actions/workflows/release.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

A two-stage verified bootloader in C11, with Ed25519 image signatures, A/B
slots, anti-rollback and UART recovery, built around a small HAL so the
same core can run on many CPU architectures.

eBoot (CMake project `eBootloader`, version 3.0.2) is the boot component of
the **EmbeddedOS** ([embeddedos-org](https://github.com/embeddedos-org))
ecosystem. It provides verified boot for
[EoS](https://github.com/embeddedos-org/eos) and other payloads.

## Status

**Experimental.** The platform-agnostic core builds and is covered by host
unit tests, fuzz harnesses and Python checks. Hardware support is uneven:

- There are **83 board ports** under `boards/`, but most of them provide a
  memory map and nothing else. A port in the tree is not a supported board.
- Only **13 ports** implement the `jump` operation (`am64x`, `cortex_r5`,
  `esp32`, `imx8m`, `qemu_arm64`, `riscv64_virt`, `rpi4`, `samd51`,
  `sifive_u`, `stm32f4`, `stm32mp1`, `x86`, `x86_64_efi`), and only 3
  (`riscv64_virt`, `stm32f4`, `x86`) implement `flash_write`.
- `stm32f4` is the most complete port. It is the only one with OTP, a
  monotonic (anti-rollback) counter, debug lock and bootloader write
  protection.
- Nothing recorded in [`docs/board-ops-status.md`](docs/board-ops-status.md)
  has been run on hardware.

Do not treat eBoot as production-ready for a device without your own
review and hardware testing.

## What it does

- **Two-stage boot chain.** Stage-0 (`stage0/`) does reset entry, minimal
  hardware init, watchdog, recovery entry and, by default, checks the
  Stage-1 hash before jumping to it (`EBLDR_VERIFY_STAGE1`). Stage-1
  (`stage1/`) scans and selects an image slot, logs the boot and jumps to
  the application or RTOS.
- **Image authentication.** Ed25519 verification (`core/ed25519_verify.c`,
  `core/sha512.c`) over a header + payload + TLV image format
  (`include/eos_image.h`, `core/image_tlv.c`, `core/image_verify.c`).
  Signature checks and recovery-command authentication cannot be turned off
  at build time.
- **Slots and recovery.** A/B slot management (`core/slot_manager.c`),
  boot control block (`core/bootctl.c`), boot policy and boot menu,
  recovery mode with a UART protocol (`core/recovery.c`).
- **Updates.** Firmware update path (`core/fw_update.c`), streaming
  AES-256-GCM decryption of encrypted updates (`core/fw_decrypt.c`), and
  UART transport with raw, XMODEM and YMODEM (`core/fw_transport_uart.c`).
- **Key and rollback handling.** Keystore with a compiled-in or OTP trust
  anchor (`core/keystore.c`), anti-rollback against a monotonic counter
  (`core/rollback.c`). Without a counter, rollback verification fails
  closed unless the build opts out (see options below).
- **Platform helpers.** RTOS boot and parameter handoff, MPU setup,
  flattened device tree loader, multicore start, PCI enumeration, clock /
  power / DRAM init hooks, ECC scrub, and bootloader self-replacement.
- **Host tools** in `tools/`: image signing (`eos_sign.py`,
  `sign_image.py`), image packing (`imgpack.py`), UART recovery client
  (`uart_recovery.py`), a flashing wrapper over vendor tools (`eflash.py`,
  see [`docs/eflash.md`](docs/eflash.md)), and consistency checkers for the
  board ports.

## Where it fits in EoS

eBoot is in the Platform tier of EoS, at the boot layer (L2), next to the
[`eos`](https://github.com/embeddedos-org/eos) kernel and HAL. It owns
verified boot, A/B slot selection, recovery, the boot HAL and the board
registry, and hands control to the EoS kernel or another payload.

## Quick start

Requires CMake 3.15 or newer and a C compiler. A native build (no board
selected) compiles only the platform-agnostic core libraries
(`eboot_core`, `eboot_hal`, `eboot_stage1`). Tests are off by default.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DEBLDR_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

This registers 48 C unit tests with CTest (`tests/CMakeLists.txt`). When
`valgrind` is on the `PATH`, each one also gets a `valgrind_<test>` entry.
CI runs it on Linux x86_64 with GCC 12 (`.github/workflows/ci.yml`).

> **Known issue on arm64 hosts (for example Apple Silicon).** Five test
> targets that compile `boards/stm32f4/board_stm32f4.c` for the host
> (`test_stm32f4_otp_counter`, `test_stm32f4_debug_lock`,
> `test_stm32f4_bootloader_protect`, `test_stm32f4_bootloader_replace`,
> `test_stm32f4_keystore_revoke`) fail to compile, because the Cortex-M
> inline assembly is guarded by `__ARM_ARCH`, which AArch64 compilers also
> define. Build with `cmake --build build -- -k` to build everything else;
> the other 43 tests run.

### Python checks

The Python suites need the packages in `requirements.txt` (`pyyaml`,
`pytest`, `pyserial`, `cryptography`):

```bash
python3 -m pip install -r requirements.txt
python3 run_all_tests.py        # pytest over tests/unit, functional, performance, simulation
```

Two board-port checks run with the Python standard library alone:

```bash
python3 tools/board_ops_status.py --check     # docs/board-ops-status.* match the board sources
python3 tools/board_memory_map.py --check     # memory-map constants of all ports are consistent
```

## Cross-compiling for a board

Select a port with `EBLDR_BOARD` and pass a toolchain file from
`toolchains/` (`arm-none-eabi`, `arm-none-eabi-r5`, `aarch64-linux-gnu`,
`riscv64-linux-gnu`, `riscv64-unknown-elf`).

A board build needs a trust anchor. Any build type other than `Debug`
refuses to configure unless you pass `EBLDR_PRODUCTION_KEY` (or, for CI
cross-compiles that never reach a device, `EBLDR_ALLOW_DEV_KEY=ON`). A
`Debug` build falls back to the RFC 8032 test key and is for bring-up only.

```bash
# Bring-up build (test key; never ship this)
cmake -B build/stm32f4 \
  -DEBLDR_BOARD=stm32f4 \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake
cmake --build build/stm32f4 --parallel

# Release build with your own Ed25519 public key (64 hex characters)
cmake -B build/stm32f4-rel \
  -DEBLDR_BOARD=stm32f4 \
  -DCMAKE_BUILD_TYPE=Release \
  -DEBLDR_PRODUCTION_KEY=<64-hex-char public key> \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake
cmake --build build/stm32f4-rel --parallel
```

`EBLDR_BOARD` accepts any of the 83 directory names under `boards/` (the
board dispatch in `CMakeLists.txt`); an unknown name fails the configure.
The default is `none` (native core-only build). Every board build produces
the static library `board_<name>`.

Firmware images are linked only for ports that ship linker scripts, and today
that is `stm32f4` and `cortex_r5` (`boards/<name>/<name>_stage0.ld` and
`<name>_stage1.ld`). For those, a cross build produces `ebldr_stage0.elf`
and `.bin` (Stage-0, with a `.map` file) and `eboot_firmware.elf` and `.bin`
(Stage-1). With `EBLDR_VERIFY_STAGE1=ON` the build runs
`tools/embed_stage1_hash.py`, so it needs Python 3. Any other port, cross
compiled, fails to configure with `EBLDR_VERIFY_STAGE1=ON` because there is
no Stage-1 image to hash; pass `-DEBLDR_VERIFY_STAGE1=OFF` to build its
libraries.

A cross build of a board also adds `flash`, `flash_stage0` and `flash_info`
targets when Python 3 is found. They call `tools/eflash.py` for the selected
board.

### Board port checks

Accepted by the build is not the same as implemented.
[`docs/board-ops-status.md`](docs/board-ops-status.md) lists, for every
port, which HAL operations have code, which are stubs and which are
absent. It is generated from the board sources by
`tools/board_ops_status.py`, and the test suite fails when it is out of
date.

`tools/board_memory_map.py` evaluates the flash, slot, recovery,
bootloader and boot-control constants of every port and reports values that
overflow 32 bits, regions outside flash, overlapping regions, and
boot-control blocks placed inside a slot or on top of each other. All 83
ports currently report no findings, and the tool's `KNOWN` table is empty.
A clean report means the numbers agree with each other, not that they match
a real board.

## Build options

| Option | Default | Meaning |
|--------|---------|---------|
| `EBLDR_BOARD` | `none` | Target board port; `none` builds only the core libraries |
| `EBLDR_BUILD_TESTS` | `OFF` | Build unit tests (native builds only) |
| `EBLDR_VERIFY_STAGE1` | `ON` | Stage-0 verifies the Stage-1 hash before jumping |
| `EBLDR_HARDENING` | `ON` | Compiler hardening (`-fstack-protector-strong`, `_FORTIFY_SOURCE=2`) |
| `EBLDR_SANITIZE` | `OFF` | ASan/UBSan for host builds |
| `EBLDR_BUILD_FUZZ` | `OFF` | Build the libFuzzer targets in `tests/fuzz/`. Needs `EBLDR_BUILD_TESTS=ON` (the directory is added from `tests/CMakeLists.txt`) and Clang; with another compiler it warns and skips them |
| `EBLDR_PRODUCTION_KEY` | `""` | Ed25519 public key (64 hex chars) compiled in as the trust anchor for a board without OTP; required for non-Debug board builds. The configure rejects a value that is not 64 hex characters, that is the RFC 8032 test key, or that `tools/check_production_key.py` finds is not a valid point. A set key needs Python 3: without it the configure fails |
| `EBLDR_ALLOW_DEV_KEY` | `OFF` | Let a non-Debug board build fall back to the RFC 8032 test key (bring-up and CI cross-compiles only; never a device) |
| `EBLDR_ALLOW_NO_ROLLBACK_COUNTER` | `OFF` | Boot and install images with no monotonic counter, i.e. anti-rollback disabled. Rejected for non-Debug board builds; meant for host, simulation and bring-up |

`EBLDR_REQUIRE_SIGNATURES` and `EBLDR_RECOVERY_AUTH` no longer exist.
Nothing read them, so `OFF` built the same firmware as `ON`. Passing either
as `OFF` now fails the configure.

## Repository layout

| Path | Contents |
|------|----------|
| `stage0/` | Reset entry, minimal hardware init, watchdog, recovery entry, Stage-1 hash check and jump |
| `stage1/` | Slot scan and selection, boot log, jump to application (`main.c`) |
| `core/` | Platform-agnostic boot logic; builds `eboot_core` |
| `hal/` | HAL dispatch (`hal_core.c`) and board registry; builds `eboot_hal` |
| `include/` | Public headers (`eos_hal.h`, `eos_image.h`, `eos_secure_boot.h`, `eos_slot_manager.h`, `eos_keystore.h`, ...) |
| `boards/` | 83 board ports, one directory each |
| `configs/` | YAML schemas for boot config, flash layout and images; flash-tool config (see [`configs/README.md`](configs/README.md)) |
| `cmake/` | `ProductionKey.cmake`: checks `EBLDR_PRODUCTION_KEY` and generates the trust-anchor source |
| `toolchains/` | CMake cross-compile toolchain files |
| `tools/` | Signing, packing, flashing, recovery and board-check scripts, and `embed_stage1_hash.py` (run by the board build) |
| `scripts/` | `check_board_config.sh` (every board configures, an unknown one is rejected) and `generate_config.py` (C headers from a `boot.yaml`) |
| `tests/` | `unit/` (C and Python), `functional/`, `fuzz/`, `performance/`, `simulation/`, `vectors/` |
| `docs/` | Architecture, security and board-status documentation |

## Documentation

- [`docs/quickstart.md`](docs/quickstart.md) and
  [`docs/installation_usage.md`](docs/installation_usage.md)
- [`docs/architecture.md`](docs/architecture.md)
- [`docs/secure_boot_chain.md`](docs/secure_boot_chain.md),
  [`docs/key_lifecycle.md`](docs/key_lifecycle.md),
  [`docs/threat_model.md`](docs/threat_model.md),
  [`docs/security_review_checklist.md`](docs/security_review_checklist.md)
- [`docs/memory-map.md`](docs/memory-map.md),
  [`docs/update-flow.md`](docs/update-flow.md)
- [`docs/board-ops-status.md`](docs/board-ops-status.md)
- [`docs/eflash.md`](docs/eflash.md)
- Design notes in [`docs/design/`](docs/design/) and architecture decision
  records in [`docs/adr/`](docs/adr/)
- [`CHANGELOG.md`](CHANGELOG.md)

Some older pages in `docs/` predate recent changes. Where a page disagrees
with the code or with this README, the code is authoritative.

## Contributing

See [`CONTRIBUTING.md`](CONTRIBUTING.md) and the
[`CODE_OF_CONDUCT.md`](CODE_OF_CONDUCT.md). Report security issues as
described in [`SECURITY.md`](SECURITY.md), not in public issues.

## License

Licensed under the [MIT License](LICENSE).
Copyright (c) 2024-2026 EmbeddedOS (EoS) Research Foundation.
