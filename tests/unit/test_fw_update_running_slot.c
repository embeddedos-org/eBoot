// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_fw_update_running_slot.c
 * @brief The slot the device executes from is not an update target.
 *
 * eos_fw_request_upgrade(EOS_UPGRADE_PERMANENT) moves active_slot to the new
 * image at once. Until the reset the device still runs from the old slot, and
 * eos_fw_update_begin() took that slot for the inactive one and erased it.
 *
 * The state under test lasts until a reset, so this suite is a process of its
 * own: other suites start updates after a permanent request of an earlier test.
 */

#include "eos_fw_update.h"
#include "eos_fwsvc.h"
#include "eos_bootctl.h"
#include "eos_hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SIM_FLASH_SIZE   (64 * 1024)
#define SIM_SLOT_A_ADDR  0x4000u
#define SIM_SLOT_B_ADDR  0x8000u
#define SIM_SLOT_SIZE    0x4000u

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

TEST(test_begin_refuses_the_running_slot_after_a_permanent_request)
{
    eos_bootctl_t bctl;
    eos_fw_update_ctx_t ctx;

    /* The device runs from slot A. */
    eos_bootctl_init_defaults(&bctl);
    ASSERT(eos_bootctl_save(&bctl) == EOS_OK);
    memset(&sim_flash[SIM_SLOT_A_ADDR], 0x5A, SIM_SLOT_SIZE);
    ASSERT(eos_fw_switched_from() == EOS_SLOT_NONE);

    /* A test request leaves active_slot alone, so nothing changes yet. */
    ASSERT(eos_fw_request_upgrade(EOS_SLOT_B, EOS_UPGRADE_TEST) == EOS_OK);
    ASSERT(eos_fw_switched_from() == EOS_SLOT_NONE);
    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_B) == EOS_OK);

    ASSERT(eos_fw_request_upgrade(EOS_SLOT_B, EOS_UPGRADE_PERMANENT) == EOS_OK);
    ASSERT(eos_fw_switched_from() == EOS_SLOT_A);

    /* No reset yet: slot A is still executing. */
    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_A) == EOS_ERR_BUSY);
    ASSERT(sim_flash[SIM_SLOT_A_ADDR] == 0x5A);
    ASSERT(sim_flash[SIM_SLOT_A_ADDR + SIM_SLOT_SIZE - 1] == 0x5A);

    /* Switching back does not make slot B the running one: once A is active
     * again, B is an ordinary target and A is refused as the active slot. */
    ASSERT(eos_fw_request_upgrade(EOS_SLOT_A, EOS_UPGRADE_PERMANENT) == EOS_OK);
    ASSERT(eos_fw_switched_from() == EOS_SLOT_A);
    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_A) == EOS_ERR_INVALID);
    ASSERT(eos_fw_update_begin(&ctx, EOS_SLOT_B) == EOS_OK);
    ASSERT(sim_flash[SIM_SLOT_A_ADDR] == 0x5A);
}

int main(void)
{
    printf("Firmware update into the running slot\n\n");

    run_test_begin_refuses_the_running_slot_after_a_permanent_request();

    printf("\n%d/%d passed\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
