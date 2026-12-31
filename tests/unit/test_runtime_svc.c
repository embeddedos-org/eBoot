// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_runtime_svc.c
 * @brief Unit tests for runtime services (variable store)
 */

#include "eos_runtime_svc.h"
#include "eos_types.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) \
    static void name(void); \
    static void run_##name(void) { \
        eos_rtsvc_init(); \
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

TEST(test_set_get_variable)
{
    uint32_t value = 42;
    ASSERT(eos_rtsvc_set_variable("count", &value, sizeof(value)) == EOS_OK);

    uint32_t out = 0;
    uint32_t size = sizeof(out);
    ASSERT(eos_rtsvc_get_variable("count", &out, &size) == EOS_OK);
    ASSERT(out == 42);
    ASSERT(size == sizeof(uint32_t));
}

TEST(test_overwrite_variable)
{
    uint32_t v1 = 10, v2 = 20;
    eos_rtsvc_set_variable("x", &v1, sizeof(v1));
    eos_rtsvc_set_variable("x", &v2, sizeof(v2));

    uint32_t out = 0;
    uint32_t size = sizeof(out);
    eos_rtsvc_get_variable("x", &out, &size);
    ASSERT(out == 20);
}

TEST(test_delete_variable)
{
    uint32_t v = 99;
    eos_rtsvc_set_variable("temp", &v, sizeof(v));
    ASSERT(eos_rtsvc_delete_variable("temp") == EOS_OK);

    uint32_t out = 0;
    uint32_t size = sizeof(out);
    ASSERT(eos_rtsvc_get_variable("temp", &out, &size) != EOS_OK);
}

TEST(test_delete_middle_variable_keeps_the_others)
{
    uint32_t a = 1, b = 2, c = 3;
    eos_rtsvc_set_variable("a", &a, sizeof(a));
    eos_rtsvc_set_variable("b", &b, sizeof(b));
    eos_rtsvc_set_variable("c", &c, sizeof(c));

    ASSERT(eos_rtsvc_delete_variable("b") == EOS_OK);
    ASSERT(eos_rtsvc_delete_variable("b") == EOS_ERR_NOT_FOUND);
    ASSERT(eos_rtsvc_delete_variable("never-set") == EOS_ERR_NOT_FOUND);

    uint32_t out = 0;
    uint32_t size = sizeof(out);
    ASSERT(eos_rtsvc_get_variable("a", &out, &size) == EOS_OK && out == 1);
    size = sizeof(out);
    ASSERT(eos_rtsvc_get_variable("c", &out, &size) == EOS_OK && out == 3);
    size = sizeof(out);
    ASSERT(eos_rtsvc_get_variable("b", &out, &size) != EOS_OK);
}

TEST(test_get_nonexistent)
{
    uint32_t out = 0;
    uint32_t size = sizeof(out);
    ASSERT(eos_rtsvc_get_variable("nope", &out, &size) != EOS_OK);
}

TEST(test_null_args)
{
    ASSERT(eos_rtsvc_set_variable(NULL, "x", 1) == EOS_ERR_INVALID);
    ASSERT(eos_rtsvc_get_variable(NULL, NULL, NULL) == EOS_ERR_INVALID);
    ASSERT(eos_rtsvc_delete_variable(NULL) == EOS_ERR_INVALID);
}

TEST(test_string_variable)
{
    const char *msg = "hello boot";
    eos_rtsvc_set_variable("msg", msg, (uint32_t)(strlen(msg) + 1));

    char out[64] = {0};
    uint32_t size = sizeof(out);
    ASSERT(eos_rtsvc_get_variable("msg", out, &size) == EOS_OK);
    ASSERT(strcmp(out, "hello boot") == 0);
}

TEST(test_reject_invalid_variable_names)
{
    uint32_t value = 42;
    char long_name[EOS_RTSVC_MAX_VAR_NAME + 1];
    memset(long_name, 'a', sizeof(long_name));
    long_name[sizeof(long_name) - 1] = '\0';

    ASSERT(eos_rtsvc_set_variable("", &value, sizeof(value)) == EOS_ERR_INVALID);
    ASSERT(eos_rtsvc_set_variable(long_name, &value, sizeof(value)) == EOS_ERR_INVALID);

    /* Invalid names must not consume slots in the fixed-size variable store. */
    for (int i = 0; i < EOS_RTSVC_MAX_VARS; i++) {
        char name[EOS_RTSVC_MAX_VAR_NAME];
        snprintf(name, sizeof(name), "valid-%d", i);
        ASSERT(eos_rtsvc_set_variable(name, &value, sizeof(value)) == EOS_OK);
    }
}

