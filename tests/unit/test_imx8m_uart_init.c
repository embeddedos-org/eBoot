// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_imx8m_uart_init.c
 * @brief i.MX 8M: uart_init releases the UART from reset and sets the baud.
 *
 * imx8m_uart_init() wrote UCR2 with SRST (bit 0, active low) at 0, which
 * resets the UART, and ignored its baud argument: UBIR and UBMR were defined
 * and never written.
 *
 * board_imx8m.c is included with IMX8M_UART1_BASE pointed at a RAM array, so
 * the shipping code runs and each register it writes can be read back.
 */

#include "board_imx8m.h"

static uint32_t uart_regs[64];
#undef IMX8M_UART1_BASE
#define IMX8M_UART1_BASE ((uintptr_t)uart_regs)

#include "../../boards/imx8m/board_imx8m.c"

#include <stdio.h>
#include <stdlib.h>

#define REG(offset) uart_regs[(offset) / 4]
#define UCR1 REG(0x80)
#define UCR2 REG(0x84)
#define UCR3 REG(0x88)
#define UFCR REG(0x90)
#define UBIR REG(0xA4)
#define UBMR REG(0xA8)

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

static void init_uart(uint32_t baud)
{
    memset(uart_regs, 0, sizeof(uart_regs));
    UCR3 = 0x700;               /* some bits that must survive */
    ASSERT(board_imx8m_get_ops()->uart_init(baud) == EOS_OK);
}

TEST(the_uart_is_not_left_in_reset)
{
    init_uart(115200);
    ASSERT(UCR2 & (1u << 0));                       /* SRST */
    ASSERT((UCR2 & 0x6u) == 0x6u);                  /* RXEN, TXEN */
    ASSERT(UCR2 & (1u << 5));                       /* WS: 8 bits */
    ASSERT(UCR1 & (1u << 0));                       /* UARTEN */
}

TEST(the_receive_input_mux_is_selected)
{
    init_uart(115200);
    ASSERT(UCR3 == (0x700u | (1u << 2)));
}

/* Within 2 %, computed back from the registers as the hardware does. */
static void check_baud(uint32_t baud)
{
    init_uart(baud);
    ASSERT(((UFCR >> 7) & 7u) == 4u);               /* RFDIV: divide by 2 */
    uint64_t actual = (uint64_t)(24000000 / 2) * (UBIR + 1)
                      / (16u * (uint64_t)(UBMR + 1));
    uint64_t error = actual > baud ? actual - baud : baud - actual;
    ASSERT(error * 50 < baud);
}

TEST(the_baud_rate_is_the_one_asked_for)
{
    check_baud(115200);
    check_baud(57600);
    check_baud(9600);
}

int main(void)
{
    printf("\n=== i.MX 8M UART init ===\n");
    run_the_uart_is_not_left_in_reset();
    run_the_receive_input_mux_is_selected();
    run_the_baud_rate_is_the_one_asked_for();
    printf("\n  %d/%d passed\n\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
