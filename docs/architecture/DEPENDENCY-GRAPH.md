# eBoot: dependency graph

- Status: Proposed
- Last verified against: master at 37bab41
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Build and runtime dependencies

The firmware itself has no third-party runtime library. The Ed25519 verifier, SHA-256, SHA-512 and AES-256-GCM decryption are implemented in this repository ([`core/ed25519_verify.c`](../../core/ed25519_verify.c), [`core/sha512.c`](../../core/sha512.c), [`core/crypto_boot.c`](../../core/crypto_boot.c), [`core/fw_decrypt.c`](../../core/fw_decrypt.c)), and stage-0 carries a minimal C library ([`stage0/libc_min.c`](../../stage0/libc_min.c)). No Git submodule or vendored third-party source tree is present (no `.gitmodules` file at the repository root), although `ci.yml` checks out with `submodules: recursive`. ESP-IDF is cloned at build time by `release.yml` and is not stored in the repository.

| Dependency | Use | Version as declared | Where it is declared |
| --- | --- | --- | --- |
| CMake | Build | 3.15 or newer (minimum) | [`CMakeLists.txt`](../../CMakeLists.txt) `cmake_minimum_required` |
| C compiler, C11 | Build | C11 required; `gcc-12` in the CI host job | [`CMakeLists.txt`](../../CMakeLists.txt) `CMAKE_C_STANDARD 11`; [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) job `test` |
| Ninja | CI builds | Ubuntu 22.04 package (version set by the runner image) | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) |
| `gcc-arm-none-eabi` | Cortex-M cross build | Ubuntu package (version set by the runner image) | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) job `build-arm`; [`toolchains/arm-none-eabi.cmake`](../../toolchains/arm-none-eabi.cmake); Cortex-R5 in [`toolchains/arm-none-eabi-r5.cmake`](../../toolchains/arm-none-eabi-r5.cmake) |
| `gcc-aarch64-linux-gnu`, `gcc-riscv64-linux-gnu` | Cross builds in release and scheduled lanes | Ubuntu package | [`.github/workflows/release.yml`](../../.github/workflows/release.yml), [`.github/workflows/nightly.yml`](../../.github/workflows/nightly.yml), [`.github/workflows/weekly.yml`](../../.github/workflows/weekly.yml); [`toolchains/`](../../toolchains/) (a `riscv64-unknown-elf.cmake` file also exists; no workflow installs that toolchain) |
| ESP-IDF | ESP32 and ESP32-C3 release builds | Git branch `v5.3`, cloned with `--depth 1`; cache key `esp-idf-v5.3` | [`.github/workflows/release.yml`](../../.github/workflows/release.yml) |
| GNU-EFI | `x86_64_efi` release build | Ubuntu package | [`.github/workflows/release.yml`](../../.github/workflows/release.yml) |
| Python 3 | Stage-1 hash step at build time; host tools and tests | `find_package(Python3 ... REQUIRED)` when `EBLDR_VERIFY_STAGE1` is on; `3.12` in `simulation-test.yml` | [`CMakeLists.txt`](../../CMakeLists.txt), [`.github/workflows/simulation-test.yml`](../../.github/workflows/simulation-test.yml) |
| Python packages `pyyaml>=6.0`, `pytest>=9.0`, `pyserial>=3.5`, `cryptography>=41.0` | Host tools and tests | Minimum versions only | [`requirements.txt`](../../requirements.txt); [`tests/unit/test_requirements.py`](../../tests/unit/test_requirements.py) checks that CI installs this file rather than a separate list |
| `pytest-cov`, `lcov`, `gcovr` | Coverage in CI | Unversioned | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml); thresholds in [`codecov.yml`](../../codecov.yml) and [`.coveragerc`](../../.coveragerc) |
| cppcheck, clang-tidy | Static analysis | Runner packages; clang-tidy config in [`.clang-tidy`](../../.clang-tidy) | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) job `static-analysis`, [`.github/workflows/build.yml`](../../.github/workflows/build.yml) job `lint` |
| libFuzzer (clang) | Fuzz harnesses | Compiler-provided | [`tests/fuzz/CMakeLists.txt`](../../tests/fuzz/CMakeLists.txt) |
| Valgrind | Weekly memory check | Runner package | [`.github/workflows/weekly.yml`](../../.github/workflows/weekly.yml) job `valgrind` |
| `manim` and audio tooling | Promotional video only | Unversioned | [`promo/promo_scene.py`](../../promo/promo_scene.py), [`.github/workflows/video-build.yml`](../../.github/workflows/video-build.yml) |
| Vendor flash tools (OpenOCD, STM32_Programmer_CLI, esptool, nrfjprog, J-Link and others) | Programming through `tools/eflash.py` | Not pinned; detected on the host by each entry's `tool_check` command | [`configs/flash_tools.yaml`](../../configs/flash_tools.yaml) |
| Container base image | Optional Docker build | `ubuntu:22.04` tag for the `builder`, `test-runner` and `production` stages | [`Dockerfile`](../../Dockerfile) |
| GitHub-hosted runners | All workflows | `ubuntu-latest` (36 jobs), `ubuntu-22.04` (7), `ubuntu-24.04` (1), `windows-latest`, `macos-latest` and OS matrices | `runs-on` lines in [`.github/workflows/`](../../.github/workflows/) |

