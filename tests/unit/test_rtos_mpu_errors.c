// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_rtos_mpu_errors.c
 * @brief eos_rtos_boot() stops when the MPU setup fails
 */

/* Replace the MPU layer so its results can be chosen by the test. */
#define eos_mpu_add_region sim_mpu_add_region
#define eos_mpu_apply      sim_mpu_apply
#include "../../core/rtos_boot.c"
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

static int refuse_region;   /* index of the add to refuse, -1 for none */
static int adds;
static int apply_rc;
static int applies;
static int jumps;
static int teardowns;

int sim_mpu_add_region(eos_mpu_ctx_t *ctx, uint32_t base, uint32_t size,
                       eos_mpu_access_t access, bool exec, bool cache)
{
    (void)base; (void)size; (void)access; (void)exec; (void)cache;
    if (adds++ == refuse_region) return -1;
    ctx->count++;
    return 0;
}

int sim_mpu_apply(const eos_mpu_ctx_t *ctx)
{
    (void)ctx;
    applies++;
    return apply_rc;
}

static void sim_jump(uint32_t addr) { (void)addr; jumps++; }
static void sim_teardown(void) { teardowns++; }

static const eos_board_ops_t ops = {
    .jump = sim_jump,
    .disable_interrupts = sim_teardown,
    .deinit_peripherals = sim_teardown,
};

static eos_rtos_boot_config_t setup(eos_mpu_mode_t mode)
{
    eos_rtos_boot_config_t cfg = {
        .type = EOS_RTOS_FREERTOS,
        .entry_addr = 0x08020000u,
        .stack_addr = 0x20020000u,
        .heap_start = 0x20040000u,
        .heap_size = 0x8000u,
        .mpu_mode = mode,
    };

    eos_hal_init(&ops);
    refuse_region = -1;
    apply_rc = 0;
    adds = applies = jumps = teardowns = 0;
    return cfg;
}

TEST(test_both_modes_boot_when_the_mpu_accepts)
{
    eos_rtos_boot_config_t cfg = setup(EOS_MPU_PRIVILEGED);
    ASSERT(eos_rtos_boot(&cfg) == EOS_OK);
    ASSERT(applies == 1 && jumps == 1);

    cfg = setup(EOS_MPU_PROTECTED);
    ASSERT(eos_rtos_boot(&cfg) == EOS_OK);
    ASSERT(applies == 1 && jumps == 1);
}

TEST(test_failed_apply_stops_the_boot)
{
    eos_rtos_boot_config_t cfg = setup(EOS_MPU_PRIVILEGED);
    apply_rc = -1;
    ASSERT(eos_rtos_boot(&cfg) == EOS_ERR_GENERIC);
    ASSERT(jumps == 0 && teardowns == 0);

    cfg = setup(EOS_MPU_PROTECTED);
    apply_rc = -1;
    ASSERT(eos_rtos_boot(&cfg) == EOS_ERR_GENERIC);
    ASSERT(jumps == 0 && teardowns == 0);
}

TEST(test_refused_region_stops_the_boot)
{
    eos_rtos_boot_config_t cfg = setup(EOS_MPU_PRIVILEGED);
    refuse_region = 1;
    ASSERT(eos_rtos_boot(&cfg) == EOS_ERR_GENERIC);
    ASSERT(applies == 0 && jumps == 0 && teardowns == 0);

    cfg = setup(EOS_MPU_PROTECTED);
    refuse_region = 1;
    ASSERT(eos_rtos_boot(&cfg) == EOS_ERR_GENERIC);
    ASSERT(applies == 0 && jumps == 0 && teardowns == 0);
}

TEST(test_protected_mode_needs_a_heap)
{
    eos_rtos_boot_config_t cfg = setup(EOS_MPU_PROTECTED);
    cfg.heap_size = 0;
    ASSERT(eos_rtos_boot(&cfg) == EOS_ERR_INVALID);
    ASSERT(applies == 0 && jumps == 0 && teardowns == 0);
}

int main(void)
{
    printf("=== eBootloader: RTOS Boot MPU Errors ===\n\n");

    run_test_both_modes_boot_when_the_mpu_accepts();
    run_test_failed_apply_stops_the_boot();
    run_test_refused_region_stops_the_boot();
    run_test_protected_mode_needs_a_heap();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
