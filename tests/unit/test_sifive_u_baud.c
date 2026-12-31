// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_sifive_u_baud.c
 * @brief sifive_u: the baud divisor comes from the UART clock, PCLK
 *
 * The divisor was computed from the 1.2 GHz core clock, which made the line
 * more than nine times too slow. On the UART baud = PCLK / (DIV + 1).
 */

#include "board_sifive_u.h"
#include <stdint.h>

/* The UART registers become this array; the driver code is the shipped one. */
static uint32_t uart_regs[8];
#undef  SIFIVE_UART0_BASE
#define SIFIVE_UART0_BASE ((uintptr_t)uart_regs)

/* board_sifive_u.c, not a model of it. */
#include "../../boards/sifive_u/board_sifive_u.c"

#include <stdio.h>
#include <stdlib.h>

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

/* DIV is register 0x18 */
static uint32_t line_rate(void)
{
    return 130000000u / (uart_regs[0x18 / 4] + 1);
}

TEST(divisor_for_115200_baud)
{
    ASSERT(board_sifive_u_get_ops()->uart_init(115200) == EOS_OK);
    ASSERT(uart_regs[0x18 / 4] == 1127);
}

TEST(line_rate_is_within_one_percent)
{
    static const uint32_t bauds[] = { 9600, 38400, 115200, 230400, 921600 };
    for (size_t i = 0; i < sizeof(bauds) / sizeof(bauds[0]); i++) {
        ASSERT(board_sifive_u_get_ops()->uart_init(bauds[i]) == EOS_OK);
        ASSERT(line_rate() > bauds[i] - bauds[i] / 100);
        ASSERT(line_rate() < bauds[i] + bauds[i] / 100);
    }
}

int main(void)
{
    printf("\n=== sifive_u UART baud divisor ===\n");
    run_divisor_for_115200_baud();
    run_line_rate_is_within_one_percent();
    printf("\n  %d/%d passed\n\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
