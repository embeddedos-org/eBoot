// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file board_pic24.h
 * @brief PIC24FJ128GA010 board configuration
 */

#ifndef BOARD_PIC24_H
#define BOARD_PIC24_H

#include "eos_hal.h"

#define PIC24_FLASH_BASE    0x000000
#define PIC24_FLASH_SIZE    (128*1024)
#define PIC24_RAM_BASE      0x000800
#define PIC24_RAM_SIZE      (8*1024)
/* Derived from the declared flash size (#199), not from the fixed 0x20000
 * bootloader reservation the eight ports in that issue shared. That constant
 * came from a port with a megabyte of flash; on 128 KiB it put slot A at
 * 0x20000 and slot B at 0x2aaaa, both past the 0x20000 end of the flash
 * declared right above, and the boot-control block at 0x1e000 inside nothing.
 *
 * 128 KiB is enough for an A/B layout, so this port keeps one and states it
 * with sizes, which is what lets tools/board_memory_map.py check that it
 * fits. The first 16 KiB are the bootloader's, the size stage-0 occupies on
 * the one board in this tree with real drivers; the port declares no
 * bootloader region because it has no write-protect primitive to go with one.
 * Slot sizes stay equal, so an image that fits one slot fits the other. The
 * boot-control address is the one the old formula produced, unchanged.
 *
 *   (bootloader)  0x00000 - 0x04000    16 KiB
 *   slot A        0x04000 - 0x0E000    40 KiB
 *   slot B        0x0E000 - 0x18000    40 KiB
 *   recovery      0x18000 - 0x1E000    24 KiB
 *   bootctl       0x1E000 - 0x20000     8 KiB
 */
#define PIC24_BOOTLOADER_SIZE (16*1024)
#define PIC24_SLOT_A_ADDR     (PIC24_FLASH_BASE + PIC24_BOOTLOADER_SIZE)
#define PIC24_SLOT_A_SIZE     (40*1024)
#define PIC24_SLOT_B_ADDR     (PIC24_SLOT_A_ADDR + PIC24_SLOT_A_SIZE)
#define PIC24_SLOT_B_SIZE     (40*1024)
#define PIC24_RECOVERY_ADDR   (PIC24_SLOT_B_ADDR + PIC24_SLOT_B_SIZE)
#define PIC24_RECOVERY_SIZE   (24*1024)
#define PIC24_BOOTCTL_ADDR    (PIC24_FLASH_BASE + PIC24_FLASH_SIZE - 0x2000)

#define PIC24_CPU_HZ                32000000
#define PIC24_BOARD_ID              0xD501

void board_pic24_early_init(void);
const eos_board_ops_t *board_pic24_get_ops(void);

#endif /* BOARD_PIC24_H */
