// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_fw_transport_start.c
 * @brief The 'C' that asks an XMODEM or YMODEM sender to start.
 *
 * It was sent once. A sender opened a moment after the receiver never saw
 * it, both sides waited, and the update ended in EOS_ERR_TIMEOUT.
 */

#include "eos_fw_transport.h"
#include "eos_fw_update.h"
#include "eos_hal.h"
#include "eos_image.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Simulated board ---- */

#define SIM_FLASH_SIZE   (128 * 1024)
#define SIM_SLOT_SIZE    0x8000
#define SIM_SLOT_B_ADDR  0x10000

static uint8_t sim_flash[SIM_FLASH_SIZE];

static int sim_range_ok(uint32_t addr, size_t len)
{
    return len <= SIM_FLASH_SIZE && (size_t)addr <= SIM_FLASH_SIZE - len;
}

static int sim_flash_read(uint32_t addr, void *buf, size_t len)
{
    if (!sim_range_ok(addr, len)) return EOS_ERR_FLASH;
    memcpy(buf, &sim_flash[addr], len);
    return EOS_OK;
}

static int sim_flash_write(uint32_t addr, const void *buf, size_t len)
{
    if (!sim_range_ok(addr, len)) return EOS_ERR_FLASH;
    memcpy(&sim_flash[addr], buf, len);
    return EOS_OK;
}

static int sim_flash_erase(uint32_t addr, size_t len)
{
    if (!sim_range_ok(addr, len)) return EOS_ERR_FLASH;
    memset(&sim_flash[addr], 0xFF, len);
    return EOS_OK;
}

/* ---- Scripted UART ---- */

static uint8_t rx_script[2048];
static size_t  rx_len, rx_pos;
static uint8_t tx_capture[64];
static size_t  tx_len;

static int sim_uart_send(const void *buf, size_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    for (size_t i = 0; i < len && tx_len < sizeof(tx_capture); i++)
        tx_capture[tx_len++] = p[i];
    return EOS_OK;
}

/* The sender is silent for this much simulated time. A receive that asks for
 * less than is left times out and uses its timeout up. */
static uint32_t silent_ms;
static uint32_t waited_ms;
static int      uart_error;

static int sim_uart_recv(void *buf, size_t len, uint32_t timeout_ms)
{
    if (uart_error != EOS_OK) return uart_error;
    if (silent_ms > 0) {
        uint32_t step = (timeout_ms < silent_ms) ? timeout_ms : silent_ms;
        silent_ms -= step;
        waited_ms += step;
        if (silent_ms > 0) return EOS_ERR_TIMEOUT;
    }
    if (rx_pos + len > rx_len) {
        waited_ms += timeout_ms;
        return EOS_ERR_TIMEOUT;
    }
    memcpy(buf, &rx_script[rx_pos], len);
    rx_pos += len;
    return EOS_OK;
}

static const eos_board_ops_t sim_ops = {
    .flash_size          = SIM_FLASH_SIZE,
    .slot_a_addr         = 0x8000,
    .slot_a_size         = SIM_SLOT_SIZE,
    .slot_b_addr         = SIM_SLOT_B_ADDR,
    .slot_b_size         = SIM_SLOT_SIZE,
    .bootctl_addr        = 0x1000,
    .bootctl_backup_addr = 0x2000,
    .log_addr            = 0x3000,
    .flash_read          = sim_flash_read,
    .flash_write         = sim_flash_write,
    .flash_erase         = sim_flash_erase,
    .uart_send           = sim_uart_send,
    .uart_recv           = sim_uart_recv,
};

/* ---- Test harness ---- */

static int tests_run = 0;
static int tests_passed = 0;

#define ASSERT(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static void setup(void)
{
    memset(sim_flash, 0xFF, sizeof(sim_flash));
    rx_len = 0;
    rx_pos = 0;
    tx_len = 0;
    silent_ms = 0;
    waited_ms = 0;
    uart_error = EOS_OK;
    eos_hal_init(&sim_ops);
}

#define TEST(name) \
    static void name(void); \
    static void run_##name(void) { \
        setup(); \
        printf("  %-58s ", #name); \
        tests_run++; \
        name(); \
        tests_passed++; \
        printf("[PASS]\n"); \
    } \
    static void name(void)

/* ---- Frames ---- */

#define SOH    0x01
#define EOT    0x04
#define ACK    0x06
#define NAK    0x15
#define CAN    0x18
#define BLOCK  128

static void push(const void *data, size_t n)
{
    ASSERT(rx_len + n <= sizeof(rx_script));
    memcpy(&rx_script[rx_len], data, n);
    rx_len += n;
}

static void push_byte(uint8_t b) { push(&b, 1); }