TEST(test_full_store_refuses_a_new_variable)
{
    uint32_t value = 0, out = 0, size = sizeof(out);
    char name[EOS_RTSVC_MAX_VAR_NAME];

    for (uint32_t i = 0; i < EOS_RTSVC_MAX_VARS; i++) {
        snprintf(name, sizeof(name), "var-%u", (unsigned)i);
        ASSERT(eos_rtsvc_set_variable(name, &i, sizeof(i)) == EOS_OK);
    }
    ASSERT(eos_rtsvc_set_variable("one-more", &value, sizeof(value)) == EOS_ERR_FULL);
    ASSERT(eos_rtsvc_get_variable("one-more", &out, &size) == EOS_ERR_NOT_FOUND);

    /* an existing name can still be updated, and the others are intact */
    value = 1000;
    ASSERT(eos_rtsvc_set_variable("var-0", &value, sizeof(value)) == EOS_OK);
    for (uint32_t i = 0; i < EOS_RTSVC_MAX_VARS; i++) {
        snprintf(name, sizeof(name), "var-%u", (unsigned)i);
        size = sizeof(out);
        ASSERT(eos_rtsvc_get_variable(name, &out, &size) == EOS_OK);
        ASSERT(out == (i == 0 ? 1000u : i));
    }

    /* deleting one makes room */
    ASSERT(eos_rtsvc_delete_variable("var-3") == EOS_OK);
    ASSERT(eos_rtsvc_set_variable("one-more", &value, sizeof(value)) == EOS_OK);
}

TEST(test_variable_size_limit)
{
    uint8_t data[EOS_RTSVC_MAX_VAR_SIZE + 1];
    uint8_t out[EOS_RTSVC_MAX_VAR_SIZE];
    uint32_t size = sizeof(out);
    memset(data, 0x5A, sizeof(data));

    ASSERT(eos_rtsvc_set_variable("big", data, EOS_RTSVC_MAX_VAR_SIZE + 1) == EOS_ERR_FULL);
    ASSERT(eos_rtsvc_get_variable("big", out, &size) == EOS_ERR_NOT_FOUND);

    ASSERT(eos_rtsvc_set_variable("big", data, EOS_RTSVC_MAX_VAR_SIZE) == EOS_OK);
    size = sizeof(out);
    ASSERT(eos_rtsvc_get_variable("big", out, &size) == EOS_OK);
    ASSERT(size == EOS_RTSVC_MAX_VAR_SIZE);
    ASSERT(memcmp(out, data, sizeof(out)) == 0);
}

TEST(test_small_get_buffer_reports_the_needed_size)
{
    const uint8_t data[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    uint8_t out[8];
    uint32_t size = sizeof(data) - 1;
    memset(out, 0xEE, sizeof(out));

    ASSERT(eos_rtsvc_set_variable("eight", data, sizeof(data)) == EOS_OK);
    ASSERT(eos_rtsvc_get_variable("eight", out, &size) == EOS_ERR_FULL);
    ASSERT(size == sizeof(data));
    for (size_t i = 0; i < sizeof(out); i++)
        ASSERT(out[i] == 0xEE);   /* nothing copied */

    ASSERT(eos_rtsvc_get_variable("eight", out, &size) == EOS_OK);
    ASSERT(memcmp(out, data, sizeof(data)) == 0);
}

TEST(test_next_boot_slot)
{
    ASSERT(eos_rtsvc_get_next_boot() == EOS_SLOT_NONE);
    ASSERT(eos_rtsvc_set_next_boot(EOS_SLOT_B) == EOS_OK);
    ASSERT(eos_rtsvc_get_next_boot() == EOS_SLOT_B);
    ASSERT(eos_rtsvc_set_next_boot(EOS_SLOT_A) == EOS_OK);
    ASSERT(eos_rtsvc_get_next_boot() == EOS_SLOT_A);
}

TEST(test_time)
{
    ASSERT(eos_rtsvc_get_time() == 0);
}

int main(void)
{
    printf("=== eBootloader: Runtime Services Unit Tests ===\n\n");

    run_test_set_get_variable();
    run_test_overwrite_variable();
    run_test_delete_variable();
    run_test_delete_middle_variable_keeps_the_others();
    run_test_get_nonexistent();
    run_test_null_args();
    run_test_string_variable();
    run_test_reject_invalid_variable_names();
    run_test_full_store_refuses_a_new_variable();
    run_test_variable_size_limit();
    run_test_small_get_buffer_reports_the_needed_size();
    run_test_next_boot_slot();
    run_test_time();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
