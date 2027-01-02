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

/* Stage-0 links this file and has very little room left (tools/
 * check_stage0_size.py): check the size when changing it. */

/* Slot the next entry goes to; EOS_BOOT_LOG_MAX when the log is full. */
static uint32_t log_head = 0;
static bool log_initialized = false;
static bool log_erase_failed = false;

/* True when a slot reads as erased NOR flash: every word all ones. A slot a
 * write was cut short in has some word programmed, so it does not pass. Nor
 * does a slot that cannot be read: "cannot read" is not "erased", and
 * programming an entry over another leaves neither. */
static bool log_slot_is_erased(uint32_t index)
{
    eos_boot_log_entry_t entry;

    return eos_boot_log_read(index, &entry) == EOS_OK &&
           (entry.timestamp & entry.event & entry.slot & entry.detail) ==
               0xFFFFFFFFu;
}

/* Put the head after the last written slot.
 *
 * Entries go into rising slots and making room moves the kept ones down, so
 * the newest entry is in the last written slot. An erased slot before that one
 * is a hole, left by an erase that a power loss cut short or by a slot that an
 * earlier boot could not read. An entry put there would come before older
 * ones, and be dropped as one of the oldest when room is made. */
static void log_find_end(void)
{
    log_head = EOS_BOOT_LOG_MAX;
    while (log_head > 0 && log_slot_is_erased(log_head - 1))
        log_head--;
}

/* Move the head up to the next erased slot, or to the end of the log. Needed
 * before each append, not only once per boot: a write that failed can leave
 * the slot at the head part-programmed (#259). */
static bool log_seek_erased_slot(void)
{
    while (log_head < EOS_BOOT_LOG_MAX && !log_slot_is_erased(log_head))
        log_head++;
    return log_head < EOS_BOOT_LOG_MAX;
}

/* The log is full: keep its second half, the newest entries, and erase the
 * rest (#255). Returns true when the head is on an erased slot.
 *
 * NOR flash is erased a sector at a time and the whole log is in one, so the
 * entries to keep are held in RAM across the erase. A power cut between the
 * erase and the write back loses them. Erasing without keeping any would lose
 * the record of the boot that just failed every time, not only then.
 *
 * Nothing is erased when the entries to keep cannot be read, nor at address
 * 0: that is a board that names no log region, not a log. An erase that failed
 * is not tried again in this boot, or every entry would cost one. */
static bool log_make_room(void)
{
    const eos_board_ops_t *ops = eos_hal_get_ops();
    eos_boot_log_entry_t kept[EOS_BOOT_LOG_KEEP];

    if (!ops || ops->log_addr == 0 || log_erase_failed)
        return false;

    /* One failed read of the last slot makes the log look full. Look again
     * before erasing anything. */
    log_find_end();
    if (log_seek_erased_slot())
        return true;
    if (eos_hal_flash_read(ops->log_addr + sizeof(kept), kept, sizeof(kept)) != EOS_OK)
        return false;

    /* A sector erase can take longer than a second, with the CPU stalled, and
     * what follows an append is often a control block save with two more. */
    eos_hal_watchdog_feed();
    log_erase_failed = eos_boot_log_clear() != EOS_OK;
    eos_hal_watchdog_feed();
    if (log_erase_failed)
        return false;

    /* A write that fails here costs old entries, not the new one. */
    (void)eos_hal_flash_write(ops->log_addr, kept, sizeof(kept));

    log_head = EOS_BOOT_LOG_KEEP;
    log_erase_failed = !log_seek_erased_slot();
    return !log_erase_failed;
}

void eos_boot_log_init(uint32_t head)
{
    /* The persisted head can be older than the log: entries are appended
     * after the control block is saved (the AUTH and FACTORY entries of a
     * recovery session), a factory reset saves head 0 over a log that keeps
     * its entries (#254), and room can be made after the last save. */
    (void)head;
    log_erase_failed = false;
    log_find_end();
    log_initialized = true;
}

void eos_boot_log_append(uint32_t event, uint32_t slot, uint32_t detail)
{
    if (!log_initialized)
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
     * of the slot is passed over by the next append. */
    uint32_t addr = eos_hal_get_ops()->log_addr +
                    log_head * (uint32_t)sizeof(entry);
    if (eos_hal_flash_write(addr, &entry, sizeof(entry)) == EOS_OK)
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
    /* log_addr 0 names no log region, not a log at address 0. Refusing
     * here covers every path: init and append reach flash only through
     * this read (log_find_end/log_seek_erased_slot) before any write,
     * so their entries are dropped and address 0 is never touched. */
    if (!ops || ops->log_addr == 0)
        return EOS_ERR_GENERIC;

    uint32_t offset = index * sizeof(eos_boot_log_entry_t);
    uint32_t addr   = ops->log_addr + offset;

    return eos_hal_flash_read(addr, out, sizeof(*out));
}

int eos_boot_log_clear(void)
{
    const eos_board_ops_t *ops = eos_hal_get_ops();
    if (!ops || ops->log_addr == 0)
        return EOS_ERR_GENERIC;

    size_t log_size = EOS_BOOT_LOG_MAX * sizeof(eos_boot_log_entry_t);
    int rc = eos_hal_flash_erase(ops->log_addr, log_size);
    if (rc != EOS_OK)
        return rc;

    log_head = 0;
    return EOS_OK;
}
