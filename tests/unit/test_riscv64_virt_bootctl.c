// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_riscv64_virt_bootctl.c
 * @brief riscv64_virt: the boot-control backup and the boot log are in flash.
 *
 * The ops table set neither bootctl_backup_addr nor log_addr, so both were 0:
 * every save erased and wrote address 0, and so did every log entry. On the
 * QEMU virt machine that is an access fault.
 *
 * The table's memory map is used as it ships. Only the flash operations are
 * replaced, by a RAM model that refuses an address outside the flash and
 * erases whole 256 KiB sectors.
 */

#include "board_riscv64_virt.h"
#include "eos_boot_log.h"
#include "eos_bootctl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SECTOR 0x40000u

static uint8_t flash[RISCV64_FLASH_SIZE];
static unsigned outside;        /* accesses that are not in the flash */

static uint8_t *cell(uint32_t addr, size_t len)
{
    if (addr < RISCV64_FLASH_BASE || len > sizeof(flash)
        || addr - RISCV64_FLASH_BASE > sizeof(flash) - len) {
        outside++;
        return NULL;
    }
    return &flash[addr - RISCV64_FLASH_BASE];
}

static int model_read(uint32_t addr, void *buf, size_t len)
{
    const uint8_t *p = cell(addr, len);
    if (!p) return EOS_ERR_FLASH;
    memcpy(buf, p, len);
    return EOS_OK;
}

static int model_write(uint32_t addr, const void *buf, size_t len)
{
    uint8_t *p = cell(addr, len);
    if (!p) return EOS_ERR_FLASH;
    for (size_t i = 0; i < len; i++) p[i] &= ((const uint8_t *)buf)[i];
    return EOS_OK;
}

static int model_erase(uint32_t addr, size_t len)
{
    if (!cell(addr, len)) return EOS_ERR_FLASH;
    uint32_t first = (addr - RISCV64_FLASH_BASE) / SECTOR;
    uint32_t last = (uint32_t)((addr - RISCV64_FLASH_BASE + len - 1) / SECTOR);
    memset(&flash[first * SECTOR], 0xFF, (last - first + 1) * SECTOR);
    return EOS_OK;
}

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) \
    static void name(void); \
    static void run_##name(void) { \
        printf("  %-58s ", #name); \
        tests_run++; \
        name(); \
        tests_passed++; \
        printf("[PASS]\n"); \
    } \
    static void name(void)

#define ASSERT(cond) do { \
    if (!(cond)) { \
        printf("[FAIL]\n    %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static eos_board_ops_t ops;

static void fresh(void)
{
    ops = *board_riscv64_virt_get_ops();
    ops.flash_read = model_read;
    ops.flash_write = model_write;
    ops.flash_erase = model_erase;
    memset(flash, 0xFF, sizeof(flash));
    outside = 0;
    eos_hal_init(&ops);
}

TEST(a_save_succeeds_and_stays_in_the_flash)
{
    eos_bootctl_t bctl;
    fresh();
    eos_bootctl_init_defaults(&bctl);
    ASSERT(eos_bootctl_save(&bctl) == EOS_OK);
    ASSERT(outside == 0);
}

TEST(the_backup_is_used_when_the_primary_is_lost)
{
    eos_bootctl_t bctl, loaded;
    fresh();
    eos_bootctl_init_defaults(&bctl);
    bctl.log_head = 7;
    ASSERT(eos_bootctl_save(&bctl) == EOS_OK);
    ASSERT(model_erase(ops.bootctl_addr, 1) == EOS_OK);
    memset(&loaded, 0, sizeof(loaded));
    ASSERT(eos_bootctl_load(&loaded) == EOS_OK);
    ASSERT(loaded.log_head == 7);
}

TEST(a_log_entry_is_written_to_the_flash)
{
    fresh();
    eos_boot_log_init(0);
    eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_NONE, 0);
    ASSERT(outside == 0);
    ASSERT(ops.log_addr != 0);
    ASSERT(flash[ops.log_addr - RISCV64_FLASH_BASE] != 0xFF
           || flash[ops.log_addr - RISCV64_FLASH_BASE + 4] != 0xFF);
}

/* Erasing one must not erase another, or the recovery image. */
TEST(each_block_has_an_erase_sector_of_its_own)
{
    fresh();
    uint32_t primary = ops.bootctl_addr / SECTOR;
    uint32_t backup = ops.bootctl_backup_addr / SECTOR;
    uint32_t boot_log = ops.log_addr / SECTOR;
    uint32_t recovery_end = (ops.recovery_addr + ops.recovery_size - 1) / SECTOR;
    ASSERT(primary != backup);
    ASSERT(primary != boot_log);
    ASSERT(backup != boot_log);
    ASSERT(backup > recovery_end);
    ASSERT(boot_log > recovery_end);
}

TEST(the_header_and_the_ops_table_agree)
{
    fresh();
    ASSERT(ops.bootctl_addr == RISCV64_BOOTCTL_ADDR);
    ASSERT(ops.bootctl_backup_addr == RISCV64_BOOTCTL_BACKUP_ADDR);
    ASSERT(ops.log_addr == RISCV64_LOG_ADDR);
}

int main(void)
{
    printf("\n=== riscv64_virt boot control and log ===\n");
    run_a_save_succeeds_and_stays_in_the_flash();
    run_the_backup_is_used_when_the_primary_is_lost();
    run_a_log_entry_is_written_to_the_flash();
    run_each_block_has_an_erase_sector_of_its_own();
    run_the_header_and_the_ops_table_agree();
    printf("\n  %d/%d passed\n\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
