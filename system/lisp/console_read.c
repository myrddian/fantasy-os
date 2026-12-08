/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "console_read.h"
#include "output.h"

#include <kernel.h>

void lisp_read_primitive(LispWorld *world, LispProcess *process, LispFrame *frame, LispValue args)
{
    LispValue source = LISP_TRUE, rest = args;
    if (rest != LISP_NIL && (!lisp_take(world, &rest, &source) || rest != LISP_NIL)) {
        lisp_error(world, "program-error: READ expects at most one source");
        return;
    }
    if (source != LISP_TRUE) {
        LispValue form = lisp_console_op(world, "READ", args);
        lisp_return_frame(world, process, form);
        return;
    }
    if (process->id != 0 || world->root_count != 0) {
        lisp_error(world, "control-error: console READ requires the foreground process");
        return;
    }
    LispValue buffer = lisp_alloc(world, LISP_BYTES, 1u + LISP_LINE / 4u);
    LispValue *payload = lisp_object(world, buffer, LISP_BYTES);
    if (payload != NULL) {
        payload[0] = LISP_LINE;
        lisp_frame_begin(world, frame, FRAME_CONSOLE_READ, buffer, LISP_NIL);
    }
}

void lisp_read_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    if (!KeyAvail()) {
        process->state = LISP_WAIT_CONSOLE;
        return;
    }
    LispValue *buffer = lisp_object(world, frame->slots[0], LISP_BYTES);
    if (buffer == NULL) {
        lisp_error(world, "program-error: missing console read buffer");
        return;
    }
    char *text = (char *)(buffer + 1);
    int32_t next = GetChar();
    if (next == '\r' || next == '\n') {
        text[frame->index] = 0;
        LispValue result;
        if (lisp_read(world, text, &result)) {
            lisp_return_frame(world, process, result);
        }
        return;
    }
    char bytes[4];
    uint32_t count = next >= ' ' ? lisp_utf8_encode((uint32_t)next, bytes) : 0;
    if (count == 0 || count > LISP_LINE - 1u - frame->index) {
        lisp_error(world, "reader-error: invalid or oversized console input");
        return;
    }
    for (uint32_t i = 0; i < count; i++) {
        text[frame->index++] = bytes[i];
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
