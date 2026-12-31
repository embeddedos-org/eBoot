// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file recovery.c
 * @brief Recovery mode state machine with challenge-response auth
 *
 * Recovery mode is entered when no valid firmware can be booted,
 * or when explicitly requested. It provides a UART-based protocol
 * for image upload, verification, and device diagnostics.
 *
 * Phase 2: Destructive commands (erase, write, factory reset) require
 * authentication via challenge-response (HMAC-SHA256).
 */

#include "eos_bootctl.h"
#include "eos_recovery.h"
#include "eos_image.h"
#include "eos_hal.h"
#include "eos_crypto_boot.h"
#include "eos_slot_manager.h"
#include "eos_boot_log.h"
#include <string.h>
#include <stdint.h>

/* Recovery protocol commands */
#define RCVR_CMD_PING       0x01
#define RCVR_CMD_INFO       0x02
/* Bits of the caps byte in the INFO response. */
#define RCVR_CAP_RNG        0x01  /* board has an entropy source: AUTH can issue a challenge */
#define RCVR_CAP_OTP        0x02  /* board has OTP: a shared secret can be provisioned */
/* INFO response: ack(1) + five little-endian uint32 (20) + caps(1). */
#define RCVR_INFO_LEN       22
#define RCVR_CMD_ERASE      0x03
#define RCVR_CMD_WRITE      0x04
#define RCVR_CMD_VERIFY     0x05
#define RCVR_CMD_BOOT       0x06
#define RCVR_CMD_LOG        0x07
#define RCVR_CMD_RESET      0x08
#define RCVR_CMD_FACTORY    0x09
#define RCVR_CMD_AUTH       0x10

#define RCVR_ACK            0xAA
#define RCVR_NACK           0x55

#define RCVR_BAUD_RATE      115200
#define RCVR_TIMEOUT_MS     5000
#define RCVR_WRITE_CHUNK    256

#define RCVR_CHALLENGE_SIZE 32
#define RCVR_MAX_AUTH_FAILS  5
#define RCVR_BACKOFF_BASE_MS 1000

#define RCVR_LOG_MAX_ENTRIES 8

/* Recovery protocol packet header */
#ifdef _MSC_VER
#pragma pack(push, 1)
#endif
typedef struct {
    uint8_t  cmd;
    uint8_t  slot;
    uint16_t len;
    uint32_t offset;
}
#if defined(__GNUC__) || defined(__clang__)
__attribute__((packed))
#endif
rcvr_packet_t;
#ifdef _MSC_VER
#pragma pack(pop)
#endif

/* Authentication state */
typedef enum {
    RCVR_AUTH_NONE = 0,
    RCVR_AUTH_CHALLENGE_SENT,
    RCVR_AUTH_AUTHENTICATED,
} rcvr_auth_state_t;

static rcvr_auth_state_t auth_state = RCVR_AUTH_NONE;
static uint8_t challenge[RCVR_CHALLENGE_SIZE];
static uint32_t auth_fail_count = 0;

static int recovery_send_ack(void)
{
    uint8_t ack = RCVR_ACK;
    return eos_hal_uart_send(&ack, 1);
}

static int recovery_send_nack(void)
{
    uint8_t nack = RCVR_NACK;
    return eos_hal_uart_send(&nack, 1);
}

/**
 * @brief Check if a command requires authentication.
 */
static bool cmd_requires_auth(uint8_t cmd)
{
    switch (cmd) {
    case RCVR_CMD_ERASE:
    case RCVR_CMD_WRITE:
    case RCVR_CMD_VERIFY:
    case RCVR_CMD_BOOT:
    case RCVR_CMD_FACTORY:
    case RCVR_CMD_LOG:
        return true;
    default:
        return false;
    }
}

/**
 * @brief Handle authentication challenge-response.
 */
