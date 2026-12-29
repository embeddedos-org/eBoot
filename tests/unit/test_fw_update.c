// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_fw_update.c
 * @brief Host tests for the firmware-update pipeline.
 *
 * The anti-rollback regression drives eos_fw_update_finalize() so the
 * production wiring in core/fw_update.c is what reads the authenticated
 * TLV counter and compares it to the hardware floor. The TLV tail is
 * delivered through eos_fw_update_write(), not poked into flash.
 */

#include "eos_fw_update.h"
#include "eos_rollback.h"
#include "eos_image.h"
#include "eos_image_tlv.h"
#include "eos_crypto_boot.h"
#include "eos_bootctl.h"
#include "eos_hal.h"
#include "../vectors/fw_update_test_sigs.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define SIM_FLASH_SIZE   (128 * 1024)
#define SIM_SLOT_A_ADDR  0x00000u
#define SIM_SLOT_A_SIZE  0x08000u
#define SIM_SLOT_B_ADDR  0x10000u
#define SIM_SLOT_B_SIZE  0x08000u
#define PAYLOAD_SIZE     256u

static uint8_t sim_flash[SIM_FLASH_SIZE];
static uint32_t sim_counter;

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

static int sim_monotonic_read(uint32_t *value)
{
    if (!value) return EOS_ERR_INVALID;
    *value = sim_counter;
    return EOS_OK;
}

/* Since #104 finalize verifies the image signature unconditionally, and it
 * does so before the anti-rollback check, so an image has to be genuinely
 * signed to reach the stage these tests exercise. The keystore takes its
 * anchor from OTP slot 0 when the board has OTP at all; serve the public
 * half of the key the fixture signatures were made under, and nothing else. */
#define OTP_KEY_OFFSET_SLOT0  0x100u
#define OTP_REVOKE_OFFSET     0x140u

static int sim_otp_read(uint32_t offset, void *buf, size_t len)
{
    if (!buf) return EOS_ERR_INVALID;
    if (offset == OTP_KEY_OFFSET_SLOT0 && len == sizeof(eos_test_sig_pubkey)) {
        memcpy(buf, eos_test_sig_pubkey, len);
        return EOS_OK;
    }
    if (offset == OTP_REVOKE_OFFSET) {
        /* Clear-to-revoke (#183): the erased byte (0xFF) revokes nothing. */
        memset(buf, 0xFF, len);
        return EOS_OK;
    }
    memset(buf, 0, len);        /* slot 1 unprovisioned */
    return EOS_OK;
}

static const eos_board_ops_t sim_ops = {
    .flash_base          = 0,
    .flash_size          = SIM_FLASH_SIZE,
    .slot_a_addr         = SIM_SLOT_A_ADDR,
    .slot_a_size         = SIM_SLOT_A_SIZE,
    .slot_b_addr         = SIM_SLOT_B_ADDR,
    .slot_b_size         = SIM_SLOT_B_SIZE,
    .bootctl_addr        = 0x0E000u,
    .bootctl_backup_addr = 0x0E200u,
    .log_addr            = 0x0E400u,
    .flash_read          = sim_flash_read,
    .flash_write         = sim_flash_write,
    .flash_erase         = sim_flash_erase,
    .monotonic_read      = sim_monotonic_read,
    .otp_read            = sim_otp_read,
};

static int tests_run = 0;
static int tests_passed = 0;

#define ASSERT(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while(0)

#define TEST(name) \
    static void name(void); \
    static void run_##name(void) { \
        memset(sim_flash, 0xFF, sizeof(sim_flash)); \
        sim_counter = 0; \
        eos_hal_init(&sim_ops); \
        printf("  %-58s ", #name); \
        tests_run++; \
        name(); \
        tests_passed++; \
        printf("[PASS]\n"); \
    } \
    static void name(void)

/* [tlv_info(4)][entry_hdr(4)][uint32 value] */
#define TLV_AREA_LEN   (uint16_t)(sizeof(eos_tlv_info_t) + \
                                  sizeof(eos_tlv_entry_hdr_t) + sizeof(uint32_t))
