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

```bash
# ARM Cortex-M (bare-metal)
cmake -B build-arm -DEBLDR_BOARD=stm32f4 \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake
cmake --build build-arm

# AArch64 Linux (e.g. RPi4)
cmake -B build-aarch64 -DEBLDR_BOARD=rpi4 \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/aarch64-linux-gnu.cmake
cmake --build build-aarch64

# RISC-V 64
cmake -B build-riscv -DEBLDR_BOARD=riscv64_virt \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/riscv64-linux-gnu.cmake
cmake --build build-riscv
```

### Config Generation Testing

```bash
pip install -r requirements.txt
python scripts/generate_config.py configs/example_boot.yaml /tmp/generated/
```

## Test Suites

The C unit suites are `tests/unit/test_*.c`. They run natively on the host.
The Python tests in `tests/` check the build files, workflows and tools.
`ctest --test-dir build -N` lists the C suites of a configured build.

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

These checks run on a pull request. Which of them block a merge is a repository
setting, not something this file decides.

| Check | Workflow | What It Validates |
|---|---|---|
| **Linked Issue Gate** | Linked issue policy | The pull request closes an issue in this repository |
| **Build & Test (Linux x86_64)** | CI | Host build, C suites and Python tests |
| **Cross-compile ARM Cortex-M4** | CI | `stm32f4` build with the development key |
| **Fuzz Harness Build** | CI | The fuzz harnesses build and run for a few seconds |
| **Static Analysis (cppcheck + clang-tidy)** | CI | cppcheck; no step runs clang-tidy |
| **CI Gate** | CI | Every CI job above succeeded |
| **Host Build & Tests** | eBoot Build & Test | Host build and C suites |
| **Cross-compile STM32F4** | eBoot Build & Test | `stm32f4` build with a test production key, and the stage-0 size gate |
| **Static Analysis** | eBoot Build & Test | cppcheck |
| **Cross-assemble Cortex-R5 stage-0** | eBoot Build & Test | The `cortex_r5` stage-0 startup code |
| **Simulation Gate** | Simulation Sanity Test | EoSim installs and knows its platforms; it does not run eBoot |
| **Analyze (C/C++)** | CodeQL | CodeQL analysis |

A pull request that changes `docs/book/` also builds the book.

No pull request check builds eBoot on Windows or macOS. The nightly and weekly
workflows do.

### How to Verify Locally

Before submitting a PR, ensure all checks pass:

```bash
# 1. Build + test on your host
cmake -B build -DEBLDR_BUILD_TESTS=ON
cmake --build build --config Release
ctest --test-dir build --output-on-failure --no-tests=error -C Release

# 2. Python tests
pip install -r requirements.txt
python -m pytest tests/

# 3. Config generation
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
