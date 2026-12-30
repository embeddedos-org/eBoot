<!-- generated: eos-ai-scaffold -->
# Testing Standards

A test exists to fail when the code is wrong. A test that passes regardless of
the implementation is worse than none: it consumes time and buys confidence
that is not real.

## What must be tested

- **Unit** — logic and its branches, including edge cases.
- **Integration** — real boundaries between components, not mocked ones.
- **Regression** — every fixed defect gets a test that would have caught it.
- **Failure cases** — the error paths, not only the happy path.

## The one check that matters

**Break the code and watch the test fail.** Then restore it and watch the test
pass.

A test that has never been observed failing has not been shown to test
anything. This takes seconds and catches the whole category of tests that
assert on the wrong thing, mock away the code under test, or pass because of a
default rather than the logic.

Do this for every test that backs an acceptance criterion. If a test still
passes with the implementation broken, the test is the defect.

## Coverage

Target 95% or higher on new and changed code where the toolchain measures it.

Coverage is a floor, not a goal. 100% coverage with assertion-free tests proves
nothing, and a repository with no coverage tooling is not exempt from testing —
it is exempt from the number. Where coverage cannot be measured here, say so
and report the check as `NOT RUN` rather than estimating a percentage.

Prefer a smaller number of tests that would actually fail.

## Rules

- Every acceptance criterion maps to at least one test that fails without the
  change, confirmed by breaking it.
- Tests are deterministic. No dependence on wall-clock time, network, ordering,
  filesystem state, or randomness without a fixed seed.
- Test behaviour through the public interface, not private internals. A test
  that breaks on every refactor of correct code is a maintenance cost, not a
  safety net.
- Mock at the boundary you own, not the code under test. A test that mocks the
  function it is testing verifies the mock.
- Never change the implementation to make a test pass without first
  establishing which of the two is wrong.
- Never delete or skip a failing test to get green. If a test must be skipped,
  say so in the report, with the reason.
- Fixtures contain no real credentials, tokens or personal data.

## Edge cases worth covering by default

Empty input, single element, maximum size, boundary values, duplicates,
unicode and non-ASCII, null and undefined, concurrent access where relevant,
and the failure of every external call.

## Reporting

Report results with actual command output, not a summary. State the number
passed, failed and skipped. A skipped test is not a passing test.

Any test that could not be run in this environment is named, with the reason,
and marked `NOT RUN` or `UNKNOWN` per [VERIFY.md](./VERIFY.md).

## Running the tests in eBoot

eBoot has two test suites, run separately. Both run on the host; nothing here
needs a board.

**C unit tests (CTest).** Each `tests/unit/test_<name>.c` is built as
`eboot_test_<name>` and registered as the CTest test `test_<name>` in
`tests/CMakeLists.txt`. They are built only with `EBLDR_BUILD_TESTS=ON` in a
native (not cross-compiled) configure:

```bash
cmake -B build -DEBLDR_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure --no-tests=error
```

With a multi-configuration generator (Visual Studio, Xcode), select the
configuration in both steps, as `nightly.yml` does:
`cmake --build build --config Release` and `ctest ... -C Release`.
`ctest --test-dir` needs CMake 3.20 or later (the project itself requires
3.15); with an older CMake, run `ctest` from inside `build`.
Pass `--no-tests=error` (CMake 3.17 or later; older versions ignore it):
without it CTest exits 0 when no tests were registered, which is a pass that
ran nothing. On older CMake, check the output for `No tests were found`.
Add `-R <regex>` to run a subset.
`-DEBLDR_SANITIZE=ON` builds with AddressSanitizer and UBSan (GCC or Clang). If
Valgrind is installed at configure time, each suite also gets a
`valgrind_test_<name>` variant, selectable with `ctest -L valgrind`.

**Python tests (pytest).** There is no pytest configuration file; default
discovery of `test_*.py` applies.

```bash
pip install -r requirements.txt
python3 -m pytest tests/ -v
```

`run_all_tests.py` runs pytest over `tests/unit`, `tests/functional`,
`tests/performance` and `tests/simulation`. It does not run CTest. Some Python
tests configure the project with `cmake`, compile a probe with the host C
compiler, or run a bash script, and skip or fail where those tools are missing.
The signing tests skip without the `cryptography` package.
`tests/unit/test_eos_sign_payload_offset.py` and
`tests/unit/test_fw_update_test_sigs.py` turn that skip into an error when
`EOS_REQUIRE_SIGNING_TESTS` is set, as it is in CI;
`tests/unit/test_sign_image.py` skips regardless of that variable.

**Fuzz harnesses.** `tests/fuzz/` builds libFuzzer targets with Clang when
both `EBLDR_BUILD_TESTS=ON` and `EBLDR_BUILD_FUZZ=ON` are set. They are not
CTest tests; run a binary directly, for example
`build/tests/fuzz/fuzz_image_verify -max_total_time=60`.

**Generated vectors.** The headers in `tests/vectors/` are produced by the
`tools/gen_*.py` scripts named at the top of each header. Regenerate them;
do not edit them by hand.

**What CI runs.** The `test` job in `.github/workflows/ci.yml` runs CTest
(GCC 12, Release) and then `pytest tests/` with coverage. The `fuzz-build` job
builds the fuzz targets and runs each for five seconds. Both feed the `CI Gate`
job, which fails unless every gated job succeeded. Nightly and weekly
workflows repeat CTest on Ubuntu, Windows and macOS, and the nightly
`sanitizers` job runs CTest under ASan and UBSan.

**Coverage in this repository.** `.coveragerc` sets `fail_under = 100`; CI
overrides it with `--cov-fail-under=0` and uploads `coverage.xml` to Codecov,
whose project and patch targets are 100% (`codecov.yml`). No C coverage is
collected.

**Placeholder tests.** `tests/functional/`, `tests/performance/`,
`tests/simulation/` and `tests/unit/test_unit_core.py` assert on local
constants and do not call eBoot code. They pass regardless of the
implementation, so do not cite them as evidence for a change.
