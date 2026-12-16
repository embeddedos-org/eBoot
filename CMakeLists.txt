cmake_minimum_required(VERSION 3.15)
project(eBootloader
    VERSION 3.0.2
    LANGUAGES C
    DESCRIPTION "Multi-platform modular bootloader with RTOS support"
)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()

# ====================================================================
# Options
# ====================================================================
set(EBLDR_BOARD "none" CACHE STRING
    "Target board to build (requires cross-compiler). Options: \
stm32f4 | stm32h7 | nrf52 | rpi4 | riscv64_virt | esp32 | x86_64_efi | \
imx8m | am64x | samd51 | sifive_u | cortex_r5 | none")

option(EBLDR_BUILD_TESTS "Build unit tests (native only)" OFF)
option(EBLDR_VERIFY_STAGE1 "Verify Stage-1 hash before jump" ON)
option(EBLDR_HARDENING "Enable compiler hardening flags" ON)
option(EBLDR_SANITIZE "Enable ASAN/UBSAN for host builds" OFF)
option(EBLDR_BUILD_FUZZ "Build libFuzzer fuzz targets" OFF)
set(EBLDR_PRODUCTION_KEY "" CACHE STRING
    "Ed25519 public key, 64 hex characters, compiled in as the trust anchor for \
a board without OTP. A Release build of a real board refuses to configure without it.")
option(EBLDR_ALLOW_DEV_KEY
    "Let a Release build of a real board fall back to the RFC 8032 test key \
(bring-up and CI cross-compiles only; never a device)" OFF)
option(EBLDR_ALLOW_NO_ROLLBACK_COUNTER
    "Let a build boot and install images with no monotonic counter, i.e. \
with anti-rollback disabled (bring-up and host/sim builds only; never a \
device)" OFF)

set(EBLDR_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include)

# ====================================================================
# Trust anchor for boards without OTP
# ====================================================================
# core/keystore.c falls back to a compiled-in public key when the board has
# no OTP -- which today is every board under boards/ except stm32f4, the
# only port that implements otp_read. Without a production key that
# fallback is the RFC 8032 test key, whose secret is published, and an
# artifact built that way accepts anyone's firmware. So a Release build
# of a real board refuses to configure until it is given a key, or told
# in so many words that it is not a release.
include(cmake/ProductionKey.cmake)
#
# What counts as a release. The gate used to match the literal string
# "Release" and nothing else, so MinSizeRel -- the ordinary build type for a
# bootloader -- RelWithDebInfo, "release", "RELEASE" and an unset build type
# all configured a real board around it. Only Debug is not release-shaped:
# every other value is optimised, an unset value on a cross build still gets
# -Os from this file, and a multi-config generator has no build type at all at
# configure time. So the gate asks "is this Debug?" and refuses everything
# else, rather than asking "is this spelled Release?".
string(TOUPPER "${CMAKE_BUILD_TYPE}" _ebldr_build_type)
# What counts as a debug build for the EBLDR_DEBUG_BUILD guards
# (stage0/hw_init_minimal.c, core/debug_lock.c,
# core/bootloader_protect.c): a Debug build of a real board. Scoped to
# cross-compiled board builds on purpose: the unit tests link eboot_core
# and pin apply() calling the HAL, so the macro must never leak into a
# test build -- and test builds are board "none" by construction (tests
# only build when NOT cross-compiling). Without this, the guards are
# dead in-tree and a Debug build would program WRP and lock the debug
# interface, both persistent device state.
if(_ebldr_build_type STREQUAL "DEBUG" AND NOT EBLDR_BOARD STREQUAL "none"
   AND CMAKE_CROSSCOMPILING)
    add_compile_definitions(EBLDR_DEBUG_BUILD)
endif()
if(NOT EBLDR_PRODUCTION_KEY STREQUAL "")
    ebldr_write_production_key_source("${EBLDR_PRODUCTION_KEY}"
        "${CMAKE_BINARY_DIR}/generated/production_key.c")
    set(EBLDR_PRODUCTION_KEY_SOURCE "${CMAKE_BINARY_DIR}/generated/production_key.c")
    message(STATUS "  Trust anchor: production key from EBLDR_PRODUCTION_KEY")
