// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_pci_bridge_bars.c
 * @brief A PCI bridge reports two BARs, not its bus numbers and windows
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

static void fill_bars(uint32_t *regs)
{
    for (uint32_t i = 0; i < 6; i++)
        regs[4 + i] = 0xF0000000u + (i << 20);
}

TEST(test_bridge_reports_two_bars)
{
    g_count = 0;
    uint32_t *regs = add_fn(0, 2, 0, 0x00011B36, 0x01);
    fill_bars(regs);
    regs[6] = 0x00020100;    /* primary 0, secondary 1, subordinate 2 */
    regs[7] = 0x0000F1F1;    /* I/O base and limit */
    regs[8] = 0xFE10FE10;    /* memory base and limit */

    ASSERT(scan() == 1);
    ASSERT(g_bus.devices[0].is_bridge);
    ASSERT(g_bus.devices[0].bar[0] == 0xF0000000);
    ASSERT(g_bus.devices[0].bar[1] == 0xF0100000);
    for (int i = 2; i < EOS_PCI_MAX_BARS; i++)
        ASSERT(g_bus.devices[0].bar[i] == 0);
}

TEST(test_endpoint_reports_six_bars)
{
    g_count = 0;
    fill_bars(add_fn(0, 1, 0, 0x12348086, 0x00));

    ASSERT(scan() == 1);
    ASSERT(!g_bus.devices[0].is_bridge);
    for (uint32_t i = 0; i < EOS_PCI_MAX_BARS; i++)
        ASSERT(g_bus.devices[0].bar[i] == 0xF0000000u + (i << 20));
}

int main(void)
{
    printf("=== eBoot: PCI bridge BARs ===\n");

    run_test_bridge_reports_two_bars();
    run_test_endpoint_reports_six_bars();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
