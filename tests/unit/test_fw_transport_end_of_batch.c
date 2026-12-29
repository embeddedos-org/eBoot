// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_fw_transport_end_of_batch.c
 * @brief The exchange that ends a YMODEM batch, after the image has arrived.
 *
 * EOT is answered with ACK and 'C'. The sender then sends an empty block 0
 * and waits for its ACK. The receiver used to return right after the 'C',
 * so that block was never read and the sender reported a failed transfer
 * for an image that had been received.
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

/* Longest timeout asked for once the image was complete. */
static size_t   end_starts_at;
static uint32_t end_max_timeout;

static int sim_uart_recv(void *buf, size_t len, uint32_t timeout_ms)
{
    if (rx_pos >= end_starts_at && timeout_ms > end_max_timeout)
        end_max_timeout = timeout_ms;
    if (rx_pos + len > rx_len) return EOS_ERR_TIMEOUT;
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
    end_starts_at = 0;
    end_max_timeout = 0;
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

/* Everything up to and including the first EOT. */
static void push_transfer(void)
{
    build_image();
    push_header("fw.bin", "256");
    push_block(1, image, BLOCK, 0);
    push_block(2, &image[BLOCK], BLOCK, 0);
    push_byte(EOT);
    end_starts_at = rx_len;
}

static int receive(void)
{
    eos_fw_update_ctx_t ctx;
    eos_fw_transport_t tp;

    memset(&tp, 0, sizeof(tp));
    tp.ops = eos_fw_transport_uart_ymodem();
    tp.timeout_ms = 60000;
    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_B) == EOS_OK);
    return tp.ops->receive(&tp, &ctx);
}

/* The replies end with exactly these bytes. */
static int tx_ends_with(const uint8_t *tail, size_t n)
{
    return tx_len >= n && memcmp(&tx_capture[tx_len - n], tail, n) == 0;
}

TEST(test_empty_block_0_after_eot_is_read_and_acknowledged)
{
    static const uint8_t tail[] = { ACK, 'C', ACK };

    push_transfer();
    push_block(0, NULL, 0, 0);

    ASSERT(receive() == EOS_OK);
    ASSERT(rx_pos == rx_len);
    ASSERT(tx_ends_with(tail, sizeof(tail)));
    ASSERT(memcmp(&sim_flash[SIM_SLOT_B_ADDR], image, IMAGE_LEN) == 0);
}

/* The first answer to EOT was lost: the sender repeats EOT. */
TEST(test_repeated_eot_is_answered_again)
{
    static const uint8_t tail[] = { ACK, 'C', ACK, 'C', ACK };

    push_transfer();
    push_byte(EOT);
    push_block(0, NULL, 0, 0);

    ASSERT(receive() == EOS_OK);
    ASSERT(rx_pos == rx_len);
    ASSERT(tx_ends_with(tail, sizeof(tail)));
}

TEST(test_damaged_final_block_is_nakd_and_its_retry_acknowledged)
{
    static const uint8_t tail[] = { ACK, 'C', NAK, ACK };

    push_transfer();
    push_block(0, NULL, 0, 0x01);
    push_block(0, NULL, 0, 0);

    ASSERT(receive() == EOS_OK);
    ASSERT(rx_pos == rx_len);
    ASSERT(tx_ends_with(tail, sizeof(tail)));
}

/* A sender that stops after EOT costs a short wait, not timeout_ms, and the
 * image it delivered stays delivered. */
TEST(test_missing_final_block_is_not_an_error)
{
    static const uint8_t tail[] = { ACK, 'C' };

    push_transfer();

    ASSERT(receive() == EOS_OK);
    ASSERT(end_max_timeout > 0 && end_max_timeout <= 1000);
    ASSERT(tx_ends_with(tail, sizeof(tail)));
}

/* A second file is not received, so its header must not be acknowledged. */
TEST(test_second_file_of_a_batch_is_cancelled)
{
    static const uint8_t tail[] = { ACK, 'C', CAN };

    push_transfer();
    push_header("other.bin", "256");

    ASSERT(receive() == EOS_OK);
    ASSERT(tx_ends_with(tail, sizeof(tail)));
    ASSERT(memcmp(&sim_flash[SIM_SLOT_B_ADDR], image, IMAGE_LEN) == 0);
}

/* A peer that never finishes the exchange cannot hold the receiver. */
TEST(test_endless_eot_is_bounded)
{
    push_transfer();
    for (int i = 0; i < 100; i++) push_byte(EOT);

    ASSERT(receive() == EOS_OK);
    ASSERT(rx_pos < rx_len);
}

/* A short image is still an error, and is not closed as a good batch. */
TEST(test_incomplete_image_does_not_reach_the_final_exchange)
{
    build_image();
    push_header("fw.bin", "256");
    push_block(1, image, BLOCK, 0);
    push_byte(EOT);
    size_t eot_end = rx_len;
    push_block(0, NULL, 0, 0);

    ASSERT(receive() == EOS_ERR_INVALID);
    ASSERT(rx_pos == eot_end);
}

int main(void)
{
    printf("=== eBootloader: YMODEM End of Batch ===\n\n");

    run_test_empty_block_0_after_eot_is_read_and_acknowledged();
    run_test_repeated_eot_is_answered_again();
    run_test_damaged_final_block_is_nakd_and_its_retry_acknowledged();
    run_test_missing_final_block_is_not_an_error();
    run_test_second_file_of_a_batch_is_cancelled();
    run_test_endless_eot_is_bounded();
    run_test_incomplete_image_does_not_reach_the_final_exchange();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