static int recovery_handle_auth(void)
{
    /* Exponential backoff after failures */
    if (auth_fail_count > 0 && auth_fail_count <= RCVR_MAX_AUTH_FAILS) {
        uint32_t delay_ms = RCVR_BACKOFF_BASE_MS * (1U << (auth_fail_count - 1));
        if (delay_ms > 30000) delay_ms = 30000;
        /* Simple delay using watchdog feed loop */
        uint32_t start = eos_hal_get_tick_ms();
        while ((eos_hal_get_tick_ms() - start) < delay_ms) {
            eos_hal_watchdog_feed();
        }
    }

    if (auth_fail_count >= RCVR_MAX_AUTH_FAILS) {
        return recovery_send_nack();
    }

    if (auth_state == RCVR_AUTH_NONE) {
        /* The challenge is the only thing that stops a captured response
         * from being replayed, so it has to come from an entropy source.
         * A board without one gets no challenge at all: a fallback seeded
         * from the millisecond tick lets a client reset the board and
         * retry, at no cost, until a challenge it already holds an answer
         * for comes back. Refusing here is fail-closed in the same way as
         * an unreadable or unprovisioned secret below. */
        int rc = eos_hal_rng_get(challenge, RCVR_CHALLENGE_SIZE);
        if (rc != EOS_OK) {
            auth_fail_count++;
            auth_state = RCVR_AUTH_NONE;
            eos_boot_log_append(EOS_LOG_AUTH_NO_ENTROPY, EOS_SLOT_NONE, auth_fail_count);
            return recovery_send_nack();
        }

        /* Send challenge to client */
        uint8_t resp[1 + RCVR_CHALLENGE_SIZE];
        resp[0] = RCVR_ACK;
        memcpy(&resp[1], challenge, RCVR_CHALLENGE_SIZE);
        eos_hal_uart_send(resp, sizeof(resp));

        auth_state = RCVR_AUTH_CHALLENGE_SENT;
        return EOS_OK;
    }

    if (auth_state == RCVR_AUTH_CHALLENGE_SENT) {
        /* Receive HMAC-SHA256 response from client */
        uint8_t client_response[EOS_SHA256_DIGEST_SIZE];
        int rc = eos_hal_uart_recv(client_response, EOS_SHA256_DIGEST_SIZE,
                                    RCVR_TIMEOUT_MS);
        if (rc != EOS_OK) {
            auth_state = RCVR_AUTH_NONE;
            return recovery_send_nack();
        }

        /* Compute expected HMAC-SHA256(challenge, shared_secret)
         * For simplicity, use SHA-256(challenge || shared_secret) */
        uint8_t expected[EOS_SHA256_DIGEST_SIZE];
        eos_sha256_ctx_t ctx;
        eos_sha256_init(&ctx);
        eos_sha256_update(&ctx, challenge, RCVR_CHALLENGE_SIZE);

        /* Read shared secret from OTP */
        uint8_t shared_secret[32];
        rc = eos_hal_otp_read(0x180, shared_secret, sizeof(shared_secret));
        if (rc != EOS_OK) {
            /* Fail authentication if OTP secret is unreadable */
            auth_fail_count++;
            auth_state = RCVR_AUTH_NONE;
            eos_boot_log_append(EOS_LOG_AUTH_FAIL, EOS_SLOT_NONE, auth_fail_count);
            return recovery_send_nack();
        }

        /* Unprogrammed fuses read back as all zeros or all ones, and both
         * are public. A board whose recovery secret was never provisioned
         * must not authenticate anyone: the keystore already refuses an
         * all-zero key for the same reason. Branch-free so the check does
         * not leak which value the fuses hold. */
        uint8_t all_zero = 0, all_ones = 0xFF;
        for (size_t i = 0; i < sizeof(shared_secret); i++) {
            all_zero |= shared_secret[i];
            all_ones &= shared_secret[i];
        }
        if (all_zero == 0 || all_ones == 0xFF) {
            auth_fail_count++;
            auth_state = RCVR_AUTH_NONE;
            eos_boot_log_append(EOS_LOG_AUTH_UNPROVISIONED, EOS_SLOT_NONE, auth_fail_count);
            return recovery_send_nack();
        }

        eos_sha256_update(&ctx, shared_secret, sizeof(shared_secret));
        eos_sha256_final(&ctx, expected);

        /* Securely zero the secret */
        volatile uint8_t *p = (volatile uint8_t *)shared_secret;
        for (size_t i = 0; i < sizeof(shared_secret); i++) p[i] = 0;

        /* Constant-time comparison */
        extern int eos_crypto_safe_compare(const uint8_t *a, const uint8_t *b, size_t len);
        if (eos_crypto_safe_compare(client_response, expected,
                                     EOS_SHA256_DIGEST_SIZE) == 0) {
            auth_state = RCVR_AUTH_AUTHENTICATED;
            auth_fail_count = 0;
            eos_boot_log_append(EOS_LOG_AUTH_SUCCESS, EOS_SLOT_NONE, 0);
            return recovery_send_ack();
        } else {
            auth_fail_count++;
            auth_state = RCVR_AUTH_NONE;
            eos_boot_log_append(EOS_LOG_AUTH_FAIL, EOS_SLOT_NONE, auth_fail_count);
            return recovery_send_nack();
        }
    }

    return recovery_send_nack();
}

