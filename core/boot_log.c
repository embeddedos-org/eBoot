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

static uint32_t log_head = 0;
static bool log_initialized = false;
static bool log_erase_failed = false;

static bool log_entry_is_erased(const eos_boot_log_entry_t *entry)
{
    return (entry->timestamp & entry->event & entry->slot & entry->detail) ==
           0xFFFFFFFFu;
}

/* True when a slot reads as erased NOR flash: every word all ones. A slot a
 * write was cut short in has some word programmed, so it does not pass. A
 * slot that cannot be read does not pass either: "cannot read" is not
 * "erased", and opening the log on a written slot is what this is here to
 * prevent. */
static bool log_slot_is_erased(uint32_t index)
{
    eos_boot_log_entry_t entry;

    if (eos_boot_log_read(index, &entry) != EOS_OK)
        return false;

    return log_entry_is_erased(&entry);
}

/* Move the head to the first erased slot at or after it, walking at most once
 * round the log. A slot that cannot be read is walked past like a written
 * one: "cannot read" is not "erased". Returns false when no slot is known to
 * be erased; the head is then where it started.
 *
 * Both entry points need this, not just init. init() runs once per boot, so
 * on its own it only makes the head correct at that instant: if the walk
 * steps over an unreadable slot, that slot is left erased with written slots
 * after it, and a later boot -- for which the slot reads fine -- opens in
 * that hole. The appends after it then march straight into the entries the
 * first boot wrote. Seeking before each append closes that, and costs one
 * read of an already-erased slot in the ordinary case. It also takes an
 * append past a slot that a failed write left part-programmed (#259). */
static bool log_seek_erased_slot(void)
{
    for (uint32_t walked = 0; walked < EOS_BOOT_LOG_MAX; walked++) {
        if (log_slot_is_erased(log_head))
            return true;
        log_head = (log_head + 1) % EOS_BOOT_LOG_MAX;
    }
    return false;
}

/* Erase the log and put its newest entries back at slot 0 (#255). Called when
 * the log is full, and by init() when it has a hole.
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
        if (first > 0 && !log_entry_is_erased(&entry))
            kept[--first] = entry;
    }

    /* A sector erase can take longer than a second, with the CPU stalled, and
     * what follows an append is often a control block save with two more. */
    eos_hal_watchdog_feed();
    log_erase_failed = eos_boot_log_clear() != EOS_OK;
    eos_hal_watchdog_feed();
    if (log_erase_failed)
        return false;

    /* A failed write back costs old entries, not the new one: the walk goes
     * past whatever it left part-programmed. */
    (void)eos_hal_flash_write(ops->log_addr, &kept[first],
                              (EOS_BOOT_LOG_KEEP - first) * sizeof(kept[0]));
    log_erase_failed = !log_seek_erased_slot();
    return !log_erase_failed;
}

void eos_boot_log_init(uint32_t head)
{
    /* Entries fill the log from slot 0 up, and making room moves the kept
     * ones back to slot 0, so the end of the log is the first erased slot
     * from there. The persisted head cannot say that: entries are appended
     * after the control block is saved (the AUTH and FACTORY entries of a
     * recovery session), a factory reset saves head 0 over a log that keeps
     * its entries (#254), and room can be made after the last save. */
    (void)head;
    log_head = 0;
    log_initialized = true;
    log_erase_failed = false;
    if (!log_seek_erased_slot())
        return;

    /* A written slot after the first erased one is a hole: an erase cut short
     * by a power loss, or a slot an earlier boot could not read and skipped.
     * Filling it would put new entries before old ones, and making room would
     * then drop the wrong half. Close it now. */
    for (uint32_t i = log_head + 1; i < EOS_BOOT_LOG_MAX; i++) {
        if (!log_slot_is_erased(i)) {
            (void)log_make_room();
            return;
        }
    }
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

    uint32_t offset = log_head * sizeof(eos_boot_log_entry_t);
    uint32_t addr   = ops->log_addr + offset;

    /* Advance the head only once the entry is actually on flash, so that a
     * write that programmed nothing leaves no gap. One that programmed part
     * of the slot is walked past by the next append. */
    int rc = eos_hal_flash_write(addr, &entry, sizeof(entry));
    if (rc != EOS_OK)
        return;

    log_head = (log_head + 1) % EOS_BOOT_LOG_MAX;
}

uint32_t eos_boot_log_get_head(void)
{
    return log_head;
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
