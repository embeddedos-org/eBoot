// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file boot_log.c
 * @brief Boot event logging
 *
 * Log stored in a dedicated flash sector. Entries are appended from slot 0
 * up; when the sector is full the newest half is kept and the rest erased.
 */

#include "eos_types.h"
#include "eos_boot_log.h"
#include "eos_hal.h"
#include "eos_boot_log.h"
#include <string.h>

/* Slot the next entry goes to; EOS_BOOT_LOG_MAX when the log is full. */
static uint32_t log_head = 0;
static bool log_initialized = false;
static bool log_erase_failed = false;

typedef enum {
    LOG_SLOT_ERASED,  /* every word all ones: can be programmed */
    LOG_SLOT_RETIRED, /* zeros: log_make_room() found it does not erase */
    LOG_SLOT_WRITTEN, /* anything else, a part-written slot included */
} log_slot_t;

static log_slot_t log_classify(const eos_boot_log_entry_t *entry)
{
    if ((entry->timestamp & entry->event & entry->slot & entry->detail) ==
        0xFFFFFFFFu)
        return LOG_SLOT_ERASED;
    /* No event has code 0, and the recovery LOG command skips it. */
    return entry->event == 0 ? LOG_SLOT_RETIRED : LOG_SLOT_WRITTEN;
}

/* A slot that cannot be read counts as written: "cannot read" is not
 * "erased", and programming an entry over another leaves neither. */
static log_slot_t log_slot(uint32_t index)
{
    eos_boot_log_entry_t entry;

    if (eos_boot_log_read(index, &entry) != EOS_OK)
        return LOG_SLOT_WRITTEN;
    return log_classify(&entry);
}

/* Move the head up to the next erased slot, or to the end of the log. Needed
 * before each append, not only once per boot: a write that failed can leave
 * the slot at the head part-programmed (#259). */
static bool log_seek_erased_slot(void)
{
    while (log_head < EOS_BOOT_LOG_MAX &&
           log_slot(log_head) != LOG_SLOT_ERASED)
        log_head++;
    return log_head < EOS_BOOT_LOG_MAX;
}

static int log_program(const eos_board_ops_t *ops, uint32_t index,
                       const eos_boot_log_entry_t *entry)
{
    return eos_hal_flash_write(ops->log_addr + index * (uint32_t)sizeof(*entry),
                               entry, sizeof(*entry));
}

/* The log is full: keep the newest entries and erase the rest (#255).
 *
 * NOR flash is erased a sector at a time and the whole log is in one, so the
 * entries to keep are held in RAM across the erase. A power cut between the
 * erase and the write back loses them. Erasing without keeping any would lose
 * the record of the boot that just failed every time, not only then.
 *
 * Nothing is erased unless every slot could be read: a log that cannot be
 * read is not known to be full. Nor at address 0, which is a board that
 * names no log region, not a log. An erase that failed is not tried again in
 * this boot, or every entry would cost one. Returns true when the head is on
 * an erased slot. */
