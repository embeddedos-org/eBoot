// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_recovery.c
 * @brief Unit tests for the recovery-mode UART protocol handler
 *
 * eos_recovery_enter() runs an infinite command loop, so the simulated
 * UART longjmp()s back to the test once the scripted input is exhausted.
 * The AUTH challenge is made deterministic (fixed RNG output) so the
 * expected HMAC-style response can be precomputed with the same SHA-256
 * primitives the bootloader itself uses.
 */

#include "eos_bootctl.h"
#include "eos_recovery.h"
#include "eos_hal.h"
#include "eos_crypto_boot.h"
#include "eos_image.h"
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include "eos_boot_log.h"

/* ---- Simulated Flash ---- */

#define SIM_FLASH_SIZE  (128 * 1024)
static uint8_t sim_flash[SIM_FLASH_SIZE];

#define SIM_BOOTCTL_ADDR        0x0000
#define SIM_BOOTCTL_BACKUP_ADDR 0x1000
#define SIM_LOG_ADDR            0x2000
#define SIM_SLOT_A_ADDR         0x4000
#define SIM_SLOT_A_SIZE         0x1000
#define SIM_SLOT_B_ADDR         0x6000
#define SIM_SLOT_B_SIZE         0x1000

static size_t verify_payload_bytes_read = 0;

static int sim_flash_read(uint32_t addr, void *buf, size_t len)
{
    if (addr + len > SIM_FLASH_SIZE) return EOS_ERR_FLASH;
    memcpy(buf, &sim_flash[addr], len);
    if (addr >= SIM_SLOT_A_ADDR + sizeof(eos_image_header_t) &&
        addr < SIM_SLOT_B_ADDR)
        verify_payload_bytes_read += len;
    return EOS_OK;
}

static int sim_flash_write(uint32_t addr, const void *buf, size_t len)
{
    if (addr + len > SIM_FLASH_SIZE) return EOS_ERR_FLASH;
    memcpy(&sim_flash[addr], buf, len);
    return EOS_OK;
}

static int sim_flash_erase(uint32_t addr, size_t len)
{
    if (addr + len > SIM_FLASH_SIZE) return EOS_ERR_FLASH;
    memset(&sim_flash[addr], 0xFF, len);
    return EOS_OK;
}

/* ---- Simulated UART: scripted input, captured output ---- */

static uint8_t script[256];
static size_t script_len = 0;
static size_t script_pos = 0;

static uint8_t out_buf[256];
static size_t out_len = 0;

static jmp_buf exit_jmp;

static int sim_uart_init(uint32_t baud) { (void)baud; return EOS_OK; }

static int sim_uart_send(const void *buf, size_t len)
{
    if (out_len + len > sizeof(out_buf)) len = sizeof(out_buf) - out_len;
    memcpy(&out_buf[out_len], buf, len);
    out_len += len;
    return EOS_OK;
}

static int sim_uart_recv(void *buf, size_t len, uint32_t timeout_ms)
{
    (void)timeout_ms;
    if (script_pos + len > script_len)
        longjmp(exit_jmp, 1); /* scripted input exhausted: stop the loop */
    memcpy(buf, &script[script_pos], len);
    script_pos += len;
    return EOS_OK;
}

/* ---- Simulated OTP / RNG ---- */

static const uint8_t SIM_SHARED_SECRET[32] = {
    0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD,
    0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD,
    0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD,
    0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD,
};

static const uint8_t SIM_CHALLENGE[32] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F,
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
    0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F,
};

/* What the simulated OTP holds at the recovery-secret offset. Tests point it
 * at an unprogrammed pattern to show that such a device authenticates nobody. */
static const uint8_t *sim_secret = SIM_SHARED_SECRET;
static const uint8_t SIM_SECRET_ALL_ZERO[32] = { 0 };
static const uint8_t SIM_SECRET_ALL_ONES[32] = {
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
};

static int sim_otp_read(uint32_t offset, void *buf, size_t len)
{
    if (offset != 0x180 || len > sizeof(SIM_SHARED_SECRET))
        return EOS_ERR_GENERIC;
    memcpy(buf, sim_secret, len);
    return EOS_OK;
}

static int sim_rng_get(void *buf, size_t len)
{
    if (len > sizeof(SIM_CHALLENGE)) return EOS_ERR_GENERIC;
    memcpy(buf, SIM_CHALLENGE, len);
    return EOS_OK;
}

/* ---- Misc no-op HAL callbacks ---- */

static uint32_t sim_tick = 0;
static uint32_t sim_get_tick(void) { return sim_tick++; }
static void sim_noop(void) {}
static void sim_noop_u32(uint32_t x) { (void)x; }
static void sim_jump(uint32_t addr) { (void)addr; }
static eos_reset_reason_t sim_reset_reason(void) { return EOS_RESET_POWER_ON; }
static bool sim_recovery_pin(void) { return false; }
static void sim_system_reset(void) { longjmp(exit_jmp, 1); }

static const eos_board_ops_t sim_ops = {
    .flash_base          = 0,
    .flash_size           = SIM_FLASH_SIZE,
    .slot_a_addr         = SIM_SLOT_A_ADDR,
    .slot_a_size         = SIM_SLOT_A_SIZE,
    .slot_b_addr         = SIM_SLOT_B_ADDR,
    .slot_b_size         = SIM_SLOT_B_SIZE,
    .recovery_addr       = 0,
    .recovery_size       = 0,
    .bootctl_addr        = SIM_BOOTCTL_ADDR,
    .bootctl_backup_addr = SIM_BOOTCTL_BACKUP_ADDR,
    .log_addr            = SIM_LOG_ADDR,
    .app_vector_offset   = 0,

    .flash_read          = sim_flash_read,
    .flash_write         = sim_flash_write,
    .flash_erase         = sim_flash_erase,

    .watchdog_init       = sim_noop_u32,
    .watchdog_feed       = sim_noop,
    .get_reset_reason    = sim_reset_reason,
    .system_reset        = sim_system_reset,
    .recovery_pin_asserted = sim_recovery_pin,
    .jump                = sim_jump,
    .uart_init           = sim_uart_init,
    .uart_send           = sim_uart_send,
    .uart_recv           = sim_uart_recv,
    .get_tick_ms         = sim_get_tick,
    .disable_interrupts  = sim_noop,
    .enable_interrupts   = sim_noop,
    .deinit_peripherals  = sim_noop,

    .otp_read            = sim_otp_read,
    .otp_write           = NULL,
    .rng_get             = sim_rng_get,
};

/* ---- Recovery protocol packet (mirrors the private struct in recovery.c) ---- */

#define RCVR_CMD_WRITE 0x04
#define RCVR_CMD_VERIFY 0x05
#define RCVR_CMD_FACTORY 0x09
#define RCVR_CMD_AUTH  0x10
#define RCVR_ACK       0xAA
#define RCVR_NACK      0x55

static void put_pkt(uint8_t *out, uint8_t cmd, uint8_t slot, uint16_t len, uint32_t offset)
{
    out[0] = cmd;
    out[1] = slot;
    out[2] = (uint8_t)(len & 0xFF);
    out[3] = (uint8_t)((len >> 8) & 0xFF);
    out[4] = (uint8_t)(offset & 0xFF);
    out[5] = (uint8_t)((offset >> 8) & 0xFF);
    out[6] = (uint8_t)((offset >> 16) & 0xFF);
    out[7] = (uint8_t)((offset >> 24) & 0xFF);
}

static void script_append(const uint8_t *bytes, size_t len)
{
    memcpy(&script[script_len], bytes, len);
    script_len += len;
}

extern int eos_recovery_enter(eos_bootctl_t *bctl);
extern int eos_recovery_write_in_range(uint32_t base, uint32_t slot_size,
                                       uint32_t offset, uint16_t len);

/* ---- Test harness ---- */

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) \
    static void name(void); \
    static void run_##name(void) { \
        setup(); \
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
} while (0)

static void setup(void)
{
    memset(sim_flash, 0xFF, sizeof(sim_flash));
    sim_tick = 0;
    script_len = 0;
    script_pos = 0;
    out_len = 0;
    verify_payload_bytes_read = 0;
    sim_secret = SIM_SHARED_SECRET;
    eos_hal_init(&sim_ops);
}

/* Script the two-packet authentication exchange, computing the response the
 * way a client that knows `secret` would. */
