# ---------------------------------------------------------------
# CMake Toolchain — ARM Cortex-R5 bare-metal
# Compiler: arm-none-eabi-gcc
# Targets:  RM57 and other little-endian Cortex-R5 parts by default;
#           TMS570 with -DEBLDR_ARM_BIG_ENDIAN=ON
#
# NOTE: Cortex-R runs in ARM mode by default (no -mthumb).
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

# TMS570 cores are big-endian in the BE32 format; RM57 is little-endian. GCC
# links BE8 for ARMv7 unless told otherwise. The compiler needs big-endian
# runtime libraries (libgcc, libc) for this, which stock arm-none-eabi packages
# do not have.
option(EBLDR_ARM_BIG_ENDIAN "Build big-endian (BE32) code, as TMS570 needs" OFF)
set(CMAKE_TRY_COMPILE_PLATFORM_VARIABLES EBLDR_ARM_BIG_ENDIAN)

set(CMAKE_C_FLAGS_INIT   "-mcpu=cortex-r5 -mfloat-abi=hard -mfpu=vfpv3-d16 --specs=nosys.specs -ffunction-sections -fdata-sections -fno-common")
if(EBLDR_ARM_BIG_ENDIAN)
    string(APPEND CMAKE_C_FLAGS_INIT " -mbig-endian -mbe32")
    # The linker refuses to mix byte orders, so the startup file needs it too.
    set(CMAKE_ASM_FLAGS_INIT "-mcpu=cortex-r5 -mbig-endian")
endif()
set(CMAKE_CXX_FLAGS_INIT "${CMAKE_C_FLAGS_INIT}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-Wl,--gc-sections -nostartfiles")

set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
