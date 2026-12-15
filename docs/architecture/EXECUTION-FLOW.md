# eBoot: execution flow

- Status: Proposed
- Last verified against: master at 37bab41
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Entry points

| Entry point | Kind | Path |
| --- | --- | --- |
| `Reset_Handler` then `ebldr_hw_init_minimal()` and `ebldr_stage0_main()` | Boot, stage-0 | [`stage0/reset_entry.c`](../../stage0/reset_entry.c), [`stage0/hw_init_minimal.c`](../../stage0/hw_init_minimal.c), [`stage0/jump_stage1.c`](../../stage0/jump_stage1.c) |
| Stage-1 reset entry calling `eboot_main()` | Boot, stage-1 | [`stage1/reset_entry.c`](../../stage1/reset_entry.c), [`stage1/main.c`](../../stage1/main.c) |
| `eos_recovery_enter()` | Recovery session (from stage-0 or stage-1) | [`core/recovery.c`](../../core/recovery.c) |
| `eboot_jump_to_app()` | Handoff to payload | [`stage1/jump_app.c`](../../stage1/jump_app.c) |
| `eos_fw_update_begin/write/finalize/abort` | Library calls for installing an image | [`include/eos_fw_update.h`](../../include/eos_fw_update.h) |
| `tools/eflash.py {flash,list,info,check,doctor,erase}` | Host CLI, programming | [`tools/eflash.py`](../../tools/eflash.py) |
| `tools/eos_sign.py`, `tools/sign_image.py`, `tools/imgpack.py` | Host CLI, image creation | [`tools/`](../../tools/) |
| `tools/uart_recovery.py` | Host CLI, recovery client | [`tools/uart_recovery.py`](../../tools/uart_recovery.py) |
| `scripts/generate_config.py boot.yaml [out]` | Host CLI, config rendering | [`scripts/generate_config.py`](../../scripts/generate_config.py) |
| `tools/board_ops_status.py --check`, `tools/board_memory_map.py --check` | Host CLI, port consistency checks | [`tools/`](../../tools/) |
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
  S1->>JMP: eboot_jump_to_app(slot)
  JMP->>JMP: slot address, parse, fit, integrity, signature, anti-rollback, jump-op check
  JMP->>JMP: stage counter, increment attempts, save boot-control block, feed watchdog, MPU lockdown
  JMP->>P: disable interrupts, de-init peripherals, eos_hal_jump(entry)
  P->>P: confirm boot (eos_bootctl_confirm) or later rollback
```

Gate order and handoff state are specified in [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) §2 to §4; the stage-0 order is in [`stage0/jump_stage1.c`](../../stage0/jump_stage1.c) and stage-1 order in [`stage1/main.c`](../../stage1/main.c).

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

## Build, test and release flow

| Workflow file | Trigger | What it runs | On the organisation allowlist |
| --- | --- | --- | --- |
| [`ci.yml`](../../.github/workflows/ci.yml) | push, pull request, `v*` tags | Host build and CTest, pytest with coverage upload, `stm32f4` cross build, fuzz harness build and smoke run, cppcheck and clang-tidy, a `release` job on tags, `ci-gate` aggregate | Yes |
| [`codeql.yml`](../../.github/workflows/codeql.yml) | push, pull request, schedule | CodeQL | Yes |
| [`scorecard.yml`](../../.github/workflows/scorecard.yml) | schedule, push, dispatch | OSSF Scorecard | Yes |
| [`release.yml`](../../.github/workflows/release.yml) | `v*.*.*` tags | Production-key validation, host tests, six firmware jobs, checksums, SBOM, cosign signing, GitHub release | Yes |
| [`build.yml`](../../.github/workflows/build.yml), [`nightly.yml`](../../.github/workflows/nightly.yml), [`weekly.yml`](../../.github/workflows/weekly.yml), [`simulation-test.yml`](../../.github/workflows/simulation-test.yml), [`eosim-sanity.yml`](../../.github/workflows/eosim-sanity.yml) | push, pull request or schedule | Further builds, cross compiles, sanitizers, simulation sanity | No |
| [`auto-assign.yml`](../../.github/workflows/auto-assign.yml), [`linked-issue.yml`](../../.github/workflows/linked-issue.yml) | pull request | Reviewer assignment, linked-issue policy | No (allowlist name is `pr-policy.yml`) |
| [`book-build.yml`](../../.github/workflows/book-build.yml), [`video-build.yml`](../../.github/workflows/video-build.yml), [`deploy-pages.yml`](../../.github/workflows/deploy-pages.yml) | push, release, dispatch | Book PDF, promo video, Pages | No (allowlist name is `docs.yml`) |
| [`cross-repo-dispatch.yml`](../../.github/workflows/cross-repo-dispatch.yml), [`sync-release-branch.yml`](../../.github/workflows/sync-release-branch.yml) | push | Dependent notification, release-branch sync | No |

Allowlist source: the organisation `governance/workflows.json` (`ci.yml`, `pr-policy.yml`, `codeql.yml`, `scorecard.yml`, `scheduled.yml`, `release.yml`, `docs.yml`).

```mermaid
flowchart LR
  PR["pull request"] --> CI["ci.yml: test, build-arm, fuzz-build, static-analysis"]
  CI --> GATE["ci-gate: every needed job must succeed"]
  TAG["tag v*"] --> CIREL["ci.yml release job"]
  TAG --> REL["release.yml: validate, firmware jobs, checksums, SBOM, cosign, release"]
  CIREL --> GHR["GitHub release"]
  REL --> GHR
