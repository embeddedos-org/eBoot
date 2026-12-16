# eBoot: execution flow

- Status: Proposed
- Last verified against: master at 37bab41
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Entry points

| Entry point | Kind | Path |
| --- | --- | --- |
| `Reset_Handler` then `ebldr_hw_init_minimal()` and `ebldr_stage0_main()` | Boot, stage-0 | [`stage0/reset_entry.c`](../../stage0/reset_entry.c) (or [`boards/cortex_r5/r5_stage0_startup.S`](../../boards/cortex_r5/r5_stage0_startup.S)), [`stage0/hw_init_minimal.c`](../../stage0/hw_init_minimal.c), [`stage0/jump_stage1.c`](../../stage0/jump_stage1.c) |
| `eblr_bootloader_replace_execute()` | Boot, stage-0, pending stage-1 replacement | [`stage0/bootloader_replace.c`](../../stage0/bootloader_replace.c) |
| Stage-1 reset entry calling `eboot_main()` | Boot, stage-1 | [`stage1/reset_entry.c`](../../stage1/reset_entry.c), [`stage1/main.c`](../../stage1/main.c) |
| `eos_recovery_enter()` | Recovery session (from stage-0 or stage-1) | [`core/recovery.c`](../../core/recovery.c) |
| `eboot_jump_to_app()` | Handoff to payload | [`stage1/jump_app.c`](../../stage1/jump_app.c) |
| `eos_fw_update_begin/write/finalize/abort` | Library calls for installing an image | [`include/eos_fw_update.h`](../../include/eos_fw_update.h) |
| `eos_fw_transport_update()` | Library call, UART raw, XMODEM or YMODEM receive into the install path | [`include/eos_fw_transport.h`](../../include/eos_fw_transport.h) |
| `eos_fw_*` firmware services | Library calls from the running payload | [`include/eos_fwsvc.h`](../../include/eos_fwsvc.h) |
| `eos_bootloader_replace_request()` | Library call that stages a stage-1 replacement | [`include/eos_bootloader_replace.h`](../../include/eos_bootloader_replace.h) |
| `tools/eflash.py {list,info,check,doctor,flash,erase}`; CMake targets `flash`, `flash_stage0`, `flash_info` | Host CLI, programming | [`tools/eflash.py`](../../tools/eflash.py), [`CMakeLists.txt`](../../CMakeLists.txt) |
| `tools/eos_sign.py {keygen,sign,verify}`, `tools/sign_image.py`, `tools/imgpack.py` | Host CLI, image creation | [`tools/`](../../tools/) |
| `tools/uart_recovery.py {ping,info,reset,factory-reset,erase,upload,verify,boot,log}` | Host CLI, recovery client | [`tools/uart_recovery.py`](../../tools/uart_recovery.py) |
| `scripts/generate_config.py boot.yaml [out]` | Host CLI, config rendering | [`scripts/generate_config.py`](../../scripts/generate_config.py) |
| `tools/board_ops_status.py --check`, `tools/board_memory_map.py --check`, `scripts/check_board_config.sh` | Host CLI, port consistency checks | [`tools/`](../../tools/), [`scripts/`](../../scripts/) |
| `run_all_tests.py` | Host test runner (pytest) | [`run_all_tests.py`](../../run_all_tests.py) |

## Main sequences

### Cold boot to payload

```mermaid
sequenceDiagram
  participant ROM as Reset vector
  participant S0 as Stage-0
  participant S1 as Stage-1 (eboot_main)
  participant POL as Boot policy
  participant JMP as jump_app.c
  participant P as Payload
  ROM->>S0: Reset_Handler, hw_init_minimal
  S0->>S0: watchdog init, load boot-control block, boot log BOOT_START
  alt recovery triggered
    S0->>S0: eos_recovery_enter (does not return)
  end
  S0->>S0: pending stage-1 replacement (ADR-022)
  S0->>S0: SHA-256 of stage-1 against build-time hash (EBLDR_VERIFY_STAGE1)
  S0->>S1: jump to stage-1
  S1->>S1: load boot-control block, boot log, reset reason
  alt recovery or factory reset requested
    S1->>S1: eos_recovery_enter
  end
  S1->>POL: scan slots, select slot
  POL-->>S1: active, pending (test boot) or alternate slot
  S1->>S1: eos_bootloader_replace_commit_counter
  S1->>JMP: eboot_jump_to_app(slot)
  JMP->>JMP: slot address, parse, fit, integrity, signature, anti-rollback, jump-op check
  JMP->>JMP: stage counter, increment attempts, save boot-control block, feed watchdog, MPU lockdown
  JMP->>P: disable interrupts, de-init peripherals, eos_hal_jump(entry)
  P->>P: confirm boot (eos_fw_confirm_running_image) or later rollback
```

