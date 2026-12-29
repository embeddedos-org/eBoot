# ISO/IEC/IEEE 15288:2023 mapping — eboot

This page maps life cycle processes to files in this repository. It is not an
assessment and claims no compliance. "None" means eBoot has nothing for that
process.

| Process | What exists |
|---|---|
| Requirements | Issues on GitHub; `docs/threat_model.md` for security. No separate requirements specification |
| Architecture | `docs/architecture.md`, `docs/adr/`, `docs/design/` |
| Implementation | C11 in `core/`, `hal/`, `stage0/`, `stage1/` and `boards/`; Python in `tools/` and `scripts/` |
| Integration | CMake (`CMakeLists.txt`); `build.yaml` for `ebuild` |
| Verification | C suites and Python tests in `tests/`; `.github/workflows/` runs them, cross-compiles `stm32f4` and runs cppcheck and CodeQL |
| Validation | None on hardware, and no CI job boots eBoot in an emulator |
| Operation | Boot log (`core/boot_log.c`) and UART recovery (`core/recovery.c`, `tools/uart_recovery.py`) |
| Maintenance | Firmware update (`core/fw_update.c`, `docs/update-flow.md`) and stage-1 replacement (ADR-022) |
| Configuration management | Git and `CHANGELOG.md`; version in `CMakeLists.txt` |
| Quality assurance | Pull request checks in `.github/workflows/`; `docs/compliance/ISO_25000_SQuaRE.md` |
