// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_pci_multifunction.c
 * @brief PCI enumeration lists functions 1-7 of multi-function devices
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

TEST(test_every_function_of_a_multifunction_device_is_listed)
{
    g_count = 0;
    add_fn(0, 1, 0, 0x12348086, 0x80);
    add_fn(0, 1, 1, 0x56788086, 0x00);
    add_fn(0, 1, 5, 0x9ABC8086, 0x00);   /* functions need not be contiguous */
    add_fn(0, 2, 0, 0x00011B36, 0x00);

    ASSERT(scan() == 4);

    const eos_pci_device_t *fn = eos_pci_find_device(&g_bus, 0x8086, 0x5678);
    ASSERT(fn != NULL);
    ASSERT(fn->bus == 0 && fn->dev == 1 && fn->func == 1);

    fn = eos_pci_find_device(&g_bus, 0x8086, 0x9ABC);
    ASSERT(fn != NULL);
    ASSERT(fn->dev == 1 && fn->func == 5);
}

TEST(test_each_function_keeps_its_own_registers)
{
    g_count = 0;
    add_fn(0, 1, 0, 0x12348086, 0x80);
    uint32_t *regs = add_fn(0, 1, 1, 0x56788086, 0x00);
    regs[2] = 0x01080000;    /* class */
    regs[4] = 0xFE000000;    /* BAR0 */
    regs[15] = 11;           /* interrupt line */

    ASSERT(scan() == 2);

    const eos_pci_device_t *fn = eos_pci_find_class(&g_bus, 0x0108);
    ASSERT(fn != NULL);
    ASSERT(fn->func == 1);
    ASSERT(fn->bar[0] == 0xFE000000);
    ASSERT(fn->irq_line == 11);
}

TEST(test_single_function_device_is_listed_once)
{
    /* Header type bit 7 clear, but the device decodes no function number
     * and answers at all eight. */
    g_count = 0;
    for (uint8_t f = 0; f < 8; f++)
        add_fn(0, 3, f, 0x00011B36, 0x00);

    ASSERT(scan() == 1);
    ASSERT(g_bus.devices[0].func == 0);
}

TEST(test_multifunction_bit_does_not_carry_to_the_next_device)
{
    g_count = 0;
    add_fn(0, 1, 0, 0x12348086, 0x80);
    add_fn(0, 2, 1, 0x56788086, 0x00);   /* no function 0: not a device */

    ASSERT(scan() == 1);
}

TEST(test_device_limit_holds_across_functions)
{
    g_count = 0;
    for (uint8_t d = 0; d < 5; d++)
        for (uint8_t f = 0; f < 8; f++)
            add_fn(0, d, f, 0x12348086, 0x80);

    ASSERT(scan() == EOS_PCI_MAX_DEVICES);
}

int main(void)
{
    printf("=== eBoot: PCI multi-function enumeration ===\n");

    run_test_every_function_of_a_multifunction_device_is_listed();
    run_test_each_function_keeps_its_own_registers();
    run_test_single_function_device_is_listed_once();
    run_test_multifunction_bit_does_not_carry_to_the_next_device();
    run_test_device_limit_holds_across_functions();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
