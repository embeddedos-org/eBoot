// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_bmc_handoff.c
 * @brief BMC handoff does not claim a connection it has not made
 */

#include "eos_bmc_handoff.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

TEST(test_init_does_not_claim_a_connection)
{
    eos_bmc_handoff_t bmc;

    memset(&bmc, 0xFF, sizeof(bmc));
    ASSERT(eos_bmc_handoff_init(&bmc, 0x20) == 0);
    ASSERT(bmc.connected == 0);
    ASSERT(bmc.i2c_addr == 0x20);
    ASSERT(bmc.phase == EOS_BMC_BOOT_START);
    ASSERT(eos_bmc_handoff_init(NULL, 0x20) == -1);
}

TEST(test_reports_fail_while_nothing_is_connected)
{
    eos_bmc_handoff_t bmc;

    ASSERT(eos_bmc_handoff_init(&bmc, 0x20) == 0);
    ASSERT(eos_bmc_handoff_report_phase(&bmc, EOS_BMC_BOOT_STAGE1) == -1);
    ASSERT(bmc.phase == EOS_BMC_BOOT_START);
    ASSERT(eos_bmc_handoff_report_error(&bmc, 0xDEAD) == -1);
    ASSERT(bmc.error_code == 0);
    ASSERT(eos_bmc_handoff_check_override(&bmc) == 0);
}

TEST(test_reports_are_recorded_once_connected)
{
    eos_bmc_handoff_t bmc;

    ASSERT(eos_bmc_handoff_init(&bmc, 0x20) == 0);
    bmc.connected = 1;   /* what a transport's probe will do */
    ASSERT(eos_bmc_handoff_report_phase(&bmc, EOS_BMC_BOOT_STAGE1) == 0);
    ASSERT(bmc.phase == EOS_BMC_BOOT_STAGE1);
    ASSERT(eos_bmc_handoff_report_error(&bmc, 0xDEAD) == 0);
    ASSERT(bmc.phase == EOS_BMC_BOOT_FAILED);
    ASSERT(bmc.error_code == 0xDEAD);
}

int main(void)
{
    printf("=== eBoot: BMC handoff ===\n");

    run_test_init_does_not_claim_a_connection();
    run_test_reports_fail_while_nothing_is_connected();
    run_test_reports_are_recorded_once_connected();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