Gate order and handoff state are specified in [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) §2 to §4; the stage-0 order is in [`stage0/jump_stage1.c`](../../stage0/jump_stage1.c) and stage-1 order in [`stage1/main.c`](../../stage1/main.c). The boot-parameter record writer `eos_rtos_boot()` is not part of this sequence ([`core/rtos_boot.c`](../../core/rtos_boot.c) has no caller).

### Recovery and installation over UART

```mermaid
sequenceDiagram
  participant OP as Operator (tools/uart_recovery.py)
  participant R as core/recovery.c
  participant U as core/fw_update.c
  participant F as Flash (HAL)
  OP->>R: PING, INFO
  OP->>R: AUTH (challenge and response)
  OP->>R: ERASE slot
  R->>F: erase
  OP->>R: WRITE chunks
  R->>F: write within slot range
  OP->>R: VERIFY slot
  R->>U: header, hash, signature, anti-rollback checks
  OP->>R: BOOT slot or RESET
```

The order of signature and anti-rollback checks on the install path is local ADR-020. Command identifiers are in [`core/recovery.c`](../../core/recovery.c).

### Install context states

```mermaid
stateDiagram-v2
  [*] --> IDLE
  IDLE --> HEADER: eos_fw_update_begin
  HEADER --> PAYLOAD: eos_fw_update_write, header complete and accepted
  PAYLOAD --> TLV: payload complete, tlv_len not zero
  PAYLOAD --> VERIFY: payload complete, no TLV area
  TLV --> VERIFY: TLV area complete
  VERIFY --> COMPLETE: eos_fw_update_finalize, signature then anti-rollback pass
  VERIFY --> ERROR: a finalize check fails
  HEADER --> ERROR: header rejected
  PAYLOAD --> ERROR: write fails
  COMPLETE --> [*]
  ERROR --> IDLE: eos_fw_update_abort
```

States are `EOS_FW_STATE_IDLE` to `EOS_FW_STATE_ERROR` in [`include/eos_fw_update.h`](../../include/eos_fw_update.h); transitions are in [`core/fw_update.c`](../../core/fw_update.c).

### Stage-1 replacement (local ADR-022)

```mermaid
sequenceDiagram
  participant APP as Caller in stage-1 context
  participant BR as core/bootloader_replace.c
  participant BC as Boot-control block
  participant S0 as stage0/bootloader_replace.c
  participant HAL as hal/hal_core.c privileged entries
  APP->>BR: eos_bootloader_replace_request(EOS_SLOT_RECOVERY)
  BR->>BR: verify staged image: structure, EOS_TLV_TARGET, SHA-256, Ed25519, counter
  BR->>BC: intent PENDING, expected digest, counter, size
  BR->>BR: reset
  S0->>BC: read intent
  S0->>HAL: token mint, lift protection (reset first if bootloader_protect_needs_reset)
  S0->>BC: intent COPYING
  S0->>HAL: erase and write stage-1 region
  S0->>S0: compare installed with staged
  S0->>HAL: re-apply protection, token clear
  S0->>BC: clear intent
  S0->>S0: proceed to stage-1 hash check
```

## Build, test and release flow

