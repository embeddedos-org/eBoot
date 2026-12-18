# eBoot: error handling

- Status: Proposed
- Last verified against: master at 37bab41
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Error model and codes

Every module returns an `int` status from [`include/eos_types.h`](../../include/eos_types.h): `EOS_OK` (0) or a negative `EOS_ERR_*` code. The header defines names and values only; the meanings below are read from the names and from how the codes are used in `core/` and `stage1/`.

| Code | Value | Typical meaning |
| --- | --- | --- |
| `EOS_ERR_GENERIC` | -1 | Unclassified failure |
| `EOS_ERR_INVALID` | -2 | Bad argument, unparseable header, zero slot address |
| `EOS_ERR_CRC` | -3 | Integrity check failed (boot-control block, boot-parameter record); also returned when both boot-control copies are unusable and defaults were loaded |
| `EOS_ERR_SIGNATURE` | -4 | Signature missing, unsupported type or not verifying |
| `EOS_ERR_NO_IMAGE` | -5 | No valid image in the slot or alternate |
| `EOS_ERR_FLASH` | -6 | Flash operation failed |
| `EOS_ERR_TIMEOUT` | -7 | Receive or operation timed out |
| `EOS_ERR_BUSY` | -8 | Resource busy |
| `EOS_ERR_AUTH` | -9 | Recovery authentication failed |
| `EOS_ERR_VERSION` | -10 | Unsupported version |
| `EOS_ERR_FULL` | -11 | Table or buffer full |
| `EOS_ERR_NOT_FOUND` | -12 | Item not found |
| `EOS_ERR_NOT_SUPPORTED` | -13 | Board lacks the operation (for example no `jump` op) |
| `EOS_ERR_ANTI_ROLLBACK` | -14 | Image below the security-counter floor |
| `EOS_ERR_REPLAY` | -15 | Replayed nonce or message |
| `EOS_ERR_DECRYPT` | -16 | Decryption or tag check failed |
| `EOS_ERR_KEY` | -17 | Key unavailable or revoked |
| `EOS_ERR_DEBUG_LOCKED` | -18 | Debug lock prevents the operation |
| `EOS_ERR_WRITE_PROTECTED` | -19 | Write to a protected region refused |

### Other code families

| Family | Values | Where | Used by |
| --- | --- | --- | --- |
| Secure-boot result `eos_secure_boot_result_t` | `EOS_SBOOT_OK` 0, `ERR_NO_IMAGE` -1, `ERR_BAD_MAGIC` -2, `ERR_BAD_HEADER` -3, `ERR_INTEGRITY` -4, `ERR_SIGNATURE` -5, `ERR_KEY_MISMATCH` -6, `ERR_ROLLBACK` -7, `ERR_DECRYPT` -8, `ERR_POLICY` -9 | [`include/eos_secure_boot.h`](../../include/eos_secure_boot.h) | `eos_secure_boot()` and its tests; a second code space beside `EOS_ERR_*` |
| Stage-0 failure detail (boot-log `detail` word) | `EBLDR_FAIL_STAGE1_HASH` 0xBAD1, `EBLDR_FAIL_STAGE1_READ` 0xBAD2, `EBLDR_FAIL_STAGE1_NO_IMAGE` 0xBAD3, `EBLDR_FAIL_BTLDR_REPLACE` 0xBAD4 | [`include/eos_types.h`](../../include/eos_types.h) | [`stage0/jump_stage1.c`](../../stage0/jump_stage1.c), [`stage0/bootloader_replace.c`](../../stage0/bootloader_replace.c) |
| Stage-1 replacement executor result | `EBLR_REPLACE_PROCEED` 0, `EBLR_REPLACE_RESET_PENDING` 1, otherwise an `EOS_ERR_*` code (`EOS_ERR_NO_IMAGE` sends stage-0 to recovery; any other halts) | [`stage0/bootloader_replace.h`](../../stage0/bootloader_replace.h) | `ebldr_stage0_main()` |
| Install context state | `EOS_FW_STATE_IDLE` 0 to `EOS_FW_STATE_ERROR` 6 | [`include/eos_fw_update.h`](../../include/eos_fw_update.h) | `eos_fw_update_get_state()` |
| Recovery wire replies | `ACK` 0xAA, `NACK` 0x55 | [`core/recovery.c`](../../core/recovery.c) | [`tools/uart_recovery.py`](../../tools/uart_recovery.py) |
| Boot-log events | `EOS_LOG_BOOT_START` 0x01 to `EOS_LOG_FACTORY_RESET_FAILED` 0x0D; `EOS_LOG_AUTH_SUCCESS` 0x20 to `EOS_LOG_AUTH_NO_ENTROPY` 0x23 | [`include/eos_types.h`](../../include/eos_types.h) | Every boot stage; names pinned by [`tests/unit/test_boot_log_event_names.py`](../../tests/unit/test_boot_log_event_names.py) |
| Configure-time failures | `message(FATAL_ERROR ...)` for a missing production key on a release-shaped board build, for `EBLDR_ALLOW_NO_ROLLBACK_COUNTER` on such a build, for `EBLDR_VERIFY_STAGE1` without a stage-1 linker script, and for an unknown `EBLDR_BOARD` | [`CMakeLists.txt`](../../CMakeLists.txt) | Integrators; tested by [`tests/unit/test_production_key_gate.py`](../../tests/unit/test_production_key_gate.py), [`scripts/check_board_config.sh`](../../scripts/check_board_config.sh) |
| Host tools | Non-zero exit with a message on standard error (for example `sys.exit(1)` and `return 1` paths in [`tools/eflash.py`](../../tools/eflash.py)) | [`tools/`](../../tools/) | Operators, CI |

