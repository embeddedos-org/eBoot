// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_stm32f4_reset_reason.c
 * @brief STM32F4: a power-on or brown-out is not reported as a pin reset.
 *
 * RCC_CSR reads 0x0E000000 after a power-on: PORRSTF, PINRSTF and BORRSTF
 * together. The port tested PINRSTF before BORRSTF and never looked at
 * PORRSTF, so a power-on was reported as a pin reset. WWDGRSTF was not
 * tested either, and LPWRRSTF was reported as a lockup.
 *
 * board_stm32f4.c is compiled on host with the RCC registers at a RAM array.
 */

#include "board_stm32f4.h"
#include "eos_hal.h"
#include <stdio.h>
#include <stdlib.h>

uint8_t eboot_test_otp_window[STM32F4_OTP_SIZE];
uint32_t eboot_test_flash_regs[8];
uint32_t eboot_test_rcc_regs[0x80 / 4];

/* Flag positions: RCC_CSR_*_Pos in ST's stm32f407xx.h. */
#define BORRSTF  (1u << 25)
#define PINRSTF  (1u << 26)
#define PORRSTF  (1u << 27)
#define SFTRSTF  (1u << 28)
#define IWDGRSTF (1u << 29)
#define WWDGRSTF (1u << 30)
#define LPWRRSTF (1u << 31)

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

static eos_reset_reason_t reason_for(uint32_t csr)
{
    eboot_test_rcc_regs[0x74 / 4] = csr;
    return board_get_ops()->get_reset_reason();
}

TEST(the_documented_reset_value_is_a_power_on)
{
    ASSERT(reason_for(0x0E000000u) == EOS_RESET_POWER_ON);
    ASSERT(reason_for(PORRSTF | PINRSTF) == EOS_RESET_POWER_ON);
}

TEST(a_brown_out_is_reported_with_the_pin_flag_set)
{
    ASSERT(reason_for(BORRSTF | PINRSTF) == EOS_RESET_BROWNOUT);
}

TEST(the_pin_flag_alone_is_a_pin_reset)
{
    ASSERT(reason_for(PINRSTF) == EOS_RESET_PIN);
}

TEST(both_watchdogs_are_reported)
{
    ASSERT(reason_for(IWDGRSTF | PINRSTF) == EOS_RESET_WATCHDOG);
    ASSERT(reason_for(WWDGRSTF | PINRSTF) == EOS_RESET_WATCHDOG);
}

TEST(a_software_reset_is_reported)
{
    ASSERT(reason_for(SFTRSTF | PINRSTF) == EOS_RESET_SOFTWARE);
}

TEST(a_low_power_reset_is_not_a_lockup)
{
    ASSERT(reason_for(LPWRRSTF | PINRSTF) == EOS_RESET_UNKNOWN);
}

int main(void)
{
    printf("\n=== STM32F4 reset reason ===\n");
    run_the_documented_reset_value_is_a_power_on();
    run_a_brown_out_is_reported_with_the_pin_flag_set();
    run_the_pin_flag_alone_is_a_pin_reset();
    run_both_watchdogs_are_reported();
    run_a_software_reset_is_reported();
    run_a_low_power_reset_is_not_a_lockup();
    printf("\n  %d/%d passed\n\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
