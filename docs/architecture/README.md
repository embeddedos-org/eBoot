# eBoot: architecture document set

- Status: Proposed
- Last verified against: master at 37bab41
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

This directory is the eBoot architecture set required by the organisation engineering standard and backlog item EI17. It follows the organisation architecture template (standard set variant: all eight files, written from this repository's code and scaled to its size). Every current-state statement cites a path in this repository at commit `37bab41`; target-state statements cite the organisation ADR, contract (EC), backlog item (EB or EI) or open decision (OD) they come from.

The older single-page [`docs/architecture.md`](../architecture.md) and the design notes in [`docs/design/`](../design/) stay in place. Where they disagree with the code, the code is authoritative (as the repository [README](../../README.md) already states). Each of them is reconciled with this set [below](#in-repository-design-documents-reconciled).

## Role in the ecosystem

| Field | Value | Source |
| --- | --- | --- |
| Runtime layer | L2, firmware and platform adaptation (boot, recovery, install) | Adoption map row for eBoot; architecture.md §1.2 |
| Role | Boot, install, recovery; producer of the boot-handoff record (EC15) and the firmware image header (EC16) | Adoption map |
| Audited maturity | Alpha (Phase 1 audit, 2026-12-15) | Adoption map |
| Self-declared status | "Experimental" | [`README.md`](../../README.md) "Status" section |
| Architecture variant | Standard set; keep `docs/adr` (ADR-020 to ADR-022) | Adoption map |

eBoot is a two-stage verified bootloader in C11 (CMake project `eBootloader`, version 3.0.2 in [`CMakeLists.txt`](../../CMakeLists.txt)). It hands control to the eos runtime or another payload. The organisation design treats eBoot as a candidate boot loader for stm32f4-class targets only, until hardware runs exist; a per-target ADR decides between eBoot and an upstream boot loader such as MCUboot (EI05). In the ecosystem diagrams eBoot is the node "eBoot or qualified upstream boot per target ADR + eFirmware, EC15 and EC16" in [`diagrams/09-storage-and-silicon.mmd`](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/diagrams/09-storage-and-silicon.mmd) and part of the runtime node in [`diagrams/02-ownership-and-dependencies.mmd`](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/diagrams/02-ownership-and-dependencies.mmd).

```mermaid
flowchart LR
  EB["ebuild (engineering plane)"] -->|"boot.yaml, image packing"| EBOOT["eBoot (L2 boot, recovery, install)"]
  HW["ePhysicalAI-PCB-Hardware-Designs (board facts)"] -.->|"board IDs (target, ADR-206)"| EBOOT
  EBOOT -->|"EC15 boot-handoff record"| EOS["eos (runtime, L3)"]
  EBOOT -->|"EC16 image header"| EFW["eFirmware (update agent)"]
  EBOOT -->|"EC09 programming and install"| OP["device owner or factory operator"]
  SIM["EoSim (simulation, HIL)"] -.->|"sanity jobs"| EBOOT
  UPD["eos-updated (Z4, EI19, not implemented)"] -.->|"flow F20 install"| EBOOT
  EBOOT -.->|"flow F21 result"| UPD
```

## Document index

| File | Contents |
| --- | --- |
| [SYSTEM-OVERVIEW.md](SYSTEM-OVERVIEW.md) | Purpose, scope, context diagram, build targets |
| [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md) | Component table, public interfaces, and one subsection per subsystem (20 subsystems, `core/` in ten groups) |
| [DATA-FLOW.md](DATA-FLOW.md) | Image header, TLV area, boot-control block, boot log, boot-parameter record, firmware status, attestation log, configs; flow-matrix rows |
| [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md) | Toolchains, Python packages, action pins, organisation repositories consumed and consuming |
| [EXECUTION-FLOW.md](EXECUTION-FLOW.md) | Reset to payload, recovery, install, stage-1 replacement, workflow jobs; place in diagrams 05, 07 and 08 |
| [ERROR-HANDLING.md](ERROR-HANDLING.md) | Return codes, secure-boot results, stage-0 detail codes, boot-log events, rollback and recovery, pass and fail semantics |
| [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md) | Assets, zones, keys and signing, controls present and required, forbidden flows to deny |

### Subsystem coverage

Subsystems found with `git ls-files` at `37bab41` (624 tracked files). "Described" means the subsystem has its own subsection with path, responsibility, interface, structure, dependencies and tests.

| # | Subsystem | Path | Where described | Status |
| --- | --- | --- | --- | --- |
| 1 | Stage-0 | [`stage0/`](../../stage0/) | [COMPONENT-DESIGN §1](COMPONENT-DESIGN.md#1-stage-0-stage0), [EXECUTION-FLOW](EXECUTION-FLOW.md#cold-boot-to-payload) | Described |
| 2 | Stage-1 boot manager | [`stage1/`](../../stage1/) | [COMPONENT-DESIGN §2](COMPONENT-DESIGN.md#2-stage-1-boot-manager-stage1), [EXECUTION-FLOW](EXECUTION-FLOW.md#cold-boot-to-payload) | Described |
| 3 | Core library (ten groups) | [`core/`](../../core/) | [COMPONENT-DESIGN §3](COMPONENT-DESIGN.md#3-core-library-core), [DATA-FLOW](DATA-FLOW.md), [ERROR-HANDLING](ERROR-HANDLING.md) | Described; groups 3.9 and 3.10 have no design home (gap) |
| 4 | Public headers | [`include/`](../../include/) | [COMPONENT-DESIGN §4](COMPONENT-DESIGN.md#4-public-headers-include) | Described |
| 5 | Boot HAL | [`hal/`](../../hal/) | [COMPONENT-DESIGN §5](COMPONENT-DESIGN.md#5-boot-hal-hal) | Described |
| 6 | Board ports | [`boards/`](../../boards/) | [COMPONENT-DESIGN §6](COMPONENT-DESIGN.md#6-board-ports-boards) | Described |
| 7 | Host tools | [`tools/`](../../tools/) | [COMPONENT-DESIGN §7](COMPONENT-DESIGN.md#7-host-tools-tools), [EXECUTION-FLOW](EXECUTION-FLOW.md#entry-points) | Described |
| 8 | Config generation | [`scripts/`](../../scripts/) | [COMPONENT-DESIGN §8](COMPONENT-DESIGN.md#8-config-generation-scripts) | Described; output not consumed by the build (gap) |
| 9 | Configuration schemas | [`configs/`](../../configs/) | [COMPONENT-DESIGN §9](COMPONENT-DESIGN.md#9-configuration-schemas-configs), [DATA-FLOW](DATA-FLOW.md#data-objects-and-formats) | Described |
| 10 | Build system | [`CMakeLists.txt`](../../CMakeLists.txt), [`cmake/`](../../cmake/), [`toolchains/`](../../toolchains/), [`build.yaml`](../../build.yaml) | [COMPONENT-DESIGN §10](COMPONENT-DESIGN.md#10-build-system-cmakeliststxt-cmake-toolchains-buildyaml), [DEPENDENCY-GRAPH](DEPENDENCY-GRAPH.md) | Described |
| 11 | Tests | [`tests/`](../../tests/) | [COMPONENT-DESIGN §11](COMPONENT-DESIGN.md#11-tests-tests) | Described |
| 12 | CI workflows | [`.github/`](../../.github/) | [COMPONENT-DESIGN §12](COMPONENT-DESIGN.md#12-ci-github), [EXECUTION-FLOW](EXECUTION-FLOW.md#build-test-and-release-flow) | Described |
| 13 | Dormant CI files | [`ci/`](../../ci/) | [COMPONENT-DESIGN §13](COMPONENT-DESIGN.md#13-dormant-ci-files-ci) | Described; not run (gap) |
| 14 | Design document collection | [`docs/`](../) design files, [`docs/adr/`](../adr/) | [COMPONENT-DESIGN §14](COMPONENT-DESIGN.md#14-design-document-collection-docs-design-files-and-docsadr), [reconciliation table](#in-repository-design-documents-reconciled) | Described and reconciled |
| 15 | Publication and claims collection | [`docs/book/`](../book/), [`docs/site/`](../site/), [`docs/wiki/`](../wiki/), [`docs/compliance/`](../compliance/), [`docs/qms/`](../qms/), media | [COMPONENT-DESIGN §15](COMPONENT-DESIGN.md#15-publication-and-claims-collection-rest-of-docs) | Described; no design home (gap); claims under EI16 |
| 16 | Committed build tree | [`build_sim/`](../../build_sim/) | [COMPONENT-DESIGN §16](COMPONENT-DESIGN.md#16-committed-build-tree-build_sim) | Generated; removal tracked in eBoot#280 |
| 17 | Standalone demonstration program | `poc/` | [COMPONENT-DESIGN §17](COMPONENT-DESIGN.md#17-standalone-demonstration-program-poc) | Described; outside every build target |
| 18 | Promotional media generator | [`promo/`](../../promo/) | [COMPONENT-DESIGN §18](COMPONENT-DESIGN.md#18-promotional-media-generator-promo) | Described; no design home (gap) |
| 19 | Agent and process scaffolding | [`.ai/`](../../.ai/), [`skills/`](../../skills/), root process files | [COMPONENT-DESIGN §19](COMPONENT-DESIGN.md#19-agent-and-process-scaffolding) | Described; generated standards files conflict with architecture.md §14 (gap) |
| 20 | Repository configuration | [`Dockerfile`](../../Dockerfile), [`Doxyfile`](../../Doxyfile), coverage and lint files | [COMPONENT-DESIGN §20](COMPONENT-DESIGN.md#20-repository-configuration), [DEPENDENCY-GRAPH](DEPENDENCY-GRAPH.md) | Described |

The first pass of this set (same commit) gave subsystems 1 to 12 a description; subsystems 13 to 20 and the per-group detail of `core/` were added in this pass.

## Design-flow traceability

How eBoot appears in the organisation design flow material, checked against the code at `37bab41`. Design sources: [component catalog](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/baseline/component-catalog.md), [capability register](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/baseline/capability-register.md), [flow matrix](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/baseline/flow-matrix.csv), [ecosystem diagrams](https://github.com/embeddedos-org/.github/tree/master/docs/ecosystem/diagrams), [baseline diagrams](https://github.com/embeddedos-org/.github/tree/master/docs/ecosystem/baseline/diagrams), [end-to-end flow](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/end-to-end-flow.md), [contract index](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/contracts/contract-index.csv). Flow-matrix rows are written "flow Fnn"; register entries keep their register IDs.

| Kind | Design item | eBoot role | Status | Evidence or reason |
| --- | --- | --- | --- | --- |
| Catalog cluster | Boot ROM/root/bootloader (home: vendor/eBoot) | Implementation home | Partial | Two-stage boot, verification, slots, recovery in [`stage0/`](../../stage0/), [`stage1/`](../../stage1/), [`core/`](../../core/); target ROM configuration is vendor-side and not in the repository; "target ROM, keys, recovery and failure tests" have no hardware run ([`README.md`](../../README.md) "Status") |
| Catalog cluster | Firmware/OTA/flashing (home: eFirmware/eBoot) | Co-home | Partial | Install path [`core/fw_update.c`](../../core/fw_update.c), recovery [`core/recovery.c`](../../core/recovery.c), programming wrapper [`tools/eflash.py`](../../tools/eflash.py); the "maintenance approval" input has no counterpart until `eos-updated` exists (EI19); G4 interruption and health-confirm tests are not implemented (EI05) |
| Catalog cluster | BSP/HAL (home: eos) | Not the home; carries a boot HAL | Partial | Boot HAL [`hal/`](../../hal/) and 83 ports [`boards/`](../../boards/) are accepted through EI23 and EI34; platform init hooks in [`core/`](../../core/) group 3.10 have no design home (gap) |
| Catalog cluster | Board, memory, storage (home: ePhysicalAI-PCB-Hardware-Designs + eos) | Consumer of board facts | Not implemented | Port memory maps are written by hand in `boards/<port>/board_<port>.h`; no board ID from the hardware repository (EI34) |
| Catalog cluster | Trust/key/identity/policy (home: eSec) | Device-side verifier | Partial | Trust anchor and key slots in [`core/keystore.c`](../../core/keystore.c), configure gate [`cmake/ProductionKey.cmake`](../../cmake/ProductionKey.cmake); end-to-end stage 11 names eSec as target owner of trust epoch and keys, no eSec interface is consumed |
| Catalog cluster | Build/SDK/CI (home: ebuild/.github/EoStudio) | Native component | Partial | [`build.yaml`](../../build.yaml) (`backend: cmake`), [`configs/`](../../configs/); generated config output is not consumed by the build (gap) |
| Catalog cluster | Simulation/HIL (home: EoSim/hardware) | Consumer | Not implemented | EoSim jobs run a 16-byte smoke image ([`tools/eosim-smoke/README.md`](../../tools/eosim-smoke/README.md)); tracked in eBoot#280 |
| Register | B04 eOTA (owner: eFirmware + eBoot + local updater) | Co-owner | Partial | Signer verification and A/B trial with confirm ([`stage1/jump_app.c`](../../stage1/jump_app.c), [`core/boot_policy.c`](../../core/boot_policy.c), `eos_bootctl_confirm()` in [`core/bootctl.c`](../../core/bootctl.c)); interruption of staging and activation not tested on hardware |
| Register | S2-02 OTA Management Server (links B04, B09, F02) | Co-owner through B04 | Partial | eBoot's share is B04 only; B09 and register F02 belong to other owners |
| Register | S2-52 eIoT (links B01 to B05, I01, I03) | Co-owner through B04 | Partial | eBoot's share is B04 only |
| Register | HW15 Boot ROM media compatibility (owner: eBoot/BSP) | Owner | Not implemented | No selected media or ROM-constraint handling; NOR/on-chip flash layouts only; `rpi4` and `x86_64_efi` ports exist without hardware evidence ([`docs/board-ops-status.md`](../board-ops-status.md)); no backlog item allocates HW15 (gap) |
| Register | HW18 A/B or alternative recovery (owner: eBoot/eFirmware) | Owner | Partial | A/B selection, attempt limit and rollback ([`core/boot_policy.c`](../../core/boot_policy.c), [`core/slot_manager.c`](../../core/slot_manager.c)), recovery slot and session ([`core/recovery.c`](../../core/recovery.c)), host tests [`tests/unit/test_watchdog_rollback.c`](../../tests/unit/test_watchdog_rollback.c); interruptions at tested stages not run on hardware |
| Register | HW19 Security epoch / data migration (owner: eBoot/eSec/eDB) | Co-owner | Partial | Anti-rollback floor from the authenticated `EOS_TLV_MIN_SEC_VER` ([`core/rollback.c`](../../core/rollback.c)) and key `security_version` ([`include/eos_keystore.h`](../../include/eos_keystore.h)); data migration is outside eBoot; no backlog item allocates HW19 (gap) |
| Register | V1040 Irreversible security state and rollback ordering (owner: eBoot/eSec/eFirmware) | Co-owner | Partial | Counter staged until confirmation (`eos_rollback_stage()`, `eos_rollback_commit()`); signature before anti-rollback on install (local ADR-020); power-cut and trial-failure tests not implemented; no backlog item allocates V1040 (gap) |
| Register | E06 eCrash | None | Not applicable | Heuristic seed was a false match: owner is eos diagnostics with eSec redaction |
| Register (related) | HW16 Authorized flashing paths (owner: eFirmware/ePhysicalAI-PCB-Hardware-Designs) | Hosts a flashing path | Partial | [`tools/eflash.py`](../../tools/eflash.py) lives here although the register names other owners; one programming owner is EI21 |
| Register (related) | HW04 Clock/reset/power, HW08 DRAM init (owners: hardware, eos, BSP) | Carries unplaced hooks | Not applicable as owner | [`core/clock_init.c`](../../core/clock_init.c), [`core/power_init.c`](../../core/power_init.c), [`core/dram_init.c`](../../core/dram_init.c) have no caller on the boot path (gap) |
| Register (related) | C10 eCrypto (owner: eSec; eos/services/crypto; upstream provider) | Carries its own verify-only primitives | Not decided | [`core/ed25519_verify.c`](../../core/ed25519_verify.c), [`core/sha512.c`](../../core/sha512.c), [`core/crypto_boot.c`](../../core/crypto_boot.c), [`core/fw_decrypt.c`](../../core/fw_decrypt.c); the design does not say whether C10 covers a boot loader (gap) |
| Register (related) | CP04 Unified error codes | Consumer | Not implemented | Repository-local `EOS_ERR_*` ([`include/eos_types.h`](../../include/eos_types.h)); EC17 and EI23 |
| Register (related) | HW32 Separation of dev and production authority | Release-lane participant | Partial | Production-key configure gate ([`cmake/ProductionKey.cmake`](../../cmake/ProductionKey.cmake)), release scans ([`tools/check_production_key.py`](../../tools/check_production_key.py), [`tools/check_no_dev_anchor.py`](../../tools/check_no_dev_anchor.py)); no workflow signs images with the private key |
| Flow | flow F20 (Z4 updated to Z0 boot/update path, maintenance) | Receiver | Partial | Install API `eos_fw_update_*` verifies before an image can be booted ([`core/fw_update.c`](../../core/fw_update.c), local ADR-020); no `updated` sender exists (EI19); see [DATA-FLOW](DATA-FLOW.md#flow-matrix-participation) |
| Flow | flow F21 (Z0 boot/update path to Z4 updated, result) | Producer | Partial | Slot, version, attempts and test-boot state through `eos_fw_get_status()` ([`include/eos_fwsvc.h`](../../include/eos_fwsvc.h)) and the boot log; no contract and no transport to `updated` (gap, EI19) |
| Flow | flow F18 and flow F19 | None directly | Not applicable | Maintenance approval and artifact intake end at `updated` (eFirmware, EI19) |
| Flow | flow F24 (Z5 CI to Z5 independent signer) | Candidate producer | Partial | [`.github/workflows/release.yml`](../../.github/workflows/release.yml) builds candidates, checksums and SBOMs; no reviewed intake to a separate signer; release path tracked in eBoot#279 (EI27) |
| Flow | flow F25 (signer to artifact service) | None | Not implemented | No release produced by this lane is verified ([EXECUTION-FLOW](EXECUTION-FLOW.md#current-state)) |
| Flow | flow F27 (factory to enrolment) | Precedes it | Not applicable | Enrolment is eSec (EI19); eBoot provides programming only (EC09) |
| Flow | flow F30 (forbidden: ordinary or Z3 to activation or slot write) | Must deny | Required control | See [SECURITY-ARCHITECTURE](SECURITY-ARCHITECTURE.md#forbidden-flows-to-deny) |
| Flow | flow F31 (forbidden: CI identity to production signing key) | Must deny in its release lane | Required control | See [SECURITY-ARCHITECTURE](SECURITY-ARCHITECTURE.md#forbidden-flows-to-deny) |
| Flow | flow F28, F29, F32, F33, F34 (forbidden) | Boot path precedes the runtime that carries them | Required control where it applies | See [SECURITY-ARCHITECTURE](SECURITY-ARCHITECTURE.md#forbidden-flows-to-deny) |
| Diagram | `diagrams/09-storage-and-silicon.mmd`, node BOOT | The node | Partial | EC15 and EC16 as in the contract rows below; STORE "image slots" upstream is the port memory map |
| Diagram | `diagrams/02-ownership-and-dependencies.mmd`, node RT | Member of the runtime node | Implemented | eBoot builds through ebuild ([`build.yaml`](../../build.yaml)) and consumes the contract index rows below |
| Diagram | `diagrams/00-end-to-end-flow.mmd`, nodes S4, S5, S8, S11, UPD, RECOV | Participant | Partial | See the stage rows below |
| Diagram | `diagrams/05-build-dag.mmd`, nodes HSI, FW, VERIFY, REL | Firmware native build | Partial | FW: [`CMakeLists.txt`](../../CMakeLists.txt); HSI "pinned board bindings": not implemented (EI34); see [EXECUTION-FLOW](EXECUTION-FLOW.md#place-in-the-build-dag-update-loop-and-qualification-lanes) |
| Diagram | `diagrams/07-update-feedback.mmd`, nodes COMP, TRIAL, COMMIT, REC | Trial boot, confirm, recovery | Partial | Test boot and confirm ([`core/bootctl.c`](../../core/bootctl.c)); COMP "maintenance mode valid" has no eBoot input |
| Diagram | `diagrams/08-qualification-lanes.mmd`, nodes E1, E2 | G1 boot, G4 lifecycle | Not implemented | No hardware run; EI05 |
| Diagram | `diagrams/06-runtime.mmd`, node UPD to C | Not drawn | Not placed | eBoot is not a node; the boot path has no zone (EI30) |
| Diagram | `diagrams/04-hardware-authorization.mmd`, node PKG | Downstream of "separate factory or flash approval" | Partial | [`tools/eflash.py`](../../tools/eflash.py) programs; approval is EC09 and EI10 |
| Diagram | `baseline/diagrams/05-update.mmd`, states Authenticated, Trial, Confirmed, Recovery, AuthorizedPrevious | State machine implementer | Partial | Authenticated: signature gate; Trial: pending slot and attempts; Confirmed: `eos_bootctl_confirm()`; AuthorizedPrevious: rollback to alternate slot; Compatible: no separate state, compatibility semantics are an EC16 requirement (EI05); ForwardRecovery: no counterpart |
| Diagram | `baseline/diagrams/06-control-authority.mmd`, states BOOT and MAINTENANCE to BOOT | BOOT state | Partial | Stage-0 and stage-1; the MAINTENANCE transition has no eBoot input |
| Diagram | `baseline/diagrams/03-storage.mmd`, node U "Verified staged update and recovery" | The node | Partial | As HW18 |
| Diagram | `baseline/diagrams/07-engineering.mmd`, nodes H and K | Needs physical board and independent signer | Not implemented | No hardware run; no separate signer |
| Stage | 4 Native build | Component | Partial | CMake backend; one cross build in `ci.yml` (`build-arm`, stm32f4) |
| Stage | 5 Verification | Owner of boot vectors | Partial | Drift test [`tests/unit/test_image_schema.py`](../../tests/unit/test_image_schema.py), vectors [`tests/vectors/`](../../tests/vectors/); no shared EC15 vectors; no eBoot boot in EoSim |
| Stage | 7 Release | Component release | Not implemented | Release runs on recent tags failed (eBoot#279) |
| Stage | 8 Factory and provisioning | Programming (EC09) | Partial | [`tools/eflash.py`](../../tools/eflash.py); one owner under EI21 |
| Stage | 9 Deploy | Boot on device D | Not verified | No hardware run |
| Stage | 11 Update and recovery | Boot authentication, selection, recovery, handoff | Partial | Stage-1 gates, A/B policy, recovery; EC15 record not written on the handoff path (EI05) |
| Stage | 12 Feedback and change | Local ADRs | Implemented | [`docs/adr/`](../adr/) ADR-020 to ADR-022 |
| Stage | 1, 2, 3, 6, 10 | None | Not applicable | Engineering planning, hardware validation, composition and runtime operation are other owners |
| Contract | EC02 Target capability record | Producer (target owner) | Not implemented | Closest: [`docs/board-ops-status.json`](../board-ops-status.json); lacks revision, tool digest, licence and evidence fields (EI02) |
| Contract | EC04 Hardware/software interface | Consumer | Not implemented | No hardware-repository reference under [`boards/`](../../boards/) (EI34) |
| Contract | EC07 Component release | Producer | Not implemented | No component manifest; release lane red (EI27) |
| Contract | EC09 Programming and installation | Producer | Partial | Bound in the index to [`configs/`](../../configs/) schemas and local ADR-020 to ADR-022; the schemas describe boot configuration, not a programming transaction (EI05) |
| Contract | EC15 Boot-handoff ABI | Producer | Partial | `EBPA` record in [`core/rtos_params.c`](../../core/rtos_params.c), jump-state contract [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md); no public struct, no placement, writer not on the handoff path (EI05) |
| Contract | EC16 Firmware image format | Producer and consumer | Partial | v2 header [`include/eos_image.h`](../../include/eos_image.h), schema and ABI tests; one host tool writes v1; no shared v1/v2 vectors with eFirmware (EI05) |
| Contract | EC17 Status/error | Consumer | Not implemented | `EOS_ERR_*` is repository-local (EI23) |
| Contract | EC08 Stack lock, EC18 Time/counter | Named in stage 11 | Not applicable in this repository | EC08 is consumed by embeddedos-stack, which pins boot images; EC18 producers are eos and gateway units, and eBoot's anti-rollback counter is not an EC18 record |
| Contract (unlisted) | Firmware-services API for the payload | Producer | Not in the index | [`include/eos_fwsvc.h`](../../include/eos_fwsvc.h) (gap) |

## Organisation ADRs

No ratification or reference record exists in [`docs/adr/`](../adr/) yet; the adoption issue lists them as open steps.

| ADR | Kind | Clause | Record (to add) | Status |
| --- | --- | --- | --- | --- |
| ADR-205 Separate drafting, evidence, protected generation, signing, manufacturing and field execution | Ratify | Decision 7, image format | `docs/adr/RATIFY-ADR-205.md` | Not ratified |
| ADR-207 Keep C/I/O/A domains, seven trust zones and local control authority | Ratify | Decision 7, boot handoff | `docs/adr/RATIFY-ADR-207.md` | Not ratified |
| ADR-206 Hardware, silicon and low-level homes | Reference | Board descriptors carry board IDs | `docs/adr/RATIFY-ADR-206.md` | Not recorded |
| ADR-209 EnviroSense is the first reference product | Reference | Boot and programming for the selected board | `docs/adr/RATIFY-ADR-209.md` | Not recorded |

All four organisation ADRs are Proposed in the organisation register.

## Contracts

| ID | Contract | eBoot role | Current binding in this repository |
| --- | --- | --- | --- |
| EC02 | Target capability record | Producer (target owner) | Closest equivalent: [`docs/board-ops-status.json`](../board-ops-status.json), generated by [`tools/board_ops_status.py`](../../tools/board_ops_status.py) |
| EC09 | Programming and installation | Producer (with eFirmware) | [`configs/`](../../configs/) schemas, [`tools/eflash.py`](../../tools/eflash.py), [`tools/uart_recovery.py`](../../tools/uart_recovery.py), local ADR-020 to ADR-022 |
| EC15 | Boot-handoff ABI | Producer | Boot-parameter record in [`core/rtos_params.c`](../../core/rtos_params.c); jump-state contract in [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) |
| EC16 | Firmware image format | Producer (host tools) and consumer (boot) | [`include/eos_image.h`](../../include/eos_image.h), generated [`configs/image.schema.yaml`](../../configs/image.schema.yaml) |
| EC17 | Status/error | Consumer (target) | None yet; `EOS_ERR_*` in [`include/eos_types.h`](../../include/eos_types.h) |
| EC04 | Hardware/software interface | Consumer (target) | None yet (EI34) |

Until the EI05 ADR, decided jointly by eBoot, eos and eFirmware, names one authority for EC15 and one for EC16, both formats are frozen and are to be covered by shared good and bad vectors (ADR-205 decision 7, ADR-207 decision 7).

## Backlog items owned

| Item | Title | eBoot role | GitHub issue |
| --- | --- | --- | --- |
| EI05 | Boot image/handoff and target program contract | Primary | [embeddedos-org/eBoot#262](https://github.com/embeddedos-org/eBoot/issues/262) |
| EI16 | Claims and evidence cleanup | Co-owner | [embeddedos-org/.github#57](https://github.com/embeddedos-org/.github/issues/57) |
| EI17 | Architecture doc set wave 1 | Co-owner | [embeddedos-org/ebuild#571](https://github.com/embeddedos-org/ebuild/issues/571) |
| EI20 | eAI model admission and decomposition | Co-owner (secure-boot code moves to eBoot) | [embeddedos-org/eAI#199](https://github.com/embeddedos-org/eAI/issues/199) |
| EI21 | Component boundary migrations | Co-owner (one programming owner) | [embeddedos-org/eOffice#140](https://github.com/embeddedos-org/eOffice/issues/140) |
| EI23 | HAL v2 contract migration | Co-owner | [embeddedos-org/eos#638](https://github.com/embeddedos-org/eos/issues/638) |
| EI27 | Component release-lane conformance | Co-owner | [embeddedos-org/.github#60](https://github.com/embeddedos-org/.github/issues/60) |
| EI30 | Trust-zone and plane placement for unplaced components | Co-owner (stage-0 and stage-1 zone) | [embeddedos-org/.github#62](https://github.com/embeddedos-org/.github/issues/62) |
| EI34 | Board-ID derivation for board descriptors | Co-owner | [embeddedos-org/ePhysicalAI-PCB-Hardware-Designs#152](https://github.com/embeddedos-org/ePhysicalAI-PCB-Hardware-Designs/issues/152) |
| EI35 | Licence and version metadata consistency | Co-owner | [embeddedos-org/eOffice#142](https://github.com/embeddedos-org/eOffice/issues/142) |

## Repository-local ADRs

Local records keep their numbers ([`docs/adr/README.md`](../adr/README.md)):

| ADR | Title | Status in the record |
| --- | --- | --- |
| [ADR-020](../adr/ADR-020-install-path-verifies-signature-before-anti-rollback.md) | Install path verifies the signature before anti-rollback | Proposed |
| [ADR-021](../adr/ADR-021-recovery-info-stays-unauthenticated.md) | Recovery INFO stays unauthenticated and carries a capability byte; LOG does not | Proposed |
| [ADR-022](../adr/ADR-022-bootloader-replacement-entry-point.md) | Privileged in-band stage-1 replacement entry point | Accepted |

### In-repository design documents reconciled

| Document | Status against this set | Notes |
| --- | --- | --- |
| [`docs/adr/ADR-020`](../adr/ADR-020-install-path-verifies-signature-before-anti-rollback.md) | Agrees; reference conflict | The ordering agrees with ADR-205 decision 1 (field installation checks an authenticated image before the rollback floor) and with [`core/fw_update.c`](../../core/fw_update.c). Its header says it extends "ADR-011 (eOTA firmware/update contract)" and cites "EmbeddedOS Master Design v2.0"; the organisation glossary lists ADR-001 to ADR-011 as reserved and unpublished (gap) |
| [`docs/adr/ADR-021`](../adr/ADR-021-recovery-info-stays-unauthenticated.md) | Agrees | Matches the 22-byte `INFO` reply in [`core/recovery.c`](../../core/recovery.c) and [`tools/uart_recovery.py`](../../tools/uart_recovery.py); no organisation ADR addresses read-only recovery queries |
| [`docs/adr/ADR-022`](../adr/ADR-022-bootloader-replacement-entry-point.md) | Agrees | Implemented in [`core/bootloader_replace.c`](../../core/bootloader_replace.c) and [`stage0/bootloader_replace.c`](../../stage0/bootloader_replace.c); consistent with ADR-205 (signed, target-checked image) |
| [`docs/adr/README.md`](../adr/README.md) | Out of date | Index omits ADR-022 (eBoot#280) |
| [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) | Agrees | The EC15 jump-state binding; does not cover the `EBPA` record (EI05); §3 and §4 wording is open in eBoot#229 |
| [`docs/design/bootloader-replacement-entry.md`](../design/bootloader-replacement-entry.md) | Superseded by local ADR-022 | Its status line says "Accepted — implemented in ADR-022" |
| [`docs/architecture.md`](../architecture.md) | Superseded by this set; conflict in one section | Module map and stm32f4 memory map agree with the code; its "Rollback Sequence" has the application write slot B itself, as in `docs/update-flow.md` (next row) |
| [`docs/update-flow.md`](../update-flow.md) | Conflict with organisation design | Describes application firmware that downloads an image, writes the inactive slot and requests a test boot through `eos_fw_request_upgrade()`; ADR-205 decision 1 gives field installation to a separate maintenance authority in Z4 with maintenance mode, flows F18 to F20 route installs through `updated`, and flow F30 denies slot activation from ordinary software (gap) |
| [`docs/memory-map.md`](../memory-map.md) | Agrees | Same addresses as [`boards/stm32f4/board_stm32f4.h`](../../boards/stm32f4/board_stm32f4.h) |
| [`docs/secure_boot_chain.md`](../secure_boot_chain.md) | Agrees in part | Stage-0 to stage-1 and stage-1 to application steps match the code; the ROM to stage-0 step relies on vendor ROM features that the repository does not configure (not verified) |
| [`docs/key_lifecycle.md`](../key_lifecycle.md) | Agrees | Two key slots match [`include/eos_keystore.h`](../../include/eos_keystore.h); custody of the signing key belongs to the release signer (ADR-205 decision 1, OD-11) |
| [`docs/threat_model.md`](../threat_model.md) | Complements | Its trust boundaries TB-1 to TB-7 map onto the boundary table in [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md); its detail is not repeated here |
| [`docs/security.md`](../security.md) | Superseded in part | The phase plan predates the current header (SHA-256 payload hash, Ed25519 signature); its implementation-status table is the current part |
| [`docs/security_review_checklist.md`](../security_review_checklist.md) | Not a design record | Review procedure; not reconciled further |
| [`docs/mcuboot_comparison.md`](../mcuboot_comparison.md) | Superseded in part | Says the header has "reserved fields for future TLV extension"; a TLV area now exists ([`include/eos_image_tlv.h`](../../include/eos_image_tlv.h)); input for the per-target boot ADR (EI05) |
| [`docs/board-ops-status.md`](../board-ops-status.md) and `.json` | Agrees | Generated; freshness checked by [`tests/unit/test_board_ops_status.py`](../../tests/unit/test_board_ops_status.py) |
| [`configs/README.md`](../../configs/README.md) | Conflict with the code | Says the eBoot build consumes the generated headers; nothing in the build includes them ([COMPONENT-DESIGN §8](COMPONENT-DESIGN.md#8-config-generation-scripts)) (gap) |
| [`skills/eboot-fw-update/references/fw-update-contract.md`](../../skills/eboot-fw-update/references/fw-update-contract.md) | Agrees | Restates the install API and ADR-020; its rollback triggers come from `docs/update-flow.md` |
| [`docs/PRODUCTION_TESTING_REPORT.md`](../PRODUCTION_TESTING_REPORT.md), [`docs/compliance/`](../compliance/), [`docs/qms/`](../qms/) | Conflict with EI16 | Readiness and compliance claims without evidence (EBOOT-001, EBOOT-002); not used as evidence |
| [`docs/book/book.md`](../book/book.md), [`docs/wiki/`](../wiki/) | Not design records | Not used as evidence |

## Organisation design

- Package: <https://github.com/embeddedos-org/.github/tree/master/docs/ecosystem>
- End-to-end flow: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/end-to-end-flow.md>
- Adoption map: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/adoption-map.md>
- Architecture template: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/architecture-template.md>
- Contract index: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/contracts/contract-index.csv>
- ADR register: <https://github.com/embeddedos-org/.github/blob/master/decisions/README.md>
- Adoption issue: [embeddedos-org/eBoot#263](https://github.com/embeddedos-org/eBoot/issues/263)
- Backlog issues: [EI05 eBoot#262](https://github.com/embeddedos-org/eBoot/issues/262), [EI16 .github#57](https://github.com/embeddedos-org/.github/issues/57), [EI17 ebuild#571](https://github.com/embeddedos-org/ebuild/issues/571), [EI20 eAI#199](https://github.com/embeddedos-org/eAI/issues/199), [EI21 eOffice#140](https://github.com/embeddedos-org/eOffice/issues/140), [EI23 eos#638](https://github.com/embeddedos-org/eos/issues/638), [EI27 .github#60](https://github.com/embeddedos-org/.github/issues/60), [EI30 .github#62](https://github.com/embeddedos-org/.github/issues/62), [EI34 ePhysicalAI-PCB-Hardware-Designs#152](https://github.com/embeddedos-org/ePhysicalAI-PCB-Hardware-Designs/issues/152), [EI35 eOffice#142](https://github.com/embeddedos-org/eOffice/issues/142)

## How to keep the set current

1. A pull request that changes `include/eos_image.h`, `include/eos_fwsvc.h`, `core/rtos_params.c`, `stage1/jump_app.c`, `include/eos_hal.h`, `configs/*.schema.yaml` or a workflow file updates the affected file here, or states why not.
2. A pull request that adds a top-level directory, or a file to `core/`, adds a row to the subsystem coverage table and a subsection in COMPONENT-DESIGN.md.
3. Update the "Last verified against" line to the commit the set was checked against.
4. Each current-state statement keeps a path citation; remove a statement when its path goes away.
5. A new gap gets a tracking item or issue; "untracked" is temporary until an issue is opened.
6. Run `npx -y markdownlint-cli2 "docs/architecture/*.md"` with the organisation configuration before merging.

## Current state

- Code: a C11 two-stage boot loader (CMake project `eBootloader` 3.0.2 in [`CMakeLists.txt`](../../CMakeLists.txt)) with 83 board-port directories under [`boards/`](../../boards/), host tools in [`tools/`](../../tools/) and host tests in [`tests/`](../../tests/).
- Architecture documentation before this set: [`docs/architecture.md`](../architecture.md) and the design notes in [`docs/design/`](../design/).
- Repository-local ADRs ADR-020 to ADR-022 exist in [`docs/adr/`](../adr/); no organisation ratification or reference record exists.

## Target state (v10.2.1)

- `docs/adr/RATIFY-ADR-205.md` and `docs/adr/RATIFY-ADR-207.md` merged as ratification records (decision 7 each), and reference records for ADR-206 and ADR-209 (adoption issue [eBoot#263](https://github.com/embeddedos-org/eBoot/issues/263)).
- EI05 acceptance criteria met for the eBoot share: one authority each for EC15 and EC16, shared vectors, and a per-target boot ADR.
- Every row of the design-flow traceability table is "implemented" or carries a tracked gap.
- This set kept current as described above.

## Gap tracking

The gaps in this set that no existing backlog item covered are tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) (one checklist; P1 gaps have their own linked issues). Organisation-level gaps found in the first pass became backlog items EI27 to EI35 in the [ecosystem backlog](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/backlog/ecosystem-backlog.yaml). Gaps found in the second pass (2026-12-16, design-flow traceability) are in the "Second pass" section of [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280); those whose fix belongs in the organisation design are tracked there by EI36 to EI40 in the [ecosystem backlog](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/backlog/ecosystem-backlog.yaml) or by open decisions OD-13 to OD-16 ([open decisions](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/open-decisions.md)).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| No ratification or reference records for ADR-205, ADR-206, ADR-207 and ADR-209 | [`docs/adr/`](../adr/) holds only ADR-020 to ADR-022 and `README.md` | [eBoot#263](https://github.com/embeddedos-org/eBoot/issues/263), EI17 |
| The local ADR index omits ADR-022 | [`docs/adr/README.md`](../adr/README.md) index lists ADR-020 and ADR-021 only | [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| Self-declared status ("Experimental") differs from audited maturity (Alpha) | [`README.md`](../../README.md) "Status"; adoption map | EI16 |
| Readiness and compliance claims without evidence remain: a "PRODUCTION READY" test report, compliance and QMS documents (EBOOT-001, EBOOT-002), a GitHub release titled "eBoot v1.4.0 — Production Ready", "Production Ready" strings in [`docs/site/`](../site/), and standard names in source file headers (for example "ISO/IEC 25000 \| ISO/IEC/IEEE 15288:2023" in [`core/rtos_params.c`](../../core/rtos_params.c)). These are not verified and are not used as evidence in this set | [`docs/PRODUCTION_TESTING_REPORT.md`](../PRODUCTION_TESTING_REPORT.md), [`docs/compliance/`](../compliance/), [`docs/qms/`](../qms/); `gh release list -R embeddedos-org/eBoot` | EI16 |
| The payload-facing firmware-services API (`eos_fw_*`, `eos_fw_status_t`) and the boot records it exposes have no contract-index row, although the trial-confirm step of diagram 07 and flow F21 depend on them | [`include/eos_fwsvc.h`](../../include/eos_fwsvc.h), [`core/fw_services.c`](../../core/fw_services.c) | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| `docs/update-flow.md` and the "Rollback Sequence" of `docs/architecture.md` conflict with ADR-205 decision 1 and flows F18 to F20 and F30 | [`docs/update-flow.md`](../update-flow.md), [`docs/architecture.md`](../architecture.md) | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| Capability register entries owned by eBoot (HW15, HW19, V1040) are allocated to no backlog item, and EI05 acceptance names no power-cut, trial-failure, security-epoch or ROM-media test | Register rows; backlog EI05 acceptance criteria | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| Platform init hooks and OS helpers in `core/` have no home in the design | [COMPONENT-DESIGN §3.9 and §3.10](COMPONENT-DESIGN.md#310-platform-init-hooks) | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| The crypto-provider rule (register C10) does not say whether a boot loader's own verify-only primitives are in scope | [COMPONENT-DESIGN §3.2](COMPONENT-DESIGN.md#32-crypto-primitives) | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| The UART recovery install path is not in the design's list of programming paths (ADR-205 decision 6, EI21) | [`tools/uart_recovery.py`](../../tools/uart_recovery.py) `upload`, [`core/recovery.c`](../../core/recovery.c) | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| The ebuild-to-eBoot configuration flow is not closed: generated headers are not consumed, schemas are not validated, and `configs/README.md` says otherwise | [COMPONENT-DESIGN §8 and §9](COMPONENT-DESIGN.md#8-config-generation-scripts) | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| Local ADR-020 extends a reserved, unpublished ADR-011 | [`docs/adr/ADR-020-install-path-verifies-signature-before-anti-rollback.md`](../adr/ADR-020-install-path-verifies-signature-before-anti-rollback.md) header | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| Publication subsystems (`docs/site/` app and extension files, `promo/`, `docs/videos/`) have no home in the design | [COMPONENT-DESIGN §15 and §18](COMPONENT-DESIGN.md#15-publication-and-claims-collection-rest-of-docs) | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| Dormant CI and build files are kept but never run | [`ci/`](../../ci/), [`cmake/security_checks.cmake`](../../cmake/security_checks.cmake) | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| Generated agent standards files (`CLAUDE.md`, `MODES.md`, `.ai/` and others) duplicate the `.github` standards set, against architecture.md §14 | [COMPONENT-DESIGN §19](COMPONENT-DESIGN.md#19-agent-and-process-scaffolding) | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| The adoption map's eBoot row lists EI05, EI16, EI17, EI20, EI21 and EI23 as backlog items owned, but not EI27, EI30, EI34 and EI35, whose `owner_repo` also names eBoot (see [Backlog items owned](#backlog-items-owned)) | [adoption map](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/adoption-map.md) eBoot row; `backlog/ecosystem-backlog.yaml` | tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) (same design-package gap as embeddedos-org ORG-GAP-26) |
