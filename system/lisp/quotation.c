/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"

enum QuotePhase { QUOTE_BEGIN, QUOTE_VALUE, QUOTE_WRAP, QUOTE_HEAD, QUOTE_TAIL };

static LispValue quotation_operand(LispWorld *world, LispValue arguments)
{
    LispValue operand;
    if (!lisp_take(world, &arguments, &operand) || arguments != LISP_NIL) {
        return lisp_error(world, "program-error: malformed quasiquotation");
    }
    return operand;
}

static LispValue copy_splice(LispWorld *world, LispValue list, LispValue tail)
{
    uint32_t count;
    if (!lisp_list_length(world, list, &count)) {
        return lisp_error(world, "type-error: splice requires a proper list");
    }
    if (count == 0 || !lisp_reserve(world, count, 0)) {
        return world->error == NULL ? tail : LISP_NIL;
    }
    LispValue head = LISP_NIL;
    LispValue *link = &head;
    LispValue item;
    while (lisp_take(world, &list, &item)) {
        lisp_store(world, link, lisp_cons(world, item, LISP_NIL));
        link = lisp_pair(world, *link) + 1;
    }
    lisp_store(world, link, tail);
    return head;
}

static void quoted_child(LispWorld *world, LispProcess *process, LispFrame *owner,
                         LispValue form, uint32_t level)
{
    LispFrame *child = lisp_push_form(world, process, FRAME_QUOTE, form, owner->slots[1]);
    if (child != NULL) {
        child->mode = level;
        child->index = owner->index + 1u;
    }
}

static void quote_operator(LispWorld *world, LispProcess *process, LispFrame *frame,
                           const LispValue *pair, bool nested, bool splice)
{
    LispValue operand = quotation_operand(world, pair[1]);
    if (world->error != NULL) {
        return;
    }
    if (frame->mode == 1u && !nested) {
        if (splice) {
            lisp_error(world, "program-error: splice requires a list context");
            return;
        }
        frame->phase = QUOTE_VALUE;
        lisp_push_eval(world, process, operand, frame->slots[1]);
    } else {
        lisp_store(world, &frame->slots[2], pair[0]);
        frame->phase = QUOTE_WRAP;
        quoted_child(world, process, frame, operand, nested ? frame->mode + 1u : frame->mode - 1u);
    }
}

static void quote_begin(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    if (frame->index >= LISP_DEPTH) {
        lisp_error(world, "storage-condition: quasiquote nesting limit");
        return;
    }
    const LispValue *pair = lisp_pair(world, frame->slots[0]);
    if (pair == NULL) {
        lisp_return_frame(world, process, frame->slots[0]);
        return;
    }
    bool nested = lisp_named(world, pair[0], "QUASIQUOTE");
    bool unquote = lisp_named(world, pair[0], "UNQUOTE");
    bool splice = lisp_named(world, pair[0], "UNQUOTE-SPLICING");
    if (nested || unquote || splice) {
        quote_operator(world, process, frame, pair, nested, splice);
        return;
    }
    frame->phase = QUOTE_HEAD;
    lisp_store(world, &frame->slots[3], pair[1]);
    const LispValue *head = lisp_pair(world, pair[0]);
    if (frame->mode == 1u && head != NULL && lisp_named(world, head[0], "UNQUOTE-SPLICING")) {
        frame->limit = 1;
        LispValue operand = quotation_operand(world, head[1]);
        if (world->error == NULL) {
            lisp_push_eval(world, process, operand, frame->slots[1]);
        }
    } else {
        quoted_child(world, process, frame, pair[0], frame->mode);
    }
}

void lisp_quote_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    switch (frame->phase) {
    case QUOTE_BEGIN:
        quote_begin(world, process, frame);
        return;
    case QUOTE_VALUE:
        lisp_return_frame(world, process, frame->value);
        return;
    case QUOTE_WRAP:
        if (lisp_reserve(world, 2, 0)) {
            LispValue inner = lisp_cons(world, frame->value, LISP_NIL);
            lisp_return_frame(world, process, lisp_cons(world, frame->slots[2], inner));
        }
        return;
    case QUOTE_HEAD:
        lisp_store(world, &frame->slots[2], frame->value);
        frame->phase = QUOTE_TAIL;
        quoted_child(world, process, frame, frame->slots[3], frame->mode);
        return;
    default: {
        LispValue result = frame->limit != 0
            ? copy_splice(world, frame->slots[2], frame->value)
            : lisp_cons(world, frame->slots[2], frame->value);
        lisp_return_frame(world, process, result);
        return;
    }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
