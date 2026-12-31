# eBootloader Unit Tests
# All tests link against core libraries and run natively (no board ports needed).

# --- test_bootctl: Boot control block ---
add_executable(eboot_test_bootctl unit/test_bootctl.c)
target_link_libraries(eboot_test_bootctl PRIVATE eboot_core)
# Every unit suite registered below appends its ctest name here, so the
# Valgrind block at the bottom derives its list instead of repeating it.
set(EBLDR_UNIT_TESTS "")

add_test(NAME test_bootctl COMMAND eboot_test_bootctl)
list(APPEND EBLDR_UNIT_TESTS test_bootctl)

# --- test_crypto: SHA-256 against known vectors ---
add_executable(eboot_test_crypto unit/test_crypto.c)
target_link_libraries(eboot_test_crypto PRIVATE eboot_core)
add_test(NAME test_crypto COMMAND eboot_test_crypto)
list(APPEND EBLDR_UNIT_TESTS test_crypto)

# --- test_image_verify: Image header parse bounds ---
add_executable(eboot_test_image_verify unit/test_image_verify.c)
target_link_libraries(eboot_test_image_verify PRIVATE eboot_core)
add_test(NAME test_image_verify COMMAND eboot_test_image_verify)
list(APPEND EBLDR_UNIT_TESTS test_image_verify)

# --- test_image_abi: pins the .efw image header wire format against eFirmware ---
add_executable(eboot_test_image_abi unit/test_image_abi.c)
target_link_libraries(eboot_test_image_abi PRIVATE eboot_core)
add_test(NAME test_image_abi COMMAND eboot_test_image_abi)
list(APPEND EBLDR_UNIT_TESTS test_image_abi)

# --- test_secure_boot: Secure boot policy gates ---
add_executable(eboot_test_secure_boot unit/test_secure_boot.c)
target_link_libraries(eboot_test_secure_boot PRIVATE eboot_core)
add_test(NAME test_secure_boot COMMAND eboot_test_secure_boot)
list(APPEND EBLDR_UNIT_TESTS test_secure_boot)

# --- test_recovery: UART recovery write range ---
# eboot_stage1 links eboot_core PUBLIC, so naming eboot_core here too put it on
# the link line twice -- ahead of the target that needs it, which is the wrong
# order for a left-to-right archive scan, so CMake appended it again anyway and
# the linker reported the duplicate. The transitive dependency covers it.
add_executable(eboot_test_recovery unit/test_recovery.c)
target_link_libraries(eboot_test_recovery PRIVATE eboot_stage1)
add_test(NAME test_recovery COMMAND eboot_test_recovery)
list(APPEND EBLDR_UNIT_TESTS test_recovery)

# --- test_fw_transport: UART raw/XMODEM/YMODEM firmware transport ---
add_executable(eboot_test_fw_transport unit/test_fw_transport.c)
target_link_libraries(eboot_test_fw_transport PRIVATE eboot_core)
add_test(NAME test_fw_transport COMMAND eboot_test_fw_transport)
list(APPEND EBLDR_UNIT_TESTS test_fw_transport)

# --- test_fw_update_sig: install path must authenticate, not just hash ---
add_executable(eboot_test_fw_update_sig unit/test_fw_update_sig.c)
target_link_libraries(eboot_test_fw_update_sig PRIVATE eboot_core)
add_test(NAME test_fw_update_sig COMMAND eboot_test_fw_update_sig)
list(APPEND EBLDR_UNIT_TESTS test_fw_update_sig)

# --- test_fw_update: firmware update finalize / anti-rollback wiring ---
add_executable(eboot_test_fw_update unit/test_fw_update.c)
target_link_libraries(eboot_test_fw_update PRIVATE eboot_core)
add_test(NAME test_fw_update COMMAND eboot_test_fw_update)
list(APPEND EBLDR_UNIT_TESTS test_fw_update)

# --- test_jump_app: stage-1 jump uses the authenticated TLV counter ---
add_executable(eboot_test_jump_app unit/test_jump_app.c)
target_link_libraries(eboot_test_jump_app PRIVATE eboot_stage1)
add_test(NAME test_jump_app COMMAND eboot_test_jump_app)
list(APPEND EBLDR_UNIT_TESTS test_jump_app)

