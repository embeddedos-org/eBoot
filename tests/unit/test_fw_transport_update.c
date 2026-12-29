// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_fw_transport_update.c
 * @brief eos_fw_transport_update(), and how an XMODEM transfer is refused.
 *
 * The wrapper is what an application calls: init, begin, receive, finalize,
 * deinit. test_fw_transport.c drives receive() directly, so nothing checked
 * what the wrapper does when one of the steps fails.
 */

#include "eos_fw_transport.h"
#include "eos_fw_update.h"
#include "eos_hal.h"
#include "eos_image.h"
#include "eos_bootctl.h"
#include "eos_crypto_boot.h"
#include "eos_image_tlv.h"
#include "../vectors/fw_update_test_sigs.h"
#include "eos_crc32_buf.h"
#include <stddef.h>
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

static int sim_uart_init(uint32_t baud) { (void)baud; return EOS_OK; }

static int sim_uart_recv(void *buf, size_t len, uint32_t timeout_ms)
{
    (void)timeout_ms;
    if (rx_pos + len > rx_len) return EOS_ERR_TIMEOUT;
    memcpy(buf, &rx_script[rx_pos], len);
    rx_pos += len;
    return EOS_OK;
}

/* The keystore takes its key from OTP slot 0; serve the public half of the
 * key the fixture is signed with. */
static int sim_otp_read(uint32_t offset, void *buf, size_t len)
{
    memset(buf, 0, len);
    if (offset == 0x100u && len == sizeof(eos_test_sig_pubkey))
        memcpy(buf, eos_test_sig_pubkey, len);
    else if (offset == 0x140u)
        memset(buf, 0xFF, len);     /* erased: no key revoked */
    return EOS_OK;
}

static int sim_monotonic_read(uint32_t *value) { *value = 0; return EOS_OK; }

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
    .otp_read            = sim_otp_read,
    .monotonic_read      = sim_monotonic_read,
    .uart_init           = sim_uart_init,
    .uart_send           = sim_uart_send,
    .uart_recv           = sim_uart_recv,
};

/* What the fake transport below does, and what it saw. */
static struct {
    int init_rc, receive_rc;
    int inits, receives, deinits;
    eos_fw_update_ctx_t *ctx;
    eos_fw_update_state_t state_at_deinit;
} fake;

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
    memset(&fake, 0, sizeof(fake));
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

/* ---- Signed container ----
 *
 * Byte for byte the one test_fw_transport.c builds, because it is signed by
 * the same fixture (tools/gen_fw_update_test_sigs.py): header, 256 bytes of
 * payload, and a 12-byte TLV area. */
#define CONT_PAYLOAD_LEN  256u
#define CONT_TLV_LEN      12u
#define CONT_LEN          (sizeof(eos_image_header_t) + CONT_PAYLOAD_LEN + CONT_TLV_LEN)

static uint8_t container[CONT_LEN];

static void build_container(void)
{
    eos_image_header_t hdr;
    uint8_t *payload = &container[sizeof(hdr)];
    uint8_t *tlv = payload + CONT_PAYLOAD_LEN;
    uint8_t digest[EOS_SHA256_DIGEST_SIZE];
    eos_tlv_info_t info = { EOS_TLV_INFO_MAGIC, CONT_TLV_LEN };
    eos_tlv_entry_hdr_t ent = { EOS_TLV_MIN_SEC_VER, sizeof(uint32_t) };
    uint32_t sec_ver = 5;
    uint32_t crc;

    for (size_t i = 0; i < CONT_PAYLOAD_LEN; i++)
        payload[i] = (uint8_t)(0x5A + (i & 0x1F));
    memcpy(tlv, &info, sizeof(info));
    memcpy(tlv + sizeof(info), &ent, sizeof(ent));
    memcpy(tlv + sizeof(info) + sizeof(ent), &sec_ver, sizeof(sec_ver));

    memset(&hdr, 0, sizeof(hdr));
    hdr.magic       = EOS_IMG_MAGIC;
    hdr.hdr_version = EOS_IMAGE_HDR_VERSION;
    hdr.hdr_size    = (uint16_t)sizeof(hdr);
    hdr.image_size  = CONT_PAYLOAD_LEN;
    hdr.load_addr   = SIM_SLOT_B_ADDR;
    hdr.entry_addr  = SIM_SLOT_B_ADDR;
    hdr.sig_type    = EOS_SIG_ED25519;
    hdr.sig_len     = EOS_SIG_MAX_SIZE;
    crc = eos_crc32_buf(payload, CONT_PAYLOAD_LEN);
    memcpy(hdr.hash, &crc, sizeof(crc));
    eos_sha256(tlv, CONT_TLV_LEN, digest);
    hdr.tlv_len = CONT_TLV_LEN;
    memcpy(hdr.tlv_hash, digest, EOS_IMG_TLV_HASH_LEN);
    memcpy(hdr.signature, eos_test_sig_fw_transport_container, EOS_SIG_MAX_SIZE);
    memcpy(container, &hdr, sizeof(hdr));
}

