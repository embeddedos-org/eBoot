// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_imx8m_reset_reason.c
 * @brief i.MX 8M: the reset reason is read from SRC_SRSR.
 *
 * The port read SRC + 0x08, which on this SoC is A53RCR1, the A53 core
 * enables; its bit 0 is set while core 0 runs. So a watchdog reset was
 * reported as a power-on, and the value was written back to that register.
 * SRSR is at 0x5C.
 *
 * board_imx8m.c is included with IMX8M_SRC_BASE pointed at a RAM array. RAM
 * does not clear a bit that is written as 1, as SRSR does, so the clearing
 * itself is not checked here.
 */

#include "board_imx8m.h"

static uint32_t src_regs[64];
#undef IMX8M_SRC_BASE
#define IMX8M_SRC_BASE ((uintptr_t)src_regs)

#include "../../boards/imx8m/board_imx8m.c"

#include <stdio.h>
#include <stdlib.h>

#define A53RCR1 src_regs[0x08 / 4]
#define SRSR    src_regs[0x5C / 4]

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

static eos_reset_reason_t reason_for(uint32_t srsr)
{
    memset(src_regs, 0, sizeof(src_regs));
    A53RCR1 = 1;                /* core 0 is running */
    SRSR = srsr;
    return board_imx8m_get_ops()->get_reset_reason();
}

TEST(a_watchdog_reset_is_reported_as_one)
{
    ASSERT(reason_for(1u << 4) == EOS_RESET_WATCHDOG);
}

/* U-Boot (arch/arm/mach-imx/cpu.c) decodes both 0x01 and 0x11 as a POR. */
TEST(a_power_on_is_reported_as_one_with_or_without_the_watchdog_flag)
{
    ASSERT(reason_for(0x01) == EOS_RESET_POWER_ON);
    ASSERT(reason_for(0x11) == EOS_RESET_POWER_ON);
}

TEST(a_user_reset_is_reported_as_a_pin_reset)
{
    ASSERT(reason_for(1u << 3) == EOS_RESET_PIN);
}

TEST(no_flag_is_unknown_even_with_core_0_enabled)
{
    ASSERT(reason_for(0) == EOS_RESET_UNKNOWN);
}

int main(void)
{
    printf("\n=== i.MX 8M reset reason ===\n");
    run_a_watchdog_reset_is_reported_as_one();
    run_a_power_on_is_reported_as_one_with_or_without_the_watchdog_flag();
    run_a_user_reset_is_reported_as_a_pin_reset();
    run_no_flag_is_unknown_even_with_core_0_enabled();
    printf("\n  %d/%d passed\n\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
