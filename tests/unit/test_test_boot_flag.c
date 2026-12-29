// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_test_boot_flag.c
 * @brief EOS_FLAG_TEST_BOOT is set for the image under test and no other.
 *
 * eos_fw_request_upgrade(EOS_UPGRADE_TEST) set the flag in the image that made
 * the request, and nothing cleared it when the test boot never happened, so a
 * confirmed image reported a test boot from the request on.
 *
 * Runs the real request (core/fw_services.c) and the real policy
 * (core/boot_policy.c) over a simulated control block. Slot validity is mocked
 * at the slot-manager boundary, as in test_watchdog_rollback.c.
 */

#include "eos_fwsvc.h"
#include "eos_bootctl.h"
#include "eos_hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int eos_boot_policy_select(eos_bootctl_t *bctl, eos_slot_t *selected);

#define SIM_FLASH_SIZE  0x3000u

static uint8_t sim_flash[SIM_FLASH_SIZE];
static bool slot_valid[2];

/* ---- Slot manager boundary ---- */

bool eos_slot_is_valid(eos_slot_t slot)
{
    if (slot > EOS_SLOT_B) return false;
    return slot_valid[slot];
}

int eos_slot_scan_all(void)
{
    return (int)slot_valid[EOS_SLOT_A] + (int)slot_valid[EOS_SLOT_B];
}

/* ---- Simulated board ---- */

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

static const eos_board_ops_t sim_ops = {
    .flash_base          = 0,
    .flash_size          = SIM_FLASH_SIZE,
    .bootctl_addr        = 0x0000u,
    .bootctl_backup_addr = 0x1000u,
    .log_addr            = 0x2000u,
    .flash_read          = sim_flash_read,
    .flash_write         = sim_flash_write,
    .flash_erase         = sim_flash_erase,
};

static void setup(void)
{
    memset(sim_flash, 0xFF, sizeof(sim_flash));
    slot_valid[EOS_SLOT_A] = true;
    slot_valid[EOS_SLOT_B] = true;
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

/* Slot A runs and is confirmed. */
static void confirmed_a(eos_bootctl_t *bctl)
{
    eos_bootctl_init_defaults(bctl);
    bctl->confirmed_slot = EOS_SLOT_A;
    bctl->flags          = EOS_FLAG_CONFIRMED;
}

TEST(test_request_does_not_start_a_test_boot)
{
    eos_bootctl_t bctl;
    eos_slot_t selected = EOS_SLOT_NONE;

    confirmed_a(&bctl);
    ASSERT(eos_bootctl_save(&bctl) == EOS_OK);

    /* Still running slot A, which is not under test. */
    ASSERT(eos_fw_request_upgrade(EOS_SLOT_B, EOS_UPGRADE_TEST) == EOS_OK);
    ASSERT(!eos_fw_is_test_boot());

    /* The next boot takes the pending slot, and that is the test boot. */
    ASSERT(eos_bootctl_load(&bctl) == EOS_OK);
    ASSERT(bctl.pending_slot == EOS_SLOT_B);
    ASSERT(bctl.flags & EOS_FLAG_UPGRADE_PENDING);
    ASSERT(eos_boot_policy_select(&bctl, &selected) == EOS_OK);
    ASSERT(selected == EOS_SLOT_B);
    ASSERT(bctl.flags & EOS_FLAG_TEST_BOOT);
}

TEST(test_invalid_pending_slot_leaves_no_test_boot)
{
    eos_bootctl_t bctl;
    eos_slot_t selected = EOS_SLOT_NONE;

    confirmed_a(&bctl);
    ASSERT(eos_bootctl_save(&bctl) == EOS_OK);
    ASSERT(eos_fw_request_upgrade(EOS_SLOT_B, EOS_UPGRADE_TEST) == EOS_OK);
    ASSERT(eos_bootctl_load(&bctl) == EOS_OK);

    slot_valid[EOS_SLOT_B] = false;
    ASSERT(eos_boot_policy_select(&bctl, &selected) == EOS_OK);
    ASSERT(selected == EOS_SLOT_A);
    ASSERT(bctl.pending_slot == EOS_SLOT_NONE);
    ASSERT(!(bctl.flags & EOS_FLAG_TEST_BOOT));
}

TEST(test_fallback_from_an_invalid_test_image_ends_the_test_boot)
{
    eos_bootctl_t bctl;
    eos_slot_t selected = EOS_SLOT_NONE;

    confirmed_a(&bctl);
    bctl.active_slot = EOS_SLOT_B;
    bctl.flags |= EOS_FLAG_TEST_BOOT;
    slot_valid[EOS_SLOT_B] = false;

    ASSERT(eos_boot_policy_select(&bctl, &selected) == EOS_OK);
    ASSERT(selected == EOS_SLOT_A);
    ASSERT(bctl.flags & EOS_FLAG_ROLLBACK);
    ASSERT(!(bctl.flags & EOS_FLAG_TEST_BOOT));
}

int main(void)
{
    printf("Test boot flag\n\n");

    run_test_request_does_not_start_a_test_boot();
    run_test_invalid_pending_slot_leaves_no_test_boot();
    run_test_fallback_from_an_invalid_test_image_ends_the_test_boot();

    printf("\n%d/%d passed\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
