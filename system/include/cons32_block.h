/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_BLOCK_H
#define CONS32_BLOCK_H

/* The rectangle operations of ADR 0029 as plain C functions, for C and HolyC32 programs. Programs
 * reach MOVER, FILLR and MOVEK only through this header; it alone names their builtins
 * (spec/lang/c-builtins-v1.md#rectangles). The descriptor's rules, its validation (trap 15) and
 * its progress are in spec/isa/native-v6.md#rectangle-operations.
 *
 * A Cons32Rect is the 8-word descriptor, word for word. It must be word-aligned and in RAM, and
 * an operation writes words 0, 1, 5 and 6 back as it goes, so set it up again before reusing it.
 * Neither rectangle may meet the descriptor, the other rectangle (with unequal strides, their
 * spans may not meet), the live data-stack homes or the running instruction. A local Cons32Rect
 * lives on the return stack and is fine. */

#include <stdint.h>

typedef struct Cons32Rect {
    uint32_t dst;        /* word 0: the destination address of the next unit */
    uint32_t src;        /* word 1: the source address, or for a fill the value in bits 7:0 */
    uint32_t dst_stride; /* word 2: destination bytes from one row to the next */
    uint32_t src_stride; /* word 3: source bytes from one row to the next, unused by a fill */
    uint32_t width;      /* word 4: bytes in each row */
    uint32_t rows;       /* word 5: rows remaining */
    uint32_t done;       /* word 6: bytes done in the current row, 0 to start */
    uint32_t key;        /* word 7: the transparent byte of a keyed copy, in bits 7:0 */
} Cons32Rect;

/* Sets words 0 to 6 for a whole rectangle and leaves the key alone. A fill then sets src to its
 * value. */
static inline void cons32_rect_set(Cons32Rect *r, void *dst, const void *src, uint32_t dst_stride,
                                   uint32_t src_stride, uint32_t width, uint32_t rows)
{
    r->dst = (uint32_t)dst;
    r->src = (uint32_t)src;
    r->dst_stride = dst_stride;
    r->src_stride = src_stride;
    r->width = width;
    r->rows = rows;
    r->done = 0;
}

/* Each returns 0 when the rectangle is done, or after a flagged device refusal the units still
 * outstanding: words on the word path, bytes otherwise. */

static inline int32_t cons32_copy_rect(Cons32Rect *r)
{
    return (int32_t)__builtin_mover(r);
}

static inline int32_t cons32_fill_rect(Cons32Rect *r)
{
    return (int32_t)__builtin_fillr(r);
}

/* Copies every source byte except those equal to the key. */
static inline int32_t cons32_copy_rect_key(Cons32Rect *r)
{
    return (int32_t)__builtin_movek(r);
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
