# ISO/IEC 25000 (SQuaRE) mapping — eboot

This page maps the quality characteristics of the standard to what is in this
repository. It is not an assessment, and it claims no compliance.

## Quality characteristics

| Characteristic | What exists | Limits |
|---|---|---|
| Functional suitability | C suites registered in `tests/CMakeLists.txt` | Whether every public function is tested: not assessed |
| Performance efficiency | No dynamic memory in `core/`, `hal/`, `stage0/` and `stage1/`; a stage-0 size gate (`tools/check_stage0_size.py`) | Boot time: not measured on hardware |
| Compatibility | Host builds on Linux, Windows and macOS are configured in CI | Windows and macOS only in the nightly and weekly workflows |
| Usability | `docs/`, comments in `include/`, `configs/example_boot.yaml` | Not assessed |
| Reliability | A/B slots, two boot control copies, UART recovery | Tested on the host, not on hardware |
| Security | Ed25519, SHA-256, SHA-512 and AES-256-GCM; [threat model](../threat_model.md) | Not assessed |
| Maintainability | `core/`, `hal/` and `boards/` are separate; cppcheck on pull requests | Not assessed |
| Portability | HAL in `include/eos_hal.h`; what each port implements is in [board-ops-status](../board-ops-status.md) | A port in the tree is not a supported board |

## Metrics

No quality metric is tracked against a target here. CI does not measure line
coverage of the C code, and SPDX lines are missing from some files.
