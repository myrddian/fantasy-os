/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <string.h>

void *cons32_scalar_copy(void *dst, const void *src, size_t length);
void *cons32_scalar_move(void *dst, const void *src, size_t length);
void *cons32_scalar_fill(void *dst, int value, size_t length);

/* Aligned crossover points, the shortest lengths from which the block path costs fewer guest
 * edges than the scalar one, as make bench-libc-profile prints them (ADR 0029). */
#define COPY_MIN 40u
#define OVERLAP_MIN 16u
#define FILL_MIN 24u

/* Block operations exclude live data-stack homes. Keep the entire reserved
 * data-stack interval on the scalar path, including homes pushed by the call.
 * Normal C locals live on the return stack and may still use the block path. */
static int ordinary_range(uint32_t address, size_t length, uint32_t ram,
                          uint32_t ds_limit, uint32_t ds_base)
{
    return address < ram && length <= ram - address &&
           (address >= ds_base || (address < ds_limit && length <= ds_limit - address));
}

static int can_copy(const void *dst, const void *src, size_t length)
{
    uint32_t ram = *CONS32_RAM_SIZE;
    uint32_t limit = __builtin_rdctx(2);
    uint32_t base = __builtin_rdctx(3);

    return ordinary_range((uint32_t)dst, length, ram, limit, base) &&
           ordinary_range((uint32_t)src, length, ram, limit, base);
}

static void forward(unsigned char *dst, const unsigned char *src, size_t length)
{
    if ((((uint32_t)dst ^ (uint32_t)src) & 3u) != 0) {
        __builtin_moveb(dst, src, length);
        return;
    }
    while (((uint32_t)dst & 3u) != 0) {
        *dst++ = *src++;
        length--;
    }
    __builtin_movew((uint32_t *)dst, (const uint32_t *)src, length / 4u);
    size_t middle = length & ~3u;
    for (size_t i = middle; i < length; i++) {
        dst[i] = src[i];
    }
}

static void backward(unsigned char *dst, const unsigned char *src, size_t length)
{
    if ((((uint32_t)dst ^ (uint32_t)src) & 3u) != 0) {
        __builtin_moveb(dst, src, length);
        return;
    }
    while ((((uint32_t)dst + length) & 3u) != 0) {
        length--;
        dst[length] = src[length];
    }
    size_t head = (0u - (uint32_t)dst) & 3u;
    __builtin_movew((uint32_t *)(dst + head), (const uint32_t *)(src + head),
                    (length - head) / 4u);
    while (head != 0) {
        head--;
        dst[head] = src[head];
    }
}

void *memcpy(void *dst, const void *src, size_t length)
{
    if (length < COPY_MIN || !can_copy(dst, src, length)) {
        return cons32_scalar_copy(dst, src, length);
    }
    forward(dst, src, length);
    return dst;
}

void *memmove(void *dst, const void *src, size_t length)
{
    uint32_t d = (uint32_t)dst;
    uint32_t s = (uint32_t)src;

    if (length == 0) {
        return dst;
    }
    int reverse = d > s && d - s < length;
    if (length < (reverse ? OVERLAP_MIN : COPY_MIN) || !can_copy(dst, src, length)) {
        return cons32_scalar_move(dst, src, length);
    }
    if (d == s) {
        return dst;
    }
    if (reverse) {
        backward(dst, src, length);
    } else {
        forward(dst, src, length);
    }
    return dst;
}

void *memset(void *dst, int value, size_t length)
{
    unsigned char *d = dst;
    unsigned char byte = (unsigned char)value;

    if (length < FILL_MIN || !ordinary_range((uint32_t)dst, length, *CONS32_RAM_SIZE,
                                              __builtin_rdctx(2), __builtin_rdctx(3))) {
        return cons32_scalar_fill(dst, value, length);
    }
    while (((uint32_t)d & 3u) != 0) {
        *d++ = byte;
        length--;
    }
    __builtin_fillw((uint32_t *)d, byte * 0x01010101u, length / 4u);
    size_t middle = length & ~3u;
    for (size_t i = middle; i < length; i++) {
        d[i] = byte;
    }
    return dst;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
