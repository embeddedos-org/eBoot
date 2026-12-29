// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_rtos_params_version.c
 * @brief Boot parameters of another version are refused
 *
 * core/rtos_params.c is #included to reach the block it stores, so this suite
 * does not link eboot_core, which has its own copy.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "../../core/rtos_params.c"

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

static void store(void)
{
    eos_rtos_boot_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.type = EOS_RTOS_NUTTX;
    ASSERT(eos_rtos_params_store(&cfg) == EOS_OK);
}

TEST(test_current_version_is_accepted)
{
    store();
    ASSERT(eos_rtos_params_validate() == EOS_OK);
    ASSERT(eos_rtos_params_get() == &boot_params);
}

TEST(test_other_version_with_a_valid_crc_is_refused)
{
    store();
    boot_params.version = EOS_BOOT_PARAMS_VERSION + 1;
    boot_params.crc32 = compute_params_crc(&boot_params);
    ASSERT(eos_rtos_params_validate() == EOS_ERR_VERSION);
    ASSERT(eos_rtos_params_get() == NULL);
}

TEST(test_bad_magic_and_bad_crc_are_refused)
{
    store();
    boot_params.magic ^= 1;
    ASSERT(eos_rtos_params_validate() == EOS_ERR_INVALID);

    store();
    boot_params.crc32 ^= 1;
    ASSERT(eos_rtos_params_validate() == EOS_ERR_CRC);
}

int main(void)
{
    printf("=== eBootloader: RTOS Boot Parameters, Version ===\n\n");

    run_test_current_version_is_accepted();
    run_test_other_version_with_a_valid_crc_is_refused();
    run_test_bad_magic_and_bad_crc_are_refused();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