### Action references

| Pinning | Workflow files |
| --- | --- |
| All actions pinned by commit SHA | [`codeql.yml`](../../.github/workflows/codeql.yml), [`deploy-pages.yml`](../../.github/workflows/deploy-pages.yml), [`nightly.yml`](../../.github/workflows/nightly.yml), [`weekly.yml`](../../.github/workflows/weekly.yml), [`sync-release-branch.yml`](../../.github/workflows/sync-release-branch.yml), [`video-build.yml`](../../.github/workflows/video-build.yml), [`auto-assign.yml`](../../.github/workflows/auto-assign.yml) |
| Actions by version tag (`@v4`, `@v5`, `@v3`, `@v2`, `@v0`, `@v2.4.3`) | [`ci.yml`](../../.github/workflows/ci.yml), [`build.yml`](../../.github/workflows/build.yml), [`release.yml`](../../.github/workflows/release.yml), [`book-build.yml`](../../.github/workflows/book-build.yml), [`scorecard.yml`](../../.github/workflows/scorecard.yml) |
| Mixed: SHA-pinned actions plus `embeddedos-org/.github/.github/actions/install-eosim@master` (branch) | [`simulation-test.yml`](../../.github/workflows/simulation-test.yml); [`eosim-sanity.yml`](../../.github/workflows/eosim-sanity.yml) also uses version tags |
| Reusable workflow pinned by SHA (`linked-issue-policy.yml@9c70a24...`) plus `actions/checkout@v4` | [`linked-issue.yml`](../../.github/workflows/linked-issue.yml) |
| No actions | [`cross-repo-dispatch.yml`](../../.github/workflows/cross-repo-dispatch.yml) |

## Organisation repositories consumed and consuming

| Repository | Direction | What | Evidence |
| --- | --- | --- | --- |
| ebuild | eBoot consumes | `boot.yaml` produced by ebuild (`EosConfigGenerator`), validated against [`configs/boot.schema.yaml`](../../configs/boot.schema.yaml); `ebuild build` drives the CMake backend | [`configs/README.md`](../../configs/README.md), [`build.yaml`](../../build.yaml) |
| ebuild | consumes eBoot | Vendored eBoot snapshot with a provenance pin; image schema for the packer and signer | [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) §6; [`configs/README.md`](../../configs/README.md); end-to-end flow stage 4 |
| eos | consumes eBoot | Payload of the boot chain; EC15 handoff record; eos CI pins an eBoot commit (ADR-207 context); the firmware-services API is available to any payload | [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md), [`include/eos_fwsvc.h`](../../include/eos_fwsvc.h) |
| eos | shared contract | Ed25519 contract vectors compiled by both repositories | [`tests/vectors/ed25519_contract_vectors.h`](../../tests/vectors/ed25519_contract_vectors.h) |
| eFirmware | consumes eBoot | Image header (EC16); its parser checks `hdr_size` 156 | Comment in [`tools/eos_sign.py`](../../tools/eos_sign.py); contract index EC16 |
| EoSim | eBoot consumes | `install-eosim` composite action from `embeddedos-org/.github`; sanity and simulation jobs | [`.github/workflows/eosim-sanity.yml`](../../.github/workflows/eosim-sanity.yml), [`.github/workflows/simulation-test.yml`](../../.github/workflows/simulation-test.yml) |
| `.github` | eBoot consumes | Reusable linked-issue policy; `install-eosim` action; organisation design package (this set) | [`.github/workflows/linked-issue.yml`](../../.github/workflows/linked-issue.yml) |
| ePhysicalAI-PCB-Hardware-Designs | eBoot to consume (target) | Board facts and board IDs (EC04) | ADR-206 decision 1, EI34; no reference in the repository today |
| eSec | eBoot to consume (target) | Trust epoch and key policy (end-to-end stage 11 names eSec as target owner) | No eSec interface in the repository today |
| embeddedos-stack | consumes eBoot (target) | Boot images pinned in the stack lock (EC08) | Contract index EC08; nothing in this repository |
| ebuild, eos, eApps, EoSim, eAI | notified by eBoot | `repository_dispatch` event `dependency-update` on push to master | [`.github/workflows/cross-repo-dispatch.yml`](../../.github/workflows/cross-repo-dispatch.yml) |

## Dependency diagram

