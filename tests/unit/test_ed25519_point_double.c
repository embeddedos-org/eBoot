// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_ed25519_point_double.c
 * @brief point_double() is the same point as point_add(p, p), and fe_sq(a)
 *        is bit-for-bit fe_mul(a, a).
 *
 * fe_sq() computes each cross product once and doubles it. The column sums
 * are the same integers as fe_mul(o, a, a), so the limbs must match exactly,
 * not just mod p: checked for reduced elements, for the unreduced sums and
 * differences fe_add()/fe_sub() hand to a multiplication (negative limbs
 * included), for the extremes of that range, and in place (o == a).
 *
 * scalarmult() doubles its accumulator with point_double() (4M + 4S) instead
 * of point_add(r, r) (9M). The two give different projective coordinates for
 * the same affine point, so this suite compares encodings: for multiples of
 * the base point (whose Z and T are no longer 1 after the first addition),
 * for the identity, and for the small-order points a hostile public key can
 * name. test_ed25519 and test_ed25519_contract then show the verification
 * results did not change.
 *
 * The functions are file-static, so the suite includes
 * core/ed25519_verify.c as one translation unit. It links eboot_core only for
 * SHA-512; the library's own ed25519_verify.o is never pulled in, because
 * nothing here leaves a symbol of it unresolved.
 */

#include "../../core/ed25519_verify.c"

#include <stdio.h>
#include <stdlib.h>

static int failures;

static void check(int cond, const char *what, int i)
{
    if (!cond) {
        printf("  [FAIL] %s (step %d)\n", what, i);
        failures++;
    }
}

static void copy_point(gf dst[4], gf src[4])
{
    for (int i = 0; i < 4; i++)
        fe_copy16(dst[i], src[i]);
}

static uint64_t rng_state = 0x9e3779b97f4a7c15ull;

static uint64_t next_rand(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return rng_state;
}

/* A limb in [-(2^bits - 1), 2^bits - 1]. */
static int64_t rand_limb(int bits)
{
    int64_t mag = (int64_t)(next_rand() & (((uint64_t)1 << bits) - 1));
    return (next_rand() & 1) ? -mag : mag;
}

static int same_fe(const gf x, const gf y)
{
    for (int i = 0; i < 16; i++)
        if (x[i] != y[i])
            return 0;
    return 1;
}

static void check_fe_sq(void)
{
    /* A reduced element (16-bit, non-negative limbs), and the sums and
     * differences of up to four of them that reach a multiplication. */
    static const int widths[] = { 16, 17, 18 };
    for (size_t w = 0; w < sizeof(widths) / sizeof(widths[0]); w++) {
        for (int n = 0; n < 20000; n++) {
            gf a, want, got, inplace;
            for (int i = 0; i < 16; i++) {
                a[i] = rand_limb(widths[w]);
                if (widths[w] == 16 && a[i] < 0)
                    a[i] = -a[i];
            }
            fe_mul(want, a, a);
            fe_sq(got, a);
            fe_copy16(inplace, a);
            fe_sq(inplace, inplace);
            check(same_fe(want, got) && same_fe(want, inplace),
                  "fe_sq == fe_mul(a, a)", n);
        }
    }

    static const int64_t fills[] = { 0, 1, 0xffff, -0xffff, 0x3ffff, -0x3ffff };
    for (size_t f = 0; f < sizeof(fills) / sizeof(fills[0]); f++) {
        gf a, want, got;
        for (int i = 0; i < 16; i++) a[i] = fills[f];
        fe_mul(want, a, a);
        fe_sq(got, a);
        check(same_fe(want, got), "fe_sq == fe_mul(a, a) at an extreme", (int)f);
    }
}

/* Doubling p both ways must encode identically. */
static int doubles_agree(gf p[4])
{
    gf via_add[4], via_double[4];
    uint8_t ea[32], ed[32];

    copy_point(via_add, p);
    copy_point(via_double, p);
    point_add(via_add, (const gf *)via_add);
    point_double(via_double);
    point_pack(ea, via_add);
    point_pack(ed, via_double);
    return memcmp(ea, ed, sizeof(ea)) == 0;
}

