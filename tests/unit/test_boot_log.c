// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_boot_log.c
 * @brief Unit tests for the boot log subsystem
 *
 * These exercise core/boot_log.c itself. The previous version of this file
 * defined its own eos_boot_log_* functions, so the linker never pulled
 * boot_log.c out of libeboot_core.a and the suite tested only its own stubs.
 * Only the platform below is stubbed: flash and the tick counter.
 */

#include "eos_boot_log.h"
#include "eos_hal.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int tests_run = 0;
static int tests_passed = 0;

#define ASSERT(condition)                                                     \
    do {                                                                      \
        if (!(condition)) {                                                   \
            fprintf(stderr, "[FAIL] %s:%d: %s\n",                             \
                    __FILE__, __LINE__, #condition);                          \
            exit(1);                                                          \
        }                                                                     \
    } while (0)

#define RUN(test)                                                             \
    do {                                                                      \
        reset_fixture();                                                      \
        tests_run++;                                                          \
        test();                                                               \
        tests_passed++;                                                       \
        printf("[PASS] %s\n", #test);                                         \
    } while (0)

/* ---- Simulated flash sector holding the log ---- */

#define LOG_BASE 0x8000u
#define LOG_BYTES (EOS_BOOT_LOG_MAX * sizeof(eos_boot_log_entry_t))

static uint8_t sim_flash[LOG_BYTES];
static uint32_t sim_base;
static int write_result;
static int read_result;
static int read_calls;
static int fail_read_number; /* 1-based; 0 = none */
static int erase_result;
static size_t write_limit; /* a write stops after this many bytes; 0 = none */
static int erases;
static int feeds;
static int feeds_at_erase;
static size_t erase_limit; /* an erase stops after this many bytes; 0 = none */
static bool erase_does_nothing;
static int stuck_slot;     /* does not erase; -1 = none */
static uint32_t erased_addr;
static size_t erased_size;
static uint32_t sim_tick;

static eos_board_ops_t sim_ops;

const eos_board_ops_t *eos_hal_get_ops(void)
{
    return &sim_ops;
}

uint32_t eos_hal_get_tick_ms(void)
{
    return ++sim_tick;
}

static int in_log(uint32_t addr, size_t len)
{
    return addr >= sim_base && (uint64_t)addr + len <= (uint64_t)sim_base + LOG_BYTES;
}

int eos_hal_flash_read(uint32_t addr, void *buf, size_t len)
{
    if (!buf || !in_log(addr, len))
        return EOS_ERR_INVALID;
    read_calls++;
    if (read_result != EOS_OK)
        return read_result;
    if (fail_read_number != 0 && read_calls == fail_read_number)
        return EOS_ERR_FLASH;
    memcpy(buf, sim_flash + (addr - sim_base), len);
    return EOS_OK;
}

int eos_hal_flash_write(uint32_t addr, const void *buf, size_t len)
{
    if (!buf || !in_log(addr, len))
        return EOS_ERR_INVALID;
    if (write_result != EOS_OK)
        return write_result;
    /* NOR: programming only clears bits. A write onto a written slot leaves
     * neither entry, which a memcpy here used to hide (#255). */
    size_t n = (write_limit != 0 && write_limit < len) ? write_limit : len;
    for (size_t i = 0; i < n; i++)
        sim_flash[addr - sim_base + i] &= ((const uint8_t *)buf)[i];
    return n == len ? EOS_OK : EOS_ERR_FLASH;
}

void eos_hal_watchdog_feed(void)
{
    feeds++;
}

int eos_hal_flash_erase(uint32_t addr, size_t len)
{
    erases++;
    feeds_at_erase = feeds;
    erased_addr = addr;
    erased_size = len;
    if (erase_result != EOS_OK)
        return erase_result;
    if (!in_log(addr, len))
        return EOS_ERR_INVALID;
    if (erase_does_nothing)
        return EOS_OK;
    uint8_t stuck[sizeof(eos_boot_log_entry_t)];
    if (stuck_slot >= 0)
        memcpy(stuck, sim_flash + (size_t)stuck_slot * sizeof(stuck), sizeof(stuck));
    memset(sim_flash + (addr - sim_base), 0xFF,
           erase_limit != 0 && erase_limit < len ? erase_limit : len);
    if (stuck_slot >= 0)
        memcpy(sim_flash + (size_t)stuck_slot * sizeof(stuck), stuck, sizeof(stuck));
    return EOS_OK;
}

static void reset_fixture(void)
{
    memset(&sim_ops, 0, sizeof(sim_ops));
    sim_base = LOG_BASE;
    sim_ops.log_addr = LOG_BASE;
    memset(sim_flash, 0xFF, sizeof(sim_flash));
    write_result = EOS_OK;
    read_result = EOS_OK;
    read_calls = 0;
    fail_read_number = 0;
    erase_result = EOS_OK;
    write_limit = 0;
    erases = 0;
    feeds = 0;
    feeds_at_erase = 0;
    erase_limit = 0;
    stuck_slot = -1;
    erase_does_nothing = false;
    erased_addr = 0;
    erased_size = 0;
    sim_tick = 0;
}

/* ---- Tests ---- */

/* stage0 reads the head out of the boot control block and hands it to
 * eos_boot_log_init(). Appending before that would scribble over entry 0 of
 * whatever the previous boot wrote, so it has to be a no-op. */
static void test_append_before_init_is_ignored(void)
{
    eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_A, 0);

    for (size_t i = 0; i < LOG_BYTES; i++)
        ASSERT(sim_flash[i] == 0xFF);
}

static void test_append_writes_at_head_and_advances(void)
{
    eos_boot_log_init(0);
    ASSERT(eos_boot_log_get_head() == 0);

    eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_A, 100);
    ASSERT(eos_boot_log_get_head() == 1);

    eos_boot_log_append(EOS_LOG_ROLLBACK, EOS_SLOT_B, 200);
    ASSERT(eos_boot_log_get_head() == 2);

    eos_boot_log_entry_t entry;
    ASSERT(eos_boot_log_read(0, &entry) == EOS_OK);
    ASSERT(entry.event == EOS_LOG_BOOT_START);
    ASSERT(entry.slot == EOS_SLOT_A);
    ASSERT(entry.detail == 100);

    ASSERT(eos_boot_log_read(1, &entry) == EOS_OK);
    ASSERT(entry.event == EOS_LOG_ROLLBACK);
    ASSERT(entry.slot == EOS_SLOT_B);
    ASSERT(entry.detail == 200);
}