static int recovery_handle_ping(void)
{
    uint8_t response[] = { RCVR_ACK, 'E', 'O', 'S', EOS_BOOTCTL_VERSION };
    return eos_hal_uart_send(response, sizeof(response));
}

/* Little-endian store: the recovery protocol's byte order, independent of
 * the target's. Returns the next offset. */
static size_t rcvr_put_le32(uint8_t *buf, size_t at, uint32_t v)
{
    buf[at + 0] = (uint8_t)(v & 0xFF);
    buf[at + 1] = (uint8_t)((v >> 8) & 0xFF);
    buf[at + 2] = (uint8_t)((v >> 16) & 0xFF);
    buf[at + 3] = (uint8_t)((v >> 24) & 0xFF);
    return at + 4;
}

static int recovery_handle_info(void)
{
    const eos_board_ops_t *ops = eos_hal_get_ops();
    if (!ops)
        return recovery_send_nack();

    /* The INFO response is a wire format, so it is built as bytes, not as a
     * struct. Before this it was an unpacked struct -- 24 bytes, three of
     * padding after ack that nothing wrote -- and sizeof(info) sent all 24:
     * an unauthenticated caller (INFO needs no auth) received three bytes of
     * whatever the previous call had left on the stack, and the repo's own
     * client, which has always parsed the packed layout, printed them as the
     * flash size. A byte buffer cannot have padding on any toolchain, needs
     * no packing attribute or pragma to stay 22 bytes, and puts the five
     * words on the wire little-endian regardless of the target's byte order
     * -- which is what tools/uart_recovery.py has always assumed ('<IIIII').
     * Layout: ack | flash_size | slot_a_addr | slot_a_size | slot_b_addr |
     * slot_b_size | caps, uint32s little-endian. See docs/architecture.md.
     *
     * caps says what the board can do, so an integrator on a board with no
     * entropy source learns that here, before authenticating -- which on
     * such a board is impossible by construction, and cost 15 s of backoff
     * to discover. It reveals nothing an attacker could not learn by trying
     * (ADR-021).
     */
    uint8_t info[RCVR_INFO_LEN];
    size_t  i = 0;
    memset(info, 0, sizeof(info));
    info[i++] = RCVR_ACK;
    i = rcvr_put_le32(info, i, ops->flash_size);
    i = rcvr_put_le32(info, i, ops->slot_a_addr);
    i = rcvr_put_le32(info, i, ops->slot_a_size);
    i = rcvr_put_le32(info, i, ops->slot_b_addr);
    i = rcvr_put_le32(info, i, ops->slot_b_size);
    info[i++] = (uint8_t)((ops->rng_get  ? RCVR_CAP_RNG : 0) |
                          (ops->otp_read ? RCVR_CAP_OTP : 0));
    /* Every byte accounted for: the length is the contract, not a sizeof. */
    if (i != RCVR_INFO_LEN)
        return recovery_send_nack();

    return eos_hal_uart_send(info, sizeof(info));
}

static int recovery_handle_erase(eos_slot_t slot)
{
    if (slot != EOS_SLOT_A && slot != EOS_SLOT_B)
        return recovery_send_nack();

    int rc = eos_slot_erase(slot);
    return (rc == EOS_OK) ? recovery_send_ack() : recovery_send_nack();
}

