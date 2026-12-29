// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_rtos_mpu_regions.c
 * @brief RTOS MPU regions are aligned and hold the stack
 */

/* Replace the last step so the map can be inspected. */
#define eos_mpu_apply sim_mpu_apply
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

static eos_mpu_ctx_t applied;

int sim_mpu_apply(const eos_mpu_ctx_t *ctx)
{
    applied = *ctx;
    return 0;
}

static int covers(const eos_mpu_region_t *r, uint32_t addr)
{
    return addr >= r->base_addr && addr - r->base_addr < r->size;
}

static const eos_mpu_region_t *region_of(uint32_t addr)
{
    for (int i = applied.count - 1; i >= 0; i--) {
        if (covers(&applied.regions[i], addr)) return &applied.regions[i];
    }
    return NULL;
}

static void configure(eos_mpu_mode_t mode, uint32_t entry, uint32_t stack)
{
    eos_rtos_boot_config_t cfg = {
        .entry_addr = entry,
        .stack_addr = stack,
        .heap_start = 0x20080000u,
        .heap_size = 0x8000u,
        .mpu_mode = mode,
    };
    memset(&applied, 0, sizeof(applied));
    ASSERT(eos_rtos_configure_mpu(&cfg) == EOS_OK);
    ASSERT(applied.count > 0);
}

static void check_aligned(void)
{
    for (int i = 0; i < applied.count; i++) {
        const eos_mpu_region_t *r = &applied.regions[i];
        ASSERT((r->base_addr & (r->size - 1)) == 0);
    }
}

TEST(test_entry_in_the_second_mebibyte_gives_an_aligned_region)
{
    configure(EOS_MPU_PRIVILEGED, 0x08120000u, 0x20020000u);
    check_aligned();
    const eos_mpu_region_t *code = region_of(0x08120000u);
    ASSERT(code != NULL && code->executable);

    configure(EOS_MPU_PROTECTED, 0x08120000u, 0x20020000u);
    check_aligned();
    ASSERT(region_of(0x08120000u) != NULL);
}

TEST(test_stack_top_at_the_end_of_ram)
{
    /* 1 MiB of RAM at 0x20000000: the initial SP is 0x20100000. */
    configure(EOS_MPU_PRIVILEGED, 0x08020000u, 0x20100000u);
    const eos_mpu_region_t *ram = region_of(0x20100000u - 4);
    ASSERT(ram != NULL && !ram->executable);
    ASSERT(region_of(0x20100000u) == NULL);
}

TEST(test_protected_stack_region_starts_at_the_ram)
{
    configure(EOS_MPU_PROTECTED, 0x08020000u, 0x20100000u);
    ASSERT(region_of(0x20000000u) != NULL);
    ASSERT(region_of(0x20040000u) != NULL);
    ASSERT(region_of(0x20100000u) == NULL);
}

int main(void)
{
    printf("=== eBootloader: RTOS MPU Regions ===\n\n");

    run_test_entry_in_the_second_mebibyte_gives_an_aligned_region();
    run_test_stack_top_at_the_end_of_ram();
    run_test_protected_stack_region_starts_at_the_ram();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
