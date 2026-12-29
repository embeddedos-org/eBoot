# Risk Register — eboot

Reviewed 2026-12-28 at commit 42bd69d against the files named in each row.
Security threats are tracked one by one, with their status, in the
[threat model](../threat_model.md); a threat that is Partial or Planned there is
an open risk. Compliance with a standard was not assessed.

| Risk ID | Category | Description | Likelihood | Impact | Mitigation and evidence | Status |
|---------|----------|-------------|------------|--------|-------------------------|--------|
| RSK-001 | Security | Buffer overflow while parsing input | Low | Critical | No dynamic memory in `core/`; bounds tests in `tests/unit/`; fuzz harnesses in `tests/fuzz/`, which CI runs for a few seconds each | Monitored |
| RSK-002 | Security | Firmware tampering | Medium | Critical | Ed25519 verification before boot and install (`core/ed25519_verify.c`); threat model T-201, T-301 | Monitored |
| RSK-003 | Security | Supply chain injection | Low | Critical | `release.yml` has SBOM and signing steps, but has not succeeded on a recent tag (#279). Build reproducibility: not assessed | Open |
| RSK-006 | Reliability | A failed update leaves no bootable image | Low | Critical | A/B slots, fallback to the other slot, UART recovery; host tests only | Monitored |
| RSK-008 | Quality | Untested code paths | Medium | Medium | C suites and Python tests run on every pull request, on Linux. Windows and macOS builds are only in the nightly and weekly workflows | Monitored |
| RSK-009 | Quality | API contract violations | Low | High | Public headers in `include/`; NIST and RFC 8032 test vectors | Monitored |
| RSK-010 | Compliance | License violation | Low | Medium | MIT `LICENSE`, `.reuse/dep5`, SPDX lines in most source files. REUSE compliance: see the [audit log](audit_log.md) | Monitored |
| RSK-011 | Portability | Platform-specific failures | Medium | Medium | CI cross-compiles `stm32f4`. No CI job boots eBoot in an emulator | Open |
| RSK-013 | Portability | A port is taken for a supported board | High | High | Most ports are only a memory map. [board-ops-status](../board-ops-status.md) records what each one implements; none has been run on hardware | Open |
| RSK-014 | Security | A board has no monotonic counter for anti-rollback | High | High | Only `stm32f4` has one. On other boards verification fails closed, and only a Debug build can opt out (`CMakeLists.txt`) | Open |

RSK-004, RSK-005, RSK-007 and RSK-012 (IPC replay, kernel crash, service manager
watchdog, scheduler deadlines) were risks of the operating system, not of the
bootloader. They were removed on 2026-12-28 and their IDs are not reused.

## Risk Assessment Method
- Likelihood: Low / Medium / High
- Impact: Low / Medium / High / Critical
- Status: Open / Monitored / Mitigated / Closed