static void script_auth(const uint8_t *secret)
{
    eos_sha256_ctx_t ctx;
    uint8_t auth_response[32];
    eos_sha256_init(&ctx);
    eos_sha256_update(&ctx, SIM_CHALLENGE, sizeof(SIM_CHALLENGE));
    eos_sha256_update(&ctx, secret, 32);
    eos_sha256_final(&ctx, auth_response);

    uint8_t pkt[8];
    put_pkt(pkt, RCVR_CMD_AUTH, 0, 0, 0);
    script_append(pkt, sizeof(pkt));           /* -> server sends challenge */
    put_pkt(pkt, RCVR_CMD_AUTH, 0, 0, 0);
    script_append(pkt, sizeof(pkt));           /* -> server awaits response */
    script_append(auth_response, sizeof(auth_response));
}

/* A device whose recovery secret was never programmed reads its fuses back
 * as all zeros or all ones. Both are public, so a client that knows nothing
 * can compute the "right" response. The server must refuse it -- and, having
 * refused, must still refuse the write that follows. */
static void check_unprovisioned_secret_is_refused(const uint8_t *pattern)
{
    setup();
    sim_secret = pattern;

    script_auth(pattern);

    uint8_t pkt[8];
    put_pkt(pkt, RCVR_CMD_WRITE, EOS_SLOT_A, 4, 0);
    script_append(pkt, sizeof(pkt));
    uint8_t payload[4] = { 0xDE, 0xAD, 0xBE, 0xEF };
    script_append(payload, sizeof(payload));

    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    /* [0]=ACK, [1..32]=challenge, [33]=auth verdict, [34]=write verdict */
    ASSERT(out_len >= 35);
    ASSERT(out_buf[0] == RCVR_ACK);
    ASSERT(out_buf[33] == RCVR_NACK);
    ASSERT(out_buf[34] == RCVR_NACK);
    ASSERT(sim_flash[SIM_SLOT_A_ADDR] == 0xFF);
}

TEST(test_auth_refuses_an_unprovisioned_secret)
{
    check_unprovisioned_secret_is_refused(SIM_SECRET_ALL_ZERO);
    check_unprovisioned_secret_is_refused(SIM_SECRET_ALL_ONES);
}

/* The control for the test above: the same exchange with a provisioned
 * secret authenticates and the write goes through, so the refusal is about
 * the secret's value and not about the exchange. */
TEST(test_auth_accepts_a_provisioned_secret)
{
    script_auth(SIM_SHARED_SECRET);

    uint8_t pkt[8];
    put_pkt(pkt, RCVR_CMD_WRITE, EOS_SLOT_A, 4, 0);
    script_append(pkt, sizeof(pkt));
    uint8_t payload[4] = { 0xDE, 0xAD, 0xBE, 0xEF };
    script_append(payload, sizeof(payload));

    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    ASSERT(out_len >= 36);
    ASSERT(out_buf[33] == RCVR_ACK);
    ASSERT(out_buf[34] == RCVR_ACK);
    ASSERT(out_buf[35] == RCVR_ACK);
    ASSERT(memcmp(&sim_flash[SIM_SLOT_A_ADDR], payload, sizeof(payload)) == 0);
}

/* A board that leaves slot B unmapped reports base 0 for it. The write
 * handler used to check only offset + len against the slot size, so a
 * write "at offset 0x800 of slot B" landed at flash address 0x800 -- in
 * this layout, between the boot-control block and its backup. The shared
 * range rule refuses an unmapped slot; the handler has to use it. */
TEST(test_write_refuses_a_slot_the_board_leaves_unmapped)
{
    eos_board_ops_t unmapped_b = sim_ops;
    unmapped_b.slot_b_addr = 0;
    unmapped_b.slot_b_size = SIM_SLOT_B_SIZE;
    eos_hal_init(&unmapped_b);

    script_auth(SIM_SHARED_SECRET);

    uint8_t pkt[8];
    put_pkt(pkt, RCVR_CMD_WRITE, EOS_SLOT_B, 4, 0x800);
    script_append(pkt, sizeof(pkt));
    uint8_t payload[4] = { 0xDE, 0xAD, 0xBE, 0xEF };
    script_append(payload, sizeof(payload));   /* only consumed if accepted */

    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    ASSERT(out_len >= 35);
    ASSERT(out_buf[33] == RCVR_ACK);       /* authenticated */
    ASSERT(out_buf[34] == RCVR_NACK);      /* write refused */
    ASSERT(sim_flash[0x800] == 0xFF);
    ASSERT(sim_flash[0x801] == 0xFF);
}

TEST(test_write_range_helper_rejects_invalid_bounds)
{
    ASSERT(eos_recovery_write_in_range(SIM_SLOT_A_ADDR, SIM_SLOT_A_SIZE,
                                       0, 1) == EOS_OK);
    ASSERT(eos_recovery_write_in_range(SIM_SLOT_A_ADDR, SIM_SLOT_A_SIZE,
                                       SIM_SLOT_A_SIZE - 16, 16) == EOS_OK);

    ASSERT(eos_recovery_write_in_range(SIM_SLOT_A_ADDR, SIM_SLOT_A_SIZE,
                                       SIM_SLOT_A_SIZE, 1) == EOS_ERR_INVALID);
    ASSERT(eos_recovery_write_in_range(SIM_SLOT_A_ADDR, SIM_SLOT_A_SIZE,
                                       SIM_SLOT_A_SIZE - 15, 16) == EOS_ERR_INVALID);
    ASSERT(eos_recovery_write_in_range(0, SIM_SLOT_A_SIZE,
                                       0, 1) == EOS_ERR_INVALID);
    ASSERT(eos_recovery_write_in_range(SIM_SLOT_A_ADDR, 0,
                                       0, 1) == EOS_ERR_INVALID);
    ASSERT(eos_recovery_write_in_range(SIM_SLOT_A_ADDR, SIM_SLOT_A_SIZE,
                                       0, 0) == EOS_ERR_INVALID);

    ASSERT(eos_recovery_write_in_range(0xFFFFFFF0u, 0x100u,
                                       0x20u, 1) == EOS_ERR_INVALID);
    ASSERT(eos_recovery_write_in_range(0xFFFFFFF0u, 0x100u,
                                       0, 17) == EOS_ERR_INVALID);
}

/* Authenticate, then drive an out-of-bounds WRITE (offset+len past the end
 * of slot A) followed by a well-formed in-bounds WRITE. Before the fix,
 * recovery_handle_write() never validated `offset` against the slot size,
 * so the out-of-bounds write would be ACKed and passed straight to
 * eos_hal_flash_write() — able to corrupt slot B, boot-control, or the
 * boot log. It must now be NACKed, and normal writes must still work. */
TEST(test_write_rejects_offset_past_slot_end)
{
    eos_sha256_ctx_t ctx;
    uint8_t auth_response[32];
    eos_sha256_init(&ctx);
    eos_sha256_update(&ctx, SIM_CHALLENGE, sizeof(SIM_CHALLENGE));
    eos_sha256_update(&ctx, SIM_SHARED_SECRET, sizeof(SIM_SHARED_SECRET));
    eos_sha256_final(&ctx, auth_response);

    uint8_t pkt[8];

    put_pkt(pkt, RCVR_CMD_AUTH, 0, 0, 0);
    script_append(pkt, sizeof(pkt));           /* -> server sends challenge */

    put_pkt(pkt, RCVR_CMD_AUTH, 0, 0, 0);
    script_append(pkt, sizeof(pkt));           /* -> server awaits response */
    script_append(auth_response, sizeof(auth_response));

    /* Out-of-bounds write: starts exactly at the slot boundary. */
    put_pkt(pkt, RCVR_CMD_WRITE, EOS_SLOT_A, 16, SIM_SLOT_A_SIZE);
    script_append(pkt, sizeof(pkt));

    /* In-bounds write: must still succeed after the rejection above. */
    put_pkt(pkt, RCVR_CMD_WRITE, EOS_SLOT_A, 4, 0);
    script_append(pkt, sizeof(pkt));
    uint8_t payload[4] = { 0xDE, 0xAD, 0xBE, 0xEF };
    script_append(payload, sizeof(payload));

    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);

    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl); /* scripted input runs out -> longjmp */
    }

    /* Byte layout of out_buf: [0]=ACK, [1..32]=challenge, [33]=auth ACK,
     * [34]=NACK for the rejected write, [35]=ACK (write accepted),
     * [36]=ACK (write completed). */
    ASSERT(out_len >= 37);
    ASSERT(out_buf[0] == RCVR_ACK);
    ASSERT(out_buf[33] == RCVR_ACK);
    ASSERT(out_buf[34] == RCVR_NACK);
    ASSERT(out_buf[35] == RCVR_ACK);
    ASSERT(out_buf[36] == RCVR_ACK);

    /* The rejected write must not have touched flash at all. */
    ASSERT(sim_flash[SIM_SLOT_A_ADDR + SIM_SLOT_A_SIZE] == 0xFF);
    ASSERT(sim_flash[SIM_SLOT_A_ADDR + SIM_SLOT_A_SIZE + 1] == 0xFF);

    /* The subsequent in-bounds write must have gone through normally. */
    ASSERT(memcmp(&sim_flash[SIM_SLOT_A_ADDR], payload, sizeof(payload)) == 0);
}

