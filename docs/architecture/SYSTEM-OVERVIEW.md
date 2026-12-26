# eBoot: system overview

- Status: Proposed
- Last verified against: master at 37bab41
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Purpose and scope

eBoot is the boot component of EmbeddedOS (EoS). Its purpose in the organisation design is target-specific boot authentication, slot selection, recovery and authorised handoff to the runtime (architecture.md §2, ownership table; adoption map role "Boot, install, recovery").

In scope in this repository:

- A two-stage boot chain: stage-0 ([`stage0/`](../../stage0/)) and stage-1 ([`stage1/`](../../stage1/)).
- Platform-agnostic boot logic in [`core/`](../../core/): image parsing and verification, A/B slots, boot-control block, boot policy, boot log, recovery protocol, firmware update, anti-rollback, keystore.
- A boot HAL with a board-operations table ([`include/eos_hal.h`](../../include/eos_hal.h), [`hal/hal_core.c`](../../hal/hal_core.c)) and 83 board ports under [`boards/`](../../boards/).
- Host tools for signing, packing, flashing, UART recovery and board-port checks in [`tools/`](../../tools/) and [`scripts/`](../../scripts/).
- Configuration schemas consumed from ebuild in [`configs/`](../../configs/).

## Out of scope

- General application policy and acting as an arbitrary flash programmer (architecture.md §2, "must not own" for eBoot).
- The eos runtime, its HAL and drivers (ADR-206: HAL and drivers live in `eos/hal` and `eos/drivers`; eBoot keeps only the boot HAL it needs).
- Board facts: the target owner is ePhysicalAI-PCB-Hardware-Designs; eBoot descriptors are to be derived from it (ADR-206).
- Release signing keys and the signing authority (ADR-205: signing is a separate authority in Z5).
- The device-side update agent and its transports, owned by eFirmware (end-to-end flow, stage 11).

## Context diagram

```mermaid
flowchart TB
  subgraph eng["Engineering side (Z5)"]
    EBUILD["ebuild: boot.yaml, generate-boot, vendored eBoot snapshot"]
    SIGNER["Release signer (offline key)"]
    EOSIM["EoSim: install-eosim action, sanity jobs"]
  end
  subgraph repo["eBoot repository"]
    TOOLS["tools/: eos_sign.py, imgpack.py, eflash.py, uart_recovery.py"]
    FW["stage0 + stage1 + core + hal + boards"]
  end
  subgraph device["Device"]
    ROM["Boot ROM or reset vector"]
    S0["Stage-0"]
    S1["Stage-1"]
    PAYLOAD["Payload: eos or another RTOS or application"]
  end
  EFW["eFirmware: image parser, update agent"]
  VENDOR["Vendor flash tools: openocd, STM32_Programmer_CLI, esptool, nrfjprog, jlink"]
  EBUILD -->|"boot.yaml (configs/boot.schema.yaml)"| FW
  SIGNER -->|"Ed25519 signature"| TOOLS
  TOOLS -->|"signed image (EC16)"| S1
  TOOLS -->|"wraps"| VENDOR
  VENDOR -->|"program flash (EC09)"| device
  ROM --> S0 --> S1 --> PAYLOAD
  S1 -->|"EC15 handoff"| PAYLOAD
  TOOLS -.->|"EC16 header"| EFW
  EOSIM -.->|"smoke image only"| repo
```

The vendor tool names come from [`configs/flash_tools.yaml`](../../configs/flash_tools.yaml), which [`tools/eflash.py`](../../tools/eflash.py) reads. The EoSim jobs run a 16-byte smoke image, not eBoot stage-0 ([`tools/eosim-smoke/README.md`](../../tools/eosim-smoke/README.md)).

## Deployment and build targets

| Target | How it is built | Evidence |
| --- | --- | --- |
| Native host (no board) | `cmake -S . -B build` with `EBLDR_BOARD=none` builds `eboot_hal`, `eboot_core` and `eboot_stage1` static libraries only | [`CMakeLists.txt`](../../CMakeLists.txt) (`add_library` for the three libraries); [`README.md`](../../README.md) "Quick start" |
| Host unit tests | `-DEBLDR_BUILD_TESTS=ON`; 47 C tests registered with CTest | [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt); a configure-only run of `ctest -N` at `37bab41` listed 47 tests |
| Fuzz harnesses | `-DEBLDR_BUILD_FUZZ=ON` with tests enabled | [`tests/fuzz/`](../../tests/fuzz/), `fuzz-build` job in [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) |
| Board image | `-DEBLDR_BOARD=<port>` plus a toolchain file from [`toolchains/`](../../toolchains/); links `ebldr_stage0` and `eboot_firmware` with the port's linker scripts | [`CMakeLists.txt`](../../CMakeLists.txt) board dispatch; linker scripts exist only for [`boards/stm32f4/`](../../boards/stm32f4/) and [`boards/cortex_r5/`](../../boards/cortex_r5/) |
| ebuild build | [`build.yaml`](../../build.yaml) declares `backend: cmake` for ebuild | [`build.yaml`](../../build.yaml) |
| Cross builds exercised in CI | stm32f4 in `ci.yml` (`build-arm`) and `build.yml` (`build-arm`, with the stage-0 size gate); cortex_r5 stage-0 link in `build.yml` (`build-r5`); six release firmware jobs in `release.yml` | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml), [`.github/workflows/build.yml`](../../.github/workflows/build.yml), [`.github/workflows/release.yml`](../../.github/workflows/release.yml) |

