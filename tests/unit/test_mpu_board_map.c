// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_mpu_board_map.c
 * @brief The default MPU flash region applies only where flash is
 *
 * The map uses STM32 addresses. cortex_r5 has its flash at 0x00200000 and its
 * RAM at 0x08000000, where the STM32 flash region would make it read-only.
 */

#include "eos_mpu_boot.h"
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

static int read_only_at(const eos_mpu_ctx_t *ctx, uint32_t addr)
{
    int ro = 0;
    for (int i = 0; i < ctx->count; i++) {
        const eos_mpu_region_t *r = &ctx->regions[i];
        if (r->enabled && addr >= r->base_addr && addr - r->base_addr < r->size)
            ro = !(r->access == EOS_MPU_PRIV_RW || r->access == EOS_MPU_FULL_RW);
    }
    return ro;
}

TEST(test_ram_at_the_stm32_flash_address_stays_writable)
{
    static const eos_board_ops_t ops = { .flash_base = 0x00200000u };
    eos_mpu_ctx_t ctx;

    eos_hal_init(&ops);
    ASSERT(eos_mpu_init(&ctx) == 0);
    ASSERT(eos_mpu_set_default(&ctx) == 0);
    ASSERT(!read_only_at(&ctx, 0x08000000u));
    ASSERT(!read_only_at(&ctx, 0x0803FFFCu));
}

TEST(test_stm32_board_keeps_its_flash_region)
{
    static const eos_board_ops_t ops = { .flash_base = 0x08000000u };
    eos_mpu_ctx_t ctx;

    eos_hal_init(&ops);
    ASSERT(eos_mpu_init(&ctx) == 0);
    ASSERT(eos_mpu_set_default(&ctx) == 0);
    ASSERT(ctx.regions[0].base_addr == 0x08000000u);
    ASSERT(ctx.regions[0].enabled);
    ASSERT(ctx.regions[0].executable);
}

int main(void)
{
    printf("=== eBootloader: Default MPU Map per Board ===\n\n");

    run_test_ram_at_the_stm32_flash_address_stays_writable();
    run_test_stm32_board_keeps_its_flash_region();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
