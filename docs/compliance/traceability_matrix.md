# Requirements Traceability Matrix — eboot

Each row links a requirement to the document that describes it, the code that
implements it and the CTest suites that exercise it. The matrix covers this
repository only and is not a full list of eBoot's requirements.

A listed suite runs on the host. It shows that the behaviour is tested, not
that the requirement is fully verified, and nothing here has been run on
hardware. Compliance with a standard was not assessed.

| Req ID | Requirement | Described in | Source | Tests |
|---|---|---|---|---|
| EBT-001 | Ed25519 signatures are verified as RFC 8032 specifies | `docs/secure_boot_chain.md` | `core/ed25519_verify.c`, `core/sha512.c` | `test_ed25519`, `test_ed25519_contract` |
| EBT-002 | Image header fields are checked against their bounds and the slot size | `docs/secure_boot_chain.md` | `core/image_verify.c`, `core/image_slot_bounds.c` | `test_image_verify`, `test_slot_size_bounds`, `test_jump_app_bounds` |
| EBT-003 | Boot refuses an image whose signature does not verify | `docs/secure_boot_chain.md` | `core/image_verify.c`, `core/secure_boot.c` | `test_boot_verify_failclosed`, `test_secure_boot_policy` |
| EBT-004 | An image whose security counter is below the device counter is refused | `docs/threat_model.md` | `core/rollback.c` | `test_rollback`, `test_jump_app` |
| EBT-005 | The install path verifies the signature before anti-rollback | `docs/adr/ADR-020-install-path-verifies-signature-before-anti-rollback.md` | `core/fw_update.c` | `test_fw_update`, `test_fw_update_sig` |
| EBT-006 | One of two slots is selected for boot, with fallback to the other | `docs/update-flow.md` | `core/slot_manager.c`, `core/boot_policy.c` | `test_slot_manager` |
| EBT-007 | The boot control block is stored twice with a CRC | `docs/memory-map.md` | `core/bootctl.c` | `test_bootctl` |
| EBT-008 | Recovery commands that read the log or change flash need authentication | `docs/adr/ADR-021-recovery-info-stays-unauthenticated.md` | `core/recovery.c` | `test_recovery` |
| EBT-009 | Firmware is received over UART as raw, XMODEM or YMODEM data | `docs/update-flow.md` | `core/fw_transport_uart.c` | `test_fw_transport` |
| EBT-010 | The HAL refuses a write to a declared bootloader region | `docs/threat_model.md` | `hal/hal_core.c`, `core/bootloader_protect.c` | `test_bootloader_protect` |
| EBT-011 | Stage-1 can be replaced through a signed-image entry point | `docs/adr/ADR-022-bootloader-replacement-entry-point.md` | `core/bootloader_replace.c`, `stage0/bootloader_replace.c` | `test_bootloader_replace` |
| EBT-012 | A key slot can be revoked in OTP | `docs/key_lifecycle.md` | `core/keystore.c` | `test_keystore`, `test_stm32f4_keystore_revoke` |
| EBT-013 | Boot and recovery events are recorded in the boot log | `docs/architecture.md` | `core/boot_log.c` | `test_boot_log` |

`tests/unit/test_traceability_matrix.py` checks that every file and suite
named above exists. The earlier `REQ-001` to `REQ-015` rows mostly described the
`eos` repository and were removed.
