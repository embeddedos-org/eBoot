// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_am64x_watchdog.c
 * @brief AM64x: the watchdog is the AM64x RTI0, and a feed reaches its key.
 *
 * The port wrote the feed sequence to offset 0x98, the watchdog status
 * register, instead of 0x9C, the key register. Stage-0 starts the watchdog,
 * so nothing could then stop it from expiring. The base address was also not
 * the one of the RTI0 module on this SoC.
 *
 * board_am64x.c is included with AM64X_RTI0_BASE pointed at a RAM array, so
 * the shipping code runs and each register it writes can be read back. RAM
 * keeps the last value only: the first half of the sequence is not visible.
 */

#include "board_am64x.h"

enum { SHIPPED_RTI0_BASE = AM64X_RTI0_BASE };

static uint32_t rti_regs[64];
#undef AM64X_RTI0_BASE
#define AM64X_RTI0_BASE ((uintptr_t)rti_regs)

#include "../../boards/am64x/board_am64x.c"

#include <stdio.h>
#include <stdlib.h>

#define REG(offset) rti_regs[(offset) / 4]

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

/* Linux arch/arm64/boot/dts/ti/k3-am64-main.dtsi: watchdog@e000000. */
TEST(the_base_is_the_am64x_rti0)
{
    ASSERT(SHIPPED_RTI0_BASE == 0x0E000000);
}

TEST(init_writes_the_enable_key_to_dwdctrl)
{
    memset(rti_regs, 0, sizeof(rti_regs));
    board_am64x_get_ops()->watchdog_init(8000);
    ASSERT(REG(0x90) == 0xA98559DAu);
}

TEST(feed_writes_the_key_register_and_not_the_status_register)
{
    memset(rti_regs, 0, sizeof(rti_regs));
    board_am64x_get_ops()->watchdog_feed();
    ASSERT(REG(0x9C) == 0xA35Cu);
    ASSERT(REG(0x98) == 0);
}

int main(void)
{
    printf("\n=== AM64x watchdog registers ===\n");
    run_the_base_is_the_am64x_rti0();
    run_init_writes_the_enable_key_to_dwdctrl();
    run_feed_writes_the_key_register_and_not_the_status_register();
    printf("\n  %d/%d passed\n\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
