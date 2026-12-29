// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_rtos_params_unknown.c
 * @brief Boot parameters do not claim what is not known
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

static const eos_rtos_boot_config_t cfg = {
    .type = EOS_RTOS_ZEPHYR,
    .heap_start = 0x20008000u,
    .heap_size = 0x4000u,
    .tick_rate_hz = 1000,
    .num_priorities = 8,
};

TEST(test_unknown_slot_and_reset_reason_are_marked_unknown)
{
    ASSERT(eos_rtos_params_store(&cfg) == EOS_OK);
    const eos_boot_params_t *p = eos_rtos_params_get();
    ASSERT(p != NULL);
    ASSERT(p->boot_slot == EOS_SLOT_NONE);
    ASSERT(p->reset_reason == EOS_RESET_UNKNOWN);
}

TEST(test_config_fields_are_stored)
{
    ASSERT(eos_rtos_params_store(&cfg) == EOS_OK);
    const eos_boot_params_t *p = eos_rtos_params_get();
    ASSERT(p != NULL);
    ASSERT(p->rtos_type == EOS_RTOS_ZEPHYR);
    ASSERT(p->heap_start == 0x20008000u);
    ASSERT(p->heap_size == 0x4000u);
    ASSERT(p->tick_rate_hz == 1000);
    ASSERT(p->num_priorities == 8);
}

int main(void)
{
    printf("=== eBootloader: RTOS Boot Parameters, Unknown Fields ===\n\n");

    run_test_unknown_slot_and_reset_reason_are_marked_unknown();
    run_test_config_fields_are_stored();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
