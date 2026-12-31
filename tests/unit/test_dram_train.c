// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_dram_train.c
 * @brief eos_dram_train() does not claim a training it did not do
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

TEST(test_train_reports_not_supported)
{
    eos_dram_config_t cfg = { .base_addr = 0x80000000u, .size_bytes = 4096 };
    eos_dram_training_t result;

    memset(&result, 0xFF, sizeof(result));
    ASSERT(eos_dram_train(&cfg, &result) == EOS_ERR_NOT_SUPPORTED);
    ASSERT(!result.valid);
    ASSERT(result.read_delay == 0 && result.write_delay == 0);
    ASSERT(!cfg.training_done);
}

TEST(test_memory_test_is_refused_after_a_failed_training)
{
    eos_dram_config_t cfg = { .base_addr = 0x80000000u, .size_bytes = 4096 };
    eos_dram_training_t result;

    (void)eos_dram_train(&cfg, &result);
    ASSERT(!cfg.training_done);
    ASSERT(eos_dram_test(&cfg) == EOS_ERR_GENERIC);   /* before touching memory */
}

TEST(test_training_done_by_the_port_is_kept)
{
    eos_dram_config_t cfg = { .training_done = true };
    eos_dram_training_t result;

    ASSERT(eos_dram_train(&cfg, &result) == EOS_ERR_NOT_SUPPORTED);
    ASSERT(cfg.training_done);
}

TEST(test_null_arguments_are_an_error)
{
    eos_dram_config_t cfg = { 0 };
    eos_dram_training_t result;

    ASSERT(eos_dram_train(NULL, &result) == EOS_ERR_GENERIC);
    ASSERT(eos_dram_train(&cfg, NULL) == EOS_ERR_GENERIC);
}

int main(void)
{
    printf("=== eBoot: DRAM training result ===\n");

    run_test_train_reports_not_supported();
    run_test_memory_test_is_refused_after_a_failed_training();
    run_test_training_done_by_the_port_is_kept();
    run_test_null_arguments_are_an_error();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