## Timeouts and retries

| Mechanism | Value | Path |
| --- | --- | --- |
| Boot attempts before rollback | `EOS_MAX_BOOT_ATTEMPTS` 3 (default in a fresh boot-control block) | [`include/eos_types.h`](../../include/eos_types.h), [`core/bootctl.c`](../../core/bootctl.c), [`core/boot_policy.c`](../../core/boot_policy.c) |
| Hardware watchdog | Initialised in stage-0, fed at stage transitions and once before the jump; the payload owns it afterwards | [`stage0/watchdog.c`](../../stage0/watchdog.c), [`stage1/main.c`](../../stage1/main.c), [`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) §4 |
| Recovery receive timeout | `RCVR_TIMEOUT_MS` 5000 | [`core/recovery.c`](../../core/recovery.c) |
| Recovery authentication back-off | Exponential from `RCVR_BACKOFF_BASE_MS` 1000; `RCVR_MAX_AUTH_FAILS` 5 | [`core/recovery.c`](../../core/recovery.c); context in local ADR-021 |
| UART receive | `uart_recv(buf, len, timeout_ms)` in the board ops | [`include/eos_hal.h`](../../include/eos_hal.h) |
| Stage-1 replacement | Interrupted copy is resumed or sent to recovery from the `COPYING` intent state on the next boot | [`stage0/bootloader_replace.c`](../../stage0/bootloader_replace.c), local ADR-022 |

Flash operations in the boot HAL take no timeout argument ([`include/eos_hal.h`](../../include/eos_hal.h)).

## Pass, fail and not run

On the device:

- A boot passes only when every stage-1 gate passes; any failing gate returns an error and no jump happens ([`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) §5).
- A board without a `jump` operation fails the handoff with `EOS_ERR_NOT_SUPPORTED` before teardown (same document, §2 step 6).
- A stage-1 hash mismatch or read failure in stage-0 logs `EOS_LOG_BOOT_FAIL` with an `EBLDR_FAIL_STAGE1_*` detail and enters recovery ([`stage0/jump_stage1.c`](../../stage0/jump_stage1.c)).
- A trial boot is a pass only after the payload confirms it (`eos_fw_confirm_running_image()` in [`core/fw_services.c`](../../core/fw_services.c), `eos_bootctl_confirm()` in [`core/bootctl.c`](../../core/bootctl.c)); an unconfirmed trial counts as a failed attempt.

In CI (ADR-208: a timeout or a stub is never a pass):

