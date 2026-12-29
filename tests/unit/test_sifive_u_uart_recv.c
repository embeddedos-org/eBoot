// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_sifive_u_uart_recv.c
 * @brief sifive_u: uart_recv returns a byte that is waiting
 *
 * Reading RXDATA removes the byte from the FIFO. The driver read it and then
 * tested the timeout first, so a byte found on the last poll was lost, and a
 * call with timeout 0 could never return one. tick_ms stands still here.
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

#define RXDATA    uart_regs[1]
#define RX_EMPTY  0x80000000u

TEST(a_waiting_byte_is_returned_with_timeout_0)
{
    uint8_t byte = 0;
    RXDATA = 'A';
    ASSERT(board_sifive_u_get_ops()->uart_recv(&byte, 1, 0) == EOS_OK);
    ASSERT(byte == 'A');
}

TEST(an_empty_fifo_times_out)
{
    uint8_t byte = 0x55;
    RXDATA = RX_EMPTY;
    ASSERT(board_sifive_u_get_ops()->uart_recv(&byte, 1, 0) == EOS_ERR_TIMEOUT);
    ASSERT(byte == 0x55);
}

int main(void)
{
    printf("\n=== sifive_u UART receive ===\n");
    run_a_waiting_byte_is_returned_with_timeout_0();
    run_an_empty_fifo_times_out();
    printf("\n  %d/%d passed\n\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
