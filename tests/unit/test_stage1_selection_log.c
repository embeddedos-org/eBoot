// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_stage1_selection_log.c
 * @brief Stage-1 logs the selected slot once.
 *
 * The boot policy appends SLOT_SELECTED (detail 1 for a test boot) or ROLLBACK,
 * and stage-1's main() appended a second SLOT_SELECTED with detail 0. That took
 * another of the 32 log slots per boot, and called a test boot an ordinary one.
 */

#include "eos_bootctl.h"
#include "eos_boot_log.h"
#include "eos_hal.h"
#include "eos_image.h"
#include "../vectors/signed_image_fixture.h"
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int eboot_main(void);

#define SIM_FLASH_SIZE   (80 * 1024)
#define SIM_SLOT_A_ADDR  0x4000u
#define SIM_SLOT_B_ADDR  0xC000u
#define SIM_SLOT_SIZE    0x8000u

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
    if (offset == 0x100u && len == sizeof(eos_fixture_pubkey))
        memcpy(buf, eos_fixture_pubkey, len);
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
static int sim_monotonic_read(uint32_t *value) { *value = 0; return EOS_OK; }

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

static uint32_t count_events(uint32_t event, eos_boot_log_entry_t *last)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < EOS_BOOT_LOG_MAX; i++) {
        eos_boot_log_entry_t entry;
        ASSERT(eos_boot_log_read(i, &entry) == EOS_OK);
        if (entry.event == event) {
            *last = entry;
            n++;
        }
    }
    return n;
}

static void boot_slot_b_image(eos_bootctl_t *bctl)
{
    memcpy(&sim_flash[SIM_SLOT_B_ADDR], eos_fixture_image_good,
           EOS_FIXTURE_GOOD_LEN);
    ASSERT(eos_bootctl_save(bctl) == EOS_OK);
    ASSERT(run_stage1() == BOOT_SLOT_B);
}

TEST(test_plain_boot_logs_the_selection_once)
{
    eos_bootctl_t bctl;
    eos_boot_log_entry_t entry;

    eos_bootctl_init_defaults(&bctl);
    bctl.active_slot = EOS_SLOT_B;
    boot_slot_b_image(&bctl);

    ASSERT(count_events(EOS_LOG_SLOT_SELECTED, &entry) == 1);
    ASSERT(entry.slot == EOS_SLOT_B);
    ASSERT(entry.detail == 0);
}

TEST(test_test_boot_is_logged_as_one)
{
    eos_bootctl_t bctl;
    eos_boot_log_entry_t entry;

    eos_bootctl_init_defaults(&bctl);
    bctl.pending_slot = EOS_SLOT_B;
    bctl.flags = EOS_FLAG_UPGRADE_PENDING;
    boot_slot_b_image(&bctl);

    ASSERT(count_events(EOS_LOG_SLOT_SELECTED, &entry) == 1);
    ASSERT(entry.slot == EOS_SLOT_B);
    ASSERT(entry.detail == 1);
}

TEST(test_rollback_is_not_followed_by_a_selection)
{
    eos_bootctl_t bctl;
    eos_boot_log_entry_t entry;

    /* Slot A is active and empty, so the policy falls back to slot B. */
    eos_bootctl_init_defaults(&bctl);
    boot_slot_b_image(&bctl);

    ASSERT(count_events(EOS_LOG_ROLLBACK, &entry) == 1);
    ASSERT(entry.slot == EOS_SLOT_B);
    ASSERT(count_events(EOS_LOG_SLOT_SELECTED, &entry) == 0);
}

int main(void)
{
    printf("Stage-1 slot selection log\n\n");

    run_test_plain_boot_logs_the_selection_once();
    run_test_test_boot_is_logged_as_one();
    run_test_rollback_is_not_followed_by_a_selection();

    printf("\n%d/%d passed\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
