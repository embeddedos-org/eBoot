// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_riscv64_virt_flash.c
 * @brief riscv64_virt: flash writes and erases change the flash.
 *
 * The flash of the QEMU virt machine is a CFI NOR device (hw/block/
 * pflash_cfi01.c): a store is a command. The port used memcpy() and memset(),
 * so an image was sent as commands, nothing was programmed or erased, and
 * both calls returned EOS_OK.
 *
 * The model below follows pflash_cfi01.c for the commands the driver uses:
 * clear status, program, block erase with confirm, read array, status reads.
 * Unlike QEMU it can only clear bits when it programs, as NOR flash does.
 */

#include <stdbool.h>
#include <stdint.h>

#include "../../boards/riscv64_virt/board_riscv64_virt.c"

#include <stdio.h>
#include <stdlib.h>

#define BASE    0x20000000u
#define SECTOR  0x40000u
#define SECTORS 3u

static uint8_t  array[SECTORS * SECTOR];
static uint8_t  command;        /* 0: read array */
static bool     second_cycle;
static uint8_t  status;
static uint8_t  fail_with;      /* error bits the next operation reports */
static bool     never_ready;
static unsigned stores;

uint32_t eboot_test_flash_load(uint32_t addr)
{
    uint32_t value;
    if (command) return status * 0x00010001u;
    memcpy(&value, &array[addr - BASE], 4);
    return value;
}

