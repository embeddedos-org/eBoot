// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_stage1_main.c
 * @brief Stage-1 from eboot_main(): recovery, scan, select, jump.
 *
 * eboot_main() does not return on a device. Here the board's jump op and the
 * recovery session's first receive longjmp() back to the test, which then
 * looks at where the boot ended and what it left on flash.
 */

#include "eos_bootctl.h"
#include "eos_boot_log.h"
#include "eos_hal.h"
#include "eos_image.h"
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int eboot_main(void);
extern int eboot_scan_images(eos_bootctl_t *bctl);

/* ---- Simulated board ---- */

#define SIM_FLASH_SIZE   0x14000u
#define SIM_SLOT_A_ADDR  0x04000u
#define SIM_SLOT_B_ADDR  0x0C000u
#define SIM_SLOT_SIZE    0x08000u
#define VERSION_A        0x01020003u
#define VERSION_B        0x01030000u

static uint8_t sim_flash[SIM_FLASH_SIZE];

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

typedef enum { ENDED_NOWHERE = 0, ENDED_IN_APP, ENDED_IN_RECOVERY } boot_end_t;

static jmp_buf  boot_exit;
static uint32_t jumped_to;

static void sim_jump(uint32_t addr)
{
    jumped_to = addr;
    longjmp(boot_exit, ENDED_IN_APP);
}

static int sim_uart_recv(void *buf, size_t len, uint32_t timeout_ms)
{
    (void)buf; (void)len; (void)timeout_ms;
    longjmp(boot_exit, ENDED_IN_RECOVERY);
}

static int sim_uart_init(uint32_t baud) { (void)baud; return EOS_OK; }
static int sim_uart_send(const void *buf, size_t len) { (void)buf; (void)len; return EOS_OK; }
static int sim_monotonic_read(uint32_t *value) { *value = 0; return EOS_OK; }

static eos_board_ops_t board;
static const eos_board_ops_t sim_ops = {
    .flash_size          = SIM_FLASH_SIZE,
    .slot_a_addr         = SIM_SLOT_A_ADDR,
    .slot_a_size         = SIM_SLOT_SIZE,
    .slot_b_addr         = SIM_SLOT_B_ADDR,
    .slot_b_size         = SIM_SLOT_SIZE,
    .bootctl_addr        = 0x1000,
    .bootctl_backup_addr = 0x2000,
    .log_addr            = 0x3000,
    .flash_read          = sim_flash_read,
    .flash_write         = sim_flash_write,
    .flash_erase         = sim_flash_erase,
    .jump                = sim_jump,
    .uart_init           = sim_uart_init,
    .uart_send           = sim_uart_send,
    .uart_recv           = sim_uart_recv,
    .monotonic_read      = sim_monotonic_read,
};

/* ---- Image checks ----
 *
 * All three functions of image_verify.c that the boot path calls, as
 * test_jump_app.c and test_slot_manager.c replace them: these tests are
 * about the order of the boot, not about verification. */

int eos_image_parse_header(uint32_t addr, eos_image_header_t *out)
{
    if (eos_hal_flash_read(addr, out, sizeof(*out)) != EOS_OK) return EOS_ERR_FLASH;
    return (out->magic == EOS_IMG_MAGIC) ? EOS_OK : EOS_ERR_NO_IMAGE;
}

int eos_image_verify_integrity(const eos_image_header_t *hdr, uint32_t addr)
{
    (void)hdr; (void)addr;
    return EOS_OK;
}

int eos_image_verify_signature(const eos_image_header_t *hdr)
{
    (void)hdr;
    return EOS_OK;
}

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
    jumped_to = 0;
    board = sim_ops;
    eos_hal_init(&board);
    eos_boot_log_init(0);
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

/* ---- Boot log ---- */

/* How often the log holds this event for this slot. */
static int logged(uint32_t event, uint32_t slot)
{
    int n = 0;
    for (uint32_t i = 0; i < eos_boot_log_get_head(); i++) {
        eos_boot_log_entry_t entry;
        ASSERT(eos_boot_log_read(i, &entry) == EOS_OK);
        n += (entry.event == event && entry.slot == slot);
    }
    return n;
}

