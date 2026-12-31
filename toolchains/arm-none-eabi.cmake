# ---------------------------------------------------------------
# CMake Toolchain — ARM Cortex-M bare-metal (thumb)
# Compiler: arm-none-eabi-gcc
# Targets:  Cortex-M4F code (STM32, nRF52, SAMD51) unless EBLDR_BOARD is one
#           of the ports below whose core cannot run it; EBLDR_CPU_FLAGS
#           overrides both
# ---------------------------------------------------------------

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

set(CMAKE_C_COMPILER   arm-none-eabi-gcc)
set(CMAKE_CXX_COMPILER arm-none-eabi-g++)
set(CMAKE_ASM_COMPILER arm-none-eabi-gcc)
set(CMAKE_OBJCOPY      arm-none-eabi-objcopy)
set(CMAKE_OBJDUMP      arm-none-eabi-objdump)
set(CMAKE_SIZE         arm-none-eabi-size)
set(CMAKE_AR           arm-none-eabi-ar)
set(CMAKE_RANLIB       arm-none-eabi-ranlib)

# These cores have no FPU and not all of the Cortex-M4 instructions, so M4F code
# stops them with a fault.
if(EBLDR_BOARD STREQUAL "cortex_m0")
    set(_ebldr_cpu_flags "-mcpu=cortex-m0 -mthumb -mfloat-abi=soft")
elseif(EBLDR_BOARD STREQUAL "cortex_m0plus")
    set(_ebldr_cpu_flags "-mcpu=cortex-m0plus -mthumb -mfloat-abi=soft")
elseif(EBLDR_BOARD STREQUAL "cortex_m3")
    set(_ebldr_cpu_flags "-mcpu=cortex-m3 -mthumb -mfloat-abi=soft")
elseif(EBLDR_BOARD STREQUAL "cortex_m23")
    set(_ebldr_cpu_flags "-mcpu=cortex-m23 -mthumb -mfloat-abi=soft")
else()
    set(_ebldr_cpu_flags "-mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16")
endif()
set(EBLDR_CPU_FLAGS "" CACHE STRING
    "Core and float ABI flags, in place of the ones chosen for EBLDR_BOARD")
if(EBLDR_CPU_FLAGS)
    set(_ebldr_cpu_flags "${EBLDR_CPU_FLAGS}")
endif()
# try_compile() reads this file again without the cache of the main project.
set(CMAKE_TRY_COMPILE_PLATFORM_VARIABLES EBLDR_BOARD EBLDR_CPU_FLAGS)

set(CMAKE_C_FLAGS_INIT   "${_ebldr_cpu_flags} --specs=nosys.specs -ffunction-sections -fdata-sections -fno-common")
set(CMAKE_CXX_FLAGS_INIT "${CMAKE_C_FLAGS_INIT}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-Wl,--gc-sections -nostartfiles")

set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