#define TLV_VALUE_OFF  (uint32_t)(sizeof(eos_tlv_info_t) + sizeof(eos_tlv_entry_hdr_t))
#define STREAMED_LEN   (sizeof(eos_image_header_t) + PAYLOAD_SIZE)
#define IMAGE_BUF_LEN  (STREAMED_LEN + TLV_AREA_LEN)

static void fill_payload(uint8_t *payload)
{
    uint32_t i;
    for (i = 0; i < PAYLOAD_SIZE; i++)
        payload[i] = (uint8_t)(i * 7u + 1u);
}

/* Coupling: the signed prefix (the first EOS_IMG_SIGNED_LEN = 92 bytes of
 * the header, plus the TLV area whose hash sits inside it) is built here
 * AND in tools/gen_fw_update_test_sigs.py, which signs it. Changing any
 * field in it means changing the generator's copy too and re-running
 *     python3 tools/gen_fw_update_test_sigs.py > tests/vectors/fw_update_test_sigs.h
 * tests/unit/test_fw_update_test_sigs.py fails until the committed header
 * is regenerated from the generator. */
static void build_image(uint8_t *out, uint32_t sec_ver)
{
    uint8_t payload[PAYLOAD_SIZE];

    fill_payload(payload);

    eos_image_header_t hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.magic         = EOS_IMG_MAGIC;
    hdr.hdr_version   = EOS_IMAGE_HDR_VERSION;
    hdr.hdr_size      = (uint16_t)sizeof(eos_image_header_t);
    hdr.image_size    = PAYLOAD_SIZE;
    hdr.load_addr     = 0;
    hdr.entry_addr    = 0;
    hdr.image_version = 0x00010000u;
    hdr.flags         = EOS_IMG_FLAG_HASH_SHA256;
    eos_sha256(payload, PAYLOAD_SIZE, hdr.hash);
    hdr.sig_type      = EOS_SIG_ED25519;
    hdr.sig_len       = EOS_SIG_MAX_SIZE;

    uint8_t tlv[TLV_AREA_LEN];
    eos_tlv_info_t info = { EOS_TLV_INFO_MAGIC, TLV_AREA_LEN };
    eos_tlv_entry_hdr_t ent = { EOS_TLV_MIN_SEC_VER, sizeof(uint32_t) };
    memcpy(tlv, &info, sizeof(info));
    memcpy(tlv + sizeof(info), &ent, sizeof(ent));
    memcpy(tlv + TLV_VALUE_OFF, &sec_ver, sizeof(sec_ver));

    uint8_t digest[EOS_SHA256_DIGEST_SIZE];
    eos_sha256(tlv, TLV_AREA_LEN, digest);
    hdr.tlv_len = TLV_AREA_LEN;
    memcpy(hdr.tlv_hash, digest, EOS_IMG_TLV_HASH_LEN);

    /* Signature over the prefix, precomputed by tools/gen_fw_update_test_sigs.py
     * for exactly the field values above. Every other sec_ver would need its
     * own entry there, because tlv_hash is inside the signed prefix. */
    switch (sec_ver) {
    case 3:  memcpy(hdr.signature, eos_test_sig_fw_update_sec_ver_3, EOS_SIG_MAX_SIZE); break;
    case 9:  memcpy(hdr.signature, eos_test_sig_fw_update_sec_ver_9, EOS_SIG_MAX_SIZE); break;
    default: printf("[FAIL] no fixture signature for sec_ver %u\n", (unsigned)sec_ver); exit(1);
    }

    memset(out, 0, IMAGE_BUF_LEN);
    memcpy(out, &hdr, sizeof(hdr));
    memcpy(out + sizeof(hdr), payload, PAYLOAD_SIZE);
    memcpy(out + STREAMED_LEN, tlv, TLV_AREA_LEN);
}

static void persist_bootctl(void)
{
    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    ASSERT(eos_bootctl_save(&bctl) == EOS_OK);
}

