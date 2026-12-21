// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file boot_log.c
 * @brief Boot event logging
 *
 * Circular log stored in a dedicated flash sector.
 * Entries are append-only with a head pointer in the boot control block.
 */

#include "eos_types.h"
#include "eos_boot_log.h"
#include "eos_hal.h"
#include "eos_boot_log.h"
#include <string.h>

static uint32_t log_head = 0;
static bool log_initialized = false;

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

    return (entry.timestamp & entry.event & entry.slot & entry.detail) ==
           0xFFFFFFFFu;
}

/* Move the head to the first erased slot at or after it, walking at most once
 * round the ring. A slot that cannot be read is walked past like a written
 * one: "cannot read" is not "erased". When no slot is erased the walk comes
 * back round and leaves the head where it started, so a full ring still
 * appends where it always did.
 *
 * Both entry points need this, not just init. init() runs once per boot, so
 * on its own it only makes the head correct at that instant: if the walk
 * steps over an unreadable slot, that slot is left erased with written slots
 * after it, and a later boot -- for which the slot reads fine -- opens in
 * that hole. The appends after it then march straight into the entries the
 * first boot wrote. Seeking before each append closes that, and costs one
 * read of an already-erased slot in the ordinary case. */
static void log_seek_erased_slot(void)
{
    for (uint32_t walked = 0; walked < EOS_BOOT_LOG_MAX; walked++) {
        if (log_slot_is_erased(log_head))
            return;
        log_head = (log_head + 1) % EOS_BOOT_LOG_MAX;
    }
}

void eos_boot_log_init(uint32_t head)
{
    log_head = head % EOS_BOOT_LOG_MAX;
    log_initialized = true;

    /* The head handed in is the one the control block last persisted, and
     * entries are appended after that save: the AUTH and FACTORY entries of
     * a recovery session, and everything a boot logs once its save is done.
     * A factory reset saves a default block, head 0, over a log that keeps
     * its entries. Appending at the persisted head would program the next
     * entry onto one of those without an erase in between, which on NOR
     * leaves the AND of the two and neither entry (#254). So resume at the
     * first erased slot at or after the persisted head.
     *
     * When no slot is erased the walk comes back round to the persisted
     * head and the log opens there, as it did before: this does not make a
     * full ring writable. A slot that cannot be read is walked past like a
     * written one, so one failed read does not put the head on an entry;
     * a log that cannot be read at all costs 32 failed reads and opens at
     * the persisted head. */
    log_seek_erased_slot();
}

void eos_boot_log_append(uint32_t event, uint32_t slot, uint32_t detail)
{
    if (!log_initialized)
        return;

    const eos_board_ops_t *ops = eos_hal_get_ops();
    if (!ops)
        return;

    /* An earlier boot may have left an erased hole before entries it wrote
     * (see log_seek_erased_slot). Filling the hole must not then advance onto
     * those entries and program a second record over them without an erase. */
    log_seek_erased_slot();

    eos_boot_log_entry_t entry;
    entry.timestamp = eos_hal_get_tick_ms();
    entry.event     = event;
    entry.slot      = slot;
    entry.detail    = detail;

    uint32_t offset = log_head * sizeof(eos_boot_log_entry_t);
    uint32_t addr   = ops->log_addr + offset;

    /* Advance the head only once the entry is actually on flash. Advancing
     * unconditionally skips a slot that was never written, and the head is
     * persisted in the boot control block, so the gap survives the reset:
     * eos_boot_log_read() then hands the reader erased flash as if it were an
     * entry, and the slot is never reused. eos_boot_log_clear() guards its own
     * state change against a failed erase for the same reason. */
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