/* ---- Fixtures ---- */

#define ENTRY(slot_addr)  ((slot_addr) + 0x100u)

static void put_image(uint32_t slot_addr, uint32_t version)
{
    eos_image_header_t hdr;

    memset(&hdr, 0, sizeof(hdr));
    hdr.magic         = EOS_IMG_MAGIC;
    hdr.hdr_version   = EOS_IMAGE_HDR_VERSION;
    hdr.hdr_size      = (uint16_t)sizeof(hdr);
    hdr.image_size    = 256;
    hdr.image_version = version;
    hdr.entry_addr    = ENTRY(slot_addr);
    memset(hdr.hash, (int)(version >> 16) & 0xFF, sizeof(hdr.hash));
    memcpy(&sim_flash[slot_addr], &hdr, sizeof(hdr));
}

static void save_block(eos_slot_t active, uint32_t flags)
{
    eos_bootctl_t bctl;

    eos_bootctl_init_defaults(&bctl);
    bctl.active_slot = active;
    bctl.flags = flags;
    ASSERT(eos_bootctl_save(&bctl) == EOS_OK);
}

static boot_end_t boot(void)
{
    int end = setjmp(boot_exit);
    if (end == 0) {
        eboot_main();
        return ENDED_NOWHERE;
    }
    return (boot_end_t)end;
}

/* ---- Tests ---- */

TEST(test_boot_jumps_to_the_active_slot)
{
    put_image(SIM_SLOT_A_ADDR, VERSION_A);
    put_image(SIM_SLOT_B_ADDR, VERSION_B);
    save_block(EOS_SLOT_B, 0);

    ASSERT(boot() == ENDED_IN_APP);
    ASSERT(jumped_to == ENTRY(SIM_SLOT_B_ADDR));
    ASSERT(logged(EOS_LOG_RECOVERY_ENTER, EOS_SLOT_NONE) == 0);
}

/* The application reads the versions and the log from flash, so both have to
 * be there before the jump. */
TEST(test_versions_and_log_head_are_on_flash_before_the_jump)
{
    eos_bootctl_t stored;

    put_image(SIM_SLOT_A_ADDR, VERSION_A);
    put_image(SIM_SLOT_B_ADDR, VERSION_B);
    save_block(EOS_SLOT_A, 0);

    ASSERT(boot() == ENDED_IN_APP);
    ASSERT(eos_bootctl_load(&stored) == EOS_OK);
    ASSERT(stored.img_a_version == VERSION_A);
    ASSERT(stored.img_b_version == VERSION_B);
    ASSERT(stored.log_head > 0);
    ASSERT(stored.log_head == eos_boot_log_get_head());
}

/* The next boot continues the log instead of writing over it. */
TEST(test_second_boot_appends_after_the_first)
{
    eos_boot_log_entry_t first[EOS_BOOT_LOG_MAX], entry;
    uint32_t n;

    put_image(SIM_SLOT_A_ADDR, VERSION_A);
    save_block(EOS_SLOT_A, 0);

    ASSERT(boot() == ENDED_IN_APP);
    n = eos_boot_log_get_head();
    ASSERT(n > 0 && 2 * n < EOS_BOOT_LOG_MAX);
    for (uint32_t i = 0; i < n; i++)
        ASSERT(eos_boot_log_read(i, &first[i]) == EOS_OK);

    ASSERT(boot() == ENDED_IN_APP);
    ASSERT(eos_boot_log_get_head() == 2 * n);
    for (uint32_t i = 0; i < n; i++) {
        ASSERT(eos_boot_log_read(i, &entry) == EOS_OK);
        ASSERT(memcmp(&entry, &first[i], sizeof(entry)) == 0);
    }
}

