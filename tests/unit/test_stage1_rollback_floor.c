// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_stage1_rollback_floor.c
 * @brief Stage-1 boots the slot whose image is not below the rollback floor.
 *
 * The slot scan did not look at the security counter, so the policy selected
 * an image the jump then refused, and every boot ended in recovery although
 * the other slot was bootable. Runs the real eboot_main() with signed images.
 */

#include "eos_bootctl.h"
#include "eos_hal.h"
#include "eos_image.h"
#include "eos_image_tlv.h"
#include "eos_crypto_boot.h"
#include "../vectors/fw_update_test_sigs.h"
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int eboot_main(void);

#define SIM_FLASH_SIZE   (80 * 1024)
#define SIM_SLOT_A_ADDR  0x4000u
#define SIM_SLOT_B_ADDR  0xC000u
#define SIM_SLOT_SIZE    0x8000u
#define PAYLOAD_SIZE     256u

static uint8_t sim_flash[SIM_FLASH_SIZE];
static jmp_buf exit_jmp;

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

/* The keystore takes its trust anchor from OTP slot 0: serve the public half
 * of the key the fixture images are signed with, and no revocation. */
static int sim_otp_read(uint32_t offset, void *buf, size_t len)
{
    if (offset == 0x100u && len == sizeof(eos_test_sig_pubkey))
        memcpy(buf, eos_test_sig_pubkey, len);
    else
        memset(buf, offset == 0x140u ? 0xFF : 0, len);
    return EOS_OK;
}

/* Neither the application nor the recovery loop returns to stage-1. */
static void sim_jump(uint32_t addr)
{
    (void)addr;
    longjmp(exit_jmp, 1);
}

static int sim_uart_init(uint32_t baud) { (void)baud; return EOS_OK; }
static int sim_uart_send(const void *buf, size_t len)
{
    (void)buf; (void)len;
    return EOS_OK;
}
static int sim_uart_recv(void *buf, size_t len, uint32_t timeout_ms)
{
    (void)buf; (void)len; (void)timeout_ms;
    longjmp(exit_jmp, 2);
}

static eos_reset_reason_t sim_reset_reason(void) { return EOS_RESET_POWER_ON; }

/* The device floor: only the image with counter 9 may boot. */
static int sim_monotonic_read(uint32_t *value) { *value = 9; return EOS_OK; }

static const eos_board_ops_t sim_ops = {
    .flash_base          = 0,
    .flash_size          = SIM_FLASH_SIZE,
    .slot_a_addr         = SIM_SLOT_A_ADDR,
    .slot_a_size         = SIM_SLOT_SIZE,
    .slot_b_addr         = SIM_SLOT_B_ADDR,
    .slot_b_size         = SIM_SLOT_SIZE,
    .bootctl_addr        = 0x0000u,
    .bootctl_backup_addr = 0x1000u,
    .log_addr            = 0x2000u,
    .flash_read          = sim_flash_read,
    .flash_write         = sim_flash_write,
    .flash_erase         = sim_flash_erase,
    .get_reset_reason    = sim_reset_reason,
    .jump                = sim_jump,
    .uart_init           = sim_uart_init,
    .uart_send           = sim_uart_send,
    .uart_recv           = sim_uart_recv,
    .otp_read            = sim_otp_read,
    .monotonic_read      = sim_monotonic_read,
};

static void setup(void)
{
    memset(sim_flash, 0xFF, sizeof(sim_flash));
    eos_hal_init(&sim_ops);
}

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
        setup(); \
        printf("  %-58s ", #name); \
        tests_run++; \
        name(); \
        tests_passed++; \
        printf("[PASS]\n"); \
    } \
    static void name(void)

typedef enum { BOOT_RECOVERY, BOOT_SLOT_A, BOOT_SLOT_B } boot_result_t;

/* One stage-1 run: where it ended up. The fixtures' entry address does not
 * tell the slots apart, so the slot is the one the control block names. */
static boot_result_t run_stage1(void)
{
    eos_bootctl_t bctl;

    switch (setjmp(exit_jmp)) {
    case 0:
        (void)eboot_main();
        return BOOT_RECOVERY;
    case 1:
        break;
    default:
        return BOOT_RECOVERY;
    }
    ASSERT(eos_bootctl_load(&bctl) == EOS_OK);
    return bctl.active_slot == EOS_SLOT_B ? BOOT_SLOT_B : BOOT_SLOT_A;
}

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

TEST(test_pending_slot_below_the_floor_is_skipped)
{
    eos_bootctl_t bctl;

    build_image(&sim_flash[SIM_SLOT_A_ADDR], 9);
    build_image(&sim_flash[SIM_SLOT_B_ADDR], 3);
    eos_bootctl_init_defaults(&bctl);
    bctl.confirmed_slot = EOS_SLOT_A;
    bctl.pending_slot = EOS_SLOT_B;
    bctl.flags = EOS_FLAG_UPGRADE_PENDING;
    ASSERT(eos_bootctl_save(&bctl) == EOS_OK);

    ASSERT(run_stage1() == BOOT_SLOT_A);
    ASSERT(eos_bootctl_load(&bctl) == EOS_OK);
    ASSERT(bctl.pending_slot == EOS_SLOT_NONE);
}

TEST(test_active_slot_below_the_floor_falls_back)
{
    eos_bootctl_t bctl;

    build_image(&sim_flash[SIM_SLOT_A_ADDR], 9);
    build_image(&sim_flash[SIM_SLOT_B_ADDR], 3);
    eos_bootctl_init_defaults(&bctl);
    bctl.active_slot = EOS_SLOT_B;
    ASSERT(eos_bootctl_save(&bctl) == EOS_OK);

    ASSERT(run_stage1() == BOOT_SLOT_A);
}

/* With nothing bootable in either slot the answer is still recovery. */
TEST(test_both_slots_below_the_floor_enter_recovery)
{
    build_image(&sim_flash[SIM_SLOT_A_ADDR], 3);
    build_image(&sim_flash[SIM_SLOT_B_ADDR], 3);

    ASSERT(run_stage1() == BOOT_RECOVERY);
}

int main(void)
{
    printf("Stage-1 and the anti-rollback floor\n\n");

    run_test_pending_slot_below_the_floor_is_skipped();
    run_test_active_slot_below_the_floor_falls_back();
    run_test_both_slots_below_the_floor_enter_recovery();

    printf("\n%d/%d passed\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
