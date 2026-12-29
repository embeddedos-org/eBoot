// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_recovery_boot_erase_reset.c
 * @brief The recovery commands BOOT, ERASE and RESET.
 *
 * test_recovery.c covers AUTH, INFO, WRITE, VERIFY, LOG and FACTORY. The
 * session is an endless loop, so the simulated UART longjmp()s out of it
 * when the script ends, and system_reset does the same.
 */

#include "eos_bootctl.h"
#include "eos_crypto_boot.h"
#include "eos_hal.h"
#include "eos_recovery.h"
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Simulated board ---- */

#define SIM_FLASH_SIZE   0x8000u
#define SIM_BOOTCTL      0x0000u
#define SIM_BOOTCTL_BAK  0x1000u
#define SIM_LOG          0x2000u
#define SIM_SLOT_A_ADDR  0x4000u
#define SIM_SLOT_B_ADDR  0x6000u
#define SIM_SLOT_SIZE    0x1000u
#define NO_FAILURE       0xFFFFFFFFu

static uint8_t  sim_flash[SIM_FLASH_SIZE];
static uint32_t fail_erase_at;      /* an erase starting here fails */
static bool     fail_after_entry;   /* fail control-block erases once a command arrives */

static int sim_range_ok(uint32_t addr, size_t len)
{
    return len <= SIM_FLASH_SIZE && (size_t)addr <= SIM_FLASH_SIZE - len;
}

static int sim_flash_read(uint32_t addr, void *buf, size_t len)
{
    if (!sim_range_ok(addr, len)) return EOS_ERR_FLASH;
    memcpy(buf, &sim_flash[addr], len);
    return EOS_OK;
}

static int sim_flash_write(uint32_t addr, const void *buf, size_t len)
{
    if (!sim_range_ok(addr, len)) return EOS_ERR_FLASH;
    memcpy(&sim_flash[addr], buf, len);
    return EOS_OK;
}

static int sim_flash_erase(uint32_t addr, size_t len)
{
    if (addr == fail_erase_at) return EOS_ERR_FLASH;
    if (!sim_range_ok(addr, len)) return EOS_ERR_FLASH;
    memset(&sim_flash[addr], 0xFF, len);
    return EOS_OK;
}

typedef enum { ENDED_BY_SCRIPT = 1, ENDED_BY_RESET } session_end_t;

static uint8_t script[256];
static size_t  script_len, script_pos;
static uint8_t replies[256];
static size_t  replies_len;
static jmp_buf session_exit;

static int sim_uart_init(uint32_t baud) { (void)baud; return EOS_OK; }

static int sim_uart_send(const void *buf, size_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    for (size_t i = 0; i < len && replies_len < sizeof(replies); i++)
        replies[replies_len++] = p[i];
    return EOS_OK;
}

static int sim_uart_recv(void *buf, size_t len, uint32_t timeout_ms)
{
    (void)timeout_ms;
    /* The save eos_recovery_enter() makes is behind us here. */
    if (fail_after_entry) fail_erase_at = SIM_BOOTCTL;
    if (script_pos + len > script_len) longjmp(session_exit, ENDED_BY_SCRIPT);
    memcpy(buf, &script[script_pos], len);
    script_pos += len;
    return EOS_OK;
}

static void sim_system_reset(void) { longjmp(session_exit, ENDED_BY_RESET); }

/* A fixed challenge and secret, so the response can be computed here. */
#define CHALLENGE_BYTE  0x3C
#define SECRET_BYTE     0xCD

static int sim_rng_get(void *buf, size_t len)
{
    memset(buf, CHALLENGE_BYTE, len);
    return EOS_OK;
}

static int sim_otp_read(uint32_t offset, void *buf, size_t len)
{
    (void)offset;
    memset(buf, SECRET_BYTE, len);
    return EOS_OK;
}

static const eos_board_ops_t sim_ops = {
    .flash_size          = SIM_FLASH_SIZE,
    .slot_a_addr         = SIM_SLOT_A_ADDR,
    .slot_a_size         = SIM_SLOT_SIZE,
    .slot_b_addr         = SIM_SLOT_B_ADDR,
    .slot_b_size         = SIM_SLOT_SIZE,
    .bootctl_addr        = SIM_BOOTCTL,
    .bootctl_backup_addr = SIM_BOOTCTL_BAK,
    .log_addr            = SIM_LOG,
    .flash_read          = sim_flash_read,
    .flash_write         = sim_flash_write,
    .flash_erase         = sim_flash_erase,
    .system_reset        = sim_system_reset,
    .uart_init           = sim_uart_init,
    .uart_send           = sim_uart_send,
    .uart_recv           = sim_uart_recv,
    .otp_read            = sim_otp_read,
    .rng_get             = sim_rng_get,
};

