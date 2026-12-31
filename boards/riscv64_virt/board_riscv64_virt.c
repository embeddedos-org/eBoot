// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file board_riscv64_virt.c
 * @brief RISC-V 64-bit QEMU virt machine board port
 *
 * Bootloader port for RISC-V 64-bit targets. Uses QEMU virt
 * machine memory map with 16550-compatible UART.
 */

#include "eos_hal.h"
#include "eos_types.h"
#include <string.h>

/* Test device ("sifive,test1"): writing this value resets the machine */
#define VIRT_TEST_DEVICE    (*(volatile uint32_t *)0x00100000)
#define VIRT_TEST_RESET     0x7777

/* QEMU virt machine memory map */
#define VIRT_UART0_BASE     0x10000000
#define VIRT_FLASH_BASE     0x20000000
#define VIRT_FLASH_SIZE     (32 * 1024 * 1024)
#define VIRT_FLASH_SECTOR   (256 * 1024)
#define VIRT_RAM_BASE       0x80000000

/* Slot layout in flash */
#define VIRT_SLOT_A_ADDR    0x20100000
#define VIRT_SLOT_A_SIZE    (8 * 1024 * 1024)
#define VIRT_SLOT_B_ADDR    0x20900000
#define VIRT_SLOT_B_SIZE    (8 * 1024 * 1024)
#define VIRT_RECOVERY_ADDR  0x21100000
#define VIRT_RECOVERY_SIZE  (4 * 1024 * 1024)
#define VIRT_BOOTCTL_ADDR   0x21F00000

/* 16550 UART registers */
#define UART_THR    (*(volatile uint8_t *)(VIRT_UART0_BASE + 0x00))
#define UART_RBR    (*(volatile uint8_t *)(VIRT_UART0_BASE + 0x00))
#define UART_IER    (*(volatile uint8_t *)(VIRT_UART0_BASE + 0x01))
#define UART_FCR    (*(volatile uint8_t *)(VIRT_UART0_BASE + 0x02))
#define UART_LCR    (*(volatile uint8_t *)(VIRT_UART0_BASE + 0x03))
#define UART_LSR    (*(volatile uint8_t *)(VIRT_UART0_BASE + 0x05))
#define UART_DLL    (*(volatile uint8_t *)(VIRT_UART0_BASE + 0x00))
#define UART_DLM    (*(volatile uint8_t *)(VIRT_UART0_BASE + 0x01))

/* The "time" CSR counts at 10 MHz on this machine */
#define VIRT_TICKS_PER_MS   10000U

static uint32_t rv64_get_tick_ms(void);

/* ---- Flash (CFI parallel NOR on QEMU virt) ----
 *
 * The machine has pflash_cfi01 devices: two 16-bit chips side by side on a
 * 32-bit bus. Reads are plain loads, but a plain store is a command, so data
 * is programmed and erased with the Intel command set. Each command goes to
 * both chips, and each chip reports its own status. The code runs from RAM:
 * the array cannot be read while a command is in progress. */
#define CFI_BOTH(x)         ((uint32_t)(x) * 0x00010001u)
#define CFI_ERASE           0x20
#define CFI_PROGRAM         0x40
#define CFI_CLEAR_STATUS    0x50
#define CFI_ERASE_CONFIRM   0xD0
#define CFI_READ_ARRAY      0xFF
#define CFI_STATUS_READY    CFI_BOTH(0x80)
#define CFI_STATUS_ERRORS   CFI_BOTH(0x3A)  /* erase, program, VPP, locked */
#define CFI_POLL_LIMIT      10000000u