static void test_init_ignores_the_persisted_head(void)
{
    /* Room can be made after the control block was last saved, so its head
     * can point past the end of the log. Opening there would leave a hole. */
    eos_boot_log_init(5);
    ASSERT(eos_boot_log_get_head() == 0);

    eos_boot_log_append(EOS_LOG_CONFIRM, EOS_SLOT_A, 42);
    eos_boot_log_init(0xFFFFFFFFu);
    ASSERT(eos_boot_log_get_head() == 1);

    eos_boot_log_entry_t entry;
    ASSERT(eos_boot_log_read(0, &entry) == EOS_OK);
    ASSERT(entry.event == EOS_LOG_CONFIRM);
    ASSERT(entry.detail == 42);
}

static void fill_log(void)
{
    eos_boot_log_init(0);
    for (uint32_t i = 0; i < EOS_BOOT_LOG_MAX; i++)
        eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_A, i);
}

/* #255: nothing erased the log, so entry 33 was programmed over entry 1. */
static void test_a_full_log_keeps_the_newest_half_and_the_new_entry(void)
{
    eos_boot_log_entry_t entry;

    fill_log();
    ASSERT(erases == 0);
    ASSERT(eos_boot_log_get_head() == 0);

    eos_boot_log_append(EOS_LOG_BOOT_FAIL, EOS_SLOT_B, 999);
    ASSERT(erases == 1);
    ASSERT(erased_addr == LOG_BASE);
    ASSERT(erased_size == LOG_BYTES);
    ASSERT(feeds_at_erase == 1);
    ASSERT(feeds == 2); /* and after it: a control block save may follow */
    ASSERT(eos_boot_log_get_head() == EOS_BOOT_LOG_KEEP + 1);

    for (uint32_t i = 0; i < EOS_BOOT_LOG_KEEP; i++) {
        ASSERT(eos_boot_log_read(i, &entry) == EOS_OK);
        ASSERT(entry.event == EOS_LOG_BOOT_START);
        ASSERT(entry.detail == EOS_BOOT_LOG_MAX - EOS_BOOT_LOG_KEEP + i);
        ASSERT(entry.timestamp == EOS_BOOT_LOG_MAX - EOS_BOOT_LOG_KEEP + i + 1);
    }
    ASSERT(eos_boot_log_read(EOS_BOOT_LOG_KEEP, &entry) == EOS_OK);
    ASSERT(entry.event == EOS_LOG_BOOT_FAIL);
    ASSERT(entry.slot == EOS_SLOT_B);
    ASSERT(entry.detail == 999);
    for (uint32_t i = EOS_BOOT_LOG_KEEP + 1; i < EOS_BOOT_LOG_MAX; i++) {
        ASSERT(eos_boot_log_read(i, &entry) == EOS_OK);
        ASSERT(entry.event == 0xFFFFFFFFu);
    }
}

