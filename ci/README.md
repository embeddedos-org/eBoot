# ci/

This directory holds one script, `security_test.sh`, a local driver for
sanitizer, fuzzing and Valgrind runs. The GitHub Actions workflows live in
`.github/workflows/`, not here.

## security_test.sh

### What it is meant to do

The script header describes four steps, run in order with
`set -euo pipefail`:

1. Configure and build in `build-security/` at the repository root with
   Clang, `-fsanitize=address,undefined -fno-omit-frame-pointer -g`,
   `-DEBLDR_BUILD_FUZZ=ON` and `CMAKE_BUILD_TYPE=Debug`.
2. Run `ctest --output-on-failure --timeout 120` in that build directory.
3. Run five fuzz targets for 60 seconds each (`-max_total_time=60
   -print_final_stats=1`), each with its own corpus directory under
   `build-security/fuzz-corpus/<target>/`: `fuzz_image_verify`,
   `fuzz_recovery_protocol`, `fuzz_fw_update`, `fuzz_crypto`, `fuzz_bootctl`.
   A target whose binary is missing is reported as `SKIP` and does not fail
   the script.
4. Run `valgrind --leak-check=full --error-exitcode=1 --track-origins=yes
   --quiet` on `tests/test_crypto`, `tests/test_ed25519` and
   `tests/test_keystore` in the build directory. A missing binary is reported
   as `SKIP`.

It ends by printing `=== All security tests passed ===`.

### What it does on master

As written, steps 2 to 4 check nothing, and the script still prints the
success line:

- Step 1 does not pass `-DEBLDR_BUILD_TESTS=ON`. The top-level
  `CMakeLists.txt` adds `tests/` only when `EBLDR_BUILD_TESTS` is on, and
  `tests/fuzz/` is added from `tests/CMakeLists.txt`, so neither the unit
  tests nor the fuzz targets are configured.
- Step 2: with no tests registered, `ctest` prints `No tests were found!!!`
  and exits 0. The script does not pass `--no-tests=error`.
- Step 3: no fuzz binary exists, so every target is reported as `SKIP`.
- Step 4: the unit-test executables are named `eboot_test_<name>`
  (`tests/CMakeLists.txt`), not `test_<name>`, so every Valgrind entry is
  reported as `SKIP` even in a build that has tests.

Also:

- The fuzz list omits `fuzz_fdt`, which `tests/fuzz/CMakeLists.txt` builds.
- Valgrind and AddressSanitizer do not work together on one binary; even with
  the names corrected, step 4 would run Valgrind on ASan-instrumented
  executables.
- The script uses raw sanitizer flags rather than the `EBLDR_SANITIZE` CMake
  option, which adds the same `-fsanitize=address,undefined
  -fno-omit-frame-pointer` for native GCC or Clang builds.

### Running it

Requirements: Bash, CMake, Clang, `nproc` (GNU coreutils) and, for step 4,
Valgrind. The script locates the repository from its own path, so it can be
run from any directory:

```bash
./ci/security_test.sh
```

Output goes to `build-security/` at the repository root. Delete that
directory to start from a clean configure.

To get the coverage the script describes, run the equivalent steps by hand:

```bash
cmake -B build-security -DCMAKE_C_COMPILER=clang -DCMAKE_BUILD_TYPE=Debug \
      -DEBLDR_BUILD_TESTS=ON -DEBLDR_BUILD_FUZZ=ON -DEBLDR_SANITIZE=ON
cmake --build build-security --parallel
ctest --test-dir build-security --output-on-failure --no-tests=error -LE valgrind
./build-security/tests/fuzz/fuzz_image_verify -max_total_time=60
```

`-LE valgrind` excludes the Valgrind variants, which are registered in this
sanitizer build too if Valgrind is installed (see below). `ctest --test-dir`
needs CMake 3.20 or later.

For Valgrind, use a separate build without sanitizers; with Valgrind
installed at configure time, `tests/CMakeLists.txt` registers a
`valgrind_test_<name>` CTest variant for every unit suite
(`ctest -L valgrind`).

### Where CI calls it

Nowhere. No workflow under `.github/workflows/` and no other script in the
repository invokes `ci/security_test.sh`. The CI jobs that cover the same
ground are separate:

| Concern | Workflow and job |
|---------|------------------|
| Fuzz targets build and smoke-run (5 s each) | `ci.yml`, `fuzz-build` |
| Unit tests under ASan and UBSan | `nightly.yml`, `sanitizers` |
| Valgrind | `weekly.yml`, `valgrind` (it searches for `test_*` executables, which do not match the `eboot_test_*` names, and ignores Valgrind's exit status with `\|\| true`) |