# --- test_slot_size_bounds: verify_slot() must reject image_size > slot capacity ---
add_executable(eboot_test_slot_size_bounds unit/test_slot_size_bounds.c)
target_link_libraries(eboot_test_slot_size_bounds PRIVATE eboot_core)
add_test(NAME test_slot_size_bounds COMMAND eboot_test_slot_size_bounds)
list(APPEND EBLDR_UNIT_TESTS test_slot_size_bounds)

add_executable(eboot_test_jump_app_bounds unit/test_jump_app_bounds.c)
target_link_libraries(eboot_test_jump_app_bounds PRIVATE eboot_stage1)
add_test(NAME test_jump_app_bounds COMMAND eboot_test_jump_app_bounds)
list(APPEND EBLDR_UNIT_TESTS test_jump_app_bounds)

# --- test_device_table: UEFI-style device table ---
add_executable(eboot_test_device_table unit/test_device_table.c)
target_link_libraries(eboot_test_device_table PRIVATE eboot_core)
add_test(NAME test_device_table COMMAND eboot_test_device_table)
list(APPEND EBLDR_UNIT_TESTS test_device_table)

# --- test_crc32_buf: CRC-32 shared by bootctl, device table, RTOS params ---
add_executable(eboot_test_crc32_buf unit/test_crc32_buf.c)
target_link_libraries(eboot_test_crc32_buf PRIVATE eboot_core)
add_test(NAME test_crc32_buf COMMAND eboot_test_crc32_buf)
list(APPEND EBLDR_UNIT_TESTS test_crc32_buf)

# --- test_device_table_large_ram: RAM sizes the 32-bit field cannot hold ---
add_executable(eboot_test_device_table_large_ram
    unit/test_device_table_large_ram.c
    ../boards/alpha/board_alpha.c
    ../boards/cortex_a55/board_cortex_a55.c
    ../boards/cortex_a76/board_cortex_a76.c
    ../boards/ia64/board_ia64.c
    ../boards/loongarch/board_loongarch.c
    ../boards/mips64/board_mips64.c
    ../boards/parisc/board_parisc.c
    ../boards/ppc64/board_ppc64.c
    ../boards/s390/board_s390.c
    ../boards/sparc64/board_sparc64.c)
target_link_libraries(eboot_test_device_table_large_ram PRIVATE eboot_core)
add_test(NAME test_device_table_large_ram COMMAND eboot_test_device_table_large_ram)
list(APPEND EBLDR_UNIT_TESTS test_device_table_large_ram)

# --- test_runtime_svc: Runtime variable store ---
add_executable(eboot_test_runtime_svc unit/test_runtime_svc.c)
target_link_libraries(eboot_test_runtime_svc PRIVATE eboot_core)
add_test(NAME test_runtime_svc COMMAND eboot_test_runtime_svc)
list(APPEND EBLDR_UNIT_TESTS test_runtime_svc)

# --- test_board_config: Declarative hardware config ---
add_executable(eboot_test_board_config unit/test_board_config.c)
target_link_libraries(eboot_test_board_config PRIVATE eboot_core)
add_test(NAME test_board_config COMMAND eboot_test_board_config)
list(APPEND EBLDR_UNIT_TESTS test_board_config)

# --- test_multicore: Multicore boot management ---
add_executable(eboot_test_multicore unit/test_multicore.c)
target_link_libraries(eboot_test_multicore PRIVATE eboot_core)
add_test(NAME test_multicore COMMAND eboot_test_multicore)
list(APPEND EBLDR_UNIT_TESTS test_multicore)

# --- test_qemu_arm64_timer: Generic timer conversion ---
add_executable(eboot_test_qemu_arm64_timer unit/test_qemu_arm64_timer.c)
target_include_directories(eboot_test_qemu_arm64_timer PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../boards/qemu_arm64
)
add_test(NAME test_qemu_arm64_timer COMMAND eboot_test_qemu_arm64_timer)
list(APPEND EBLDR_UNIT_TESTS test_qemu_arm64_timer)

# --- test_board_registry: Runtime board selection ---
add_executable(eboot_test_board_registry unit/test_board_registry.c)
target_link_libraries(eboot_test_board_registry PRIVATE eboot_core)
add_test(NAME test_board_registry COMMAND eboot_test_board_registry)
list(APPEND EBLDR_UNIT_TESTS test_board_registry)