/* Without an entropy source there is no challenge worth sending. The old
 * fallback derived all 32 bytes from the millisecond tick at the moment the
 * AUTH command was handled, so a client that had captured one (challenge,
 * response) pair could reset the board and retry -- seeing each challenge
 * before having to answer it, at no cost in failure count -- until the
 * captured one came back. No shipped board port provides rng_get, so this is
 * every board in the tree. The server must refuse the AUTH outright, log why,
 * and keep refusing the write that follows. */
TEST(test_auth_refuses_when_the_board_has_no_entropy_source)
{
    eos_board_ops_t no_rng = sim_ops;
    no_rng.rng_get = NULL;
    eos_hal_init(&no_rng);
    eos_boot_log_init(0);

    uint8_t pkt[8];
    put_pkt(pkt, RCVR_CMD_AUTH, 0, 0, 0);
    script_append(pkt, sizeof(pkt));           /* -> must be refused, not answered */
    put_pkt(pkt, RCVR_CMD_WRITE, EOS_SLOT_A, 4, 0);
    script_append(pkt, sizeof(pkt));
    uint8_t payload[4] = { 0xDE, 0xAD, 0xBE, 0xEF };
    script_append(payload, sizeof(payload));   /* only consumed if accepted */

    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    /* [0]=auth verdict, [1]=write verdict: no 32-byte challenge in between. */
    ASSERT(out_len >= 2);
    ASSERT(out_buf[0] == RCVR_NACK);
    ASSERT(out_buf[1] == RCVR_NACK);
    ASSERT(sim_flash[SIM_SLOT_A_ADDR] == 0xFF);

    /* The refusal is recorded as EOS_LOG_AUTH_NO_ENTROPY, not as a client
     * failure, so a field log tells the integrator what is missing. */
    bool logged = false;
    for (uint32_t i = 0; i < eos_boot_log_get_head(); i++) {
        eos_boot_log_entry_t entry;
        ASSERT(eos_boot_log_read(i, &entry) == EOS_OK);
        if (entry.event == EOS_LOG_AUTH_NO_ENTROPY) logged = true;
    }
    ASSERT(logged);
}

static void fill_header(eos_image_header_t *hdr, uint32_t image_size)
{
    memset(hdr, 0, sizeof(*hdr));
    hdr->magic = EOS_IMG_MAGIC;
    hdr->hdr_version = EOS_IMAGE_HDR_VERSION;
    hdr->hdr_size = (uint16_t)sizeof(eos_image_header_t);
    hdr->image_size = image_size;
    hdr->load_addr = 0x20000000;
    hdr->entry_addr = 0x20000100;
}

/* VERIFY must reject an image whose payload exceeds the slot, instead of
 * streaming reads past the slot boundary during eos_image_verify_integrity(). */
TEST(test_verify_rejects_oversized_image_before_reading_payload)
{
    eos_image_header_t hdr;
    fill_header(&hdr, SIM_SLOT_A_SIZE + 0x400u);
    memcpy(&sim_flash[SIM_SLOT_A_ADDR], &hdr, sizeof(hdr));

    eos_sha256_ctx_t ctx;
    uint8_t auth_response[32];
    eos_sha256_init(&ctx);
    eos_sha256_update(&ctx, SIM_CHALLENGE, sizeof(SIM_CHALLENGE));
    eos_sha256_update(&ctx, SIM_SHARED_SECRET, sizeof(SIM_SHARED_SECRET));
    eos_sha256_final(&ctx, auth_response);

    uint8_t pkt[8];
    put_pkt(pkt, RCVR_CMD_AUTH, 0, 0, 0);
    script_append(pkt, sizeof(pkt));
    put_pkt(pkt, RCVR_CMD_AUTH, 0, 0, 0);
    script_append(pkt, sizeof(pkt));
    script_append(auth_response, sizeof(auth_response));

    put_pkt(pkt, RCVR_CMD_VERIFY, EOS_SLOT_A, 0, 0);
    script_append(pkt, sizeof(pkt));

    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);

    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    /* auth ACK then VERIFY NACK */
    ASSERT(out_len >= 35);
    ASSERT(out_buf[33] == RCVR_ACK);
    ASSERT(out_buf[34] == RCVR_NACK);
    ASSERT(verify_payload_bytes_read == 0);
}

/* VERIFY must not acknowledge an encrypted or compressed image: nothing on the
 * device can decode it, so it will not boot (#443). It is refused on its
 * header, before the payload is read. */
static void check_verify_refuses_flag(uint32_t flag)
{
    eos_image_header_t hdr;
    fill_header(&hdr, 0x200);   /* fits the slot and holds entry_addr */
    hdr.flags = EOS_IMG_FLAG_HASH_SHA256 | flag;
    memcpy(&sim_flash[SIM_SLOT_A_ADDR], &hdr, sizeof(hdr));

    script_auth(SIM_SHARED_SECRET);
    uint8_t pkt[8];
    put_pkt(pkt, RCVR_CMD_VERIFY, EOS_SLOT_A, 0, 0);
    script_append(pkt, sizeof(pkt));

    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    /* auth ACK then VERIFY NACK, and nothing after it */
    ASSERT(out_len == 35);
    ASSERT(out_buf[33] == RCVR_ACK);
    ASSERT(out_buf[34] == RCVR_NACK);
    ASSERT(verify_payload_bytes_read == 0);
}

TEST(test_verify_refuses_an_encrypted_image)
{
    check_verify_refuses_flag(EOS_IMG_FLAG_ENCRYPTED);
}

TEST(test_verify_refuses_a_compressed_image)
{
    check_verify_refuses_flag(EOS_IMG_FLAG_COMPRESSED);
}

#define RCVR_CMD_INFO 0x02
#define RCVR_CAP_RNG  0x01
#define RCVR_CAP_OTP  0x02
#define INFO_WIRE_LEN 22   /* ack(1) + five uint32 + caps(1), packed */

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Drive RCVR_CMD_INFO -- which needs no authentication -- and decode the
 * response exactly as tools/uart_recovery.py does. Before the fix the struct was
 * unpacked (24 bytes, three of padding after ack that nothing wrote) and
 * sizeof(info) sent all of it, so an unauthenticated caller received three
 * bytes of whatever the previous call left on the stack, and the client
 * decoded them as the flash size. out_buf is poisoned first so any byte the
 * firmware does not write shows as 0xA5 rather than as a lucky zero. */
TEST(test_info_sends_the_packed_layout_the_client_parses_and_nothing_else)
{
    memset(out_buf, 0xA5, sizeof(out_buf));
    uint8_t pkt[8];
    put_pkt(pkt, RCVR_CMD_INFO, 0, 0, 0);
    script_append(pkt, sizeof(pkt));

    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    ASSERT(out_len == INFO_WIRE_LEN);           /* not 24: no padding on the wire */
    ASSERT(out_buf[0] == RCVR_ACK);
    ASSERT(le32(&out_buf[1])  == SIM_FLASH_SIZE);   /* was 0x00A5A5A5 -- the leak */
    ASSERT(le32(&out_buf[5])  == SIM_SLOT_A_ADDR);
    ASSERT(le32(&out_buf[9])  == SIM_SLOT_A_SIZE);
    ASSERT(le32(&out_buf[13]) == SIM_SLOT_B_ADDR);
    ASSERT(le32(&out_buf[17]) == SIM_SLOT_B_SIZE);
    ASSERT(out_buf[21] == (RCVR_CAP_RNG | RCVR_CAP_OTP));   /* sim_ops has both */
    ASSERT(out_buf[22] == 0xA5);                 /* the byte after: untouched */
}

/* The capability byte is the answer to "why does AUTH always NACK?" on a board
 * with no entropy source, delivered before the 15 s of backoff it used to cost
 * to find out. It is derived from the ops table, not configured. */
TEST(test_info_reports_a_board_without_an_entropy_source)
{
    eos_board_ops_t no_rng = sim_ops;
    no_rng.rng_get = NULL;
    eos_hal_init(&no_rng);

    uint8_t pkt[8];
    put_pkt(pkt, RCVR_CMD_INFO, 0, 0, 0);
    script_append(pkt, sizeof(pkt));
    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    ASSERT(out_len == INFO_WIRE_LEN);
    ASSERT((out_buf[21] & RCVR_CAP_RNG) == 0);
    ASSERT((out_buf[21] & RCVR_CAP_OTP) != 0);   /* OTP is still there */
}