TEST(test_write_streams_tlv_then_finalize_rejects_below_floor)
{
    uint8_t image[IMAGE_BUF_LEN];
    eos_image_header_t hdr;
    eos_fw_update_ctx_t ctx;

    build_image(image, 3);
    memcpy(&hdr, image, sizeof(hdr));
    ASSERT(hdr.image_version == 0x00010000u);
    ASSERT(hdr.tlv_len == TLV_AREA_LEN);

    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_B) == EOS_OK);
    ASSERT(eos_fw_update_write(&ctx, image, IMAGE_BUF_LEN) == EOS_OK);
    ASSERT(eos_fw_update_get_state(&ctx) == EOS_FW_STATE_VERIFY);
    ASSERT(ctx.tlv_written == TLV_AREA_LEN);

    sim_counter = 9;

    ASSERT(eos_fw_update_finalize(&ctx, EOS_UPGRADE_TEST) == EOS_ERR_ANTI_ROLLBACK);
}

TEST(test_finalize_bad_signature_below_floor_reports_signature)
{
    uint8_t image[IMAGE_BUF_LEN];
    eos_fw_update_ctx_t ctx;

    build_image(image, 3);

    /* Corrupt the signature itself (not a signed field): verification
     * must fail, and per ADR-020 the counter is never consulted, so
     * even with the floor above this image's counter the refusal is
     * EOS_ERR_SIGNATURE, not EOS_ERR_ANTI_ROLLBACK. */
    eos_image_header_t *hdr = (eos_image_header_t *)image;
    hdr->signature[0] ^= 0xFF;

    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_B) == EOS_OK);
    ASSERT(eos_fw_update_write(&ctx, image, IMAGE_BUF_LEN) == EOS_OK);
    ASSERT(eos_fw_update_get_state(&ctx) == EOS_FW_STATE_VERIFY);

    sim_counter = 9;

    ASSERT(eos_fw_update_finalize(&ctx, EOS_UPGRADE_TEST) == EOS_ERR_SIGNATURE);
}

TEST(test_finalize_tampered_tlv_area_is_refused)
{
    uint8_t image[IMAGE_BUF_LEN];
    eos_fw_update_ctx_t ctx;

    build_image(image, 3);

    /* Flip the counter byte inside the TLV area after signing. The
     * header signature still verifies (tlv_hash is what it binds, and
     * it is untouched), but the TLV bytes no longer match that hash:
     * reading the counter must fail closed (EOS_ERR_INVALID) instead
     * of degrading to counter 0, which against a floor of 0 would
     * otherwise let the tampered image install. */
    image[STREAMED_LEN + TLV_VALUE_OFF] ^= 0xFF;

    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_B) == EOS_OK);
    ASSERT(eos_fw_update_write(&ctx, image, IMAGE_BUF_LEN) == EOS_OK);
    ASSERT(eos_fw_update_get_state(&ctx) == EOS_FW_STATE_VERIFY);

    sim_counter = 0;

    ASSERT(eos_fw_update_finalize(&ctx, EOS_UPGRADE_TEST) == EOS_ERR_INVALID);
}

TEST(test_write_does_not_reach_verify_until_tlv_arrives)
{
    uint8_t image[IMAGE_BUF_LEN];
    eos_fw_update_ctx_t ctx;

    build_image(image, 3);

    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_B) == EOS_OK);
    ASSERT(eos_fw_update_write(&ctx, image, STREAMED_LEN) == EOS_OK);
    ASSERT(eos_fw_update_get_state(&ctx) == EOS_FW_STATE_TLV);

    /* The TLV area is part of the container, so an outstanding TLV area
     * cannot report a finished transfer. */
    ASSERT(eos_fw_update_bytes_wanted(&ctx) != 0);
    ASSERT(eos_fw_update_progress(&ctx) < 100);

    ASSERT(eos_fw_update_finalize(&ctx, EOS_UPGRADE_TEST) == EOS_ERR_INVALID);

    ASSERT(eos_fw_update_write(&ctx, image + STREAMED_LEN, TLV_AREA_LEN) == EOS_OK);
    ASSERT(eos_fw_update_get_state(&ctx) == EOS_FW_STATE_VERIFY);
    ASSERT(eos_fw_update_bytes_wanted(&ctx) == 0);
    ASSERT(eos_fw_update_progress(&ctx) == 100);
}

