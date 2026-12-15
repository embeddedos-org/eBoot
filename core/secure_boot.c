// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file secure_boot.c
 * @brief Secure boot chain implementation
 *
 * Orchestrates: header parse → hash verify → signature verify →
 * key attestation → anti-rollback → decrypt → attestation log.
 */

#include "eos_secure_boot.h"
#include "eos_debug_lock.h"
#include "eos_image.h"
#include "eos_rollback.h"
#include "eos_crypto_boot.h"
#include "eos_hal.h"
#include <string.h>

/* OTP offsets for root-of-trust. The map is docs/key_lifecycle.md 3.2
 * with OTP base 0x100: key slots at 0x100/0x120 and the revoke mask at
 * 0x140 (core/keystore.c), the security_version counter at 0x144. 0x180
 * holds the recovery shared secret (core/recovery.c), so the counter must
 * never be written there. The counter field itself is owned by the board's
 * monotonic counter (boards/stm32f4, a unary fuse bitmap); nothing here
 * writes it directly. */
#define OTP_KEY_HASH_OFFSET     0x100
#define OTP_KEY_HASH_SIZE       32

/* Global attestation log — persisted in RAM for kernel to read */
static eos_attest_log_t g_attest_log;

/* eos_sha256() and eos_ed25519_verify() come from eos_crypto_boot.h.
 * They are deliberately not re-declared here: the local `extern` this file
 * used to carry listed eos_ed25519_verify's arguments in a different order
 * than the definition, which no compiler could diagnose across translation
 * units and would have passed a length where a key pointer was expected. */

/* ---- Constant-time compare ---- */
static int secure_compare(const uint8_t *a, const uint8_t *b, size_t len)
{
    volatile uint8_t diff = 0;
    for (size_t i = 0; i < len; i++) diff |= a[i] ^ b[i];
    return diff == 0 ? 0 : -1;
}

/* ---- Add attestation entry ---- */
static void attest_record(uint32_t stage, uint32_t version,
                           const uint8_t hash[32], const uint8_t key_hash[32],
                           int result)
{
    if (g_attest_log.count >= EOS_ATTEST_MAX_ENTRIES) return;

    eos_attest_entry_t *e = &g_attest_log.entries[g_attest_log.count];
    e->stage = stage;
    e->image_version = version;
    if (hash) memcpy(e->hash, hash, 32);
    if (key_hash) memcpy(e->key_hash, key_hash, 32);
    e->verify_result = result;
    e->timestamp_ticks = 0; /* Would use SysTick in real HW */

    g_attest_log.count++;

    /* Update chain hash: H(prev_chain || new_measurement) */
    uint8_t chain_input[64];
    memcpy(chain_input, g_attest_log.chain_hash, 32);
    if (hash) memcpy(chain_input + 32, hash, 32);
    else      memset(chain_input + 32, 0, 32);
    eos_sha256(chain_input, 64, g_attest_log.chain_hash);
}

/* ============================================================
 * Main Secure Boot Flow
 * ============================================================ */