# --- test_board_registry_limits: full table, detect() fallback, the macro ---
# Compiles hal/board_registry.c into the test, which needs its counter. The
# archive's copy is then never pulled in.
add_executable(eboot_test_board_registry_limits unit/test_board_registry_limits.c)
target_link_libraries(eboot_test_board_registry_limits PRIVATE eboot_core)
add_test(NAME test_board_registry_limits COMMAND eboot_test_board_registry_limits)
list(APPEND EBLDR_UNIT_TESTS test_board_registry_limits)

# --- test_slot_manager: Firmware slot management ---
add_executable(eboot_test_slot_manager unit/test_slot_manager.c)
target_link_libraries(eboot_test_slot_manager PRIVATE eboot_core)
add_test(NAME test_slot_manager COMMAND eboot_test_slot_manager)
list(APPEND EBLDR_UNIT_TESTS test_slot_manager)

# --- test_boot_log: Boot log subsystem ---
add_executable(eboot_test_boot_log unit/test_boot_log.c)
target_link_libraries(eboot_test_boot_log PRIVATE eboot_core)
add_test(NAME test_boot_log COMMAND eboot_test_boot_log)
list(APPEND EBLDR_UNIT_TESTS test_boot_log)

# --- test_ed25519: Ed25519 signature verification ---
add_executable(eboot_test_ed25519 unit/test_ed25519.c)
target_link_libraries(eboot_test_ed25519 PRIVATE eboot_core)
add_test(NAME test_ed25519 COMMAND eboot_test_ed25519)
list(APPEND EBLDR_UNIT_TESTS test_ed25519)

# --- test_ed25519_contract: the corpus shared byte-for-byte with eos ---
# tests/vectors/ed25519_contract_vectors.h is committed, not generated at
# build time. What the TCB's signature verifier was tested against belongs in
# the repository and in the release artifact: from a tag you should be able to
# see which 76 vectors ran. Generating it also made Python 3 a hard
# configure-time dependency of an otherwise pure-C test suite, which cost
# minimal cross-build images the ability to configure at all.
#
# The reason it was generated -- that two repos would hold the same file and
# have to keep it in step by hand -- is answered by the digest pinned in
# test_ed25519_contract.c instead: neither copy can change without failing.
# tools/gen_ed25519_contract_vectors.py stays as the way the file is
# reproduced and reviewed.
add_executable(eboot_test_ed25519_contract unit/test_ed25519_contract.c)
target_link_libraries(eboot_test_ed25519_contract PRIVATE eboot_core)
target_include_directories(eboot_test_ed25519_contract PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME test_ed25519_contract COMMAND eboot_test_ed25519_contract)
list(APPEND EBLDR_UNIT_TESTS test_ed25519_contract)

# --- test_keystore: Key management ---
add_executable(eboot_test_keystore unit/test_keystore.c)
target_link_libraries(eboot_test_keystore PRIVATE eboot_core)
add_test(NAME test_keystore COMMAND eboot_test_keystore)
list(APPEND EBLDR_UNIT_TESTS test_keystore)

# --- test_secure_boot_policy: debug-lock policy enforcement ---
add_executable(eboot_test_secure_boot_policy unit/test_secure_boot_policy.c)
target_link_libraries(eboot_test_secure_boot_policy PRIVATE eboot_core)
add_test(NAME test_secure_boot_policy COMMAND eboot_test_secure_boot_policy)
list(APPEND EBLDR_UNIT_TESTS test_secure_boot_policy)

# --- test_rollback: Anti-rollback security counter ---
add_executable(eboot_test_rollback unit/test_rollback.c)
target_link_libraries(eboot_test_rollback PRIVATE eboot_core)
add_test(NAME test_rollback COMMAND eboot_test_rollback)
list(APPEND EBLDR_UNIT_TESTS test_rollback)

# --- test_stage1_rollback_floor: stage-1 boots the slot that is not below the floor ---
add_executable(eboot_test_stage1_rollback_floor unit/test_stage1_rollback_floor.c)
target_link_libraries(eboot_test_stage1_rollback_floor PRIVATE eboot_stage1)
add_test(NAME test_stage1_rollback_floor COMMAND eboot_test_stage1_rollback_floor)
list(APPEND EBLDR_UNIT_TESTS test_stage1_rollback_floor)

# --- test_tlv_auth: TLV area must be bound to the signed header ---
add_executable(eboot_test_tlv_auth unit/test_tlv_auth.c)
target_link_libraries(eboot_test_tlv_auth PRIVATE eboot_core)
add_test(NAME test_tlv_auth COMMAND eboot_test_tlv_auth)
list(APPEND EBLDR_UNIT_TESTS test_tlv_auth)

