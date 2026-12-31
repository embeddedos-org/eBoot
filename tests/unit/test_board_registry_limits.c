// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_board_registry_limits.c
 * @brief Board registry: a full table, no detected board, and the macro
 *
 * test_board_registry.c covers registration, lookup and a successful detect().
 * This suite covers the paths that need a registry in a known state. The
 * registry has no reset, so hal/board_registry.c is compiled into this file and
 * its counter is set back between tests.
 */

/* board_registry.c, not a model of it. */
#include "../../hal/board_registry.c"

#include <stdio.h>
#include <stdlib.h>

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) \
    static void name(void); \
    static void run_##name(void) { \
        printf("  %-58s ", #name); \
        tests_run++; \
        board_count = 0; \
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

static const eos_board_ops_t ops_a = { .flash_base = 0x08000000 };
static const eos_board_ops_t ops_b = { .flash_base = 0x20000000 };
static const eos_board_ops_t *get_ops_a(void) { return &ops_a; }
static const eos_board_ops_t *get_ops_b(void) { return &ops_b; }
static const eos_board_ops_t *get_no_ops(void) { return NULL; }
static bool yes(void) { return true; }
static bool no(void) { return false; }

EBOOT_REGISTER_BOARD("by-macro", EOS_PLATFORM_ARM_CM4, 0x1234, get_ops_b, no)

/* What the constructor had registered when main() started. */
static uint32_t count_at_start;
static const eos_board_info_t *first_at_start;

TEST(the_macro_describes_the_board_and_registers_it_before_main)
{
    const eos_board_info_t *info = &_board_info_get_ops_b;
    ASSERT(strcmp(info->name, "by-macro") == 0);
    ASSERT(info->platform == EOS_PLATFORM_ARM_CM4);
    ASSERT(info->board_id == 0x1234);
    ASSERT(info->get_ops == get_ops_b);
    ASSERT(info->detect == no);
#if defined(__GNUC__) || defined(__clang__)
    ASSERT(count_at_start == 1);
    ASSERT(first_at_start == info);
#else
    ASSERT(count_at_start == 0);    /* no constructors: registered by hand */
#endif
}

TEST(a_full_registry_refuses_one_more_board)
{
    static char names[EOS_MAX_BOARDS + 1][16];
    static eos_board_info_t boards[EOS_MAX_BOARDS + 1];

    for (int i = 0; i <= EOS_MAX_BOARDS; i++) {
        snprintf(names[i], sizeof(names[i]), "board-%d", i);
        boards[i].name = names[i];
        boards[i].get_ops = get_ops_a;
        ASSERT(eos_board_register(&boards[i]) ==
               (i < EOS_MAX_BOARDS ? EOS_OK : EOS_ERR_FULL));
    }
    ASSERT(eos_board_count() == EOS_MAX_BOARDS);
    ASSERT(eos_board_find(names[EOS_MAX_BOARDS - 1]) == &boards[EOS_MAX_BOARDS - 1]);
    ASSERT(eos_board_find(names[EOS_MAX_BOARDS]) == NULL);
}

TEST(an_empty_registry_detects_and_activates_nothing)
{
    ASSERT(eos_board_detect() == NULL);
    ASSERT(eos_board_activate_auto() == EOS_ERR_NO_IMAGE);
}

static const eos_board_info_t undetected = {
    .name = "undetected", .get_ops = get_ops_a, .detect = no };
static const eos_board_info_t without_detect = {
    .name = "without-detect", .get_ops = get_ops_b, .detect = NULL };
static const eos_board_info_t detected = {
    .name = "detected", .get_ops = get_ops_b, .detect = yes };
static const eos_board_info_t without_ops = {
    .name = "without-ops", .get_ops = get_no_ops, .detect = yes };

TEST(when_no_board_is_detected_the_first_one_is_used)
{
    ASSERT(eos_board_register(&undetected) == EOS_OK);
    ASSERT(eos_board_register(&without_detect) == EOS_OK);
    ASSERT(eos_board_detect() == &undetected);
    ASSERT(eos_board_activate_auto() == EOS_OK);
    ASSERT(eos_hal_get_ops() == &ops_a);
}

TEST(activate_auto_uses_the_detected_board)
{
    ASSERT(eos_board_register(&undetected) == EOS_OK);
    ASSERT(eos_board_register(&detected) == EOS_OK);
    ASSERT(eos_board_activate_auto() == EOS_OK);
    ASSERT(eos_hal_get_ops() == &ops_b);
}

TEST(a_board_without_ops_is_refused_and_the_hal_is_left_alone)
{
    ASSERT(eos_board_register(&without_ops) == EOS_OK);
    eos_hal_init(&ops_a);
    ASSERT(eos_board_activate("without-ops") == EOS_ERR_GENERIC);
    ASSERT(eos_board_activate_auto() == EOS_ERR_GENERIC);
    ASSERT(eos_hal_get_ops() == &ops_a);
}

int main(void)
{
    count_at_start = board_count;
    first_at_start = registry[0];

    printf("\n=== board registry limits ===\n");
    run_the_macro_describes_the_board_and_registers_it_before_main();
    run_a_full_registry_refuses_one_more_board();
    run_an_empty_registry_detects_and_activates_nothing();
    run_when_no_board_is_detected_the_first_one_is_used();
    run_activate_auto_uses_the_detected_board();
    run_a_board_without_ops_is_refused_and_the_hal_is_left_alone();
    printf("\n  %d/%d passed\n\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