int main(void)
{
    printf("=== Ed25519: dedicated point doubling and field squaring ===\n");

    check_fe_sq();

    /* Multiples of B: P_1 = B, P_{i+1} = P_i + B, and also repeated
     * doubling, so inputs arrive with every kind of projective scaling. */
    gf base[4], p[4], d[4];
    fe_copy16(base[0], BX);
    fe_copy16(base[1], BY);
    fe_copy16(base[2], gf1);
    fe_mul(base[3], BX, BY);
    copy_point(p, base);
    copy_point(d, base);
    for (int i = 0; i < 512; i++) {
        check(doubles_agree(p), "[i]B doubled", i);
        check(doubles_agree(d), "[2^i]B doubled", i);
        point_add(p, (const gf *)base);
        point_double(d);
    }

    /* The identity (0 : 1 : 1 : 0). */
    gf id[4];
    fe_set0(id[0]);
    fe_copy16(id[1], gf1);
    fe_copy16(id[2], gf1);
    fe_set0(id[3]);
    check(doubles_agree(id), "identity doubled", 0);

    /* Points of small order, as unpackneg() decodes them from a key. */
    static const uint8_t small_order[][32] = {
        { 0x01 },                                   /* identity */
        { 0xec, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
          0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
          0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
          0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f }, /* order 2 */
        { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
          0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
          0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
          0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80 }, /* order 4 */
        { 0x26, 0xe8, 0x95, 0x8f, 0xc2, 0xb2, 0x27, 0xb0,
          0x45, 0xc3, 0xf4, 0x89, 0xf2, 0xef, 0x98, 0xf0,
          0xd5, 0xdf, 0xac, 0x05, 0xd3, 0xc6, 0x33, 0x39,
          0xb1, 0x38, 0x02, 0x88, 0x6d, 0x53, 0xfc, 0x05 }, /* order 8 */
        { 0xc7, 0x17, 0x6a, 0x70, 0x3d, 0x4d, 0xd8, 0x4f,
          0xba, 0x3c, 0x0b, 0x76, 0x0d, 0x10, 0x67, 0x0f,
          0x2a, 0x20, 0x53, 0xfa, 0x2c, 0x39, 0xcc, 0xc6,
          0x4e, 0xc7, 0xfd, 0x77, 0x92, 0xac, 0x03, 0x7a }, /* order 8 */
    };
    int decoded = 0;
    for (size_t i = 0; i < sizeof(small_order) / sizeof(small_order[0]); i++) {
        gf q[4];
        if (unpackneg(q, small_order[i]) != EOS_OK)
            continue;
        decoded++;
        for (int k = 0; k < 4; k++) {          /* walk its whole orbit */
            check(doubles_agree(q), "small-order point doubled", (int)i);
            point_double(q);
        }
    }
    check(decoded >= 4, "small-order encodings decode", decoded);

    /* scalarmult() itself against a ladder built only from point_add. */
    static const uint8_t scalars[][32] = {
        { 0x01 }, { 0x02 }, { 0x08 },
        { 0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58,
          0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
          0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
          0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10 }, /* L */
        { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
          0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
          0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
          0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff },
    };
    for (size_t i = 0; i < sizeof(scalars) / sizeof(scalars[0]); i++) {
        gf r[4], q[4], acc[4], run[4];
        uint8_t got[32], want[32];

        copy_point(q, base);
        scalarmult(r, q, scalars[i]);
        point_pack(got, r);

        /* Plain double-and-add with point_add only. */
        copy_point(run, base);
        copy_point(acc, id);
        for (int bit = 0; bit < 256; bit++) {
            if ((scalars[i][bit / 8] >> (bit & 7)) & 1)
                point_add(acc, (const gf *)run);
            point_add(run, (const gf *)run);
        }
        point_pack(want, acc);
        check(memcmp(got, want, 32) == 0, "scalarmult matches add-only ladder",
              (int)i);
    }

    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}