/* Slot A active, nothing pending: what every test starts from. */
static void save_defaults(void)
{
    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    ASSERT(eos_bootctl_save(&bctl) == EOS_OK);
}

/* The control block on flash still boots Slot A and has nothing pending. */
static int no_upgrade_requested(void)
{
    eos_bootctl_t bctl;
    return eos_bootctl_load(&bctl) == EOS_OK &&
           bctl.active_slot == EOS_SLOT_A && bctl.pending_slot == EOS_SLOT_NONE;
}

static int slot_b_is_erased(void)
{
    for (size_t i = 0; i < SIM_SLOT_SIZE; i++)
        if (sim_flash[SIM_SLOT_B_ADDR + i] != 0xFF) return 0;
    return 1;
}

static int update(const eos_fw_transport_ops_t *ops, eos_slot_t slot)
{
    eos_fw_transport_t tp;
    memset(&tp, 0, sizeof(tp));
    tp.ops = ops;
    tp.timeout_ms = 10;
    return eos_fw_transport_update(&tp, slot, EOS_UPGRADE_TEST);
}

/* ---- The wrapper, over a transport whose steps can be failed ---- */

static int fake_init(eos_fw_transport_t *tp) { (void)tp; fake.inits++; return fake.init_rc; }

static int fake_receive(eos_fw_transport_t *tp, eos_fw_update_ctx_t *ctx)
{
    (void)tp;
    fake.receives++;
    fake.ctx = ctx;
    int rc = eos_fw_update_write(ctx, container, 200);
    return (rc != EOS_OK) ? rc : fake.receive_rc;
}

/* The context is a local of the wrapper, alive until it returns. */
static void fake_deinit(eos_fw_transport_t *tp)
{
    (void)tp;
    fake.deinits++;
    if (fake.ctx) fake.state_at_deinit = eos_fw_update_get_state(fake.ctx);
}

static const eos_fw_transport_ops_t fake_ops = {
    .name    = "fake",
    .type    = EOS_TRANSPORT_CUSTOM,
    .init    = fake_init,
    .deinit  = fake_deinit,
    .receive = fake_receive,
};

TEST(test_update_rejects_a_missing_transport)
{
    ASSERT(eos_fw_transport_update(NULL, EOS_SLOT_B, EOS_UPGRADE_TEST) == EOS_ERR_INVALID);
    ASSERT(update(NULL, EOS_SLOT_B) == EOS_ERR_INVALID);
}

TEST(test_failed_init_ends_the_update_before_the_slot_is_erased)
{
    save_defaults();
    sim_flash[SIM_SLOT_B_ADDR] = 0x12;
    fake.init_rc = EOS_ERR_BUSY;

    ASSERT(update(&fake_ops, EOS_SLOT_B) == EOS_ERR_BUSY);
    ASSERT(fake.inits == 1);
    ASSERT(fake.receives == 0);
    ASSERT(sim_flash[SIM_SLOT_B_ADDR] == 0x12);
}

TEST(test_refused_slot_is_not_received_and_the_transport_is_closed)
{
    save_defaults();

    ASSERT(update(&fake_ops, EOS_SLOT_A) == EOS_ERR_INVALID);
    ASSERT(fake.receives == 0);
    ASSERT(fake.deinits == 1);
}

