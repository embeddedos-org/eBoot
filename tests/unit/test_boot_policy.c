// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_boot_policy.c
 * @brief Which slot eos_boot_policy_select() picks, branch by branch.
 *
 * test_watchdog_rollback.c covers exhausted boot attempts. This suite covers
 * the rest: a pending slot, the active slot, the fallback to the other slot,
 * and no bootable slot. Slot validity is scripted at the slot-manager
 * boundary, so no signed image is needed.
 */

#include "eos_bootctl.h"
#include "eos_boot_log.h"
#include "eos_hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int  eos_boot_policy_select(eos_bootctl_t *bctl, eos_slot_t *selected);
extern bool eos_boot_policy_should_recover(const eos_bootctl_t *bctl);
extern bool eos_boot_policy_is_test_boot(const eos_bootctl_t *bctl);
extern bool eos_boot_policy_is_confirmed(const eos_bootctl_t *bctl);

/* ---- Slot manager boundary ---- */

static bool slot_valid[2];

bool eos_slot_is_valid(eos_slot_t slot)
{
    return slot <= EOS_SLOT_B && slot_valid[slot];
}

/* ---- Simulated board ---- */

#define SIM_FLASH_SIZE  0x4000u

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

static const eos_board_ops_t sim_ops = {
    .flash_size          = SIM_FLASH_SIZE,
    .bootctl_addr        = 0x1000,
    .bootctl_backup_addr = 0x2000,
    .log_addr            = 0x3000,
    .flash_read          = sim_flash_read,
    .flash_write         = sim_flash_write,
    .flash_erase         = sim_flash_erase,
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
    slot_valid[EOS_SLOT_A] = true;
    slot_valid[EOS_SLOT_B] = true;
    eos_hal_init(&sim_ops);
    eos_boot_log_init(0);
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

/* ---- Boot log ---- */

/* How often the log holds this event for this slot. */
static int logged(uint32_t event, uint32_t slot)
{
    int n = 0;
    for (uint32_t i = 0; i < eos_boot_log_get_head(); i++) {
        eos_boot_log_entry_t entry;
        ASSERT(eos_boot_log_read(i, &entry) == EOS_OK);
        n += (entry.event == event && entry.slot == slot);
    }
    return n;
}

/* ---- Tests ---- */

TEST(test_valid_active_slot_is_selected)
{
    eos_bootctl_t bctl;
    eos_slot_t selected = EOS_SLOT_NONE;

    eos_bootctl_init_defaults(&bctl);
    bctl.active_slot = EOS_SLOT_B;

    ASSERT(eos_boot_policy_select(&bctl, &selected) == EOS_OK);
    ASSERT(selected == EOS_SLOT_B);
    ASSERT(bctl.active_slot == EOS_SLOT_B);
    ASSERT(!(bctl.flags & EOS_FLAG_ROLLBACK));
    ASSERT(logged(EOS_LOG_SLOT_SELECTED, EOS_SLOT_B) == 1);
}

TEST(test_valid_pending_slot_becomes_the_active_test_boot)
{
    eos_bootctl_t bctl;
    eos_slot_t selected = EOS_SLOT_NONE;

    eos_bootctl_init_defaults(&bctl);
    bctl.confirmed_slot = EOS_SLOT_A;
    bctl.pending_slot = EOS_SLOT_B;
    bctl.flags = EOS_FLAG_UPGRADE_PENDING;

    ASSERT(eos_boot_policy_select(&bctl, &selected) == EOS_OK);
    ASSERT(selected == EOS_SLOT_B);
    ASSERT(bctl.active_slot == EOS_SLOT_B);
    ASSERT(bctl.confirmed_slot == EOS_SLOT_A);
    ASSERT(eos_boot_policy_is_test_boot(&bctl));

    /* The request is used up: the next boot does not take it again. */
    ASSERT(bctl.pending_slot == EOS_SLOT_NONE);
    ASSERT(!(bctl.flags & EOS_FLAG_UPGRADE_PENDING));
    ASSERT(logged(EOS_LOG_SLOT_SELECTED, EOS_SLOT_B) == 1);
}

TEST(test_invalid_pending_slot_is_dropped_and_the_active_slot_boots)
{
    eos_bootctl_t bctl, stored;
    eos_slot_t selected = EOS_SLOT_NONE;

    eos_bootctl_init_defaults(&bctl);
    bctl.pending_slot = EOS_SLOT_B;
    bctl.flags = EOS_FLAG_UPGRADE_PENDING;
    slot_valid[EOS_SLOT_B] = false;

    ASSERT(eos_boot_policy_select(&bctl, &selected) == EOS_OK);
    ASSERT(selected == EOS_SLOT_A);
    ASSERT(bctl.active_slot == EOS_SLOT_A);
    ASSERT(logged(EOS_LOG_IMAGE_INVALID, EOS_SLOT_B) == 1);

    /* Dropped on flash too, not only for this boot. */
    ASSERT(eos_bootctl_load(&stored) == EOS_OK);
    ASSERT(stored.pending_slot == EOS_SLOT_NONE);
    ASSERT(!(stored.flags & EOS_FLAG_UPGRADE_PENDING));
}

/* The slot number alone is not a request. */
TEST(test_pending_slot_without_the_flag_is_ignored)
{
    eos_bootctl_t bctl;
    eos_slot_t selected = EOS_SLOT_NONE;

    eos_bootctl_init_defaults(&bctl);
    bctl.pending_slot = EOS_SLOT_B;

    ASSERT(eos_boot_policy_select(&bctl, &selected) == EOS_OK);
    ASSERT(selected == EOS_SLOT_A);
    ASSERT(!eos_boot_policy_is_test_boot(&bctl));
}

static void check_fallback(eos_slot_t broken, eos_slot_t good)
{
    eos_bootctl_t bctl;
    eos_slot_t selected = EOS_SLOT_NONE;

    setup();
    eos_bootctl_init_defaults(&bctl);
    bctl.active_slot = broken;
    slot_valid[broken] = false;

    ASSERT(eos_boot_policy_select(&bctl, &selected) == EOS_OK);
    ASSERT(selected == good);
    ASSERT(bctl.active_slot == (uint32_t)good);
    ASSERT(bctl.flags & EOS_FLAG_ROLLBACK);
    ASSERT(logged(EOS_LOG_ROLLBACK, good) == 1);
}

TEST(test_invalid_active_slot_falls_back_to_the_other)
{
    check_fallback(EOS_SLOT_A, EOS_SLOT_B);
    check_fallback(EOS_SLOT_B, EOS_SLOT_A);
}

TEST(test_no_valid_slot_selects_nothing_and_is_logged)
{
    eos_bootctl_t bctl;
    eos_slot_t selected = EOS_SLOT_A;

    eos_bootctl_init_defaults(&bctl);
    slot_valid[EOS_SLOT_A] = false;
    slot_valid[EOS_SLOT_B] = false;

    ASSERT(eos_boot_policy_select(&bctl, &selected) == EOS_ERR_NO_IMAGE);
    ASSERT(selected == EOS_SLOT_NONE);
    ASSERT(bctl.active_slot == EOS_SLOT_A);
    ASSERT(logged(EOS_LOG_BOOT_FAIL, EOS_SLOT_NONE) == 1);
}

TEST(test_flag_queries_read_their_own_flag_only)
{
    eos_bootctl_t bctl;

    eos_bootctl_init_defaults(&bctl);
    ASSERT(!eos_boot_policy_should_recover(&bctl));
    ASSERT(!eos_boot_policy_is_test_boot(&bctl));
    ASSERT(!eos_boot_policy_is_confirmed(&bctl));

    bctl.flags = EOS_FLAG_FORCE_RECOVERY;
    ASSERT(eos_boot_policy_should_recover(&bctl));
    bctl.flags = EOS_FLAG_FACTORY_RESET;
    ASSERT(eos_boot_policy_should_recover(&bctl));

    bctl.flags = EOS_FLAG_TEST_BOOT;
    ASSERT(eos_boot_policy_is_test_boot(&bctl));
    ASSERT(!eos_boot_policy_is_confirmed(&bctl));
    ASSERT(!eos_boot_policy_should_recover(&bctl));

    bctl.flags = EOS_FLAG_CONFIRMED;
    ASSERT(eos_boot_policy_is_confirmed(&bctl));
    ASSERT(!eos_boot_policy_is_test_boot(&bctl));
}

int main(void)
{
    printf("=== eBootloader: Boot Policy Slot Selection ===\n\n");

    run_test_valid_active_slot_is_selected();
    run_test_valid_pending_slot_becomes_the_active_test_boot();
    run_test_invalid_pending_slot_is_dropped_and_the_active_slot_boots();
    run_test_pending_slot_without_the_flag_is_ignored();
    run_test_invalid_active_slot_falls_back_to_the_other();
    run_test_no_valid_slot_selects_nothing_and_is_logged();
    run_test_flag_queries_read_their_own_flag_only();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
