# CI workflows

This page describes every GitHub Actions workflow in `.github/workflows/` and
the helper script in `.github/scripts/`: what triggers each workflow, what its
jobs do, and which jobs are meant to gate a merge.

## Summary

| Workflow file | Name | Triggers | Gate job |
|---------------|------|----------|----------|
| `ci.yml` | CI — eBoot | push to `master`, `main`, `develop`, tags `v*`; pull request to `master`, `main` | `CI Gate` |
| `linked-issue.yml` | Linked issue policy | pull request opened, edited, reopened, synchronize | `Linked Issue Gate` |
| `build.yml` | eBoot Build & Test | push and pull request to `master`, `main` | None |
| `codeql.yml` | CodeQL | push and pull request to `main`, `master`, `develop`; Mondays 05:30 UTC | None |
| `simulation-test.yml` | Simulation Sanity Test | push and pull request to `master`; daily 03:00 UTC; manual | `Simulation Gate` |
| `book-build.yml` | Build & Release Book PDF | push to `master`/`main` touching `docs/book/**` or the workflow; tags `v*`; pull request touching the same paths; release published or created; manual | None |
| `auto-assign.yml` | Auto Assign PR | pull request opened | None |
| `nightly.yml` | Nightly Regression | daily 02:00 UTC; manual | `Nightly Report` |
| `weekly.yml` | Weekly | Mondays 06:00 UTC; manual | `Weekly Report` |
| `eosim-sanity.yml` | EoSim Sanity | daily 04:00 UTC; manual | `EoSim Sanity Gate` |
| `scorecard.yml` | OSSF Scorecard | Mondays 06:00 UTC; push to `main`, `master`; manual | None |
| `release.yml` | Release | tags `v*.*.*`, `v*.*.*-*` | None |
| `sync-release-branch.yml` | sync-release-branch | tags `vX.Y.Z`, `vX.Y.Z-rc.N` | None |
| `cross-repo-dispatch.yml` | Cross-Repo Dispatch | push to `master` | None |
| `deploy-pages.yml` | Deploy Product Page | push to `master` touching `docs/site/**`; manual | None |
| `video-build.yml` | Build Promo Video | push to `master`/`main` touching `promo/**`; release published; manual | None |

## Required checks

Branch protection can require a check only by its job name.
`tests/unit/test_ci_gate.py` names two jobs as the checks to require. Each has
a stable name and fails unless every other job in its workflow succeeded:

- `CI Gate` in `ci.yml`
- `Linked Issue Gate` in `linked-issue.yml`

`tests/unit/test_ci_gate.py` keeps these honest. Its `REQUIRED_CHECKS` table
lists exactly those two, and its `NO_GATE` table lists the pull-request
workflows that are deliberately not gated, with a reason for each. The tests
fail if:

- a job in `ci.yml` that runs on pull requests is not in `ci-gate`'s `needs:`,
  unless it runs only on tags;
- `ci-gate` loses `if: always()` or its display name `CI Gate`;
- a workflow that produces pull-request checks is in neither table;
- a gate job does not call `.github/scripts/ci-gate-check.sh`, or the script
  accepts anything other than all-`success`.

Listing a name in `REQUIRED_CHECKS` does not enforce it. When this page was
written (2026-12-24), the GitHub API reported `master` as protected with an
empty `required_status_checks` list and enforcement off, and the only
repository ruleset requested Copilot code review. Requiring `CI Gate` and
`Linked Issue Gate` is a branch-protection setting for a maintainer.

## Gate script: `.github/scripts/ci-gate-check.sh`

Reads a workflow's `needs` context as JSON on standard input, for example
`{"build": {"result": "success"}, "test": {"result": "skipped"}}`, and:

- exits 1 if the input is empty or `null`;
- prints the input, then exits 1 listing every job whose `result` is not
  `success` (`skipped` and `cancelled` included);
- otherwise prints `All jobs succeeded.` and exits 0.

It needs `bash` and `jq`. Gate jobs call it as:

```yaml
env:
  RESULTS: ${{ toJSON(needs) }}
run: printf '%s' "$RESULTS" | .github/scripts/ci-gate-check.sh
```

`ci.yml`, `linked-issue.yml` and `simulation-test.yml` use it.
`eosim-sanity.yml` inlines the same `jq` check instead of calling the script.

