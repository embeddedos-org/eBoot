// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_fdt_cut_off_struct.c
 * @brief eos_fdt_get_prop() on a struct block that is cut off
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

/* Reads "clk" of a node as a 4-byte value. */
static int get_clk(uint32_t size, const char *path, uint32_t *value)
{
    uint8_t buf[4] = {0};
    uint32_t len = sizeof(buf);
    int rc = eos_fdt_get_prop(blob, size, path, "clk", buf, &len);
    *value = ((uint32_t)buf[0] << 24) | ((uint32_t)buf[1] << 16) |
             ((uint32_t)buf[2] << 8) | (uint32_t)buf[3];
    return rc;
}

/* / { a { }; with neither the root's END_NODE nor an FDT_END. */
TEST(test_a_struct_block_without_an_end_is_malformed)
{
    static const uint32_t only_root[] = { FDT_BEGIN_NODE, 0 };
    static const uint32_t after_child[] = {
        FDT_BEGIN_NODE, 0,
        FDT_BEGIN_NODE, 0x61000000u,                    /* "a" */
        FDT_END_NODE,
    };
    uint32_t value;
    uint32_t size = build_blob(only_root, WORDS(only_root));
    ASSERT(get_clk(size, "/", &value) == -6);
    size = build_blob(after_child, WORDS(after_child));
    ASSERT(get_clk(size, "/", &value) == -6);
}

TEST(test_an_end_inside_an_open_node_is_malformed)
{
    static const uint32_t tree[] = { FDT_BEGIN_NODE, 0, FDT_END };
    uint32_t value;
    uint32_t size = build_blob(tree, WORDS(tree));
    ASSERT(get_clk(size, "/", &value) == -6);
}

/* A whole tree without the property or the node is still "not found". */
TEST(test_a_complete_tree_still_reports_not_found)
{
    static const uint32_t tree[] = {
        FDT_BEGIN_NODE, 0, FDT_END_NODE, FDT_END,
    };
    uint32_t value;
    uint32_t size = build_blob(tree, WORDS(tree));
    ASSERT(get_clk(size, "/", &value) == -5);
    ASSERT(get_clk(size, "/nonesuch", &value) == -5);
}

int main(void)
{
    printf("=== eBootloader: FDT Cut-Off Struct Block Tests ===\n\n");

    run_test_a_struct_block_without_an_end_is_malformed();
    run_test_an_end_inside_an_open_node_is_malformed();
    run_test_a_complete_tree_still_reports_not_found();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
