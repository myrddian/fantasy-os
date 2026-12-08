/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "board-ui.h"
#include "condition.h"
#include "control.h"
#include "music.h"

#include <kernel.h>
#include <string.h>

#define QUEUE_SIZE 64u
#define SLOW_MS 350u

static int controls[QUEUE_SIZE];
static uint32_t first, count;

int rm_deferred_control(void)
{
    if (count == 0) {
        return -1;
    }
    int key = controls[first];
    first = (first + 1u) % QUEUE_SIZE;
    count--;
    return key;
}

static void defer(int key)
{
    controls[(first + count) % QUEUE_SIZE] = key;
    count++;
}

/* On a slow policy the board still owns the keyboard. Keep ordinary commands
 * for its control loop. Leave the rest of the kernel queue intact on overflow. */
static bool interrupt_requested(void)
{
    while (EventAvail() && count < QUEUE_SIZE) {
        uint32_t event = (uint32_t)GetEvent();
        if (event == 0x01010029u) {
            /* Either a raw SDL Escape or a type-7 Escape can interrupt. Some
             * input providers pair the raw key with its control character. */
            if (EventAvail()) {
                uint32_t next = (uint32_t)GetEvent();
                if (next >> 24 == 7 && (next & 0x1fffffu) != 27) {
                    defer((int)(next & 0x1fffffu));
                }
            }
            return true;
        }
        if (event >> 24 == 7) {
            int key = (int)(event & 0x1fffffu);
            if (key == 27 || key == 3) {
                return true;
            }
            defer(key);
            if (key == 'r' || key == 'R') {
                return true;
            }
        }
    }
    return count == QUEUE_SIZE;
}

static void request_abort(LispWorld *world, LispProcess *pilot)
{
    /* Use the runtime's nonlocal transfer so UNWIND-PROTECT releases resources.
     * A sleeping worker must be runnable to execute its cleanup frames. */
    pilot->error = NULL;
    lisp_condition_abort(world, pilot, "decision interrupted");
    if (pilot->state != LISP_READY) {
        pilot->state = LISP_READY;
        lisp_enqueue(world->execution, (uint32_t)(pilot - world->execution->processes));
    }
}

static bool decision_result(LispWorld *world, LispValue result, LispValue *action, char *report)
{
    const LispValue *pair = lisp_pair(world, result);
    if (pair == NULL) {
        lisp_error(world, "invalid decision result");
        return false;
    }
    if (pair[0] == LISP_TRUE) {
        *action = pair[1];
        return true;
    }
    const LispValue *string = lisp_object(world, pair[1], LISP_STRING);
    uint32_t used = 0;
    for (uint32_t i = 0; string != NULL && i < string[0]; i++) {
        char bytes[4];
        uint32_t n = lisp_utf8_encode(string[i + 1], bytes);
        if (n > RM_MESSAGE_BYTES - used - 1) {
            break;
        }
        for (uint32_t j = 0; j < n; j++) {
            report[used++] = bytes[j];
        }
    }
    report[used] = 0;
    lisp_error(world, used == 0 ? "Lisp condition" : report);
    return false;
}

static bool decide(LispWorld *world, LispValue *action, char *report)
{
    LispValue name = lisp_intern(world, "RM-CALL-BOT", 11);
    LispValue function = lisp_function(world, name);
    uint32_t id;
    if (world->error != NULL || !lisp_spawn_owned(world, FRAME_APPLY, function, LISP_NIL, &id)) {
        return false;
    }
    LispProcess *pilot = lisp_find_process(world, id);
    uint32_t start = TimeMs(), rounds = 0;
    bool interrupted = false, warned = false;
    while (pilot->state != LISP_DONE) {
        bool advanced = lisp_run_ready(world);
        if (pilot->state == LISP_DONE) {
            break;
        }
        /* Ordinary policies finish before the input queue is inspected. */
        if ((!advanced || (++rounds % 8u) == 0) && TimeMs() - start >= SLOW_MS) {
            if (!warned) {
                rm_notice("Pilot computing   /   Esc interrupts this decision");
                warned = true;
            }
            if (interrupt_requested()) {
                request_abort(world, pilot);
                interrupted = true;
            }
        }
        if (!advanced) {
            rm_audio_service();
            TaskSleep(1);
        }
    }
    world->error = interrupted ? "decision interrupted" : pilot->error;
    pilot->state = LISP_FREE;
    return world->error == NULL && decision_result(world, pilot->result, action, report);
}

static LispValue commit(LispWorld *world, LispValue action)
{
    /* Command keywords are interned; no player expression is evaluated twice. */
    static const char *names[] = {"FORWARD", "BACK", "LEFT", "RIGHT", "WAIT"};
    static const char *forms[] = {"(rm-commit :forward)", "(rm-commit :back)", "(rm-commit :left)",
                                  "(rm-commit :right)", "(rm-commit :wait)"};
    static const uint32_t sizes[] = {7, 4, 4, 5, 4};
    for (uint32_t i = 0; i < 5; i++) {
        if (action == lisp_keyword(world, names[i], sizes[i])) {
            return rm_eval(world, forms[i]);
        }
    }
    return lisp_error(world, "BOT must return :forward, :back, :left, :right or :wait");
}

static const char *decision_hint(const char *error)
{
    if (error == NULL) {
        return "invalid factory event";
    }
    if (strcmp(error, "unbound-variable") == 0) {
        return "This name has no value yet. Check the spelling. An action needs a colon, like "
               ":forward.";
    }
    if (strcmp(error, "undefined-function") == 0) {
        return "Unknown function. Check the first name after ( or define your helper with DEFUN.";
    }
    if (strcmp(error, "program-error: missing argument") == 0) {
        return "A function call needs another input. For example, SCAN needs (scan 1 :ahead).";
    }
    return error;
}

int rm_decision(LispWorld *world, char *message)
{
    char report[RM_MESSAGE_BYTES];
    LispValue probe = lisp_intern(world, "*RM-PROBE*", 10);
    LispValue action = LISP_NIL, result = LISP_NIL;
    lisp_assign(world, probe, LISP_NIL, lisp_fixnum(250));
    if (lisp_execution_init(world) && decide(world, &action, report)) {
        result = commit(world, action);
    }
    if (world->error != NULL || (result & 3u) != 0 || (uint32_t)lisp_number(result) > 8u) {
        rm_report(message, "Bot paused: ", decision_hint(world->error));
        world->error = NULL;
        return -1;
    }
    return lisp_number(result);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
