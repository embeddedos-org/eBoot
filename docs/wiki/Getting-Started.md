# Getting Started

## Repository purpose

eBoot is a two-stage verified bootloader in C11 (CMake project `eBootloader`,
version 3.0.2), with Ed25519 image signatures, A/B slots, anti-rollback and
UART recovery, built around a small HAL (`include/eos_hal.h`) so the same core
can run on many CPU architectures. It is the boot component of the EmbeddedOS
(EoS) ecosystem.

The project is experimental. There are 83 board ports under `boards/`, but
most provide a memory map and little else; `stm32f4` is the most complete.
[`docs/board-ops-status.md`](https://github.com/embeddedos-org/eBoot/blob/master/docs/board-ops-status.md)
lists what each port implements, and nothing in it has been run on hardware.

## First steps

1. Read the [README](https://github.com/embeddedos-org/eBoot/blob/master/README.md) for the project's supported setup and usage path.
2. Clone the repository and enter its directory:

```bash
git clone https://github.com/embeddedos-org/eBoot.git
cd eBoot
```

3. Install the prerequisites below, then do a native build and run the tests.
4. Review [Development](Development) before changing code, and [Security](Security) before reporting a vulnerability.

## Prerequisites

| Tool | Needed for |
|---|---|
| CMake 3.15 or newer (`cmake_minimum_required` in `CMakeLists.txt`) | All builds |
| A C11 compiler (GCC, Clang or MSVC) | Native build and unit tests |
| Python 3 with `requirements.txt` (`pyyaml`, `pytest`, `pyserial`, `cryptography`) | Python tests, config generation, host tools in `tools/` |
| A cross toolchain matching a file in `toolchains/` | Board builds only |
| `valgrind` (optional) | Extra `valgrind_<test>` CTest entries; skipped when not found |

```bash
python3 -m pip install -r requirements.txt
```

## Native build and tests

A native build (`EBLDR_BOARD` left at its default, `none`) compiles only the
platform-agnostic libraries `eboot_hal`, `eboot_core` and `eboot_stage1`.
Unit tests are off by default (`EBLDR_BUILD_TESTS=OFF`).

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DEBLDR_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Python suites (pytest over `tests/unit`, `tests/functional`,
`tests/performance` and `tests/simulation`):

```bash
python3 run_all_tests.py
```

Board-port consistency checks (standard library only):

```bash
python3 tools/board_ops_status.py --check
python3 tools/board_memory_map.py --check
```

## Cross-compiling for a board

Select a port with `EBLDR_BOARD` and pass a toolchain file. Any build type
other than `Debug` refuses to configure for a board unless you pass
`-DEBLDR_PRODUCTION_KEY=<64 hex characters>` (your Ed25519 public key) or,
for a build that will never reach a device, `-DEBLDR_ALLOW_DEV_KEY=ON`. A
`Debug` build falls back to the RFC 8032 test key and is for bring-up only.

```bash
# Bring-up build (test key; never ship this)
cmake -B build/stm32f4 \
  -DEBLDR_BOARD=stm32f4 \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake
cmake --build build/stm32f4 --parallel
```

Only `stm32f4` and `cortex_r5` have linker scripts, so only they produce
stage-0 (`ebldr_stage0.bin`) and stage-1 (`eboot_firmware.bin`) images. For a
port without a stage-1 linker script, a cross build needs
`-DEBLDR_VERIFY_STAGE1=OFF` and builds the libraries only. Cross builds also
add `flash`, `flash_stage0` and `flash_info` targets that call
`tools/eflash.py` (see
[`docs/eflash.md`](https://github.com/embeddedos-org/eBoot/blob/master/docs/eflash.md)).

## Root project inputs

- `CMakeLists.txt`: CMake build definition; options `EBLDR_BOARD`,
  `EBLDR_BUILD_TESTS`, `EBLDR_VERIFY_STAGE1`, `EBLDR_HARDENING`,
  `EBLDR_SANITIZE`, `EBLDR_BUILD_FUZZ`, `EBLDR_PRODUCTION_KEY`,
  `EBLDR_ALLOW_DEV_KEY`, `EBLDR_ALLOW_NO_ROLLBACK_COUNTER`.
- `Dockerfile`: Ubuntu 22.04 image with native, `arm-none-eabi` and
  `aarch64-linux-gnu` compilers and QEMU. Its build steps end in `|| true`,
  so a failed build does not fail the image build.
- `requirements.txt`: Python requirements.
- `run_all_tests.py`: runs the Python test suites.
- `configs/`: boot config schemas, an example `boot.yaml` and the eFlash
  board table (see
  [`configs/README.md`](https://github.com/embeddedos-org/eBoot/blob/master/configs/README.md)).

## Scope note

This page was checked against `master` at
[`9e34e24`](https://github.com/embeddedos-org/eBoot/commit/9e34e24). The
source tree is authoritative; where this page and the code disagree, follow
the code.
