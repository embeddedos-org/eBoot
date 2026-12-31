// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_dram_range.c
 * @brief eos_dram_test() refuses a range it cannot test
 */

#include "eos_dram.h"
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

static int run_dram_test(uint32_t base, uint32_t size)
{
    eos_dram_config_t cfg = { .base_addr = base, .size_bytes = size,
                              .training_done = true };
    return eos_dram_test(&cfg);
}

/* None of these may reach memory: the addresses are not mapped on the host. */

TEST(test_size_below_one_word_is_an_error)
{
    for (uint32_t size = 0; size < 4; size++)
        ASSERT(run_dram_test(0x1000, size) == EOS_ERR_GENERIC);
}

TEST(test_unaligned_base_is_an_error)
{
    for (uint32_t off = 1; off < 4; off++)
        ASSERT(run_dram_test(0x1000 + off, 4096) == EOS_ERR_GENERIC);
}

TEST(test_untrained_memory_is_an_error)
{
    eos_dram_config_t cfg = { .base_addr = 0x1000, .size_bytes = 4096 };

    ASSERT(eos_dram_test(&cfg) == EOS_ERR_GENERIC);
    ASSERT(eos_dram_test(NULL) == EOS_ERR_GENERIC);
}

int main(void)
{
    printf("=== eBoot: DRAM test range checks ===\n");

    run_test_size_below_one_word_is_an_error();
    run_test_unaligned_base_is_an_error();
    run_test_untrained_memory_is_an_error();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
