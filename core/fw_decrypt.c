// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file fw_decrypt.c
 * @brief Streaming AES-256-GCM firmware decryption
 *
 * Provides decrypt-in-place for encrypted firmware updates.
 * Decryption key is retrieved from OTP/eFuse via the HAL.
 *
 * Software-only. The HAL's hw_aes_decrypt hook is deliberately not used --
 * see the rationale above eos_fw_decrypt_update() for why its one-shot
 * signature cannot express a streaming AEAD.
 */

#include "eos_fw_decrypt.h"
#include "eos_hal.h"
#include <string.h>

/* OTP offset for the firmware encryption key */
#define OTP_FW_KEY_OFFSET  0x200

/**
 * @brief Securely zero memory using volatile write.
 */
static void secure_zero(void *ptr, size_t len)
{
    volatile uint8_t *p = (volatile uint8_t *)ptr;
    while (len--) *p++ = 0;
}

/**
 * @brief GF(2^128) multiplication for GHASH.
 *
 * Multiplies x by y in GF(2^128) with the GCM polynomial
 * R = 0xE1000000...00 (bit-reflected representation).
 * Result is stored in x (in-place).
 */
static void ghash_mult(uint8_t x[16], const uint8_t y[16])
{
    uint8_t v[16];
    uint8_t z[16] = {0};

    memcpy(v, y, 16);

    for (int i = 0; i < 128; i++) {
        /* If bit i of x is set, XOR v into z */
        if (x[i / 8] & (1 << (7 - (i % 8)))) {
            for (int j = 0; j < 16; j++) z[j] ^= v[j];
        }

        /* Check if LSB of v is set (for reduction) */
        uint8_t lsb = v[15] & 1;

        /* Right-shift v by 1 bit */
        for (int j = 15; j > 0; j--) {
            v[j] = (v[j] >> 1) | (v[j - 1] << 7);
        }
        v[0] >>= 1;

        /* If LSB was set, XOR with R = 0xE1 || 0^120 */
        if (lsb) v[0] ^= 0xE1;
    }

    memcpy(x, z, 16);
}

/**
 * @brief Feed a 16-byte block into the running GHASH accumulator.
 */
static void ghash_update_block(uint8_t acc[16], const uint8_t block[16],
                                const uint8_t h[16])
{
    for (int i = 0; i < 16; i++) acc[i] ^= block[i];
    ghash_mult(acc, h);
}

