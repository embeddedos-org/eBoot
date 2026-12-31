# Contributing to eboot

Thank you for your interest in contributing to eBootloader!

## Getting Started

1. Fork the repository
2. Create a feature branch: `git checkout -b feat/my-feature`
3. Make your changes
4. Run the build and tests locally
5. Submit a pull request

## Prerequisites

| Tool | Minimum Version | Purpose |
|---|---|---|
| **CMake** | 3.16+ | Build system |
| **GCC / Clang / MSVC** | GCC 10+, Clang 12+, MSVC 2019+ | C11 compiler |
| **Python** | 3.8+ | Config generation scripts |
| **PyYAML** | 6.0+ | `pip install -r requirements.txt` |
| **arm-none-eabi-gcc** | 10+ | *(optional)* ARM Cortex-M cross-compilation |
| **aarch64-linux-gnu-gcc** | 10+ | *(optional)* AArch64 cross-compilation |
| **riscv64-linux-gnu-gcc** | 10+ | *(optional)* RISC-V 64 cross-compilation |

## Development Setup

### Native Build (Host)

```bash
git clone https://github.com/embeddedos-org/eboot.git
cd eboot
cmake -B build -DEBLDR_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

### Cross-Compilation

A build of a real board needs `-DCMAKE_BUILD_TYPE=Debug`, which uses the
published development key and is for bring-up only, or
`-DEBLDR_PRODUCTION_KEY=<64 hex characters>`. Without one of them CMake refuses
to configure.

Only `stm32f4` and `cortex_r5` have a stage-1 linker script. For any other board
pass `-DEBLDR_VERIFY_STAGE1=OFF`; the build then produces static libraries, not a
bootloader image.

```bash
# ARM Cortex-M (bare-metal)
cmake -B build-arm -DEBLDR_BOARD=stm32f4 -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake
cmake --build build-arm

# AArch64 Linux (e.g. RPi4)
cmake -B build-aarch64 -DEBLDR_BOARD=rpi4 -DCMAKE_BUILD_TYPE=Debug \
  -DEBLDR_VERIFY_STAGE1=OFF \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/aarch64-linux-gnu.cmake
cmake --build build-aarch64

# RISC-V 64
cmake -B build-riscv -DEBLDR_BOARD=riscv64_virt -DCMAKE_BUILD_TYPE=Debug \
  -DEBLDR_VERIFY_STAGE1=OFF \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/riscv64-linux-gnu.cmake
cmake --build build-riscv
```

### Config Generation Testing

```bash
pip install -r requirements.txt
python scripts/generate_config.py configs/example_boot.yaml /tmp/generated/
```

## Test Suites

eboot includes 19 C unit test suites that run natively on the host, plus a
set of Python tests that check the build files and tooling statically:

| Test | Covers |
|---|---|
| `test_bootctl` | Boot control block save/load, CRC, rollback |
| `test_crypto` | SHA-256 against known vectors |
| `test_image_verify` | Image header parse bounds |
| `test_image_abi` | Firmware image header ABI compatibility |
| `test_recovery` | Recovery-mode UART protocol handler |
| `test_slot_size_bounds` | `verify_slot()` rejects `image_size` larger than the slot |
| `test_fw_transport` | UART raw / XMODEM / YMODEM firmware transport framing |
| `test_device_table` | Device table create, add, validate |
| `test_runtime_svc` | Runtime variable get/set/delete |
| `test_board_config` | Pin/memory/IRQ config lookup |
| `test_multicore` | Core state management, SMP/AMP init |
| `test_board_registry` | Board register, find, activate |
| `test_slot_manager` | Production firmware slot manager |
| `test_boot_log` | Boot log subsystem |
| `test_ed25519` | Ed25519 signature verification (RFC 8032) |
| `test_keystore` | Boot keystore management |
| `test_rollback` | Anti-rollback security counter |
| `test_storage` | Unified storage bounds checking |
| `test_ecc` | ECC scrub-region and request range validation |

Every `tests/unit/test_*.c` suite must be registered in `tests/CMakeLists.txt`
with both an `add_executable()` and an `add_test()`. A suite that is not
registered is never compiled and never run, and nothing else in the build
reports it as missing, so `tests/unit/test_cmake_test_registration.py` checks
this and fails if a suite is left out.

Run all tests:

```bash
cmake -B build -DEBLDR_BUILD_TESTS=ON
cmake --build build --config Release
ctest --test-dir build --output-on-failure -C Release
```

## CI Requirements

All pull requests must pass the following CI checks before merging:

### Required Status Checks

| Check | Platform | What It Validates |
|---|---|---|
| **Build (ubuntu-latest)** | Linux | GCC build + all 7 unit tests |
| **Build (windows-latest)** | Windows | MSVC build + all 7 unit tests |
| **Build (macos-latest)** | macOS | Clang build + all 7 unit tests |
| **Config Generation** | Linux | `generate_config.py` produces valid headers and linker scripts |

### How to Verify Locally

Before submitting a PR, ensure all checks pass:

```bash
# 1. Build + test on your host
cmake -B build -DEBLDR_BUILD_TESTS=ON
cmake --build build --config Release
ctest --test-dir build --output-on-failure -C Release