/* Many boots, each handed a head that was saved some entries ago. After every
 * append the log is an unbroken run, oldest first, ending in the new entry. */
static void test_the_log_stays_in_order_over_many_boots(void)
{
    uint32_t next = 0, saved_head = 0;

    for (uint32_t boot = 0; boot < 200; boot++) {
        eos_boot_log_init(saved_head);
        for (uint32_t n = 0; n < 1 + boot % 7; n++) {
            eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_A, next);

            eos_boot_log_entry_t entry;
            uint32_t count = 0;
            while (count < EOS_BOOT_LOG_MAX &&
                   eos_boot_log_read(count, &entry) == EOS_OK &&
                   entry.event != 0xFFFFFFFFu)
                count++;
            ASSERT(count > 0);
            ASSERT(next < EOS_BOOT_LOG_KEEP || count > EOS_BOOT_LOG_KEEP);
            for (uint32_t i = 0; i < count; i++) {
                ASSERT(eos_boot_log_read(i, &entry) == EOS_OK);
                ASSERT(entry.event == EOS_LOG_BOOT_START);
                ASSERT(entry.detail == next + 1 - count + i);
            }
            next++;
            if (n == 0)
                saved_head = eos_boot_log_get_head();
        }
    }
    ASSERT(erases > 10);
}

/* Whatever stops the log from making room, the entries in it are left alone
 * and the new one is dropped: it used to be programmed over an old one. */
static void assert_full_log_is_left_alone(void)
{
    uint8_t before[LOG_BYTES];
    memcpy(before, sim_flash, sizeof(before));
    uint32_t head = eos_boot_log_get_head();
    eos_boot_log_append(EOS_LOG_BOOT_FAIL, EOS_SLOT_B, 999);
    ASSERT(memcmp(before, sim_flash, sizeof(before)) == 0);
    ASSERT(eos_boot_log_get_head() == head);
}

static void test_a_full_log_that_cannot_be_erased_is_left_alone(void)
{
    fill_log();
    erase_result = EOS_ERR_GENERIC; /* also what a board without erase returns */
    assert_full_log_is_left_alone();
    ASSERT(erases == 1);

    /* Not tried again for every entry of this boot, but in the next one. */
    assert_full_log_is_left_alone();
    ASSERT(erases == 1);
    erase_result = EOS_OK;
    eos_boot_log_init(0);
    eos_boot_log_append(EOS_LOG_CONFIRM, EOS_SLOT_A, 1);
    ASSERT(erases == 2);
    ASSERT(eos_boot_log_get_head() == EOS_BOOT_LOG_KEEP + 1);
}

/* Power is lost while the log is erased, and some slots are blank while later
 * ones still hold entries. New entries go after those, not into the blanks:
 * there they would look older, and be dropped first when room is made. */