## Pull-request workflows

### `ci.yml` — CI — eBoot

Concurrency: one run per workflow and ref, in-progress runs cancelled.

| Job | Name | Needs | What it does |
|-----|------|-------|--------------|
| `test` | Build & Test (Linux x86_64) | none | Ubuntu 22.04, GCC 12, Ninja. Installs `requirements.txt` and `pytest-cov`, sets `EOS_REQUIRE_SIGNING_TESTS=1`, configures with `-DEBLDR_BUILD_TESTS=ON` (Release), builds, runs `ctest --output-on-failure --no-tests=error`, runs `pytest tests/` with coverage (`--cov-fail-under=0`) and uploads `coverage.xml` to Codecov |
| `build-arm` | Cross-compile ARM Cortex-M4 | `test` | `toolchains/arm-none-eabi.cmake`, `EBLDR_BOARD=stm32f4`, Release, `EBLDR_ALLOW_DEV_KEY=ON`; uploads `.elf`, `.bin`, `.hex` as artifact `eboot-arm-cortex-m4` |
| `fuzz-build` | Fuzz Harness Build | none | Clang, `-DEBLDR_BUILD_TESTS=ON -DEBLDR_BUILD_FUZZ=ON`, Debug; fails if no harness is produced; runs each `fuzz_*` binary for 5 s |
| `static-analysis` | Static Analysis (cppcheck + clang-tidy) | none | `cppcheck --enable=all --error-exitcode=1 --inline-suppr` over `core/ hal/ stage0/ stage1/ boards/` with `include/`; uploads `cppcheck.log`. clang-tidy is installed but not run |
| `release` | Create GitHub Release | `test`, `build-arm` | Tags `v*` only. Host Release build without tests, packages any `.elf`/`.bin` into `eboot-<tag>-linux-x86_64.tar.gz`, creates a GitHub release |
| `ci-gate` | CI Gate | `test`, `build-arm`, `fuzz-build`, `static-analysis` | `if: always()`; runs the gate script |

`release` is outside the gate on purpose: it is skipped on pull requests, and
a required check that is skipped never reports.

### `linked-issue.yml` — Linked issue policy

Uses the plain `pull_request` trigger (not `pull_request_target`) with
read-only permissions. Concurrency is keyed on the pull request number with
cancel-in-progress.

| Job | Name | What it does |
|-----|------|--------------|
| `policy` | (reusable) | Calls `embeddedos-org/.github/.github/workflows/linked-issue-policy.yml` pinned to commit `9c70a24…`, which decides whether the pull request links the issue it closes. Reports as `policy / Policy / Linked Issue` |
| `linked-issue-gate` | Linked Issue Gate | Needs `policy`; runs when the run was not cancelled and the pull request is open; runs the gate script |

The gate exists because the reusable job's composed name changes whenever the
called job is renamed upstream, so it cannot be pinned in branch protection.

### `build.yml` — eBoot Build & Test

Not gated; its job names are stable and can be required directly.

| Job | Name | What it does |
|-----|------|--------------|
| `test-host` | Host Build & Tests | `-DEBLDR_BUILD_TESTS=ON -DEBLDR_BOARD=none`, build, `ctest --no-tests=error` |
| `build-arm` | Cross-compile STM32F4 | `arm-none-eabi-gcc` via `CMAKE_C_COMPILER` and `CMAKE_SYSTEM_NAME=Generic` (no toolchain file), `EBLDR_BOARD=stm32f4`, Release, with `EBLDR_PRODUCTION_KEY` set to the RFC 8032 section 7.1 TEST 2 public key. Checks that `generated/production_key.c` was compiled and that its object contains the configured key and not the development key. Gates stage-0 headroom with `tools/check_stage0_size.py --elf build-arm/ebldr_stage0.elf --min-free 16`; on a build failure, runs `check_stage0_size.py --explain-overflow` on the build log |
| `lint` | Static Analysis | Ubuntu 24.04 cppcheck, `--enable=warning,style --error-exitcode=1` over `core/ hal/` |
| `build-r5` | Cross-assemble Cortex-R5 stage-0 | Assembles `boards/cortex_r5/r5_stage0_startup.S`, links it with stub entry points against `boards/cortex_r5/cortex_r5_stage0.ld`, and checks that `.vectors` is 32 bytes at address 0 and the binary is not empty |

