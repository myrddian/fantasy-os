/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lisp.h"

#include <string.h>

#if __CONS32_PROFILE__
#include "../include/cons32_block.h"
#endif

/* COPY-BYTE-RECT and FILL-BYTE-RECT: rectangles in byte vectors used as 2D byte arrays, a row
 * every stride bytes from a start index (spec/lang/lisp-v1.md#data-operations-and-arithmetic).
 * The CONS-32 runtime moves them with MOVER, MOVEK and FILLR through cons32_block.h; the host
 * cache builder uses byte loops with the same contract. Every check precedes a mutation, so the
 * instructions' trap 15 cases are Lisp errors here instead. */

#define RECT_MAX_ARGS 9

typedef struct ByteRect {
    uint8_t *base; /* the byte vector's payload */
    uint32_t start, stride;
} ByteRect;

static bool rect_word(LispWorld *world, LispValue value, uint32_t *word)
{
    if ((value & 3u) != 0 || lisp_number(value) < 0) {
        lisp_error(world, "type-error: expected a nonnegative fixnum rectangle field");
        return false;
    }
    *word = (uint32_t)lisp_number(value);
    return true;
}

/* A rectangle of width x rows at start with stride must lie inside the vector. */
static bool rect_area(LispWorld *world, LispValue vector, LispValue start, LispValue stride,
                      uint32_t width, uint32_t rows, ByteRect *rect)
{
    LispValue *bytes = lisp_object(world, vector, LISP_BYTES);
    if (bytes == NULL) {
        lisp_error(world, "type-error: expected a byte vector for a rectangle");
        return false;
    }
    if (!rect_word(world, start, &rect->start) || !rect_word(world, stride, &rect->stride)) {
        return false;
    }
    rect->base = (uint8_t *)&bytes[1];
    if (width == 0 || rows == 0) {
        return true;
    }
    if (rect->stride < width) {
        lisp_error(world, "index-error: rectangle stride is below its width");
        return false;
    }
    uint32_t length = bytes[0];
    if (rect->start > length || width > length - rect->start ||
        rows - 1u > (length - rect->start - width) / rect->stride) {
        lisp_error(world, "index-error: rectangle is out of bounds");
        return false;
    }
    return true;
}

static uint32_t span_end(const ByteRect *rect, uint32_t width, uint32_t rows)
{
    return rect->start + (rows - 1u) * rect->stride + width;
}

/* Rectangles in one vector whose spans meet are copied in address order, as memmove would,
 * which is exact when the strides are equal. */
static bool spans_meet(const ByteRect *d, const ByteRect *s, uint32_t width, uint32_t rows)
{
    return d->base == s->base && d->start < span_end(s, width, rows) &&
           s->start < span_end(d, width, rows);
}

static void copy_bytes(const ByteRect *d, const ByteRect *s, uint32_t width, uint32_t rows,
                       int32_t key)
{
    bool backward = d->base == s->base && d->start > s->start;
    for (uint32_t i = 0; i < rows; i++) {
        uint32_t row = backward ? rows - 1u - i : i;
        uint8_t *to = d->base + d->start + row * d->stride;
        const uint8_t *from = s->base + s->start + row * s->stride;
        for (uint32_t j = 0; j < width; j++) {
            uint32_t column = backward ? width - 1u - j : j;
            if (key < 0 || from[column] != (uint8_t)key) {
                to[column] = from[column];
            }
        }
    }
}

static bool copy_rect(const ByteRect *d, const ByteRect *s, uint32_t width, uint32_t rows,
                      int32_t key)
{
#if __CONS32_PROFILE__
    if (!spans_meet(d, s, width, rows)) {
        Cons32Rect r;
        cons32_rect_set(&r, d->base + d->start, s->base + s->start, d->stride, s->stride, width,
                        rows);
        r.key = (uint32_t)key;
        return (key < 0 ? cons32_copy_rect(&r) : cons32_copy_rect_key(&r)) == 0;
    }
#endif
    copy_bytes(d, s, width, rows, key);
    return true;
}

static bool fill_rect(const ByteRect *d, uint32_t width, uint32_t rows, uint32_t value)
{
#if __CONS32_PROFILE__
    Cons32Rect r;
    cons32_rect_set(&r, d->base + d->start, NULL, d->stride, 0, width, rows);
    r.src = value;
    return cons32_fill_rect(&r) == 0;
#else
    for (uint32_t i = 0; i < rows; i++) {
        memset(d->base + d->start + i * d->stride, (int)value, width);
    }
    return true;
#endif
}

static bool byte_value(LispWorld *world, LispValue value, uint32_t *byte)
{
    if ((value & 3u) != 0 || lisp_number(value) < 0 || lisp_number(value) > 255) {
        lisp_error(world, "type-error: expected a byte value");
        return false;
    }
    *byte = (uint32_t)lisp_number(value);
    return true;
}

/* Copy: dst dst-start dst-stride src src-start src-stride width rows [key]. */
static LispValue copy_op(LispWorld *world, const LispValue *a, uint32_t count)
{
    uint32_t width, rows, key = 0;
    ByteRect d, s;
    if (!rect_word(world, a[6], &width) || !rect_word(world, a[7], &rows) ||
        (count == 9u && !byte_value(world, a[8], &key)) ||
        !rect_area(world, a[0], a[1], a[2], width, rows, &d) ||
        !rect_area(world, a[3], a[4], a[5], width, rows, &s)) {
        return LISP_NIL;
    }
    if (width == 0 || rows == 0) {
        return a[0];
    }
    if (spans_meet(&d, &s, width, rows) && d.stride != s.stride) {
        return lisp_error(world, "index-error: overlapping rectangles need equal strides");
    }
    if (!copy_rect(&d, &s, width, rows, count == 9u ? (int32_t)key : -1)) {
        return lisp_error(world, "program-error: rectangle transfer was refused");
    }
    return a[0];
}

/* Fill: dst start stride value width rows. */
static LispValue fill_op(LispWorld *world, const LispValue *a)
{
    uint32_t width, rows, value;
    ByteRect d;
    if (!rect_word(world, a[4], &width) || !rect_word(world, a[5], &rows) ||
        !byte_value(world, a[3], &value) || !rect_area(world, a[0], a[1], a[2], width, rows, &d)) {
        return LISP_NIL;
    }
    if (width != 0 && rows != 0 && !fill_rect(&d, width, rows, value)) {
        return lisp_error(world, "program-error: rectangle transfer was refused");
    }
    return a[0];
}

LispValue lisp_byte_rect(LispWorld *world, const char *name, LispValue args)
{
    LispValue a[RECT_MAX_ARGS];
    uint32_t count = 0;
    bool fill = name[0] == 'F';
    while (args != LISP_NIL && count < RECT_MAX_ARGS && lisp_take(world, &args, &a[count])) {
        count++;
    }
    if (args != LISP_NIL || (fill ? count != 6u : (count != 8u && count != 9u))) {
        return lisp_error(world, "program-error: incorrect rectangle arity");
    }
    return fill ? fill_op(world, a) : copy_op(world, a, count);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
