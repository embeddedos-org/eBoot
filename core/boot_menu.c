// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file boot_menu.c
 * @brief Interactive UART-based boot menu
 */

#include "eos_boot_menu.h"
#include "eos_hal.h"
#include "eos_bootctl.h"
#include <string.h>

/* eos_hal_uart_write()/eos_hal_uart_read() are compatibility macros over the
 * HAL's single-UART API (eos_hal_uart_send()/eos_hal_uart_recv()), so they
 * expand without their port argument and it reads as unused under -Wextra.
 * The parameter is kept because eos_boot_menu_config_t carries a uart_port and
 * the board ports address one; it starts being honoured the moment the HAL
 * grows a per-port call. */
static void uart_puts(uint8_t port, const char *str)
{
    (void)port;
    eos_hal_uart_write(port, (const uint8_t *)str, strlen(str));
}

static int uart_getc(uint8_t port, uint32_t timeout_ms)
{
    (void)port;
    uint8_t ch;
    int rc = eos_hal_uart_read(port, &ch, 1, timeout_ms);
    return (rc == EOS_OK) ? (int)ch : -1;
}

/* Stage-0 starts an 8 s watchdog, so a longer menu wait has to feed it. */
#define MENU_WAIT_SLICE_MS 1000u

/* Wait for a menu key. Any other byte (a stray CR/LF, line noise) is dropped
 * and the wait goes on for the time that is left. */
static int wait_for_choice(uint8_t port, uint32_t timeout_ms)
{
    uint32_t left = timeout_ms;

    do {
        uint32_t slice = (left < MENU_WAIT_SLICE_MS) ? left : MENU_WAIT_SLICE_MS;
        uint32_t start = eos_hal_get_tick_ms();

        eos_hal_watchdog_feed();
        int ch = uart_getc(port, slice);
        if (ch >= '1' && ch <= '7')
            return ch;

        uint32_t used = eos_hal_get_tick_ms() - start;
        /* Always make progress, also on a board whose tick does not move. */
        if (used == 0)
            used = (ch < 0) ? slice : 1;
        left = (used < left) ? left - used : 0;
    } while (left > 0);

    return -1;
}

void eos_boot_menu_print_status(uint8_t uart_port)
{
    uart_puts(uart_port, "\r\n=== eBootloader Status ===\r\n");
    uart_puts(uart_port, "  Firmware: eBootloader v0.3.0\r\n");
    uart_puts(uart_port, "==========================\r\n");
}

eos_menu_choice_t eos_boot_menu_run(const eos_boot_menu_config_t *cfg)
{
    if (!cfg) return EOS_MENU_TIMEOUT;

    uint8_t port = cfg->uart_port;

    uart_puts(port, "\r\n");
    uart_puts(port, "╔══════════════════════════════╗\r\n");
    uart_puts(port, "║      eBootloader Menu        ║\r\n");
    uart_puts(port, "╠══════════════════════════════╣\r\n");
    uart_puts(port, "║  1. Boot Default             ║\r\n");
    uart_puts(port, "║  2. Boot Slot A              ║\r\n");
    uart_puts(port, "║  3. Boot Slot B              ║\r\n");
    uart_puts(port, "║  4. Recovery Mode            ║\r\n");
    uart_puts(port, "║  5. Run Diagnostics          ║\r\n");
    uart_puts(port, "║  6. View Boot Log            ║\r\n");
    uart_puts(port, "║  7. Reboot                   ║\r\n");
    uart_puts(port, "╚══════════════════════════════╝\r\n");
    uart_puts(port, "Select [1-7]: ");

    int ch = wait_for_choice(port, cfg->timeout_ms);

    switch (ch) {
        case '1': return EOS_MENU_BOOT_DEFAULT;
        case '2': return EOS_MENU_BOOT_SLOT_A;
        case '3': return EOS_MENU_BOOT_SLOT_B;
        case '4': return EOS_MENU_RECOVERY;
        case '5': return EOS_MENU_DIAGNOSTICS;
        case '6': return EOS_MENU_VIEW_LOG;
        case '7': return EOS_MENU_REBOOT;
        default:  return EOS_MENU_TIMEOUT;
    }
}
