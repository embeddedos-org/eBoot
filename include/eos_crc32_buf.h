// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file eos_crc32_buf.h
 * @brief CRC-32 of an in-memory buffer
 *
 * The reflected CRC-32 (polynomial 0xEDB88320, initial value 0xFFFFFFFF,
 * final inversion) that the boot control block, the device table and the
 * RTOS boot parameters use to protect themselves. For a CRC over a flash
 * region, which can fail to read, use eos_crc32_checked() in eos_image.h.
 *
 * It is a static inline function on purpose: each user is compiled exactly
 * as when it carried its own copy, and stage-0, which links the boot
 * control code, gains no out-of-line function.
 */

#ifndef EOS_CRC32_BUF_H
#define EOS_CRC32_BUF_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Compute the CRC-32 of @p len bytes at @p data.
 *
 * @param data  Bytes to checksum; may be NULL only when @p len is 0.
 * @param len   Number of bytes.
 * @return The CRC-32. The empty buffer gives 0; "123456789" gives 0xCBF43926.
 */
static inline uint32_t eos_crc32_buf(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFF;

    for (size_t i = 0; i < len; i++) {
        crc ^= p[i];
        for (int bit = 0; bit < 8; bit++) {
            if (crc & 1)
                crc = (crc >> 1) ^ 0xEDB88320;
            else
                crc >>= 1;
        }
    }
    return ~crc;
}

#ifdef __cplusplus
}
#endif

#endif /* EOS_CRC32_BUF_H */
