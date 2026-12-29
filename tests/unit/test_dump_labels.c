// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_dump_labels.c
 * @brief The clock, DRAM and BMC dumps must not index a label table out of
 *        range, and must not print a valid label for a corrupt value.
 *
 * The sources are #included with EBOOT_ENABLE_PRINTF defined, as in
 * test_storage_dump.c: without it the clock and DRAM bodies are empty.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

#include "../../core/clock_init.c"
#include "../../core/dram_init.c"
#include "../../core/bmc_handoff.c"

/* dram_init.c asks the HAL for its ops; no test here initialises DRAM. */
const eos_board_ops_t *eos_hal_get_ops(void) { return NULL; }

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
        fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while(0)

static char out[512];

static void dump_clock(int v)
{
    eos_clock_config_t c;
    memset(&c, 0, sizeof(c));
    c.source = (eos_clk_source_t)v;
    eos_clock_dump(&c);
}

static void dump_dram(int v)
{
    eos_dram_config_t c;
    memset(&c, 0, sizeof(c));
    c.type = (eos_dram_type_t)v;
    eos_dram_dump(&c);
}

static void dump_bmc(int v)
{
    eos_bmc_handoff_t b;
    memset(&b, 0, sizeof(b));
    b.phase = (eos_bmc_boot_phase_t)v;
    eos_bmc_handoff_dump(&b);
}

static void dump_null(int v)
{
    (void)v;
    eos_clock_dump(NULL);
    eos_dram_dump(NULL);
    eos_bmc_handoff_dump(NULL);
}

/* Run a dump with stdout redirected into out[]. */
static void capture(void (*dump)(int), int value)
{
    char path[] = "/tmp/eboot_labelsXXXXXX";
    int fd = mkstemp(path);
    ASSERT(fd >= 0);
    fflush(stdout);
    int saved = dup(STDOUT_FILENO);
    ASSERT(saved >= 0);
    ASSERT(dup2(fd, STDOUT_FILENO) >= 0);
    dump(value);
    fflush(stdout);
    ASSERT(dup2(saved, STDOUT_FILENO) >= 0);
    close(saved);
    lseek(fd, 0, SEEK_SET);
    ssize_t n = read(fd, out, sizeof(out) - 1);
    ASSERT(n >= 0);
    out[n] = '\0';
    close(fd);
    unlink(path);
}

static void check(void (*dump)(int), const char *const *labels, int count)
{
    char want[32];
    for (int i = 0; i < count; i++) {
        capture(dump, i);
        snprintf(want, sizeof(want), "%s ", labels[i]);
        ASSERT(strstr(out, want) != NULL);
        ASSERT(strstr(out, "UNKNOWN") == NULL);
    }
    const int bad[] = { count, 0xFF, -1 };
    for (size_t i = 0; i < sizeof(bad)/sizeof(bad[0]); i++) {
        capture(dump, bad[i]);
        ASSERT(strstr(out, "UNKNOWN ") != NULL);
    }
}

TEST(test_clock_labels)
{
    static const char *const labels[] = {"HSI","HSE","PLL","LSI","LSE"};
    check(dump_clock, labels, 5);
}

TEST(test_dram_labels)
{
    static const char *const labels[] = {
        "DDR3","DDR3L","DDR4","LPDDR4","LPDDR4X","LPDDR5","DDR5"};
    check(dump_dram, labels, 7);
}

TEST(test_bmc_labels)
{
    static const char *const labels[] = {
        "START","STAGE0","STAGE1","OS_LOADING","COMPLETE","FAILED"};
    check(dump_bmc, labels, 6);
}

TEST(test_null_prints_nothing)
{
    capture(dump_null, 0);
    ASSERT(out[0] == '\0');
}

int main(void)
{
    printf("=== eBoot Dump Label Tests ===\n");

    run_test_clock_labels();
    run_test_dram_labels();
    run_test_bmc_labels();
    run_test_null_prints_nothing();

    printf("\nResults: %d/%d passed\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
