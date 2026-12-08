/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "heap.h"
#include "hash.h"

static void header_layout(LispCollector *gc, uint32_t kind)
{
    switch (kind) {
    case LISP_SYMBOL:
        gc->shape = TRACE_SYMBOL;
        gc->fields = 5;
        break;
    case LISP_VECTOR:
        gc->fields = gc->trace[0];
        gc->trace++;
        break;
    case LISP_CLOSURE:
    case LISP_STRUCT:
        gc->shape = TRACE_GAP;
        gc->fields = gc->trace[1] + 1u;
        break;
    case LISP_HASH:
        gc->trace += LISP_HASH_HEAD;
        gc->fields = LISP_HASH_BUCKETS - LISP_HASH_HEAD + 1u;
        break;
    case LISP_NATIVE_CODE:
        /* Constants, lambda list and templates follow six raw descriptor words. */
        gc->trace += 6;
        gc->fields = 3;
        break;
    case LISP_STRUCT_DESCRIPTOR:
    case LISP_CONDITION:
    case LISP_INTERPRETED_BODY:
        gc->fields = 3;
        break;
    case LISP_CELL:
    case LISP_BUILTIN:
    case LISP_METHOD_BODY:
        gc->fields = 1;
        break;
    default:
        break;
    }
}

void lisp_gc_trace_start(LispWorld *world, LispCollector *gc)
{
    gc->field = 0;
    gc->fields = 0;
    gc->shape = TRACE_LINEAR;
    if ((gc->object & 7u) == 1u) {
        gc->trace = lisp_pair(world, gc->object);
        gc->fields = gc->trace != NULL ? 2u : 0;
        return;
    }
    const LispValue *record = lisp_object_record(world, gc->object);
    if (record != NULL) {
        gc->trace = record + 2;
        header_layout(gc, record[0] & 255u);
    }
}

bool lisp_gc_trace_step(LispWorld *world, LispCollector *gc)
{
    if (gc->field == gc->fields) {
        return false;
    }
    uint32_t field = gc->field++;
    if (gc->shape == TRACE_SYMBOL) {
        static const uint8_t fields[] = {
            LISP_SYM_NAME, LISP_SYM_VALUE, LISP_SYM_FUNCTION, LISP_SYM_MACRO, LISP_SYM_PROPERTIES
        };
        field = fields[field];
    } else if (gc->shape == TRACE_GAP && field != 0) {
        field++;
    }
    lisp_gc_shade(world, gc->trace[field]);
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
