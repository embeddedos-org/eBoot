# Quality practices — eboot

This page describes how the project works today. It uses headings from
ISO 9001:2015, but conformity was not assessed and no certification is claimed.
"Planned" means the practice is wanted and not in place.

### Document Control
- Documents are kept in Git, next to the code
- `CHANGELOG.md` follows Keep a Changelog and Semantic Versioning
- The current version is in `CMakeLists.txt`

### Change Management
- Changes come as pull requests that close an issue; a check looks for the link
- CI runs on each pull request (`.github/workflows/`)
- Planned: branch protection that requires review and passing checks. `master`
  had none on 2026-12-28
- Planned: DCO sign-off. Few commits carry one, and nothing checks it

### Configuration Management
- Single source of truth: the GitHub repository
- Build configuration: `CMakeLists.txt` and `build.yaml`
- Target selection: `-DEBLDR_BOARD=<board>`

### Quality Planning
- The ISO/IEC 25000 characteristics are mapped, not assessed:
  [ISO_25000_SQuaRE.md](../compliance/ISO_25000_SQuaRE.md)
- `.coveragerc` and `codecov.yml` set a 100% target. `ci.yml` does not enforce it

### Verification & Validation
- Unit tests: the C suites in `tests/CMakeLists.txt` and the Python tests in
  `tests/`
- Integration: no CI job boots eBoot in an emulator or on hardware
- Cross-compilation: `stm32f4` on each pull request. The nightly and weekly
  workflows build the core libraries for ARM, AArch64 and RISC-V
- Platforms: Linux on each pull request; Windows and macOS in the nightly and
  weekly workflows

### Corrective & Preventive Action
- Bugs are tracked in GitHub Issues
- `CONTRIBUTING.md` asks for tests with new features
- Vulnerabilities are reported privately, as `SECURITY.md` describes

### Management Review
- Planned: a release review before each version tag
- Planned: a regular review of `docs/compliance/`