# --- test_storage: Unified storage abstraction ---
add_executable(eboot_test_storage unit/test_storage.c)
target_link_libraries(eboot_test_storage PRIVATE eboot_core)
add_test(NAME test_storage COMMAND eboot_test_storage)
list(APPEND EBLDR_UNIT_TESTS test_storage)

# --- test_storage_dump: eos_storage_dump() type-name bounds ---
# The body of eos_storage_dump() is inside #ifdef EBOOT_ENABLE_PRINTF, which
# eboot_core is not built with, so in test_storage above the function is
# `(void)dev;` and calling it proves nothing -- measured: with the bounds
# check reverted, test_storage still reported 7/7 passed. This target
# #includes core/storage.c (one translation unit, as test_x86_flash_range
# does with its board file) and defines EBOOT_ENABLE_PRINTF, so the printing
# path is compiled and its output can be asserted. It deliberately does not
# link eboot_core, which carries its own copy of storage.c.
add_executable(eboot_test_storage_dump unit/test_storage_dump.c)
target_compile_definitions(eboot_test_storage_dump PRIVATE EBOOT_ENABLE_PRINTF)
target_include_directories(eboot_test_storage_dump PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
)
add_test(NAME test_storage_dump COMMAND eboot_test_storage_dump)
list(APPEND EBLDR_UNIT_TESTS test_storage_dump)

# --- test_dump_labels: clock, DRAM and BMC dump label bounds ---
# Built the same way as test_storage_dump, and for the same reason.
add_executable(eboot_test_dump_labels unit/test_dump_labels.c)
target_compile_definitions(eboot_test_dump_labels PRIVATE EBOOT_ENABLE_PRINTF)
target_include_directories(eboot_test_dump_labels PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
)
add_test(NAME test_dump_labels COMMAND eboot_test_dump_labels)
list(APPEND EBLDR_UNIT_TESTS test_dump_labels)

# --- test_sifive_u_baud: UART divisor from PCLK ---
add_executable(eboot_test_sifive_u_baud unit/test_sifive_u_baud.c)
target_include_directories(eboot_test_sifive_u_baud PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../boards/sifive_u
)
target_link_libraries(eboot_test_sifive_u_baud PRIVATE eboot_core)
add_test(NAME test_sifive_u_baud COMMAND eboot_test_sifive_u_baud)
list(APPEND EBLDR_UNIT_TESTS test_sifive_u_baud)

# --- test_ecc: ECC memory range validation ---
add_executable(eboot_test_ecc unit/test_ecc.c)
target_link_libraries(eboot_test_ecc PRIVATE eboot_core)
add_test(NAME test_ecc COMMAND eboot_test_ecc)
list(APPEND EBLDR_UNIT_TESTS test_ecc)


# --- test_fw_decrypt: Streaming AES-256-GCM firmware decryption ---
# Anchored here rather than after test_keystore: #82 inserts its own
# triple at that anchor, and whichever of the two landed second would have
# conflicted for no reason other than where the block was placed.
add_executable(eboot_test_fw_decrypt unit/test_fw_decrypt.c)
target_link_libraries(eboot_test_fw_decrypt PRIVATE eboot_core)
add_test(NAME test_fw_decrypt COMMAND eboot_test_fw_decrypt)
list(APPEND EBLDR_UNIT_TESTS test_fw_decrypt)

# --- test_boot_verify_failclosed: signed-image verification negatives ---
add_executable(eboot_test_boot_verify_failclosed unit/test_boot_verify_failclosed.c)
target_link_libraries(eboot_test_boot_verify_failclosed PRIVATE eboot_core)
add_test(NAME test_boot_verify_failclosed COMMAND eboot_test_boot_verify_failclosed)
list(APPEND EBLDR_UNIT_TESTS test_boot_verify_failclosed)

# --- test_rtos_boot_refusal: eos_rtos_boot() refuses before it tears anything down ---
add_executable(eboot_test_rtos_boot_refusal unit/test_rtos_boot_refusal.c)
target_link_libraries(eboot_test_rtos_boot_refusal PRIVATE eboot_core)
add_test(NAME test_rtos_boot_refusal COMMAND eboot_test_rtos_boot_refusal)
list(APPEND EBLDR_UNIT_TESTS test_rtos_boot_refusal)

