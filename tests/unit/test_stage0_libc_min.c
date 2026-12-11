// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_stage0_libc_min.c
 * @brief stage0/libc_min.c: the memcpy and memset stage-0 links.
 *
 * Stage-0 carries its own two functions so newlib's 470 bytes stay out of
 * a 16 KiB image. Every copy and clear in the first boot stage -- image
 * headers, digests, the boot-control block -- then goes through them, so
 * they are checked here against the host C library for every length from
 * 0 to 67 at every source and destination offset from 0 to 7: the bytes
 * written, the bytes around them, and the return value.
 *
 * The file is #included under other names, so this binary runs the
 * shipping source and still has the host's memcpy/memset/memcmp to
 * compare with.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define memcpy stage0_memcpy
#define memset stage0_memset
#include "../../stage0/libc_min.c"
#undef memcpy
#undef memset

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

#define MAX_LEN    67
#define MAX_OFF    8
#define GUARD      16
#define BUF_SIZE   (GUARD + MAX_OFF + MAX_LEN + GUARD)
#define CANARY     0xA5

static void fill_pattern(unsigned char *buf, size_t n, unsigned seed)
{
    for (size_t i = 0; i < n; i++)
        buf[i] = (unsigned char)(seed + i * 7u + (i >> 3));
}

TEST(memcpy_writes_exactly_the_bytes_asked_for)
{
    unsigned char src[BUF_SIZE], got[BUF_SIZE], want[BUF_SIZE];

    for (size_t len = 0; len <= MAX_LEN; len++) {
        for (size_t so = 0; so < MAX_OFF; so++) {
            for (size_t dof = 0; dof < MAX_OFF; dof++) {
                fill_pattern(src, sizeof(src), (unsigned)(len + so));
                memset(got, CANARY, sizeof(got));
                memset(want, CANARY, sizeof(want));
                memcpy(want + GUARD + dof, src + GUARD + so, len);

                void *ret = stage0_memcpy(got + GUARD + dof,
                                          src + GUARD + so, len);

                ASSERT(ret == got + GUARD + dof);
                /* the whole buffer: the copy, and nothing either side */
                ASSERT(memcmp(got, want, sizeof(got)) == 0);
            }
        }
    }
}

TEST(memcpy_leaves_the_source_alone)
{
    unsigned char src[BUF_SIZE], before[BUF_SIZE], dst[BUF_SIZE];

    fill_pattern(src, sizeof(src), 3);
    memcpy(before, src, sizeof(src));
    stage0_memcpy(dst, src, sizeof(src));
    ASSERT(memcmp(src, before, sizeof(src)) == 0);
    ASSERT(memcmp(dst, src, sizeof(src)) == 0);
}

TEST(memset_writes_exactly_the_bytes_asked_for)
{
    static const int values[] = { 0x00, 0xFF, 0x5A, 0x80 };
    unsigned char got[BUF_SIZE], want[BUF_SIZE];

    for (size_t v = 0; v < sizeof(values) / sizeof(values[0]); v++) {
        for (size_t len = 0; len <= MAX_LEN; len++) {
            for (size_t dof = 0; dof < MAX_OFF; dof++) {
                memset(got, CANARY, sizeof(got));
                memset(want, CANARY, sizeof(want));
                memset(want + GUARD + dof, values[v], len);

                void *ret = stage0_memset(got + GUARD + dof, values[v], len);

                ASSERT(ret == got + GUARD + dof);
                ASSERT(memcmp(got, want, sizeof(got)) == 0);
            }
        }
    }
}

/* memset takes an int and stores it as unsigned char: only the low eight
 * bits of the value are written. */
TEST(memset_stores_the_low_byte_of_its_value)
{
    unsigned char buf[8];

    memset(buf, CANARY, sizeof(buf));
    stage0_memset(buf + 2, 0x1234, 4);
    ASSERT(buf[1] == CANARY);
    ASSERT(buf[2] == 0x34 && buf[3] == 0x34 && buf[4] == 0x34 && buf[5] == 0x34);
    ASSERT(buf[6] == CANARY);

    stage0_memset(buf + 2, -1, 4);
    ASSERT(buf[2] == 0xFF && buf[5] == 0xFF);
}

int main(void)
{
    printf("\n=== stage-0 memcpy / memset ===\n");
    run_memcpy_writes_exactly_the_bytes_asked_for();
    run_memcpy_leaves_the_source_alone();
    run_memset_writes_exactly_the_bytes_asked_for();
    run_memset_stores_the_low_byte_of_its_value();
    printf("\n  %d/%d passed\n\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
