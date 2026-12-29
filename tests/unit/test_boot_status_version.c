// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_boot_status_version.c
 * @brief The boot status shows the project version
 */

#include "eos_boot_menu.h"
#include "eos_hal.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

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

static char sent[512];
static size_t sent_len;

static int sim_uart_send(const void *buf, size_t len)
{
    if (len >= sizeof(sent) - sent_len) return EOS_ERR_FULL;
    memcpy(&sent[sent_len], buf, len);
    sent_len += len;
    sent[sent_len] = '\0';
    return EOS_OK;
}

TEST(test_status_prints_the_project_version)
{
    static const eos_board_ops_t ops = { .uart_send = sim_uart_send };

    eos_hal_init(&ops);
    eos_boot_menu_print_status(0);
    ASSERT(strstr(sent, "eBootloader v" EXPECTED_VERSION "\r\n") != NULL);
}

int main(void)
{
    printf("=== eBootloader: Boot Status Version ===\n\n");

    run_test_status_prints_the_project_version();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