# --- test_fdt_loader: device tree parsing against malformed blobs ---
# core/fdt_loader.c was in no source list, so it had never been compiled.
add_executable(eboot_test_fdt_loader unit/test_fdt_loader.c)
target_link_libraries(eboot_test_fdt_loader PRIVATE eboot_core)
add_test(NAME test_fdt_loader COMMAND eboot_test_fdt_loader)
list(APPEND EBLDR_UNIT_TESTS test_fdt_loader)

# --- test_eos_sign_boot_path: the tool's real output through the real parser ---
add_executable(eboot_test_eos_sign_boot_path unit/test_eos_sign_boot_path.c)
target_link_libraries(eboot_test_eos_sign_boot_path PRIVATE eboot_core)
target_include_directories(eboot_test_eos_sign_boot_path PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME test_eos_sign_boot_path COMMAND eboot_test_eos_sign_boot_path)
list(APPEND EBLDR_UNIT_TESTS test_eos_sign_boot_path)

# --- test_keystore_production: core/keystore.c with EBLDR_PRODUCTION_KEY ---
# eboot_core carries the development-key keystore, so this suite compiles
# core/keystore.c itself, with the definition a Release board build gets and
# a fixture key generated the same way (cmake/ProductionKey.cmake). It still
# links eboot_core for eos_crypto_hash(): the suite's own keystore.o already
# defines every keystore symbol, so the archive's copy is never pulled in and
# the object under test is the one compiled here. The key is RFC 8032
# section 7.1 TEST 2's public key.
ebldr_write_production_key_source(
    "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/test_production_key.c")
add_executable(eboot_test_keystore_production
    unit/test_keystore_production.c
    ../core/keystore.c
    ${CMAKE_CURRENT_BINARY_DIR}/generated/test_production_key.c)
target_compile_definitions(eboot_test_keystore_production PRIVATE EBLDR_PRODUCTION_KEY=1)
target_link_libraries(eboot_test_keystore_production PRIVATE eboot_core)
add_test(NAME test_keystore_production COMMAND eboot_test_keystore_production)
list(APPEND EBLDR_UNIT_TESTS test_keystore_production)

# --- test_stage0_boot_log: stage-0 opens the boot log and hands the head on ---
# stage0/ is otherwise only built by a cross build. These three files have no
# architecture-specific code, so the suite compiles them for the host; jump()
# and the recovery UART are simulated by the board ops in the test.
add_executable(eboot_test_stage0_boot_log
    unit/test_stage0_boot_log.c
    ../stage0/jump_stage1.c
    ../stage0/bootloader_replace.c
    ../stage0/recovery_entry.c
    ../stage0/watchdog.c)
target_link_libraries(eboot_test_stage0_boot_log PRIVATE eboot_core)
add_test(NAME test_stage0_boot_log COMMAND eboot_test_stage0_boot_log)
list(APPEND EBLDR_UNIT_TESTS test_stage0_boot_log)

# --- test_watchdog_rollback: a hung image rolls back instead of entering recovery ---
# Compiles stage-0's recovery trigger check for the host (stage0/ is otherwise
# built only by a cross build) and runs it ahead of the stage-1 boot policy.
add_executable(eboot_test_watchdog_rollback
    unit/test_watchdog_rollback.c
    ../stage0/recovery_entry.c)
target_link_libraries(eboot_test_watchdog_rollback PRIVATE eboot_core)
add_test(NAME test_watchdog_rollback COMMAND eboot_test_watchdog_rollback)
list(APPEND EBLDR_UNIT_TESTS test_watchdog_rollback)

# --- test_stm32f4_flash_layout: erase covers its range, regions own their sectors ---
# board_stm32f4.c is cross-only, but its sector range helper and memory map
# live in board_stm32f4.h as plain C.
add_executable(eboot_test_stm32f4_flash_layout unit/test_stm32f4_flash_layout.c)
target_include_directories(eboot_test_stm32f4_flash_layout PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../boards/stm32f4
)
target_link_libraries(eboot_test_stm32f4_flash_layout PRIVATE eboot_core)
add_test(NAME test_stm32f4_flash_layout COMMAND eboot_test_stm32f4_flash_layout)
list(APPEND EBLDR_UNIT_TESTS test_stm32f4_flash_layout)

