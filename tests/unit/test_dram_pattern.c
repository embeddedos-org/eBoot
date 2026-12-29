// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_dram_pattern.c
 * @brief eos_dram_test() drives every data line both ways
 */

/* One translation unit, so the memory hooks reach the file's own accessors.
 * eboot_core supplies the HAL; its own dram_init.o defines nothing that is
 * still missing, so the archive copy is not pulled in. */
#define EBLDR_TEST_DRAM
#include "../../core/dram_init.c"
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

/* ---- Simulated DRAM with a stuck data line ---- */

#define DRAM_BASE  0x80000000u
#define DRAM_WORDS 2048u

static uint32_t g_dram[DRAM_WORDS];
static uint32_t g_stuck_high;    /* data lines that always read 1 */
static uint32_t g_stuck_low;     /* data lines that always read 0 */
static uint32_t g_highest_word;

static uint32_t word_index(uint32_t addr)
{
    ASSERT(addr >= DRAM_BASE && (addr & 3u) == 0);
    uint32_t i = (addr - DRAM_BASE) / 4;
    ASSERT(i < DRAM_WORDS);
    if (i > g_highest_word) g_highest_word = i;
    return i;
}

void ebldr_test_dram_write(uint32_t addr, uint32_t value)
{
    g_dram[word_index(addr)] = value;
}

uint32_t ebldr_test_dram_read(uint32_t addr)
{
    return (g_dram[word_index(addr)] | g_stuck_high) & ~g_stuck_low;
}

static int run_dram_test(uint32_t stuck_high, uint32_t stuck_low, uint32_t size)
{
    eos_dram_config_t cfg = { .base_addr = DRAM_BASE, .size_bytes = size,
                              .training_done = true };

    memset(g_dram, 0, sizeof(g_dram));
    g_stuck_high = stuck_high;
    g_stuck_low = stuck_low;
    g_highest_word = 0;
    return eos_dram_test(&cfg);
}

TEST(test_good_memory_passes)
{
    ASSERT(run_dram_test(0, 0, 4096) == EOS_OK);
}

TEST(test_every_stuck_high_line_is_found)
{
    for (int bit = 0; bit < 32; bit++)
        ASSERT(run_dram_test(1u << bit, 0, 4096) == EOS_ERR_GENERIC);
}

TEST(test_every_stuck_low_line_is_found)
{
    for (int bit = 0; bit < 32; bit++)
        ASSERT(run_dram_test(0, 1u << bit, 4096) == EOS_ERR_GENERIC);
}

TEST(test_one_word_is_enough_to_find_a_stuck_line)
{
    ASSERT(run_dram_test(0, 0, 4) == EOS_OK);
    ASSERT(g_highest_word == 0);
    ASSERT(run_dram_test(1u << 31, 0, 4) == EOS_ERR_GENERIC);
    ASSERT(run_dram_test(0, 1u << 31, 4) == EOS_ERR_GENERIC);
}

TEST(test_only_the_first_4k_is_touched)
{
    ASSERT(run_dram_test(0, 0, DRAM_WORDS * 4) == EOS_OK);
    ASSERT(g_highest_word == 1023);
}

int main(void)
{
    printf("=== eBoot: DRAM test pattern coverage ===\n");

    run_test_good_memory_passes();
    run_test_every_stuck_high_line_is_found();
    run_test_every_stuck_low_line_is_found();
    run_test_one_word_is_enough_to_find_a_stuck_line();
    run_test_only_the_first_4k_is_touched();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
