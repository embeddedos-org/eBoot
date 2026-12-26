// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file jump_app.c
 * @brief Stage-1 jump to application firmware
 *
 * Final handoff from E-Boot to application firmware.
 * Architecture-aware: disables interrupts, clears pending IRQs,
 * sets MSP, and branches to the reset vector.
 */

#include "eos_hal.h"
#include "eos_bootctl.h"
#include "eos_image.h"
#include "eos_rollback.h"
#include "eos_mpu_boot.h"
#include "eos_boot_log.h"

int eboot_jump_to_app(eos_bootctl_t *bctl, eos_slot_t slot)
{
    uint32_t addr = eos_hal_slot_addr(slot);
    if (addr == 0)
        return EOS_ERR_INVALID;

    /* Read the image header to get the entry address */
    eos_image_header_t hdr;
    int rc = eos_image_parse_header(addr, &hdr);
    if (rc != EOS_OK)
        return rc;

    /* Ensure the complete image, including TLVs, fits within the slot
     * before any integrity verification can read beyond the slot. */
    uint32_t slot_size = eos_hal_slot_size(slot);
    if (slot_size == 0 ||
        !eos_image_fits_slot(&hdr, slot_size)) {
        eos_boot_log_append(EOS_LOG_IMAGE_INVALID, slot, EOS_ERR_INVALID);
        return EOS_ERR_INVALID;
    }

    /* Verify image integrity before jumping */
    /* eos_image_verify_integrity() adds hdr_size internally — pass base addr only */
    rc = eos_image_verify_integrity(&hdr, addr);
    if (rc != EOS_OK) {
        eos_boot_log_append(EOS_LOG_IMAGE_INVALID, slot, rc);
        return rc;
    }

    /* Verify signature if required */
    rc = eos_image_verify_signature(&hdr);
    if (rc != EOS_OK) {
        eos_boot_log_append(EOS_LOG_IMAGE_INVALID, slot, rc);
        return rc;
    }

    /* An encrypted or compressed payload cannot run as it is stored (#441). */
    rc = eos_image_check_runnable(&hdr);
    if (rc != EOS_OK) {
        eos_boot_log_append(EOS_LOG_IMAGE_INVALID, slot, rc);
        return rc;
    }

    /* Persistent floor from the device monotonic counter. The value compared
     * here is the authenticated EOS_TLV_MIN_SEC_VER, not image_version:
     * firmware versions and OTP security counters are different scales, and
     * comparing the former to the latter lets a high version / low TLV image
     * walk past the floor. Same sequence as eos_secure_boot() step 5b. */
    uint32_t img_counter = 0;
    rc = eos_rollback_read_image_counter(addr, &img_counter);
    if (rc != EOS_OK) {
        eos_boot_log_append(EOS_LOG_IMAGE_INVALID, slot, rc);
        return rc;
    }

    rc = eos_rollback_verify(img_counter);
    if (rc != EOS_OK) {
        eos_boot_log_append(EOS_LOG_IMAGE_INVALID, slot, rc);
        return rc;
    }

    /* Pre-flight the jump op before any handoff mutation: a board
     * without a jump op fails here, while the machine is still
     * intact -- no counter staged, no boot attempt consumed, MPU
     * open, interrupts live, peripherals up. Teardown must never
     * run for a jump that cannot happen (#228). */
    if (!eos_hal_has_jump())
        return EOS_ERR_NOT_SUPPORTED;

    /* Raised only once the image is confirmed good; see eos_bootctl_confirm(). */
    eos_rollback_stage(img_counter);

    /* Increment boot attempts before jumping */
    eos_bootctl_increment_attempts(bctl);

    /* Update log head in boot control */
    bctl->log_head = eos_boot_log_get_head();
    eos_bootctl_save(bctl);

    eos_hal_watchdog_feed();

    /* MPU lockdown: restrict bootloader memory before app jump */
    eos_mpu_ctx_t mpu_ctx;
    eos_mpu_init(&mpu_ctx);
    eos_mpu_set_default(&mpu_ctx);
    eos_mpu_apply(&mpu_ctx);

    /* Perform the jump via HAL. The entry point is authenticated as part of the
     * signed image header, so use it rather than load_addr. Copy-to-RAM images
     * may enter at an offset inside the loaded image. Fall back to load_addr,
     * then to the on-flash payload, if unset. */
    uint32_t jump_addr = hdr.entry_addr;
    if (jump_addr == 0)
        jump_addr = hdr.load_addr;
    if (jump_addr == 0)
        jump_addr = addr + hdr.hdr_size;

    eos_hal_disable_interrupts();
    eos_hal_deinit_peripherals();

    /* A missing jump op was already refused by the pre-flight above,
     * so this reports the jump's own outcome: EOS_OK if the board op
     * ran and returned (host/sim only -- on target a jump never
     * returns), EOS_ERR_NOT_SUPPORTED if the op vanished. The old
     * unconditional EOS_ERR_GENERIC conflated the two. */
    return eos_hal_jump(jump_addr);
}
