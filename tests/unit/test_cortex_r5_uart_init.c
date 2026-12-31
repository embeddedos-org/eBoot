// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_cortex_r5_uart_init.c
 * @brief Cortex-R5 (TMS570 class): uart_init selects asynchronous 8N1.
 *
 * r5_uart_init() set GCR1 bit 7 as "TIMING_MODE (async)". Bit 7 is SWnRST;
 * TIMING_MODE is bit 1 and stayed 0, isosynchronous. SCIFORMAT was not
 * written, so a character had 1 bit, and the baud rate was computed from the
 * CPU clock although the SCI runs from VCLK.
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
#define GCR0   REG(0x00)
#define GCR1   REG(0x04)
#define FORMAT REG(0x28)
#define BRS    REG(0x2C)
#define PIO0   REG(0x3C)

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
    memset(sci_regs, 0, sizeof(sci_regs));
    ASSERT(board_get_ops()->uart_init(baud) == EOS_OK);
}

TEST(the_mode_is_asynchronous_with_one_stop_bit_and_no_parity)
{
    init_uart(115200);
    ASSERT(GCR1 & (1u << 1));                       /* TIMING_MODE */
    ASSERT((GCR1 & ((1u << 4) | (1u << 2))) == 0);  /* STOP, PARITY_ENA */
}

TEST(a_character_has_eight_bits)
{
    init_uart(115200);
    ASSERT((FORMAT & 7u) == 7u);                    /* length - 1 */
}

TEST(the_module_is_out_of_reset_with_both_directions_enabled)
{
    init_uart(115200);
    ASSERT(GCR0 == 1);
    ASSERT(GCR1 & (1u << 7));                       /* SWnRST */
    ASSERT(GCR1 & (1u << 25));                      /* TXENA */
    ASSERT(GCR1 & (1u << 24));                      /* RXENA */
    ASSERT(PIO0 == 0x6u);                           /* TX_FUNC, RX_FUNC */
}

/* baud = VCLK / (16 * (BRS + 1)), VCLK 75 MHz. Within 2 %. */
TEST(the_baud_rate_is_derived_from_vclk)
{
    static const uint32_t rates[] = { 115200, 57600, 9600 };
    for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++) {
        init_uart(rates[i]);
        uint32_t actual = 75000000u / (16u * (BRS + 1u));
        uint32_t error = actual > rates[i] ? actual - rates[i] : rates[i] - actual;
        ASSERT(error * 50u < rates[i]);
    }
}

int main(void)
{
    printf("\n=== Cortex-R5 UART init ===\n");
    run_the_mode_is_asynchronous_with_one_stop_bit_and_no_parity();
    run_a_character_has_eight_bits();
    run_the_module_is_out_of_reset_with_both_directions_enabled();
    run_the_baud_rate_is_derived_from_vclk();
    printf("\n  %d/%d passed\n\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
