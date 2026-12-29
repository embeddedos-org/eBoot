// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_fw_slot_version.c
 * @brief eos_fw_get_slot_version() after an install, before the next boot.
 *
 * The versions in the control block were written only by the stage-1 scan, so
 * between an install and the reboot the new slot was reported as empty, or
 * with the version of the image it had replaced.
 */

#include "eos_fwsvc.h"
#include "eos_bootctl.h"
#include "eos_hal.h"
#include "eos_image.h"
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

/* The header an installed image starts with. The request reads nothing else;
 * the updater has authenticated the image by then. */
static void install(uint32_t addr, uint32_t version)
{
    eos_image_header_t hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.magic         = EOS_IMG_MAGIC;
    hdr.hdr_version   = EOS_IMAGE_HDR_VERSION;
    hdr.hdr_size      = (uint16_t)sizeof(eos_image_header_t);
    hdr.image_size    = 256;
    hdr.image_version = version;
    memcpy(&sim_flash[addr], &hdr, sizeof(hdr));
}

/* One test: the services keep the control block for the life of the process. */
TEST(test_slot_version_is_known_after_the_upgrade_request)
{
    eos_bootctl_t bctl;
    eos_fw_status_t status;
    uint32_t version = 0;

    /* As stage-1 left it: 1.0.0 in slot A, nothing in slot B. */
    eos_bootctl_init_defaults(&bctl);
    bctl.img_a_version = EOS_VERSION_MAKE(1, 0, 0);
    ASSERT(eos_bootctl_save(&bctl) == EOS_OK);
    ASSERT(eos_fw_get_slot_version(EOS_SLOT_B, &version) == EOS_ERR_NO_IMAGE);

    install(SIM_SLOT_B_ADDR, EOS_VERSION_MAKE(1, 2, 3));
    ASSERT(eos_fw_request_upgrade(EOS_SLOT_B, EOS_UPGRADE_TEST) == EOS_OK);
    ASSERT(eos_fw_get_slot_version(EOS_SLOT_B, &version) == EOS_OK);
    ASSERT(version == EOS_VERSION_MAKE(1, 2, 3));

    /* A newer image over it: not the version it replaced. */
    install(SIM_SLOT_B_ADDR, EOS_VERSION_MAKE(1, 3, 0));
    ASSERT(eos_fw_request_upgrade(EOS_SLOT_B, EOS_UPGRADE_PERMANENT) == EOS_OK);
    ASSERT(eos_fw_get_slot_version(EOS_SLOT_B, &version) == EOS_OK);
    ASSERT(version == EOS_VERSION_MAKE(1, 3, 0));

    /* Slot A is untouched, and the status and the saved block agree. */
    ASSERT(eos_fw_get_status(&status) == EOS_OK);
    ASSERT(status.active_version == EOS_VERSION_MAKE(1, 3, 0));
    ASSERT(status.previous_version == EOS_VERSION_MAKE(1, 0, 0));
    ASSERT(eos_bootctl_load(&bctl) == EOS_OK);
    ASSERT(bctl.img_b_version == EOS_VERSION_MAKE(1, 3, 0));

    /* No image in the slot is still reported as such. */
    memset(&sim_flash[SIM_SLOT_A_ADDR], 0xFF, SIM_SLOT_SIZE);
    ASSERT(eos_fw_request_upgrade(EOS_SLOT_A, EOS_UPGRADE_TEST) == EOS_OK);
    ASSERT(eos_fw_get_slot_version(EOS_SLOT_A, &version) == EOS_ERR_NO_IMAGE);
}

int main(void)
{
    printf("Slot version after an install\n\n");

    run_test_slot_version_is_known_after_the_upgrade_request();

    printf("\n%d/%d passed\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
