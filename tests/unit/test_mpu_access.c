// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_mpu_access.c
 * @brief MPU access values are checked when added and when printed
 *
 * core/mpu_boot.c is #included with EBOOT_ENABLE_PRINTF and printf() redirected,
 * because eboot_core is built without the printing code.
 */

#define EBOOT_ENABLE_PRINTF
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/* The dump prints with printf(); collect its output instead. */
static char captured[512];

static int capture_printf(const char *fmt, ...)
{
    size_t used = strlen(captured);
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(captured + used, sizeof(captured) - used, fmt, ap);
    va_end(ap);
    return n;
}

#define printf capture_printf
#include "../../core/mpu_boot.c"
#undef printf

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

static int add(eos_mpu_ctx_t *ctx, unsigned access)
{
    return eos_mpu_add_region(ctx, 0x20000000u, 0x1000u,
                              (eos_mpu_access_t)access, false, true);
}

TEST(test_unencodable_access_is_refused)
{
    eos_mpu_ctx_t ctx;
    ASSERT(eos_mpu_init(&ctx) == 0);
    ASSERT(add(&ctx, 4) == -1);
    ASSERT(add(&ctx, 7) == -1);
    ASSERT(add(&ctx, 0x7F) == -1);
    ASSERT(ctx.count == 0);
}

TEST(test_every_access_type_is_accepted)
{
    eos_mpu_ctx_t ctx;
    ASSERT(eos_mpu_init(&ctx) == 0);
    ASSERT(add(&ctx, EOS_MPU_NO_ACCESS) == 0);
    ASSERT(add(&ctx, EOS_MPU_PRIV_RW) == 0);
    ASSERT(add(&ctx, EOS_MPU_FULL_RW) == 0);
    ASSERT(add(&ctx, EOS_MPU_PRIV_RO) == 0);
    ASSERT(add(&ctx, EOS_MPU_FULL_RO) == 0);
    ASSERT(ctx.count == 5);
}

TEST(test_dump_of_an_out_of_range_access)
{
    eos_mpu_ctx_t ctx;
    ASSERT(eos_mpu_init(&ctx) == 0);
    ASSERT(add(&ctx, EOS_MPU_FULL_RO) == 0);

    captured[0] = '\0';
    eos_mpu_dump(&ctx);
    ASSERT(strstr(captured, "FULL_RO") != NULL);

    ctx.regions[0].access = (eos_mpu_access_t)7;   /* one past the table */
    captured[0] = '\0';
    eos_mpu_dump(&ctx);
    ASSERT(strstr(captured, "UNKNOWN") != NULL);
}

int main(void)
{
    printf("=== eBootloader: MPU Access Values ===\n\n");

    run_test_unencodable_access_is_refused();
    run_test_every_access_type_is_accepted();
    run_test_dump_of_an_out_of_range_access();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
