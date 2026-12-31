// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_pci_ecam_base.c
 * @brief eos_pci_init() refuses an ECAM base the scan would misread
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

static eos_pci_bus_t g_bus;

TEST(test_misaligned_base_is_refused)
{
    ASSERT(eos_pci_init(&g_bus, 0x10100000) == -1);   /* bus 1 aliases bus 0 */
    ASSERT(eos_pci_init(&g_bus, 0x10200000) == -1);   /* bus 2 aliases bus 0 */
    ASSERT(eos_pci_init(&g_bus, 0x10000004) == -1);
}

TEST(test_refused_bus_cannot_be_enumerated)
{
    ASSERT(eos_pci_init(&g_bus, 0x10100000) == -1);
    ASSERT(g_bus.ecam_base == 0);
    ASSERT(eos_pci_enumerate(&g_bus) == -1);
}

TEST(test_aligned_base_is_accepted)
{
    ASSERT(eos_pci_init(&g_bus, 0x10000000) == 0);
    ASSERT(g_bus.ecam_base == 0x10000000);
    ASSERT(eos_pci_init(&g_bus, 0x10400000) == 0);
    ASSERT(eos_pci_init(&g_bus, 0xFFC00000) == 0);
}

TEST(test_null_bus_is_refused)
{
    ASSERT(eos_pci_init(NULL, 0x10000000) == -1);
}

int main(void)
{
    printf("=== eBoot: PCI ECAM base alignment ===\n");

    run_test_misaligned_base_is_refused();
    run_test_refused_bus_cannot_be_enumerated();
    run_test_aligned_base_is_accepted();
    run_test_null_bus_is_refused();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