- `ctest` runs with `--no-tests=error`, so zero registered tests is a failure ([`.github/workflows/ci.yml`](../../.github/workflows/ci.yml), [`.github/workflows/build.yml`](../../.github/workflows/build.yml), [`.github/workflows/nightly.yml`](../../.github/workflows/nightly.yml), [`.github/workflows/weekly.yml`](../../.github/workflows/weekly.yml)).
- `EOS_REQUIRE_SIGNING_TESTS=1` makes the signing test suite fail rather than skip when its dependency is missing ([`.github/workflows/ci.yml`](../../.github/workflows/ci.yml), [`tests/unit/test_eos_sign_payload_offset.py`](../../tests/unit/test_eos_sign_payload_offset.py)).
- The `ci-gate` job treats any non-success result of a needed job, `skipped` included, as failure ([`.github/scripts/ci-gate-check.sh`](../../.github/scripts/ci-gate-check.sh), tested by [`tests/unit/test_ci_gate.py`](../../tests/unit/test_ci_gate.py)); `simulation-test.yml` and `eosim-sanity.yml` have equivalent `sanity-gate` jobs.
- The fuzz job fails when the fuzz build produces no harnesses (`fuzz-build` in [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml)).
- [`tests/unit/test_build_options_are_read.py`](../../tests/unit/test_build_options_are_read.py) fails when a workflow passes a `-D` option that `CMakeLists.txt` does not declare, so a misspelt option cannot silently do nothing.
- Outside the required checks, two places report a failure as success: [`.github/workflows/cross-repo-dispatch.yml`](../../.github/workflows/cross-repo-dispatch.yml) prints "skipped" when a dispatch fails, and the [`Dockerfile`](../../Dockerfile) builder stage appends `|| true` to its configure and build steps.
- Tests that exist but do not run are "not run", never "pass": the two C files at [`tests/`](../../tests/) root are not registered in [`tests/CMakeLists.txt`](../../tests/CMakeLists.txt), and [`ci/security_test.sh`](../../ci/security_test.sh) is called by no workflow.

## Recovery and rollback

```mermaid
flowchart TD
  START["stage-1 boot"] --> REQ{"recovery or factory reset requested?"}
  REQ -->|"yes"| REC["eos_recovery_enter"]
  REQ -->|"no"| ATT{"boot_attempts >= max_attempts?"}
  ATT -->|"yes"| ALT1{"alternate slot valid?"}
  ALT1 -->|"yes"| RB["switch slot, set ROLLBACK flag, log ROLLBACK"]
  ALT1 -->|"no"| REC
  ATT -->|"no"| PEND{"pending upgrade valid?"}
  PEND -->|"yes"| TEST["test boot of pending slot"]
  PEND -->|"no"| ACT{"active slot valid?"}
  ACT -->|"yes"| BOOT["boot active slot"]
  ACT -->|"no"| ALT2{"alternate slot valid?"}
  ALT2 -->|"yes"| RB
  ALT2 -->|"no"| REC
  RB --> GATES["jump_app.c gates"]
  TEST --> GATES
  BOOT --> GATES
  GATES -->|"any gate fails"| POLICY["error returned, BOOT_FAIL logged, recovery"]
  GATES -->|"all pass"| JUMP["jump to payload"]
```