/* eos_fw_factory_reset() sets EOS_FLAG_FACTORY_RESET and documents that the
 * next boot "erases both slots and resets boot control to defaults". The
 * flag routed the boot into recovery and nothing else: the slots were left
 * as they were, and the flag was never cleared, so every boot after that
 * came back to recovery. */
/* A reset that was carried out is EOS_LOG_FACTORY_RESET, detail 0. A FACTORY
 * command that failed is EOS_LOG_FACTORY_RESET_FAILED, with the failed step
 * as detail (#246). Entries of either kind: */
static int factory_reset_log_entries(void)
{
    int entries = 0;
    for (uint32_t i = 0; i < EOS_BOOT_LOG_MAX; i++) {
        eos_boot_log_entry_t e;
        if (eos_boot_log_read(i, &e) == EOS_OK &&
            (e.event == EOS_LOG_FACTORY_RESET || e.event == EOS_LOG_FACTORY_RESET_FAILED))
            entries++;
    }
    return entries;
}

/* True when the log holds exactly one entry of either kind, and it is the
 * right one: the success event for detail 0, the failure event otherwise. */
static int factory_reset_logged_once_with(uint32_t detail)
{
    uint32_t want_event = detail ? EOS_LOG_FACTORY_RESET_FAILED : EOS_LOG_FACTORY_RESET;
    int matching = 0;
    for (uint32_t i = 0; i < EOS_BOOT_LOG_MAX; i++) {
        eos_boot_log_entry_t e;
        if (eos_boot_log_read(i, &e) == EOS_OK && e.event == want_event && e.detail == detail)
            matching++;
    }
    return factory_reset_log_entries() == 1 && matching == 1;
}

TEST(test_requested_factory_reset_is_carried_out_on_entry)
{
    memset(&sim_flash[SIM_SLOT_A_ADDR], 0x5A, SIM_SLOT_A_SIZE);
    memset(&sim_flash[SIM_SLOT_B_ADDR], 0x5A, SIM_SLOT_B_SIZE);

    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    bctl.active_slot = EOS_SLOT_B;
    bctl.boot_count = 42;
    eos_boot_log_init(0);
    ASSERT(eos_bootctl_request_factory_reset(&bctl) == EOS_OK);

    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    for (uint32_t i = 0; i < SIM_SLOT_A_SIZE; i++)
        ASSERT(sim_flash[SIM_SLOT_A_ADDR + i] == 0xFF);
    for (uint32_t i = 0; i < SIM_SLOT_B_SIZE; i++)
        ASSERT(sim_flash[SIM_SLOT_B_ADDR + i] == 0xFF);

    /* The persisted control block is back to defaults, request cleared. */
    eos_bootctl_t saved;
    ASSERT(eos_bootctl_load(&saved) == EOS_OK);
    ASSERT((saved.flags & EOS_FLAG_FACTORY_RESET) == 0);
    ASSERT(saved.active_slot == EOS_SLOT_A);
    ASSERT(saved.boot_count == 0);
    ASSERT(factory_reset_logged_once_with(0));
}

/* A factory reset erases two slots and then both copies of the control
 * block. Nothing fed the watchdog across that work, and the request is only
 * cleared by the save at the end -- so a watchdog reset part-way restarted the
 * whole reset on the next boot, with the same timeout (#225). The watchdog is
 * fed before each slot erase and before the save. */
static int fr_feeds;
static int fr_feeds_at_slot_a = -1;
static int fr_feeds_at_slot_b = -1;
static int fr_feeds_at_first_save_erase = -1;
static int fr_slot_b_erased;

static void fr_watchdog_feed(void) { fr_feeds++; }

static int fr_flash_erase(uint32_t addr, size_t len)
{
    if (addr == SIM_SLOT_A_ADDR) {
        fr_feeds_at_slot_a = fr_feeds;
    } else if (addr == SIM_SLOT_B_ADDR) {
        fr_feeds_at_slot_b = fr_feeds;
        fr_slot_b_erased = 1;
    } else if (fr_slot_b_erased && fr_feeds_at_first_save_erase < 0) {
        /* The first erase after slot B is the control-block save. */
        fr_feeds_at_first_save_erase = fr_feeds;
    }
    return sim_flash_erase(addr, len);
}

TEST(test_factory_reset_feeds_the_watchdog_before_each_erase_and_the_save)
{
    static eos_board_ops_t ops;
    ops = sim_ops;
    ops.watchdog_feed = fr_watchdog_feed;
    ops.flash_erase = fr_flash_erase;
    eos_hal_init(&ops);
    eos_boot_log_init(0);

    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    ASSERT(eos_bootctl_request_factory_reset(&bctl) == EOS_OK);

    /* Count from the entry: the request above saved (and erased) already. */
    fr_feeds = 0;
    fr_feeds_at_slot_a = -1;
    fr_feeds_at_slot_b = -1;
    fr_feeds_at_first_save_erase = -1;
    fr_slot_b_erased = 0;

    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    /* Each step starts with a fed watchdog: at least one feed before slot A,
     * one more before slot B, one more before the save's first erase. */
    ASSERT(fr_feeds_at_slot_a >= 1);
    ASSERT(fr_feeds_at_slot_b > fr_feeds_at_slot_a);
    ASSERT(fr_feeds_at_first_save_erase > fr_feeds_at_slot_b);
}

/* The feeds do not depend on a transport: a port whose uart_init is missing
 * is the one that resets instead of waiting, so an unfinished factory reset
 * there is the case that repeats. */
TEST(test_factory_reset_feeds_the_watchdog_without_a_transport_too)
{
    static eos_board_ops_t ops;
    ops = sim_ops;
    ops.uart_init = NULL;
    ops.watchdog_feed = fr_watchdog_feed;
    ops.flash_erase = fr_flash_erase;
    eos_hal_init(&ops);
    eos_boot_log_init(0);

    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    ASSERT(eos_bootctl_request_factory_reset(&bctl) == EOS_OK);

    fr_feeds = 0;
    fr_feeds_at_slot_a = -1;
    fr_feeds_at_slot_b = -1;
    fr_feeds_at_first_save_erase = -1;
    fr_slot_b_erased = 0;

    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    ASSERT(fr_feeds_at_slot_a >= 1);
    ASSERT(fr_feeds_at_slot_b > fr_feeds_at_slot_a);
    ASSERT(fr_feeds_at_first_save_erase > fr_feeds_at_slot_b);
    /* And no more than those: the command loop still does not feed. */
    ASSERT(fr_feeds == 3);
}

/* A reset whose first erase fails stops there: slot B is not erased, the
 * request stays on flash for the next boot, and no reset is logged. */
static int fr_fail_slot_a_erase(uint32_t addr, size_t len)
{
    if (addr == SIM_SLOT_A_ADDR)
        return EOS_ERR_FLASH;
    return sim_flash_erase(addr, len);
}

TEST(test_factory_reset_stops_when_the_first_slot_erase_fails)
{
    static eos_board_ops_t ops;
    ops = sim_ops;
    ops.flash_erase = fr_fail_slot_a_erase;
    eos_hal_init(&ops);
    eos_boot_log_init(0);

    memset(&sim_flash[SIM_SLOT_B_ADDR], 0x5A, SIM_SLOT_B_SIZE);

    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    ASSERT(eos_bootctl_request_factory_reset(&bctl) == EOS_OK);

    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    for (uint32_t i = 0; i < SIM_SLOT_B_SIZE; i++)
        ASSERT(sim_flash[SIM_SLOT_B_ADDR + i] == 0x5A);

    eos_bootctl_t saved;
    ASSERT(eos_bootctl_load(&saved) == EOS_OK);
    ASSERT((saved.flags & EOS_FLAG_FACTORY_RESET) != 0);

    /* Not logged on this path: the entry would sit on the slot the next
     * boot writes first (the log head was saved before the reset). */
    ASSERT(factory_reset_log_entries() == 0);
}

/* ---- The FACTORY recovery command (#227) ---- */

/* The command runs the same three steps as the entry branch above, from the
 * command loop. The loop feeds once per pass, before a receive that can wait
 * RCVR_TIMEOUT_MS, and nothing fed between the steps. Each step now starts
 * with a feed of its own. */
static void script_factory_command(void)
{
    uint8_t pkt[8];
    script_auth(SIM_SHARED_SECRET);
    put_pkt(pkt, RCVR_CMD_FACTORY, 0, 0, 0);
    script_append(pkt, sizeof(pkt));
}

