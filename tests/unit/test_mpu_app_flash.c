// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_mpu_app_flash.c
 * @brief The default MPU map lets privileged code program flash
 *
 * stage-1 leaves this map enabled when it jumps to the application, and the
 * application confirms its image and stages updates by storing to flash.
 */

#include "eos_mpu_boot.h"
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

/* The STM32F4 boot control block, written by eos_fw_confirm_running_image(). */
#define BOOTCTL_ADDR 0x080C0000u

static const eos_mpu_region_t *region_of(const eos_mpu_ctx_t *ctx, uint32_t addr)
{
    /* The highest-numbered matching region wins, so search from the end. */
    for (int i = ctx->count - 1; i >= 0; i--) {
        const eos_mpu_region_t *r = &ctx->regions[i];
        if (r->enabled && addr >= r->base_addr && addr - r->base_addr < r->size)
            return r;
    }
    return NULL;
}

TEST(test_privileged_code_can_write_flash)
{
    eos_mpu_ctx_t ctx;
    ASSERT(eos_mpu_init(&ctx) == 0);
    ASSERT(eos_mpu_set_default(&ctx) == 0);

    const eos_mpu_region_t *flash = region_of(&ctx, BOOTCTL_ADDR);
    ASSERT(flash != NULL);
    ASSERT(flash->access != EOS_MPU_FULL_RO);
    ASSERT(flash->access != EOS_MPU_PRIV_RO);
    ASSERT(flash->access != EOS_MPU_NO_ACCESS);
}

TEST(test_unprivileged_code_cannot_write_flash)
{
    eos_mpu_ctx_t ctx;
    ASSERT(eos_mpu_init(&ctx) == 0);
    ASSERT(eos_mpu_set_default(&ctx) == 0);

    const eos_mpu_region_t *flash = region_of(&ctx, BOOTCTL_ADDR);
    ASSERT(flash != NULL);
    ASSERT(flash->access != EOS_MPU_FULL_RW);
    ASSERT(flash->executable);
}

int main(void)
{
    printf("=== eBootloader: Default MPU Map, Application Flash ===\n\n");

    run_test_privileged_code_can_write_flash();
    run_test_unprivileged_code_cannot_write_flash();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