# 2. Config generation
pip install -r requirements.txt
python scripts/generate_config.py configs/example_boot.yaml /tmp/out/
test -f /tmp/out/eboot_generated_layout.h
test -f /tmp/out/eboot_generated_memory.ld
```

### Nightly Regression (Informational)

The nightly workflow runs additional cross-compilation checks that are not required for PRs but are monitored for regressions:

- Cross-compile for AArch64 Linux (`aarch64-linux-gnu-gcc`)
- Cross-compile for RISC-V 64 (`riscv64-linux-gnu-gcc`)
- Cross-compile for ARM Cortex-M (`arm-none-eabi-gcc`)

## Code Guidelines

### C Style

- **Standard:** C11 (`-std=c11`)
- **Warnings:** `-Wall -Wextra` must compile clean (zero warnings)
- **Platform guards:** All platform-specific code must be guarded:
  - `#if defined(__APPLE__)` for macOS
  - `#if defined(_MSC_VER)` for MSVC/Windows
  - `#if defined(__GNUC__) || defined(__clang__)` for GCC/Clang
  - `#if defined(__ARM_ARCH)` for ARM-specific code
- **No `printf` in production paths** — use `eos_hal_uart_send()` for output
- **Include guards:** Use `#ifndef HEADER_NAME_H` / `#define` / `#endif`
- **Types:** Use `<stdint.h>` types (`uint32_t`, `int8_t`, etc.)
- **C++ compatibility:** All public headers must have `extern "C"` guards

### Commit Messages

Follow [Conventional Commits](https://www.conventionalcommits.org/):

```
feat: add SPI transport for firmware update
fix: bootctl CRC calculation on big-endian targets
docs: update board porting guide
ci: add ARM Cortex-M cross-compilation to nightly
chore: bump version to 0.4.0
```

### Pull Request Checklist

- [ ] Code compiles with zero warnings on GCC, Clang, and MSVC
- [ ] All existing tests pass
- [ ] New features include unit tests in `tests/unit/`
- [ ] Platform-specific code has `#ifdef` guards for all 3 OS targets
- [ ] No hardcoded paths (use platform abstractions)
- [ ] Commit messages follow conventional commits format

## Adding a New Board Port

1. Create `boards/<name>/board_<name>.c` implementing `eos_board_ops_t`
2. Create `boards/<name>/board_<name>.h` with memory map constants
3. Add the board to `CMakeLists.txt` via `eboot_add_board()`
4. Optionally add linker scripts (`<name>_stage0.ld`, `<name>_stage1.ld`)
5. Add the board name to the help text in `CMakeLists.txt`
6. Run `python3 tools/board_ops_status.py` and commit the regenerated
   `docs/board-ops-status.md` and `docs/board-ops-status.json`. Do the same
   after changing an existing port's ops table or `eos_board_ops_t`:
   `tests/unit/test_board_ops_status.py` fails while the two files do not
   describe the tree

## Reporting Issues

- Use GitHub Issues with the appropriate label (`bug`, `enhancement`, `question`)
- Include: OS, compiler version, board target, and full error output
- For build failures: attach the full CMake configure + build log

## License

By contributing, you agree that your contributions will be licensed under the MIT License.
