// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file eos_boot_log.h
 * @brief Structured boot logging for eBootloader
 *
 * Provides a persistent boot log stored in a
 * dedicated flash sector. Each boot cycle appends timestamped entries
 * that record slot selection, image validation, rollback events, and
 * firmware update status. The log survives resets and can be read
 * by application firmware via eos_fw_read_boot_log().
 */

#ifndef EOS_BOOT_LOG_H
#define EOS_BOOT_LOG_H

#include "eos_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------- Boot Log Configuration ---------------- */

#define EOS_BOOT_LOG_SECTOR_SIZE   4096
#define EOS_BOOT_LOG_ENTRY_SIZE    sizeof(eos_boot_log_entry_t)

/** Newest entries kept when a full log is erased. */
#define EOS_BOOT_LOG_KEEP          (EOS_BOOT_LOG_MAX / 2)

/* ---------------- Boot Log API ---------------- */

/**
 * @brief Initialize the boot log subsystem.
 *
 * @param head  Write position persisted in the boot control block. Kept for
 *              source compatibility and not used: it can be older than the
 *              log, so the log finds its own end.
 *
 * The log opens after its last written slot. Erased slots before that one
 * are left alone, so that slot order stays the order of events. A slot is
 * erased when all four of its words read 0xFFFFFFFF; one that cannot be read
 * counts as written. When the last slot is written the log is full, the
 * position is 0, and the next append makes room. Never writes or erases;
 * costs up to EOS_BOOT_LOG_MAX entry reads. Stage-0 and stage-1 each call
 * this once per boot.
 *
 * Until this is called, eos_boot_log_append() is a no-op — stage0 must not
 * write log entries before the boot control block has been read.
 *
 * Example (stage0/jump_stage1.c): @code
 *   eos_bootctl_load(&bctl);
 *   eos_boot_log_init(bctl.log_head);
 * @endcode
 */
void eos_boot_log_init(uint32_t head);

/**
 * @brief Append a log entry at the current head and advance it.
 *
 * The entry is timestamped with eos_hal_get_tick_ms() and written straight to
 * the log sector. When the log is full, the newest EOS_BOOT_LOG_KEEP
 * entries are kept, the sector is erased and they are written back from slot
 * 0. That append takes as long as a sector erase, and a power cut during it
 * can lose the kept entries.
 *
 * The entry is dropped when the log is full and no room can be made: the
 * board cannot erase its log or names no log region (log_addr 0), the entries
 * to keep cannot be read, or an erase has failed in this boot. The log is left
 * as it is then, except for what a failed erase did to it.
 *
 * On worn flash the log degrades. A slot that no longer erases spoils the
 * entry put back on it, and with a driver that stops at the first byte that
 * did not take (x86) the ones after it. In the last slots it makes the log
 * look full each time it is opened: that costs an erase, and the older
 * entries.
 *
 * @param event   Event code (EOS_LOG_BOOT_START, EOS_LOG_ROLLBACK, ...).
 * @param slot    Associated slot (EOS_SLOT_A, EOS_SLOT_B, or EOS_SLOT_NONE).
 * @param detail  Event-specific detail (version, error code, ...).
 */
void eos_boot_log_append(uint32_t event, uint32_t slot, uint32_t detail);

/**
 * @brief Current write position; 0 when the log is full.
 *
 * Persisted into the boot control block on handoff so the log survives a
 * reset. @return Head index in [0, EOS_BOOT_LOG_MAX).
 */
uint32_t eos_boot_log_get_head(void);

/**
 * @brief Read one log entry by ring index.
 *
 * @param index  Entry index in [0, EOS_BOOT_LOG_MAX).
 * @param out    Receives the entry. Untouched unless EOS_OK is returned.
 * @return EOS_OK on success, EOS_ERR_INVALID for a null @p out or an index
 *         past the end of the ring, EOS_ERR_GENERIC if the board has no ops
 *         or names no log region (log_addr 0), or the flash driver's error.
 */
int eos_boot_log_read(uint32_t index, eos_boot_log_entry_t *out);

/**
 * @brief Erase the log sector and reset the write position.
 * @return EOS_OK on success, EOS_ERR_GENERIC if the board has no ops or
 *         names no log region (log_addr 0), otherwise the flash driver's
 *         error.
 */
int eos_boot_log_clear(void);

#ifdef __cplusplus
}
#endif
#endif /* EOS_BOOT_LOG_H */