/* ---- Test harness ---- */

static int tests_run = 0;
static int tests_passed = 0;

#define ASSERT(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static void setup(void)
{
    memset(sim_flash, 0xFF, sizeof(sim_flash));
    fail_erase_at = NO_FAILURE;
    fail_after_entry = false;
    script_len = 0;
    script_pos = 0;
    replies_len = 0;
    eos_hal_init(&sim_ops);
}

#define TEST(name) \
    static void name(void); \
    static void run_##name(void) { \
        setup(); \
        printf("  %-58s ", #name); \
        tests_run++; \
        name(); \
        tests_passed++; \
        printf("[PASS]\n"); \
    } \
    static void name(void)

/* ---- Protocol ---- */

#define CMD_PING   0x01
#define CMD_ERASE  0x03
#define CMD_BOOT   0x06
#define CMD_RESET  0x08
#define CMD_AUTH   0x10
#define ACK        0xAA
#define NACK       0x55

/* ACK + 32-byte challenge, then the ACK for the response. */
#define AUTH_REPLIES  34u

static void send_command(uint8_t cmd, uint8_t slot)
{
    ASSERT(script_len + 8 <= sizeof(script));
    memset(&script[script_len], 0, 8);
    script[script_len] = cmd;
    script[script_len + 1] = slot;
    script_len += 8;
}

static void authenticate(void)
{
    uint8_t input[64];

    memset(input, CHALLENGE_BYTE, 32);
    memset(&input[32], SECRET_BYTE, 32);
    send_command(CMD_AUTH, 0);
    send_command(CMD_AUTH, 0);
    ASSERT(script_len + EOS_SHA256_DIGEST_SIZE <= sizeof(script));
    eos_sha256(input, sizeof(input), &script[script_len]);
    script_len += EOS_SHA256_DIGEST_SIZE;
}

/* Slot A active with its attempts used up, both slots filled. */
static session_end_t run_session(void)
{
    static eos_bootctl_t bctl;
    int end;

    memset(&sim_flash[SIM_SLOT_A_ADDR], 0xA1, SIM_SLOT_SIZE);
    memset(&sim_flash[SIM_SLOT_B_ADDR], 0xB2, SIM_SLOT_SIZE);
    eos_bootctl_init_defaults(&bctl);
    bctl.boot_attempts = bctl.max_attempts;
    ASSERT(eos_bootctl_save(&bctl) == EOS_OK);

    end = setjmp(session_exit);
    if (end == 0) {
        eos_recovery_enter(&bctl);
        ASSERT(!"eos_recovery_enter() returned");
    }
    return (session_end_t)end;
}

static int filled_with(uint32_t addr, uint8_t value)
{
    for (uint32_t i = 0; i < SIM_SLOT_SIZE; i++)
        if (sim_flash[addr + i] != value) return 0;
    return 1;
}

/* ---- BOOT ---- */

TEST(test_boot_saves_the_slot_with_fresh_attempts_and_resets)
{
    eos_bootctl_t stored;

    authenticate();
    send_command(CMD_BOOT, EOS_SLOT_B);

    ASSERT(run_session() == ENDED_BY_RESET);
    ASSERT(replies_len == AUTH_REPLIES + 1);
    ASSERT(replies[AUTH_REPLIES] == ACK);

    ASSERT(eos_bootctl_load(&stored) == EOS_OK);
    ASSERT(stored.active_slot == EOS_SLOT_B);
    ASSERT(stored.pending_slot == EOS_SLOT_NONE);
    ASSERT(stored.boot_attempts == 0);
    ASSERT(!(stored.flags & (EOS_FLAG_FORCE_RECOVERY | EOS_FLAG_FACTORY_RESET)));
}