### `codeql.yml` — CodeQL

One job, `Analyze (C/C++)`: CodeQL `c-cpp` over a host build with
`-DEBLDR_BUILD_TESTS=ON`. Not gated; `test_ci_gate.py` records that its
single stable name should be required directly.

### `simulation-test.yml` — Simulation Sanity Test

Installs EoSim (`EOSIM_VERSION` 3.0.2) through
`embeddedos-org/.github/.github/actions/install-eosim@master`.

| Job | Name | What it does |
|-----|------|--------------|
| `simulate` | EoSim `<platform>` | For 11 platforms: `eosim info`, then `eosim run <platform> --headless --timeout 15`, which must either print `via qemu` and `PASSED (dry run)` with exit 0, or print `NO FIRMWARE` with exit 2; then `eosim test` and `eosim artifact`. No eBoot firmware is built or run |
| `cross-platform` | Cross-Platform (`<os>`) | Ubuntu, Windows, macOS: `eosim list`, `eosim doctor` |
| `sanity-gate` | Simulation Gate | `if: always()`; runs the gate script |

`test_ci_gate.py` lists this workflow in `NO_GATE`, so `Simulation Gate` is
not one of the checks it expects to be required.

### `book-build.yml` — Build & Release Book PDF

`validate` checks that `docs/book/book.md` exists and counts its lines,
images and tables. `build-pdf` (only if the book exists) renders it with
pandoc 3.6.1 and the Eisvogel 3.4.0 template and uploads the PDF.
`attach-to-release` attaches the PDF to the release on release events and
tags. `dev-release` updates the `dev-latest` pre-release on pushes to
`master`/`main`. `summary` writes a step summary and always succeeds.

### `auto-assign.yml` — Auto Assign PR

Assigns a newly opened pull request to its author with
`actions/github-script`. Skipped for pull requests from forks (read-only
token) and from bot accounts.

## Scheduled workflows

### `nightly.yml` — Nightly Regression

| Job | What it does |
|-----|--------------|
| `native-build` | Ubuntu, Windows, macOS: `-DEBLDR_BUILD_TESTS=ON`, Release build, `ctest --no-tests=error -C Release` |
| `cross-compile` | `toolchains/aarch64-linux-gnu.cmake`, `toolchains/riscv64-linux-gnu.cmake`, `toolchains/arm-none-eabi.cmake`, Release, no `EBLDR_BOARD` (core libraries only); fails if no `.a` is produced |
| `config-generation` | Writes a sample STM32F4 boot YAML and runs `scripts/generate_config.py`; checks that `eboot_generated_layout.h` and `eboot_generated_memory.ld` are produced |
| `sanitizers` | Debug build with `-fsanitize=address,undefined` passed through `CMAKE_C_FLAGS`/`CMAKE_EXE_LINKER_FLAGS`; CTest with `halt_on_error=1` |
| `report` | `if: always()`; prints a result table and fails unless all four succeeded |

### `weekly.yml` — Weekly

| Job | What it does |
|-----|--------------|
| `full-build` | Same as nightly `native-build` |
| `cross-compile` | Same three toolchain files as nightly, core libraries only |
| `valgrind` | Debug build with tests, then runs Valgrind on every executable `find build -name "test_*"` returns, each with `\|\| true` |
| `report` | `if: always()`; fails unless all three succeeded |

As written, the `valgrind` job checks nothing: the test executables are named
`eboot_test_*`, which `-name "test_*"` does not match, and `|| true` would
discard a Valgrind failure in any case.

### `eosim-sanity.yml` — EoSim Sanity

Installs EoSim 3.0.2 and exercises it; only `real-firmware` builds anything
from this repository, and that is `tools/eosim-smoke/smoke.s`, not eBoot.