int eos_fw_decrypt_init(eos_fw_decrypt_ctx_t *ctx, const uint8_t *iv)
{
    if (!ctx || !iv) return EOS_ERR_INVALID;

    memset(ctx, 0, sizeof(*ctx));

    /* Retrieve encryption key from OTP */
    int rc = eos_hal_otp_read(OTP_FW_KEY_OFFSET, ctx->key, EOS_AES_KEY_SIZE);
    if (rc != EOS_OK) {
        secure_zero(ctx, sizeof(*ctx));
        /* Only a board without OTP is "not supported". A fault on a board
         * that has it means the key could not be obtained. */
        return rc == EOS_ERR_NOT_SUPPORTED ? EOS_ERR_NOT_SUPPORTED : EOS_ERR_KEY;
    }

    /* Check key is neither all zeros nor all 0xFF (not provisioned):
     * unprogrammed OTP reads back as either, and both are public. Same
     * rule as slot_is_provisioned() in keystore.c. */
    const uint8_t zero[EOS_AES_KEY_SIZE] = {0};
    volatile uint8_t diff = 0;
    volatile uint8_t diff_erased = 0;
    for (size_t i = 0; i < EOS_AES_KEY_SIZE; i++) {
        diff |= ctx->key[i] ^ zero[i];
        diff_erased |= ctx->key[i] ^ 0xFF;
    }
    if (diff == 0 || diff_erased == 0) {
        secure_zero(ctx, sizeof(*ctx));
        return EOS_ERR_KEY;
    }

    memcpy(ctx->iv, iv, EOS_AES_IV_SIZE);
    ctx->bytes_processed = 0;
    memset(ctx->ghash_acc, 0, EOS_AES_BLOCK_SIZE);
    ctx->initialized = true;

    /* Compute GHASH subkey H = AES_K(0^16).
     * We reuse the AES-256 encrypt logic inline here for a single block. */
    {
        /* AES-256 S-Box (same as in update) */
        static const uint8_t sbox[256] = {
            0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
            0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
            0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
            0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
            0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
            0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
            0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
            0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
            0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
            0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
            0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
            0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
            0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
            0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
            0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
            0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
        };
        static const uint8_t rcon[10] = {
            0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1b, 0x36
        };

        #define XTIME_H(x) ((uint8_t)(((x) << 1) ^ ((((x) >> 7) & 1) * 0x1b)))

        uint8_t rk[240];
        memcpy(rk, ctx->key, 32);
        for (int i = 8; i < 60; i++) {
            uint8_t t[4];
            memcpy(t, &rk[(i - 1) * 4], 4);
            if (i % 8 == 0) {
                uint8_t tmp = t[0];
                t[0] = sbox[t[1]] ^ rcon[i / 8 - 1];
                t[1] = sbox[t[2]];
                t[2] = sbox[t[3]];
                t[3] = sbox[tmp];
            } else if (i % 8 == 4) {
                t[0] = sbox[t[0]]; t[1] = sbox[t[1]];
                t[2] = sbox[t[2]]; t[3] = sbox[t[3]];
            }
            for (int j = 0; j < 4; j++)
                rk[i * 4 + j] = rk[(i - 8) * 4 + j] ^ t[j];
        }

        /* Encrypt zero block to get H */
        memset(ctx->ghash_h, 0, 16);
        for (int j = 0; j < 16; j++) ctx->ghash_h[j] ^= rk[j];
        for (int round = 1; round <= 14; round++) {
            for (int j = 0; j < 16; j++) ctx->ghash_h[j] = sbox[ctx->ghash_h[j]];
            uint8_t tmp;
            tmp = ctx->ghash_h[1]; ctx->ghash_h[1] = ctx->ghash_h[5];
            ctx->ghash_h[5] = ctx->ghash_h[9]; ctx->ghash_h[9] = ctx->ghash_h[13];
            ctx->ghash_h[13] = tmp;
            tmp = ctx->ghash_h[2]; ctx->ghash_h[2] = ctx->ghash_h[10];
            ctx->ghash_h[10] = tmp;
            tmp = ctx->ghash_h[6]; ctx->ghash_h[6] = ctx->ghash_h[14];
            ctx->ghash_h[14] = tmp;
            tmp = ctx->ghash_h[15]; ctx->ghash_h[15] = ctx->ghash_h[11];
            ctx->ghash_h[11] = ctx->ghash_h[7]; ctx->ghash_h[7] = ctx->ghash_h[3];
            ctx->ghash_h[3] = tmp;
            if (round < 14) {
                for (int col = 0; col < 4; col++) {
                    int c = col * 4;
                    uint8_t a0 = ctx->ghash_h[c], a1 = ctx->ghash_h[c+1];
                    uint8_t a2 = ctx->ghash_h[c+2], a3 = ctx->ghash_h[c+3];
                    uint8_t x = a0 ^ a1 ^ a2 ^ a3;
                    ctx->ghash_h[c]   ^= XTIME_H(a0 ^ a1) ^ x;
                    ctx->ghash_h[c+1] ^= XTIME_H(a1 ^ a2) ^ x;
                    ctx->ghash_h[c+2] ^= XTIME_H(a2 ^ a3) ^ x;
                    ctx->ghash_h[c+3] ^= XTIME_H(a3 ^ a0) ^ x;
                }
            }
            for (int j = 0; j < 16; j++) ctx->ghash_h[j] ^= rk[round * 16 + j];
        }

        #undef XTIME_H
        secure_zero(rk, sizeof(rk));
    }

    return EOS_OK;
}

