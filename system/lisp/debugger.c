/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "debugger.h"
#include "condition.h"

#include <cons32.h>

#define FRAME_DISPLAY_LIMIT 8u
#define RESTART_DISPLAY_LIMIT 8u

static const char *frame_name(LispFrameKind kind)
{
    switch (kind) {
    case FRAME_APPLY:
        return "APPLY";
    case FRAME_CALL:
        return "CALL";
    case FRAME_BODY:
        return "BODY";
    case FRAME_NATIVE:
        return "NATIVE";
    case FRAME_CONDITION_SIGNAL:
        return "SIGNAL";
    case FRAME_CONDITION_SCOPE:
        return "SCOPE";
    default:
        return "EVAL";
    }
}

static void frames(LispWorld *world, LispFrame *frame)
{
    uint32_t depth = 0;
    cons32_puts("Logical frames:\n");
    for (; frame != NULL && depth < FRAME_DISPLAY_LIMIT; frame = frame->caller, depth++) {
        Print("  #%u %s", depth, frame_name(frame->kind));
        if (frame->kind == FRAME_APPLY && frame->slot_count != 0 &&
            lisp_object(world, frame->slots[0], LISP_SYMBOL) != NULL) {
            cons32_putc(' ');
            lisp_print(world, frame->slots[0]);
        } else if (frame->kind == FRAME_NATIVE) {
            Print(" entry %u", frame->continuation);
        }
        cons32_putc('\n');
    }
    if (frame != NULL) {
        cons32_puts("  ...\n");
    }
}

static void restarts(LispWorld *world, const LispProcess *process)
{
    cons32_puts("Restarts: ABORT");
    if (lisp_condition_retry_available(world, process)) {
        cons32_puts(" USE-VALUE");
    }
    uint32_t count = 0;
    for (const LispFrame *frame = process->frame; frame != NULL; frame = frame->caller) {
        if (frame->kind != FRAME_CONDITION_SCOPE || frame->mode != SCOPE_RESTART ||
            lisp_scope_inactive(process->frame, frame)) {
            continue;
        }
        LispValue pending = frame->slots[0], clause, name;
        while (count < RESTART_DISPLAY_LIMIT && lisp_take(world, &pending, &clause)) {
            count++;
            if (lisp_take(world, &clause, &name) && !lisp_named(world, name, "ABORT")) {
                cons32_putc(' ');
                lisp_print(world, name);
            }
        }
    }
    cons32_putc('\n');
}

static const char *skip_blanks(const char *text)
{
    while (*text == ' ' || *text == '\t') {
        text++;
    }
    return text;
}

static bool choose(LispWorld *world, LispProcess *process, const char *line)
{
    line = skip_blanks(line);
    if (*line == ':') {
        line++;
    }
    LispValue name, args = LISP_NIL;
    if (!lisp_read_next(world, &line, &name) || !lisp_bindable(world, name)) {
        return false;
    }
    if (lisp_named(world, name, "USE-VALUE") && lisp_condition_retry_available(world, process)) {
        return lisp_read(world, line, &args) && lisp_condition_retry(world, process, args);
    }
    line = skip_blanks(line);
    uint32_t count;
    if ((*line == 0 || *line == ';' || lisp_read(world, line, &args)) &&
        lisp_list_length(world, args, &count)) {
        return lisp_restart_invoke(world, process, name, args);
    }
    return false;
}

void lisp_debug_break(LispWorld *world, LispProcess *process, bool (*read_line)(char *))
{
    cons32_puts("Error: ");
    lisp_condition_report(world, process->frame->slots[0]);
    cons32_putc('\n');
    frames(world, process->frame);
    restarts(world, process);
    for (;;) {
        char line[LISP_LINE];
        world->error = NULL;
        cons32_puts("DEBUG> ");
        if (!read_line(line)) {
            world->debugger_aborted = true;
            lisp_condition_abort(world, process, NULL);
            break;
        }
        if (choose(world, process, line)) {
            break;
        }
        cons32_puts("Enter a restart name and optional argument list. USE-VALUE takes one datum.\n");
    }
    world->error = NULL;
    lisp_queue_top(world);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
