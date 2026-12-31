// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_boot_barrier.c
 * @brief The boot flag barrier is real and on the right side
 *
 * core/os_adapter.c is #included with the barrier primitive replaced by a
 * probe, which shows when the barrier runs relative to the flag access.
 */

#include "eos_os_adapter.h"
#include "eos_hal.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#if defined(_MSC_VER)
#include <intrin.h>
#endif

static volatile uint32_t flag;
static uint32_t flag_at_barrier;
static int barriers;

static void probe(void)
{
    barriers++;
    flag_at_barrier = flag;
    flag = 77;
}

#if defined(_MSC_VER)
#define _ReadWriteBarrier() probe()
#else
#define __sync_synchronize() probe()
#endif
#include "../../core/os_adapter.c"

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

TEST(test_memory_barrier_is_a_hardware_barrier)
{
    barriers = 0;
    eos_boot_memory_barrier();
    ASSERT(barriers == 1);
}

TEST(test_set_runs_the_barrier_before_the_store)
{
    barriers = 0;
    flag = 0;
    eos_boot_atomic_set(&flag, 1);
    ASSERT(barriers == 1);
    ASSERT(flag_at_barrier == 0);
    ASSERT(flag == 1);
}

TEST(test_get_runs_the_barrier_after_the_load)
{
    barriers = 0;
    flag = 5;
    ASSERT(eos_boot_atomic_get(&flag) == 5);
    ASSERT(barriers == 1);
}

int main(void)
{
    printf("=== eBootloader: Boot Memory Barrier ===\n\n");

    run_test_memory_barrier_is_a_hardware_barrier();
    run_test_set_runs_the_barrier_before_the_store();
    run_test_get_runs_the_barrier_after_the_load();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