/**
 * Return EOS_OK if a recovery write of `len` bytes at `offset` stays
 * inside the slot at `base`. Rejects address wrap of the write range.
 * Used by the UART write handler and by host unit tests.
 */
int eos_recovery_write_in_range(uint32_t base, uint32_t slot_size,
                                uint32_t offset, uint16_t len)
{
    if (base == 0 || slot_size == 0 || len == 0)
        return EOS_ERR_INVALID;
    /* Check len first so slot_size - len cannot underflow. */
    if ((uint32_t)len > slot_size || offset > slot_size - (uint32_t)len)
        return EOS_ERR_INVALID;
    if (offset > UINT32_MAX - base)
        return EOS_ERR_INVALID;
    if ((uint32_t)len - 1u > UINT32_MAX - (base + offset))
        return EOS_ERR_INVALID;
    return EOS_OK;
}

static int recovery_handle_write(eos_slot_t slot, uint32_t offset, uint16_t len)
{
    if (slot != EOS_SLOT_A && slot != EOS_SLOT_B)
        return recovery_send_nack();

    uint32_t base = eos_hal_slot_addr(slot);
    uint32_t slot_size = eos_hal_slot_size(slot);

    uint8_t buf[RCVR_WRITE_CHUNK];
    if (len > sizeof(buf))
        return recovery_send_nack();

    /* offset/len come straight from the wire; without this check a
     * recovery client can write past the slot boundary into the other
     * slot, boot-control blocks, or the boot log. The rule lives in
     * eos_recovery_write_in_range() -- the function the unit tests drive --
     * and it also refuses a slot the board leaves unmapped (base 0), which
     * would otherwise turn "write at offset" into "write at address". */
    if (eos_recovery_write_in_range(base, slot_size, offset, len) != EOS_OK)
        return recovery_send_nack();

    recovery_send_ack();

    int rc = eos_hal_uart_recv(buf, len, RCVR_TIMEOUT_MS);
    if (rc != EOS_OK)
        return recovery_send_nack();

    rc = eos_hal_flash_write(base + offset, buf, len);
    return (rc == EOS_OK) ? recovery_send_ack() : recovery_send_nack();
}

static int recovery_handle_verify(eos_slot_t slot)
{
    if (slot != EOS_SLOT_A && slot != EOS_SLOT_B)
        return recovery_send_nack();

    uint32_t addr = eos_hal_slot_addr(slot);
    if (addr == 0)
        return recovery_send_nack();

    eos_image_header_t hdr;
    int rc = eos_image_parse_header(addr, &hdr);
    if (rc != EOS_OK)
        return recovery_send_nack();

    uint32_t slot_size = eos_hal_slot_size(slot);
    if (slot_size == 0 ||
        !eos_image_fits_slot(&hdr, slot_size))
        return recovery_send_nack();

    /* Nothing on the device can decode such a payload, so it cannot boot. */
    if (hdr.flags & (EOS_IMG_FLAG_ENCRYPTED | EOS_IMG_FLAG_COMPRESSED))
        return recovery_send_nack();

    /* eos_image_verify_integrity() adds hdr_size internally — pass base addr only */
    rc = eos_image_verify_integrity(&hdr, addr);
    if (rc != EOS_OK)
        return recovery_send_nack();

    rc = eos_image_verify_signature(&hdr);
    if (rc != EOS_OK)
        return recovery_send_nack();

    return recovery_send_ack();
}

static int recovery_handle_boot(eos_slot_t slot, eos_bootctl_t *bctl)
{
    if (slot != EOS_SLOT_A && slot != EOS_SLOT_B)
        return recovery_send_nack();

    bctl->active_slot = slot;
    bctl->pending_slot = EOS_SLOT_NONE;
    bctl->boot_attempts = 0;
    bctl->flags &= ~EOS_FLAG_FORCE_RECOVERY;
    bctl->flags &= ~EOS_FLAG_FACTORY_RESET;

    int rc = eos_bootctl_save(bctl);
    if (rc != EOS_OK)
        return recovery_send_nack();

    recovery_send_ack();
    eos_hal_system_reset();
    return EOS_OK;
}