- Slot selection and rollback: [`core/boot_policy.c`](../../core/boot_policy.c) (`eos_boot_policy_select()`), [`core/slot_manager.c`](../../core/slot_manager.c) (`eos_slot_needs_rollback()`).
- A test boot becomes permanent only when the payload confirms it (`eos_bootctl_confirm()` in [`core/bootctl.c`](../../core/bootctl.c)); the staged anti-rollback counter becomes the floor only on confirmation ([`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) §2 step 7).
- The boot-control block is read from the primary copy, then the backup, then a version 1 copy of either (migrated), then defaults with `EOS_ERR_CRC` ([`core/bootctl.c`](../../core/bootctl.c) `eos_bootctl_load()`).
- An interrupted stage-1 replacement sends stage-0 to recovery; a failed protection step halts stage-0 ([`stage0/jump_stage1.c`](../../stage0/jump_stage1.c), local ADR-022).
- A factory reset that stops part-way logs `EOS_LOG_FACTORY_RESET_FAILED` with the failing step ([`include/eos_types.h`](../../include/eos_types.h), [`core/recovery.c`](../../core/recovery.c)).
- Baseline state machine mapping ([`baseline/diagrams/05-update.mmd`](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/baseline/diagrams/05-update.mmd)): Trial to Recovery on failed health or power interruption maps to attempt exhaustion; Recovery to AuthorizedPrevious maps to the rollback branch above; ForwardRecovery (schema or security barrier) has no counterpart in eBoot.

## Logging

- On device: the boot log ring ([`core/boot_log.c`](../../core/boot_log.c)) records events with slot and detail words; the head position is persisted in the boot-control block. It is read over the recovery `LOG` command and by the payload through `eos_fw_read_boot_log()`.
- Gates in [`stage1/jump_app.c`](../../stage1/jump_app.c) from slot fit onward log `EOS_LOG_IMAGE_INVALID` with the failing code; the slot-address and parse gates return without a log entry ([`docs/design/stage1-payload-handoff.md`](../design/stage1-payload-handoff.md) §5). A returning jump is logged as `EOS_LOG_BOOT_FAIL` followed by `EOS_LOG_RECOVERY_ENTER` ([`stage1/main.c`](../../stage1/main.c)).
- Host tools print errors to standard error and exit non-zero (for example [`tools/eflash.py`](../../tools/eflash.py)).

## Current state

- Status codes are repository-local (`EOS_ERR_*`), not namespaced (EC17 does not exist yet), and `eos_secure_boot()` uses a second, separate code space (`EOS_SBOOT_*`).
- Boot HAL operations such as `watchdog_init`, `watchdog_feed`, `system_reset`, `jump`, `disable_interrupts` and `deinit_peripherals` return `void` ([`include/eos_hal.h`](../../include/eos_hal.h)), so their failure is not reported to the caller.
- The pass and fail rules above apply to `ci.yml`; workflow files outside the allowlist have their own rules and are not covered here.

## Target state (v10.2.1)

- Status codes follow the EC17 namespaced status and error contract; every boot HAL call returns an explicit status with a bounded timeout, and host and board or emulator tests cover timeout and error paths (EI23, register CP04).
- Typed evidence distinguishes tool exit, case result, expected timeout and not run; a timeout or stub is never a pass (ADR-208, EI04).
- Required jobs use no `continue-on-error` and no `|| true` (EI18).
- Update and recovery: A/B trial with a function health check, data migration compatibility, rollback floor respected, and never overwriting the only recoverable image (architecture.md §4.3, "Boot choice"; register HW18, HW19, V1040).
- Interrupted-power, wrong-target and revoked-image tests on a bench, recorded with the release (end-to-end flow stage 11; EI05).

## Gaps

| Gap | Evidence | Design reference | Tracked by |
| --- | --- | --- | --- |
| Status codes are not on EC17, two code spaces coexist, and several boot HAL operations return `void` or take no timeout | [`include/eos_types.h`](../../include/eos_types.h), [`include/eos_secure_boot.h`](../../include/eos_secure_boot.h), [`include/eos_hal.h`](../../include/eos_hal.h) | EI23, EC17, CP04 | EI23 |
| No bench tests for interrupted power, wrong target or revoked image recorded with a release | No such test or record under [`tests/`](../../tests/) | End-to-end flow stage 11, EI05; register HW18, V1040 | EI05; register allocation tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) (see [README.md](README.md#gaps)) |
| `Dockerfile` hides configure and build failures | [`Dockerfile`](../../Dockerfile) builder stage | ADR-208, EI18 | [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) |
| Failed cross-repository dispatches are reported as skipped | [`.github/workflows/cross-repo-dispatch.yml`](../../.github/workflows/cross-repo-dispatch.yml) | ADR-208 | [eBoot#260](https://github.com/embeddedos-org/eBoot/issues/260) (workflow consolidation) |
| No ForwardRecovery path for a schema or security barrier | [`core/boot_policy.c`](../../core/boot_policy.c) | Baseline diagram 05 update; register HW19 | Register allocation tracked in [eBoot#280](https://github.com/embeddedos-org/eBoot/issues/280) (see [README.md](README.md#gaps)) |
