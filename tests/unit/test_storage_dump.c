// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_storage_dump.c
 * @brief eos_storage_dump() must not index types[] out of range.
 *
 * This lives in its own translation unit, separate from test_storage.c,
 * because the body of eos_storage_dump() is inside #ifdef
 * EBOOT_ENABLE_PRINTF. That macro is not defined for eboot_core, so in the
 * ordinary unit-test build the whole function is `(void)dev;` -- calling it
 * with an out-of-range type executes nothing and asserts nothing. A test
 * that only checks "it returned without crashing" therefore passes just as
 * happily with the bounds check removed, which was measured: reverting the
 * fix left test_storage at 7/7 passed.
 *
 * So storage.c is #included here and compiled with EBOOT_ENABLE_PRINTF
 * defined (see tests/CMakeLists.txt), giving one translation unit in which
 * the printing path is real, and stdout is captured so the emitted name can
 * actually be asserted.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

#include "../../core/storage.c"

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

/* Run eos_storage_dump() with stdout redirected, and return what it
   printed in `out`. stdout is restored before returning, so a failure
   after this point still reports normally. */
static void dump_capture(const eos_storage_dev_t *dev, char *out, size_t outsz)
{
    char path[] = "/tmp/eboot_dumpXXXXXX";
    int fd = mkstemp(path);
    ASSERT(fd >= 0);

    int saved = dup(STDOUT_FILENO);
    ASSERT(saved >= 0);
    fflush(stdout);
    ASSERT(dup2(fd, STDOUT_FILENO) >= 0);

    eos_storage_dump(dev);

    fflush(stdout);
    ASSERT(dup2(saved, STDOUT_FILENO) >= 0);
    close(saved);

    lseek(fd, 0, SEEK_SET);
    ssize_t n = read(fd, out, outsz - 1);
    ASSERT(n >= 0);
    out[n] = '\0';
    close(fd);
    unlink(path);
}

static eos_storage_dev_t make_dev(eos_storage_type_t type)
{
    eos_storage_dev_t dev;
    memset(&dev, 0, sizeof(dev));
    dev.name        = "mock";
    dev.type        = type;
    dev.total_size  = 64u * 1024u;
    dev.sector_size = 4096u;
    dev.page_size   = 256u;
    dev.initialized = 1;
    return dev;
}

/* The regression itself: types[] holds 7 entries, so any type >= 7 was an
   out-of-bounds read whose result was printed. */
TEST(test_out_of_range_type_prints_unknown)
{
    char out[256];
    eos_storage_dev_t dev = make_dev((eos_storage_type_t)99);
    dump_capture(&dev, out, sizeof(out));
    ASSERT(strstr(out, "UNKNOWN") != NULL);
}

/* The boundary. types[] has 7 entries (0..6), so 7 is the first bad index
   and is the value an off-by-one would let through. */
TEST(test_first_out_of_range_type_prints_unknown)
{
    char out[256];
    eos_storage_dev_t dev = make_dev((eos_storage_type_t)7);
    dump_capture(&dev, out, sizeof(out));
    ASSERT(strstr(out, "UNKNOWN") != NULL);
}

/* Without this, a "fix" that printed UNKNOWN unconditionally would pass
   both tests above. The last valid index is the one worth pinning. */
TEST(test_in_range_types_print_their_own_name)
{
    char out[256];

    eos_storage_dev_t first = make_dev(EOS_STORAGE_SPI_NOR);
    dump_capture(&first, out, sizeof(out));
    ASSERT(strstr(out, "SPI_NOR") != NULL);
    ASSERT(strstr(out, "UNKNOWN") == NULL);

    eos_storage_dev_t last = make_dev((eos_storage_type_t)6);
    dump_capture(&last, out, sizeof(out));
    ASSERT(strstr(out, "INTERNAL") != NULL);
    ASSERT(strstr(out, "UNKNOWN") == NULL);
}

int main(void)
{
    printf("=== eBoot Storage Dump Bounds Tests ===\n");

    run_test_out_of_range_type_prints_unknown();
    run_test_first_out_of_range_type_prints_unknown();
    run_test_in_range_types_print_their_own_name();

    printf("\nResults: %d/%d passed\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