void eboot_test_flash_store(uint32_t addr, uint32_t value)
{
    uint32_t offset = addr - BASE;
    uint8_t code = (uint8_t)value;

    stores++;
    if (second_cycle) {
        second_cycle = false;
        if (command == 0x40) {
            uint32_t old;
            memcpy(&old, &array[offset], 4);
            old &= value;
            memcpy(&array[offset], &old, 4);
        } else if (value == 0x00D000D0u) {
            memset(&array[offset & ~(SECTOR - 1)], 0xFF, SECTOR);
        } else {
            command = 0;
            return;
        }
        status = never_ready ? 0 : (uint8_t)(0x80 | fail_with);
        return;
    }
    if (value != code * 0x00010001u) return;    /* only one chip addressed */
    if (code == 0x50) {
        status = 0;
        command = 0;
    } else if (code == 0x40 || code == 0x20) {
        command = code;
        second_cycle = true;
    } else {
        command = 0;
    }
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

static const eos_board_ops_t *fresh(uint8_t fill)
{
    memset(array, fill, sizeof(array));
    command = 0;
    second_cycle = false;
    status = 0;
    fail_with = 0;
    never_ready = false;
    stores = 0;
    return board_riscv64_virt_get_ops();
}

/* The data holds the command codes a plain store would have triggered. */
TEST(written_bytes_are_in_the_flash)
{
    const uint8_t data[9] = { 0x20, 0xD0, 0xFF, 0x40, 0x50, 0x00, 0x70, 0x90, 0xE8 };
    const eos_board_ops_t *ops = fresh(0xFF);
    ASSERT(ops->flash_write(BASE + 0x100, data, sizeof(data)) == EOS_OK);
    ASSERT(memcmp(&array[0x100], data, sizeof(data)) == 0);
}

TEST(an_unaligned_write_leaves_its_neighbours_alone)
{
    const uint8_t data[6] = { 1, 2, 3, 4, 5, 6 };
    const uint8_t want[12] = { 0xFF, 0xFF, 0xFF, 1, 2, 3, 4, 5, 6, 0xFF, 0xFF, 0xFF };
    const eos_board_ops_t *ops = fresh(0xFF);
    ASSERT(ops->flash_write(BASE + 0x203, data, sizeof(data)) == EOS_OK);
    ASSERT(memcmp(&array[0x200], want, sizeof(want)) == 0);
}

TEST(a_single_byte_can_be_written)
{
    const uint8_t byte = 0xA5;
    const eos_board_ops_t *ops = fresh(0xFF);
    ASSERT(ops->flash_write(BASE + 2, &byte, 1) == EOS_OK);
    ASSERT(array[1] == 0xFF && array[2] == 0xA5 && array[3] == 0xFF);
}

TEST(erase_sets_the_sector_and_no_other)
{
    const eos_board_ops_t *ops = fresh(0x00);
    ASSERT(ops->flash_erase(BASE + SECTOR, 16) == EOS_OK);
    ASSERT(array[SECTOR - 1] == 0x00);
    ASSERT(array[SECTOR] == 0xFF);
    ASSERT(array[2 * SECTOR - 1] == 0xFF);
    ASSERT(array[2 * SECTOR] == 0x00);
}

TEST(erase_covers_every_sector_the_range_touches)
{
    const eos_board_ops_t *ops = fresh(0x00);
    ASSERT(ops->flash_erase(BASE + SECTOR - 1, 2) == EOS_OK);
    ASSERT(array[0] == 0xFF);
    ASSERT(array[2 * SECTOR - 1] == 0xFF);
    ASSERT(array[2 * SECTOR] == 0x00);
}

TEST(the_flash_is_readable_afterwards)
{
    const uint8_t byte = 0x12;
    const eos_board_ops_t *ops = fresh(0xFF);
    ASSERT(ops->flash_erase(BASE, 1) == EOS_OK);
    ASSERT(command == 0);
    ASSERT(ops->flash_write(BASE, &byte, 1) == EOS_OK);
    ASSERT(command == 0);
}

TEST(a_failed_operation_is_reported)
{
    const uint8_t byte = 0;
    const eos_board_ops_t *ops = fresh(0xFF);
    fail_with = 0x10;                               /* program error */
    ASSERT(ops->flash_write(BASE, &byte, 1) == EOS_ERR_FLASH);
    ASSERT(command == 0);
    fail_with = 0x20;                               /* erase error */
    ASSERT(ops->flash_erase(BASE, 1) == EOS_ERR_FLASH);
}

TEST(a_flash_that_never_gets_ready_does_not_hang_the_caller)
{
    const eos_board_ops_t *ops = fresh(0xFF);
    never_ready = true;
    ASSERT(ops->flash_erase(BASE, 1) == EOS_ERR_TIMEOUT);
}

TEST(a_range_outside_the_flash_is_refused_untouched)
{
    const uint8_t data[4] = { 0 };
    const eos_board_ops_t *ops = fresh(0xFF);
    ASSERT(ops->flash_write(BASE - 4, data, 4) == EOS_ERR_INVALID);
    ASSERT(ops->flash_write(0x22000000u - 2, data, 4) == EOS_ERR_INVALID);
    ASSERT(ops->flash_erase(0, 4096) == EOS_ERR_INVALID);
    ASSERT(ops->flash_erase(BASE + 4, 32u * 1024 * 1024) == EOS_ERR_INVALID);
    ASSERT(stores == 0);
}

TEST(an_empty_request_succeeds_without_an_access)
{
    const eos_board_ops_t *ops = fresh(0x00);
    ASSERT(ops->flash_write(BASE, NULL, 0) == EOS_OK);
    ASSERT(ops->flash_erase(BASE, 0) == EOS_OK);
    ASSERT(stores == 0);
}

int main(void)
{
    printf("\n=== riscv64_virt flash ===\n");
    run_written_bytes_are_in_the_flash();
    run_an_unaligned_write_leaves_its_neighbours_alone();
    run_a_single_byte_can_be_written();
    run_erase_sets_the_sector_and_no_other();
    run_erase_covers_every_sector_the_range_touches();
    run_the_flash_is_readable_afterwards();
    run_a_failed_operation_is_reported();
    run_a_flash_that_never_gets_ready_does_not_hang_the_caller();
    run_a_range_outside_the_flash_is_refused_untouched();
    run_an_empty_request_succeeds_without_an_access();
    printf("\n  %d/%d passed\n\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
