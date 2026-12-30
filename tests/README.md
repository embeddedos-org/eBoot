# eBoot tests

This directory holds the host-side tests for eBoot: C unit suites run by
CTest, Python tests run by pytest, libFuzzer harnesses, and the committed
test vectors the C suites compile against. Nothing here runs on a target
board; every C suite links the platform-agnostic `eboot_core` library (and,
for some suites, a board source file compiled for the host) and runs
natively.

## Layout

| Path | Contents | Run by |
|------|----------|--------|
| `CMakeLists.txt` | Registers every C unit suite with CTest, the optional Valgrind variants, and `fuzz/` | CMake, when `EBLDR_BUILD_TESTS=ON` |
| `unit/test_*.c` | C unit suites, one executable per file | CTest |
| `unit/test_*.py` | Python unit tests: tools under `tools/`, CMake configure-time gates, workflow and CMake bookkeeping checks, generated-file freshness | pytest |
| `functional/test_functional_e2e.py` | One placeholder test | pytest |
| `performance/test_performance_benchmarks.py` | One placeholder timing test | pytest |
| `simulation/test_emulation_simulation.py` | One placeholder test | pytest |
| `fuzz/` | libFuzzer harnesses (`fuzz_*.c`) and their `CMakeLists.txt` | CMake, when `EBLDR_BUILD_TESTS=ON` and `EBLDR_BUILD_FUZZ=ON` |
| `vectors/*.h` | Generated, committed C test vectors and signed-image fixtures | Included by the C suites |
| `production_test_suite.py`, `run_comprehensive_tests.py`, `run_extended_tests.py`, `simulate_tests.py` | Standalone scripts that model bootloader logic in Python | Run by hand only |
| `test_emulation_simulation.c`, `test_performance_benchmarks.c` | Standalone C programs | Nothing; not built by any CMake file |

The tests under `functional/`, `performance/` and `simulation/`, and
`unit/test_unit_core.py`, assert on local constants and do not import or call
any eBoot code. They pass regardless of the implementation.

The four top-level Python scripts are not collected by pytest (their file
names do not match `test_*.py`) and no workflow runs them. The two top-level
C files are not referenced by any CMake file or workflow.

## Prerequisites

- CMake 3.15 or later (the project minimum), a C11 compiler, and a build tool
  (Ninja or Make). The `ctest --test-dir` commands below need CMake 3.20 or
  later; with an older CMake, run `ctest` from inside the build directory.
- Python 3 with the packages in `requirements.txt` (`pyyaml`, `pytest`,
  `pyserial`, `cryptography`). Some Python tests also need `cmake` and a C
  compiler on `PATH` (they configure the project or compile a probe), and
  `unit/test_ci_gate.py` runs `.github/scripts/ci-gate-check.sh`, which needs
  `bash` and `jq`. CI runs the Python tests on Ubuntu; on other hosts expect
  these tests to fail or skip if the tools are missing.
- Clang, for the fuzz harnesses only.
- Valgrind, optional, for the `valgrind_*` CTest variants.

## C unit tests (CTest)

Tests build only in a native (not cross-compiled) configure with
`EBLDR_BUILD_TESTS=ON` (`CMakeLists.txt`, the "Unit Tests" block):

```bash
cmake -B build -DEBLDR_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure --no-tests=error
```

`--no-tests=error` matters: without it CTest exits 0 when it finds no tests,
so a configure that silently dropped `EBLDR_BUILD_TESTS` would look like a
pass. CI passes it in every job that runs CTest. The option needs CMake 3.17
or later; older versions ignore it, so check their output for
`No tests were found`. With a multi-configuration generator (Visual Studio,
Xcode), add `--config Release` to the build and `-C Release` to `ctest`, as
`nightly.yml` does.

Naming, as set by `tests/CMakeLists.txt`:

- Each `unit/test_<name>.c` builds an executable `eboot_test_<name>` and
  registers a CTest test named `test_<name>`. There are 48 on `master`.
- Every test target must start with `eboot_`. A configure-time check fails
  otherwise, so the targets cannot collide with same-named targets in `eos`
  when `ebuild` builds both repositories as one CMake project.
- With GCC or Clang, every test executable is compiled with
  `-Werror=format`.

Run one suite, or a subset by regular expression:

