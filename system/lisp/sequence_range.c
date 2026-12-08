/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lisp.h"

#include <string.h>

static bool index_word(LispWorld *world, LispValue value, uint32_t *word)
{
    if ((value & 3u) != 0) {
        lisp_error(world, "type-error: expected a fixnum range index or count");
        return false;
    }
    int32_t index = lisp_number(value);
    if (index < 0) {
        lisp_error(world, "index-error: negative sequence range");
        return false;
    }
    *word = (uint32_t)index;
    return true;
}

static LispValue *checked_range(LispWorld *world, LispValue value, uint32_t kind,
                                LispValue start, uint32_t count, uint32_t *offset)
{
    LispValue *sequence = lisp_object(world, value, kind);
    if (sequence == NULL) {
        lisp_error(world, "type-error: wrong sequence type for range operation");
        return NULL;
    }
    if (!index_word(world, start, offset)) {
        return NULL;
    }
    if (*offset > sequence[0] || count > sequence[0] - *offset) {
        lisp_error(world, "index-error: sequence range is out of bounds");
        return NULL;
    }
    return &sequence[1];
}

/* Tagged slots in an existing vector must use the write barrier, even on v5.1.
 * Direction is computed from byte addresses to avoid unrelated pointer ordering. */
static void copy_values(LispWorld *world, LispValue *dst, const LispValue *src, uint32_t count)
{
    uintptr_t d = (uintptr_t)dst;
    uintptr_t s = (uintptr_t)src;
    if (d > s && d - s < count * sizeof(*src)) {
        while (count > 0) {
            count--;
            lisp_store(world, &dst[count], src[count]);
        }
    } else {
        for (uint32_t i = 0; i < count; i++) {
            lisp_store(world, &dst[i], src[i]);
        }
    }
}

static void copy_range(LispWorld *world, uint32_t kind, LispValue *dst, uint32_t d,
                       const LispValue *src, uint32_t s, uint32_t count)
{
    if (kind == LISP_BYTES) {
        /* The profiled libc memmove takes MOVEW when both ends share an alignment and MOVEB
         * otherwise, in the right direction for an overlap, and stays scalar for short copies
         * and for the data-stack homes. */
        memmove((uint8_t *)dst + d, (const uint8_t *)src + s, count);
    } else if (kind == LISP_STRING) {
#if __CONS32_PROFILE__
        __builtin_movew(dst + d, src + s, count);
#else
        memmove(dst + d, src + s, count * sizeof(*src));
#endif
    } else {
        copy_values(world, dst + d, src + s, count);
    }
}

static bool fill_range(LispWorld *world, uint32_t kind, LispValue *dst, uint32_t offset,
                       LispValue value, uint32_t count)
{
    if (kind == LISP_BYTES) {
        if ((value & 3u) != 0 || lisp_number(value) < 0 || lisp_number(value) > 255) {
            lisp_error(world, "type-error: expected a byte value");
            return false;
        }
        /* The profiled libc memset fills the aligned middle with FILLW. */
        memset((uint8_t *)dst + offset, lisp_number(value), count);
    } else if (kind == LISP_STRING) {
        if (!lisp_is_char(value)) {
            lisp_error(world, "type-error: expected a character");
            return false;
        }
#if __CONS32_PROFILE__
        __builtin_fillw(dst + offset, value >> 6, count);
#else
        for (uint32_t i = 0; i < count; i++) {
            dst[offset + i] = value >> 6;
        }
#endif
    } else {
        for (uint32_t i = 0; i < count; i++) {
            lisp_store(world, &dst[offset + i], value);
        }
    }
    return true;
}

LispValue lisp_sequence_range(LispWorld *world, const char *name, LispValue args)
{
    bool fill = name[0] == 'F';
    uint32_t kind = name[5] == 'B' ? LISP_BYTES : name[5] == 'S' ? LISP_STRING : LISP_VECTOR;
    LispValue dst, start, value, source_start, amount;
    uint32_t count, d, s;

    if (!lisp_take(world, &args, &dst) || !lisp_take(world, &args, &start) ||
        !lisp_take(world, &args, &value) || (!fill && !lisp_take(world, &args, &source_start)) ||
        !lisp_take(world, &args, &amount) || args != LISP_NIL) {
        return lisp_error(world, "program-error: incorrect sequence range arity");
    }
    if (!index_word(world, amount, &count)) {
        return LISP_NIL;
    }
    LispValue *target = checked_range(world, dst, kind, start, count, &d);
    if (target == NULL) {
        return LISP_NIL;
    }
    if (fill) {
        return fill_range(world, kind, target, d, value, count) ? dst : LISP_NIL;
    }
    const LispValue *source = checked_range(world, value, kind, source_start, count, &s);
    if (source == NULL) {
        return LISP_NIL;
    }
    copy_range(world, kind, target, d, source, s, count);
    return dst;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
