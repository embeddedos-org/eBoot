// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_rtos_detect.c
 * @brief eos_rtos_detect() reads the image through the HAL
 *
 * The image address is only valid to the board's flash_read op, as on a port
 * whose storage is not memory-mapped.
 */

#include "eos_rtos_boot.h"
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

#define IMAGE_ADDR 0x4000u

static uint8_t sim_flash[0x8000];
static int read_rc;

static int sim_flash_read(uint32_t addr, void *buf, size_t len)
{
    if (read_rc != EOS_OK) return read_rc;
    if (addr > sizeof(sim_flash) || len > sizeof(sim_flash) - addr)
        return EOS_ERR_FLASH;
    memcpy(buf, &sim_flash[addr], len);
    return EOS_OK;
}

static const eos_board_ops_t ops = { .flash_read = sim_flash_read };

static eos_rtos_type_t detect(uint32_t magic)
{
    eos_hal_init(&ops);
    memset(sim_flash, 0xFF, sizeof(sim_flash));
    memcpy(&sim_flash[IMAGE_ADDR + 0x200], &magic, sizeof(magic));
    return eos_rtos_detect(IMAGE_ADDR);
}

TEST(test_each_magic_is_detected)
{
    read_rc = EOS_OK;
    ASSERT(detect(0x46524545u) == EOS_RTOS_FREERTOS);
    ASSERT(detect(0x5A455048u) == EOS_RTOS_ZEPHYR);
    ASSERT(detect(0x4E555458u) == EOS_RTOS_NUTTX);
    ASSERT(detect(0x454F5300u) == EOS_RTOS_CUSTOM);
    ASSERT(detect(0xFFFFFFFFu) == EOS_RTOS_NONE);
}

TEST(test_failed_read_detects_nothing)
{
    read_rc = EOS_ERR_FLASH;
    ASSERT(detect(0x46524545u) == EOS_RTOS_NONE);
}

int main(void)
{
    printf("=== eBootloader: RTOS Detection ===\n\n");

    run_test_each_magic_is_detected();
    run_test_failed_read_detects_nothing();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