Port maturity, from the repository's own records: 13 ports implement the `jump` operation and 3 implement `flash_write`; nothing in [`docs/board-ops-status.md`](../board-ops-status.md) has been run on hardware ([`README.md`](../../README.md) "Status"). A port in the tree is not a supported board.

## Placement in the organisation design

| Design element | eBoot's place | Source |
| --- | --- | --- |
| Layer | L2, firmware and platform adaptation | Adoption map |
| Catalog clusters | Boot ROM/root/bootloader (home: vendor/eBoot); Firmware/OTA/flashing (home: eFirmware/eBoot) | Component catalog |
| Register entries owned | HW15, HW18, HW19, V1040; B04 with eFirmware (and through it S2-02, S2-52) | Capability register |
| Flow-matrix rows | flow F20 (receiver), flow F21 (producer); must deny flow F30 and, in its release lane, flow F31 | Flow matrix; end-to-end stage 11 |
| End-to-end stages | 4, 5, 7, 8, 9, 11, 12 | End-to-end flow |
| Diagram nodes | BOOT in `diagrams/09-storage-and-silicon.mmd`; RT in `diagrams/02-ownership-and-dependencies.mmd`; FW in `diagrams/05-build-dag.mmd`; TRIAL in `diagrams/07-update-feedback.mmd` | Ecosystem diagrams |
| Trust zone | Not assigned for the boot path (EI30); Z4 for field installation (ADR-205 decision 1) | ADR-207, ADR-205 |

The full traceability table with status and evidence for every row is in [README.md](README.md#design-flow-traceability). Subsystems that the design does not place (platform init hooks, publication media) are listed in [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md#gaps).

## Current state

- The core libraries build on the host and are exercised by C unit tests, Python tests and fuzz harness builds in [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) (jobs `test`, `build-arm`, `fuzz-build`, `static-analysis`). This document did not run the CI; whether the latest master run passed is not verified here.
- One cross-compile is wired into `ci.yml`: `stm32f4` with `toolchains/arm-none-eabi.cmake` (job `build-arm`).
- The image header is version 2 ([`include/eos_image.h`](../../include/eos_image.h), `EOS_IMAGE_HDR_VERSION`), mirrored by the generated [`configs/image.schema.yaml`](../../configs/image.schema.yaml).
- The stage-1 to payload jump contract is written down in [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md).
- A boot-parameter record (`EBPA`, version 1) is defined privately in [`core/rtos_params.c`](../../core/rtos_params.c).
- The repository has 16 workflow files in [`.github/workflows/`](../../.github/workflows/).
- No hardware run evidence exists in the repository ([`README.md`](../../README.md) "Status").

## Target state (v10.2.1)

- eBoot is the boot, install and recovery owner at L2, and the producer of EC15 and EC16 (adoption map).
- One authority each for EC15 and EC16 is named by the EI05 ADR (eBoot, eos and eFirmware). Until then both formats are frozen and covered by shared good and bad vectors (ADR-205 decision 7, ADR-207 decision 7).
- eBoot or an upstream boot loader is chosen per target by ADR; eBoot is a candidate only for stm32f4-class targets until hardware runs exist (EI05).
- One owner for device programming is chosen among `tools/eflash.py`, `ebuild flash` and `eosim hil flash`; the others become thin wrappers (EI21, ADR-205 decision 6).
- Board descriptors carry a board ID that resolves in ePhysicalAI-PCB-Hardware-Designs (ADR-206).
- The boot HAL follows the HAL v2 rules: explicit status, bounded timeouts, EC17 status codes (EI23).
- Public status statements use the organisation maturity scale and link evidence (EI16).
- Verification evidence comes only from the allowlisted workflow files (end-to-end flow, "Conventions").

## Gaps

| Gap | Evidence | Design reference | Tracked by |
| --- | --- | --- | --- |
| No hardware run of any port; the design needs a physical boot for G1 | [`README.md`](../../README.md) "Status"; [`docs/board-ops-status.md`](../board-ops-status.md) | EI05 acceptance ("test actual board"), G1, OD-6 | EI05 |
| No per-target boot ADR (eBoot versus MCUboot or another upstream boot loader) | [`docs/adr/`](../adr/) has no such record; a comparison page exists at [`docs/mcuboot_comparison.md`](../mcuboot_comparison.md) | EI05 acceptance criteria | EI05 |
| The design names no trust zone for the stage-0 and stage-1 boot path itself; ADR-205 places only device-side installation in Z4 | ADR-205 decision table; architecture.md §5.3 | ADR-207 | EI30 ([.github#62](https://github.com/embeddedos-org/.github/issues/62)); also in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| eBoot's role in the gateway `eos-updated` unit is unclear: architecture.md §5.1 names "eFirmware and eBoot integration" but EI19 does not list eBoot as an owner, and this repository has no design record for it | architecture.md §5.1 unit table; backlog EI19 `owner_repo` | EI19 | EI19 |
| Parts of the repository have no home in the organisation design: platform init hooks and OS helpers in `core/`, and the publication media in `docs/site/`, `docs/videos/` and `promo/` | [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md#subsystems) subsystems 3.9, 3.10, 15, 18 | ADR-206 decision 3; diagram 02 | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
