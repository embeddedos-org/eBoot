// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_power_dump.c
 * @brief eos_power_dump() names the reset cause it was given
 *
 * core/power_init.c is #included with printf() redirected, so this suite does
 * not link eboot_core, which has its own copy.
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/* The dump prints with printf(); collect its output instead. */
static char captured[512];

static int capture_printf(const char *fmt, ...)
{
    size_t used = strlen(captured);
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(captured + used, sizeof(captured) - used, fmt, ap);
    va_end(ap);
    return n;
}

#define printf capture_printf
#include "../../core/power_init.c"
#undef printf

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) \
    static void name(void); \
    static void run_##name(void) { \
        printf("  %-50s ", #name); \
        tests_run++; \
        name(); \
        tests_passed++; \
        printf("[PASS]\n"); \
    } \
    static void name(void)

#define ASSERT(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while(0)

static void check_label(eos_reset_reason_t reason, const char *label)
{
    eos_power_ctx_t pwr;
    char expected[32];

    memset(&pwr, 0, sizeof(pwr));
    pwr.last_reset = reason;
    captured[0] = '\0';
    eos_power_dump(&pwr);

    snprintf(expected, sizeof(expected), "reset=%s ", label);
    ASSERT(strstr(captured, expected) != NULL);
}

TEST(test_every_reset_reason_prints_its_own_name)
{
    check_label(EOS_RESET_POWER_ON, "POWER_ON");
    check_label(EOS_RESET_WATCHDOG, "WATCHDOG");
    check_label(EOS_RESET_SOFTWARE, "SOFTWARE");
    check_label(EOS_RESET_PIN,      "PIN");
    check_label(EOS_RESET_BROWNOUT, "BROWNOUT");
    check_label(EOS_RESET_LOCKUP,   "LOCKUP");
    check_label(EOS_RESET_UNKNOWN,  "UNKNOWN");
}

int main(void)
{
    printf("=== eBootloader: Power Dump Labels ===\n\n");

    run_test_every_reset_reason_prints_its_own_name();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