static bool log_make_room(void)
{
    const eos_board_ops_t *ops = eos_hal_get_ops();
    eos_boot_log_entry_t kept[EOS_BOOT_LOG_KEEP];
    eos_boot_log_entry_t entry;
    uint32_t first = EOS_BOOT_LOG_KEEP;

    if (!ops || ops->log_addr == 0 || log_erase_failed)
        return false;

    /* From the last slot down, so that the newest ones are kept. */
    for (uint32_t i = EOS_BOOT_LOG_MAX; i-- > 0;) {
        if (eos_boot_log_read(i, &entry) != EOS_OK)
            return false;
        if (first > 0 && log_classify(&entry) == LOG_SLOT_WRITTEN)
            kept[--first] = entry;
    }

    /* A sector erase can take longer than a second, with the CPU stalled, and
     * what follows an append is often a control block save with two more. */
    eos_hal_watchdog_feed();
    int rc = eos_boot_log_clear();
    eos_hal_watchdog_feed();

    /* Both ends still written: the driver said yes and erased nothing. */
    if (rc != EOS_OK || (log_slot(0) != LOG_SLOT_ERASED &&
                         log_slot(EOS_BOOT_LOG_MAX - 1) != LOG_SLOT_ERASED)) {
        log_erase_failed = true;
        log_head = EOS_BOOT_LOG_MAX;
        return false;
    }

    /* A worn slot that did not erase would look like the newest entry to
     * every later boot, and cost an erase each time. Zeros retire it. */
    memset(&entry, 0, sizeof(entry));
    for (uint32_t i = 0; i < EOS_BOOT_LOG_MAX; i++) {
        if (log_slot(i) == LOG_SLOT_WRITTEN)
            (void)log_program(ops, i, &entry);
    }

    /* A write that fails here costs an old entry, not the new one. */
    log_head = 0;
    for (; first < EOS_BOOT_LOG_KEEP && log_seek_erased_slot(); first++) {
        if (log_program(ops, log_head, &kept[first]) == EOS_OK)
            log_head++;
    }
    return log_seek_erased_slot();
}

void eos_boot_log_init(uint32_t head)
{
    /* Entries go into rising slots and making room moves the kept ones back
     * to slot 0, so the newest entry is in the last written slot, and the log
     * goes on after it. The persisted head cannot say where that is: entries
     * are appended after the control block is saved (the AUTH and FACTORY
     * entries of a recovery session), a factory reset saves head 0 over a log
     * that keeps its entries (#254), and room can be made after the last
     * save. Nor can the first erased slot: an erase cut short by a power loss,
     * or a slot an earlier boot could not read, leaves a hole, and an entry
     * put there would come before older ones and be dropped as the oldest. */
    (void)head;
    log_erase_failed = false;
    log_head = EOS_BOOT_LOG_MAX;
    while (log_head > 0 && log_slot(log_head - 1) != LOG_SLOT_WRITTEN)
        log_head--;
    log_initialized = true;
}

void eos_boot_log_append(uint32_t event, uint32_t slot, uint32_t detail)
{
    if (!log_initialized)
        return;

    const eos_board_ops_t *ops = eos_hal_get_ops();
    if (!ops)
        return;

    /* Programming a written slot leaves the AND of two entries and neither
     * of them, so an entry that has no erased slot to go to is dropped. */
    if (!log_seek_erased_slot() && !log_make_room())
        return;

    eos_boot_log_entry_t entry;
    entry.timestamp = eos_hal_get_tick_ms();
    entry.event     = event;
    entry.slot      = slot;
    entry.detail    = detail;

    /* Advance the head only once the entry is actually on flash, so that a
     * write that programmed nothing leaves no gap. One that programmed part
     * of the slot is walked past by the next append. */
    if (log_program(ops, log_head, &entry) != EOS_OK)
        return;

    log_head++;
}

uint32_t eos_boot_log_get_head(void)
{
    return log_head % EOS_BOOT_LOG_MAX;
}

int eos_boot_log_read(uint32_t index, eos_boot_log_entry_t *out)
{
    if (!out || index >= EOS_BOOT_LOG_MAX)
        return EOS_ERR_INVALID;

    const eos_board_ops_t *ops = eos_hal_get_ops();
    if (!ops)
        return EOS_ERR_GENERIC;

    uint32_t offset = index * sizeof(eos_boot_log_entry_t);
    uint32_t addr   = ops->log_addr + offset;

    return eos_hal_flash_read(addr, out, sizeof(*out));
}

int eos_boot_log_clear(void)
{
    const eos_board_ops_t *ops = eos_hal_get_ops();
    if (!ops)
        return EOS_ERR_GENERIC;

    size_t log_size = EOS_BOOT_LOG_MAX * sizeof(eos_boot_log_entry_t);
    int rc = eos_hal_flash_erase(ops->log_addr, log_size);
    if (rc != EOS_OK)
        return rc;

    log_head = 0;
    return EOS_OK;
}
