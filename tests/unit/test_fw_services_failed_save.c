// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_fw_services_failed_save.c
 * @brief A firmware-services request whose save failed is not kept in RAM.
 *
 * core/fw_services.c changes its cached control block and then saves it. When
 * the save failed the cache kept the change: a retry was refused as already
 * done, and the next request that did save wrote the failed one with it.
 */

#include "eos_fwsvc.h"
#include "eos_bootctl.h"
#include "eos_hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SIM_FLASH_SIZE  0x3000u

static uint8_t sim_flash[SIM_FLASH_SIZE];
static bool fail_next_write;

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
    if (fail_next_write) {
        fail_next_write = false;
        return EOS_ERR_FLASH;
    }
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

/* The services cache the control block for the life of the process, so the
 * first request of every test is a failing one: it is the only thing that
 * makes the next call read flash again. Slot A is active and unconfirmed. */
static void setup(void)
{
    eos_bootctl_t bctl;

    memset(sim_flash, 0xFF, sizeof(sim_flash));
    fail_next_write = false;
    eos_hal_init(&sim_ops);
    eos_bootctl_init_defaults(&bctl);
    (void)eos_bootctl_save(&bctl);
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

static void load(eos_bootctl_t *bctl)
{
    ASSERT(eos_bootctl_load(bctl) == EOS_OK);
}

TEST(test_failed_permanent_request_can_be_retried)
{
    eos_bootctl_t bctl;

    fail_next_write = true;
    ASSERT(eos_fw_request_upgrade(EOS_SLOT_B, EOS_UPGRADE_PERMANENT) == EOS_ERR_FLASH);
    load(&bctl);
    ASSERT(bctl.active_slot == EOS_SLOT_A);

    ASSERT(eos_fw_request_upgrade(EOS_SLOT_B, EOS_UPGRADE_PERMANENT) == EOS_OK);
    load(&bctl);
    ASSERT(bctl.active_slot == EOS_SLOT_B);

    /* Leave the cache unloaded for the next test. */
    fail_next_write = true;
    ASSERT(eos_fw_request_recovery() == EOS_ERR_FLASH);
}

TEST(test_later_request_does_not_commit_a_failed_one)
{
    eos_bootctl_t bctl;

    fail_next_write = true;
    ASSERT(eos_fw_request_upgrade(EOS_SLOT_B, EOS_UPGRADE_PERMANENT) == EOS_ERR_FLASH);

    ASSERT(eos_fw_request_recovery() == EOS_OK);
    load(&bctl);
    ASSERT(bctl.flags == EOS_FLAG_FORCE_RECOVERY);
    ASSERT(bctl.active_slot == EOS_SLOT_A);
    ASSERT(bctl.confirmed_slot == EOS_SLOT_NONE);

    fail_next_write = true;
    ASSERT(eos_fw_request_recovery() == EOS_ERR_FLASH);
}

/* The other three calls that save go through the same rule. */
TEST(test_failed_recovery_request_is_dropped)
{
    eos_bootctl_t bctl;

    fail_next_write = true;
    ASSERT(eos_fw_request_recovery() == EOS_ERR_FLASH);
    fail_next_write = true;
    ASSERT(eos_fw_factory_reset() == EOS_ERR_FLASH);
    fail_next_write = true;
    ASSERT(eos_fw_confirm_running_image() == EOS_ERR_FLASH);

    ASSERT(eos_fw_request_upgrade(EOS_SLOT_B, EOS_UPGRADE_TEST) == EOS_OK);
    load(&bctl);
    ASSERT(bctl.pending_slot == EOS_SLOT_B);
    ASSERT(bctl.confirmed_slot == EOS_SLOT_NONE);
    ASSERT(!(bctl.flags & (EOS_FLAG_FORCE_RECOVERY | EOS_FLAG_FACTORY_RESET |
                           EOS_FLAG_CONFIRMED)));
}

int main(void)
{
    printf("Firmware services after a failed save\n\n");

    run_test_failed_permanent_request_can_be_retried();
    run_test_later_request_does_not_commit_a_failed_one();
    run_test_failed_recovery_request_is_dropped();

    printf("\n%d/%d passed\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
