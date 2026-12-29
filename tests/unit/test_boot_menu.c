// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_boot_menu.c
 * @brief Boot menu key wait: unknown bytes, timeout, watchdog
 */

#include "eos_boot_menu.h"
#include "eos_hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

/* ---- Scripted UART on a simulated clock ---- */

static uint32_t g_now;
static bool g_tick_frozen;
static const char *g_input;      /* bytes still to arrive */
static uint32_t g_byte_gap_ms;   /* time between two bytes */
static bool g_input_repeats;     /* never runs out: resend g_input[0] */
static uint32_t g_next_byte_at;
static uint32_t g_longest_recv;
static uint32_t g_last_feed;
static uint32_t g_longest_unfed;
static int g_recv_calls;

static uint32_t fake_tick(void) { return g_tick_frozen ? 0 : g_now; }

static void fake_feed(void)
{
    if (g_now - g_last_feed > g_longest_unfed)
        g_longest_unfed = g_now - g_last_feed;
    g_last_feed = g_now;
}

static int fake_send(const void *buf, size_t len)
{
    (void)buf;
    (void)len;
    return EOS_OK;
}

static int fake_recv(void *buf, size_t len, uint32_t timeout_ms)
{
    ASSERT(len == 1);
    ASSERT(++g_recv_calls < 100000);   /* the wait must end */
    if (timeout_ms > g_longest_recv) g_longest_recv = timeout_ms;

    if (*g_input != '\0' && g_next_byte_at <= g_now + timeout_ms) {
        if (g_next_byte_at > g_now) g_now = g_next_byte_at;
        *(char *)buf = *g_input;
        if (!g_input_repeats) g_input++;
        g_next_byte_at = g_now + g_byte_gap_ms;
        return EOS_OK;
    }
    g_now += timeout_ms;
    return EOS_ERR_TIMEOUT;
}

static const eos_board_ops_t ops = {
    .uart_send = fake_send,
    .uart_recv = fake_recv,
    .get_tick_ms = fake_tick,
    .watchdog_feed = fake_feed,
};

static eos_menu_choice_t run_menu(const char *input, uint32_t gap_ms, uint32_t timeout_ms)
{
    eos_boot_menu_config_t cfg = { .timeout_ms = timeout_ms };

    g_now = 0;
    g_input = input;
    g_byte_gap_ms = gap_ms;
    g_next_byte_at = gap_ms;
    g_longest_recv = 0;
    g_last_feed = 0;
    g_longest_unfed = 0;
    g_recv_calls = 0;
    eos_hal_init(&ops);
    return eos_boot_menu_run(&cfg);
}

TEST(test_each_key_selects_its_entry)
{
    ASSERT(run_menu("1", 10, 5000) == EOS_MENU_BOOT_DEFAULT);
    ASSERT(run_menu("2", 10, 5000) == EOS_MENU_BOOT_SLOT_A);
    ASSERT(run_menu("3", 10, 5000) == EOS_MENU_BOOT_SLOT_B);
    ASSERT(run_menu("4", 10, 5000) == EOS_MENU_RECOVERY);
    ASSERT(run_menu("5", 10, 5000) == EOS_MENU_DIAGNOSTICS);
    ASSERT(run_menu("6", 10, 5000) == EOS_MENU_VIEW_LOG);
    ASSERT(run_menu("7", 10, 5000) == EOS_MENU_REBOOT);
}

TEST(test_unknown_bytes_are_ignored)
{
    ASSERT(run_menu("\r\n3", 10, 5000) == EOS_MENU_BOOT_SLOT_B);
    ASSERT(run_menu("08x2", 700, 5000) == EOS_MENU_BOOT_SLOT_A);
}

TEST(test_silence_times_out_on_time)
{
    ASSERT(run_menu("", 0, 2500) == EOS_MENU_TIMEOUT);
    ASSERT(g_now == 2500);
    ASSERT(run_menu("", 0, 0) == EOS_MENU_TIMEOUT);
    ASSERT(g_now == 0);
}

TEST(test_unknown_bytes_do_not_extend_the_wait)
{
    g_input_repeats = true;
    ASSERT(run_menu("x", 300, 2000) == EOS_MENU_TIMEOUT);
    ASSERT(g_now == 2000);
    g_input_repeats = false;
}

TEST(test_wait_ends_when_the_tick_does_not_move)
{
    g_tick_frozen = true;
    ASSERT(run_menu("", 0, 3000) == EOS_MENU_TIMEOUT);
    ASSERT(g_now == 3000);
    g_input_repeats = true;
    ASSERT(run_menu("x", 0, 3000) == EOS_MENU_TIMEOUT);
    g_input_repeats = false;
    g_tick_frozen = false;
}

TEST(test_long_wait_feeds_the_watchdog)
{
    ASSERT(run_menu("", 0, 20000) == EOS_MENU_TIMEOUT);
    ASSERT(g_now == 20000);
    /* stage0/watchdog.c starts the watchdog with 8000 ms */
    ASSERT(g_longest_recv < 8000);
    ASSERT(g_longest_unfed < 8000);
    ASSERT(g_now - g_last_feed < 8000);
}

TEST(test_null_config_times_out)
{
    ASSERT(eos_boot_menu_run(NULL) == EOS_MENU_TIMEOUT);
}

int main(void)
{
    printf("=== eBoot: Boot menu key wait ===\n");

    run_test_each_key_selects_its_entry();
    run_test_unknown_bytes_are_ignored();
    run_test_silence_times_out_on_time();
    run_test_unknown_bytes_do_not_extend_the_wait();
    run_test_wait_ends_when_the_tick_does_not_move();
    run_test_long_wait_feeds_the_watchdog();
    run_test_null_config_times_out();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