# --- test_stm32f4_otp_counter: OTP-backed monotonic counter on STM32F4 ---
# board_stm32f4.c is cross-only, but compiled here on host with the OTP
# window and the flash registers redirected at RAM buffers (see the test
# file), so the real burn path runs without hardware. The flash ops are
# not exercised: they address real flash, and the host has none.
add_executable(eboot_test_stm32f4_otp_counter
    unit/test_stm32f4_otp_counter.c
    ../boards/stm32f4/board_stm32f4.c)
target_compile_definitions(eboot_test_stm32f4_otp_counter PRIVATE
    EBLDR_TEST_OTP_WINDOW EBLDR_TEST_FLASH_REGS)
target_include_directories(eboot_test_stm32f4_otp_counter PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../boards/stm32f4
)
target_link_libraries(eboot_test_stm32f4_otp_counter PRIVATE eboot_core)
add_test(NAME test_stm32f4_otp_counter COMMAND eboot_test_stm32f4_otp_counter)
list(APPEND EBLDR_UNIT_TESTS test_stm32f4_otp_counter)

# --- test_x86_flash_range: the x86 flash bounds check and its memory map ---
# The test #includes boards/x86/board_x86.c: x86_flash_in_range() is
# file-static, and the accept side of the predicate -- where #196 lived -- is
# not reachable through the ops table, because an accepted address makes the
# driver dereference memory-mapped NOR flash the host does not have. The board
# file is not listed as a source here for the same reason: including it gives
# one translation unit, where compiling it as a second would duplicate
# board_x86_get_ops().
add_executable(eboot_test_x86_flash_range unit/test_x86_flash_range.c)
target_include_directories(eboot_test_x86_flash_range PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../boards/x86
)
target_link_libraries(eboot_test_x86_flash_range PRIVATE eboot_core)
add_test(NAME test_x86_flash_range COMMAND eboot_test_x86_flash_range)
list(APPEND EBLDR_UNIT_TESTS test_x86_flash_range)

# --- test_x86_uart_send_bounded: the THR-empty wait must terminate ---
# Built with EBLDR_TEST_PORT_IO, which swaps board_x86_64_efi.c's inb/outb
# for hooks the test supplies. That is the only way to reach the condition
# the unbounded THR wait hung on -- an inb() that never reports THR-empty --
# because the real inb() is a privileged instruction that faults in user
# space. Every port access in the file goes through those two accessors. The
# board file is #included rather than listed as a source, as with
# test_x86_flash_range, so there is one translation unit and one
# board_x86_64_efi_get_ops(). A hang shows up as a ctest timeout.
add_executable(eboot_test_x86_uart_send_bounded unit/test_x86_uart_send_bounded.c)
target_compile_definitions(eboot_test_x86_uart_send_bounded PRIVATE
    EBLDR_TEST_PORT_IO)
target_include_directories(eboot_test_x86_uart_send_bounded PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../boards/x86_64_efi
)
target_link_libraries(eboot_test_x86_uart_send_bounded PRIVATE eboot_core)
add_test(NAME test_x86_uart_send_bounded COMMAND eboot_test_x86_uart_send_bounded)
set_tests_properties(test_x86_uart_send_bounded PROPERTIES TIMEOUT 30)
list(APPEND EBLDR_UNIT_TESTS test_x86_uart_send_bounded)

# --- test_stage0_libc_min: the memcpy/memset stage-0 links ---
# stage0/libc_min.c is #included under other names, so the shipping source
# is what runs and the host C library is still there to compare against.
# No eboot_core: the file under test has no dependency to link.
add_executable(eboot_test_stage0_libc_min unit/test_stage0_libc_min.c)
add_test(NAME test_stage0_libc_min COMMAND eboot_test_stage0_libc_min)
list(APPEND EBLDR_UNIT_TESTS test_stage0_libc_min)

# --- test_bootloader_protect: HAL allow-list + core policy ---
add_executable(eboot_test_bootloader_protect unit/test_bootloader_protect.c)
target_link_libraries(eboot_test_bootloader_protect PRIVATE eboot_core)
add_test(NAME test_bootloader_protect COMMAND eboot_test_bootloader_protect)
list(APPEND EBLDR_UNIT_TESTS test_bootloader_protect)