static void test_an_interrupted_erase_does_not_cost_newer_entries_later(void)
{
    eos_boot_log_entry_t entry;
    const uint32_t cut_slots[] = { 1, 15, 16, 17, 31 };

    for (size_t c = 0; c < sizeof(cut_slots) / sizeof(cut_slots[0]); c++) {
        reset_fixture();
        fill_log();
        erase_limit = cut_slots[c] * sizeof(entry);
        (void)eos_boot_log_clear();
        erase_limit = 0;

        eos_boot_log_init(0);
        ASSERT(eos_boot_log_get_head() == 0); /* full: slot 31 is written */
        erases = 0;

        for (uint32_t i = 100; i < 150; i++) {
            eos_boot_log_append(EOS_LOG_CONFIRM, EOS_SLOT_A, i);
            uint32_t head = eos_boot_log_get_head();
            uint32_t last = (head + EOS_BOOT_LOG_MAX - 1) % EOS_BOOT_LOG_MAX;
            if (i % 3 == 0)
                eos_boot_log_init(0);
            for (uint32_t back = 0; back < 10 && back <= i - 100; back++) {
                ASSERT(eos_boot_log_read(last - back, &entry) == EOS_OK);
                ASSERT(entry.detail == i - back);
            }
        }
        ASSERT(erases <= 4);
    }
}

/* A worn slot keeps its content through an erase that reports success. Older
 * entries can be lost then (see eos_boot_log.h). The entries of the running
 * boot are not, except one put back on the worn slot, and the log is not
 * erased more than once each time it is opened. */
static void test_a_worn_slot_does_not_cost_the_entries_of_this_boot(void)
{
    eos_boot_log_entry_t entry;

    for (int slot = 0; slot < (int)EOS_BOOT_LOG_MAX; slot++) {
        reset_fixture();
        fill_log();
        stuck_slot = slot;
        uint32_t next = 1000;
        for (uint32_t boot = 0; boot < 60; boot++) {
            erases = 0;
            eos_boot_log_init(0);
            for (uint32_t n = 0; n < 5; n++)
                eos_boot_log_append(EOS_LOG_CONFIRM, EOS_SLOT_A, next++);
            ASSERT(erases <= 1);

            uint32_t found = 0, last = 0;
            for (uint32_t i = 0; i < EOS_BOOT_LOG_MAX; i++) {
                ASSERT(eos_boot_log_read(i, &entry) == EOS_OK);
                if (entry.event != EOS_LOG_CONFIRM || entry.detail < next - 5 ||
                    entry.detail >= next)
                    continue;
                ASSERT(entry.detail > last);
                last = entry.detail;
                found++;
            }
            ASSERT(found >= 4);
        }
    }
}

/* A driver that reports success for an erase that did nothing breaks the log,
 * but must not cost an erase for every entry. */
static void test_an_erase_that_did_nothing_is_not_repeated(void)
{
    fill_log();
    erase_does_nothing = true;
    eos_boot_log_append(EOS_LOG_BOOT_FAIL, EOS_SLOT_B, 999);
    ASSERT(erases == 1);
    assert_full_log_is_left_alone();
    ASSERT(erases == 1);
}

/* The entries to keep are read in one go; when that fails nothing is erased. */
static void test_a_full_log_is_not_erased_when_it_cannot_be_read(void)
{
    fill_log();
    read_calls = 0;
    fail_read_number = 2; /* the first looks at slot 31 */
    assert_full_log_is_left_alone();
    ASSERT(read_calls == 2);
    ASSERT(erases == 0);
}

/* An unreadable log is not known to be full, and must not be erased. */
static void test_a_log_that_cannot_be_read_is_not_written_or_erased(void)
{
    fill_log();
    read_result = EOS_ERR_FLASH;
    eos_boot_log_init(0);
    assert_full_log_is_left_alone();
    ASSERT(erases == 0);
}

/* log_addr 0 is a board that names no log region; address 0 is often where
 * its code is. */
static void test_a_board_without_a_log_region_is_never_erased(void)
{
    fill_log();
    sim_base = 0;
    sim_ops.log_addr = 0;
    assert_full_log_is_left_alone();
    ASSERT(erases == 0);
}

/* Same board, but low memory reads as erased flash (riscv64_virt: raw
 * memcpy flash ops, no log_addr). Init must not open the log at slot 0
 * and append must not write there: the entry is dropped and address 0
 * is never read, written or erased. */