/* A slot that is not A or B is refused, and the session goes on. */
TEST(test_boot_refuses_a_slot_that_holds_no_application)
{
    eos_bootctl_t stored;

    authenticate();
    send_command(CMD_BOOT, EOS_SLOT_RECOVERY);
    send_command(CMD_BOOT, EOS_SLOT_NONE);
    send_command(CMD_PING, 0);

    ASSERT(run_session() == ENDED_BY_SCRIPT);
    ASSERT(replies_len > AUTH_REPLIES + 2);
    ASSERT(replies[AUTH_REPLIES] == NACK);
    ASSERT(replies[AUTH_REPLIES + 1] == NACK);
    ASSERT(replies[AUTH_REPLIES + 2] == ACK);
    ASSERT(eos_bootctl_load(&stored) == EOS_OK);
    ASSERT(stored.active_slot == EOS_SLOT_A);
}

/* No reset into a choice that was not stored. */
TEST(test_boot_does_not_reset_when_the_save_fails)
{
    eos_bootctl_t stored;

    authenticate();
    send_command(CMD_BOOT, EOS_SLOT_B);
    fail_after_entry = true;

    ASSERT(run_session() == ENDED_BY_SCRIPT);
    ASSERT(replies_len == AUTH_REPLIES + 1);
    ASSERT(replies[AUTH_REPLIES] == NACK);
    fail_erase_at = NO_FAILURE;
    ASSERT(eos_bootctl_load(&stored) == EOS_OK);
    ASSERT(stored.active_slot == EOS_SLOT_A);
}

/* ---- ERASE ---- */

TEST(test_erase_clears_the_named_slot_only)
{
    authenticate();
    send_command(CMD_ERASE, EOS_SLOT_A);
    ASSERT(run_session() == ENDED_BY_SCRIPT);
    ASSERT(replies[AUTH_REPLIES] == ACK);
    ASSERT(filled_with(SIM_SLOT_A_ADDR, 0xFF));
    ASSERT(filled_with(SIM_SLOT_B_ADDR, 0xB2));

    setup();
    authenticate();
    send_command(CMD_ERASE, EOS_SLOT_B);
    ASSERT(run_session() == ENDED_BY_SCRIPT);
    ASSERT(replies[AUTH_REPLIES] == ACK);
    ASSERT(filled_with(SIM_SLOT_A_ADDR, 0xA1));
    ASSERT(filled_with(SIM_SLOT_B_ADDR, 0xFF));
}

TEST(test_erase_reports_a_flash_failure)
{
    authenticate();
    send_command(CMD_ERASE, EOS_SLOT_B);
    fail_erase_at = SIM_SLOT_B_ADDR;

    ASSERT(run_session() == ENDED_BY_SCRIPT);
    ASSERT(replies_len == AUTH_REPLIES + 1);
    ASSERT(replies[AUTH_REPLIES] == NACK);
}

/* ---- RESET, and commands without authentication ---- */

TEST(test_reset_is_acknowledged_and_leaves_the_slots_alone)
{
    eos_bootctl_t stored;

    authenticate();
    send_command(CMD_RESET, 0);

    ASSERT(run_session() == ENDED_BY_RESET);
    ASSERT(replies_len == AUTH_REPLIES + 1);
    ASSERT(replies[AUTH_REPLIES] == ACK);
    ASSERT(eos_bootctl_load(&stored) == EOS_OK);
    ASSERT(stored.active_slot == EOS_SLOT_A);
    ASSERT(filled_with(SIM_SLOT_A_ADDR, 0xA1));
    ASSERT(filled_with(SIM_SLOT_B_ADDR, 0xB2));
}

TEST(test_boot_and_erase_need_authentication)
{
    eos_bootctl_t stored;

    send_command(CMD_ERASE, EOS_SLOT_A);
    send_command(CMD_BOOT, EOS_SLOT_B);

    ASSERT(run_session() == ENDED_BY_SCRIPT);
    ASSERT(replies_len == 2);
    ASSERT(replies[0] == NACK);
    ASSERT(replies[1] == NACK);
    ASSERT(filled_with(SIM_SLOT_A_ADDR, 0xA1));
    ASSERT(eos_bootctl_load(&stored) == EOS_OK);
    ASSERT(stored.active_slot == EOS_SLOT_A);
}

int main(void)
{
    printf("=== eBootloader: Recovery BOOT, ERASE and RESET ===\n\n");

    run_test_boot_saves_the_slot_with_fresh_attempts_and_resets();
    run_test_boot_refuses_a_slot_that_holds_no_application();
    run_test_boot_does_not_reset_when_the_save_fails();
    run_test_erase_clears_the_named_slot_only();
    run_test_erase_reports_a_flash_failure();
    run_test_reset_is_acknowledged_and_leaves_the_slots_alone();
    run_test_boot_and_erase_need_authentication();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
