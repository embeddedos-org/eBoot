// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file board_8051.h
 * @brief 8051 STC89C52 board configuration
 */

#ifndef BOARD_MCS8051_H
#define BOARD_MCS8051_H

#include "eos_hal.h"

#define MCS8051_FLASH_BASE            0x0000
#define MCS8051_FLASH_SIZE            (8*1024)
#define MCS8051_RAM_BASE              0x0000
#define MCS8051_RAM_SIZE              (256)

/* No slots, recovery image or boot-control block: see board_8051.c (#199). */

#define MCS8051_CPU_HZ                24000000
#define MCS8051_BOARD_ID              0xFF01

void board_8051_early_init(void);
const eos_board_ops_t *board_8051_get_ops(void);

#endif /* BOARD_MCS8051_H */