/* One factory reset, for both ways of asking for one: the FACTORY command
 * and EOS_FLAG_FACTORY_RESET at entry. Three steps, two rules (#225, #227):
 * the watchdog is fed before each step (one feed per step, not per sector),
 * and the first step that fails ends the reset -- a slot B erase after a
 * failed slot A erase, or a default control block saved after a failed
 * erase, would commit half a reset.
 *
 * Returns 0, or the EOS_FACTORY_RESET_FAIL_* value of the step that
 * failed. The callers log; see each for its rule (#246). */
static uint32_t recovery_factory_reset(eos_bootctl_t *bctl)
{
    uint32_t failed = 0;

    eos_hal_watchdog_feed();
    if (eos_slot_erase(EOS_SLOT_A) != EOS_OK) {
        failed = EOS_FACTORY_RESET_FAIL_ERASE_A;
    } else {
        eos_hal_watchdog_feed();
        if (eos_slot_erase(EOS_SLOT_B) != EOS_OK) {
            failed = EOS_FACTORY_RESET_FAIL_ERASE_B;
        } else {
            eos_hal_watchdog_feed();
            eos_bootctl_init_defaults(bctl);
            if (eos_bootctl_save(bctl) != EOS_OK) {
                /* The save writes the primary copy, then the backup, and
                 * can stop at either, so flash holds the old block in
                 * both copies, or the defaults in the primary only. The
                 * caller's block was left at the defaults whichever it
                 * was, and a later command in this session worked from
                 * them (#245). Reload it, so RAM holds what the next boot
                 * will load; the result is not checked because
                 * eos_bootctl_load() leaves defaults when no copy is
                 * valid, which is also what the next boot gets. */
                (void)eos_bootctl_load(bctl);
                failed = EOS_FACTORY_RESET_FAIL_SAVE;
            }
        }
    }

    return failed;
}

static int recovery_handle_factory_reset(eos_bootctl_t *bctl)
{
    /* The command loop last fed the watchdog before a receive that may
     * have waited RCVR_TIMEOUT_MS; the feeds are in the helper (#227).
     *
     * Every FACTORY command leaves one entry: EOS_LOG_FACTORY_RESET when
     * the reset is done, EOS_LOG_FACTORY_RESET_FAILED with the failed step
     * as detail otherwise (#246). A failed command used to leave a NACK
     * byte on the UART and nothing on the device. A failure has its own
     * event so that a reader older than this change cannot take it for a
     * reset that happened. Best effort: if flash is what failed, the
     * append may fail too. Like the AUTH entries of this session, the
     * entry is written past the log head the entry save persisted: the
     * session's LOG command returns it, and the next boot finds the slot
     * written and opens the log after it while an erased slot is left
     * (eos_boot_log_init(), #254).
     *
     * The append is a flash write that follows a step which may just
     * have failed slowly, so it starts with a fed watchdog like the three
     * steps before it: a reset here would lose the entry and the NACK. */
    uint32_t failed = recovery_factory_reset(bctl);

    eos_hal_watchdog_feed();
    if (failed != 0) {
        eos_boot_log_append(EOS_LOG_FACTORY_RESET_FAILED, EOS_SLOT_NONE, failed);
        return recovery_send_nack();
    }
    eos_boot_log_append(EOS_LOG_FACTORY_RESET, EOS_SLOT_NONE, 0);
    return recovery_send_ack();
}

/* Collect the log's entries, oldest first.
 *
 * A slot is an entry only if it was written. An erased NOR slot reads all
 * ones and a zero-filled slot reads 0; neither is an event code, and
 * counting them handed the client 32 "entries" on any ring, erased slots
 * first (#257).
 *
 * The walk starts at the head for every ring, full or not: the head is the
 * slot the next append takes, so the slot there is the oldest entry of a full
 * ring and an erased slot of a partly filled one. One rule gives oldest-first
 * in both cases, and also when the written slots do not start at slot 0.
 *
 * That holds while the head is the slot after the newest entry. A head that
 * lags the written entries (a session appended past the head the last save
 * persisted, #254) still starts the walk inside them, as it did before this
 * function was rewritten: the entries past the head come back first.
 *
 * The test is on the event word alone, so a slot whose append was cut off
 * after the timestamp and before the event is skipped too. */