/* The feed count at the last receive before slot A is erased: that receive
 * is the one that delivered the FACTORY packet, and the loop's own feed
 * came before it. */
static int fr_feeds_at_command_recv;

static int fr_uart_recv(void *buf, size_t len, uint32_t timeout_ms)
{
    if (fr_feeds_at_slot_a < 0)
        fr_feeds_at_command_recv = fr_feeds;
    return sim_uart_recv(buf, len, timeout_ms);
}

/* [0]=ACK, [1..32]=challenge, [33]=auth verdict, [34]=FACTORY verdict */
#define FACTORY_VERDICT_AT 34

TEST(test_factory_command_feeds_the_watchdog_before_each_erase_and_the_save)
{
    static eos_board_ops_t ops;
    ops = sim_ops;
    ops.watchdog_feed = fr_watchdog_feed;
    ops.flash_erase = fr_flash_erase;
    ops.uart_recv = fr_uart_recv;
    eos_hal_init(&ops);
    eos_boot_log_init(0);

    memset(&sim_flash[SIM_SLOT_A_ADDR], 0x5A, SIM_SLOT_A_SIZE);
    memset(&sim_flash[SIM_SLOT_B_ADDR], 0x5A, SIM_SLOT_B_SIZE);

    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    bctl.active_slot = EOS_SLOT_B;
    bctl.boot_count = 42;

    fr_feeds = 0;
    fr_feeds_at_slot_a = -1;
    fr_feeds_at_slot_b = -1;
    fr_feeds_at_first_save_erase = -1;
    fr_slot_b_erased = 0;

    script_factory_command();
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    /* The loop feeds before each receive; the handler has to feed again
     * after the packet arrived and before slot A, then before slot B, then
     * before the save. */
    ASSERT(fr_feeds_at_slot_a > fr_feeds_at_command_recv);
    ASSERT(fr_feeds_at_slot_b > fr_feeds_at_slot_a);
    ASSERT(fr_feeds_at_first_save_erase > fr_feeds_at_slot_b);

    /* And the reset itself is still carried out and acknowledged. */
    ASSERT(out_len == FACTORY_VERDICT_AT + 1);
    ASSERT(out_buf[FACTORY_VERDICT_AT] == RCVR_ACK);
    ASSERT(factory_reset_logged_once_with(0));
    for (uint32_t i = 0; i < SIM_SLOT_A_SIZE; i++)
        ASSERT(sim_flash[SIM_SLOT_A_ADDR + i] == 0xFF);
    for (uint32_t i = 0; i < SIM_SLOT_B_SIZE; i++)
        ASSERT(sim_flash[SIM_SLOT_B_ADDR + i] == 0xFF);

    eos_bootctl_t saved;
    ASSERT(eos_bootctl_load(&saved) == EOS_OK);
    ASSERT(saved.active_slot == EOS_SLOT_A);
    ASSERT(saved.boot_count == 0);
}

/* ---- The boot after a session (#254) ---- */

static int log_entries_with_event(uint32_t event)
{
    int entries = 0;
    for (uint32_t i = 0; i < EOS_BOOT_LOG_MAX; i++) {
        eos_boot_log_entry_t e;
        if (eos_boot_log_read(i, &e) == EOS_OK && e.event == event)
            entries++;
    }
    return entries;
}

/* A session's entries are written after its last control-block save, and a
 * factory reset saves the defaults, head 0, over a log that keeps them. The
 * next boot opens the log at that head and used to write its first entry on
 * top of the session's. Here: a FACTORY command, then what a boot does --
 * load the block, open the log, log the start. */
TEST(test_the_boot_after_a_factory_command_keeps_the_session_entries)
{
    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    eos_boot_log_init(0);

    script_factory_command();
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }
    ASSERT(out_buf[FACTORY_VERDICT_AT] == RCVR_ACK);
    uint32_t session_end = eos_boot_log_get_head();
    ASSERT(session_end == 3);

    eos_bootctl_t saved;
    ASSERT(eos_bootctl_load(&saved) == EOS_OK);
    ASSERT(saved.log_head == 0);

    eos_boot_log_init(saved.log_head);
    eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_NONE, 0);

    ASSERT(log_entries_with_event(EOS_LOG_RECOVERY_ENTER) == 1);
    ASSERT(log_entries_with_event(EOS_LOG_AUTH_SUCCESS) == 1);
    ASSERT(factory_reset_logged_once_with(0));
    ASSERT(log_entries_with_event(EOS_LOG_BOOT_START) == 1);
    ASSERT(eos_boot_log_get_head() == session_end + 1);
}

/* A FACTORY command whose erase fails stops at that step. It used to go on:
 * slot B was erased after slot A had failed, and the default control block
 * was saved either way, before the client was told NACK. */
static void check_factory_command_stops_at_a_failed_erase(
    int (*failing_erase)(uint32_t, size_t), int slot_b_must_survive,
    uint32_t want_detail)
{
    static eos_board_ops_t ops;
    ops = sim_ops;
    ops.flash_erase = failing_erase;
    eos_hal_init(&ops);
    eos_boot_log_init(0);

    memset(&sim_flash[SIM_SLOT_A_ADDR], 0x5A, SIM_SLOT_A_SIZE);
    memset(&sim_flash[SIM_SLOT_B_ADDR], 0x5A, SIM_SLOT_B_SIZE);

    /* static: read again after the longjmp out of the recovery loop */
    static eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    bctl.active_slot = EOS_SLOT_B;
    bctl.boot_count = 42;

    script_factory_command();
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    ASSERT(out_len == FACTORY_VERDICT_AT + 1);
    ASSERT(out_buf[FACTORY_VERDICT_AT] == RCVR_NACK);

    if (slot_b_must_survive) {
        for (uint32_t i = 0; i < SIM_SLOT_B_SIZE; i++)
            ASSERT(sim_flash[SIM_SLOT_B_ADDR + i] == 0x5A);
    }

    /* The control block on flash is the one the entry saved, not defaults,
     * and the caller's copy was not reset either. */
    eos_bootctl_t saved;
    ASSERT(eos_bootctl_load(&saved) == EOS_OK);
    ASSERT(saved.active_slot == EOS_SLOT_B);
    ASSERT(saved.boot_count == 42);
    ASSERT(bctl.active_slot == EOS_SLOT_B);
    ASSERT(bctl.boot_count == 42);

    ASSERT(factory_reset_logged_once_with(want_detail));
}

static int fr_fail_slot_b_erase(uint32_t addr, size_t len)
{
    if (addr == SIM_SLOT_B_ADDR)
        return EOS_ERR_FLASH;
    return sim_flash_erase(addr, len);
}

/* The failure entry is a flash write made right after a step that failed,
 * and the NACK comes after it. It starts with a fed watchdog, like the three
 * steps: one more feed between the failed erase and the write to the log. */
static int fr_feeds_at_failed_erase = -1;
static int fr_feeds_at_log_write = -1;

static int fr_fail_slot_a_erase_counting(uint32_t addr, size_t len)
{
    if (addr == SIM_SLOT_A_ADDR) {
        fr_feeds_at_failed_erase = fr_feeds;
        return EOS_ERR_FLASH;
    }
    return sim_flash_erase(addr, len);
}

static int fr_flash_write_counting(uint32_t addr, const void *buf, size_t len)
{
    if (addr >= SIM_LOG_ADDR && addr < SIM_LOG_ADDR + EOS_BOOT_LOG_MAX * sizeof(eos_boot_log_entry_t)
        && ((const eos_boot_log_entry_t *)buf)->event == EOS_LOG_FACTORY_RESET_FAILED)
        fr_feeds_at_log_write = fr_feeds;
    return sim_flash_write(addr, buf, len);
}

TEST(test_factory_command_feeds_the_watchdog_before_it_logs_a_failure)
{
    static eos_board_ops_t ops;
    ops = sim_ops;
    ops.watchdog_feed = fr_watchdog_feed;
    ops.flash_erase = fr_fail_slot_a_erase_counting;
    ops.flash_write = fr_flash_write_counting;
    eos_hal_init(&ops);
    eos_boot_log_init(0);

    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    fr_feeds = 0;
    fr_feeds_at_failed_erase = -1;
    fr_feeds_at_log_write = -1;

    script_factory_command();
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    ASSERT(fr_feeds_at_failed_erase >= 1);
    ASSERT(fr_feeds_at_log_write == fr_feeds_at_failed_erase + 1);
    ASSERT(out_buf[FACTORY_VERDICT_AT] == RCVR_NACK);
}

TEST(test_factory_command_stops_when_the_first_slot_erase_fails)
{
    check_factory_command_stops_at_a_failed_erase(
        fr_fail_slot_a_erase, 1, EOS_FACTORY_RESET_FAIL_ERASE_A);
}

