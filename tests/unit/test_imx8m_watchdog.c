// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_imx8m_watchdog.c
 * @brief i.MX 8M: starting the watchdog leaves WDOG_B alone, with the right WT.
 *
 * imx8m_watchdog_init() wrote WDA (WCR bit 5) as 0. The bit is active low, so
 * that asserts the external WDOG_B line, which boards use to reset the PMIC.
 * It also stored timeout / 500 in WT, which means (WT + 1) * 0.5 s.
 *
 * board_imx8m.c is included with IMX8M_WDOG1_BASE pointed at a RAM array, so
 * the shipping code runs and the control register can be read back.
 */

#include "board_imx8m.h"

static uint16_t wdog_regs[8];
#undef IMX8M_WDOG1_BASE
#define IMX8M_WDOG1_BASE ((uintptr_t)wdog_regs)

#include "../../boards/imx8m/board_imx8m.c"

#include <stdio.h>
#include <stdlib.h>

#define WCR_WDE (1u << 2)
#define WCR_WDT (1u << 3)
#define WCR_SRS (1u << 4)
#define WCR_WDA (1u << 5)

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) \
    static void name(void); \
    static void run_##name(void) { \
        printf("  %-58s ", #name); \
        tests_run++; \
        name(); \
        tests_passed++; \
        printf("[PASS]\n"); \
    } \
    static void name(void)

#define ASSERT(cond) do { \
    if (!(cond)) { \
        printf("[FAIL]\n    %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static unsigned wcr_for(uint32_t timeout_ms)
{
    wdog_regs[0] = 0x0030;      /* WDA and SRS set: neither reset asserted */
    board_imx8m_get_ops()->watchdog_init(timeout_ms);
    return wdog_regs[0];
}

TEST(init_asserts_neither_the_external_nor_the_software_reset)
{
    unsigned wcr = wcr_for(8000);
    ASSERT(wcr & WCR_WDA);
    ASSERT(wcr & WCR_SRS);
}

TEST(init_enables_the_watchdog_and_its_timeout_output)
{
    unsigned wcr = wcr_for(8000);
    ASSERT(wcr & WCR_WDE);
    ASSERT(wcr & WCR_WDT);
}

TEST(wt_counts_half_seconds_from_one)
{
    ASSERT((wcr_for(8000) >> 8) == 15);
    ASSERT((wcr_for(1000) >> 8) == 1);
    ASSERT((wcr_for(500) >> 8) == 0);
}

TEST(wt_is_clamped_at_both_ends)
{
    ASSERT((wcr_for(0) >> 8) == 0);
    ASSERT((wcr_for(128000) >> 8) == 255);
    ASSERT((wcr_for(200000) >> 8) == 255);
    /* 32768000 / 500 is 65536: cut to 16 bits before the clamp, it was 0. */
    ASSERT((wcr_for(32768000) >> 8) == 255);
}

int main(void)
{
    printf("\n=== i.MX 8M watchdog start ===\n");
    run_init_asserts_neither_the_external_nor_the_software_reset();
    run_init_enables_the_watchdog_and_its_timeout_output();
    run_wt_counts_half_seconds_from_one();
    run_wt_is_clamped_at_both_ends();
    printf("\n  %d/%d passed\n\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