static int recovery_collect_boot_log_entries(
    eos_boot_log_entry_t *entries_out,
    uint16_t *entry_count_out
)
{
    uint32_t log_head;
    uint16_t written_count = 0;

    if (!entries_out || !entry_count_out)
        return EOS_ERR_INVALID;

    log_head = eos_boot_log_get_head() % EOS_BOOT_LOG_MAX;

    for (uint32_t i = 0; i < EOS_BOOT_LOG_MAX; i++) {
        eos_boot_log_entry_t entry;
        int rc = eos_boot_log_read((log_head + i) % EOS_BOOT_LOG_MAX, &entry);
        if (rc != EOS_OK)
            return rc;

        if (entry.event == 0 || entry.event == 0xFFFFFFFFu)
            continue;

        entries_out[written_count++] = entry;
    }

    *entry_count_out = written_count;
    return EOS_OK;
}

static int recovery_handle_boot_log(uint32_t start_index, uint16_t requested_count)
{
    eos_boot_log_entry_t boot_log_entries[EOS_BOOT_LOG_MAX];
    uint16_t total_entries = 0;
    uint16_t response_entry_count;
    int rc;

    if (requested_count == 0)
        requested_count = RCVR_LOG_MAX_ENTRIES;
    if (requested_count > RCVR_LOG_MAX_ENTRIES)
        requested_count = RCVR_LOG_MAX_ENTRIES;

    rc = recovery_collect_boot_log_entries(boot_log_entries, &total_entries);
    if (rc != EOS_OK)
        return recovery_send_nack();
    
    if (start_index >= total_entries) {
        uint8_t empty_response_header[3] = { RCVR_ACK, 0, 0 };
        return eos_hal_uart_send(empty_response_header, sizeof(empty_response_header));
    }

    response_entry_count = (uint16_t)(total_entries - start_index);
    if (response_entry_count > requested_count)
        response_entry_count = requested_count;
    
    uint8_t response_header[3] = {
        RCVR_ACK,
        (uint8_t)(response_entry_count & 0xFF),
        (uint8_t)((response_entry_count >> 8) & 0xFF)
    };

    rc = eos_hal_uart_send(response_header, sizeof(response_header));
    if (rc != EOS_OK)
        return rc;
    
    return eos_hal_uart_send(
        &boot_log_entries[start_index],
        response_entry_count * sizeof(boot_log_entries[0])
    );
}

