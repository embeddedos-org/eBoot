// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_crc32_buf.c
 * @brief Unit tests for eos_crc32_buf() (include/eos_crc32_buf.h)
 *
 * The boot control block, the device table and the RTOS boot parameters
 * are all protected with this CRC, so a change to it would make every
 * stored block on every device read as corrupt. These pin it to the
 * standard CRC-32 check values and to the bitwise loop each of those files
 * used to carry.
 */

#include "eos_crc32_buf.h"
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

/* The loop core/bootctl.c, core/device_table.c and core/rtos_params.c each
 * carried before they shared eos_crc32_buf(). */
static uint32_t reference_crc32(const uint8_t *p, size_t len)
{
    uint32_t crc = 0xFFFFFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= p[i];
        for (int j = 0; j < 8; j++) {
            if (crc & 1)
                crc = (crc >> 1) ^ 0xEDB88320;
            else
                crc >>= 1;
        }
    }
    return ~crc;
}

TEST(test_standard_check_values)
{
    ASSERT(eos_crc32_buf("", 0) == 0x00000000u);
    ASSERT(eos_crc32_buf(NULL, 0) == 0x00000000u);
    ASSERT(eos_crc32_buf("a", 1) == 0xE8B7BE43u);
    ASSERT(eos_crc32_buf("123456789", 9) == 0xCBF43926u);
}

TEST(test_matches_the_loop_it_replaced)
{
    /* Fixed-seed LCG, so the data is the same on every run. */
    uint8_t buf[600];
    uint32_t seed = 0x2545F491u;
    for (size_t i = 0; i < sizeof(buf); i++) {
        seed = seed * 1103515245u + 12345u;
        buf[i] = (uint8_t)(seed >> 16);
    }
    for (size_t len = 0; len <= sizeof(buf); len++) {
        ASSERT(eos_crc32_buf(buf, len) == reference_crc32(buf, len));
    }
}

TEST(test_single_bit_change_changes_the_crc)
{
    uint8_t buf[64];
    memset(buf, 0xA5, sizeof(buf));
    uint32_t base = eos_crc32_buf(buf, sizeof(buf));
    for (size_t bit = 0; bit < sizeof(buf) * 8; bit++) {
        buf[bit / 8] ^= (uint8_t)(1u << (bit % 8));
        ASSERT(eos_crc32_buf(buf, sizeof(buf)) != base);
        buf[bit / 8] ^= (uint8_t)(1u << (bit % 8));
    }
}

int main(void)
{
    printf("=== eBootloader: CRC-32 Buffer Unit Tests ===\n\n");

    run_test_standard_check_values();
    run_test_matches_the_loop_it_replaced();
    run_test_single_bit_change_changes_the_crc();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