TEST(test_write_rejects_bytes_past_the_image_container)
{
    uint8_t image[IMAGE_BUF_LEN + 1];
    eos_fw_update_ctx_t ctx;

    build_image(image, 3);
    image[IMAGE_BUF_LEN] = 0xA5;

    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_B) == EOS_OK);
    ASSERT(eos_fw_update_write(&ctx, image, IMAGE_BUF_LEN + 1) == EOS_ERR_INVALID);
}

/*
 * A block-framed transport asks how much of the container is still
 * outstanding so it can stop before its own padding. The header remainder
 * is all that is knowable until the header parses, because image_size and
 * tlv_len are fields inside it.
 */
TEST(test_bytes_wanted_tracks_the_remaining_container)
{
    uint8_t image[IMAGE_BUF_LEN];
    eos_fw_update_ctx_t ctx;

    build_image(image, 3);

    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_B) == EOS_OK);
    ASSERT(eos_fw_update_bytes_wanted(&ctx) == sizeof(eos_image_header_t));

    ASSERT(eos_fw_update_write(&ctx, image, sizeof(eos_image_header_t)) == EOS_OK);
    ASSERT(eos_fw_update_get_state(&ctx) == EOS_FW_STATE_PAYLOAD);
    ASSERT(eos_fw_update_bytes_wanted(&ctx) == PAYLOAD_SIZE + TLV_AREA_LEN);

    ASSERT(eos_fw_update_write(&ctx, image + sizeof(eos_image_header_t),
                               PAYLOAD_SIZE) == EOS_OK);
    ASSERT(eos_fw_update_get_state(&ctx) == EOS_FW_STATE_TLV);
    ASSERT(eos_fw_update_bytes_wanted(&ctx) == TLV_AREA_LEN);

    ASSERT(eos_fw_update_write(&ctx, image + STREAMED_LEN, TLV_AREA_LEN) == EOS_OK);
    ASSERT(eos_fw_update_get_state(&ctx) == EOS_FW_STATE_VERIFY);
    ASSERT(eos_fw_update_bytes_wanted(&ctx) == 0);
}

/*
 * The trailing byte used to be treated differently depending on where the
 * chunk boundary fell: sharing a call with the last container byte drove the
 * context to ERROR, while arriving in its own call did not. Both are the
 * same protocol mistake and both must report it without discarding a
 * container that was already received in full, and both must account for
 * exactly the container bytes they consumed.
 */
TEST(test_trailing_byte_is_rejected_the_same_across_chunk_boundaries)
{
    uint8_t image[IMAGE_BUF_LEN + 1];
    eos_fw_update_ctx_t single, split;
    int rc_single, rc_split;

    build_image(image, 3);
    image[IMAGE_BUF_LEN] = 0xA5;

    ASSERT(eos_fw_update_begin(&single, EOS_SLOT_B) == EOS_OK);
    rc_single = eos_fw_update_write(&single, image, IMAGE_BUF_LEN + 1);

    ASSERT(eos_fw_update_begin(&split, EOS_SLOT_B) == EOS_OK);
    ASSERT(eos_fw_update_write(&split, image, IMAGE_BUF_LEN) == EOS_OK);
    rc_split = eos_fw_update_write(&split, &image[IMAGE_BUF_LEN], 1);

    ASSERT(rc_single == EOS_ERR_INVALID);
    ASSERT(rc_split == rc_single);
    ASSERT(eos_fw_update_get_state(&single) == EOS_FW_STATE_VERIFY);
    ASSERT(eos_fw_update_get_state(&split) == eos_fw_update_get_state(&single));
    ASSERT(single.tlv_written == split.tlv_written);

    /* The rejected byte is counted by neither, so both totals are the
     * container length and the reported progress agrees. */
    ASSERT(single.total_received == IMAGE_BUF_LEN);
    ASSERT(single.total_received == split.total_received);
    ASSERT(eos_fw_update_progress(&single) == eos_fw_update_progress(&split));
}

/* The install loop of skills/eboot-fw-update/SKILL.md, on a transport that
 * delivers 256-byte blocks. The first block holds the whole header and the
 * start of the payload, and the last one ends in padding. */
