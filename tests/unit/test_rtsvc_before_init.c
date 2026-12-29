// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_rtsvc_before_init.c
 * @brief Runtime services refuse work before init
 *
 * A separate program, because the services cannot be un-initialised once
 * eos_rtsvc_init() has run.
 */

#include "eos_runtime_svc.h"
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

TEST(test_calls_before_init_are_refused)
{
    uint32_t value = 1;
    uint32_t size = sizeof(value);

    ASSERT(eos_rtsvc_set_variable("x", &value, size) == EOS_ERR_GENERIC);
    ASSERT(eos_rtsvc_get_variable("x", &value, &size) == EOS_ERR_GENERIC);
    ASSERT(eos_rtsvc_delete_variable("x") == EOS_ERR_GENERIC);
    ASSERT(eos_rtsvc_set_next_boot(EOS_SLOT_B) == EOS_ERR_GENERIC);
    ASSERT(eos_rtsvc_get_next_boot() == EOS_SLOT_NONE);
}

TEST(test_calls_after_init_work)
{
    ASSERT(eos_rtsvc_init() == EOS_OK);
    ASSERT(eos_rtsvc_delete_variable("x") == EOS_ERR_NOT_FOUND);
    ASSERT(eos_rtsvc_set_next_boot(EOS_SLOT_B) == EOS_OK);
    ASSERT(eos_rtsvc_get_next_boot() == EOS_SLOT_B);
}

int main(void)
{
    printf("=== eBootloader: Runtime Services Before Init ===\n\n");

    run_test_calls_before_init_are_refused();
    run_test_calls_after_init_work();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
