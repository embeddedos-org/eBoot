// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_printf_build.c
 * @brief The core compiles with EBOOT_ENABLE_PRINTF
 *
 * eboot_core is built without that macro, so nothing compiled the code behind
 * it. The registration in tests/CMakeLists.txt builds every core file that uses
 * it into this suite; the calls below make sure each one links and runs.
 */

#include "eos_runtime_svc.h"
#include "eos_clock.h"
#include "eos_storage.h"
#include "eos_dram.h"
#include "eos_pci.h"
#include "eos_mpu_boot.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) \
    static void name(void); \
    static void run_##name(void) { \
        printf("  %-50s ", #name); \
        tests_run++; \
        name(); \
        tests_passed++; \
        printf("[PASS]\n"); \
    } \
    static void name(void)

#define ASSERT(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while(0)

TEST(test_runtime_services_run)
{
    ASSERT(eos_rtsvc_init() == EOS_OK);
}

TEST(test_dump_functions_run)
{
    eos_clock_config_t clock;
    eos_storage_dev_t storage;
    eos_dram_config_t dram;
    static eos_pci_bus_t pci;
    eos_mpu_ctx_t mpu;

    memset(&clock, 0, sizeof(clock));
    memset(&storage, 0, sizeof(storage));
    memset(&dram, 0, sizeof(dram));
    ASSERT(eos_mpu_init(&mpu) == 0);

    printf("\n");
    eos_clock_dump(&clock);
    eos_storage_dump(&storage);
    eos_dram_dump(&dram);
    eos_pci_dump(&pci);
    eos_mpu_dump(&mpu);
}

int main(void)
{
    printf("=== eBootloader: Build with EBOOT_ENABLE_PRINTF ===\n\n");

    run_test_runtime_services_run();
    run_test_dump_functions_run();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