static void test_a_board_without_a_log_region_drops_entries_at_zero(void)
{
    eos_boot_log_entry_t entry;

    sim_base = 0;
    sim_ops.log_addr = 0;
    /* sim_flash is all 0xFF from reset_fixture: erased at address 0. */
    read_calls = 0;
    eos_boot_log_init(0);
    eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_A, 1);
    ASSERT(eos_boot_log_read(0, &entry) == EOS_ERR_GENERIC);
    ASSERT(eos_boot_log_clear() == EOS_ERR_GENERIC);
    ASSERT(read_calls == 0);
    ASSERT(erases == 0);
    for (size_t i = 0; i < LOG_BYTES; i++)
        ASSERT(sim_flash[i] == 0xFF);
}

/* A write back that stops part-way costs old entries, not the new one. */
static void test_a_failed_write_back_does_not_cost_the_new_entry(void)
{
    eos_boot_log_entry_t entry;

    fill_log();
    write_limit = 3 * sizeof(entry) + 5;
    eos_boot_log_append(EOS_LOG_BOOT_FAIL, EOS_SLOT_B, 999);

    /* Three entries and a part of the fourth came back. */
    ASSERT(eos_boot_log_get_head() == EOS_BOOT_LOG_KEEP + 1);
    ASSERT(eos_boot_log_read(2, &entry) == EOS_OK);
    ASSERT(entry.detail == EOS_BOOT_LOG_KEEP + 2);
    ASSERT(eos_boot_log_read(EOS_BOOT_LOG_KEEP, &entry) == EOS_OK);
    ASSERT(entry.event == EOS_LOG_BOOT_FAIL);
    ASSERT(entry.detail == 999);
}

/* One failed read of the last slot makes a half-empty log look full. Nothing
 * may be erased for that. */
static void test_a_log_that_only_looks_full_is_not_erased(void)
{
    eos_boot_log_entry_t entry;

    eos_boot_log_init(0);
    for (uint32_t i = 0; i < 4; i++)
        eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_A, i);

    read_calls = 0;
    fail_read_number = 1;
    eos_boot_log_init(0);
    ASSERT(eos_boot_log_get_head() == 0);
    eos_boot_log_append(EOS_LOG_CONFIRM, EOS_SLOT_A, 4);
    ASSERT(erases == 0);
    ASSERT(eos_boot_log_get_head() == 5);
    ASSERT(eos_boot_log_read(3, &entry) == EOS_OK && entry.detail == 3);
    ASSERT(eos_boot_log_read(4, &entry) == EOS_OK && entry.detail == 4);
}

/* #259: a write that fails after part of the slot is programmed. The next
 * entry must not go on top of what it left. */
static void test_append_goes_past_a_slot_a_failed_write_left_part_written(void)
{
    eos_boot_log_entry_t entry;

    eos_boot_log_init(0);
    eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_A, 1);
    write_limit = 6;
    eos_boot_log_append(EOS_LOG_BOOT_FAIL, EOS_SLOT_A, 2);
    write_limit = 0;
    eos_boot_log_append(EOS_LOG_CONFIRM, EOS_SLOT_B, 3);

    ASSERT(eos_boot_log_get_head() == 3);
    ASSERT(eos_boot_log_read(2, &entry) == EOS_OK);
    ASSERT(entry.event == EOS_LOG_CONFIRM);
    ASSERT(entry.slot == EOS_SLOT_B);
    ASSERT(entry.detail == 3);
}

static void test_entries_are_timestamped_in_order(void)
{
    eos_boot_log_init(0);
    eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_A, 0);
    eos_boot_log_append(EOS_LOG_IMAGE_VALID, EOS_SLOT_A, 0);

    eos_boot_log_entry_t first, second;
    ASSERT(eos_boot_log_read(0, &first) == EOS_OK);
    ASSERT(eos_boot_log_read(1, &second) == EOS_OK);
    ASSERT(second.timestamp > first.timestamp);
}

static void test_read_rejects_bad_arguments(void)
{
    eos_boot_log_init(0);
    eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_A, 0);

    eos_boot_log_entry_t entry;
    ASSERT(eos_boot_log_read(0, NULL) == EOS_ERR_INVALID);
    ASSERT(eos_boot_log_read(EOS_BOOT_LOG_MAX, &entry) == EOS_ERR_INVALID);
    ASSERT(eos_boot_log_read(0xFFFFFFFFu, &entry) == EOS_ERR_INVALID);
}

