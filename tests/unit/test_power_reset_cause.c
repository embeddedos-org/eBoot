// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_power_reset_cause.c
 * @brief eos_power_init() records the reset cause the board reports
 */

#include "eos_power.h"
#include "eos_hal.h"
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

static eos_reset_reason_t sim_reason;
static eos_reset_reason_t sim_get_reset_reason(void) { return sim_reason; }

TEST(test_board_reset_reason_is_recorded)
{
    static const eos_board_ops_t ops = { .get_reset_reason = sim_get_reset_reason };
    eos_power_ctx_t pwr;

    eos_hal_init(&ops);
    sim_reason = EOS_RESET_WATCHDOG;
    ASSERT(eos_power_init(&pwr) == 0);
    ASSERT(pwr.last_reset == EOS_RESET_WATCHDOG);

    sim_reason = EOS_RESET_POWER_ON;
    ASSERT(eos_power_init(&pwr) == 0);
    ASSERT(pwr.last_reset == EOS_RESET_POWER_ON);
}

TEST(test_board_without_the_op_reports_unknown)
{
    static const eos_board_ops_t ops = { .get_reset_reason = NULL };
    eos_power_ctx_t pwr;

    eos_hal_init(&ops);
    ASSERT(eos_power_init(&pwr) == 0);
    ASSERT(pwr.last_reset == EOS_RESET_UNKNOWN);
}

int main(void)
{
    printf("=== eBootloader: Power Reset Cause ===\n\n");

    run_test_board_reset_reason_is_recorded();
    run_test_board_without_the_op_reports_unknown();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