```

## Place in the end-to-end flow

| Stage | eBoot role | Lane named by the design |
| --- | --- | --- |
| 4 Native build (EP4) | Component built through its native CMake backend; ebuild carries a vendored snapshot | eBoot `ci.yml` cross build for the selected target (job TBD) |
| 5 Verification (EP5) | Owner of boot vectors; header-to-schema drift test exists | eBoot `ci.yml` vector drift test (exists: [`tests/unit/test_image_schema.py`](../../tests/unit/test_image_schema.py) run by the pytest step) |
| 8 Factory and provisioning | Programming and installation (EC09) with eFirmware; `tools/eflash.py` is one of three programming paths | G1 and G4: EI10, EI05, EI21 |
| 9 Deploy | Boot on device D; update integration with eFirmware | Profile-dependent |
| 11 Update and recovery | Boot authentication, selection, recovery, handoff (EC15, EC16) | eBoot and eFirmware `ci.yml` shared v1 and v2 image vectors (job TBD) |
| 12 Feedback and change | `docs/adr` ADR-020 to ADR-022 | Claim-evidence check in `docs.yml` (EI16, proposed) |

## Current state

- Pull-request checks: `ci.yml` jobs `test`, `build-arm`, `fuzz-build`, `static-analysis` and the `ci-gate` aggregate, which fails on any non-success result including `skipped` ([`.github/scripts/ci-gate-check.sh`](../../.github/scripts/ci-gate-check.sh), [`tests/unit/test_ci_gate.py`](../../tests/unit/test_ci_gate.py)).
- `ci.yml` does not call the organisation `reusable-workflow-guard` or `reusable-approval-gate` ([`.github/workflows/ci.yml`](../../.github/workflows/ci.yml)).
- Two workflow files create a GitHub release on version tags: the `release` job in [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) and [`.github/workflows/release.yml`](../../.github/workflows/release.yml).
- `release.yml` runs for tags v1.1.0 to v1.5.0 completed with failure (`gh run list -R embeddedos-org/eBoot --workflow release.yml`, read 2026-12-15). Tags `v3.0.0` and `v3.0.1` exist without a GitHub release; the project version is 3.0.2 ([`CMakeLists.txt`](../../CMakeLists.txt), [`build.yaml`](../../build.yaml)).
- EoSim jobs execute a 16-byte smoke image, not eBoot firmware ([`tools/eosim-smoke/README.md`](../../tools/eosim-smoke/README.md)).

## Target state (v10.2.1)

- Every job sits in an allowlisted file; `ci.yml` calls the workflow guard and pull-request CI waits for an approving review (end-to-end flow, "Conventions"; architecture.md §6.1).
- One tag-triggered release path that publishes only from a green run, with signing only in `release.yml` and never on pull requests (ADR-205 clause 8 and verification table).
- Shared v1 and v2 image vectors and boot-handoff vectors run in `ci.yml` (EI05; ADR-205 verification table).
- An eos payload-side conformance test runs against the eBoot commit eos pins (EI05, end-to-end flow stage 5).
- Boot on a selected physical board for G1, with the board chosen under OD-6 (EI05, ADR-209).

## Gaps

| Gap | Evidence | Design reference | Tracked by |
| --- | --- | --- | --- |
| 12 of 16 workflow files are outside the organisation allowlist; `ci.yml` has no workflow guard or approval gate | [`.github/workflows/`](../../.github/workflows/) | End-to-end flow "Conventions"; EI18 | [eBoot#260](https://github.com/embeddedos-org/eBoot/issues/260) |
| Two release-creating jobs on version tags, and the last six `release.yml` runs failed | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) `release` job; [`.github/workflows/release.yml`](../../.github/workflows/release.yml); `gh run list` output | ADR-205 clause 8; architecture.md §6.1 | [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| Version tags `v3.0.0` and `v3.0.1` have no release record; the source declares 3.0.2 | `git tag`; [`CMakeLists.txt`](../../CMakeLists.txt) | EC07 (single version source), EI16 | [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| No simulation or emulator run of eBoot firmware itself | [`tools/eosim-smoke/README.md`](../../tools/eosim-smoke/README.md) | ADR-208, end-to-end flow stage 5 | [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| Shared image and handoff vector jobs named by the design do not exist yet | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) | EI05, ADR-205 verification table | EI05 |