TEST(test_factory_command_saves_no_defaults_when_the_second_slot_erase_fails)
{
    check_factory_command_stops_at_a_failed_erase(
        fr_fail_slot_b_erase, 0, EOS_FACTORY_RESET_FAIL_ERASE_B);
}

/* The third step: a save that fails is answered NACK and logged as such.
 * Both slots are erased by then; what the control block copies on flash
 * hold depends on where the save failed and is not asserted here. */
static int fr_fail_erases_after_slot_b(uint32_t addr, size_t len)
{
    if (addr == SIM_SLOT_B_ADDR) {
        fr_slot_b_erased = 1;
    } else if (fr_slot_b_erased && addr != SIM_SLOT_A_ADDR) {
        return EOS_ERR_FLASH;
    }
    return sim_flash_erase(addr, len);
}

TEST(test_factory_command_answers_nack_when_the_save_fails)
{
    static eos_board_ops_t ops;
    ops = sim_ops;
    ops.flash_erase = fr_fail_erases_after_slot_b;
    eos_hal_init(&ops);
    eos_boot_log_init(0);

    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    fr_slot_b_erased = 0;

    script_factory_command();
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    ASSERT(out_len == FACTORY_VERDICT_AT + 1);
    ASSERT(out_buf[FACTORY_VERDICT_AT] == RCVR_NACK);
    ASSERT(factory_reset_logged_once_with(EOS_FACTORY_RESET_FAIL_SAVE));
}

/* After a failed save the caller's control block is reloaded from flash, so
 * the rest of the session works from what the next boot will load (#245).
 * It used to be left at the defaults whatever the two copies held. Two
 * cases, by where the save stops: at the primary copy's erase, both copies
 * still hold the block the entry saved; at the backup's erase, the primary
 * already holds the defaults and wins the load. */
static int fr_fail_erase_at;

static int fr_fail_one_bootctl_erase_after_slot_b(uint32_t addr, size_t len)
{
    if (addr == SIM_SLOT_B_ADDR)
        fr_slot_b_erased = 1;
    else if (fr_slot_b_erased && addr == (uint32_t)fr_fail_erase_at)
        return EOS_ERR_FLASH;
    return sim_flash_erase(addr, len);
}

static void check_factory_command_reloads_after_a_failed_save(
    int fail_erase_at, uint32_t want_active_slot, uint32_t want_boot_count)
{
    static eos_board_ops_t ops;
    ops = sim_ops;
    ops.flash_erase = fr_fail_one_bootctl_erase_after_slot_b;
    eos_hal_init(&ops);
    eos_boot_log_init(0);

    /* static: read again after the longjmp out of the recovery loop */
    static eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    bctl.active_slot = EOS_SLOT_B;
    bctl.boot_count = 42;
    fr_slot_b_erased = 0;
    fr_fail_erase_at = fail_erase_at;

    script_factory_command();
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    ASSERT(out_len == FACTORY_VERDICT_AT + 1);
    ASSERT(out_buf[FACTORY_VERDICT_AT] == RCVR_NACK);
    ASSERT(factory_reset_logged_once_with(EOS_FACTORY_RESET_FAIL_SAVE));

    eos_bootctl_t on_flash;
    ASSERT(eos_bootctl_load(&on_flash) == EOS_OK);
    ASSERT(on_flash.active_slot == want_active_slot);
    ASSERT(on_flash.boot_count == want_boot_count);
    ASSERT(memcmp(&bctl, &on_flash, sizeof(bctl)) == 0);
}

TEST(test_factory_command_keeps_the_saved_block_when_the_primary_save_fails)
{
    check_factory_command_reloads_after_a_failed_save(
        SIM_BOOTCTL_ADDR, EOS_SLOT_B, 42);
}

TEST(test_factory_command_takes_the_defaults_when_only_the_backup_save_fails)
{
    check_factory_command_reloads_after_a_failed_save(
        SIM_BOOTCTL_BACKUP_ADDR, EOS_SLOT_A, 0);
}

/* The same rule on the entry path: a requested reset whose save fails
 * leaves the request in the caller's block, as it is on flash, instead of
 * a default block that says no reset is pending. */
TEST(test_factory_reset_at_entry_reloads_the_block_when_the_save_fails)
{
    static eos_board_ops_t ops;
    ops = sim_ops;
    ops.flash_erase = fr_fail_one_bootctl_erase_after_slot_b;
    eos_hal_init(&ops);
    eos_boot_log_init(0);

    /* Armed before the request is saved: the hook fails nothing until
     * slot B has been erased. */
    fr_slot_b_erased = 0;
    fr_fail_erase_at = SIM_BOOTCTL_ADDR;

    static eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    ASSERT(eos_bootctl_request_factory_reset(&bctl) == EOS_OK);

    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    eos_bootctl_t on_flash;
    ASSERT(eos_bootctl_load(&on_flash) == EOS_OK);
    ASSERT((on_flash.flags & EOS_FLAG_FACTORY_RESET) != 0);
    ASSERT(memcmp(&bctl, &on_flash, sizeof(bctl)) == 0);
    ASSERT(factory_reset_log_entries() == 0);
}

/* Only a factory-reset request erases anything: an ordinary entry into
 * recovery leaves both slots alone. */
TEST(test_plain_recovery_entry_erases_nothing)
{
    memset(&sim_flash[SIM_SLOT_A_ADDR], 0x5A, SIM_SLOT_A_SIZE);
    memset(&sim_flash[SIM_SLOT_B_ADDR], 0x5A, SIM_SLOT_B_SIZE);

    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    ASSERT(eos_bootctl_request_recovery(&bctl) == EOS_OK);

    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    ASSERT(sim_flash[SIM_SLOT_A_ADDR] == 0x5A);
    ASSERT(sim_flash[SIM_SLOT_B_ADDR] == 0x5A);
}

/* ---- A recovery session on a port that has no UART (#205) ---- */

static int wdt_feeds;
static void counting_watchdog_feed(void) { wdt_feeds++; }

/* A receive that returns one scripted result per call and stops the loop when
 * the script runs out. */
static const int *recv_results;
static size_t recv_results_len;
static size_t recv_calls;

static int scripted_result_recv(void *buf, size_t len, uint32_t timeout_ms)
{
    (void)buf; (void)len; (void)timeout_ms;
    if (recv_calls >= recv_results_len)
        longjmp(exit_jmp, 1);
    /* A successful receive delivers a PING, so a loop that goes on to handle
     * it answers on the simulated UART. */
    memset(buf, 0, len);
    ((uint8_t *)buf)[0] = 0x01; /* RCVR_CMD_PING */
    return recv_results[recv_calls++];
}

/* Enter recovery on `ops` with the receive results in `results`; return how
 * often the watchdog was fed before the script ran out. */
static int feeds_during_recovery(eos_board_ops_t board, const int *results, size_t n)
{
    /* The HAL keeps the pointer it is given, and the caller reads the boot
     * log through it after this returns: the table must outlive the call. */
    static eos_board_ops_t ops;
    ops = board;
    ops.watchdog_feed = counting_watchdog_feed;
    ops.uart_recv = scripted_result_recv;
    eos_hal_init(&ops);
    eos_boot_log_init(0);

    wdt_feeds = 0;
    recv_results = results;
    recv_results_len = n;
    recv_calls = 0;

    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }
    return wdt_feeds;
}

/* Number of boot-log entries that say recovery was entered without a
 * transport. */
static int no_transport_entries(void)
{
    int n = 0;
    for (uint32_t i = 0; i < EOS_BOOT_LOG_MAX; i++) {
        eos_boot_log_entry_t e;
        if (eos_boot_log_read(i, &e) != EOS_OK)
            continue;
        if (e.event == EOS_LOG_RECOVERY_ENTER &&
            e.detail == EOS_RECOVERY_NO_TRANSPORT)
            n++;
    }
    return n;
}

/* The control: a port with a UART and no client yet. Every pass waits out a
 * timeout and feeds the watchdog, as before, and the log says nothing about
 * a missing transport. Five timeouts, then the sixth pass feeds and the
 * script ends. */
TEST(test_recovery_feeds_the_watchdog_while_it_waits_for_a_client)
{
    static const int waits[] = {
        EOS_ERR_TIMEOUT, EOS_ERR_TIMEOUT, EOS_ERR_TIMEOUT,
        EOS_ERR_TIMEOUT, EOS_ERR_TIMEOUT,
    };
    ASSERT(feeds_during_recovery(sim_ops, waits, 5) == 6);
    ASSERT(no_transport_entries() == 0);
}