static void test_clear_erases_the_sector_and_resets_head(void)
{
    eos_boot_log_init(0);
    eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_A, 0);
    eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_B, 0);
    ASSERT(eos_boot_log_get_head() == 2);

    ASSERT(eos_boot_log_clear() == EOS_OK);
    ASSERT(eos_boot_log_get_head() == 0);
    ASSERT(erased_addr == LOG_BASE);
    ASSERT(erased_size == LOG_BYTES);

    for (size_t i = 0; i < LOG_BYTES; i++)
        ASSERT(sim_flash[i] == 0xFF);
}

/* A failed erase must not reset the head: reporting success would let the next
 * boot append over entries that are still there. */
static void test_clear_reports_erase_failure(void)
{
    eos_boot_log_init(0);
    eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_A, 0);

    erase_result = EOS_ERR_FLASH;
    ASSERT(eos_boot_log_clear() == EOS_ERR_FLASH);
    ASSERT(eos_boot_log_get_head() == 1);
}

/* The same reasoning on the write path. append() cannot report a failure --
 * it returns void -- but it can decline to advance past a slot it never wrote.
 * The head is persisted in the boot control block, so advancing anyway leaves
 * a permanent hole: the slot is skipped for good and reads back as erased
 * flash that a reader cannot tell apart from a real entry. */
static void test_append_does_not_advance_head_when_write_fails(void)
{
    eos_boot_log_init(0);
    eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_A, 111);
    ASSERT(eos_boot_log_get_head() == 1);

    write_result = EOS_ERR_FLASH;
    eos_boot_log_append(EOS_LOG_BOOT_FAIL, EOS_SLOT_A, 222);

    /* Head stays put and slot 1 is still erased flash. */
    ASSERT(eos_boot_log_get_head() == 1);

    eos_boot_log_entry_t entry;
    ASSERT(eos_boot_log_read(1, &entry) == EOS_OK);
    ASSERT(entry.event == 0xFFFFFFFFu);

    /* The next successful append reuses that slot instead of skipping it. */
    write_result = EOS_OK;
    eos_boot_log_append(EOS_LOG_CONFIRM, EOS_SLOT_B, 333);
    ASSERT(eos_boot_log_get_head() == 2);

    ASSERT(eos_boot_log_read(1, &entry) == EOS_OK);
    ASSERT(entry.event == EOS_LOG_CONFIRM);
    ASSERT(entry.slot == EOS_SLOT_B);
    ASSERT(entry.detail == 333);

    /* The entry written before the failure is untouched. */
    ASSERT(eos_boot_log_read(0, &entry) == EOS_OK);
    ASSERT(entry.event == EOS_LOG_BOOT_START);
    ASSERT(entry.detail == 111);
}

/* ---- Resuming past entries the persisted head does not cover (#254) ---- */

/* Program one slot the way NOR does: bits only go from 1 to 0. Appending
 * onto a written slot must not look like a clean overwrite in these tests,
 * or they could not tell a kept entry from a replaced one. */
static void nor_program(uint32_t index, const eos_boot_log_entry_t *entry)
{
    const uint8_t *src = (const uint8_t *)entry;
    uint8_t *dst = sim_flash + index * sizeof(*entry);
    for (size_t i = 0; i < sizeof(*entry); i++)
        dst[i] &= src[i];
}

static void nor_program_event(uint32_t index, uint32_t event, uint32_t detail)
{
    eos_boot_log_entry_t entry = { 1000u + index, event, EOS_SLOT_NONE, detail };
    nor_program(index, &entry);
}

/* A recovery session saves the head and then appends its AUTH and FACTORY
 * entries. The next boot is handed the saved head, which points at the
 * first of them; it used to write its own first entry there. */
static void test_init_resumes_past_entries_written_after_the_persisted_head(void)
{
    nor_program_event(0, EOS_LOG_BOOT_START, 0);
    nor_program_event(1, EOS_LOG_RECOVERY_ENTER, 0);
    nor_program_event(2, EOS_LOG_AUTH_SUCCESS, 0);   /* after the save */
    nor_program_event(3, EOS_LOG_FACTORY_RESET, 0);  /* after the save */

    eos_boot_log_init(2);
    ASSERT(eos_boot_log_get_head() == 4);

    eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_NONE, 7);
    ASSERT(eos_boot_log_get_head() == 5);

    eos_boot_log_entry_t entry;
    ASSERT(eos_boot_log_read(2, &entry) == EOS_OK);
    ASSERT(entry.event == EOS_LOG_AUTH_SUCCESS);
    ASSERT(entry.timestamp == 1002u);
    ASSERT(eos_boot_log_read(3, &entry) == EOS_OK);
    ASSERT(entry.event == EOS_LOG_FACTORY_RESET);
    ASSERT(eos_boot_log_read(4, &entry) == EOS_OK);
    ASSERT(entry.event == EOS_LOG_BOOT_START);
    ASSERT(entry.detail == 7);
}