#ifdef EBLDR_TEST_CFI_FLASH
/* Host unit tests supply a flash model: tests/unit/test_riscv64_virt_flash.c. */
extern uint32_t eboot_test_flash_load(uint32_t addr);
extern void eboot_test_flash_store(uint32_t addr, uint32_t value);
#define flash_load32(addr)          eboot_test_flash_load(addr)
#define flash_store32(addr, value)  eboot_test_flash_store((addr), (value))
#else
#define flash_load32(addr)          (*(volatile uint32_t *)(uintptr_t)(addr))
#define flash_store32(addr, value)  (*(volatile uint32_t *)(uintptr_t)(addr) = (value))
#endif

static bool rv64_flash_in_range(uint32_t addr, size_t len)
{
    return addr >= VIRT_FLASH_BASE && len <= VIRT_FLASH_SIZE
        && addr - VIRT_FLASH_BASE <= VIRT_FLASH_SIZE - len;
}

/* Run one two-cycle command on the word at addr and leave the flash readable. */
static int rv64_flash_command(uint32_t addr, uint8_t command, uint32_t second)
{
    uint32_t status = 0;

    flash_store32(addr, CFI_BOTH(CFI_CLEAR_STATUS));
    flash_store32(addr, CFI_BOTH(command));
    flash_store32(addr, second);
    for (uint32_t i = 0; i < CFI_POLL_LIMIT; i++) {
        status = flash_load32(addr);
        if ((status & CFI_STATUS_READY) == CFI_STATUS_READY) break;
    }
    flash_store32(addr, CFI_BOTH(CFI_READ_ARRAY));

    if ((status & CFI_STATUS_READY) != CFI_STATUS_READY) return EOS_ERR_TIMEOUT;
    return (status & CFI_STATUS_ERRORS) ? EOS_ERR_FLASH : EOS_OK;
}

static int rv64_flash_read(uint32_t addr, void *buf, size_t len)
{
    memcpy(buf, (const void *)(uintptr_t)addr, len);
    return EOS_OK;
}

static int rv64_flash_write(uint32_t addr, const void *buf, size_t len)
{
    const uint8_t *src = (const uint8_t *)buf;

    if (!rv64_flash_in_range(addr, len)) return EOS_ERR_INVALID;

    /* Whole words only; bytes outside the request keep their value. */
    while (len > 0) {
        uint32_t offset = addr & 3u;
        size_t n = 4u - offset;
        if (n > len) n = len;

        uint32_t word = flash_load32(addr - offset);
        memcpy((uint8_t *)&word + offset, src, n);
        int rc = rv64_flash_command(addr - offset, CFI_PROGRAM, word);
        if (rc != EOS_OK) return rc;

        addr += (uint32_t)n;
        src += n;
        len -= n;
    }
    return EOS_OK;
}

static int rv64_flash_erase(uint32_t addr, size_t len)
{
    if (!rv64_flash_in_range(addr, len)) return EOS_ERR_INVALID;
    if (len == 0) return EOS_OK;

    /* Every sector the range touches. */
    uint32_t sector = addr & ~(uint32_t)(VIRT_FLASH_SECTOR - 1);
    uint32_t last = (addr + (uint32_t)(len - 1)) & ~(uint32_t)(VIRT_FLASH_SECTOR - 1);
    for (; sector <= last; sector += VIRT_FLASH_SECTOR) {
        int rc = rv64_flash_command(sector, CFI_ERASE, CFI_BOTH(CFI_ERASE_CONFIRM));
        if (rc != EOS_OK) return rc;
    }
    return EOS_OK;
}

/* ---- UART (16550) ---- */

static int rv64_uart_init(uint32_t baud)
{
    (void)baud;
    UART_IER = 0x00;       /* Disable interrupts */
    UART_LCR = 0x80;       /* DLAB enable */
    UART_DLL = 0x01;       /* Divisor low (115200 @ 1.8432 MHz) */
    UART_DLM = 0x00;       /* Divisor high */
    UART_LCR = 0x03;       /* 8N1 */
    UART_FCR = 0x07;       /* Enable & clear FIFOs */
    return EOS_OK;
}