int eos_fw_decrypt_update(eos_fw_decrypt_ctx_t *ctx, uint8_t *data, size_t len)
{
    if (!ctx || !data) return EOS_ERR_INVALID;
    if (!ctx->initialized) return EOS_ERR_INVALID;

    /* No HW-accelerated shortcut here, deliberately.
     *
     * eos_board_ops_t::hw_aes_decrypt is (key, key_len, iv, in, out, len).
     * That signature cannot express streaming GCM, and taking it broke this
     * function two ways:
     *
     *  1. No counter position. Every call passed ctx->iv unchanged, so a
     *     second chunk restarted the CTR keystream at block 0 and decrypted
     *     against the same keystream as the first -- the one thing CTR mode
     *     must never do.
     *  2. No GHASH. The hook returns plaintext only, so ctx->ghash_acc was
     *     never fed. eos_fw_decrypt_final() then computed the tag over an
     *     empty accumulator and rejected the image, so a board with an AES
     *     engine could not install a correctly encrypted update at all.
     *
     * The second is why this was never noticed: it fails closed, and no
     * board in-tree implements the hook yet. The first is why it cannot be
     * patched by also feeding GHASH -- the plaintext would still be wrong
     * past the first chunk.
     *
     * Re-enabling this needs a hook that takes a block offset and either
     * exposes the GHASH state or performs the whole GCM operation including
     * the tag. Until then the software path below is the only correct one;
     * it is checked against reference vectors in
     * tests/unit/test_fw_decrypt.c.
     */

    /* Software AES-256-CTR decryption.
     * AES-256 in CTR mode: encrypt the counter block with AES, then XOR
     * with plaintext. The counter is the IV with a 32-bit big-endian
     * block counter appended/incremented. */

    /* AES-256 S-Box */
    static const uint8_t sbox[256] = {
        0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
        0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
        0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
        0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
        0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
        0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
        0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
        0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
        0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
        0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
        0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
        0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
        0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
        0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
        0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
        0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
    };

    /* AES round constants */
    static const uint8_t rcon[10] = {
        0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1b, 0x36
    };

    /* Expand AES-256 key into round keys */
    uint8_t rk[240]; /* 15 round keys * 16 bytes */
    memcpy(rk, ctx->key, 32);
    for (int i = 8; i < 60; i++) {
        uint8_t t[4];
        memcpy(t, &rk[(i - 1) * 4], 4);
        if (i % 8 == 0) {
            uint8_t tmp = t[0];
            t[0] = sbox[t[1]] ^ rcon[i / 8 - 1];
            t[1] = sbox[t[2]];
            t[2] = sbox[t[3]];
            t[3] = sbox[tmp];
        } else if (i % 8 == 4) {
            t[0] = sbox[t[0]];
            t[1] = sbox[t[1]];
            t[2] = sbox[t[2]];
            t[3] = sbox[t[3]];
        }
        for (int j = 0; j < 4; j++)
            rk[i * 4 + j] = rk[(i - 8) * 4 + j] ^ t[j];
    }

    /* AES block encryption helper (inlined for a single block) */
    #define XTIME(x) ((uint8_t)(((x) << 1) ^ ((((x) >> 7) & 1) * 0x1b)))

    /* Process data in 16-byte blocks using CTR mode */
    uint32_t block_offset = ctx->bytes_processed / EOS_AES_BLOCK_SIZE;
    size_t byte_offset = ctx->bytes_processed % EOS_AES_BLOCK_SIZE;

    for (size_t pos = 0; pos < len; ) {
        /* Build counter block: IV (12 bytes) || block_counter (4 bytes, big-endian) */
        uint8_t ctr_block[EOS_AES_BLOCK_SIZE];
        memcpy(ctr_block, ctx->iv, EOS_AES_IV_SIZE);
        uint32_t ctr_val = block_offset + 2; /* GCM starts counter at 2 for data */
        ctr_block[12] = (uint8_t)(ctr_val >> 24);
        ctr_block[13] = (uint8_t)(ctr_val >> 16);
        ctr_block[14] = (uint8_t)(ctr_val >> 8);
        ctr_block[15] = (uint8_t)(ctr_val);

        /* AES-256 encrypt the counter block (14 rounds) */
        uint8_t state[16];
        memcpy(state, ctr_block, 16);

        /* AddRoundKey (initial) */
        for (int j = 0; j < 16; j++) state[j] ^= rk[j];

        for (int round = 1; round <= 14; round++) {
            /* SubBytes */
            for (int j = 0; j < 16; j++) state[j] = sbox[state[j]];

            /* ShiftRows */
            uint8_t tmp;
            tmp = state[1]; state[1] = state[5]; state[5] = state[9]; state[9] = state[13]; state[13] = tmp;
            tmp = state[2]; state[2] = state[10]; state[10] = tmp; tmp = state[6]; state[6] = state[14]; state[14] = tmp;
            tmp = state[15]; state[15] = state[11]; state[11] = state[7]; state[7] = state[3]; state[3] = tmp;

            /* MixColumns (skip on last round) */
            if (round < 14) {
                for (int col = 0; col < 4; col++) {
                    int c = col * 4;
                    uint8_t a0 = state[c], a1 = state[c+1], a2 = state[c+2], a3 = state[c+3];
                    uint8_t x = a0 ^ a1 ^ a2 ^ a3;
                    state[c]   ^= XTIME(a0 ^ a1) ^ x;
                    state[c+1] ^= XTIME(a1 ^ a2) ^ x;
                    state[c+2] ^= XTIME(a2 ^ a3) ^ x;
                    state[c+3] ^= XTIME(a3 ^ a0) ^ x;
                }
            }

            /* AddRoundKey */
            for (int j = 0; j < 16; j++) state[j] ^= rk[round * 16 + j];
        }

        /* XOR keystream with data (handle partial blocks).
         * GHASH must process the ciphertext BEFORE decryption. */
        size_t start = byte_offset;
        size_t block_remaining = EOS_AES_BLOCK_SIZE - start;
        size_t to_xor = len - pos < block_remaining ? len - pos : block_remaining;

        /* Accumulate ciphertext into GHASH before decrypting */
        {
            uint8_t ghash_block[EOS_AES_BLOCK_SIZE] = {0};
            memcpy(&ghash_block[start], &data[pos], to_xor);
            /* If this is a full block, feed directly; partial blocks are
             * zero-padded and will be corrected at finalization. */
            if (start == 0 && to_xor == EOS_AES_BLOCK_SIZE) {
                ghash_update_block(ctx->ghash_acc, ghash_block, ctx->ghash_h);
            } else {
                /* For partial blocks, accumulate XOR and defer multiply
                 * until we have a full block or reach finalization. */
                for (size_t j = 0; j < EOS_AES_BLOCK_SIZE; j++)
                    ctx->ghash_acc[j] ^= ghash_block[j];
                if (start + to_xor == EOS_AES_BLOCK_SIZE) {
                    ghash_mult(ctx->ghash_acc, ctx->ghash_h);
                }
            }
        }

        for (size_t j = 0; j < to_xor; j++) {
            data[pos + j] ^= state[start + j];
        }

        pos += to_xor;
        byte_offset = 0;
        block_offset++;
    }

    #undef XTIME

    secure_zero(rk, sizeof(rk));
    ctx->bytes_processed += (uint32_t)len;
    return EOS_OK;
}

