// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file slot_manager.c
 * @brief Slot scanning, selection, and state management
 */

#include "eos_bootctl.h"
#include "eos_image.h"
#include "eos_slot_manager.h"
#include "eos_rollback.h"
#include "eos_hal.h"

/* Per-slot cached state */
typedef struct {
    eos_slot_state_t state;
    eos_image_header_t header;
    bool header_valid;
    uint8_t boot_attempts;
    bool confirmed;
} slot_info_t;

static slot_info_t slots[2];

static int verify_slot(eos_slot_t slot)
{
    uint32_t addr = eos_hal_slot_addr(slot);
    if (addr == 0)
        return EOS_ERR_INVALID;

    slot_info_t *si = &slots[slot];
    si->header_valid = false;
    si->state = EOS_SLOT_STATE_EMPTY;

    int rc = eos_image_parse_header(addr, &si->header);
    if (rc != EOS_OK) {
        si->state = (rc == EOS_ERR_NO_IMAGE) ? EOS_SLOT_STATE_EMPTY : EOS_SLOT_STATE_INVALID;
        return rc;
    }

    /* Bug fix: eos_image_parse_header() only bounds image_size against a
     * fixed 16MB ceiling -- it has no notion of this board's actual slot
     * capacity. Without this check, a header claiming an image_size that
     * is large but still under 16MB (and larger than the real slot) makes
     * eos_image_verify_integrity() below stream image_size bytes starting
     * at addr + hdr_size straight past the slot boundary, into whatever
     * follows in flash (the other slot, the recovery slot, or unmapped
     * memory) -- on every boot scan, unconditionally. fw_update.c already
     * guards the streaming firmware-update path this way (ctx->slot_size);
     * this path, which verifies whatever is already sitting in a slot at
     * boot, did not. */
    uint32_t slot_size = eos_hal_slot_size(slot);
    if (slot_size == 0 ||
        !eos_image_fits_slot(&si->header, slot_size)) {
        si->state = EOS_SLOT_STATE_INVALID;
        return EOS_ERR_INVALID;
    }

    /* eos_image_verify_integrity() adds hdr_size internally — pass base addr only */
    rc = eos_image_verify_integrity(&si->header, addr);
    if (rc != EOS_OK) {
        si->state = EOS_SLOT_STATE_INVALID;
        return rc;
    }

    rc = eos_image_verify_signature(&si->header);
    if (rc != EOS_OK) {
        si->state = EOS_SLOT_STATE_INVALID;
        return rc;
    }

    /* A slot the jump would refuse must not be selected: the boot policy
     * falls back to the other slot only from here, not from a failed jump. */
    rc = eos_image_check_runnable(&si->header);
    if (rc != EOS_OK) {
        si->state = EOS_SLOT_STATE_INVALID;
        return rc;
    }

    /* The jump refuses an image below the anti-rollback floor, so such an
     * image is no boot candidate either. Calling it valid made the policy
     * select it again on every boot, and the refused jump end in recovery,
     * while the other slot held an image that could boot. */
    uint32_t counter = 0;
    rc = eos_rollback_read_image_counter(addr, &counter);
    if (rc == EOS_OK)
        rc = eos_rollback_verify(counter);
    if (rc != EOS_OK) {
        si->state = EOS_SLOT_STATE_INVALID;
        return rc;
    }

    si->header_valid = true;
    si->state = EOS_SLOT_STATE_VALID;
    return EOS_OK;
}

int eos_slot_scan_all(void)
{
    int valid = 0;
    if (verify_slot(EOS_SLOT_A) == EOS_OK) valid++;
    if (verify_slot(EOS_SLOT_B) == EOS_OK) valid++;
    return valid;
}

eos_slot_state_t eos_slot_get_state(eos_slot_t slot)
{
    if (slot > EOS_SLOT_B)
        return EOS_SLOT_STATE_EMPTY;
    return slots[slot].state;
}

int eos_slot_get_header(eos_slot_t slot, eos_image_header_t *out)
{
    if (slot > EOS_SLOT_B || !out)
        return EOS_ERR_INVALID;

    if (!slots[slot].header_valid)
        return EOS_ERR_NO_IMAGE;

    *out = slots[slot].header;
    return EOS_OK;
}

bool eos_slot_is_valid(eos_slot_t slot)
{
    if (slot > EOS_SLOT_B)
        return false;
    return slots[slot].state == EOS_SLOT_STATE_VALID ||
           slots[slot].state == EOS_SLOT_STATE_CONFIRMED;
}

int eos_slot_erase(eos_slot_t slot)
{
    uint32_t addr = eos_hal_slot_addr(slot);
    uint32_t size = eos_hal_slot_size(slot);
    if (addr == 0 || size == 0)
        return EOS_ERR_INVALID;

    int rc = eos_hal_flash_erase(addr, size);
    if (rc != EOS_OK)
        return EOS_ERR_FLASH;

    if (slot <= EOS_SLOT_B) {
        slots[slot].state = EOS_SLOT_STATE_EMPTY;
        slots[slot].header_valid = false;
        slots[slot].boot_attempts = 0;
        slots[slot].confirmed = false;
    }

    return EOS_OK;
}

uint32_t eos_slot_get_version(eos_slot_t slot)
{
    if (slot > EOS_SLOT_B)
        return 0;

    if (!slots[slot].header_valid)
        return 0;

    return slots[slot].header.image_version;
}

int eos_slot_mark_booting(eos_slot_t slot)
{
    if (slot > EOS_SLOT_B)
        return EOS_ERR_INVALID;

    if (slots[slot].boot_attempts < 255) {
        slots[slot].boot_attempts++;
    }
    return EOS_OK;
}

int eos_slot_confirm(eos_slot_t slot)
{
    if (slot > EOS_SLOT_B)
        return EOS_ERR_INVALID;

    slots[slot].boot_attempts = 0;
    slots[slot].confirmed = true;
    if (slots[slot].state == EOS_SLOT_STATE_VALID) {
        slots[slot].state = EOS_SLOT_STATE_CONFIRMED;
    }
    return EOS_OK;
}

bool eos_slot_needs_rollback(eos_slot_t slot, uint8_t max_attempts)
{
    if (slot > EOS_SLOT_B || max_attempts == 0)
        return false;

    return slots[slot].boot_attempts >= max_attempts;
}

uint8_t eos_slot_get_boot_attempts(eos_slot_t slot)
{
    if (slot > EOS_SLOT_B)
        return 0;

    return slots[slot].boot_attempts;
}
