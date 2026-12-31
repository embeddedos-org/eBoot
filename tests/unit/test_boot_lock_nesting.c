// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_boot_lock_nesting.c
 * @brief A nested eos_boot_unlock() keeps interrupts disabled
 */

#include "eos_os_adapter.h"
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

static int irqs_on;
static void sim_disable(void) { irqs_on = 0; }
static void sim_enable(void)  { irqs_on = 1; }

static const eos_board_ops_t ops = {
    .disable_interrupts = sim_disable,
    .enable_interrupts  = sim_enable,
};

TEST(test_single_lock_and_unlock)
{
    eos_hal_init(&ops);
    irqs_on = 1;
    eos_boot_lock();
    ASSERT(irqs_on == 0);
    eos_boot_unlock();
    ASSERT(irqs_on == 1);
}

TEST(test_inner_unlock_keeps_interrupts_off)
{
    eos_hal_init(&ops);
    irqs_on = 1;
    eos_boot_lock();
    eos_boot_lock();
    eos_boot_unlock();
    ASSERT(irqs_on == 0);
    eos_boot_unlock();
    ASSERT(irqs_on == 1);
}

TEST(test_unlock_without_a_lock_still_enables)
{
    eos_hal_init(&ops);
    irqs_on = 0;
    eos_boot_unlock();
    ASSERT(irqs_on == 1);

    /* and does not unbalance the next pair */
    eos_boot_lock();
    ASSERT(irqs_on == 0);
    eos_boot_unlock();
    ASSERT(irqs_on == 1);
}

int main(void)
{
    printf("=== eBootloader: Boot Lock Nesting ===\n\n");

    run_test_single_lock_and_unlock();
    run_test_inner_unlock_keeps_interrupts_off();
    run_test_unlock_without_a_lock_still_enables();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
