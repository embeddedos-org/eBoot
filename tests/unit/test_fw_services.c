// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_fw_services.c
 * @brief Unit tests for the firmware services API (eos_fwsvc.h)
 *
 * Board ops over a RAM buffer stand in for flash, so the real HAL dispatch
 * runs. Only eos_fw_read_boot_log() is covered here.
 */

#include "eos_fwsvc.h"
#include "eos_boot_log.h"
#include "eos_hal.h"
#include "eos_types.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define LOG_BASE  0x8000u
#define LOG_BYTES (EOS_BOOT_LOG_MAX * sizeof(eos_boot_log_entry_t))

static uint8_t sim_flash[LOG_BYTES];

static int sim_flash_read(uint32_t addr, void *buf, size_t len)
{
    if (!buf || addr < LOG_BASE ||
        (uint64_t)addr + len > (uint64_t)LOG_BASE + LOG_BYTES)
        return EOS_ERR_INVALID;
    memcpy(buf, sim_flash + (addr - LOG_BASE), len);
    return EOS_OK;
}

static eos_board_ops_t sim_ops;

static void reset_fixture(void)
{
    memset(&sim_ops, 0, sizeof(sim_ops));
    sim_ops.log_addr = LOG_BASE;
    sim_ops.flash_read = sim_flash_read;
    eos_hal_init(&sim_ops);
    for (size_t i = 0; i < sizeof(sim_flash); i++)
        sim_flash[i] = (uint8_t)(i * 7u + 1u);
}

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) \
    static void name(void); \
    static void run_##name(void) { \
        reset_fixture(); \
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
} while (0)

/* eos_fwsvc.h: "@return Number of bytes read, or negative error code".
 * The function returned the HAL status instead -- 0 on every successful
 * read -- so a caller could not tell how much of its buffer was filled,
 * although the read is silently capped at the size of the log. */
TEST(test_read_boot_log_returns_the_bytes_read)
{
    uint8_t buf[48];
    memset(buf, 0, sizeof(buf));
    ASSERT(eos_fw_read_boot_log(buf, sizeof(buf)) == (int)sizeof(buf));
    ASSERT(memcmp(buf, sim_flash, sizeof(buf)) == 0);
}

TEST(test_read_boot_log_is_capped_at_the_log_size)
{
    static uint8_t big[2 * LOG_BYTES];
    ASSERT(eos_fw_read_boot_log(big, sizeof(big)) == (int)LOG_BYTES);
    ASSERT(memcmp(big, sim_flash, LOG_BYTES) == 0);
}

TEST(test_read_boot_log_reports_errors)
{
    uint8_t buf[16];
    ASSERT(eos_fw_read_boot_log(NULL, sizeof(buf)) == EOS_ERR_INVALID);
    ASSERT(eos_fw_read_boot_log(buf, 0) == EOS_ERR_INVALID);

    /* A read the board refuses is an error, not a byte count. */
    sim_ops.log_addr = 0;
    ASSERT(eos_fw_read_boot_log(buf, sizeof(buf)) == EOS_ERR_INVALID);
}

int main(void)
{
    printf("Firmware services (eos_fwsvc.h)\n\n");
    run_test_read_boot_log_returns_the_bytes_read();
    run_test_read_boot_log_is_capped_at_the_log_size();
    run_test_read_boot_log_reports_errors();

    printf("\n%d/%d passed\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
