/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"
#include "source.h"

/* Distinguish occurrences by cons identity. For an excessive argument count,
 * the first extra operand has its own source cell even if it is an interned atom. */
static LispValue arity_site(LispWorld *world, LispValue args)
{
    LispValue forms, low, high, ignored;
    if (!lisp_take(world, &args, &forms) || !lisp_take(world, &args, &low) ||
        !lisp_take(world, &args, &high)) {
        return LISP_NIL;
    }
    if ((high & 3u) == 0) {
        uint32_t count;
        if (!lisp_list_length(world, forms, &count) || count <= (uint32_t)lisp_number(high)) {
            return LISP_NIL;
        }
        for (int i = 0; i < lisp_number(high); i++) {
            if (!lisp_take(world, &forms, &ignored)) {
                return LISP_NIL;
            }
        }
        return forms;
    }
    /* Some checks validate an atom where a list was expected. The compiler
     * supplies its enclosing source cell after the diagnostic category. */
    if (lisp_take(world, &args, &ignored) && lisp_take(world, &args, &ignored)) {
        return ignored;
    }
    return forms;
}

static LispValue primitive_site(LispWorld *world, const LispFrame *frame)
{
    LispValue callee = frame->slots[0], args = frame->slots[1], site;
    if (lisp_named(world, callee, "%CC-ARITY")) {
        return arity_site(world, args);
    }
    if ((lisp_named(world, callee, "%CC-ERROR") || lisp_named(world, callee, "%CC-BINDING-NAME")) &&
        lisp_take(world, &args, &site) && lisp_take(world, &args, &site)) {
        return site;
    }
    return LISP_NIL;
}

const char *lisp_compiler_fault_position(LispWorld *world, const LispProcess *process,
                                         LispPositionLookup lookup, void *context)
{
    const LispFrame *child = NULL;
    for (const LispFrame *frame = process->frame; frame; child = frame, frame = frame->caller) {
        LispValue site = LISP_NIL;
        if (frame->kind == FRAME_APPLY) {
            site = primitive_site(world, frame);
        } else if (frame->kind == FRAME_MACROEXPAND || frame->kind == FRAME_EVAL) {
            site = frame->slots[0];
        } else if (frame->kind == FRAME_NATIVE && child && child->return_slot != LISP_NO_SLOT &&
                   frame->argument_count >= 2) {
            /* The suspended caller retains the arguments of the active compiler
             * call. Walk out through generated macro code to the user's form. */
            LispValue fn = frame->slots[frame->call_function];
            if (lisp_named(world, fn, "%CC-EXPR") || lisp_named(world, fn, "%CC-TEST") ||
                lisp_named(world, fn, "%CC-CORE-EXPR") || lisp_named(world, fn, "%CC-BODY")) {
                site = frame->slots[frame->first_argument + 1];
            }
        }
        if (site != LISP_NIL) {
            const char *at = lookup(context, site);
            if (at) {
                return at;
            }
        }
    }
    return NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
