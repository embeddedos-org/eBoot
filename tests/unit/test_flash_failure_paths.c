// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_flash_failure_paths.c
 * @brief What an update and a control-block save do when flash fails.
 *
 * Each test fails one erase or one write. A failed step must be returned, a
 * failed update must not continue, and a control-block save that stops part
 * way must leave a copy the next boot can load.
 */

#include "eos_fw_update.h"
#include "eos_hal.h"
#include "eos_image.h"
#include "eos_bootctl.h"
#include "eos_crypto_boot.h"
#include "eos_image_tlv.h"
#include "../vectors/fw_update_test_sigs.h"
#include "eos_crc32_buf.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Simulated board ---- */

#define SIM_FLASH_SIZE   (128 * 1024)
#define SIM_SLOT_SIZE    0x8000
#define SIM_SLOT_B_ADDR  0x10000
#define SIM_BOOTCTL      0x1000
#define SIM_BOOTCTL_BAK  0x2000

static uint8_t sim_flash[SIM_FLASH_SIZE];

/* The erase or write that covers this address fails, and changes nothing. */
#define NO_FAILURE  0xFFFFFFFFu
static uint32_t fail_erase_at = NO_FAILURE;
static uint32_t fail_write_at = NO_FAILURE;

static int covers(uint32_t addr, size_t len, uint32_t at)
{
    return at != NO_FAILURE && at >= addr && at - addr < len;
}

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
    if (covers(addr, len, fail_write_at)) return EOS_ERR_FLASH;
    if (!sim_range_ok(addr, len)) return EOS_ERR_FLASH;
    memcpy(&sim_flash[addr], buf, len);
    return EOS_OK;
}

static int sim_flash_erase(uint32_t addr, size_t len)
{
    if (covers(addr, len, fail_erase_at)) return EOS_ERR_FLASH;
    if (!sim_range_ok(addr, len)) return EOS_ERR_FLASH;
    memset(&sim_flash[addr], 0xFF, len);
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
    .bootctl_addr        = SIM_BOOTCTL,
    .bootctl_backup_addr = SIM_BOOTCTL_BAK,
    .log_addr            = 0x3000,
    .flash_read          = sim_flash_read,
    .flash_write         = sim_flash_write,
    .flash_erase         = sim_flash_erase,
    .otp_read            = sim_otp_read,
    .monotonic_read      = sim_monotonic_read,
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
    fail_erase_at = NO_FAILURE;
    fail_write_at = NO_FAILURE;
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

/* ---- Update stream ---- */

#define PAYLOAD_ADDR  (SIM_SLOT_B_ADDR + (uint32_t)sizeof(eos_image_header_t))
#define TLV_ADDR      (PAYLOAD_ADDR + CONT_PAYLOAD_LEN)

/* The context reports the failure and takes nothing more. */
static void assert_update_failed(eos_fw_update_ctx_t *ctx)
{
    uint8_t byte = 0;

    ASSERT(eos_fw_update_get_state(ctx) == EOS_FW_STATE_ERROR);
    ASSERT(ctx->last_error == EOS_ERR_FLASH);
    ASSERT(eos_fw_update_bytes_wanted(ctx) == 0);
    ASSERT(eos_fw_update_write(ctx, &byte, 1) == EOS_ERR_INVALID);
    ASSERT(eos_fw_update_finalize(ctx, EOS_UPGRADE_TEST) == EOS_ERR_INVALID);
}

TEST(test_begin_reports_a_failed_erase)
{
    eos_fw_update_ctx_t ctx;

    save_defaults();
    fail_erase_at = SIM_SLOT_B_ADDR;

    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_B) == EOS_ERR_FLASH);
    assert_update_failed(&ctx);
}

static void check_failed_write(uint32_t at)
{
    eos_fw_update_ctx_t ctx;

    setup();
    build_container();
    save_defaults();
    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_B) == EOS_OK);
    fail_write_at = at;

    ASSERT(eos_fw_update_write(&ctx, container, CONT_LEN) == EOS_ERR_FLASH);
    fail_write_at = NO_FAILURE;
    assert_update_failed(&ctx);
}

TEST(test_write_reports_a_failed_header_write)  { check_failed_write(SIM_SLOT_B_ADDR); }
TEST(test_write_reports_a_failed_payload_write) { check_failed_write(PAYLOAD_ADDR); }
TEST(test_write_reports_a_failed_tlv_write)     { check_failed_write(TLV_ADDR); }

/* ---- Control-block save ---- */

/* Save active = B over a block with active = A, failing one step. Returns
 * the slot the next boot loads. */
static uint32_t active_after_failed_save(uint32_t *fail_at, uint32_t at)
{
    eos_bootctl_t bctl, loaded;

    setup();
    save_defaults();
    eos_bootctl_init_defaults(&bctl);
    bctl.active_slot = EOS_SLOT_B;

    *fail_at = at;
    ASSERT(eos_bootctl_save(&bctl) == EOS_ERR_FLASH);
    *fail_at = NO_FAILURE;
    ASSERT(eos_bootctl_load(&loaded) == EOS_OK);

    /* The failure is not sticky: the same block saves once flash works. */
    eos_bootctl_t again;
    ASSERT(eos_bootctl_save(&bctl) == EOS_OK);
    ASSERT(eos_bootctl_load(&again) == EOS_OK);
    ASSERT(again.active_slot == EOS_SLOT_B);

    return loaded.active_slot;
}

/* The primary copy is lost or untouched; the old block is still loaded. */
TEST(test_save_that_fails_on_the_primary_keeps_the_old_block)
{
    ASSERT(active_after_failed_save(&fail_erase_at, SIM_BOOTCTL) == EOS_SLOT_A);
    ASSERT(active_after_failed_save(&fail_write_at, SIM_BOOTCTL) == EOS_SLOT_A);
}

/* The primary copy already holds the new block, and it is what loads. */
TEST(test_save_that_fails_on_the_backup_has_stored_the_new_block)
{
    ASSERT(active_after_failed_save(&fail_erase_at, SIM_BOOTCTL_BAK) == EOS_SLOT_B);
    ASSERT(active_after_failed_save(&fail_write_at, SIM_BOOTCTL_BAK) == EOS_SLOT_B);
}

/* ---- Finalize ---- */

/* A valid image whose upgrade request cannot be stored is not installed.
 * Last: the firmware services keep their control block in RAM. */
TEST(test_finalize_reports_a_failed_control_block_save)
{
    eos_fw_update_ctx_t ctx;
    eos_bootctl_t bctl;

    build_container();
    save_defaults();
    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_B) == EOS_OK);
    ASSERT(eos_fw_update_write(&ctx, container, CONT_LEN) == EOS_OK);
    fail_erase_at = SIM_BOOTCTL;

    ASSERT(eos_fw_update_finalize(&ctx, EOS_UPGRADE_TEST) == EOS_ERR_FLASH);
    assert_update_failed(&ctx);
    ASSERT(eos_bootctl_load(&bctl) == EOS_OK);
    ASSERT(bctl.active_slot == EOS_SLOT_A);
    ASSERT(bctl.pending_slot == EOS_SLOT_NONE);
}

int main(void)
{
    printf("=== eBootloader: Flash Failure Paths ===\n\n");

    run_test_begin_reports_a_failed_erase();
    run_test_write_reports_a_failed_header_write();
    run_test_write_reports_a_failed_payload_write();
    run_test_write_reports_a_failed_tlv_write();
    run_test_save_that_fails_on_the_primary_keeps_the_old_block();
    run_test_save_that_fails_on_the_backup_has_stored_the_new_block();
    run_test_finalize_reports_a_failed_control_block_save();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