int eos_recovery_enter(eos_bootctl_t *bctl)
{
    /* Recovery is a UART protocol. A port whose uart_init is missing or
     * fails, or that has no uart_recv, has no transport; the entry's detail
     * records it, so a boot log can tell "waiting for a client" from
     * "cannot be reached". The rule is this one test and no more: stage-0
     * links this function and has bytes, not kilobytes, to spare on
     * STM32F4. A missing op is known here, before the loop; the result of a
     * receive is not judged, because a framing error looks the same (#223).
     * The ops table is there whenever uart_init returned EOS_OK. */
    uint32_t no_transport = (eos_hal_uart_init(RCVR_BAUD_RATE) != EOS_OK ||
                             !eos_hal_get_ops()->uart_recv);

    /* detail: 0, or EOS_RECOVERY_NO_TRANSPORT (which is 1). */
    eos_boot_log_append(EOS_LOG_RECOVERY_ENTER, EOS_SLOT_NONE, no_transport);

    uint32_t requested = bctl->flags & EOS_FLAG_FORCE_RECOVERY;
    bctl->flags &= ~EOS_FLAG_FORCE_RECOVERY;
    /* Persist the log head with the flag, so the entries the caller and
     * this function appended are not overwritten on the next boot.
     *
     * Without a transport this function is entered again after every
     * watchdog reset, and a save erases both copies of the control block.
     * There this function saves only when that clears a recovery request
     * that is on flash: once per request, not once per reset. What is not
     * persisted then is the log head (the next boot opens the log after
     * the slots written above while an erased slot is left, #254) and what
     * the caller left in RAM, which every boot recomputes. This covers
     * this function only: stage-0 still saves before each jump to stage-1
     * (stage0/jump_stage1.c). */
    bctl->log_head = eos_boot_log_get_head();
    if (!no_transport || requested)
        eos_bootctl_save(bctl);

    /* Carry out a factory reset the application requested with
     * eos_fw_factory_reset(): erase both slots and return the boot control
     * block to its defaults, which also clears the request. The flag used to
     * route the boot here and nothing more -- no slot was erased, and since
     * only FORCE_RECOVERY is cleared above, every later boot came back to
     * recovery. If an erase fails the flag is left set, so the reset is
     * retried on the next boot rather than reported as done.
     *
     * The watchdog is fed before each erase and before the save. A reset
     * is bounded work that has to finish: on this path the request is
     * cleared by the save at the end, so a watchdog reset part-way starts
     * the whole reset again on the next boot, with the same timeout
     * (#225). This is one feed per step, not per sector: a slot erase
     * and a save are each still unfed for their own length (two sector
     * erases each on STM32F4), and a port where one such step can
     * outlast its watchdog has to feed inside its own flash_erase. */
    if (bctl->flags & EOS_FLAG_FACTORY_RESET) {
        /* A failed reset is not logged here, as before (#246 covers the
         * command only). The entry would no longer be written over by the
         * next boot (#254), but the request stays set after a failure, so
         * a reset that keeps failing would add one entry on every boot;
         * logging it is a decision of its own. */
        if (recovery_factory_reset(bctl) == 0)
            eos_boot_log_append(EOS_LOG_FACTORY_RESET, EOS_SLOT_NONE, 0);
    }

    /* Reset auth state on entry */
    auth_state = RCVR_AUTH_NONE;
    auth_fail_count = 0;

    while (1) {
        /* The watchdog is fed only while a client could still arrive.
         * Without a transport nothing can ever be received, so feeding it
         * would hold the device in this loop for good; left unfed, a board
         * that has a watchdog resets and tries to boot again. */
        if (!no_transport)
            eos_hal_watchdog_feed();

        rcvr_packet_t pkt;
        int rc = eos_hal_uart_recv(&pkt, sizeof(pkt), RCVR_TIMEOUT_MS);

        /* Without a transport nothing is handled, whatever a receive stub
         * hands back. With one, any receive error is a wait like a timeout:
         * a framing or overrun error does not end the session. */
        if (rc != EOS_OK || no_transport)
            continue;

        /* Check authentication for destructive commands */
        if (cmd_requires_auth(pkt.cmd) &&
            auth_state != RCVR_AUTH_AUTHENTICATED) {
            recovery_send_nack();
            continue;
        }

        switch (pkt.cmd) {
        case RCVR_CMD_PING:
            recovery_handle_ping();
            break;

        case RCVR_CMD_INFO:
            recovery_handle_info();
            break;

        case RCVR_CMD_AUTH:
            recovery_handle_auth();
            break;

        case RCVR_CMD_ERASE:
            recovery_handle_erase((eos_slot_t)pkt.slot);
            break;

        case RCVR_CMD_WRITE:
            recovery_handle_write((eos_slot_t)pkt.slot, pkt.offset, pkt.len);
            break;

        case RCVR_CMD_VERIFY:
            recovery_handle_verify((eos_slot_t)pkt.slot);
            break;

        case RCVR_CMD_BOOT:
            recovery_handle_boot((eos_slot_t)pkt.slot, bctl);
            break;

        case RCVR_CMD_RESET:
            recovery_send_ack();
            eos_hal_system_reset();
            break;

        case RCVR_CMD_FACTORY:
            recovery_handle_factory_reset(bctl);
            break;

        case RCVR_CMD_LOG:
            recovery_handle_boot_log(pkt.offset, pkt.len);
            break;

        default:
            recovery_send_nack();
            break;
        }
    }

    return EOS_OK;
}
