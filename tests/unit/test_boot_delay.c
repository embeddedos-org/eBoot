// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_boot_delay.c
 * @brief eos_boot_delay_ms() ends on a board with no tick
 *
 * Before the fix the first test never returned, so the registration in
 * tests/CMakeLists.txt gives this suite a timeout.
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

static uint32_t sim_tick;
static uint32_t sim_get_tick_ms(void) { return sim_tick++; }

TEST(test_delay_returns_without_a_tick_source)
{
    static const eos_board_ops_t ops = { .get_tick_ms = NULL };

    eos_hal_init(NULL);
    eos_boot_delay_ms(10);
    eos_hal_init(&ops);
    eos_boot_delay_ms(10);
}

TEST(test_delay_still_waits_for_the_tick)
{
    static const eos_board_ops_t ops = { .get_tick_ms = sim_get_tick_ms };

    eos_hal_init(&ops);
    sim_tick = 100;
    eos_boot_delay_ms(10);
    ASSERT(sim_tick >= 110);
}

int main(void)
{
    printf("=== eBootloader: Boot Delay ===\n\n");

    run_test_delay_returns_without_a_tick_source();
    run_test_delay_still_waits_for_the_tick();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
