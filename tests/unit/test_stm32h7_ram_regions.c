// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_stm32h7_ram_regions.c
 * @brief stm32h7: the device table lists the RAM the STM32H743 has
 *
 * The table put the 512 KiB of AXI SRAM at 0x20000000, where the part has the
 * 128 KiB DTCM. An OS that allocated from the region left the RAM.
 */

#include "eos_device_table.h"

void board_stm32h7_init_device_table(eos_device_table_t *table);

#include <stdio.h>
#include <stdlib.h>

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

static const eos_mem_region_t *region_at(const eos_device_table_t *table,
                                         uint32_t base)
{
    for (uint32_t i = 0; i < table->mem_region_count; i++) {
        if (table->mem_regions[i].base == base) return &table->mem_regions[i];
    }
    return NULL;
}

TEST(axi_sram_and_dtcm_are_two_usable_regions)
{
    eos_device_table_t table;
    board_stm32h7_init_device_table(&table);

    const eos_mem_region_t *axi = region_at(&table, 0x24000000);
    ASSERT(axi != NULL);
    ASSERT(axi->size == 512 * 1024 && axi->type == EOS_MEM_USABLE);

    const eos_mem_region_t *dtcm = region_at(&table, 0x20000000);
    ASSERT(dtcm != NULL);
    ASSERT(dtcm->size == 128 * 1024 && dtcm->type == EOS_MEM_USABLE);

    ASSERT(table.mem_region_count == 3);    /* and the flash */
}

int main(void)
{
    printf("\n=== stm32h7 RAM in the device table ===\n");
    run_axi_sram_and_dtcm_are_two_usable_regions();
    printf("\n  %d/%d passed\n\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