elseif(NOT EBLDR_BOARD STREQUAL "none" AND NOT EBLDR_ALLOW_DEV_KEY
       AND NOT _ebldr_build_type STREQUAL "DEBUG")
    if(CMAKE_BUILD_TYPE STREQUAL "")
        set(_ebldr_build_desc "build with no CMAKE_BUILD_TYPE")
    else()
        set(_ebldr_build_desc "${CMAKE_BUILD_TYPE} build")
    endif()
    message(FATAL_ERROR
        "EBLDR_PRODUCTION_KEY is not set: a ${_ebldr_build_desc} of board "
        "'${EBLDR_BOARD}' would compile in the RFC 8032 test key as its trust "
        "anchor, and anyone can sign for that key. Only a Debug build is exempt. "
        "Pass -DEBLDR_PRODUCTION_KEY=<64 hex characters> (the raw Ed25519 public "
        "key), or, for a bring-up or CI build that will never reach a device, "
        "-DEBLDR_ALLOW_DEV_KEY=ON.")
else()
    message(STATUS "  Trust anchor: RFC 8032 test key (development only; see core/keystore.c)")
endif()

# ====================================================================
# Anti-rollback without a monotonic counter
# ====================================================================
# eos_rollback_verify() fails closed when the board has no monotonic
# counter — which today is every board under boards/ except stm32f4, the
# only port that implements monotonic_read. The permissive behaviour
# survives only as an explicit opt-in for builds with no counter by
# design (host tests, sim, bring-up), and a release-shaped build of a real
# board cannot select it:
# such a build would ship a bootloader that boots any signed image,
# however old. The gate reuses the production-key gate's definition of
# release-shaped: only Debug is exempt.
if(EBLDR_ALLOW_NO_ROLLBACK_COUNTER AND NOT EBLDR_BOARD STREQUAL "none"
   AND NOT _ebldr_build_type STREQUAL "DEBUG")
    if(CMAKE_BUILD_TYPE STREQUAL "")
        set(_ebldr_build_desc "build with no CMAKE_BUILD_TYPE")
    else()
        set(_ebldr_build_desc "${CMAKE_BUILD_TYPE} build")
    endif()
    message(FATAL_ERROR
        "EBLDR_ALLOW_NO_ROLLBACK_COUNTER=ON: a ${_ebldr_build_desc} of board "
        "'${EBLDR_BOARD}' would boot and install any signed image with "
        "anti-rollback disabled. Only a Debug build is exempt. Build it as "
        "Debug for bring-up, or use a board with a monotonic counter.")
endif()
if(EBLDR_ALLOW_NO_ROLLBACK_COUNTER)
    add_compile_definitions(EBLDR_ALLOW_NO_ROLLBACK_COUNTER)
endif()

# ====================================================================
# Compiler flags
# ====================================================================
if(CMAKE_CROSSCOMPILING)
    add_compile_options(-Wall -Wextra -Os -ffunction-sections -fdata-sections -fno-common)
    add_link_options(-Wl,--gc-sections)
elseif(MSVC)
    add_compile_options(/W3)
elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra)
endif()

# Security hardening flags
if(EBLDR_HARDENING AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-fstack-protector-strong -D_FORTIFY_SOURCE=2)
endif()

