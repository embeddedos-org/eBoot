// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_mpu_boot.c
 * @brief Unit tests for MPU region size encoding
 *
 * PMSAv7 (RASR.SIZE on ARMv7-M, DRSR.RSIZE on ARMv7-R) encodes a region of
 * 2^(SIZE+1) bytes. eos_mpu_apply() used to write log2(size), so every
 * region it programmed was twice the size asked for: the 512 MiB peripheral
 * region became 1 GiB and covered the external-memory window as
 * execute-never. A size with no encoding (not a power of two, or below
 * 32 bytes) was silently rounded down to some other region.
 */

#include "eos_mpu_boot.h"
#include "eos_types.h"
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

TEST(test_size_field_is_log2_minus_one)
{
    ASSERT(eos_mpu_size_field(32u) == 4u);           /* smallest region */
    ASSERT(eos_mpu_size_field(0x10000u) == 15u);     /* 64 KiB */
    ASSERT(eos_mpu_size_field(0x100000u) == 19u);    /* 1 MiB */
    ASSERT(eos_mpu_size_field(0x200000u) == 20u);    /* 2 MiB */
    ASSERT(eos_mpu_size_field(0x20000000u) == 28u);  /* 512 MiB */
    ASSERT(eos_mpu_size_field(0x80000000u) == 30u);  /* 2 GiB */
}

TEST(test_size_field_rejects_unencodable_sizes)
{
    ASSERT(eos_mpu_size_field(0u) == 0u);
    ASSERT(eos_mpu_size_field(16u) == 0u);           /* below 32 bytes */
    ASSERT(eos_mpu_size_field(0xC000u) == 0u);       /* not a power of two */
    ASSERT(eos_mpu_size_field(0x1E0000u) == 0u);     /* not a power of two */
}

TEST(test_add_region_refuses_unencodable_size)
{
    eos_mpu_ctx_t ctx;
    ASSERT(eos_mpu_init(&ctx) == 0);

    ASSERT(eos_mpu_add_region(&ctx, 0x08020000u, 0x1E0000u,
                              EOS_MPU_FULL_RO, true, true) == -1);
    ASSERT(eos_mpu_add_region(&ctx, 0x20000000u, 16u,
                              EOS_MPU_FULL_RW, false, true) == -1);
    ASSERT(ctx.count == 0);

    ASSERT(eos_mpu_add_region(&ctx, 0x20000000u, 0x100000u,
                              EOS_MPU_FULL_RW, false, true) == 0);
    ASSERT(ctx.count == 1);
}

TEST(test_default_map_regions_all_encode)
{
    eos_mpu_ctx_t ctx;
    ASSERT(eos_mpu_init(&ctx) == 0);
    ASSERT(eos_mpu_set_default(&ctx) == 0);

    /* The map stage-1 programs before every application jump: every
     * region must be accepted and keep the size it was declared with. */
    ASSERT(ctx.count == 4);
    ASSERT(ctx.regions[0].size == 0x200000u);
    ASSERT(ctx.regions[1].size == 0x100000u);
    ASSERT(ctx.regions[2].size == 0x20000000u);
    ASSERT(ctx.regions[3].size == 0x10000u);
    for (int i = 0; i < ctx.count; i++) {
        ASSERT(eos_mpu_size_field(ctx.regions[i].size) != 0u);
    }
}

int main(void)
{
    printf("=== eBootloader: MPU Boot Unit Tests ===\n\n");

    run_test_size_field_is_log2_minus_one();
    run_test_size_field_rejects_unencodable_sizes();
    run_test_add_region_refuses_unencodable_size();
    run_test_default_map_regions_all_encode();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
