/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"

#include <stdlib.h>

/* Keep the checked names and initializers in source order. The plan holds the tagged
 * roots for the raw identities used by parallel LET's duplicate check. */
bool lisp_append_binding(LispWorld *world, LispValue *head, LispValue *tail,
                         LispValue name, LispValue init)
{
    if (!lisp_reserve(world, 2, 0)) {
        return false;
    }
    LispValue entry = lisp_cons(world, name, init);
    LispValue node = lisp_cons(world, entry, LISP_NIL);
    if (*head == LISP_NIL) {
        lisp_store(world, head, node);
    } else {
        lisp_store(world, &lisp_pair(world, *tail)[1], node);
    }
    lisp_store(world, tail, node);
    return true;
}

bool lisp_prepare_binding_names(LispWorld *world, LispFrame *frame)
{
    if (frame->limit > 0x0fffffffu) {
        lisp_error(world, "storage-condition: LET binding count");
        return false;
    }
    uint32_t capacity = 2;
    while (capacity < frame->limit * 2u) {
        capacity *= 2u;
    }
    frame->binding_names = malloc(capacity * sizeof(uint32_t));
    if (frame->binding_names == NULL) {
        lisp_error(world, "storage-condition: cannot allocate LET names");
        return false;
    }
    frame->binding_capacity = capacity;
    return true;
}

bool lisp_clear_binding_names(LispFrame *frame)
{
    /* Initialize a fixed number of entries per continuation. */
    for (uint32_t i = 0; i < 8u && frame->index < frame->binding_capacity; i++) {
        frame->binding_names[frame->index++] = 0;
    }
    return frame->index == frame->binding_capacity;
}

void lisp_begin_binding_probe(LispFrame *frame, LispValue name)
{
    frame->binding_probe = ((name >> 3) * 2654435761u) & (frame->binding_capacity - 1u);
}

bool lisp_probe_binding_name(LispWorld *world, LispFrame *frame, LispValue name)
{
    uint32_t index = frame->binding_probe;
    uint32_t previous = frame->binding_names[index];
    if (previous == 0) {
        frame->binding_names[index] = name;
        return true;
    }
    if (previous == name) {
        lisp_error(world, "program-error: duplicate LET binding");
    } else {
        frame->binding_probe = (index + 1u) & (frame->binding_capacity - 1u);
    }
    return false;
}

void lisp_release_binding_names(LispFrame *frame)
{
    free(frame->binding_names);
    frame->binding_names = NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
