# toolchains/

CMake toolchain files for cross-compiling eBoot. Pass one with
`-DCMAKE_TOOLCHAIN_FILE` together with `-DEBLDR_BOARD=<port>` to build a board
port. A native build (no toolchain file, `EBLDR_BOARD` left at `none`) builds
only the core libraries and, with `EBLDR_BUILD_TESTS=ON`, the host unit tests;
it needs none of these files.

## Files

| File | `CMAKE_SYSTEM_NAME` | Compiler prefix | Target flags set by the file | Targets named in the file header |
|------|---------------------|-----------------|------------------------------|----------------------------------|
| `arm-none-eabi.cmake` | `Generic` | `arm-none-eabi-` | `-mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16 --specs=nosys.specs` | STM32, nRF52, SAMD51 |
| `arm-none-eabi-r5.cmake` | `Generic` | `arm-none-eabi-` | `-mcpu=cortex-r5 -mfloat-abi=hard -mfpu=vfpv3-d16 --specs=nosys.specs` (ARM mode, no `-mthumb`) | TMS570, RM57 |
| `riscv64-unknown-elf.cmake` | `Generic` | `riscv64-unknown-elf-` | `-march=rv64imac -mabi=lp64 --specs=picolibc.specs` | SiFive, StarFive (bare metal) |
| `aarch64-linux-gnu.cmake` | `Linux` | `aarch64-linux-gnu-` | none | Raspberry Pi 4/5, NVIDIA Jetson |
| `riscv64-linux-gnu.cmake` | `Linux` | `riscv64-linux-gnu-` | none | No header comment |

Common settings:

- The three bare-metal files (`Generic`) set the C, C++ and ASM compilers,
  `objcopy`, `objdump`, `size`, `ar` and `ranlib` from their prefix; add
  `-ffunction-sections -fdata-sections -fno-common` to the C flags and
  `-Wl,--gc-sections -nostartfiles` to the linker flags
  (`riscv64-unknown-elf.cmake` also adds `-nostdlib`); and set
  `CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY` so CMake's compiler check
  does not try to link a hosted executable.
- `aarch64-linux-gnu.cmake` sets the C and C++ compilers, `ar`, `ranlib`,
  `strip` and `objcopy`, adds `-ffunction-sections -fdata-sections` and
  `-Wl,--gc-sections`, and sets `CMAKE_FIND_ROOT_PATH` to
  `/usr/aarch64-linux-gnu`.
- `riscv64-linux-gnu.cmake` sets only the C and C++ compilers and `ar`.
- All five set `CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER` and the
  `LIBRARY`, `INCLUDE` and `PACKAGE` modes to `ONLY`.

Every compiler is named by its bare prefix (for example `arm-none-eabi-gcc`),
so it must be on `PATH`. On Debian or Ubuntu the packages CI installs are
`gcc-arm-none-eabi`, `gcc-aarch64-linux-gnu` and `gcc-riscv64-linux-gnu`. No
workflow installs a `riscv64-unknown-elf` toolchain; that file also needs a
toolchain that provides `picolibc.specs`.

When cross-compiling, the top-level `CMakeLists.txt` adds
`-Wall -Wextra -Os -ffunction-sections -fdata-sections -fno-common` and
`-Wl,--gc-sections` on top of the toolchain flags.

## Usage

```bash
cmake -B build/stm32f4 \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake \
  -DEBLDR_BOARD=stm32f4 \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build/stm32f4 --parallel
```

Build type and trust anchor: any build type other than `Debug` of a real
board (`EBLDR_BOARD` not `none`) refuses to configure unless
`-DEBLDR_PRODUCTION_KEY=<64 hex characters>` is given, or
`-DEBLDR_ALLOW_DEV_KEY=ON` for a build that will never reach a device. A
`Debug` build falls back to the RFC 8032 test key.

Unit tests are never built in a cross-compiled configure, even with
`EBLDR_BUILD_TESTS=ON`.

## What a cross build produces

The toolchain file does not decide which board is built; `EBLDR_BOARD` does,
and nothing in CMake checks that the two match. In particular, the target
flags are fixed per file: `arm-none-eabi.cmake` always passes
`-mcpu=cortex-m4` and FPv4 hard-float, and the top-level `CMakeLists.txt` adds
no per-board `-mcpu`. A Cortex-M0, M3, M7, M23, M33, M55 or M85 port built
with it is compiled for a Cortex-M4 unless you override the flags (for
example with `CMAKE_C_FLAGS`).

With a toolchain file and a board selected, CMake builds `eboot_hal`,
`eboot_core`, `eboot_stage1` and `board_<port>`. The firmware images
(`ebldr_stage0.elf`, `eboot_firmware.elf`, and their `.bin`) are built only
for ports that ship linker scripts `boards/<port>/<port>_stage0.ld` and
`boards/<port>/<port>_stage1.ld`. On `master` those are `stm32f4` and
`cortex_r5`.

`EBLDR_VERIFY_STAGE1` defaults to `ON`. In a cross-compiled board build it
needs a stage-1 linker script to hash; for a port without
`boards/<port>/<port>_stage1.ld` the configure stops with a fatal error
unless you pass `-DEBLDR_VERIFY_STAGE1=OFF`.

With a toolchain file and no `EBLDR_BOARD`, only the core libraries are
built. The nightly and weekly cross-compile jobs use this to check that the
core compiles for each architecture.

## Which CI jobs use which file

| File | Used by |
|------|---------|
| `arm-none-eabi.cmake` | `ci.yml` `build-arm` (with `EBLDR_BOARD=stm32f4`, Release, `EBLDR_ALLOW_DEV_KEY=ON`); `nightly.yml` and `weekly.yml` `cross-compile`, `arm-cortex-m` leg (no board) |
| `aarch64-linux-gnu.cmake` | `nightly.yml` and `weekly.yml` `cross-compile`, `aarch64-linux` leg (no board) |
| `riscv64-linux-gnu.cmake` | `nightly.yml` and `weekly.yml` `cross-compile`, `riscv64-linux` leg (no board) |
| `arm-none-eabi-r5.cmake` | No workflow. `build.yml` `build-r5` invokes `arm-none-eabi-gcc -mcpu=cortex-r5 -marm` directly instead |
| `riscv64-unknown-elf.cmake` | No workflow |

Other jobs cross-compile without a file from this directory:

- `build.yml` `build-arm` passes `CMAKE_SYSTEM_NAME=Generic`,
  `CMAKE_C_COMPILER=arm-none-eabi-gcc` and its own Cortex-M4 `CMAKE_C_FLAGS`
  for `stm32f4`.
- `release.yml` sets `CMAKE_C_COMPILER` directly for `rpi4`
  (`aarch64-linux-gnu-gcc`) and `riscv64_virt` (`riscv64-linux-gnu-gcc`),
  uses ESP-IDF's toolchain files for `esp32` and `esp32c3`, and passes no
  toolchain or compiler for `stm32f4`, `stm32h7`, `nrf52` and `x86_64_efi`.
