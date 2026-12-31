// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file board_avr.h
 * @brief ATmega328P AVR board configuration
 */

#ifndef BOARD_AVR_H
#define BOARD_AVR_H

#include "eos_hal.h"

#define AVR_FLASH_BASE            0x0000
#define AVR_FLASH_SIZE            (32*1024)
#define AVR_RAM_BASE              0x0100
#define AVR_RAM_SIZE              (2*1024)

/* No slots, recovery image or boot-control block: see board_avr.c (#199). */

#define AVR_CPU_HZ                16000000
#define AVR_BOARD_ID              0xD101

void board_avr_early_init(void);
const eos_board_ops_t *board_avr_get_ops(void);

#endif /* BOARD_AVR_H */
