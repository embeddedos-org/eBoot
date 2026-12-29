// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_pci_find_null.c
 * @brief PCI lookups on a NULL bus return NULL
 */

#include "eos_pci.h"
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

TEST(test_find_device_accepts_a_null_bus)
{
    ASSERT(eos_pci_find_device(NULL, 0x8086, 0x1234) == NULL);
}

TEST(test_find_class_accepts_a_null_bus)
{
    ASSERT(eos_pci_find_class(NULL, 0x0108) == NULL);
}

TEST(test_lookups_still_find_a_listed_device)
{
    static eos_pci_bus_t bus;

    bus.count = 1;
    bus.devices[0].vendor_id = 0x8086;
    bus.devices[0].device_id = 0x1234;
    bus.devices[0].class_code = 0x0108;

    ASSERT(eos_pci_find_device(&bus, 0x8086, 0x1234) == &bus.devices[0]);
    ASSERT(eos_pci_find_class(&bus, 0x0108) == &bus.devices[0]);
    ASSERT(eos_pci_find_device(&bus, 0x8086, 0x9999) == NULL);
    ASSERT(eos_pci_find_class(&bus, 0x0200) == NULL);
}

int main(void)
{
    printf("=== eBoot: PCI lookup NULL checks ===\n");

    run_test_find_device_accepts_a_null_bus();
    run_test_find_class_accepts_a_null_bus();
    run_test_lookups_still_find_a_listed_device();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
