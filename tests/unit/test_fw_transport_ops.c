// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_fw_transport_ops.c
 * @brief What the built-in UART transports' ops tables offer a caller.
 *
 * data_available() used to be a zero-length receive. A driver has nothing to
 * wait for in that call and returns EOS_OK, so it answered "true" on an idle
 * line and a caller that polled before receive() blocked anyway. The HAL has
 * no way to ask, so the member is NULL.
 */

#include "eos_fw_transport.h"
#include <stdio.h>
#include <stdlib.h>

static int tests_run = 0;
static int tests_passed = 0;

#define ASSERT(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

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

TEST(test_uart_transports_do_not_claim_to_poll)
{
    ASSERT(eos_fw_transport_uart_raw()->data_available == NULL);
    ASSERT(eos_fw_transport_uart_xmodem()->data_available == NULL);
    ASSERT(eos_fw_transport_uart_ymodem()->data_available == NULL);
}

TEST(test_uart_transports_offer_the_required_ops)
{
    const eos_fw_transport_ops_t *all[3];

    all[0] = eos_fw_transport_uart_raw();
    all[1] = eos_fw_transport_uart_xmodem();
    all[2] = eos_fw_transport_uart_ymodem();
    for (int i = 0; i < 3; i++) {
        ASSERT(all[i]->name != NULL);
        ASSERT(all[i]->type == (eos_transport_type_t)i);
        ASSERT(all[i]->receive != NULL);
        ASSERT(all[i]->send_status != NULL);
    }
}

int main(void)
{
    printf("=== eBootloader: Firmware Transport Ops ===\n\n");

    run_test_uart_transports_do_not_claim_to_poll();
    run_test_uart_transports_offer_the_required_ops();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
