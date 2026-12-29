// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_fdt_versions.c
 * @brief Which device tree versions the FDT loader accepts
 */

#include "eos_fdt_loader.h"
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

#define WORD_VERSION    5
#define WORD_LAST_COMP  6

static int validate_versions(uint32_t version, uint32_t last_comp_version)
{
    static const uint32_t tree[] = {
        FDT_BEGIN_NODE, 0,
        FDT_PROP, 4, 0, 0x22,
        FDT_END_NODE,
        FDT_END,
    };
    uint32_t size = build_blob(tree, WORDS(tree));
    put_word(WORD_VERSION, version);
    put_word(WORD_LAST_COMP, last_comp_version);

    /* get_prop has to refuse for the same reason validate does. */
    int rc = eos_fdt_validate(blob, size);
    uint8_t buf[4];
    uint32_t len = sizeof(buf);
    ASSERT(eos_fdt_get_prop(blob, size, "/", "clk", buf, &len) == rc);
    return rc;
}

/* size_dt_struct is not part of a version 16 header. */
TEST(test_version_16_is_refused)
{
    ASSERT(validate_versions(16, 16) == -3);
}

TEST(test_a_blob_that_needs_a_newer_reader_is_refused)
{
    ASSERT(validate_versions(18, 18) == -3);
}

TEST(test_version_17_is_accepted)
{
    ASSERT(validate_versions(17, 16) == 0);
    ASSERT(validate_versions(17, 17) == 0);
}

/* A newer blob that says a version 17 reader can parse it. */
TEST(test_a_newer_backward_compatible_blob_is_accepted)
{
    ASSERT(validate_versions(18, 17) == 0);
}

int main(void)
{
    printf("=== eBootloader: FDT Version Tests ===\n\n");

    run_test_version_16_is_refused();
    run_test_a_blob_that_needs_a_newer_reader_is_refused();
    run_test_version_17_is_accepted();
    run_test_a_newer_backward_compatible_blob_is_accepted();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
