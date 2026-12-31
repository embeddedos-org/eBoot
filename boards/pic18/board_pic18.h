// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file board_pic18.h
 * @brief PIC18F4550 board configuration
 */

#ifndef BOARD_PIC18_H
#define BOARD_PIC18_H

#include "eos_hal.h"

#define PIC18_FLASH_BASE            0x0000
#define PIC18_FLASH_SIZE            (32*1024)
#define PIC18_RAM_BASE              0x0080
#define PIC18_RAM_SIZE              (2*1024)

/* No slots, recovery image or boot-control block: see board_pic18.c (#199). */

#define PIC18_CPU_HZ                48000000
#define PIC18_BOARD_ID              0xD401

void board_pic18_early_init(void);
const eos_board_ops_t *board_pic18_get_ops(void);

#endif /* BOARD_PIC18_H */