| Job | What it does |
|-----|--------------|
| `install-validate` | Ubuntu, Windows, macOS x Python 3.10, 3.11, 3.12: install, check `eosim --version` matches the pin, `eosim doctor`, check that platform configs are discovered |
| `nested-simulation` | 7 platforms: `eosim run` without firmware. A qemu-engine platform must exit 0 and print `PASSED`, or print `QEMU NOT INSTALLED` and exit 2 (reported as a skip); any other platform must print `NO FIRMWARE` and exit 2. This differs from `simulation-test.yml`, which requires `PASSED (dry run)` for qemu platforms |
| `real-firmware` | Assembles `tools/eosim-smoke/smoke.s` with `arm-none-eabi-as` into a 16-byte binary and runs it with `eosim run stm32f4 --firmware`; requires exit 0, `PASSED`, and a cycle count above 0 |
| `nested-guest-install` | Three Linux guests: runs `eosim run` for the platform with the same qemu dry-run / `NO FIRMWARE` contract as `simulation-test.yml` |
| `windows-sanity`, `macos-sanity` | `eosim --version`, `eosim doctor`, platform discovery |
| `sanity-gate` | EoSim Sanity Gate; `if: always()`; inline `jq` check over `needs` |

### `scorecard.yml` — OSSF Scorecard

Runs `ossf/scorecard-action` and uploads the SARIF result to code scanning.

## Release and tag workflows

### `release.yml` — Release

| Job | What it does |
|-----|--------------|
| `validate` | `tools/check_production_key.py` on the `EBLDR_PRODUCTION_KEY_HEX` secret (fails if missing, empty or unusable); host build with tests and `EBLDR_HARDENING=ON`; `ctest --no-tests=error` |
| `firmware-arm-cortex-m` | Boards `stm32f4`, `stm32h7`, `nrf52`: configure with `-DEBLDR_BOARD=<board> -DEBLDR_PRODUCTION_KEY=<secret>`, Release |
| `firmware-rpi4` | `EBLDR_BOARD=rpi4`, `CMAKE_C_COMPILER=aarch64-linux-gnu-gcc` |
| `firmware-riscv64` | `EBLDR_BOARD=riscv64_virt`, `CMAKE_C_COMPILER=riscv64-linux-gnu-gcc` |
| `firmware-esp32-xtensa` | ESP-IDF v5.3; `EBLDR_BOARD=esp32` with the IDF toolchain file, falling back to a configure without it |
| `firmware-esp32c3-riscv` | ESP-IDF v5.3; `EBLDR_BOARD=esp32c3`, same fallback |
| `firmware-x86_64-efi` | `EBLDR_BOARD=x86_64_efi` with the host GCC and `gnu-efi` installed |
| `release` | Downloads all artifacts, writes `SHA256SUMS.txt`, CycloneDX and SPDX SBOMs, signs each tarball with cosign keyless, optionally GPG-signs, creates or updates the GitHub release and attaches the files |

Every firmware job runs `tools/check_no_dev_anchor.py build`, which fails if
an artifact contains the development trust anchor, then packages its outputs
as `eboot-<version>-<suffix>.tar.gz`, where the suffix is the board name, or
`esp32-xtensa`, `esp32c3-riscv` or `x86_64-efi` for those three jobs. `tests/unit/test_release_workflow_production_key.py`
checks that every board configure in this workflow passes the production key
and every firmware job runs the scanner.

The `firmware-arm-cortex-m` job installs `gcc-arm-none-eabi` but passes
neither `CMAKE_TOOLCHAIN_FILE` nor `CMAKE_C_COMPILER`. Read as written, CMake
would pick the runner's default host C compiler for those boards; this has not
been confirmed against a release run.

### `sync-release-branch.yml`

On a `vX.Y.Z` or `vX.Y.Z-rc.N` tag, force-updates (or creates) the `release`
branch to point at the tagged commit through the GitHub API. The `release`
branch is not meant to be pushed to by hand.

### `cross-repo-dispatch.yml` — Cross-Repo Dispatch

On push to `master`, sends a `dependency-update` repository dispatch to
`ebuild`, `eos`, `eApps`, `eosim` and `eai` in `embeddedos-org`, using the
`CROSS_REPO_PAT` secret. A failed dispatch is logged and does not fail the
job.

### `deploy-pages.yml` — Deploy Product Page

Uploads `docs/site/` as the GitHub Pages artifact and deploys it.

### `video-build.yml` — Build Promo Video

In `promo/`: generates narration with `generate_audio.py`, renders
`promo_scene.py` (`ProductPromo`) with Manim 0.18.1, merges video and audio
with ffmpeg into `eBoot_<version>_promo.mp4`, uploads it, and attaches it to
the release on release events.