int eos_fw_decrypt_final(eos_fw_decrypt_ctx_t *ctx,
                         const uint8_t expected_tag[EOS_AES_TAG_SIZE])
{
    if (!ctx || !expected_tag) return EOS_ERR_INVALID;
    if (!ctx->initialized) return EOS_ERR_INVALID;

    /* Finalize GHASH: feed length block (AAD_len || C_len in bits, big-endian).
     * We have no AAD in firmware decryption, so AAD_len = 0. */
    {
        /* If there's a partial GHASH block pending, multiply now */
        if (ctx->bytes_processed % EOS_AES_BLOCK_SIZE != 0) {
            ghash_mult(ctx->ghash_acc, ctx->ghash_h);
        }

        uint8_t len_block[16] = {0};
        uint64_t c_bits = (uint64_t)ctx->bytes_processed * 8;
        /* AAD length (bits) in bytes 0..7 = 0 */
        /* Ciphertext length (bits) in bytes 8..15, big-endian */
        len_block[8]  = (uint8_t)(c_bits >> 56);
        len_block[9]  = (uint8_t)(c_bits >> 48);
        len_block[10] = (uint8_t)(c_bits >> 40);
        len_block[11] = (uint8_t)(c_bits >> 32);
        len_block[12] = (uint8_t)(c_bits >> 24);
        len_block[13] = (uint8_t)(c_bits >> 16);
        len_block[14] = (uint8_t)(c_bits >> 8);
        len_block[15] = (uint8_t)(c_bits);
        ghash_update_block(ctx->ghash_acc, len_block, ctx->ghash_h);

        /* Encrypt J0 = IV || 0x00000001 to get the tag mask */
        /* Reuse AES encrypt inline — same key schedule as update */
        static const uint8_t sbox[256] = {
            0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
            0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
            0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
            0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
            0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
            0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
            0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
            0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
            0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
            0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
            0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
            0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
            0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
            0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
            0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
            0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
        };
        static const uint8_t rcon_f[10] = {
            0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1b, 0x36
        };

        #define XTIME_F(x) ((uint8_t)(((x) << 1) ^ ((((x) >> 7) & 1) * 0x1b)))

        uint8_t rk[240];
        memcpy(rk, ctx->key, 32);
        for (int i = 8; i < 60; i++) {
            uint8_t t[4];
            memcpy(t, &rk[(i - 1) * 4], 4);
            if (i % 8 == 0) {
                uint8_t tmp = t[0];
                t[0] = sbox[t[1]] ^ rcon_f[i / 8 - 1];
                t[1] = sbox[t[2]];
                t[2] = sbox[t[3]];
                t[3] = sbox[tmp];
            } else if (i % 8 == 4) {
                t[0] = sbox[t[0]]; t[1] = sbox[t[1]];
                t[2] = sbox[t[2]]; t[3] = sbox[t[3]];
            }
            for (int j = 0; j < 4; j++)
                rk[i * 4 + j] = rk[(i - 8) * 4 + j] ^ t[j];
        }

        /* J0 = IV || 0x00000001 */
        uint8_t j0[16];
        memcpy(j0, ctx->iv, 12);
        j0[12] = 0; j0[13] = 0; j0[14] = 0; j0[15] = 1;

        /* AES encrypt J0 */
        for (int j = 0; j < 16; j++) j0[j] ^= rk[j];
        for (int round = 1; round <= 14; round++) {
            for (int j = 0; j < 16; j++) j0[j] = sbox[j0[j]];
            uint8_t tmp;
            tmp = j0[1]; j0[1] = j0[5]; j0[5] = j0[9]; j0[9] = j0[13]; j0[13] = tmp;
            tmp = j0[2]; j0[2] = j0[10]; j0[10] = tmp;
            tmp = j0[6]; j0[6] = j0[14]; j0[14] = tmp;
            tmp = j0[15]; j0[15] = j0[11]; j0[11] = j0[7]; j0[7] = j0[3]; j0[3] = tmp;
            if (round < 14) {
                for (int col = 0; col < 4; col++) {
                    int c = col * 4;
                    uint8_t a0 = j0[c], a1 = j0[c+1], a2 = j0[c+2], a3 = j0[c+3];
                    uint8_t x = a0 ^ a1 ^ a2 ^ a3;
                    j0[c]   ^= XTIME_F(a0 ^ a1) ^ x;
                    j0[c+1] ^= XTIME_F(a1 ^ a2) ^ x;
                    j0[c+2] ^= XTIME_F(a2 ^ a3) ^ x;
                    j0[c+3] ^= XTIME_F(a3 ^ a0) ^ x;
                }
            }
            for (int j = 0; j < 16; j++) j0[j] ^= rk[round * 16 + j];
        }

        #undef XTIME_F

        /* tag = GHASH_acc XOR AES_K(J0) */
        for (int i = 0; i < 16; i++)
            ctx->tag[i] = ctx->ghash_acc[i] ^ j0[i];

        secure_zero(rk, sizeof(rk));
    }

    /* Verify authentication tag using constant-time comparison. */
    volatile uint8_t diff = 0;
    for (size_t i = 0; i < EOS_AES_TAG_SIZE; i++) {
        diff |= ctx->tag[i] ^ expected_tag[i];
    }

    int result = (diff == 0) ? EOS_OK : EOS_ERR_DECRYPT;

    eos_fw_decrypt_cleanup(ctx);
    return result;
}

void eos_fw_decrypt_cleanup(eos_fw_decrypt_ctx_t *ctx)
{
    if (!ctx) return;
    secure_zero(ctx, sizeof(*ctx));
}