```bash
ctest --test-dir build -R '^test_crypto$' --output-on-failure
ctest --test-dir build -R stm32f4 --output-on-failure
```

Or run the executable directly, for example `build/tests/eboot_test_crypto`.

### Valgrind variants

If `find_program(VALGRIND valgrind)` succeeds at configure time, each
registered suite also gets a test `valgrind_test_<name>` that runs the same
executable under `valgrind --leak-check=full --error-exitcode=1 --quiet`,
labelled `valgrind`. The list is derived from the registered suites, so a new
suite gets a Valgrind variant without editing the block.

```bash
ctest --test-dir build -L valgrind --output-on-failure
```

### Sanitizers

`EBLDR_SANITIZE=ON` adds `-fsanitize=address,undefined
-fno-omit-frame-pointer` to compile and link flags for host builds with GCC or
Clang. It has no effect when cross-compiling.

```bash
cmake -B build-asan -DEBLDR_BUILD_TESTS=ON -DEBLDR_SANITIZE=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build-asan --parallel
ctest --test-dir build-asan --output-on-failure --no-tests=error
```

The nightly `sanitizers` job does not use this option; it passes the same
flags through `CMAKE_C_FLAGS` and `CMAKE_EXE_LINKER_FLAGS` directly.

## Python tests (pytest)

There is no pytest configuration file (`pytest.ini`, `pyproject.toml`,
`setup.cfg`, `tox.ini` or `conftest.py`); pytest's default discovery of
`test_*.py` applies.

```bash
pip install -r requirements.txt
python3 -m pytest tests/ -v
```

`run_all_tests.py` at the repository root runs
`python -m pytest tests/unit tests/functional tests/performance tests/simulation -v`
and exits with pytest's return code. It runs only the Python tests, not CTest.

Skips and the CI override:

- `unit/test_eos_sign_payload_offset.py` and `unit/test_fw_update_test_sigs.py`
  skip when `cryptography` is not installed, unless the environment variable
  `EOS_REQUIRE_SIGNING_TESTS` is set, in which case the missing import is an
  error. The CI `test` job sets it.
- Tests that configure the project (for example
  `unit/test_production_key_gate.py`) skip when `cmake` is not on `PATH`.
- Some tests are marked POSIX-only and skip on Windows (for example
  `unit/test_imgpack.py`, `unit/test_eflash_templates.py`).

Coverage: `.coveragerc` sets `fail_under = 100`, which this suite does not
meet. CI runs pytest with `--cov=. --cov-report=xml --cov-fail-under=0`, which
disables that local floor, and uploads `coverage.xml` to Codecov; the Codecov
targets are in `codecov.yml`.

## Fuzz harnesses

`tests/fuzz/CMakeLists.txt` builds six libFuzzer targets, each linked against
`eboot_core` with `-fsanitize=fuzzer,address,undefined
-fno-omit-frame-pointer`:

| Target | Source |
|--------|--------|
| `fuzz_image_verify` | `fuzz/fuzz_image_verify.c` |
| `fuzz_recovery_protocol` | `fuzz/fuzz_recovery_protocol.c` |
| `fuzz_fw_update` | `fuzz/fuzz_fw_update.c` |
| `fuzz_crypto` | `fuzz/fuzz_crypto.c` |
| `fuzz_fdt` | `fuzz/fuzz_fdt.c` |
| `fuzz_bootctl` | `fuzz/fuzz_bootctl.c` |

`fuzz/` is added from `tests/CMakeLists.txt`, so `EBLDR_BUILD_FUZZ=ON` builds
nothing unless `EBLDR_BUILD_TESTS=ON` is also set. With a compiler other than
Clang the fuzz `CMakeLists.txt` prints a warning and skips the targets.

```bash
cmake -B build/fuzz -DEBLDR_BUILD_TESTS=ON -DEBLDR_BUILD_FUZZ=ON \
      -DCMAKE_C_COMPILER=clang -DCMAKE_BUILD_TYPE=Debug
cmake --build build/fuzz --parallel
./build/fuzz/tests/fuzz/fuzz_image_verify -max_total_time=60
```

The harnesses are not registered with CTest. The CI `fuzz-build` job builds
them and runs each for 5 seconds (`-max_total_time=5`) as a smoke test; no
workflow runs a longer fuzzing campaign.

