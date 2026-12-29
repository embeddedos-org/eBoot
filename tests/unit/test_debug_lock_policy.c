// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_debug_lock_policy.c
 * @brief eos_debug_lock_apply() under each build-time policy
 *
 * EBLDR_DEBUG_LOCK_POLICY and EBLDR_DEBUG_BUILD are fixed when
 * core/debug_lock.c is compiled, so one library build can only show one
 * policy. This suite includes the source once per combination, with its
 * public functions renamed, and checks which of them reach the HAL.
 */

#include "eos_debug_lock.h"
#include "eos_hal.h"
#include <stdio.h>
#include <stdlib.h>

#undef EBLDR_DEBUG_BUILD

/* No policy defined: the default. */
#define eos_debug_lock_apply  apply_default
#define eos_debug_lock_verify verify_default
#define eos_debug_is_attached attached_default
#include "../../core/debug_lock.c"
#undef eos_debug_lock_apply
#undef eos_debug_lock_verify
#undef eos_debug_is_attached
#undef EBLDR_DEBUG_LOCK_POLICY
#undef EBLDR_DEBUG_BUILD

#define eos_debug_lock_apply  apply_always
#define eos_debug_lock_verify verify_always
#define eos_debug_is_attached attached_always
#define EBLDR_DEBUG_LOCK_POLICY EOS_DEBUG_LOCK_ALWAYS
#include "../../core/debug_lock.c"
#undef eos_debug_lock_apply
#undef eos_debug_lock_verify
#undef eos_debug_is_attached
#undef EBLDR_DEBUG_LOCK_POLICY
#undef EBLDR_DEBUG_BUILD

#define eos_debug_lock_apply  apply_production
#define eos_debug_lock_verify verify_production
#define eos_debug_is_attached attached_production
#define EBLDR_DEBUG_LOCK_POLICY EOS_DEBUG_LOCK_PRODUCTION
#include "../../core/debug_lock.c"
#undef eos_debug_lock_apply
#undef eos_debug_lock_verify
#undef eos_debug_is_attached
#undef EBLDR_DEBUG_LOCK_POLICY
#undef EBLDR_DEBUG_BUILD

#define eos_debug_lock_apply  apply_never
#define eos_debug_lock_verify verify_never
#define eos_debug_is_attached attached_never
#define EBLDR_DEBUG_LOCK_POLICY EOS_DEBUG_LOCK_NEVER
#include "../../core/debug_lock.c"
#undef eos_debug_lock_apply
#undef eos_debug_lock_verify
#undef eos_debug_is_attached
#undef EBLDR_DEBUG_LOCK_POLICY
#undef EBLDR_DEBUG_BUILD

/* The same policies in a debug build. */
#define eos_debug_lock_apply  apply_always_dbg
#define eos_debug_lock_verify verify_always_dbg
#define eos_debug_is_attached attached_always_dbg
#define EBLDR_DEBUG_LOCK_POLICY EOS_DEBUG_LOCK_ALWAYS
#define EBLDR_DEBUG_BUILD
#include "../../core/debug_lock.c"
#undef eos_debug_lock_apply
#undef eos_debug_lock_verify
#undef eos_debug_is_attached
#undef EBLDR_DEBUG_LOCK_POLICY
#undef EBLDR_DEBUG_BUILD

#define eos_debug_lock_apply  apply_production_dbg
#define eos_debug_lock_verify verify_production_dbg
#define eos_debug_is_attached attached_production_dbg
#define EBLDR_DEBUG_LOCK_POLICY EOS_DEBUG_LOCK_PRODUCTION
#define EBLDR_DEBUG_BUILD
#include "../../core/debug_lock.c"
#undef eos_debug_lock_apply
#undef eos_debug_lock_verify
#undef eos_debug_is_attached
#undef EBLDR_DEBUG_LOCK_POLICY
#undef EBLDR_DEBUG_BUILD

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

static int lock_rc;
static int lock_calls;

static int sim_debug_lock(void)
{
    lock_calls++;
    return lock_rc;
}

static const eos_board_ops_t lockable_board = { .debug_lock = sim_debug_lock };
static const eos_board_ops_t plain_board = { .debug_lock = NULL };

/* Run one variant on a board whose lock works; report how often it locked. */
static int locks_taken(int (*apply)(void))
{
    lock_rc = EOS_OK;
    lock_calls = 0;
    eos_hal_init(&lockable_board);
    ASSERT(apply() == EOS_OK);
    return lock_calls;
}

TEST(test_always_locks_in_every_build)
{
    ASSERT(locks_taken(apply_always) == 1);
    ASSERT(locks_taken(apply_always_dbg) == 1);
}

TEST(test_production_locks_except_in_a_debug_build)
{
    ASSERT(locks_taken(apply_production) == 1);
    ASSERT(locks_taken(apply_production_dbg) == 0);
}

TEST(test_never_does_not_lock)
{
    ASSERT(locks_taken(apply_never) == 0);
}

TEST(test_default_policy_is_production)
{
    ASSERT(locks_taken(apply_default) == 1);
}

/* The caller must see a lock that failed, and a board that cannot lock. */
TEST(test_a_failed_lock_is_returned)
{
    lock_calls = 0;
    lock_rc = EOS_ERR_FLASH;
    eos_hal_init(&lockable_board);
    ASSERT(apply_production() == EOS_ERR_FLASH);
    ASSERT(lock_calls == 1);

    eos_hal_init(&plain_board);
    ASSERT(apply_production() == EOS_ERR_NOT_SUPPORTED);
    ASSERT(apply_never() == EOS_OK);
}

int main(void)
{
    printf("=== eBootloader: Debug Lock Policy Tests ===\n\n");

    run_test_always_locks_in_every_build();
    run_test_production_locks_except_in_a_debug_build();
    run_test_never_does_not_lock();
    run_test_default_policy_is_production();
    run_test_a_failed_lock_is_returned();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
