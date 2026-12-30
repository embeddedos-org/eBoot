# Build options reference

Every setting that changes an eBoot build: the `EBLDR_*` cache variables in
`CMakeLists.txt`, the standard CMake variables the build reacts to, the
toolchain files in `toolchains/`, `build.yaml`, and the targets each
configuration produces. Where this page and the CMake files disagree, the
CMake files are authoritative.

The project is `eBootloader` version 3.0.2, C11 (`CMAKE_C_STANDARD 11`,
required), and needs CMake 3.15 or newer. There is no `CMakePresets.json`.

## Cache options

Declared in `CMakeLists.txt` with `option()` or `set(... CACHE ...)`.

| Option | Type | Default | What it changes |
|--------|------|---------|-----------------|
| `EBLDR_BOARD` | string | `none` | Board port to build. `none` builds only the core libraries. Any of the 83 directory names under `boards/` is accepted; anything else fails with `Unknown board`. |
| `EBLDR_BUILD_TESTS` | bool | `OFF` | Adds `tests/` (C unit tests registered with CTest). Ignored when cross compiling. |
| `EBLDR_VERIFY_STAGE1` | bool | `ON` | Defines `EBLDR_VERIFY_STAGE1` for every target. Stage-0 (`stage0/jump_stage1.c`) then hashes Stage-1 in flash and compares it with a hash embedded at build time. |
| `EBLDR_HARDENING` | bool | `ON` | With GCC or Clang, adds `-fstack-protector-strong -D_FORTIFY_SOURCE=2` to every target, host and cross. |
| `EBLDR_SANITIZE` | bool | `OFF` | With GCC or Clang on a host (not cross) build, adds `-fsanitize=address,undefined -fno-omit-frame-pointer` to compile and link. |
| `EBLDR_BUILD_FUZZ` | bool | `OFF` | Builds the libFuzzer harnesses in `tests/fuzz/`. Only takes effect with `EBLDR_BUILD_TESTS=ON` (the directory is added from `tests/CMakeLists.txt`) and a Clang compiler; with another compiler it prints a warning and skips them. |
| `EBLDR_PRODUCTION_KEY` | string | `""` | Raw Ed25519 public key, 64 hex characters, compiled in as the trust anchor that `core/keystore.c` uses when the board has no OTP. See [Trust anchor](#trust-anchor). |
| `EBLDR_ALLOW_DEV_KEY` | bool | `OFF` | Lets a non-Debug board build without `EBLDR_PRODUCTION_KEY` configure, compiling in the RFC 8032 test key. For bring-up and CI cross-compiles that never reach a device. |
| `EBLDR_ALLOW_NO_ROLLBACK_COUNTER` | bool | `OFF` | Defines `EBLDR_ALLOW_NO_ROLLBACK_COUNTER`, so `eos_rollback_verify()` (`core/rollback.c`) returns `EOS_OK` instead of `EOS_ERR_NOT_SUPPORTED` on a board with no monotonic counter, i.e. anti-rollback is off. Rejected for any non-Debug board build. |

`EBLDR_REQUIRE_SIGNATURES` and `EBLDR_RECOVERY_AUTH` are not options.
Nothing read them, and passing either as `OFF` fails the configure with
"there is no build that skips signature verification or recovery
authentication". Signature verification and recovery authentication cannot
be switched off at build time.

The help string of `EBLDR_BOARD` in `CMakeLists.txt` lists only 12 boards;
the dispatch accepts all 83.

### What counts as a release

Two gates refuse "release-shaped" builds of a real board (`EBLDR_BOARD` not
`none`). Release-shaped means any `CMAKE_BUILD_TYPE` other than `Debug`,
compared case-insensitively. `Release`, `MinSizeRel`, `RelWithDebInfo`,
`release` and an empty build type are all release-shaped; `Debug`, `debug`
and `DEBUG` are not.

| Gate | Fails when | Error starts with |
|------|-----------|-------------------|
| Trust anchor | board build, release-shaped, `EBLDR_PRODUCTION_KEY` empty, `EBLDR_ALLOW_DEV_KEY=OFF` | `EBLDR_PRODUCTION_KEY is not set` |
| Rollback counter | board build, release-shaped, `EBLDR_ALLOW_NO_ROLLBACK_COUNTER=ON` | `EBLDR_ALLOW_NO_ROLLBACK_COUNTER=ON` |

Neither gate looks at whether the build is cross compiled: a host build
with `EBLDR_BOARD=nrf52` and no build type also fails the trust-anchor
gate.

### Trust anchor

Without `EBLDR_PRODUCTION_KEY`, `core/keystore.c` uses the RFC 8032
section 7.1 TEST 1 public key, whose private key is published, and emits a
`#warning` saying so. The configure prints which one it chose:
`Trust anchor: production key from EBLDR_PRODUCTION_KEY` or
`Trust anchor: RFC 8032 test key (development only; see core/keystore.c)`.

When `EBLDR_PRODUCTION_KEY` is set (for any board, including `none`),
`cmake/ProductionKey.cmake`:

1. Fails unless the value is exactly 64 hexadecimal characters.
2. Fails if it is the RFC 8032 test key
   (`d75a9801...f707511a`, compared case-insensitively).
3. Runs `tools/check_production_key.py <key>` and fails unless the key is a
   point in the prime-order subgroup of edwards25519. If Python 3 is not
   found, the configure fails rather than skip this check.
4. Writes `<build>/generated/production_key.c` defining
   `ebldr_production_key[]`, adds it to `eboot_core`, and defines
   `EBLDR_PRODUCTION_KEY=1` for `eboot_core`. The file is rewritten only when
   its content changes.

The compiled-in key is only consulted on a board with no OTP; see
`core/keystore.c` and [key_lifecycle.md](key_lifecycle.md).

## Compile definitions set by the build

These macros are set by CMake, not by you. Each is read by the sources
named.

| Macro | Set when | Read by |
|-------|----------|---------|
| `EBLDR_VERIFY_STAGE1` | `EBLDR_VERIFY_STAGE1=ON` (all targets) | `stage0/jump_stage1.c` |
| `EBLDR_ALLOW_NO_ROLLBACK_COUNTER` | the option is `ON` (all targets) | `core/rollback.c` |
| `EBLDR_PRODUCTION_KEY=1` | `EBLDR_PRODUCTION_KEY` set (`eboot_core` only) | `core/keystore.c` |
| `EBLDR_DEBUG_BUILD` | `CMAKE_BUILD_TYPE` is Debug (any case), `EBLDR_BOARD` is not `none`, and the build is cross compiled (all targets) | `stage0/hw_init_minimal.c`, `core/debug_lock.c`, `core/bootloader_protect.c` |
| `_CRT_SECURE_NO_WARNINGS` | MSVC | system headers |

`EBLDR_DEBUG_BUILD` makes Stage-0 skip the board's `debug_lock` call and
the bootloader write-protection program, both of which change persistent
device state. It is never set for a host or test build.

### Source-level policy macros

Two macros have defaults in the source and no CMake option. They can only be
set by adding a definition yourself, for example through `CMAKE_C_FLAGS`.

| Macro | Default | Values (`include/...`) | Read by |
|-------|---------|------------------------|---------|
| `EBLDR_BOOTLOADER_PROTECT_POLICY` | `EOS_BOOTLOADER_PROTECT_PRODUCTION` | `EOS_BOOTLOADER_PROTECT_ALWAYS` (0), `_PRODUCTION` (1), `_NEVER` (2) in `eos_bootloader_protect.h` | `eos_bootloader_protect_apply()` in `core/bootloader_protect.c`, called by Stage-0 |
| `EBLDR_DEBUG_LOCK_POLICY` | `EOS_DEBUG_LOCK_PRODUCTION` | `EOS_DEBUG_LOCK_ALWAYS` (0), `_PRODUCTION` (1), `_NEVER` (2) in `eos_debug_lock.h` | `eos_debug_lock_apply()` in `core/debug_lock.c` |

`PRODUCTION` skips the action in an `EBLDR_DEBUG_BUILD` build; `NEVER`
always skips it. Nothing outside `tests/` calls `eos_debug_lock_apply()`;
Stage-0 calls the board's `debug_lock` operation directly, so
`EBLDR_DEBUG_LOCK_POLICY` does not change the firmware today. Stage-0 also
calls `eos_bootloader_protect_apply()` only outside an `EBLDR_DEBUG_BUILD`
build (`stage0/hw_init_minimal.c`), so
`EBLDR_BOOTLOADER_PROTECT_POLICY=EOS_BOOTLOADER_PROTECT_ALWAYS` does not make
a Debug board build program write protection.

Test-only macros (`EBLDR_TEST_OTP_WINDOW`, `EBLDR_TEST_FLASH_REGS`,
`EBLDR_TEST_PORT_IO`) are set by `tests/CMakeLists.txt` for individual test
targets that compile board sources on the host.

## Standard CMake variables

| Variable | Effect on eBoot |
|----------|-----------------|
| `CMAKE_BUILD_TYPE` | Decides the release gates above and `EBLDR_DEBUG_BUILD`. |
| `CMAKE_TOOLCHAIN_FILE` | Selects a cross compiler (see [Toolchain files](#toolchain-files)); this makes `CMAKE_CROSSCOMPILING` true. |
| `CMAKE_CROSSCOMPILING` | When true: compile flags `-Wall -Wextra -Os -ffunction-sections -fdata-sections -fno-common`, link flag `-Wl,--gc-sections`, tests not built, firmware executables and flash targets created for the board. When false: `-Wall -Wextra` (GCC/Clang) or `/W3` (MSVC). |
| `CMAKE_C_COMPILER` | GCC or Clang enable the hardening and sanitizer flags; Clang is required for fuzz targets. |

## Toolchain files

All five are in `toolchains/`. None of them is selected automatically for a
board.

| File | System | Compiler prefix | Target flags | Notes |
|------|--------|-----------------|--------------|-------|
| `arm-none-eabi.cmake` | Generic | `arm-none-eabi-` | `-mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16 --specs=nosys.specs` | Cortex-M4F. Used by CI for `stm32f4`. |
| `arm-none-eabi-r5.cmake` | Generic | `arm-none-eabi-` | `-mcpu=cortex-r5 -mfloat-abi=hard -mfpu=vfpv3-d16 --specs=nosys.specs` | Cortex-R5, ARM mode. For `cortex_r5`. |
| `aarch64-linux-gnu.cmake` | Linux | `aarch64-linux-gnu-` | none | `CMAKE_FIND_ROOT_PATH` is `/usr/aarch64-linux-gnu`. |
| `riscv64-linux-gnu.cmake` | Linux | `riscv64-linux-gnu-` | none | Sets only the compilers and `ar`. |
| `riscv64-unknown-elf.cmake` | Generic | `riscv64-unknown-elf-` | `-march=rv64imac -mabi=lp64 --specs=picolibc.specs` | Links with `-nostdlib`. |

The bare-metal files (`Generic`) set `CMAKE_TRY_COMPILE_TARGET_TYPE` to
`STATIC_LIBRARY` and link with `-Wl,--gc-sections -nostartfiles`. All except
`riscv64-linux-gnu.cmake` add `-ffunction-sections -fdata-sections` and set
`CMAKE_OBJCOPY`, which the firmware post-build steps use.

## Targets

### Always

| Target | Kind | Sources |
|--------|------|---------|
| `eboot_hal` | static library | `hal/hal_core.c`, `hal/board_registry.c` |
| `eboot_core` | static library | `core/*.c` listed in `CMakeLists.txt` (plus the generated production key source when set); links `eboot_hal` |
| `eboot_stage1` | static library | `stage1/main.c`, `boot_scan.c`, `boot_select.c`, `jump_app.c`; links `eboot_core` |

### With `EBLDR_BOARD` set

| Target | Kind | When |
|--------|------|------|
| `board_<name>` | static library from `boards/<name>/board_<name>.c` | any board, host or cross |
| `ebldr_stage0` | `ebldr_stage0.elf`, plus `ebldr_stage0.bin` (objcopy) and `ebldr_stage0.map` | cross build and `boards/<name>/<name>_stage0.ld` exists |
| `eboot_firmware` | `eboot_firmware.elf`, plus `eboot_firmware.bin` | cross build and `boards/<name>/<name>_stage1.ld` exists |
| `flash` | runs `tools/eflash.py flash --board <name> --image <build>/eboot_firmware.bin --verify --reset` | cross build and Python 3 found |
| `flash_stage0` | runs `tools/eflash.py flash --board <name> --image <build>/ebldr_stage0.bin` | cross build and Python 3 found |
| `flash_info` | runs `tools/eflash.py info --board <name>` | cross build and Python 3 found |

Only `stm32f4` and `cortex_r5` have both linker scripts today, so only they
produce `ebldr_stage0` and `eboot_firmware`. `ebldr_stage0` is built with
`-fno-tree-loop-distribute-patterns` and links
`stage0/libc_min.c` for `memcpy`/`memset`. On `cortex_r5` its reset entry is
`boards/cortex_r5/r5_stage0_startup.S` (ASM is enabled for it); on other
boards it is `stage0/reset_entry.c`.

With `EBLDR_VERIFY_STAGE1=ON` on a cross build, a custom command runs
`tools/embed_stage1_hash.py --input <build>/eboot_firmware.bin --output
<build>/stage1_hash.c` after `eboot_firmware` is built, and `stage1_hash.c`
(defining `stage1_expected_hash` and `stage1_expected_size`) is compiled
into `ebldr_stage0`. This needs Python 3. If the board has no
`<name>_stage1.ld`, the configure fails ("has no stage-1 linker script") and
asks for `-DEBLDR_VERIFY_STAGE1=OFF`; every port other than `stm32f4` and
`cortex_r5` hits this when cross compiled.

### With `EBLDR_BUILD_TESTS=ON` (host only)

`tests/CMakeLists.txt` builds one `eboot_test_<name>` executable per unit
test and registers it with CTest as `test_<name>`: 48 tests. If `valgrind`
is on the `PATH`, each also gets a `valgrind_test_<name>` test labelled
`valgrind`. Test executables are compiled with `-Werror=format` (GCC/Clang),
and a test target whose name does not start with `eboot_` fails the
configure.

With `EBLDR_BUILD_FUZZ=ON` and Clang, `tests/fuzz/` adds `fuzz_image_verify`,
`fuzz_recovery_protocol`, `fuzz_fw_update`, `fuzz_crypto`, `fuzz_fdt` and
`fuzz_bootctl`, each compiled and linked with
`-fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer`.

## build.yaml

`build.yaml` is read by `ebuild`, a separate EmbeddedOS build tool, not by
CMake. It selects the CMake backend with `cmake.build_type: Release` and
`cmake.defines.EBLDR_BUILD_TESTS: "ON"`, and declares a host `gcc` /
`x86_64` toolchain. Its comments say that a board build sets
`cmake.defines.EBLDR_BOARD` and `cmake.toolchain_file`.

## Examples

```bash
# Host: core libraries and unit tests
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DEBLDR_BUILD_TESTS=ON

# Host with ASan/UBSan
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DEBLDR_BUILD_TESTS=ON -DEBLDR_SANITIZE=ON

# Fuzz harnesses (Clang)
cmake -S . -B build-fuzz -DCMAKE_C_COMPILER=clang -DEBLDR_BUILD_TESTS=ON -DEBLDR_BUILD_FUZZ=ON

# stm32f4 bring-up (test key, never ship)
cmake -S . -B build-f4 -DEBLDR_BOARD=stm32f4 -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake

# stm32f4 release with your own key
cmake -S . -B build-f4-rel -DEBLDR_BOARD=stm32f4 -DCMAKE_BUILD_TYPE=MinSizeRel \
  -DEBLDR_PRODUCTION_KEY=<64 hex characters> \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake

# A port without linker scripts: libraries only
cmake -S . -B build-nrf52 -DEBLDR_BOARD=nrf52 -DCMAKE_BUILD_TYPE=Debug \
  -DEBLDR_VERIFY_STAGE1=OFF -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake
```