| Workflow file | Trigger | Jobs and what they run | On the organisation allowlist |
| --- | --- | --- | --- |
| [`ci.yml`](../../.github/workflows/ci.yml) | push, pull request, `v*` tags | `test` (gcc-12 host configure with `EBLDR_BUILD_TESTS=ON`, `ctest --no-tests=error`, pytest with coverage, Codecov upload), `build-arm` (stm32f4 with `toolchains/arm-none-eabi.cmake` and `EBLDR_ALLOW_DEV_KEY=ON`), `fuzz-build` (build and smoke-run each harness), `static-analysis` (cppcheck, clang-tidy), `release` (tags), `ci-gate` | Yes |
| [`codeql.yml`](../../.github/workflows/codeql.yml) | push, pull request, schedule | CodeQL | Yes |
| [`scorecard.yml`](../../.github/workflows/scorecard.yml) | schedule, push, dispatch | OSSF Scorecard | Yes |
| [`release.yml`](../../.github/workflows/release.yml) | `v*.*.*` tags | `validate` (`tools/check_production_key.py`, build and test), `firmware-arm-cortex-m` (stm32f4, stm32h7, nrf52), `firmware-rpi4`, `firmware-riscv64`, `firmware-esp32-xtensa`, `firmware-esp32c3-riscv`, `firmware-x86_64-efi` (each followed by `tools/check_no_dev_anchor.py`), `release` (checksums, CycloneDX and SPDX SBOM, cosign keyless, optional GPG, create or update release) | Yes |
| [`build.yml`](../../.github/workflows/build.yml) | push, pull request | `test-host`, `build-arm` (stage-0 size gate with `tools/check_stage0_size.py`, production-key branch check), `lint` (cppcheck), `build-r5` (cortex_r5 stage-0 link and vector-table check) | No |
| [`nightly.yml`](../../.github/workflows/nightly.yml) | schedule | `native-build` (Linux, Windows, macOS), `cross-compile`, `config-generation` (`scripts/generate_config.py`), `sanitizers` (ASan and UBSan), `report` | No (allowlist name is `scheduled.yml`) |
| [`weekly.yml`](../../.github/workflows/weekly.yml) | schedule, dispatch | `full-build` (three OSes), `cross-compile`, `valgrind`, `report` | No (allowlist name is `scheduled.yml`) |
| [`simulation-test.yml`](../../.github/workflows/simulation-test.yml) | push, pull request, schedule, dispatch | `simulate` (EoSim platforms x86_64-linux, arm64-linux, riscv64-linux, stm32f4, raspi4), `cross-platform`, `sanity-gate` | No |
| [`eosim-sanity.yml`](../../.github/workflows/eosim-sanity.yml) | schedule, dispatch | `install-validate`, `nested-simulation`, `real-firmware` (builds and runs the 16-byte smoke image), `nested-guest-install`, `windows-sanity`, `macos-sanity`, `sanity-gate` | No |
| [`auto-assign.yml`](../../.github/workflows/auto-assign.yml), [`linked-issue.yml`](../../.github/workflows/linked-issue.yml) | pull request | Reviewer assignment, linked-issue policy | No (allowlist name is `pr-policy.yml`) |
| [`book-build.yml`](../../.github/workflows/book-build.yml), [`video-build.yml`](../../.github/workflows/video-build.yml), [`deploy-pages.yml`](../../.github/workflows/deploy-pages.yml) | push, release, dispatch | Book PDF, promo video, Pages | No (allowlist name is `docs.yml`) |
| [`cross-repo-dispatch.yml`](../../.github/workflows/cross-repo-dispatch.yml), [`sync-release-branch.yml`](../../.github/workflows/sync-release-branch.yml) | push | Dependent notification, release-branch sync | No |

Allowlist source: the organisation `governance/workflows.json` (`ci.yml`, `pr-policy.yml`, `codeql.yml`, `scorecard.yml`, `scheduled.yml`, `release.yml`, `docs.yml`). [`ci/ci_security.yml`](../../ci/ci_security.yml) is a workflow definition outside `.github/workflows/` and does not run.

```mermaid
flowchart LR
  PR["pull request"] --> CI["ci.yml: test, build-arm, fuzz-build, static-analysis"]
  CI --> GATE["ci-gate: every needed job must succeed"]
  PR --> BLD["build.yml: test-host, build-arm, lint, build-r5"]
  PR --> SIMT["simulation-test.yml: EoSim platforms"]
  TAG["tag v*"] --> CIREL["ci.yml release job"]
  TAG --> REL["release.yml: validate, firmware jobs, checksums, SBOM, cosign, release"]
  CIREL --> GHR["GitHub release"]
  REL --> GHR
  SCHED["schedule"] --> NIGHT["nightly.yml and weekly.yml"]
```