TEST(test_block_sized_chunks_install_with_the_documented_loop)
{
    uint8_t stream[((IMAGE_BUF_LEN + 255) / 256) * 256];
    eos_fw_update_ctx_t ctx;
    size_t received = 0;
    int rc;
    uint32_t want;

    persist_bootctl();
    memset(stream, 0x1A, sizeof(stream));
    build_image(stream, 9);

    rc = eos_fw_update_begin(&ctx, EOS_SLOT_B);
    want = eos_fw_update_bytes_wanted(&ctx);
    while (rc == EOS_OK && want > 0) {
        const uint8_t *chunk = &stream[received];
        size_t len = 256;
        size_t used = 0;

        ASSERT(received < sizeof(stream));
        received += len;
        while (rc == EOS_OK && used < len && want > 0) {
            size_t n = len - used < want ? len - used : want;
            rc = eos_fw_update_write(&ctx, chunk + used, n);
            used += n;
            want = eos_fw_update_bytes_wanted(&ctx);
        }
    }

    ASSERT(rc == EOS_OK);
    ASSERT(received == sizeof(stream));
    ASSERT(memcmp(&sim_flash[SIM_SLOT_B_ADDR], stream, IMAGE_BUF_LEN) == 0);
    ASSERT(eos_fw_update_finalize(&ctx, EOS_UPGRADE_TEST) == EOS_OK);
}

TEST(test_finalize_accepts_tlv_counter_equal_to_floor)
{
    uint8_t image[IMAGE_BUF_LEN];
    eos_fw_update_ctx_t ctx;

    persist_bootctl();
    build_image(image, 9);

    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_B) == EOS_OK);
    ASSERT(eos_fw_update_write(&ctx, image, IMAGE_BUF_LEN) == EOS_OK);
    ASSERT(eos_fw_update_get_state(&ctx) == EOS_FW_STATE_VERIFY);

    sim_counter = 9;

    ASSERT(eos_fw_update_finalize(&ctx, EOS_UPGRADE_TEST) == EOS_OK);
}

/* ---- Active-slot protection ----
 *
 * begin() erases the whole target slot before a byte of the new image
 * arrives. Pointing it at the slot the device is running from destroyed
 * the running firmware; it must refuse and leave that slot untouched.
 */

static void persist_bootctl_active(eos_slot_t active)
{
    eos_bootctl_t bctl;
    eos_bootctl_init_defaults(&bctl);
    bctl.active_slot = active;
    ASSERT(eos_bootctl_save(&bctl) == EOS_OK);
}

TEST(test_begin_refuses_active_slot_and_leaves_it_intact)
{
    eos_fw_update_ctx_t ctx;

    persist_bootctl_active(EOS_SLOT_B);
    memset(&sim_flash[SIM_SLOT_B_ADDR], 0x5A, SIM_SLOT_B_SIZE);

    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_B) == EOS_ERR_INVALID);
    ASSERT(sim_flash[SIM_SLOT_B_ADDR] == 0x5A);
    ASSERT(sim_flash[SIM_SLOT_B_ADDR + SIM_SLOT_B_SIZE - 1] == 0x5A);
}

TEST(test_begin_accepts_inactive_slot)
{
    eos_fw_update_ctx_t ctx;

    persist_bootctl_active(EOS_SLOT_A);
    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_B) == EOS_OK);
    ASSERT(eos_fw_update_get_state(&ctx) == EOS_FW_STATE_HEADER);
}

TEST(test_begin_refuses_default_active_slot_without_bootctl)
{
    eos_fw_update_ctx_t ctx;

    /* No valid boot control block: the bootloader boots its defaults,
     * Slot A, so Slot A is the running image and must not be erased. */
    memset(&sim_flash[SIM_SLOT_A_ADDR], 0x5A, SIM_SLOT_A_SIZE);

    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_A) == EOS_ERR_INVALID);
    ASSERT(sim_flash[SIM_SLOT_A_ADDR] == 0x5A);
}

