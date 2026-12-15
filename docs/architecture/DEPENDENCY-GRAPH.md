# eBoot: dependency graph

- Status: Proposed
- Last verified against: master at 37bab41
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Build and runtime dependencies

The firmware itself has no third-party runtime library. The Ed25519 verifier and SHA-512 are implemented in this repository ([`core/ed25519_verify.c`](../../core/ed25519_verify.c), [`core/sha512.c`](../../core/sha512.c)), and stage-0 carries a minimal C library ([`stage0/libc_min.c`](../../stage0/libc_min.c)). No Git submodule or vendored third-party source tree is present (no `.gitmodules` file at the repository root).

| Dependency | Use | Version as declared | Where it is declared |
| --- | --- | --- | --- |
| CMake | Build | 3.15 or newer (minimum) | [`CMakeLists.txt`](../../CMakeLists.txt) `cmake_minimum_required` |
| C compiler, C11 | Build | C11 required; `gcc-12` in the CI host job | [`CMakeLists.txt`](../../CMakeLists.txt) `CMAKE_C_STANDARD 11`; [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) job `test` |
| Ninja | CI builds | Ubuntu 22.04 package (version set by the runner image) | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) |
| `gcc-arm-none-eabi` | Cortex-M cross build | Ubuntu package (version set by the runner image) | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) job `build-arm`; [`toolchains/arm-none-eabi.cmake`](../../toolchains/arm-none-eabi.cmake) |
| `gcc-aarch64-linux-gnu`, `gcc-riscv64-linux-gnu` | Cross builds in release and scheduled lanes | Ubuntu package | [`.github/workflows/release.yml`](../../.github/workflows/release.yml), [`.github/workflows/nightly.yml`](../../.github/workflows/nightly.yml) |
| ESP-IDF | ESP32 and ESP32-C3 release builds | Git branch `v5.3` | [`.github/workflows/release.yml`](../../.github/workflows/release.yml) |
| GNU-EFI | `x86_64_efi` release build | Ubuntu package | [`.github/workflows/release.yml`](../../.github/workflows/release.yml) |
| Python packages `pyyaml`, `pytest`, `pyserial`, `cryptography` | Host tools and tests | Minimum versions only (`>=`) | [`requirements.txt`](../../requirements.txt) |
| `pytest-cov`, `lcov`, `gcovr` | Coverage in CI | Unversioned | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) |
| cppcheck, clang-tidy | Static analysis | Runner packages; clang-tidy config in [`.clang-tidy`](../../.clang-tidy) | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) job `static-analysis` |
| Vendor flash tools (OpenOCD, STM32_Programmer_CLI, esptool, nrfjprog, J-Link) | Programming through `tools/eflash.py` | Not pinned; detected on the host | [`configs/flash_tools.yaml`](../../configs/flash_tools.yaml) |
| Container base image | Optional Docker build | `ubuntu:22.04` tag | [`Dockerfile`](../../Dockerfile) |

GitHub Actions: some workflow files pin actions to a commit SHA with a version comment (for example [`.github/workflows/codeql.yml`](../../.github/workflows/codeql.yml), [`.github/workflows/nightly.yml`](../../.github/workflows/nightly.yml)); the reusable linked-issue policy is pinned to a commit of `embeddedos-org/.github` in [`.github/workflows/linked-issue.yml`](../../.github/workflows/linked-issue.yml).

## Organisation repositories consumed and consuming

| Repository | Direction | What | Evidence |
| --- | --- | --- | --- |
| ebuild | eBoot consumes | `boot.yaml` produced by ebuild (`EosConfigGenerator`), validated against [`configs/boot.schema.yaml`](../../configs/boot.schema.yaml); `ebuild build` drives the CMake backend | [`configs/README.md`](../../configs/README.md), [`build.yaml`](../../build.yaml) |
| ebuild | consumes eBoot | Vendored eBoot snapshot with a provenance pin; image schema for the packer and signer | [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) §6; [`configs/README.md`](../../configs/README.md); end-to-end flow stage 4 |
| eos | consumes eBoot | Payload of the boot chain; EC15 handoff record; eos CI pins an eBoot commit (ADR-207 context) | [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) |
| eos | shared contract | Ed25519 contract vectors compiled by both repositories | [`tests/vectors/ed25519_contract_vectors.h`](../../tests/vectors/ed25519_contract_vectors.h) |
| eFirmware | consumes eBoot | Image header (EC16); its parser checks `hdr_size` 156 | Comment in [`tools/eos_sign.py`](../../tools/eos_sign.py); contract index EC16 |
| EoSim | eBoot consumes | `install-eosim` composite action from `embeddedos-org/.github`; sanity and simulation jobs | [`.github/workflows/eosim-sanity.yml`](../../.github/workflows/eosim-sanity.yml), [`.github/workflows/simulation-test.yml`](../../.github/workflows/simulation-test.yml) |
| `.github` | eBoot consumes | Reusable linked-issue policy; `install-eosim` action | [`.github/workflows/linked-issue.yml`](../../.github/workflows/linked-issue.yml) |
| ePhysicalAI-PCB-Hardware-Designs | eBoot to consume (target) | Board facts and board IDs | ADR-206; no reference in the repository today |
| ebuild, eos, eApps, EoSim, eAI | notified by eBoot | `repository_dispatch` event `dependency-update` on push to master | [`.github/workflows/cross-repo-dispatch.yml`](../../.github/workflows/cross-repo-dispatch.yml) |