## Place in the end-to-end flow

| Stage | eBoot role | Lane named by the design |
| --- | --- | --- |
| 4 Native build (EP4) | Component built through its native CMake backend; ebuild carries a vendored snapshot | eBoot `ci.yml` cross build for the selected target (job TBD; `build-arm` builds stm32f4 today) |
| 5 Verification (EP5) | Owner of boot vectors; header-to-schema drift test exists | eBoot `ci.yml` vector drift test (exists: [`tests/unit/test_image_schema.py`](../../tests/unit/test_image_schema.py) run by the pytest step) |
| 7 Release (EP6) | Component release | One tag-triggered `release.yml` (EI27; eBoot#279) |
| 8 Factory and provisioning | Programming and installation (EC09) with eFirmware; `tools/eflash.py` is one of three programming paths | G1 and G4: EI10, EI05, EI21 |
| 9 Deploy | Boot on device D; update integration with eFirmware | Profile-dependent |
| 11 Update and recovery | Boot authentication, selection, recovery, handoff (EC15, EC16) | eBoot and eFirmware `ci.yml` shared v1 and v2 image vectors (job TBD) |
| 12 Feedback and change | `docs/adr` ADR-020 to ADR-022 | Claim-evidence check in `docs.yml` (EI16, proposed) |

## Place in the build DAG, update loop and qualification lanes

Diagram 05 (build DAG), diagram 07 (update and feedback) and diagram 08 (qualification lanes) of the organisation design, with eBoot's position marked. Solid edges exist in the repository today; dashed edges are design requirements without an eBoot mechanism.

```mermaid
flowchart LR
  subgraph d05["diagrams/05-build-dag.mmd"]
    HSI["HSI: pinned board bindings"] -.->|"EI34: no board ID; boot.yaml output unused"| FW["FW: eBoot CMake build, ebldr_stage0 and eboot_firmware"]
    ENV["ENV: pinned host and tools"] -->|"runner-image packages, unpinned"| FW
    FW --> VER["VERIFY: ctest, pytest, fuzz in ci.yml"]
    VER --> RC["REL: release.yml candidate, SBOM"]
    RC -.->|"no independent signer step"| APR["APPROVE: independent review and signature"]
  end
  subgraph d07["diagrams/07-update-feedback.mmd"]
    STAGE["STAGE: local staging"] --> COMP{"COMP: compatibility, authority, maintenance mode"}
    COMP -->|"signature and rollback floor: fw_update.c"| TRIAL["TRIAL: test boot, attempts"]
    COMP -.->|"maintenance mode: no input"| TRIAL
    TRIAL -->|"eos_fw_confirm_running_image"| COMMIT["COMMIT: confirmed slot, counter committed"]
    TRIAL -->|"attempts exhausted"| RECV["REC: rollback to alternate slot or recovery"]
  end
  subgraph d08["diagrams/08-qualification-lanes.mmd"]
    E1["E1 G1-G2: real device, boot"] -.->|"no hardware run"| E2["E2 G3-G4: lifecycle"]
  end
  RC -.-> STAGE
  FW -.-> E1
```

- **Diagram 05.** eBoot is the FW node for boot images. The HSI input is not implemented: board facts are hand-written in `boards/<port>/` and the `boot.yaml` output of [`scripts/generate_config.py`](../../scripts/generate_config.py) is not consumed. ENV is runner-image packages ([DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md)). VERIFY is the `ci.yml` jobs; REL is `release.yml`, which has no successful recent run.
- **Diagram 07.** eBoot owns TRIAL and the device side of COMMIT and REC: a pending slot is test-booted, attempts are counted (`EOS_MAX_BOOT_ATTEMPTS` 3), the payload confirms through `eos_fw_confirm_running_image()`, and exhausted attempts roll back ([`core/boot_policy.c`](../../core/boot_policy.c)). COMP's maintenance-mode check needs `updated` (EI19).
- **Diagram 08.** eBoot belongs to lane E1 (G1: real device, boot) and E2 (G4: lifecycle). No hardware run exists, so neither lane has evidence from this repository (EI05).

## Current state

- Pull-request checks: `ci.yml` jobs `test`, `build-arm`, `fuzz-build`, `static-analysis` and the `ci-gate` aggregate, which fails on any non-success result including `skipped` ([`.github/scripts/ci-gate-check.sh`](../../.github/scripts/ci-gate-check.sh), [`tests/unit/test_ci_gate.py`](../../tests/unit/test_ci_gate.py)).
- `ci.yml` does not call the organisation `reusable-workflow-guard` or `reusable-approval-gate` ([`.github/workflows/ci.yml`](../../.github/workflows/ci.yml)).
- Two workflow files create a GitHub release on version tags: the `release` job in [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) and [`.github/workflows/release.yml`](../../.github/workflows/release.yml).
- `release.yml` runs for tags v1.1.0 to v1.5.0 completed with failure (`gh run list -R embeddedos-org/eBoot --workflow release.yml`, read 2026-12-15). Tags `v3.0.0` and `v3.0.1` exist without a GitHub release; the project version is 3.0.2 ([`CMakeLists.txt`](../../CMakeLists.txt), [`build.yaml`](../../build.yaml)).
- EoSim jobs execute a 16-byte smoke image, not eBoot firmware ([`tools/eosim-smoke/README.md`](../../tools/eosim-smoke/README.md)).
- No workflow invokes an image signer (`tools/eos_sign.py`, `tools/sign_image.py`) or the packer (checked with `rg` over [`.github/workflows/`](../../.github/workflows/)).

## Target state (v10.2.1)

- Every job sits in an allowlisted file; `ci.yml` calls the workflow guard and pull-request CI waits for an approving review (end-to-end flow, "Conventions"; architecture.md §6.1).
- One tag-triggered release path that publishes only from a green run, with signing only in `release.yml` and never on pull requests (ADR-205 decision 8 and verification table; EI27).
- Shared v1 and v2 image vectors and boot-handoff vectors run in `ci.yml` (EI05; ADR-205 verification table).
- An eos payload-side conformance test runs against the eBoot commit eos pins (EI05, end-to-end flow stage 5).
- Boot on a selected physical board for G1, with the board chosen under OD-6 (EI05, ADR-209).
- In diagram 05, eBoot's FW node takes pinned board bindings from the hardware repository (EI34); in diagram 07, the install path takes maintenance authority from `updated` (EI19).

## Gaps

| Gap | Evidence | Design reference | Tracked by |
| --- | --- | --- | --- |
| 12 of 16 workflow files are outside the organisation allowlist; `ci.yml` has no workflow guard or approval gate | [`.github/workflows/`](../../.github/workflows/) | End-to-end flow "Conventions"; EI18 | [eBoot#260](https://github.com/embeddedos-org/eBoot/issues/260) |
| Two release-creating jobs on version tags, and the last six `release.yml` runs failed | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) `release` job; [`.github/workflows/release.yml`](../../.github/workflows/release.yml); `gh run list` output | ADR-205 decision 8; EI27 | [eBoot#279](https://github.com/embeddedos-org/eBoot/issues/279) |
| Version tags `v3.0.0` and `v3.0.1` have no release record; the source declares 3.0.2 | `git tag`; [`CMakeLists.txt`](../../CMakeLists.txt) | EC07 (single version source), EI16 | [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| No simulation or emulator run of eBoot firmware itself | [`tools/eosim-smoke/README.md`](../../tools/eosim-smoke/README.md) | ADR-208, end-to-end flow stage 5 | [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| Shared image and handoff vector jobs named by the design do not exist yet | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) | EI05, ADR-205 verification table | EI05 |
| Diagram 05 HSI input not implemented for eBoot | `boards/<port>/board_<port>.h`; [`scripts/generate_config.py`](../../scripts/generate_config.py) output unused | Diagram 05; ADR-206 | EI34; config flow tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) (see [README.md](README.md#gaps)) |
| `ci/ci_security.yml` is a workflow file that never runs | [`ci/ci_security.yml`](../../ci/ci_security.yml) | EI18 | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
