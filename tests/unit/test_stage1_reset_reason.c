// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_stage1_reset_reason.c
 * @brief The reset reason stage-0 recorded survives stage-1.
 *
 * Stage-0 reads the reset reason, saves it in the control block and jumps.
 * Stage-1 read it again and saved the second answer. On a part whose flags are
 * cleared by the first read (STM32F4: RMVF) that answer is POWER_ON, whatever
 * the reset was. The simulated board clears its reason on read the same way.
 */

#include "eos_bootctl.h"
#include "eos_boot_log.h"
#include "eos_hal.h"
#include "eos_image.h"
#include "../vectors/signed_image_fixture.h"
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int eboot_main(void);

#define SIM_FLASH_SIZE   (80 * 1024)
#define SIM_SLOT_A_ADDR  0x4000u
#define SIM_SLOT_B_ADDR  0xC000u
#define SIM_SLOT_SIZE    0x8000u

static uint8_t sim_flash[SIM_FLASH_SIZE];
static jmp_buf exit_jmp;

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
    if (!sim_range_ok(addr, len)) return EOS_ERR_FLASH;
    memset(&sim_flash[addr], 0xFF, len);
    return EOS_OK;
}

/* The keystore takes its trust anchor from OTP slot 0: serve the public half
 * of the key the fixture images are signed with, and no revocation. */
static int sim_otp_read(uint32_t offset, void *buf, size_t len)
{
    if (offset == 0x100u && len == sizeof(eos_fixture_pubkey))
        memcpy(buf, eos_fixture_pubkey, len);
    else
        memset(buf, offset == 0x140u ? 0xFF : 0, len);
    return EOS_OK;
}

/* Neither the application nor the recovery loop returns to stage-1. */
static void sim_jump(uint32_t addr)
{
    (void)addr;
    longjmp(exit_jmp, 1);
}

static int sim_uart_init(uint32_t baud) { (void)baud; return EOS_OK; }
static int sim_uart_send(const void *buf, size_t len)
{
    (void)buf; (void)len;
    return EOS_OK;
}
static int sim_uart_recv(void *buf, size_t len, uint32_t timeout_ms)
{
    (void)buf; (void)len; (void)timeout_ms;
    longjmp(exit_jmp, 2);
}

static eos_reset_reason_t sim_reason;

/* Reading the reason clears it, as on STM32F4. */
static eos_reset_reason_t sim_reset_reason(void)
{
    eos_reset_reason_t reason = sim_reason;
    sim_reason = EOS_RESET_POWER_ON;
    return reason;
}
static int sim_monotonic_read(uint32_t *value) { *value = 0; return EOS_OK; }

static const eos_board_ops_t sim_ops = {
    .flash_base          = 0,
    .flash_size          = SIM_FLASH_SIZE,
    .slot_a_addr         = SIM_SLOT_A_ADDR,
    .slot_a_size         = SIM_SLOT_SIZE,
    .slot_b_addr         = SIM_SLOT_B_ADDR,
    .slot_b_size         = SIM_SLOT_SIZE,
    .bootctl_addr        = 0x0000u,
    .bootctl_backup_addr = 0x1000u,
    .log_addr            = 0x2000u,
    .flash_read          = sim_flash_read,
    .flash_write         = sim_flash_write,
    .flash_erase         = sim_flash_erase,
    .get_reset_reason    = sim_reset_reason,
    .jump                = sim_jump,
    .uart_init           = sim_uart_init,
    .uart_send           = sim_uart_send,
    .uart_recv           = sim_uart_recv,
    .otp_read            = sim_otp_read,
    .monotonic_read      = sim_monotonic_read,
};

static void setup(void)
{
    memset(sim_flash, 0xFF, sizeof(sim_flash));
    eos_hal_init(&sim_ops);
}

static int tests_run = 0;
static int tests_passed = 0;

#define ASSERT(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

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

typedef enum { BOOT_RECOVERY, BOOT_SLOT_A, BOOT_SLOT_B } boot_result_t;

/* One stage-1 run: where it ended up. The fixtures' entry address does not
 * tell the slots apart, so the slot is the one the control block names. */
static boot_result_t run_stage1(void)
{
    eos_bootctl_t bctl;

    switch (setjmp(exit_jmp)) {
    case 0:
        (void)eboot_main();
        return BOOT_RECOVERY;
    case 1:
        break;
    default:
        return BOOT_RECOVERY;
    }
    ASSERT(eos_bootctl_load(&bctl) == EOS_OK);
    return bctl.active_slot == EOS_SLOT_B ? BOOT_SLOT_B : BOOT_SLOT_A;
}

static void check_reason(eos_reset_reason_t want)
{
    eos_bootctl_t bctl;
    eos_boot_log_entry_t entry;

    ASSERT(eos_bootctl_load(&bctl) == EOS_OK);
    ASSERT(bctl.last_reset_reason == (uint32_t)want);
    ASSERT(eos_boot_log_read(0, &entry) == EOS_OK);
    ASSERT(entry.event == EOS_LOG_BOOT_START);
    ASSERT(entry.detail == (uint32_t)want);
}

TEST(test_watchdog_reason_recorded_by_stage0_reaches_the_application)
{
    eos_bootctl_t bctl;

    memcpy(&sim_flash[SIM_SLOT_A_ADDR], eos_fixture_image_good,
           EOS_FIXTURE_GOOD_LEN);

    /* What stage-0 does before the jump. */
    sim_reason = EOS_RESET_WATCHDOG;
    eos_bootctl_init_defaults(&bctl);
    bctl.last_reset_reason = eos_hal_get_reset_reason();
    ASSERT(eos_bootctl_save(&bctl) == EOS_OK);

    ASSERT(run_stage1() == BOOT_SLOT_A);
    check_reason(EOS_RESET_WATCHDOG);
}

TEST(test_reason_is_read_when_there_is_no_control_block)
{
    memcpy(&sim_flash[SIM_SLOT_A_ADDR], eos_fixture_image_good,
           EOS_FIXTURE_GOOD_LEN);

    sim_reason = EOS_RESET_PIN;
    ASSERT(run_stage1() == BOOT_SLOT_A);
    check_reason(EOS_RESET_PIN);
}

int main(void)
{
    printf("Stage-1 reset reason\n\n");

    run_test_watchdog_reason_recorded_by_stage0_reaches_the_application();
    run_test_reason_is_read_when_there_is_no_control_block();

    printf("\n%d/%d passed\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
