// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file libc_min.c
 * @brief Stage-0's own memcpy and memset.
 *
 * Stage-0 has a 16 KiB flash region on stm32f4 and the core code it links
 * calls memcpy/memset. Without this file the linker takes them from
 * newlib, whose Cortex-M versions are written for speed: 308 and 162
 * bytes (arm-none-eabi-gcc 13.2.1, newlib 4.4.0). The two loops below are
 * 28 and 16 bytes. A definition in one of the image's own objects is
 * resolved before the C library archive is searched, so newlib's copies
 * are no longer pulled in.
 *
 * Cost: one byte per iteration instead of word-at-a-time. Stage-0 copies
 * and clears small structures (headers, digests, the boot-control block,
 * hash block buffers); nothing here is on a path whose time has been
 * measured on hardware.
 *
 * This file is linked into stage-0 only. Stage-1 keeps the C library's
 * versions.
 */

#include <stddef.h>

/* A compiler may recognise each loop below as "a memcpy" / "a memset" and
 * replace it with a call to that function -- which is the function being
 * defined. The stage-0 target is already built with
 * -fno-tree-loop-distribute-patterns (CMakeLists.txt); the attribute keeps
 * the guarantee with the code it protects. */
#if defined(__clang__)
#define EBLDR_NO_SELF_CALL(fn) __attribute__((no_builtin(fn)))
#elif defined(__GNUC__)
#define EBLDR_NO_SELF_CALL(fn) \
    __attribute__((optimize("no-tree-loop-distribute-patterns")))
#else
#define EBLDR_NO_SELF_CALL(fn)
#endif

EBLDR_NO_SELF_CALL("memcpy")
void *memcpy(void *dst, const void *src, size_t n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;

    while (n--)
        *d++ = *s++;
    return dst;
}

EBLDR_NO_SELF_CALL("memset")
void *memset(void *dst, int c, size_t n)
{
    unsigned char *d = dst;

    while (n--)
        *d++ = (unsigned char)c;
    return dst;
}
