// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_board_config_apply.c
 * @brief eos_board_config_apply() with board ops: order, errors, find_periph
 */

#include "eos_board_config.h"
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

/* ---- Board ops that record what they were given ---- */

enum { STEP_CLOCKS = 1, STEP_MEMORY, STEP_PIN, STEP_IRQ, STEP_PERIPH };

typedef struct {
    int step;
    const void *item;
} call_t;

static call_t g_calls[16];
static int g_call_count;
static int g_fail_at;   /* 1-based call that fails, 0 = none */

static int record(int step, const void *item)
{
    ASSERT(g_call_count < (int)(sizeof(g_calls) / sizeof(g_calls[0])));
    g_calls[g_call_count].step = step;
    g_calls[g_call_count].item = item;
    g_call_count++;
    return (g_call_count == g_fail_at) ? EOS_ERR_TIMEOUT : EOS_OK;
}

static int rec_clocks(const eos_board_clock_config_t *c) { return record(STEP_CLOCKS, c); }
static int rec_memory(const eos_mem_config_t *m)         { return record(STEP_MEMORY, m); }
static int rec_pin(const eos_pin_config_t *p)            { return record(STEP_PIN, p); }
static int rec_irq(const eos_irq_config_t *i)            { return record(STEP_IRQ, i); }
static int rec_periph(const eos_periph_config_t *p)      { return record(STEP_PERIPH, p); }

static const eos_board_config_ops_t rec_ops = {
    .apply_clocks = rec_clocks,
    .apply_pin = rec_pin,
    .apply_memory = rec_memory,
    .apply_irq = rec_irq,
    .apply_periph = rec_periph,
};

/* ---- A configuration with two entries in every list ---- */

static const eos_board_clock_config_t clocks = { .sysclk_hz = 168000000 };
static const eos_mem_config_t memory[] = {
    EOS_MEM_FLASH(0x08000000, 1024 * 1024),
    EOS_MEM_RAM(0x20000000, 128 * 1024),
};
static const eos_pin_config_t pins[] = {
    EOS_PIN_UART_TX(0, 'A', 2, 7),
    EOS_PIN_UART_RX(0, 'A', 3, 7),
};
static const eos_irq_config_t irqs[] = {
    EOS_IRQ(38, 3, true),
    EOS_IRQ(15, 0, true),
};
static const eos_periph_config_t periphs[] = {
    { .type = EOS_PERIPH_CFG_UART, .index = 1, .base_addr = 0x40004400 },
    { .type = EOS_PERIPH_CFG_SPI,  .index = 0, .base_addr = 0x40013000 },
};

static const eos_board_config_t config = {
    .name = "apply-test",
    .clocks = &clocks,
    .memory = memory,       .mem_count = 2,
    .pins = pins,           .pin_count = 2,
    .irqs = irqs,           .irq_count = 2,
    .peripherals = periphs, .periph_count = 2,
};

static const call_t expected[] = {
    { STEP_CLOCKS, &clocks },
    { STEP_MEMORY, &memory[0] },  { STEP_MEMORY, &memory[1] },
    { STEP_PIN,    &pins[0] },    { STEP_PIN,    &pins[1] },
    { STEP_IRQ,    &irqs[0] },    { STEP_IRQ,    &irqs[1] },
    { STEP_PERIPH, &periphs[0] }, { STEP_PERIPH, &periphs[1] },
};
#define EXPECTED_CALLS ((int)(sizeof(expected) / sizeof(expected[0])))

static int apply(const eos_board_config_ops_t *ops, int fail_at)
{
    g_call_count = 0;
    g_fail_at = fail_at;
    eos_board_config_set_ops(ops);
    return eos_board_config_apply(&config);
}

TEST(test_every_entry_is_applied_in_order)
{
    ASSERT(apply(&rec_ops, 0) == EOS_OK);
    ASSERT(g_call_count == EXPECTED_CALLS);
    for (int i = 0; i < EXPECTED_CALLS; i++) {
        ASSERT(g_calls[i].step == expected[i].step);
        ASSERT(g_calls[i].item == expected[i].item);
    }
}

TEST(test_an_error_at_any_call_stops_the_apply)
{
    for (int fail_at = 1; fail_at <= EXPECTED_CALLS; fail_at++) {
        ASSERT(apply(&rec_ops, fail_at) == EOS_ERR_TIMEOUT);
        ASSERT(g_call_count == fail_at);
    }
}

TEST(test_missing_ops_are_skipped)
{
    static const eos_board_config_ops_t irq_only = { .apply_irq = rec_irq };

    ASSERT(apply(&irq_only, 0) == EOS_OK);
    ASSERT(g_call_count == 2);
    ASSERT(g_calls[0].item == &irqs[0]);
    ASSERT(g_calls[1].item == &irqs[1]);
}

TEST(test_find_periph_matches_type_and_index)
{
    ASSERT(apply(NULL, 0) == EOS_OK);
    ASSERT(eos_board_config_find_periph(EOS_PERIPH_CFG_UART, 1) == &periphs[0]);
    ASSERT(eos_board_config_find_periph(EOS_PERIPH_CFG_SPI, 0) == &periphs[1]);
    ASSERT(eos_board_config_find_periph(EOS_PERIPH_CFG_UART, 0) == NULL);
    ASSERT(eos_board_config_find_periph(EOS_PERIPH_CFG_I2C, 1) == NULL);
}

int main(void)
{
    printf("=== eBoot: Board config apply with ops ===\n");

    run_test_every_entry_is_applied_in_order();
    run_test_an_error_at_any_call_stops_the_apply();
    run_test_missing_ops_are_skipped();
    run_test_find_periph_matches_type_and_index();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
