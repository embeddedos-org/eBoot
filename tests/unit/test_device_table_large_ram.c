// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_device_table_large_ram.c
 * @brief Boards with 4 GiB of RAM or more report a usable region
 *
 * eos_mem_region_t.size is 32 bits wide. Ten ports assigned it their RAM size
 * of 4 GiB to 512 GiB, whose low 32 bits are 0, so the device table offered a
 * usable region of no bytes. s390 lost the top of its clock the same way.
 */

#include "eos_device_table.h"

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

typedef void (*init_fn)(eos_device_table_t *table);

void board_alpha_init_device_table(eos_device_table_t *table);
void board_cortex_a55_init_device_table(eos_device_table_t *table);
void board_cortex_a76_init_device_table(eos_device_table_t *table);
void board_ia64_init_device_table(eos_device_table_t *table);
void board_loongarch_init_device_table(eos_device_table_t *table);
void board_mips64_init_device_table(eos_device_table_t *table);
void board_parisc_init_device_table(eos_device_table_t *table);
void board_ppc64_init_device_table(eos_device_table_t *table);
void board_s390_init_device_table(eos_device_table_t *table);
void board_sparc64_init_device_table(eos_device_table_t *table);

static const struct { const char *name; init_fn init; } boards[] = {
    { "alpha", board_alpha_init_device_table },
    { "cortex_a55", board_cortex_a55_init_device_table },
    { "cortex_a76", board_cortex_a76_init_device_table },
    { "ia64", board_ia64_init_device_table },
    { "loongarch", board_loongarch_init_device_table },
    { "mips64", board_mips64_init_device_table },
    { "parisc", board_parisc_init_device_table },
    { "ppc64", board_ppc64_init_device_table },
    { "s390", board_s390_init_device_table },
    { "sparc64", board_sparc64_init_device_table },
};

TEST(every_board_has_usable_ram_that_ends_below_4_gib)
{
    for (size_t i = 0; i < sizeof(boards) / sizeof(boards[0]); i++) {
        eos_device_table_t table;
        int usable = 0;
        boards[i].init(&table);
        for (uint32_t r = 0; r < table.mem_region_count; r++) {
            const eos_mem_region_t *m = &table.mem_regions[r];
            if (m->type != EOS_MEM_USABLE) continue;
            usable++;
            if (m->base + (uint64_t)m->size != 0xFFFFF000u) {
                printf("%s: base 0x%x size 0x%x ", boards[i].name,
                       (unsigned)m->base, (unsigned)m->size);
                ASSERT(!"RAM of 4 GiB or more does not reach the limit");
            }
        }
        ASSERT(usable == 1);
    }
}

TEST(s390_clocks_are_the_largest_value_the_field_holds)
{
    eos_device_table_t table;
    board_s390_init_device_table(&table);
    ASSERT(table.cpu_clock_hz == UINT32_MAX);
    ASSERT(table.bus_clock_hz == UINT32_MAX);
    ASSERT(table.periph_clock_hz == UINT32_MAX);
}

TEST(a_region_that_fits_is_not_changed)
{
    ASSERT(eos_mem_region_fit(0x80000000u, 0x20000000u) == 0x20000000u);
    ASSERT(eos_mem_region_fit(0x80000000u, 0x7FFFF000u) == 0x7FFFF000u);
    ASSERT(eos_mem_region_fit(0x80000000u, 0x80000000u) == 0x7FFFF000u);
    ASSERT(eos_mem_region_fit(0, 1ULL << 32) == 0xFFFFF000u);
    ASSERT(eos_mem_region_fit(0xFFFFFFFFu, 1ULL << 32) == 0);
}

int main(void)
{
    printf("\n=== device table: RAM of 4 GiB and more ===\n");
    run_every_board_has_usable_ram_that_ends_below_4_gib();
    run_s390_clocks_are_the_largest_value_the_field_holds();
    run_a_region_that_fits_is_not_changed();
    printf("\n  %d/%d passed\n\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
