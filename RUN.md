# eBoot — TLV anti-rollback fix: build, test, and reproduce

Everything below runs on a plain Linux host (or macOS). No board, no
cross-compiler, no hardware needed — the native build compiles the
platform-agnostic core libraries and the whole unit-test suite.

The finding and the reasoning are in [`PROPOSAL.md`](PROPOSAL.md). The fix
landed on `master` as `abd4dab` ("Fix/authenticate tlv anti rollback (#93)");
the unpatched baseline is `13a7a02`. Commands below run from the root of a
clone of this repository.

---

## 0. Prerequisites

```bash
# Debian / Ubuntu
sudo apt update
sudo apt install -y build-essential cmake git python3 python3-pip valgrind

# macOS (Homebrew)
brew install cmake python git
```

Python bits used by the script-driven suites:

```bash
pip3 install -r requirements.txt    # pyyaml, pytest, pyserial, cryptography
```

> On newer Debian/Ubuntu, `pip3` may refuse to touch system packages. Either
> use a virtualenv, or append `--break-system-packages` to the command.

`valgrind` is optional. When CMake finds it, every unit test also gets a
`valgrind_<test>` entry (`tests/CMakeLists.txt`), so `ctest` runs 96 tests;
without it, 48. Everything else is identical.

---

## 1. Build

```bash
cd eBoot
cmake -B build -DEBLDR_BUILD_TESTS=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel
```

One `#warning` during the build is expected and intentional — it fires because
no production signing key is configured, so the RFC 8032 test-vector key is
being compiled in as the trust anchor.

---

## 2. Run the tests

```bash
ctest --test-dir build --output-on-failure
```

Expected on Linux: **`100% tests passed, 0 tests failed out of 96`** (48
without valgrind). The test for this fix is `test_tlv_auth`, which you can run
on its own:

```bash
./build/tests/eboot_test_tlv_auth
```

```
TLV authentication (anti-rollback counter)

  test_authenticated_tlv_counter_is_read                     [PASS]
  test_tampered_tlv_counter_is_rejected                      [PASS]
  test_tamper_is_invisible_to_signature_and_integrity        [PASS]
  test_unbound_tlv_area_is_not_trusted                       [PASS]
  test_image_without_tlv_area_still_reports_zero             [PASS]
  test_tlv_binding_fields_are_inside_the_signed_prefix       [PASS]
  test_oversized_tlv_len_is_rejected                         [PASS]
  test_tlv_area_must_fit_in_slot                             [PASS]
  test_hw_floor_uses_tlv_counter_not_image_version           [PASS]

9/9 passed
```

The script-driven suites:

```bash
python3 run_all_tests.py                  # pytest over tests/unit, functional, performance, simulation
python3 tests/production_test_suite.py    # expect a failure in SA-6.9 (pre-existing)
```

`run_all_tests.py` prints pytest's own pass and skip counts; there is no fixed
expected number, because the suite grows. Some of its tests configure the
project with `cmake`, so they need a host where a plain `cmake -S . -B dir`
finds a generator and a C compiler.

`production_test_suite.py` exits non-zero on any failure. `SA-6.9` wants the
string `sanitize` in `.github/workflows/ci.yml`, which is not there. It is
unrelated to this change and deliberately left alone. `Perf-3.2` times a pure
Python CRC32 against a 0.3 MB/s floor, so it can also fail on a slow or busy
host.

---

## 3. Reproduce the original vulnerability

This is the part worth doing yourself. It builds **upstream, unpatched** eBoot
in a throwaway worktree and runs the proof of concept against it.

```bash
export EBOOT="$PWD"          # run this from the root of the clone
git worktree add /tmp/eboot-upstream 13a7a02
cd /tmp/eboot-upstream
cmake -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel
gcc -I include "$EBOOT/poc/tlv_downgrade_poc.c" -o /tmp/poc \
    build/libeboot_core.a build/libeboot_hal.a -lm
/tmp/poc
```

**Before the fix — the downgrade succeeds:**

```
device anti-rollback floor      : 9
read_image_counter (untampered) : rc=0 counter=3
rollback_verify(3)              : -14  (rejected, as it should be)

after rewriting 4 TLV bytes:
  signed header prefix changed? : NO
  parse_header                  : 0
  verify_integrity (SHA-256)    : 0  (still PASSES)
  read_image_counter            : rc=0 counter=9
  rollback_verify(9)            : 0  (ACCEPTED -- downgrade succeeded)
```

Four bytes were rewritten. The SHA-256 payload check still passes and not one
byte of the signed header prefix changed — because the TLV area sits outside
both.

**After the fix — same binary, patched library:**

```bash
cd "$EBOOT"
gcc -I include poc/tlv_downgrade_poc.c -o /tmp/poc_after \
    build/libeboot_core.a build/libeboot_hal.a -lm
/tmp/poc_after
```

```
read_image_counter (untampered) : rc=0 counter=0
rollback_verify(0)              : -14  (rejected, as it should be)
...
  read_image_counter            : rc=0 counter=0
  rollback_verify(0)            : -14  (rejected)
```

The image declares no authenticated TLV area, so nothing in it can raise the
anti-rollback floor.

Clean up the worktree when done:

```bash
git worktree remove --force /tmp/eboot-upstream
```

---

## 4. Read the change

```bash
git show --stat abd4dab
git diff 13a7a02 abd4dab -- core/rollback.c include/eos_image.h
```

The substance is in three files (as of `abd4dab`; later commits have changed
them again):

| File | What changed |
|---|---|
| `include/eos_image.h` | `reserved[30]` → `tlv_len` (2 B) + `tlv_hash` (28 B), both inside the signed prefix, plus static asserts pinning the offsets |
| `core/rollback.c` | hash the declared TLV area and refuse to read a counter from one that does not match |
| `tests/unit/test_tlv_auth.c` | the regression test, 7 cases at the time (9 on `master` now) |

---

## 5. Optional: cross-compile check

Not required, and not something I validated. If you have the toolchain
(`arm-none-eabi-gcc`) and Python 3:

```bash
cmake -B build-arm -DEBLDR_BOARD=stm32f4 \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake
cmake --build build-arm --parallel
```

`-DCMAKE_BUILD_TYPE=Debug` matters: any other build type of a real board,
including none at all, refuses to configure unless you pass
`-DEBLDR_PRODUCTION_KEY=<64 hex characters>` or, for a build that will never
reach a device, `-DEBLDR_ALLOW_DEV_KEY=ON`. Python 3 runs
`tools/embed_stage1_hash.py`, which embeds the Stage-1 hash into Stage-0.
