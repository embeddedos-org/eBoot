# Internal Audit Log — eboot

| Date | Auditor | Area | Finding | Severity | Action | Status |
|------|---------|------|---------|----------|--------|--------|
| 2026-03-28 | Automated | SPDX compliance | All source files have SPDX headers | Info | None | Closed |
| 2026-03-28 | Automated | REUSE compliance | .reuse/dep5 present and valid | Info | None | Closed |
| 2026-03-28 | Automated | License | MIT license with SPDX identifier | Info | None | Closed |
| 2026-03-28 | Automated | Security policy | SECURITY.md with CVE process | Info | None | Closed |
| 2026-03-28 | Automated | SBOM | CycloneDX sbom.json (monorepo) | Info | None | Closed |
| 2026-03-28 | Automated | Build system | CMake builds on Linux/macOS/Windows | Info | None | Closed |
| 2026-03-28 | Automated | Test coverage | 73+ unit tests across 14 suites | Info | None | Closed |
| 2026-03-28 | Automated | CI/CD | GitHub Actions on 3 platforms | Info | None | Closed |
| 2026-03-28 | Automated | Static analysis | gcc -Wall -Wextra enabled | Info | None | Closed |
| 2026-03-28 | Automated | Code of Conduct | Contributor Covenant v2.1 adopted | Info | None | Closed |
| 2026-03-28 | Review | Dynamic analysis | Valgrind/ASAN not yet integrated | Medium | Add to CI | Open |
| 2026-03-28 | Review | Fuzzing | No fuzz testing framework | Medium | Add AFL/libFuzzer | Open |
| 2026-03-28 | Review | Code signing | Artifacts not signed | Medium | Add GPG/sigstore | Open |
| 2026-03-28 | Review | Dependency scanning | No automated CVE scanning | Medium | Add dependabot/trivy | Open |

## Re-check of 2026-12-28 (commit 42bd69d)

The rows above are kept as they were written. This is what each one looks like
now, from the repository and its public GitHub settings. It is not an
independent audit, and compliance with a standard was not assessed.

| Area | Result | How it was checked | Status |
|------|--------|--------------------|--------|
| SPDX compliance | Not all source files have an SPDX line: 38 of 397 C, header, Python, CMake, shell, linker and assembly files do not | `git ls-files` for those types, then `grep -L SPDX` | Open |
| REUSE compliance | `.reuse/dep5` is present, but the project is not compliant: no `LICENSES/MIT.txt`, and two generators hold SPDX text that is read as invalid | `reuse lint` 6.3.0 | Open |
| License | MIT. `docs/book/ieee.csl` states CC BY-SA 3.0 | `LICENSE`, the file's `rights` element | Open |
| Security policy | Present, with a reporting address and response times. "Supported Versions" lists only 0.1.x | `SECURITY.md` | Open |
| SBOM | No SBOM file in this repository. `release.yml` has a step for one, but has not succeeded on a recent tag (#279) | `git ls-files`, workflow runs | Open |
| Build system | Pull requests build on Linux. Windows and macOS builds are in the nightly and weekly workflows, which are disabled in Actions | `.github/workflows/`, `gh workflow list -a` | Open |
| Test coverage | 48 C suites, plus Python tests. Coverage of the C code: not assessed | `tests/unit/`, `tests/CMakeLists.txt` | Open |
| CI/CD | Runs on Linux for each pull request; see "Build system" | `.github/workflows/` | Open |
| Static analysis | `-Wall -Wextra` is set, and cppcheck and CodeQL run on pull requests | `CMakeLists.txt`, `.github/workflows/` | Closed |
| Code of Conduct | Contributor Covenant v2.1 | `CODE_OF_CONDUCT.md` | Closed |
| Dynamic analysis | `nightly.yml` has an ASan and UBSan job and `weekly.yml` a Valgrind job; both workflows are disabled in Actions | `.github/workflows/`, `gh workflow list -a` | Open |
| Fuzzing | Six harnesses in `tests/fuzz/`. CI builds them and runs each for a few seconds; there is no longer campaign | `tests/fuzz/`, `ci.yml` job `fuzz-build` | Open |
| Code signing | `release.yml` has a cosign step; no recent tag has completed it (#279) | workflow runs | Open |
| Dependency scanning | No Dependabot configuration file, and Dependabot alerts are disabled | `git ls-files`, GitHub API | Open |

## Next audit

Not scheduled.
