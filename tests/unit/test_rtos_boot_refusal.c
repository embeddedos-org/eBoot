// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_rtos_boot_refusal.c
 * @brief eos_rtos_boot() refuses before it tears anything down
 *
 * A refused boot must leave the machine usable: no interrupts masked and no
 * peripherals off. The same rule as the stage-1 handoff (#228).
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

static char calls[8];
static void record(char c)
{
    size_t n = strlen(calls);
    ASSERT(n + 1 < sizeof(calls));
    calls[n] = c;
    calls[n + 1] = '\0';
}

static uint32_t jump_addr;
static void sim_disable_interrupts(void) { record('i'); }
static void sim_deinit(void)             { record('d'); }
static void sim_jump(uint32_t addr)      { record('j'); jump_addr = addr; }

static const eos_board_ops_t jump_ops = {
    .disable_interrupts = sim_disable_interrupts,
    .deinit_peripherals = sim_deinit,
    .jump = sim_jump,
};
static const eos_board_ops_t no_jump_ops = {
    .disable_interrupts = sim_disable_interrupts,
    .deinit_peripherals = sim_deinit,
};

static eos_rtos_boot_config_t good_config(void)
{
    eos_rtos_boot_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.type = EOS_RTOS_FREERTOS;
    cfg.entry_addr = 0x08020000u;
    cfg.stack_addr = 0x20020000u;
    cfg.mpu_mode = EOS_MPU_DISABLED;
    calls[0] = '\0';
    jump_addr = 0;
    return cfg;
}

TEST(test_board_without_a_jump_op_is_refused)
{
    eos_rtos_boot_config_t cfg = good_config();
    eos_hal_init(&no_jump_ops);
    ASSERT(eos_rtos_boot(&cfg) == EOS_ERR_NOT_SUPPORTED);
    ASSERT(calls[0] == '\0');
}

TEST(test_bad_config_is_refused)
{
    eos_rtos_boot_config_t cfg = good_config();
    eos_hal_init(&jump_ops);
    ASSERT(eos_rtos_boot(NULL) == EOS_ERR_INVALID);

    cfg.entry_addr = 0;
    ASSERT(eos_rtos_boot(&cfg) == EOS_ERR_INVALID);

    cfg = good_config();
    cfg.stack_addr = 0;
    ASSERT(eos_rtos_boot(&cfg) == EOS_ERR_INVALID);

    cfg = good_config();
    cfg.mpu_mode = (eos_mpu_mode_t)99;
    ASSERT(eos_rtos_boot(&cfg) == EOS_ERR_INVALID);
    ASSERT(calls[0] == '\0');
}

TEST(test_good_config_tears_down_then_jumps)
{
    eos_rtos_boot_config_t cfg = good_config();
    eos_hal_init(&jump_ops);
    ASSERT(eos_rtos_boot(&cfg) == EOS_OK);
    ASSERT(strcmp(calls, "idj") == 0);
    ASSERT(jump_addr == 0x08020000u);
}

int main(void)
{
    printf("=== eBootloader: RTOS Boot Refusals ===\n\n");

    run_test_board_without_a_jump_op_is_refused();
    run_test_bad_config_is_refused();
    run_test_good_config_tears_down_then_jumps();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