TEST(test_requested_recovery_is_entered_before_any_slot_is_scanned)
{
    eos_bootctl_t stored;

    put_image(SIM_SLOT_A_ADDR, VERSION_A);
    save_block(EOS_SLOT_A, EOS_FLAG_FORCE_RECOVERY);

    ASSERT(boot() == ENDED_IN_RECOVERY);
    ASSERT(jumped_to == 0);
    ASSERT(logged(EOS_LOG_IMAGE_VALID, EOS_SLOT_A) == 0);

    /* One request, one recovery: the next boot runs the application. */
    ASSERT(eos_bootctl_load(&stored) == EOS_OK);
    ASSERT(!(stored.flags & EOS_FLAG_FORCE_RECOVERY));
    ASSERT(boot() == ENDED_IN_APP);
}

TEST(test_no_bootable_slot_ends_in_recovery)
{
    save_block(EOS_SLOT_A, 0);

    ASSERT(boot() == ENDED_IN_RECOVERY);
    ASSERT(jumped_to == 0);
    ASSERT(logged(EOS_LOG_IMAGE_INVALID, EOS_SLOT_A) == 1);
    ASSERT(logged(EOS_LOG_IMAGE_INVALID, EOS_SLOT_B) == 1);
    ASSERT(logged(EOS_LOG_RECOVERY_ENTER, EOS_SLOT_NONE) > 0);
}

/* A selected slot that cannot be jumped to is logged with the slot. */
TEST(test_refused_jump_ends_in_recovery)
{
    put_image(SIM_SLOT_A_ADDR, VERSION_A);
    save_block(EOS_SLOT_A, 0);
    board.jump = NULL;

    ASSERT(boot() == ENDED_IN_RECOVERY);
    ASSERT(logged(EOS_LOG_BOOT_FAIL, EOS_SLOT_A) == 1);
}

TEST(test_scan_records_version_and_hash_prefix_of_valid_slots)
{
    eos_bootctl_t bctl;

    eos_bootctl_init_defaults(&bctl);
    put_image(SIM_SLOT_A_ADDR, VERSION_A);
    put_image(SIM_SLOT_B_ADDR, VERSION_B);

    ASSERT(eboot_scan_images(&bctl) == EOS_OK);
    ASSERT(bctl.img_a_version == VERSION_A);
    ASSERT(bctl.img_b_version == VERSION_B);
    ASSERT(bctl.img_a_crc == 0x02020202u);
    ASSERT(bctl.img_b_crc == 0x03030303u);
    ASSERT(logged(EOS_LOG_IMAGE_VALID, EOS_SLOT_A) == 1);
    ASSERT(logged(EOS_LOG_IMAGE_VALID, EOS_SLOT_B) == 1);
}

/* An erased slot must not keep the version of the image that was there. */
TEST(test_scan_clears_what_it_recorded_for_a_slot_now_empty)
{
    eos_bootctl_t bctl;

    eos_bootctl_init_defaults(&bctl);
    bctl.img_a_version = bctl.img_b_version = 7;
    bctl.img_a_crc = bctl.img_b_crc = 7;
    put_image(SIM_SLOT_A_ADDR, VERSION_A);

    ASSERT(eboot_scan_images(&bctl) == EOS_OK);
    ASSERT(bctl.img_a_version == VERSION_A);
    ASSERT(bctl.img_b_version == 0);
    ASSERT(bctl.img_b_crc == 0);
    ASSERT(logged(EOS_LOG_IMAGE_INVALID, EOS_SLOT_B) == 1);
}

int main(void)
{
    printf("=== eBootloader: Stage-1 Main ===\n\n");

    run_test_boot_jumps_to_the_active_slot();
    run_test_versions_and_log_head_are_on_flash_before_the_jump();
    run_test_second_boot_appends_after_the_first();
    run_test_requested_recovery_is_entered_before_any_slot_is_scanned();
    run_test_no_bootable_slot_ends_in_recovery();
    run_test_refused_jump_ends_in_recovery();
    run_test_scan_records_version_and_hash_prefix_of_valid_slots();
    run_test_scan_clears_what_it_recorded_for_a_slot_now_empty();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