```mermaid
graph LR
  subgraph host["Host build and tools"]
    CMAKE["CMake 3.15+"]
    GCC["gcc-12, arm-none-eabi, aarch64, riscv64"]
    IDF["ESP-IDF v5.3 (cloned at build)"]
    PY["Python: pyyaml, pytest, pyserial, cryptography"]
    VT["Vendor flash tools"]
  end
  EBOOT["eBoot"]
  CMAKE --> EBOOT
  GCC --> EBOOT
  IDF --> EBOOT
  PY --> EBOOT
  VT -->|"tools/eflash.py"| EBOOT
  EBUILD["ebuild"] -->|"boot.yaml"| EBOOT
  EBOOT -->|"vendored snapshot, image schema"| EBUILD
  EBOOT -->|"EC15 handoff, firmware services"| EOS["eos"]
  EBOOT <-->|"Ed25519 contract vectors"| EOS
  EBOOT -->|"EC16 image header"| EFW["eFirmware"]
  GH[".github: install-eosim at master, linked-issue policy at SHA"] --> EBOOT
  EOSIM["EoSim"] -.->|"via install-eosim"| EBOOT
  HWR["ePhysicalAI-PCB-Hardware-Designs"] -.->|"board IDs, EC04 (target)"| EBOOT
  ESEC["eSec"] -.->|"trust epoch and keys (target)"| EBOOT
  EBOOT -.->|"boot images in EC08 lock (target)"| STACK["embeddedos-stack"]
```

## Licence notes

- The repository is MIT licensed ([`LICENSE`](../../LICENSE)); source files carry `SPDX-License-Identifier: MIT`; [`.reuse/dep5`](../../.reuse/dep5) declares MIT for all files.
- [`NOTICE`](../../NOTICE) names `embeddedos-org/ebuild` as the monorepo; eBoot is a separate repository today.
- [`docs/manifest.json`](../manifest.json) declares `"license": "Apache-2.0"` and `"version": "1.2.0"`, which disagree with [`LICENSE`](../../LICENSE) and with version 3.0.2 in [`CMakeLists.txt`](../../CMakeLists.txt), [`build.yaml`](../../build.yaml) and [`CITATION.cff`](../../CITATION.cff).
- ESP-IDF (cloned in `release.yml`) and GNU-EFI enter release artifacts; their licences are not recorded in the repository.
- Licences of host Python packages and vendor flash tools are not recorded in the repository.

## Current state

- Dependencies are declared as minimum versions or runner-image packages, as listed above. No hashed lock file exists for the Python packages ([`requirements.txt`](../../requirements.txt)).
- Seven workflow files pin every action by SHA; five use version tags only; the `install-eosim` action is referenced by branch (`@master`) in two files.
- [`.github/workflows/cross-repo-dispatch.yml`](../../.github/workflows/cross-repo-dispatch.yml) notifies ebuild, eos, eApps, EoSim and eAI, but not eFirmware, which consumes the image header.
- A CMake build tree from an earlier configure is committed under [`build_sim/`](../../build_sim/) (for example `build_sim/CMakeCache.txt`).

## Target state (v10.2.1)

- All repositories use hashed lock files and reuse the organisation `reusable-sbom` and `reusable-kev-scan` workflows (architecture.md §6.1, EB:B13).
- Action references are pinned by commit SHA with no branch references (architecture.md §6.1, EB:B13).
- ebuild replaces the vendored eBoot snapshot with pinned references per eos ADR-019 (Proposed) (end-to-end flow stage 4, EB:B01).
- Board descriptors derive from ePhysicalAI-PCB-Hardware-Designs at a pinned commit (ADR-206, EI34).
- Dependents of EC15 and EC16 (eos and eFirmware) run shared vectors against a pinned eBoot commit (EI05).
- One licence and one version source across `LICENSE`, `docs/manifest.json`, `CITATION.cff` and source headers (EI35).

## Gaps

| Gap | Evidence | Design reference | Tracked by |
| --- | --- | --- | --- |
| No hashed lock file for host Python dependencies; toolchains come from runner-image packages | [`requirements.txt`](../../requirements.txt); [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) | architecture.md §6.1 (hashed lock files) | EB:B13 |
| Action references by tag or branch in eight workflow files, including `install-eosim@master` | [`.github/workflows/`](../../.github/workflows/) | architecture.md §6.1; EB:B13 (EBOOT-006) | EB:B13 |
| eFirmware is not among the dispatched dependents although it consumes EC16 | [`.github/workflows/cross-repo-dispatch.yml`](../../.github/workflows/cross-repo-dispatch.yml) | EC16, EI05 | EI05 (shared vectors run in eBoot and eFirmware `ci.yml`); the dispatch file itself is part of [eBoot#260](https://github.com/embeddedos-org/eBoot/issues/260) |
| Licence and version in `docs/manifest.json` contradict `LICENSE` and the project version | [`docs/manifest.json`](../manifest.json), [`LICENSE`](../../LICENSE) | EI16, EI35 | EI35; [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| Committed CMake build tree | [`build_sim/`](../../build_sim/) | EI18 (CI and repository hygiene) | [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| No dependency on the hardware repository for board facts | No reference to ePhysicalAI-PCB-Hardware-Designs under [`boards/`](../../boards/) | ADR-206 | EI34 |
| Licences of ESP-IDF and GNU-EFI, which enter release artifacts, are not recorded | [`.github/workflows/release.yml`](../../.github/workflows/release.yml) | ADR-205 decision 5 (rights); EI35 | EI35 |