## Test vectors and fixtures

The headers in `vectors/` are generated by scripts in `tools/` and committed.
Do not edit them by hand; regenerate them. Each generator is deterministic
(fixed keys and payloads) and writes to stdout:

| Header | Generator | Used by | Drift check |
|--------|-----------|---------|-------------|
| `vectors/fw_update_test_sigs.h` | `tools/gen_fw_update_test_sigs.py` | `unit/test_fw_update.c`, `unit/test_fw_transport.c`, `unit/test_keystore.c`, `unit/test_keystore_production.c` | `unit/test_fw_update_test_sigs.py` compares generator output with the committed file |
| `vectors/signed_image_fixture.h` | `tools/gen_signed_image_fixture.py` | `unit/test_eos_sign_boot_path.c` | None |
| `vectors/bootloader_replace_fixture.h` | `tools/gen_bootloader_replace_fixture.py` | `unit/test_bootloader_replace.c` | None |
| `vectors/ed25519_contract_vectors.h` | `tools/gen_ed25519_contract_vectors.py` | `unit/test_ed25519_contract.c` | The C suite recomputes a digest over the vectors and compares it with a literal pinned in its source |

```bash
python3 tools/gen_fw_update_test_sigs.py       > tests/vectors/fw_update_test_sigs.h
python3 tools/gen_signed_image_fixture.py      > tests/vectors/signed_image_fixture.h
python3 tools/gen_bootloader_replace_fixture.py > tests/vectors/bootloader_replace_fixture.h
python3 tools/gen_ed25519_contract_vectors.py  > tests/vectors/ed25519_contract_vectors.h
```

All four sign or verify with published keys (RFC 8032 section 7.1 test keys,
or a fixed seed in `gen_signed_image_fixture.py`). None is a production trust
anchor. All except `gen_ed25519_contract_vectors.py` need `cryptography`.

`tools/gen_image_schema.py` is the same pattern for a file outside `tests/`:
it regenerates `configs/image.schema.yaml` from `include/eos_image.h`
(`python3 tools/gen_image_schema.py [--out PATH] [--cc CC]`), and
`unit/test_image_schema.py` fails if the committed schema differs from its
output.

## Adding a test

- A new C suite: add `unit/test_<name>.c`, then an `add_executable(eboot_test_<name> ...)`,
  `add_test(NAME test_<name> ...)` and `list(APPEND EBLDR_UNIT_TESTS test_<name>)`
  block to `tests/CMakeLists.txt`. `unit/test_cmake_test_registration.py`
  fails if a C file under `unit/` is not registered.
- Count tests rather than hard-coding totals in `main()`;
  `unit/test_suite_bookkeeping.py` checks for that pattern.
- A new Python test: add `unit/test_<name>.py`. If it needs a package not yet
  in `requirements.txt`, add it there; `unit/test_requirements.py` checks that
  every `importorskip` dependency is declared.

## Where CI runs these

| Workflow | Job | What it runs |
|----------|-----|--------------|
| `.github/workflows/ci.yml` | `test` (Build & Test (Linux x86_64)) | CTest with GCC 12, then `pytest tests/` with coverage |
| `.github/workflows/ci.yml` | `fuzz-build` (Fuzz Harness Build) | Builds the fuzz targets with Clang, runs each for 5 s |
| `.github/workflows/build.yml` | `test-host` (Host Build & Tests) | CTest |
| `.github/workflows/nightly.yml` | `native-build` | CTest on Ubuntu, Windows and macOS |
| `.github/workflows/nightly.yml` | `sanitizers` | CTest with ASan and UBSan |
| `.github/workflows/weekly.yml` | `full-build` | CTest on Ubuntu, Windows and macOS |
| `.github/workflows/weekly.yml` | `valgrind` | A Valgrind loop over built executables (see below) |
| `.github/workflows/release.yml` | `validate` | CTest, on version tags |

The weekly `valgrind` job searches `build` for executables named `test_*`,
but the test executables are named `eboot_test_*`, and each Valgrind call ends
in `|| true`. As written on `master`, it does not run or fail on any test
executable. Running CTest with Valgrind installed (the `valgrind_*` variants
above) is the path that does check them.