/* A factory reset saves a default control block, head 0, and leaves the log
 * sector as it was. */
static void test_init_at_zero_resumes_after_the_entries_already_in_the_log(void)
{
    for (uint32_t i = 0; i < 6; i++)
        nor_program_event(i, EOS_LOG_BOOT_START, i);

    eos_boot_log_init(0);
    ASSERT(eos_boot_log_get_head() == 6);
}

/* With no erased slot the position is 0, whatever the control block says. A
 * reader that starts there gets the entries oldest first. */
static void test_init_opens_a_full_log_at_zero(void)
{
    for (uint32_t i = 0; i < EOS_BOOT_LOG_MAX; i++)
        nor_program_event(i, EOS_LOG_BOOT_START, i);

    eos_boot_log_init(9);
    ASSERT(eos_boot_log_get_head() == 0);
}

/* A write cut short by a reset can leave any one word programmed. Such a
 * slot is not erased: appending there would mix two entries. */
static void test_init_resumes_past_a_slot_with_one_word_written(void)
{
    static const eos_boot_log_entry_t only_word[4] = {
        { 1234u, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu },
        { 0xFFFFFFFFu, EOS_LOG_BOOT_FAIL, 0xFFFFFFFFu, 0xFFFFFFFFu },
        { 0xFFFFFFFFu, 0xFFFFFFFFu, EOS_SLOT_A, 0xFFFFFFFFu },
        { 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 5u },
    };
    for (uint32_t i = 0; i < 4; i++)
        nor_program(i, &only_word[i]);

    eos_boot_log_init(0);
    ASSERT(eos_boot_log_get_head() == 4);
}

/* An unreadable slot is not taken for an erased one. */
static void test_init_takes_a_log_that_cannot_be_read_for_full(void)
{
    nor_program_event(3, EOS_LOG_BOOT_START, 0);

    read_result = EOS_ERR_FLASH;
    eos_boot_log_init(3);
    ASSERT(eos_boot_log_get_head() == 0);
    eos_boot_log_append(EOS_LOG_CONFIRM, EOS_SLOT_A, 1);
    read_result = EOS_OK;
    eos_boot_log_init(3);
    ASSERT(eos_boot_log_get_head() == 4); /* nothing was written or erased */
    ASSERT(erases == 0);
}

/* One read that fails must not put the head on a written slot:
 * the unreadable slot is walked past like a written one, and the entry in
 * it is still there after the next append. */
static void test_init_walks_past_a_written_slot_that_cannot_be_read(void)
{
    for (uint32_t i = 0; i < 6; i++)
        nor_program_event(i, EOS_LOG_BOOT_START, i);

    fail_read_number = (int)EOS_BOOT_LOG_MAX - 5; /* from slot 31 down: slot 5 */
    eos_boot_log_init(0);
    ASSERT(eos_boot_log_get_head() == 6);

    eos_boot_log_append(EOS_LOG_CONFIRM, EOS_SLOT_A, 9);
    eos_boot_log_entry_t entry;
    ASSERT(eos_boot_log_read(5, &entry) == EOS_OK);
    ASSERT(entry.event == EOS_LOG_BOOT_START);
    ASSERT(entry.detail == 5);
    ASSERT(entry.timestamp == 1005u);
}

static void test_entry_layout_is_stable(void)
{
    /* The log is parsed by host tooling and by application firmware through
     * eos_fw_read_boot_log(), so the on-flash layout is ABI. */
    ASSERT(sizeof(eos_boot_log_entry_t) == 16);
    ASSERT(EOS_BOOT_LOG_MAX == 32);
    ASSERT(EOS_BOOT_LOG_SECTOR_SIZE == 4096);
    ASSERT(LOG_BYTES <= EOS_BOOT_LOG_SECTOR_SIZE);
}

