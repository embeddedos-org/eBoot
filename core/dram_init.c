// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file dram_init.c
 * @brief DDR/DRAM initialization and training
 */

#include "eos_dram.h"
#include "eos_hal.h"
#include <string.h>
#ifdef EBOOT_ENABLE_PRINTF
#include <stdio.h>
#endif

int eos_dram_init(eos_dram_config_t *cfg)
{
    if (!cfg) return EOS_ERR_GENERIC;

    /* Board-specific DRAM controller init would go here.
     * Each board port provides the actual register programming. */
    const eos_board_ops_t *ops = eos_hal_get_ops();
    if (!ops) return EOS_ERR_GENERIC;

    /* Platform-specific init delegated to board port */
    cfg->training_done = false;
    return EOS_OK;
}

int eos_dram_train(eos_dram_config_t *cfg, eos_dram_training_t *result)
{
    if (!cfg || !result) return EOS_ERR_GENERIC;

    memset(result, 0, sizeof(*result));

    /* Hardware-specific training sequence:
     * 1. Write known patterns to DRAM
     * 2. Sweep read/write delays
     * 3. Find optimal DQS/CLK alignment
     * 4. Store trained values */

    result->valid = true;
    cfg->training_done = true;
    return EOS_OK;
}

#ifdef EBLDR_TEST_DRAM
/* Host tests supply the memory: base_addr is 32 bits wide and a host pointer
 * is not, and a stuck data line has to be simulated. */
void ebldr_test_dram_write(uint32_t addr, uint32_t value);
uint32_t ebldr_test_dram_read(uint32_t addr);
#define dram_write32 ebldr_test_dram_write
#define dram_read32  ebldr_test_dram_read
#else
static void dram_write32(uint32_t addr, uint32_t value)
{
    *(volatile uint32_t *)(uintptr_t)addr = value;
}

static uint32_t dram_read32(uint32_t addr)
{
    return *(const volatile uint32_t *)(uintptr_t)addr;
}
#endif

static int dram_test_pattern(uint32_t base, uint32_t words, uint32_t pattern)
{
    for (uint32_t i = 0; i < words; i++)
        dram_write32(base + i * 4, pattern ^ i);

    for (uint32_t i = 0; i < words; i++) {
        if (dram_read32(base + i * 4) != (pattern ^ i))
            return EOS_ERR_GENERIC;
    }
    return EOS_OK;
}

int eos_dram_test(const eos_dram_config_t *cfg)
{
    if (!cfg || !cfg->training_done) return EOS_ERR_GENERIC;

    /* Simple memory test: write pattern, read back, verify */
    uint32_t words = cfg->size_bytes / 4;
    if (words > 1024) words = 1024; /* Test first 4KB only during boot */

    /* The index only toggles bits 0-9, so the inverted pass is what drives
     * every data line both high and low. */
    int rc = dram_test_pattern(cfg->base_addr, words, 0xA5A5A5A5u);
    if (rc == EOS_OK)
        rc = dram_test_pattern(cfg->base_addr, words, ~0xA5A5A5A5u);
    return rc;
}

void eos_dram_dump(const eos_dram_config_t *cfg)
{
#ifdef EBOOT_ENABLE_PRINTF
    const char *types[] = {"DDR3","DDR3L","DDR4","LPDDR4","LPDDR4X","LPDDR5","DDR5"};
    _Static_assert(sizeof(types)/sizeof(types[0]) == EOS_DRAM_DDR5 + 1,
                   "label table out of step with eos_dram_type_t");
    if (!cfg) return;
    const char *type = (unsigned)cfg->type < sizeof(types)/sizeof(types[0])
                       ? types[cfg->type] : "UNKNOWN";
    printf("DRAM: %s %uMB @ 0x%08x (%u MHz, %u-bit)\n",
           type, cfg->size_bytes / (1024*1024),
           cfg->base_addr, cfg->clock_mhz, cfg->bus_width);
    printf("  CAS=%u ranks=%u banks=%u ECC=%s trained=%s\n",
           cfg->cas_latency, cfg->ranks, cfg->banks,
           cfg->ecc_enabled ? "yes" : "no",
           cfg->training_done ? "yes" : "no");
#else
    (void)cfg;
#endif
}