## Dependency diagram

```mermaid
graph LR
  subgraph host["Host build and tools"]
    CMAKE["CMake 3.15+"]
    GCC["gcc-12, arm-none-eabi, aarch64, riscv64"]
    IDF["ESP-IDF v5.3"]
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
  EBOOT -->|"EC15 handoff"| EOS["eos"]
  EBOOT <-->|"Ed25519 contract vectors"| EOS
  EBOOT -->|"EC16 image header"| EFW["eFirmware"]
  GH[".github: install-eosim, linked-issue policy"] --> EBOOT
  EOSIM["EoSim"] -.->|"via install-eosim"| EBOOT
  HWR["ePhysicalAI-PCB-Hardware-Designs"] -.->|"board IDs (target)"| EBOOT
```

## Licence notes

- The repository is MIT licensed ([`LICENSE`](../../LICENSE)); source files carry `SPDX-License-Identifier: MIT`; [`.reuse/dep5`](../../.reuse/dep5) declares MIT for all files.
- [`NOTICE`](../../NOTICE) names `embeddedos-org/ebuild` as the monorepo; eBoot is a separate repository today.
- [`docs/manifest.json`](../manifest.json) declares `"license": "Apache-2.0"`, which disagrees with [`LICENSE`](../../LICENSE).
- Licences of host Python packages and vendor flash tools are not recorded in the repository.

## Current state

- Dependencies are declared as minimum versions or runner-image packages, as listed above. No hashed lock file exists for the Python packages ([`requirements.txt`](../../requirements.txt)).
- [`.github/workflows/cross-repo-dispatch.yml`](../../.github/workflows/cross-repo-dispatch.yml) notifies ebuild, eos, eApps, EoSim and eAI, but not eFirmware, which consumes the image header.
- A CMake build tree from an earlier configure is committed under [`build_sim/`](../../build_sim/) (for example `build_sim/CMakeCache.txt`).

## Target state (v10.2.1)

- All repositories use hashed lock files and reuse the organisation `reusable-sbom` and `reusable-kev-scan` workflows (architecture.md §6.1, EB:B13).
- Action references are pinned by commit SHA with no branch references (architecture.md §6.1, EB:B13).
- ebuild replaces the vendored eBoot snapshot with pinned references per eos ADR-019 (Proposed) (end-to-end flow stage 4, EB:B01).
- Board descriptors derive from ePhysicalAI-PCB-Hardware-Designs at a pinned commit (ADR-206).
- Dependents of EC15 and EC16 (eos and eFirmware) run shared vectors against a pinned eBoot commit (EI05).

## Gaps

| Gap | Evidence | Design reference | Tracked by |
| --- | --- | --- | --- |
| No hashed lock file for host Python dependencies; toolchains come from runner-image packages | [`requirements.txt`](../../requirements.txt); [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) | architecture.md §6.1 (hashed lock files) | EB:B13 |
| eFirmware is not among the dispatched dependents although it consumes EC16 | [`.github/workflows/cross-repo-dispatch.yml`](../../.github/workflows/cross-repo-dispatch.yml) | EC16, EI05 | EI05 (shared vectors run in eBoot and eFirmware `ci.yml`); the dispatch file itself is part of [eBoot#260](https://github.com/embeddedos-org/eBoot/issues/260) |
| Licence declaration in `docs/manifest.json` contradicts `LICENSE` | [`docs/manifest.json`](../manifest.json), [`LICENSE`](../../LICENSE) | EI16 (claims must match evidence) | [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| Committed CMake build tree | [`build_sim/`](../../build_sim/) | EI18 (CI and repository hygiene) | [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| No dependency on the hardware repository for board facts | No reference to ePhysicalAI-PCB-Hardware-Designs under [`boards/`](../../boards/) | ADR-206 | EI13 |