/* One read that fails while the log opens can leave an erased slot with
 * written slots after it. A later boot, for which the slot reads fine, must
 * neither open in that hole nor run from it into the entries behind it: the
 * #254 collision, reached a different way. */
static void test_a_hole_left_by_an_unreadable_slot_is_not_filled(void)
{
    eos_boot_log_entry_t entry;

    nor_program_event(0, EOS_LOG_BOOT_START, 0);
    nor_program_event(1, EOS_LOG_RECOVERY_ENTER, 0);

    /* Boot A: the read of slot 2 fails, so it counts as written and the log
     * opens at 3. Slot 2 is left erased with slot 3 written after it. */
    fail_read_number = (int)EOS_BOOT_LOG_MAX - 2;
    eos_boot_log_init(2);
    ASSERT(eos_boot_log_get_head() == 3);
    fail_read_number = 0;
    eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_A, 0xAAAA);
    ASSERT(eos_boot_log_get_head() == 4);

    /* Boot B: the control block never saved, so the persisted head is still
     * 2, and slot 2 now reads as the erased slot it is. */
    eos_boot_log_init(2);
    ASSERT(eos_boot_log_get_head() == 4);
    eos_boot_log_append(EOS_LOG_BOOT_START, EOS_SLOT_A, 0xB001);
    eos_boot_log_append(EOS_LOG_RECOVERY_ENTER, EOS_SLOT_A, 0xB002);

    ASSERT(eos_boot_log_read(3, &entry) == EOS_OK);
    ASSERT(entry.event == EOS_LOG_BOOT_START);
    ASSERT(entry.detail == 0xAAAA);
    ASSERT(eos_boot_log_read(5, &entry) == EOS_OK);
    ASSERT(entry.event == EOS_LOG_RECOVERY_ENTER);
    ASSERT(entry.detail == 0xB002);
    ASSERT(eos_boot_log_get_head() == 6);
}

int main(void)
{
    printf("=== eBootloader Boot Log Tests ===\n");
    RUN(test_append_before_init_is_ignored);
    RUN(test_append_writes_at_head_and_advances);
    RUN(test_init_ignores_the_persisted_head);
    RUN(test_a_full_log_keeps_the_newest_half_and_the_new_entry);
    RUN(test_the_log_stays_in_order_over_many_boots);
    RUN(test_a_full_log_that_cannot_be_erased_is_left_alone);
    RUN(test_an_interrupted_erase_does_not_cost_newer_entries_later);
    RUN(test_a_worn_slot_does_not_cost_the_entries_of_this_boot);
    RUN(test_an_erase_that_did_nothing_is_not_repeated);
    RUN(test_a_full_log_is_not_erased_when_it_cannot_be_read);
    RUN(test_a_log_that_cannot_be_read_is_not_written_or_erased);
    RUN(test_a_board_without_a_log_region_is_never_erased);
    RUN(test_a_board_without_a_log_region_drops_entries_at_zero);
    RUN(test_a_log_that_only_looks_full_is_not_erased);
    RUN(test_a_failed_write_back_does_not_cost_the_new_entry);
    RUN(test_append_goes_past_a_slot_a_failed_write_left_part_written);
    RUN(test_entries_are_timestamped_in_order);
    RUN(test_read_rejects_bad_arguments);
    RUN(test_clear_erases_the_sector_and_resets_head);
    RUN(test_clear_reports_erase_failure);
    RUN(test_append_does_not_advance_head_when_write_fails);
    RUN(test_init_resumes_past_entries_written_after_the_persisted_head);
    RUN(test_init_at_zero_resumes_after_the_entries_already_in_the_log);
    RUN(test_init_opens_a_full_log_at_zero);
    RUN(test_init_resumes_past_a_slot_with_one_word_written);
    RUN(test_init_takes_a_log_that_cannot_be_read_for_full);
    RUN(test_init_walks_past_a_written_slot_that_cannot_be_read);
    RUN(test_entry_layout_is_stable);
    RUN(test_a_hole_left_by_an_unreadable_slot_is_not_filled);
    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return 0;
}
