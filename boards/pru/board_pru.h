// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file board_pru.h
 * @brief AM335x PRU-ICSS board configuration
 */

#ifndef BOARD_PRU_H
#define BOARD_PRU_H

#include "eos_hal.h"

#define PRU_FLASH_BASE            0x00000000
#define PRU_FLASH_SIZE            (8*1024)
#define PRU_RAM_BASE              0x00000000
#define PRU_RAM_SIZE              (16*1024)

/* No slots, recovery image or boot-control block: see board_pru.c (#199). */

#define PRU_CPU_HZ                200000000
#define PRU_BOARD_ID              0xE401

void board_pru_early_init(void);
const eos_board_ops_t *board_pru_get_ops(void);

#endif /* BOARD_PRU_H */