/* A port whose ops table has no uart_init (samd51 after #201 is one: its
 * uart_recv is a stub that returns a timeout at once). The loop used to feed
 * the watchdog on every pass of a wait nothing could end. */
TEST(test_recovery_does_not_feed_the_watchdog_when_uart_init_fails)
{
    static const int waits[] = {
        EOS_ERR_TIMEOUT, EOS_ERR_TIMEOUT, EOS_ERR_TIMEOUT,
        EOS_ERR_TIMEOUT, EOS_ERR_TIMEOUT,
    };
    eos_board_ops_t no_init = sim_ops;
    no_init.uart_init = NULL;
    ASSERT(feeds_during_recovery(no_init, waits, 5) == 0);
    ASSERT(no_transport_entries() == 1);
}

/* Without a transport no command is handled, even if the receive stub hands
 * something back: a port whose UART was never initialised has no business
 * answering on it. Two PINGs arrive; nothing is sent. */
TEST(test_recovery_handles_no_command_without_a_transport)
{
    static const int packets[] = { EOS_OK, EOS_OK };
    eos_board_ops_t no_init = sim_ops;
    no_init.uart_init = NULL;
    ASSERT(feeds_during_recovery(no_init, packets, 2) == 0);
    ASSERT(out_len == 0);

    /* The control: the same two PINGs on a port with a UART are answered. */
    setup();
    ASSERT(feeds_during_recovery(sim_ops, packets, 2) == 3);
    ASSERT(out_len > 0);
}

/* A receive error on a port whose UART initialised (framing, overrun) is not
 * "no transport": the session goes on and the watchdog is still fed. */
TEST(test_recovery_keeps_the_session_after_a_later_receive_error)
{
    static const int mixed[] = {
        EOS_ERR_GENERIC, EOS_ERR_TIMEOUT, EOS_ERR_GENERIC, EOS_ERR_TIMEOUT,
    };
    ASSERT(feeds_during_recovery(sim_ops, mixed, 4) == 5);
    ASSERT(no_transport_entries() == 0);
}

/* ---- What an entry costs the boot control block (#205) ---- */

static int bootctl_erases;

static int counting_flash_erase(uint32_t addr, size_t len)
{
    if (addr == SIM_BOOTCTL_ADDR || addr == SIM_BOOTCTL_BACKUP_ADDR)
        bootctl_erases++;
    return sim_flash_erase(addr, len);
}

/* One boot that ends in recovery on `board`: load the control block from
 * flash, as a boot does, enter, and let the session wait out one timeout.
 * Returns how many control-block erases that boot cost. */
static int bootctl_erases_for_one_boot(eos_board_ops_t board)
{
    static const int one_wait[] = { EOS_ERR_TIMEOUT };
    static eos_board_ops_t ops;
    ops = board;
    ops.flash_erase = counting_flash_erase;
    ops.uart_recv = scripted_result_recv;
    eos_hal_init(&ops);

    eos_bootctl_t bctl;
    ASSERT(eos_bootctl_load(&bctl) == EOS_OK);
    eos_boot_log_init(bctl.log_head);

    recv_results = one_wait;
    recv_results_len = 1;
    recv_calls = 0;
    bootctl_erases = 0;
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }
    return bootctl_erases;
}

/* A port with no transport resets on its watchdog and comes straight back
 * here. Every entry used to save the control block, which erases both of
 * its copies: two erases per watchdog period for as long as the device has
 * power. With nothing to persist, an entry now erases nothing. */
TEST(test_a_no_transport_reset_loop_does_not_erase_the_control_block)
{
    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    ASSERT(eos_bootctl_save(&bctl) == EOS_OK);

    eos_board_ops_t no_init = sim_ops;
    no_init.uart_init = NULL;
    for (int boot = 0; boot < 3; boot++)
        ASSERT(bootctl_erases_for_one_boot(no_init) == 0);
    ASSERT(no_transport_entries() >= 1);
}

/* A recovery request on flash is still cleared, or the device would be
 * routed back to recovery on every boot and never try its image again.
 * That costs one save, on the first entry; the loop after it costs none. */
TEST(test_a_no_transport_entry_clears_a_persisted_recovery_request_once)
{
    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    ASSERT(eos_bootctl_request_recovery(&bctl) == EOS_OK);

    eos_board_ops_t no_init = sim_ops;
    no_init.uart_init = NULL;
    ASSERT(bootctl_erases_for_one_boot(no_init) == 2);

    eos_bootctl_t saved;
    ASSERT(eos_bootctl_load(&saved) == EOS_OK);
    ASSERT((saved.flags & EOS_FLAG_FORCE_RECOVERY) == 0);

    ASSERT(bootctl_erases_for_one_boot(no_init) == 0);
    ASSERT(bootctl_erases_for_one_boot(no_init) == 0);
}

/* The control: with a transport nothing changes. Every entry saves, and
 * the saved log head covers the entry this function appended. */
TEST(test_an_entry_with_a_transport_still_saves_the_log_head)
{
    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    ASSERT(eos_bootctl_save(&bctl) == EOS_OK);

    ASSERT(bootctl_erases_for_one_boot(sim_ops) == 2);

    eos_bootctl_t saved;
    ASSERT(eos_bootctl_load(&saved) == EOS_OK);
    ASSERT(saved.log_head == 1);
    ASSERT(saved.log_head == eos_boot_log_get_head());
}

/* A feed counter that ends the loop itself, for a session nothing else
 * would end. */
#define FEED_CAP 8
static void capped_watchdog_feed(void)
{
    if (++wdt_feeds >= FEED_CAP)
        longjmp(exit_jmp, 1);
}

/* #205 asks for a host test using an ops table with **no uart_recv**, and
 * the tests above do not provide one: feeds_during_recovery() installs
 * scripted_result_recv over whatever the caller passed, so a NULL
 * uart_recv never reaches the loop. This drives it directly.
 *
 * It records the gap rather than a fix. This PR judges uart_init only, so
 * a port that initialises a UART it cannot read from still counts as
 * having a transport: eos_hal_uart_recv() returns EOS_ERR_GENERIC for the
 * missing op (hal/hal_core.c:147), the loop treats any receive error on an
 * initialised port as a wait, and it feeds for ever. Nothing in the loop
 * would stop, so the feed counter stops it.
 *
 * Closing the gap means judging the first receive. That was in this PR at
 * its first head and was removed because it made stm32f4 stage-0 overflow
 * its flash region -- see the PR body and #207. When it comes back this
 * test must be updated to expect no feeds and a no-transport log entry;
 * failing then is the point. */
TEST(test_a_port_with_no_uart_recv_still_feeds_and_is_not_yet_no_transport)
{
    setup();
    static eos_board_ops_t ops;
    ops = sim_ops;
    ops.watchdog_feed = capped_watchdog_feed;
    ops.uart_recv = NULL;          /* the table #205 asks about */
    eos_hal_init(&ops);
    eos_boot_log_init(0);

    wdt_feeds = 0;
    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    /* Observed, not desired: uart_init succeeded, so the session runs and
     * the watchdog keeps being fed on a port that can never deliver a
     * command. Only the cap ended it. */
    ASSERT(wdt_feeds == FEED_CAP);
    ASSERT(no_transport_entries() == 0);
    ASSERT(out_len == 0);          /* and nothing is ever answered */
}

/* ---- LOG command (#257) ---- */

#define RCVR_CMD_LOG 0x07

/* Authenticate, then send one LOG command. */
static void script_log_command(uint32_t start_index, uint16_t count)
{
    uint8_t pkt[8];
    script_auth(SIM_SHARED_SECRET);
    put_pkt(pkt, RCVR_CMD_LOG, 0, count, start_index);
    script_append(pkt, sizeof(pkt));
}

/* What script_auth() draws from the server before the LOG answer: ACK, the
 * 32-byte challenge, and the ACK for the response. */
#define LOG_ANSWER_AT 34u

/* The LOG answer is everything sent after the authentication exchange: ACK, a
 * 16-bit little-endian count, then that many entries. Returns the entries, or
 * NULL if the output is not that exchange followed by exactly one answer
 * carrying `want` entries -- a byte sent before the answer, or after it, is a
 * different answer to the client, which reads from the first byte. */
static const uint8_t *log_answer_with(uint16_t want)
{
    size_t answer_len = 3 + (size_t)want * sizeof(eos_boot_log_entry_t);
    if (out_len != LOG_ANSWER_AT + answer_len) return NULL;
    if (out_buf[0] != RCVR_ACK || out_buf[LOG_ANSWER_AT - 1] != RCVR_ACK) return NULL;
    const uint8_t *answer = &out_buf[LOG_ANSWER_AT];
    if (answer[0] != RCVR_ACK || answer[1] != (uint8_t)want || answer[2] != 0)
        return NULL;
    return answer + 3;
}