eos_secure_boot_result_t eos_secure_boot(const eos_secure_boot_config_t *cfg,
                                          uint32_t *entry_out)
{
    if (!cfg || !entry_out) return EOS_SBOOT_ERR_NO_IMAGE;

    /* Initialize attestation log */
    memset(&g_attest_log, 0, sizeof(g_attest_log));
    g_attest_log.magic = EOS_ATTEST_MAGIC;

    /* ---- Step 1: Parse image header ---- */
    eos_image_header_t hdr;
    int rc = eos_image_parse_header(cfg->image_addr, &hdr);
    if (rc != EOS_OK) {
        attest_record(2, 0, NULL, NULL, EOS_SBOOT_ERR_BAD_HEADER);
        return EOS_SBOOT_ERR_BAD_HEADER;
    }

    /* ---- Step 2: Verify integrity (SHA-256 hash) ---- */
    /* Bug Fix: Pass image_addr directly to verify_integrity since verify_integrity already adds hdr_size */
    rc = eos_image_verify_integrity(&hdr, cfg->image_addr);
    if (rc != EOS_OK) {
        attest_record(2, hdr.image_version, hdr.hash, NULL, EOS_SBOOT_ERR_INTEGRITY);
        return EOS_SBOOT_ERR_INTEGRITY;
    }

    /* ---- Step 3: Verify signature ---- */
    if (cfg->require_signature) {
        rc = eos_image_verify_signature(&hdr);
        if (rc != EOS_OK) {
            attest_record(2, hdr.image_version, hdr.hash, NULL, EOS_SBOOT_ERR_SIGNATURE);
            return EOS_SBOOT_ERR_SIGNATURE;
        }

        /* ---- Step 4: Verify signing key against OTP root-of-trust ---- */
        /*
         * This step is PLANNED, not implemented: comparing the image's
         * TLV_KEYHASH against the OTP anchor needs TLV extraction that does
         * not exist here yet. What it must not do in the meantime is report
         * success.
         *
         * It used to. An otp_read failure was discarded and boot continued,
         * and when the read succeeded and the anchor was provisioned the body
         * of the `if` was a comment -- so a device whose root of trust *is*
         * provisioned booted an image signed by any key the image carried,
         * and step 8 recorded EOS_SBOOT_OK. That is the same fail-open this
         * PR removes from step 7, two steps earlier.
         *
         * Until the comparison exists, a provisioned device fails closed. An
         * unprovisioned one (all-zero anchor) is unchanged: there is nothing
         * to check against, and refusing would brick every un-provisioned
         * board.
         */
        uint8_t otp_key_hash[32];
        rc = eos_hal_otp_read(OTP_KEY_HASH_OFFSET, otp_key_hash, OTP_KEY_HASH_SIZE);
        if (rc != EOS_OK) {
            /* The anchor could not be read, so it cannot be checked. A
             * verification step that cannot run must fail, not pass. */
            attest_record(2, hdr.image_version, hdr.hash, NULL,
                          EOS_SBOOT_ERR_SIGNATURE);
            return EOS_SBOOT_ERR_SIGNATURE;
        }

        const uint8_t zeros[32] = {0};
        if (secure_compare(otp_key_hash, zeros, 32) != 0) {
            /* Provisioned, and nothing here compares against it. Refuse
             * rather than boot on a key this function has not checked. */
            attest_record(2, hdr.image_version, hdr.hash, NULL,
                          EOS_SBOOT_ERR_SIGNATURE);
            return EOS_SBOOT_ERR_SIGNATURE;
        }
    }

    /* ---- Step 5: Anti-rollback checks ---- */

    /* 5a. Static floor from the boot configuration. */
    if (cfg->min_version > 0) {
        rc = eos_image_check_version(hdr.image_version, cfg->min_version);
        if (rc != EOS_OK) {
            attest_record(2, hdr.image_version, hdr.hash, NULL, EOS_SBOOT_ERR_ROLLBACK);
            return EOS_SBOOT_ERR_ROLLBACK;
        }
    }

    /* 5b. Persistent floor from the device monotonic counter. Unlike
     * cfg->min_version, this one rises in response to an update. */
    uint32_t img_counter = 0;
    rc = eos_rollback_read_image_counter(cfg->image_addr, &img_counter);
    if (rc != EOS_OK) {
        attest_record(2, hdr.image_version, hdr.hash, NULL, EOS_SBOOT_ERR_BAD_HEADER);
        return EOS_SBOOT_ERR_BAD_HEADER;
    }

    rc = eos_rollback_verify(img_counter);
    if (rc != EOS_OK) {
        attest_record(2, hdr.image_version, hdr.hash, NULL, EOS_SBOOT_ERR_ROLLBACK);
        return EOS_SBOOT_ERR_ROLLBACK;
    }

    /* ---- Step 6: Decrypt if required ---- */
    if (cfg->require_encryption) {
        /* The policy says this device only runs encrypted images. An image
         * without the flag does not satisfy it, so it must not boot. The
         * condition used to require the flag as well, which meant the one
         * image the policy exists to reject — a plaintext one — was the one
         * case that skipped the check and booted. */
        if (!(hdr.flags & EOS_IMG_FLAG_ENCRYPTED)) {
            attest_record(2, hdr.image_version, hdr.hash, NULL,
                          EOS_SBOOT_ERR_DECRYPT);
            return EOS_SBOOT_ERR_DECRYPT;
        }

        /* Use fw_decrypt module for AES-256-GCM decryption */
        /* Key is read from OTP by fw_decrypt_init() */
        extern int eos_fw_decrypt_init(void *ctx, const uint8_t *iv);
        extern int eos_fw_decrypt_update(void *ctx, uint8_t *data, size_t len);
        extern int eos_fw_decrypt_final(void *ctx, const uint8_t *tag);

        /* In a full implementation:
         * 1. Extract IV and tag from TLV
         * 2. Init decrypt context
         * 3. Decrypt image in-place
         * 4. Verify GCM tag
         */
        
        /* Decryption is not implemented, so an encrypted image cannot be
         * verified either. Fail closed, and record it like every other
         * failure path in this function does. */
        attest_record(2, hdr.image_version, hdr.hash, NULL,
                      EOS_SBOOT_ERR_DECRYPT);
        return EOS_SBOOT_ERR_DECRYPT;
    }

    /* ---- Step 7: Lock debug interfaces ---- */
    /*
     * A policy that asked for the debug port to be closed and did not get
     * it is a policy violation, not a detail. The result used to be
     * discarded, so a board whose lock failed -- or one with no debug-lock
     * operation at all -- booted with SWD/JTAG open while attestation
     * recorded EOS_SBOOT_OK.
     *
     * eos_secure_boot_lock_debug() locks through the board's debug_lock
     * op and verifies the lock by read-back, so it returns EOS_OK only
     * when the port is actually locked. On STM32F4 the programmed RDP
     * level takes effect at the next system reset (RM0090 §3.9); the
     * read-back proves the lock is programmed and durable.
     */
    if (cfg->lock_debug) {
        if (eos_secure_boot_lock_debug() != EOS_OK) {
            attest_record(2, hdr.image_version, hdr.hash, NULL,
                          EOS_SBOOT_ERR_POLICY);
            return EOS_SBOOT_ERR_POLICY;
        }
    }

    /* Stage the counter only now that every check has passed. The floor is
     * raised only once the image is confirmed good; see
     * eos_bootctl_confirm(). Staging it at step 5b left the counter of an
     * image that steps 6 or 7 then refused waiting for that commit, so a
     * later confirm of the running image could burn the refused image's
     * higher counter and lock out the older fallback. stage1/jump_app.c
     * stages last for the same reason. */
    eos_rollback_stage(img_counter);

    /* ---- Step 8: Record successful attestation ---- */
    attest_record(2, hdr.image_version, hdr.hash, NULL, EOS_SBOOT_OK);

    /* ---- Step 9: Return entry point ---- */
    *entry_out = hdr.entry_addr;
    return EOS_SBOOT_OK;
}

