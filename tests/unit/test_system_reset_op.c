// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_system_reset_op.c
 * @brief Reset requests reach the board and a halt does not
 *
 * A request that is not honoured spins forever, so the registration in
 * tests/CMakeLists.txt gives this suite a timeout.
 */

#include "eos_runtime_svc.h"
#include "eos_power.h"
#include "eos_hal.h"
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#if defined(__unix__) || defined(__APPLE__)
#include <signal.h>
#include <unistd.h>
#endif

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

static jmp_buf reset_jmp;

static void sim_system_reset(void)
{
    longjmp(reset_jmp, 1);
}

static const eos_board_ops_t ops = { .system_reset = sim_system_reset };

TEST(test_cold_reset_calls_the_board_op)
{
    eos_hal_init(&ops);
    if (setjmp(reset_jmp) == 0) {
        eos_rtsvc_reset_system(EOS_RESET_COLD);
        ASSERT(!"reset returned");
    }
}

TEST(test_power_reset_calls_the_board_op)
{
    eos_hal_init(&ops);
    if (setjmp(reset_jmp) == 0) {
        (void)eos_power_system_reset();
        ASSERT(!"reset returned");
    }
}

#if defined(__unix__) || defined(__APPLE__)
static sigjmp_buf halt_jmp;

static void on_alarm(int sig)
{
    (void)sig;
    siglongjmp(halt_jmp, 1);
}

static void sim_unexpected_reset(void)
{
    ASSERT(!"a halt request reset the device");
}
#endif

TEST(test_halt_does_not_reset)
{
#if defined(__unix__) || defined(__APPLE__)
    static const eos_board_ops_t halt_ops = {
        .system_reset = sim_unexpected_reset
    };

    eos_hal_init(&halt_ops);
    signal(SIGALRM, on_alarm);
    if (sigsetjmp(halt_jmp, 1) == 0) {
        alarm(1);
        eos_rtsvc_reset_system(EOS_RESET_HALT);
        ASSERT(!"halt returned");
    }
#else
    printf("(skipped: needs SIGALRM) ");
#endif
}

int main(void)
{
    printf("=== eBootloader: Reset Requests ===\n\n");

    run_test_cold_reset_calls_the_board_op();
    run_test_power_reset_calls_the_board_op();
    run_test_halt_does_not_reset();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