static eos_boot_log_entry_t log_answer_entry(const uint8_t *entries, uint16_t i)
{
    eos_boot_log_entry_t e;
    memcpy(&e, entries + (size_t)i * sizeof(e), sizeof(e));
    return e;
}

/* A device with a few entries: the default call (8 from index 0) must return
 * those entries, oldest first, and no erased slot. Before #257 it returned
 * eight erased slots and none of the entries. */
TEST(test_log_returns_only_written_entries_from_a_partly_filled_ring)
{
    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    eos_boot_log_init(0);
    eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_A, 0x51);

    script_log_command(0, 8);
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    /* BOOT_START from before the session, then the session's own two. */
    const uint8_t *entries = log_answer_with(3);
    ASSERT(entries != NULL);
    ASSERT(log_answer_entry(entries, 0).event == EOS_LOG_BOOT_START);
    ASSERT(log_answer_entry(entries, 0).detail == 0x51);
    ASSERT(log_answer_entry(entries, 0).slot == EOS_SLOT_A);
    ASSERT(log_answer_entry(entries, 1).slot == EOS_SLOT_NONE);
    /* sim_get_tick() counts calls, so the three timestamps differ and rise. */
    ASSERT(log_answer_entry(entries, 0).timestamp < log_answer_entry(entries, 1).timestamp);
    ASSERT(log_answer_entry(entries, 1).timestamp < log_answer_entry(entries, 2).timestamp);
    ASSERT(log_answer_entry(entries, 1).event == EOS_LOG_RECOVERY_ENTER);
    ASSERT(log_answer_entry(entries, 2).event == EOS_LOG_AUTH_SUCCESS);
}

/* A start index past the last written entry is answered with a count of 0:
 * the erased slots are not a second page. */
TEST(test_log_has_no_page_past_the_written_entries)
{
    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    eos_boot_log_init(0);

    script_log_command(2, 8);    /* the session writes entries 0 and 1 */
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    /* A count of 0 is the whole answer: 3 bytes, no entry bytes. */
    ASSERT(log_answer_with(0) != NULL);
    ASSERT(out_len == LOG_ANSWER_AT + 3);
}

/* A log with every slot written is returned from slot 0, the oldest entry. */
TEST(test_log_returns_a_full_ring_oldest_first)
{
    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    eos_boot_log_init(0);
    /* The session's own two entries fill the last two slots. */
    for (uint32_t i = 0; i < EOS_BOOT_LOG_MAX - 2; i++)
        eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_A, i);

    script_log_command(0, 8);
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    const uint8_t *entries = log_answer_with(8);
    ASSERT(entries != NULL);
    for (uint16_t i = 0; i < 8; i++) {
        ASSERT(log_answer_entry(entries, i).event == EOS_LOG_BOOT_START);
        ASSERT(log_answer_entry(entries, i).detail == i);
    }
}

/* A page that starts past index 0 carries the entries from that index on.
 * The log is full when the session starts, so its first entry makes room: the
 * newest half is kept and the oldest entry is number EOS_BOOT_LOG_KEEP. */
TEST(test_log_pages_from_a_start_index)
{
    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    eos_boot_log_init(0);
    for (uint32_t i = 0; i < EOS_BOOT_LOG_MAX; i++)
        eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_A, i);

    script_log_command(4, 3);
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    const uint8_t *entries = log_answer_with(3);
    ASSERT(entries != NULL);
    for (uint16_t i = 0; i < 3; i++)
        ASSERT(log_answer_entry(entries, i).detail == EOS_BOOT_LOG_KEEP + 4u + i);
}

/* Written slots that do not start at slot 0, with erased slots in between,
 * still come back in ring order from the head. */
TEST(test_log_orders_entries_that_wrap_past_the_end_of_a_partly_filled_ring)
{
    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    static const eos_boot_log_entry_t last_two[2] = {
        { 1, EOS_LOG_BOOT_START, EOS_SLOT_A, 0x61 },
        { 2, EOS_LOG_IMAGE_VALID, EOS_SLOT_A, 0x62 },
    };
    memcpy(&sim_flash[SIM_LOG_ADDR + (EOS_BOOT_LOG_MAX - 2) * sizeof(last_two[0])],
           last_two, sizeof(last_two));
    eos_boot_log_init(0);

    script_log_command(0, 8);    /* the session writes slots 0 and 1 */
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    const uint8_t *entries = log_answer_with(4);
    ASSERT(entries != NULL);
    ASSERT(log_answer_entry(entries, 0).detail == 0x61);
    ASSERT(log_answer_entry(entries, 1).detail == 0x62);
    ASSERT(log_answer_entry(entries, 2).event == EOS_LOG_RECOVERY_ENTER);
    ASSERT(log_answer_entry(entries, 3).event == EOS_LOG_AUTH_SUCCESS);
}

/* A zero-filled slot (a RAM-backed log that was never written) is not an
 * entry either; the rule before #257 skipped it, and still does. */
TEST(test_log_skips_a_zero_filled_slot)
{
    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    memset(&sim_flash[SIM_LOG_ADDR], 0x00,
           EOS_BOOT_LOG_MAX * sizeof(eos_boot_log_entry_t));
    eos_boot_log_init(0);

    script_log_command(0, 8);
    if (setjmp(exit_jmp) == 0) {
        eos_recovery_enter(&bctl);
    }

    const uint8_t *entries = log_answer_with(2);
    ASSERT(entries != NULL);
    ASSERT(log_answer_entry(entries, 0).event == EOS_LOG_RECOVERY_ENTER);
    ASSERT(log_answer_entry(entries, 1).event == EOS_LOG_AUTH_SUCCESS);
}

int main(void)
{
    printf("=== test_recovery ===\n");
    run_test_a_port_with_no_uart_recv_still_feeds_and_is_not_yet_no_transport();
    run_test_write_range_helper_rejects_invalid_bounds();
    run_test_write_rejects_offset_past_slot_end();
    run_test_auth_refuses_an_unprovisioned_secret();
    run_test_auth_accepts_a_provisioned_secret();
    run_test_write_refuses_a_slot_the_board_leaves_unmapped();
    run_test_auth_refuses_when_the_board_has_no_entropy_source();
    run_test_verify_rejects_oversized_image_before_reading_payload();
    run_test_verify_refuses_an_encrypted_image();
    run_test_verify_refuses_a_compressed_image();
    run_test_info_sends_the_packed_layout_the_client_parses_and_nothing_else();
    run_test_info_reports_a_board_without_an_entropy_source();
    run_test_requested_factory_reset_is_carried_out_on_entry();
    run_test_factory_reset_feeds_the_watchdog_before_each_erase_and_the_save();
    run_test_factory_reset_feeds_the_watchdog_without_a_transport_too();
    run_test_factory_reset_stops_when_the_first_slot_erase_fails();
    run_test_factory_command_feeds_the_watchdog_before_each_erase_and_the_save();
    run_test_the_boot_after_a_factory_command_keeps_the_session_entries();
    run_test_factory_command_feeds_the_watchdog_before_it_logs_a_failure();
    run_test_factory_command_stops_when_the_first_slot_erase_fails();
    run_test_factory_command_saves_no_defaults_when_the_second_slot_erase_fails();
    run_test_factory_command_answers_nack_when_the_save_fails();
    run_test_factory_command_keeps_the_saved_block_when_the_primary_save_fails();
    run_test_factory_command_takes_the_defaults_when_only_the_backup_save_fails();
    run_test_factory_reset_at_entry_reloads_the_block_when_the_save_fails();
    run_test_plain_recovery_entry_erases_nothing();
    run_test_recovery_feeds_the_watchdog_while_it_waits_for_a_client();
    run_test_recovery_does_not_feed_the_watchdog_when_uart_init_fails();
    run_test_recovery_handles_no_command_without_a_transport();
    run_test_recovery_keeps_the_session_after_a_later_receive_error();
    run_test_a_no_transport_reset_loop_does_not_erase_the_control_block();
    run_test_a_no_transport_entry_clears_a_persisted_recovery_request_once();
    run_test_an_entry_with_a_transport_still_saves_the_log_head();
    run_test_log_returns_only_written_entries_from_a_partly_filled_ring();
    run_test_log_has_no_page_past_the_written_entries();
    run_test_log_returns_a_full_ring_oldest_first();
    run_test_log_pages_from_a_start_index();
    run_test_log_orders_entries_that_wrap_past_the_end_of_a_partly_filled_ring();
    run_test_log_skips_a_zero_filled_slot();
    printf("%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