# Sanitizer flags for host builds
if(EBLDR_SANITIZE AND NOT CMAKE_CROSSCOMPILING AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

# Security compile definitions
if(EBLDR_VERIFY_STAGE1)
    add_compile_definitions(EBLDR_VERIFY_STAGE1)
endif()

# Signature verification and recovery authentication have no build-time
# switch. EBLDR_REQUIRE_SIGNATURES and EBLDR_RECOVERY_AUTH used to be offered
# as options, but no source file read the definitions they produced, so a
# build with either OFF was byte-for-byte the build with it ON. A script that
# still passes one as OFF is asking for something this bootloader does not
# do; say so instead of configuring as if it had been granted.
foreach(_dead_switch EBLDR_REQUIRE_SIGNATURES EBLDR_RECOVERY_AUTH)
    if(DEFINED ${_dead_switch} AND NOT ${_dead_switch})
        message(FATAL_ERROR
            "${_dead_switch}=OFF: there is no build that skips signature "
            "verification or recovery authentication. The option was never "
            "read by any source file and has been removed; drop the flag.")
    endif()
endforeach()

# ====================================================================
# Core Libraries — platform-agnostic, always built
# ====================================================================
# These contain zero architecture-specific code (no inline asm,
# no memory-mapped I/O). They compile on any host: Windows, Linux, Mac.

# ---- HAL dispatch + board registry ----
add_library(eboot_hal STATIC
    hal/hal_core.c
    hal/board_registry.c
)
target_include_directories(eboot_hal PUBLIC ${EBLDR_INCLUDE_DIR})

# ---- Core boot logic ----
add_library(eboot_core STATIC
    core/bootctl.c
    core/boot_log.c
    core/image_verify.c
    core/slot_manager.c
    core/boot_policy.c
    core/recovery.c
    core/fw_services.c
    core/fw_update.c
    core/fw_transport_uart.c
    core/rtos_boot.c
    core/rtos_params.c
    core/boot_menu.c
    core/device_table.c
    core/runtime_services.c
    core/crypto_boot.c
    core/multicore.c
    core/board_config.c
    core/dram_init.c
    core/pci_enum.c
    core/storage.c
    core/power_init.c
    core/clock_init.c
    core/mpu_boot.c
    core/ecc_scrub.c
    core/bmc_handoff.c
    core/os_adapter.c
    core/ed25519_verify.c
    core/sha512.c
    core/secure_boot.c
    core/fdt_loader.c
    core/rollback.c
    core/keystore.c
    core/debug_lock.c
    core/bootloader_protect.c
    core/bootloader_replace.c
    core/fw_decrypt.c
    core/image_tlv.c
    core/image_slot_bounds.c
)
target_include_directories(eboot_core PUBLIC ${EBLDR_INCLUDE_DIR})
target_link_libraries(eboot_core PUBLIC eboot_hal)
if(EBLDR_PRODUCTION_KEY_SOURCE)
    # The generated ebldr_production_key[] and the switch that makes
    # core/keystore.c use it instead of the development key.
    target_sources(eboot_core PRIVATE ${EBLDR_PRODUCTION_KEY_SOURCE})
    target_compile_definitions(eboot_core PRIVATE EBLDR_PRODUCTION_KEY=1)
endif()

# ---- Stage-1 boot manager ----
add_library(eboot_stage1 STATIC
    stage1/main.c
    stage1/boot_scan.c
    stage1/boot_select.c
    stage1/jump_app.c
)
target_include_directories(eboot_stage1 PUBLIC ${EBLDR_INCLUDE_DIR})
target_link_libraries(eboot_stage1 PUBLIC eboot_core)

# ====================================================================
# Board Port — architecture-specific, cross-compilation only
# ====================================================================
# Board ports contain MMIO register access, inline assembly, and
# linker scripts specific to their target architecture. They are
# compiled ONLY when a matching cross-compiler is used.
#
# Usage:
#   cmake -B build -DEBLDR_BOARD=stm32f4 \
#     -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake
#
# Native builds (no EBLDR_BOARD or EBLDR_BOARD=none) build only
# the core libraries — sufficient for unit tests and host-side tools.

macro(eboot_add_board BOARD_NAME BOARD_SRC BOARD_DIR)
    add_library(board_${BOARD_NAME} STATIC ${BOARD_SRC})
    target_include_directories(board_${BOARD_NAME} PUBLIC
        ${EBLDR_INCLUDE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/${BOARD_DIR}
    )
    target_link_libraries(board_${BOARD_NAME} PUBLIC eboot_hal)
    message(STATUS "  Board port: ${BOARD_NAME}")
endmacro()

# Every port under boards/<name>/ that EBLDR_BOARD can select. Each one is
# built the same way: boards/<name>/board_<name>.c with boards/<name> on the
# include path.
set(EBLDR_BOARDS
    stm32f4 stm32h7 nrf52 rpi4 riscv64_virt esp32 x86_64_efi imx8m am64x
    samd51 sifive_u strongarm xscale frv sh4 h8300 x86 mips mn103 powerpc
    m68k v850 sparc stm32mp1 qemu_arm64 cortex_r5 cortex_m0 cortex_m0plus
    cortex_m3 cortex_m23 cortex_m33 cortex_m55 cortex_m85 cortex_r4
    cortex_r52 cortex_a5 cortex_a9 cortex_a15 cortex_a35 cortex_a55
    cortex_a76 arm7tdmi arm9 arm11 avr avr32 pic16 pic18 pic24 dspic pic32
    msp430 c28x c6000 pru rl78 rx tricore c166 microblaze nios2 openrisc
    lm32 blackfin sharc hexagon ceva xtensa_hifi arc 8051 riscv32 esp32s3
    esp32c3 mips64 sparc64 ppc64 loongarch parisc ia64 alpha s390 cris
    kalimba
)

if(NOT EBLDR_BOARD STREQUAL "none")
    # Build the selected board port
    if(EBLDR_BOARD IN_LIST EBLDR_BOARDS)
        eboot_add_board(${EBLDR_BOARD} boards/${EBLDR_BOARD}/board_${EBLDR_BOARD}.c boards/${EBLDR_BOARD})
    else()
        message(FATAL_ERROR "Unknown board: ${EBLDR_BOARD}. See boards/ directory for available ports.")
    endif()

    # ---- Firmware executable (cross-compile with linker script) ----
    if(CMAKE_CROSSCOMPILING)
        set(_LD_STAGE0 "${CMAKE_CURRENT_SOURCE_DIR}/boards/${EBLDR_BOARD}/${EBLDR_BOARD}_stage0.ld")
        set(_LD_STAGE1 "${CMAKE_CURRENT_SOURCE_DIR}/boards/${EBLDR_BOARD}/${EBLDR_BOARD}_stage1.ld")

        # ---- Stage-1 hash, embedded into stage-0 -------------------------
        # stage0/jump_stage1.c hashes stage-1 in flash and compares against
        # stage1_expected_hash / stage1_expected_size before jumping. Nothing
        # defined those symbols, so every board build failed to link with
        # EBLDR_VERIFY_STAGE1 (default ON) -- the first link of the secure boot
        # chain was never actually built. tools/embed_stage1_hash.py generates
        # them from the stage-1 binary; it has to run after eboot_firmware is
        # linked and objcopy'd, which is why the dependency is on that target.
        set(_STAGE1_HASH_C "${CMAKE_CURRENT_BINARY_DIR}/stage1_hash.c")
        if(EBLDR_VERIFY_STAGE1 AND EXISTS "${_LD_STAGE1}")
            find_package(Python3 COMPONENTS Interpreter REQUIRED)
            add_custom_command(
                OUTPUT "${_STAGE1_HASH_C}"
                COMMAND ${Python3_EXECUTABLE}
                        "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_stage1_hash.py"
                        --input "${CMAKE_CURRENT_BINARY_DIR}/eboot_firmware.bin"
                        --output "${_STAGE1_HASH_C}"
                DEPENDS eboot_firmware
                        "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_stage1_hash.py"
                COMMENT "Embedding stage-1 SHA-256 into stage-0"
                VERBATIM
            )
        elseif(EBLDR_VERIFY_STAGE1)
            message(FATAL_ERROR
                "EBLDR_VERIFY_STAGE1 is ON but board ${EBLDR_BOARD} has no "
                "stage-1 linker script, so there is no stage-1 image to hash. "
                "Configure with -DEBLDR_VERIFY_STAGE1=OFF to build stage-0 "
                "without the integrity check.")
        endif()

        # The Cortex-R5 needs its own reset entry: the generic
        # stage0/reset_entry.c is Cortex-M shaped (a .isr_vector address
        # table) while the R5 script keeps .vectors and the core fetches
        # instructions, not addresses. Without an R5 startup nothing emits
        # .vectors and stage-0 links to 0 bytes (#137).
        if(EBLDR_BOARD STREQUAL "cortex_r5")
            enable_language(ASM)
            set(_STAGE0_STARTUP "boards/cortex_r5/r5_stage0_startup.S")
        else()
            set(_STAGE0_STARTUP "stage0/reset_entry.c")
        endif()

        if(EXISTS "${_LD_STAGE0}")
            add_executable(ebldr_stage0
                ${_STAGE0_STARTUP}
                stage0/hw_init_minimal.c
                stage0/watchdog.c
                stage0/recovery_entry.c
                stage0/jump_stage1.c
                stage0/bootloader_replace.c
                stage0/libc_min.c
                $<$<BOOL:${EBLDR_VERIFY_STAGE1}>:${_STAGE1_HASH_C}>
            )
            target_include_directories(ebldr_stage0 PRIVATE
                ${EBLDR_INCLUDE_DIR}
                ${CMAKE_CURRENT_SOURCE_DIR}/boards/${EBLDR_BOARD}
            )
            target_link_libraries(ebldr_stage0 PRIVATE eboot_core board_${EBLDR_BOARD})
            # Stage-0 is 16 KiB on stm32f4 and GCC rewrites recognised
            # copy / zero loop idioms as memcpy/memset calls. In
            # reset_entry.c that turned the .data copy and .bss zeroing
            # into calls and cost 16 bytes (Reset_Handler 108 -> 92,
            # arm-none-eabi-gcc 13.2.1). Keep those loops as loops, in
            # every stage-0 translation unit. eboot_core still calls
            # memcpy/memset from ~17 sites (bootctl, recovery, ed25519,
            # sha256/sha512, keystore, the stm32f4 port); those calls
            # resolve to stage0/libc_min.c, not to newlib's speed-tuned
            # versions (308 + 162 bytes against 28 + 16). The option also
            # keeps libc_min.c's own loops from being turned back into
            # calls to the functions they define.
            target_compile_options(ebldr_stage0 PRIVATE
                -fno-tree-loop-distribute-patterns)

            set_target_properties(ebldr_stage0 PROPERTIES
                LINK_FLAGS "-T${_LD_STAGE0} -nostartfiles -Wl,-Map=\"${CMAKE_CURRENT_BINARY_DIR}/ebldr_stage0.map\""
                SUFFIX ".elf"
            )
            add_custom_command(TARGET ebldr_stage0 POST_BUILD
                COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:ebldr_stage0> ebldr_stage0.bin
                COMMENT "Generating stage0 binary for ${EBLDR_BOARD}"
            )
        endif()

        if(EXISTS "${_LD_STAGE1}")
            # stage1/reset_entry.c owns the vector table the linker script keeps;
            # without it (and the script's ENTRY) the link had nothing to anchor
            # and the image was empty. See tools/embed_stage1_hash.py.
            add_executable(eboot_firmware stage1/main.c stage1/reset_entry.c)
            target_include_directories(eboot_firmware PRIVATE
                ${EBLDR_INCLUDE_DIR}
                ${CMAKE_CURRENT_SOURCE_DIR}/boards/${EBLDR_BOARD}
            )
            target_link_libraries(eboot_firmware PRIVATE eboot_stage1 board_${EBLDR_BOARD})
            set_target_properties(eboot_firmware PROPERTIES
                LINK_FLAGS "-T${_LD_STAGE1} -nostartfiles"
                SUFFIX ".elf"
            )
            add_custom_command(TARGET eboot_firmware POST_BUILD
                COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:eboot_firmware> eboot_firmware.bin
                COMMENT "Generating firmware binary for ${EBLDR_BOARD}"
            )
        endif()
    endif()
endif()

# ====================================================================
# Flash targets — invokes eFlash tool (cross-compile only)
# ====================================================================
if(NOT EBLDR_BOARD STREQUAL "none" AND CMAKE_CROSSCOMPILING)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_FOUND)
        add_custom_target(flash
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/eflash.py
                flash --board ${EBLDR_BOARD}
                --image ${CMAKE_CURRENT_BINARY_DIR}/eboot_firmware.bin
                --verify --reset
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            COMMENT "Flashing ${EBLDR_BOARD} via eFlash"
            VERBATIM
        )
        add_custom_target(flash_stage0
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/eflash.py
                flash --board ${EBLDR_BOARD}
                --image ${CMAKE_CURRENT_BINARY_DIR}/ebldr_stage0.bin
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            COMMENT "Flashing stage0 for ${EBLDR_BOARD} via eFlash"
            VERBATIM
        )
        add_custom_target(flash_info
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/eflash.py
                info --board ${EBLDR_BOARD}
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            COMMENT "Flash info for ${EBLDR_BOARD}"
            VERBATIM
        )
    endif()
endif()

# ====================================================================
# Unit Tests — native builds only
# ====================================================================
if(EBLDR_BUILD_TESTS AND NOT CMAKE_CROSSCOMPILING)
    enable_testing()
    add_subdirectory(tests)
endif()

# ====================================================================
# Status
# ====================================================================
message(STATUS "----------------------------------------------------")
message(STATUS "eBootloader v${PROJECT_VERSION}")
message(STATUS "  Board       : ${EBLDR_BOARD}")
message(STATUS "  Tests       : ${EBLDR_BUILD_TESTS}")
message(STATUS "  Cross-compile: ${CMAKE_CROSSCOMPILING}")
if(EBLDR_BOARD STREQUAL "none")
    message(STATUS "  Mode        : Core libraries only (host build)")
    message(STATUS "  Outputs     : eboot_hal, eboot_core, eboot_stage1")
    message(STATUS "")
    message(STATUS "  To build for a target board:")
    message(STATUS "    cmake -B build -DEBLDR_BOARD=stm32f4 \\")
    message(STATUS "      -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-none-eabi.cmake")
else()
    message(STATUS "  Mode        : Board port (${EBLDR_BOARD})")
endif()
message(STATUS "----------------------------------------------------")
