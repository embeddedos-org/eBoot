// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_cortex_r5_uart_recv.c
 * @brief Cortex-R5 (TMS570 class): uart_recv returns the byte in SCIRD.
 *
 * SCI_RD was defined at offset 0x3C, which is SCIPIO0, the pin control
 * register. Every byte recovery received was the low byte of the pin setup,
 * and RXRDY stayed set because SCIRD was never read.
 *
 * board_cortex_r5.c is included with R5_SCI_BASE pointed at a RAM array.
 */

#include "board_cortex_r5.h"

static uint32_t sci_regs[32];
#undef R5_SCI_BASE
#define R5_SCI_BASE ((uintptr_t)sci_regs)

/* The interrupt helpers in the board file hold 32-bit Arm instructions behind
 * __ARM_ARCH, which a 64-bit Arm host also defines. They are not under test. */
#undef __ARM_ARCH

#include "../../boards/cortex_r5/board_cortex_r5.c"

#include <stdio.h>
#include <stdlib.h>

#define REG(offset) sci_regs[(offset) / 4]
#define FLR_TXRDY (1u << 8)
#define FLR_RXRDY (1u << 9)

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

TEST(recv_returns_the_receive_data_register)
{
    uint8_t byte = 0;
    memset(sci_regs, 0, sizeof(sci_regs));
    REG(0x1C) = FLR_RXRDY;
    REG(0x34) = 'R';            /* SCIRD */
    REG(0x3C) = 0x06;           /* SCIPIO0: TX and RX pins in SCI mode */
    ASSERT(board_get_ops()->uart_recv(&byte, 1, 0) == EOS_OK);
    ASSERT(byte == 'R');
}

TEST(send_writes_the_transmit_data_register)
{
    const uint8_t byte = 'T';
    memset(sci_regs, 0, sizeof(sci_regs));
    REG(0x1C) = FLR_TXRDY;
    ASSERT(board_get_ops()->uart_send(&byte, 1) == EOS_OK);
    ASSERT(REG(0x38) == 'T');   /* SCITD */
    ASSERT(REG(0x34) == 0);
}

TEST(recv_without_data_times_out)
{
    uint8_t byte = 0;
    memset(sci_regs, 0, sizeof(sci_regs));
    ASSERT(board_get_ops()->uart_recv(&byte, 1, 0) == EOS_ERR_TIMEOUT);
}

int main(void)
{
    printf("\n=== Cortex-R5 UART data registers ===\n");
    run_recv_returns_the_receive_data_register();
    run_send_writes_the_transmit_data_register();
    run_recv_without_data_times_out();
    printf("\n  %d/%d passed\n\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