# --- test_bootloader_replace: privileged in-band stage-1 replacement ---
# The request side verifies the staged image (structure, target, SHA-256
# integrity, Ed25519 signature, anti-rollback counter) and writes the
# PENDING intent record; the stage-0 executor re-verifies, lifts WRP,
# copies the staged payload through the token-gated privileged HAL
# entries, verifies the written bytes, re-applies WRP, and clears the
# record. Same host harness as test_stage0_boot_log (jump/recovery are
# simulated by the board ops), with a mock STM32F4 board so the committed
# signed fixtures verify against the keystore's development anchor.
add_executable(eboot_test_bootloader_replace
    unit/test_bootloader_replace.c
    ../stage0/bootloader_replace.c
    ../stage0/jump_stage1.c
    ../stage0/recovery_entry.c
    ../stage0/watchdog.c)
target_include_directories(eboot_test_bootloader_replace PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../stage0
)
target_link_libraries(eboot_test_bootloader_replace PRIVATE eboot_core)
add_test(NAME test_bootloader_replace COMMAND eboot_test_bootloader_replace)
list(APPEND EBLDR_UNIT_TESTS test_bootloader_replace)

# --- test_stm32f4_debug_lock: RDP option-byte debug lock on STM32F4 ---
# Same host-redirect harness as the OTP counter test: board_stm32f4.c is
# compiled on host with the OTP window and the flash registers at RAM
# buffers, so the real RDP program path (unlock, write OPTCR, launch
# with OPTSTRT, read the RDP field back) runs without hardware. The
# lock programs RDP level 1 (0x00) -- never level 2 (0xCC), which is
# irreversible -- and is idempotent once locked (#184).
add_executable(eboot_test_stm32f4_debug_lock
    unit/test_stm32f4_debug_lock.c
    ../boards/stm32f4/board_stm32f4.c)
target_compile_definitions(eboot_test_stm32f4_debug_lock PRIVATE
    EBLDR_TEST_OTP_WINDOW EBLDR_TEST_FLASH_REGS)
target_include_directories(eboot_test_stm32f4_debug_lock PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../boards/stm32f4
)
target_link_libraries(eboot_test_stm32f4_debug_lock PRIVATE eboot_core)
add_test(NAME test_stm32f4_debug_lock COMMAND eboot_test_stm32f4_debug_lock)
list(APPEND EBLDR_UNIT_TESTS test_stm32f4_debug_lock)

# --- test_stm32f4_bootloader_protect: WRP option-byte bootloader protection on STM32F4 ---
# Same host-redirect harness as the debug-lock test: board_stm32f4.c is
# compiled on host with the OTP window and the flash registers at RAM
# buffers, so the real WRP program path (unlock, write OPTCR, launch
# with OPTSTRT, read the nWRP field back) runs without hardware. The
# protect call clears the nWRP bits for sectors 0-3 (stage-0 + stage-1)
# and no others, preserves the RDP level, and is idempotent once
# protected (#190).
add_executable(eboot_test_stm32f4_bootloader_protect
    unit/test_stm32f4_bootloader_protect.c
    ../boards/stm32f4/board_stm32f4.c)
target_compile_definitions(eboot_test_stm32f4_bootloader_protect PRIVATE
    EBLDR_TEST_OTP_WINDOW EBLDR_TEST_FLASH_REGS)
target_include_directories(eboot_test_stm32f4_bootloader_protect PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../boards/stm32f4
)
target_link_libraries(eboot_test_stm32f4_bootloader_protect PRIVATE eboot_core)
add_test(NAME test_stm32f4_bootloader_protect COMMAND eboot_test_stm32f4_bootloader_protect)
list(APPEND EBLDR_UNIT_TESTS test_stm32f4_bootloader_protect)

# --- test_stm32f4_bootloader_replace: WRP unprotect + ops wiring on STM32F4 ---
# Same host-redirect harness as the protect test: board_stm32f4.c is
# compiled on host with the OTP window and the flash registers at RAM
# buffers, so the real WRP unprotect path (unlock, write OPTCR, launch
# with OPTSTRT, read the nWRP field back) runs without hardware. The
# unprotect call sets the nWRP bits for sectors 0-3 and no others,
# preserves the RDP level, is idempotent, and fails closed at RDP
# level 2 (ADR-022).
add_executable(eboot_test_stm32f4_bootloader_replace
    unit/test_stm32f4_bootloader_replace.c
    ../boards/stm32f4/board_stm32f4.c)
target_compile_definitions(eboot_test_stm32f4_bootloader_replace PRIVATE
    EBLDR_TEST_OTP_WINDOW EBLDR_TEST_FLASH_REGS)