TEST(test_failed_receive_aborts_the_update_and_closes_the_transport)
{
    build_container();
    save_defaults();
    fake.receive_rc = EOS_ERR_TIMEOUT;
    fake.state_at_deinit = EOS_FW_STATE_ERROR;

    ASSERT(update(&fake_ops, EOS_SLOT_B) == EOS_ERR_TIMEOUT);
    ASSERT(fake.deinits == 1);
    ASSERT(fake.state_at_deinit == EOS_FW_STATE_IDLE);
    ASSERT(no_upgrade_requested());
}

/* A transport that reports success for half an image does not install it. */
TEST(test_incomplete_image_is_not_installed)
{
    build_container();
    save_defaults();

    ASSERT(update(&fake_ops, EOS_SLOT_B) == EOS_ERR_INVALID);
    ASSERT(fake.deinits == 1);
    ASSERT(no_upgrade_requested());
}

/* ---- The wrapper over XMODEM ---- */

static void push_container(size_t blocks)
{
    for (size_t i = 0; i < blocks; i++) {
        size_t off = i * BLOCK;
        size_t n = (CONT_LEN - off < BLOCK) ? CONT_LEN - off : BLOCK;
        push_block((uint8_t)(i + 1), &container[off], n, 0);
    }
}

static size_t tx_count(uint8_t b)
{
    size_t n = 0;
    for (size_t i = 0; i < tx_len; i++) n += (tx_capture[i] == b);
    return n;
}

TEST(test_bad_signature_is_reported_and_not_installed)
{
    build_container();
    save_defaults();
    container[offsetof(eos_image_header_t, signature)] ^= 0x01;
    push_container(4);
    push_byte(EOT);

    ASSERT(update(eos_fw_transport_uart_xmodem(), EOS_SLOT_B) == EOS_ERR_SIGNATURE);
    ASSERT(rx_pos == rx_len);
    ASSERT(no_upgrade_requested());
}

TEST(test_xmodem_can_ends_the_transfer)
{
    build_container();
    save_defaults();
    push_container(1);
    push_byte(CAN);
    push_byte(EOT);

    ASSERT(update(eos_fw_transport_uart_xmodem(), EOS_SLOT_B) == EOS_ERR_GENERIC);
    ASSERT(rx_pos == rx_len - 1);       /* nothing is read after the CAN */
    ASSERT(no_upgrade_requested());
}

TEST(test_xmodem_block_with_a_bad_crc_is_nakd_and_not_written)
{
    build_container();
    save_defaults();
    push_block(1, container, BLOCK, 0x01);

    ASSERT(update(eos_fw_transport_uart_xmodem(), EOS_SLOT_B) == EOS_ERR_TIMEOUT);
    ASSERT(tx_count(NAK) == 1);
    ASSERT(tx_count(ACK) == 0);
    ASSERT(slot_b_is_erased());
}

/* The resent block is taken, and the update runs to a pending test boot.
 * Last: eos_fw_request_upgrade() keeps the control block it saved in RAM. */
TEST(test_xmodem_resent_block_completes_the_update)
{
    eos_bootctl_t bctl;

    build_container();
    save_defaults();
    push_block(1, container, BLOCK, 0x01);
    push_container(4);
    push_byte(EOT);

    ASSERT(update(eos_fw_transport_uart_xmodem(), EOS_SLOT_B) == EOS_OK);
    ASSERT(tx_count(NAK) == 1);
    ASSERT(memcmp(&sim_flash[SIM_SLOT_B_ADDR], container, CONT_LEN) == 0);
    ASSERT(eos_bootctl_load(&bctl) == EOS_OK);
    ASSERT(bctl.active_slot == EOS_SLOT_A);
    ASSERT(bctl.pending_slot == EOS_SLOT_B);
    ASSERT(bctl.flags & EOS_FLAG_UPGRADE_PENDING);
}

int main(void)
{
    printf("=== eBootloader: Firmware Transport Update Session ===\n\n");

    run_test_update_rejects_a_missing_transport();
    run_test_failed_init_ends_the_update_before_the_slot_is_erased();
    run_test_refused_slot_is_not_received_and_the_transport_is_closed();
    run_test_failed_receive_aborts_the_update_and_closes_the_transport();
    run_test_incomplete_image_is_not_installed();
    run_test_bad_signature_is_reported_and_not_installed();
    run_test_xmodem_can_ends_the_transfer();
    run_test_xmodem_block_with_a_bad_crc_is_nakd_and_not_written();
    run_test_xmodem_resent_block_completes_the_update();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