/* ============================================================
 * Supporting Functions
 * ============================================================ */

const eos_attest_log_t *eos_secure_boot_get_attestation(void)
{
    return &g_attest_log;
}

int eos_secure_boot_verify_key(const uint8_t key_hash[32])
{
    uint8_t otp_hash[32];
    int rc = eos_hal_otp_read(OTP_KEY_HASH_OFFSET, otp_hash, 32);
    if (rc != EOS_OK) return -1;

    return secure_compare(key_hash, otp_hash, 32);
}

int eos_secure_boot_lock_debug(void)
{
    /* Debug protection is the board's to perform, through the HAL's
     * debug_lock op -- on STM32F4 the RDP option bytes (boards/stm32f4),
     * not a user OTP byte.
     *
     * The previous implementation wrote 0xFF to the debug-lock OTP byte
     * (0x1F0) and reported EOS_OK. On STM32F4 -- the first board with
     * otp_write (#181) -- an erased byte already reads 0xFF, so the write
     * was a no-op that reported success while SWD/JTAG stayed open, and
     * 0xFF is indistinguishable from erased, so no read-back could ever
     * have checked it (#184). The OTP byte is gone from this function:
     * nothing here writes OTP at all.
     *
     * The lock is verified by read-back through the HAL's debug_status
     * op: EOS_OK is returned only when the board reports the port
     * LOCKED (or PERMANENT). A board with no debug_lock op fails with
     * EOS_ERR_NOT_SUPPORTED -- the honest answer, which step 7 turns
     * into a refused boot -- and a lock whose status does not confirm
     * fails with EOS_ERR_GENERIC, so a fuse burn that silently does not
     * land can never pass as a locked device.
     *
     * One hardware fact the caller must know: on STM32F4 the programmed
     * RDP level takes effect at the next system reset (RM0090 §3.9:
     * option bytes are reloaded on reset). The read-back here proves the
     * lock is programmed and durable; it does not reset the chip. */
    int rc = eos_hal_debug_lock();
    if (rc != EOS_OK)
        return rc;

    uint32_t status = EOS_DEBUG_STATUS_UNLOCKED;
    rc = eos_hal_debug_status(&status);
    if (rc != EOS_OK)
        return rc;
    if (status != EOS_DEBUG_STATUS_LOCKED &&
        status != EOS_DEBUG_STATUS_PERMANENT)
        return EOS_ERR_GENERIC;

    return EOS_OK;
}

int eos_secure_boot_update_rollback(uint32_t new_version)
{
    /* The counter lives in the board's monotonic counter -- on STM32F4 a
     * unary fuse bitmap in the security_version OTP field (0x144). It is
     * advanced one fuse at a time through eos_hal_monotonic_increment(),
     * never by writing a value: OTP bits only clear, so a 4-byte value
     * write could not raise the counter (raising it needs 0 -> 1
     * transitions) and would land arbitrary bytes in the bitmap field
     * instead. The previous implementation did exactly that.
     *
     * The advance is capped at EOS_ROLLBACK_MAX_STEP, the same refusal
     * eos_rollback_commit() applies: it limits burns per call, so one call
     * cannot demand an implausible jump. It does not reserve remaining
     * capacity -- a small advance can still burn the last fuse, after
     * which the floor can no longer rise. */
    uint32_t current = 0;
    int rc = eos_hal_monotonic_read(&current);
    if (rc != EOS_OK) return rc;

    /* Never decrement: a lower version is silently ignored, per
     * docs/key_lifecycle.md §6.3. */
    if (new_version <= current) return EOS_OK;

    if (new_version - current > EOS_ROLLBACK_MAX_STEP)
        return EOS_ERR_INVALID;

    for (uint32_t v = current; v < new_version; v++) {
        rc = eos_hal_monotonic_increment();
        if (rc != EOS_OK) return rc;
    }

    /* A fuse burn can fail without reporting an error. */
    uint32_t after = 0;
    rc = eos_hal_monotonic_read(&after);
    if (rc != EOS_OK) return rc;
    if (after < new_version) return EOS_ERR_GENERIC;
    return EOS_OK;
}
