// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_fdt_load.c
 * @brief eos_fdt_load() from simulated flash
 */

#include "eos_fdt_loader.h"
#include "eos_hal.h"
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

/* A blob is written as big-endian words, names included. */
#define BLOB_WORDS  64
#define HDR_WORDS   10
#define NAME_CLK    0x636C6B00u     /* "clk", the only property name */

static uint8_t blob[BLOB_WORDS * 4];

static void put_word(uint32_t index, uint32_t v)
{
    ASSERT(index < BLOB_WORDS);
    blob[index * 4 + 0] = (uint8_t)(v >> 24);
    blob[index * 4 + 1] = (uint8_t)(v >> 16);
    blob[index * 4 + 2] = (uint8_t)(v >> 8);
    blob[index * 4 + 3] = (uint8_t)v;
}

/* Header, the given struct block, then the strings block. Returns the size. */
static uint32_t build_blob(const uint32_t *words, uint32_t count)
{
    const uint32_t hdr[HDR_WORDS] = {
        FDT_MAGIC,
        (HDR_WORDS + count + 1) * 4,    /* totalsize */
        HDR_WORDS * 4,                  /* off_dt_struct */
        (HDR_WORDS + count) * 4,        /* off_dt_strings */
        HDR_WORDS * 4,                  /* off_mem_rsvmap: not read */
        17, 16,                         /* version, last_comp_version */
        0,
        4,                              /* size_dt_strings */
        count * 4,                      /* size_dt_struct */
    };

    memset(blob, 0, sizeof(blob));
    for (uint32_t i = 0; i < HDR_WORDS; i++) put_word(i, hdr[i]);
    for (uint32_t i = 0; i < count; i++) put_word(HDR_WORDS + i, words[i]);
    put_word(HDR_WORDS + count, NAME_CLK);
    return (HDR_WORDS + count + 1) * 4;
}

#define WORDS(a) ((uint32_t)(sizeof(a) / sizeof((a)[0])))

/* The blob sits in simulated flash at an address that is not a host pointer,
 * so only a read through the HAL can reach it. */
#define FLASH_ADDR  0x8000u

static uint32_t reads_until_failure;    /* 0: the next read fails */

static int sim_flash_read(uint32_t addr, void *buf, size_t len)
{
    if (reads_until_failure == 0) return EOS_ERR_FLASH;
    reads_until_failure--;
    if (addr < FLASH_ADDR || addr - FLASH_ADDR > sizeof(blob) ||
        len > sizeof(blob) - (addr - FLASH_ADDR))
        return EOS_ERR_FLASH;
    memcpy(buf, &blob[addr - FLASH_ADDR], len);
    return EOS_OK;
}

static const eos_board_ops_t sim_ops = { .flash_read = sim_flash_read };

static uint8_t dest[sizeof(blob)];

static uint32_t setup(void)
{
    static const uint32_t tree[] = {
        FDT_BEGIN_NODE, 0,
        FDT_PROP, 4, 0, 0x22,
        FDT_END_NODE,
        FDT_END,
    };
    memset(dest, 0, sizeof(dest));
    reads_until_failure = UINT32_MAX;
    eos_hal_init(&sim_ops);
    return build_blob(tree, WORDS(tree));
}

TEST(test_a_blob_is_copied_from_flash)
{
    uint32_t size = setup();
    ASSERT(eos_fdt_load(FLASH_ADDR, dest, size) == 0);     /* exact fit */
    ASSERT(memcmp(dest, blob, size) == 0);
}

TEST(test_a_failed_read_is_reported)
{
    setup();
    reads_until_failure = 0;                               /* header */
    ASSERT(eos_fdt_load(FLASH_ADDR, dest, sizeof(dest)) == -9);
    reads_until_failure = 1;                               /* body */
    ASSERT(eos_fdt_load(FLASH_ADDR, dest, sizeof(dest)) == -9);
}

TEST(test_a_blob_larger_than_the_buffer_does_not_fit)
{
    uint32_t size = setup();
    ASSERT(eos_fdt_load(FLASH_ADDR, dest, size - 4) == -4);
    ASSERT(eos_fdt_load(FLASH_ADDR, dest, 16) == -4);      /* nor the header */
}

TEST(test_other_failures_keep_their_codes)
{
    setup();
    ASSERT(eos_fdt_load(FLASH_ADDR, NULL, sizeof(dest)) == -1);

    put_word(1, 8);                                        /* totalsize */
    ASSERT(eos_fdt_load(FLASH_ADDR, dest, sizeof(dest)) == -6);

    setup();
    put_word(2, 0x100000);                                 /* off_dt_struct */
    ASSERT(eos_fdt_load(FLASH_ADDR, dest, sizeof(dest)) == -6);

    setup();
    put_word(0, 0);                                        /* magic */
    ASSERT(eos_fdt_load(FLASH_ADDR, dest, sizeof(dest)) == -2);
}

int main(void)
{
    printf("=== eBootloader: FDT Load Tests ===\n\n");

    run_test_a_blob_is_copied_from_flash();
    run_test_a_failed_read_is_reported();
    run_test_a_blob_larger_than_the_buffer_does_not_fit();
    run_test_other_failures_keep_their_codes();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
