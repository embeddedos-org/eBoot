// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_pci_bar_type.c
 * @brief PCI enumeration flags a 64-bit BAR0
 */

/* One translation unit, so the config-space hook reaches the file's own
 * accessor. eboot_core carries its own copy and is not linked. */
#define EBLDR_TEST_PCI_CONFIG
#include "../../core/pci_enum.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) \
    static void name(void); \
    static void run_##name(void) { \
        printf("  %-50s ", #name); \
        tests_run++; \
        name(); \
        tests_passed++; \
        printf("[PASS]\n"); \
    } \
    static void name(void)

#define ASSERT(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while(0)

/* ---- Fake config space ---- */

#define ECAM 0x10000000u

typedef struct {
    uint8_t  bus, dev, func;
    uint32_t regs[16];
} fake_fn_t;

static fake_fn_t g_fns[64];
static int g_count;

uint32_t ebldr_test_pci_read32(uint32_t addr)
{
    uint32_t off = addr - ECAM;

    for (int i = 0; i < g_count; i++) {
        if (g_fns[i].bus == ((off >> 20) & 0xFF) &&
            g_fns[i].dev == ((off >> 15) & 0x1F) &&
            g_fns[i].func == ((off >> 12) & 0x07) &&
            (off & 0xFFF) < sizeof(g_fns[i].regs))
            return g_fns[i].regs[(off & 0xFFF) / 4];
    }
    return 0xFFFFFFFFu;   /* nothing there: master abort */
}

static uint32_t *add_fn(uint8_t bus, uint8_t dev, uint8_t func,
                        uint32_t id, uint32_t header_type)
{
    ASSERT(g_count < (int)(sizeof(g_fns) / sizeof(g_fns[0])));
    fake_fn_t *f = &g_fns[g_count++];

    memset(f, 0, sizeof(*f));
    f->bus = bus;
    f->dev = dev;
    f->func = func;
    f->regs[0] = id;
    f->regs[3] = header_type << 16;
    return f->regs;
}

static eos_pci_bus_t g_bus;

static int scan(void)
{
    ASSERT(eos_pci_init(&g_bus, ECAM) == 0);
    return eos_pci_enumerate(&g_bus);
}

static bool is_64bit(uint32_t bar0)
{
    g_count = 0;
    uint32_t *regs = add_fn(0, 1, 0, 0x12348086, 0x00);
    regs[4] = bar0;
    regs[5] = 1;

    ASSERT(scan() == 1);
    ASSERT(g_bus.devices[0].bar[0] == bar0);
    return g_bus.devices[0].is_64bit;
}

TEST(test_64bit_memory_bar_is_flagged)
{
    ASSERT(is_64bit(0xFE000004));    /* 64-bit */
    ASSERT(is_64bit(0xFE00000C));    /* 64-bit, prefetchable */
}

TEST(test_other_bars_are_not_flagged)
{
    ASSERT(!is_64bit(0x00000000));   /* not implemented */
    ASSERT(!is_64bit(0xFE000000));   /* 32-bit */
    ASSERT(!is_64bit(0xFE000008));   /* 32-bit, prefetchable */
    ASSERT(!is_64bit(0x0000E005));   /* I/O at 0xE004: bit 2 is address */
}

int main(void)
{
    printf("=== eBoot: PCI 64-bit BAR flag ===\n");

    run_test_64bit_memory_bar_is_flagged();
    run_test_other_bars_are_not_flagged();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