target_include_directories(eboot_test_stm32f4_bootloader_replace PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../boards/stm32f4
)
target_link_libraries(eboot_test_stm32f4_bootloader_replace PRIVATE eboot_core)
add_test(NAME test_stm32f4_bootloader_replace COMMAND eboot_test_stm32f4_bootloader_replace)
list(APPEND EBLDR_UNIT_TESTS test_stm32f4_bootloader_replace)

# --- test_stm32f4_keystore_revoke: key revocation through the STM32F4 OTP ops ---
# Same host-redirect harness as the OTP counter test: board_stm32f4.c is
# compiled on host with the OTP window and the flash registers at RAM
# buffers, so eos_keystore_revoke_slot() persists through the real
# stm32f4_otp_write() -- whose refusal of set-bit writes is the defect
# (#183). Revocation is clear-to-revoke: a burned bit revokes the slot and
# the erased byte (0xFF) revokes nothing.
add_executable(eboot_test_stm32f4_keystore_revoke
    unit/test_stm32f4_keystore_revoke.c
    ../boards/stm32f4/board_stm32f4.c)
target_compile_definitions(eboot_test_stm32f4_keystore_revoke PRIVATE
    EBLDR_TEST_OTP_WINDOW EBLDR_TEST_FLASH_REGS)
target_include_directories(eboot_test_stm32f4_keystore_revoke PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../boards/stm32f4
)
target_link_libraries(eboot_test_stm32f4_keystore_revoke PRIVATE eboot_core)
add_test(NAME test_stm32f4_keystore_revoke COMMAND eboot_test_stm32f4_keystore_revoke)
list(APPEND EBLDR_UNIT_TESTS test_stm32f4_keystore_revoke)

# --- Valgrind test targets ---
#
# The list is derived from the suites registered above, not written out again.
# Hand-maintained, it drifted: it had 17 of the 21 registered tests, missing
# test_ecc, test_rollback, test_secure_boot and test_storage -- and nothing
# failed when a name was forgotten, because a missing entry is simply a test
# that never gets a memory-safety run.
#
# EBLDR_UNIT_TESTS is appended by each add_test() above, so a suite added
# without touching this block still gets a Valgrind target.
find_program(VALGRIND valgrind)
if(VALGRIND)
    set(VALGRIND_OPTS --leak-check=full --error-exitcode=1 --quiet)
    foreach(TEST_NAME ${EBLDR_UNIT_TESTS})
        add_test(
            NAME valgrind_${TEST_NAME}
            COMMAND ${VALGRIND} ${VALGRIND_OPTS} $<TARGET_FILE:eboot_${TEST_NAME}>
        )
        set_tests_properties(valgrind_${TEST_NAME} PROPERTIES LABELS "valgrind")
    endforeach()
endif()

# --- Fuzz targets ---
if(EBLDR_BUILD_FUZZ)
    add_subdirectory(fuzz)
endif()

# --- Target namespace guard ---
#
# ebuild composes eos and eBoot into one CMake project (add_subdirectory), and
# CMake requires target names to be globally unique. test_crypto and
# test_multicore existed in both, so the integration build — the only build that
# checks the two repositories work together — was the one build that could not
# configure:
#
#   add_executable cannot create target "test_crypto" because another target
#   with the same name already exists.
#
# Each repo built fine alone, which is why it went unnoticed. Prefixing is what
# keeps them apart; this rejects a new target that forgets to, at configure time
# and in this repo, rather than as a confusing collision in a different one.
get_property(_eboot_test_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_t IN LISTS _eboot_test_targets)
    if(NOT _t MATCHES "^eboot_")
        message(FATAL_ERROR
            "Test target '${_t}' is not namespaced. Name it 'eboot_${_t}' so it "
            "cannot collide with a target of the same name in eos when ebuild "
            "builds both together. The add_test(NAME ...) label can stay as it is.")
    endif()
endforeach()

# --- printf format guard ---
#
# A format warning in a unit-test program is an error: test_boot_log once
# printed "11/<garbage> tests passed" behind a warning nobody acted on.
# Applies to the unit-test programs in this directory (and the sources they
# compile directly); the libraries, firmware and tests/fuzz are unchanged.
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    foreach(_t IN LISTS _eboot_test_targets)
        get_target_property(_type ${_t} TYPE)
        if(_type STREQUAL "EXECUTABLE")
            target_compile_options(${_t} PRIVATE -Werror=format)
        endif()
    endforeach()
endif()