/* One 128-byte block, zero-padded; crc_flip != 0 corrupts its CRC. */
static void push_block(uint8_t blk, const void *data, size_t n, uint8_t crc_flip)
{
    uint8_t body[BLOCK];
    uint16_t crc = 0;

    memset(body, 0, sizeof(body));
    if (n > 0) memcpy(body, data, n);
    for (size_t i = 0; i < BLOCK; i++) {
        crc ^= (uint16_t)(body[i] << 8);
        for (int bit = 0; bit < 8; bit++)
            crc = (uint16_t)((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    push_byte(SOH);
    push_byte(blk);
    push_byte((uint8_t)~blk);
    push(body, BLOCK);
    push_byte((uint8_t)((crc >> 8) ^ crc_flip));
    push_byte((uint8_t)(crc & 0xFF));
}

/* Two blocks: a header and the 100 payload bytes that fill the second one.
 * receive() parses the header but does not authenticate the image, so it
 * needs no signature. */
#define IMAGE_LEN  (2 * BLOCK)

static uint8_t image[IMAGE_LEN];

static void build_image(void)
{
    eos_image_header_t hdr;

    memset(&hdr, 0, sizeof(hdr));
    hdr.magic       = EOS_IMG_MAGIC;
    hdr.hdr_version = EOS_IMAGE_HDR_VERSION;
    hdr.hdr_size    = (uint16_t)sizeof(hdr);
    hdr.image_size  = (uint32_t)(IMAGE_LEN - sizeof(hdr));
    memset(image, 0xA5, sizeof(image));
    memcpy(image, &hdr, sizeof(hdr));
}

static void push_header(const char *name, const char *size)
{
    char body[BLOCK];
    size_t n = strlen(name) + 1;

    memset(body, 0, sizeof(body));
    memcpy(body, name, n);
    memcpy(&body[n], size, strlen(size));
    push_block(0, body, sizeof(body), 0);
}

static int receive(const eos_fw_transport_ops_t *ops, uint32_t timeout_ms)
{
    eos_fw_update_ctx_t ctx;
    eos_fw_transport_t tp;

    memset(&tp, 0, sizeof(tp));
    tp.ops = ops;
    tp.timeout_ms = timeout_ms;
    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_B) == EOS_OK);
    return ops->receive(&tp, &ctx);
}

/* Number of 'C' bytes the receiver sent before anything else. */
static size_t leading_c(void)
{
    size_t n = 0;
    while (n < tx_len && tx_capture[n] == 'C') n++;
    return n;
}

static int image_arrived(void)
{
    return memcmp(&sim_flash[SIM_SLOT_B_ADDR], image, IMAGE_LEN) == 0;
}

static void push_xmodem_transfer(void)
{
    build_image();
    push_block(1, image, BLOCK, 0);
    push_block(2, &image[BLOCK], BLOCK, 0);
    push_byte(EOT);
}

TEST(test_xmodem_repeats_c_until_a_late_sender_starts)
{
    push_xmodem_transfer();
    silent_ms = 7000;

    ASSERT(receive(eos_fw_transport_uart_xmodem(), 60000) == EOS_OK);
    ASSERT(leading_c() == 3);
    ASSERT(image_arrived());
}

TEST(test_ymodem_repeats_c_until_a_late_sender_starts)
{
    build_image();
    push_header("fw.bin", "256");
    push_block(1, image, BLOCK, 0);
    push_block(2, &image[BLOCK], BLOCK, 0);
    push_byte(EOT);
    silent_ms = 7000;

    ASSERT(receive(eos_fw_transport_uart_ymodem(), 60000) == EOS_OK);
    ASSERT(leading_c() == 3);
    ASSERT(image_arrived());
}

/* A sender that is already waiting sees one 'C', as before. */
TEST(test_ready_sender_gets_a_single_c)
{
    push_xmodem_transfer();

    ASSERT(receive(eos_fw_transport_uart_xmodem(), 60000) == EOS_OK);
    ASSERT(leading_c() == 1);
}

/* Repeating 'C' divides timeout_ms; it does not extend it. */
TEST(test_absent_sender_still_times_out_after_timeout_ms)
{
    ASSERT(receive(eos_fw_transport_uart_xmodem(), 10000) == EOS_ERR_TIMEOUT);
    ASSERT(waited_ms == 10000);
    ASSERT(leading_c() == 4);   /* 3 s + 3 s + 3 s + 1 s */
}

TEST(test_timeout_shorter_than_the_interval_sends_one_c)
{
    ASSERT(receive(eos_fw_transport_uart_ymodem(), 10) == EOS_ERR_TIMEOUT);
    ASSERT(waited_ms == 10);
    ASSERT(leading_c() == 1);
}

/* A glitch while the port is opened is not the start of a transfer. */
TEST(test_noise_does_not_stop_the_repeats)
{
    static const uint8_t noise[] = { 0x00, 0xFF };

    push(noise, sizeof(noise));
    ASSERT(receive(eos_fw_transport_uart_xmodem(), 9000) == EOS_ERR_TIMEOUT);
    ASSERT(rx_pos == sizeof(noise));
    ASSERT(leading_c() == 3);
}

/* Once the transfer runs, a silence in it is an error and not a new start. */
TEST(test_silence_after_the_first_block_is_not_a_restart)
{
    build_image();
    push_block(1, image, BLOCK, 0);

    ASSERT(receive(eos_fw_transport_uart_xmodem(), 60000) == EOS_ERR_TIMEOUT);
    ASSERT(tx_len == 2);
    ASSERT(tx_capture[0] == 'C' && tx_capture[1] == ACK);
}

TEST(test_uart_error_is_returned_at_once)
{
    uart_error = EOS_ERR_GENERIC;
    ASSERT(receive(eos_fw_transport_uart_xmodem(), 60000) == EOS_ERR_GENERIC);
    ASSERT(tx_len == 1);
}

int main(void)
{
    printf("=== eBootloader: XMODEM/YMODEM Start Request ===\n\n");

    run_test_xmodem_repeats_c_until_a_late_sender_starts();
    run_test_ymodem_repeats_c_until_a_late_sender_starts();
    run_test_ready_sender_gets_a_single_c();
    run_test_absent_sender_still_times_out_after_timeout_ms();
    run_test_timeout_shorter_than_the_interval_sends_one_c();
    run_test_noise_does_not_stop_the_repeats();
    run_test_silence_after_the_first_block_is_not_a_restart();
    run_test_uart_error_is_returned_at_once();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
