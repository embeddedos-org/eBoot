// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef EOS_SLOT_MANAGER_H
#define EOS_SLOT_MANAGER_H

#include "eos_types.h"
#include "eos_image.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Scan all firmware slots and cache their state.
 * @return Number of valid slots found, or negative error code.
 */
int eos_slot_scan_all(void);

/**
 * @brief Check if a slot contains a valid firmware image.
 * @param slot  Slot identifier.
 * @return true if the slot has a valid image.
 */
bool eos_slot_is_valid(eos_slot_t slot);

/**
 * @brief Get the firmware version from a slot's image header.
 * @param slot  Slot identifier.
 * @return Version number, or 0 if slot is empty/invalid.
 */
uint32_t eos_slot_get_version(eos_slot_t slot);

/**
 * @brief Read the image header from a slot.
 * @param slot  Slot identifier.
 * @param out   Pointer to header structure to populate.
 * @return EOS_OK on success, EOS_ERR_NO_IMAGE if empty.
 */
int eos_slot_get_header(eos_slot_t slot, eos_image_header_t *out);

/**
 * @brief Get the state of a firmware slot.
 * @param slot  Slot identifier.
 * @return Slot state enum value.
 */
eos_slot_state_t eos_slot_get_state(eos_slot_t slot);

/**
 * @brief Erase a firmware slot.
 * @param slot  Slot identifier.
 * @return EOS_OK on success, EOS_ERR_FLASH on failure.
 */
int eos_slot_erase(eos_slot_t slot);

/* ---- Per-slot attempt counter (RAM only) ----
 *
 * The four functions below work on this module's own per-slot counter. It is
 * kept in RAM, starts at 0 after every reset, and is never written to flash.
 * The boot policy does not read it: rollback is decided from boot_attempts
 * and max_attempts in the boot control block (eos_bootctl.h).
 *
 * So eos_slot_confirm() does not confirm an image for the next boot. An
 * application does that with eos_fw_confirm_running_image() (eos_fwsvc.h).
 */

/**
 * @brief Count a boot attempt on the specified slot, in RAM only.
 * @param slot  Slot identifier.
 * @return EOS_OK on success, EOS_ERR_INVALID on error.
 */
int eos_slot_mark_booting(eos_slot_t slot);

/**
 * @brief Reset a slot's RAM counter and mark its cached state as confirmed.
 *
 * A slot whose cached state is EOS_SLOT_STATE_VALID becomes
 * EOS_SLOT_STATE_CONFIRMED until the next eos_slot_scan_all(). The boot
 * control block is not changed, so the slot can still be rolled back.
 * @param slot  Slot identifier.
 * @return EOS_OK on success, EOS_ERR_INVALID on error.
 */
int eos_slot_confirm(eos_slot_t slot);

/**
 * @brief Check if a slot's RAM counter has reached @p max_attempts.
 * @param slot          Slot identifier.
 * @param max_attempts  Maximum allowed consecutive failed attempts (e.g., 3).
 * @return true if boot attempts >= max_attempts.
 */
bool eos_slot_needs_rollback(eos_slot_t slot, uint8_t max_attempts);

/**
 * @brief Get a slot's RAM attempt counter.
 * @param slot  Slot identifier.
 * @return Number of boot attempts, or 0 if invalid.
 */
uint8_t eos_slot_get_boot_attempts(eos_slot_t slot);

#ifdef __cplusplus
}
#endif
#endif /* EOS_SLOT_MANAGER_H */
