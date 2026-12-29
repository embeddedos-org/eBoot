// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_stm32f4_deinit.c
 * @brief STM32F4: deinit_peripherals clears what is pending, not only enables.
 *
 * The handoff masks interrupts and then stops SysTick and the NVIC. A SysTick
 * that expired in between stayed pending, and so did any NVIC line: disabling
 * a source does not clear its pending bit. The next image took that interrupt
 * at its first CPSIE.
 *
 * board_stm32f4.c is compiled on host with the registers at RAM arrays. RAM
 * shows which value was written where; it does not model write-one-to-clear.
 */

#include "board_stm32f4.h"
#include "eos_hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint8_t eboot_test_otp_window[STM32F4_OTP_SIZE];
uint32_t eboot_test_flash_regs[8];
uint32_t eboot_test_usart2_regs[8];
uint32_t eboot_test_scs_regs[0x1000 / 4];

#define SCS(offset) eboot_test_scs_regs[(offset) / 4]
#define USART2_CR1  eboot_test_usart2_regs[0x0C / 4]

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

static void deinit(void)
{
    memset(eboot_test_scs_regs, 0, sizeof(eboot_test_scs_regs));
    SCS(0x010) = 7;             /* SysTick running, with its interrupt */
    USART2_CR1 = 0x200C;
    board_get_ops()->deinit_peripherals();
}

TEST(a_pending_systick_is_cleared)
{
    deinit();
    ASSERT(SCS(0xD04) == (1u << 25));               /* ICSR.PENDSTCLR */
}

TEST(every_nvic_line_is_disabled_and_its_pending_bit_cleared)
{
    deinit();
    for (unsigned i = 0; i < 8; i++) {
        ASSERT(SCS(0x180 + i * 4) == 0xFFFFFFFFu);  /* ICER */
        ASSERT(SCS(0x280 + i * 4) == 0xFFFFFFFFu);  /* ICPR */
    }
    ASSERT(SCS(0x1A0) == 0);                        /* nothing past ICER[7] */
    ASSERT(SCS(0x2A0) == 0);                        /* nothing past ICPR[7] */
}

TEST(systick_and_usart2_are_stopped)
{
    deinit();
    ASSERT(SCS(0x010) == 0);
    ASSERT(USART2_CR1 == 0);
}

int main(void)
{
    printf("\n=== STM32F4 deinit before the handoff ===\n");
    run_a_pending_systick_is_cleared();
    run_every_nvic_line_is_disabled_and_its_pending_bit_cleared();
    run_systick_and_usart2_are_stopped();
    printf("\n  %d/%d passed\n\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
