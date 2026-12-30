# Development

## Contribution source of truth

[CONTRIBUTING](https://github.com/embeddedos-org/eBoot/blob/master/CONTRIBUTING.md)

Before proposing a change, also review the [README](https://github.com/embeddedos-org/eBoot/blob/master/README.md). Keep changes scoped, add tests appropriate to the affected behavior, and follow the repository's current automation and review requirements.

Pull requests must reference a closing issue: the `Linked issue policy`
workflow (`.github/workflows/linked-issue.yml`) runs on every pull request.
Commit messages follow Conventional Commits (`feat:`, `fix:`, `docs:`, ...),
as described in CONTRIBUTING.

## Build and dependency inputs found

| File | Role |
|---|---|
| `CMakeLists.txt` | Top-level build; CMake 3.15 or newer; options `EBLDR_BOARD` (default `none`), `EBLDR_BUILD_TESTS`, `EBLDR_VERIFY_STAGE1`, `EBLDR_HARDENING`, `EBLDR_SANITIZE`, `EBLDR_BUILD_FUZZ`, `EBLDR_PRODUCTION_KEY`, `EBLDR_ALLOW_DEV_KEY`, `EBLDR_ALLOW_NO_ROLLBACK_COUNTER` |
| `tests/CMakeLists.txt` | C unit test targets; added only when `EBLDR_BUILD_TESTS=ON` and not cross-compiling. Adds `valgrind_<test>` entries when `valgrind` is found |
| `tests/fuzz/CMakeLists.txt` | libFuzzer targets; needs `EBLDR_BUILD_TESTS=ON`, `EBLDR_BUILD_FUZZ=ON` and Clang (other compilers get a warning and no targets) |
| `requirements.txt` | Python packages: `pyyaml`, `pytest`, `pyserial`, `cryptography` |
| `toolchains/*.cmake` | Cross toolchains: `arm-none-eabi`, `arm-none-eabi-r5`, `aarch64-linux-gnu`, `riscv64-linux-gnu`, `riscv64-unknown-elf` |
| `Dockerfile` | Ubuntu 22.04 build image; its build steps end in `\|\| true`, so a failed build does not fail the image |

## Tests found in the default-branch tree

| Location | Contents | Runner |
|---|---|---|
| `tests/unit/test_*.c` | 48 C unit test sources | CTest (`tests/CMakeLists.txt`) |
| `tests/unit/test_*.py` | 31 Python test modules for the tools, build files and docs | pytest |
| `tests/functional/`, `tests/performance/`, `tests/simulation/` | Python suites | pytest |
| `tests/fuzz/fuzz_*.c` | 6 libFuzzer harnesses (`bootctl`, `crypto`, `fdt`, `fw_update`, `image_verify`, `recovery_protocol`) | built with `EBLDR_BUILD_FUZZ=ON` |
| `tests/vectors/` | Shared C test fixtures and signature vectors | included by the C tests |
| `ci/security_test.sh` | Sanitizer build, unit tests, 60 s fuzz runs, Valgrind | run by hand; no workflow calls it |

Every `tests/unit/test_*.c` must be registered in `tests/CMakeLists.txt` with
`add_executable()` and `add_test()`; `tests/unit/test_cmake_test_registration.py`
fails otherwise.

## Documented test commands

Native build with unit tests:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DEBLDR_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Python tests (`run_all_tests.py` runs pytest over `tests/unit`,
`tests/functional`, `tests/performance` and `tests/simulation`):

```bash
python3 -m pip install -r requirements.txt
python3 run_all_tests.py
```

`tests/unit/test_image_schema.py` compiles a probe with `$CC` (default `cc`);
set `CC` where `cc` does not exist, for example on Windows.

Board-port and config checks:

```bash
python3 tools/board_ops_status.py --check
python3 tools/board_memory_map.py --check
python3 scripts/generate_config.py configs/example_boot.yaml /tmp/generated/
```

Fuzz harnesses (Clang):

```bash
cmake -B build/fuzz -DEBLDR_BUILD_TESTS=ON -DEBLDR_BUILD_FUZZ=ON \
  -DCMAKE_C_COMPILER=clang -DCMAKE_BUILD_TYPE=Debug
cmake --build build/fuzz
./build/fuzz/tests/fuzz/fuzz_image_verify -max_total_time=60
```

Cross-compile check for the reference board. A board build that is not
`Debug` needs `-DEBLDR_PRODUCTION_KEY=<64 hex characters>` or
`-DEBLDR_ALLOW_DEV_KEY=ON`:

```bash
cmake -B build/stm32 -DEBLDR_BOARD=stm32f4 -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake
cmake --build build/stm32 --parallel
```

## Continuous integration

`.github/workflows/ci.yml` (push to `master`, `main`, `develop` and `v*`
tags; pull requests to `master`, `main`) runs on `ubuntu-22.04`:

| Job | What it does |
|---|---|
| Build & Test (Linux x86_64) | GCC 12 Release host build with tests, `ctest --no-tests=error`, then `pytest tests/` with coverage and `EOS_REQUIRE_SIGNING_TESTS=1` |
| Cross-compile ARM Cortex-M4 | `stm32f4` Release build with `EBLDR_ALLOW_DEV_KEY=ON` |
| Fuzz Harness Build | Builds the fuzz targets with Clang and runs each for 5 s |
| Static Analysis | `cppcheck --enable=all --error-exitcode=1` over `core/`, `hal/`, `stage0/`, `stage1/`, `boards/` |
| CI Gate | Fails unless the four jobs above all succeeded |
| Create GitHub Release | Only on `v*` tags, after the host and ARM jobs |

`.github/workflows/build.yml` adds a host build, an `stm32f4` cross-compile
with a stage-0 size gate, a cppcheck job, and a link check of the Cortex-R5
stage-0 startup against `cortex_r5_stage0.ld`. Other workflows in
`.github/workflows/` cover CodeQL, Scorecard, nightly and weekly runs,
simulation, releases and docs publishing.

## Verification baseline

This page was checked against `master` at
[`9e34e24`](https://github.com/embeddedos-org/eBoot/commit/9e34e24). Re-check
the source tree when that commit is no longer current.