static int rv64_uart_send(const void *buf, size_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    for (size_t i = 0; i < len; i++) {
        while (!(UART_LSR & 0x20)) {}  /* Wait THR empty */
        UART_THR = p[i];
    }
    return EOS_OK;
}

static int rv64_uart_recv(void *buf, size_t len, uint32_t timeout_ms)
{
    uint8_t *p = (uint8_t *)buf;
    uint32_t start = rv64_get_tick_ms();

    for (size_t i = 0; i < len; i++) {
        while (!(UART_LSR & 0x01)) {  /* Wait data ready */
            if ((rv64_get_tick_ms() - start) >= timeout_ms) return EOS_ERR_TIMEOUT;
        }
        p[i] = UART_RBR;
    }
    return EOS_OK;
}

/* ---- Reset ---- */

static eos_reset_reason_t rv64_get_reset_reason(void)
{
    return EOS_RESET_POWER_ON;
}

static void rv64_system_reset(void)
{
    /* The machine restarts, so this write does not return. It works in M-mode
     * and under OpenSBI; an SBI call works only when there is firmware below. */
    VIRT_TEST_DEVICE = VIRT_TEST_RESET;
    while (1) {}
}

/* ---- Jump ---- */

static void rv64_jump(uint32_t vector_addr)
{
    typedef void (*entry_fn)(void);
    entry_fn entry = (entry_fn)(uintptr_t)vector_addr;
    entry();
}

/* ---- Timing ---- */

static uint32_t rv64_get_tick_ms(void)
{
    /* rdtime works in M-mode and under OpenSBI, which does not let the code
     * above it read mtime in the CLINT. */
    uint64_t time = 0;
#if defined(__riscv)
    __asm volatile ("rdtime %0" : "=r"(time));
#endif
    return (uint32_t)(time / VIRT_TICKS_PER_MS);
}

/* ---- Interrupt control ---- */

static void rv64_disable_interrupts(void)
{
#if defined(__riscv)
    __asm volatile ("csrci mstatus, 0x8" ::: "memory");
#endif
}

static void rv64_enable_interrupts(void)
{
#if defined(__riscv)
    __asm volatile ("csrsi mstatus, 0x8" ::: "memory");
#endif
}

static void rv64_deinit_peripherals(void)
{
    UART_IER = 0;
}

static bool rv64_recovery_pin_asserted(void)
{
    return false;
}

/* ---- Board Ops ---- */

static const eos_board_ops_t rv64_virt_ops = {
    .flash_base          = VIRT_FLASH_BASE,
    .flash_size          = VIRT_FLASH_SIZE,
    .slot_a_addr         = VIRT_SLOT_A_ADDR,
    .slot_a_size         = VIRT_SLOT_A_SIZE,
    .slot_b_addr         = VIRT_SLOT_B_ADDR,
    .slot_b_size         = VIRT_SLOT_B_SIZE,
    .recovery_addr       = VIRT_RECOVERY_ADDR,
    .recovery_size       = VIRT_RECOVERY_SIZE,
    .bootctl_addr        = VIRT_BOOTCTL_ADDR,

    .flash_read          = rv64_flash_read,
    .flash_write         = rv64_flash_write,
    .flash_erase         = rv64_flash_erase,

    .get_reset_reason    = rv64_get_reset_reason,
    .system_reset        = rv64_system_reset,
    .recovery_pin_asserted = rv64_recovery_pin_asserted,
    .jump                = rv64_jump,

    .uart_init           = rv64_uart_init,
    .uart_send           = rv64_uart_send,
    .uart_recv           = rv64_uart_recv,

    .get_tick_ms         = rv64_get_tick_ms,
    .disable_interrupts  = rv64_disable_interrupts,
    .enable_interrupts   = rv64_enable_interrupts,
    .deinit_peripherals  = rv64_deinit_peripherals,
};

const eos_board_ops_t *board_riscv64_virt_get_ops(void)
{
    return &rv64_virt_ops;
}