/* ---- Direct reads: eos_rollback_read_image_counter ----
 *
 * The finalize tests above exercise the counter reader indirectly,
 * through the install path. These pin the reader's own contract:
 * it parses the header at a flash address, binds the TLV area to
 * the header's signed tlv_hash, and reports the MIN_SEC_VER entry.
 * It does not verify the image signature — that ordering (signature
 * first, then counter) is finalize's job per ADR-020 — so placing
 * the image bytes in the slot directly is a faithful fixture here.
 */

TEST(test_read_image_counter_returns_tlv_counter)
{
    uint8_t image[IMAGE_BUF_LEN];
    uint32_t counter = 0;

    build_image(image, 9);
    memcpy(&sim_flash[SIM_SLOT_B_ADDR], image, IMAGE_BUF_LEN);

    ASSERT(eos_rollback_read_image_counter(SIM_SLOT_B_ADDR, &counter) == EOS_OK);
    ASSERT(counter == 9);
}

TEST(test_read_image_counter_no_tlv_reports_zero)
{
    uint8_t image[IMAGE_BUF_LEN];
    uint32_t counter = 99;

    build_image(image, 9);
    /* tlv_len == 0 means the image makes no counter claim: the area
     * is unauthenticated and is not read; 0 is the conservative
     * reading (it can only fail against a device floor). */
    ((eos_image_header_t *)image)->tlv_len = 0;
    memcpy(&sim_flash[SIM_SLOT_B_ADDR], image, IMAGE_BUF_LEN);

    ASSERT(eos_rollback_read_image_counter(SIM_SLOT_B_ADDR, &counter) == EOS_OK);
    ASSERT(counter == 0);
}

TEST(test_read_image_counter_rejects_null_out)
{
    ASSERT(eos_rollback_read_image_counter(SIM_SLOT_B_ADDR, NULL) == EOS_ERR_INVALID);
}

TEST(test_read_image_counter_tampered_tlv_fails_closed)
{
    uint8_t image[IMAGE_BUF_LEN];
    uint32_t counter = 0;

    build_image(image, 3);
    /* Same tamper as the finalize case, read directly: the TLV
     * bytes no longer match the signed tlv_hash, so the reader
     * fails closed instead of trusting the raised counter. */
    image[STREAMED_LEN + TLV_VALUE_OFF] ^= 0xFF;
    memcpy(&sim_flash[SIM_SLOT_B_ADDR], image, IMAGE_BUF_LEN);

    ASSERT(eos_rollback_read_image_counter(SIM_SLOT_B_ADDR, &counter) == EOS_ERR_INVALID);
}

TEST(test_read_image_counter_erased_flash_fails)
{
    uint32_t counter = 0;

    /* The TEST wrapper leaves flash erased (0xFF): no valid header
     * parses, so the read must fail, never report a counter. */
    ASSERT(eos_rollback_read_image_counter(SIM_SLOT_A_ADDR, &counter) != EOS_OK);
}

int main(void)
{
    printf("Firmware update (finalize anti-rollback)\n\n");

    run_test_write_streams_tlv_then_finalize_rejects_below_floor();
    run_test_finalize_bad_signature_below_floor_reports_signature();
    run_test_finalize_tampered_tlv_area_is_refused();
    run_test_write_does_not_reach_verify_until_tlv_arrives();
    run_test_write_rejects_bytes_past_the_image_container();
    run_test_bytes_wanted_tracks_the_remaining_container();
    run_test_trailing_byte_is_rejected_the_same_across_chunk_boundaries();
    run_test_block_sized_chunks_install_with_the_documented_loop();
    run_test_finalize_accepts_tlv_counter_equal_to_floor();
    run_test_begin_refuses_active_slot_and_leaves_it_intact();
    run_test_begin_accepts_inactive_slot();
    run_test_begin_refuses_default_active_slot_without_bootctl();
    run_test_read_image_counter_returns_tlv_counter();
    run_test_read_image_counter_no_tlv_reports_zero();
    run_test_read_image_counter_rejects_null_out();
    run_test_read_image_counter_tampered_tlv_fails_closed();
    run_test_read_image_counter_erased_flash_fails();

    printf("\n%d/%d passed\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
