/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "input.h"

#include <string.h>

/* A resize's move of a console's input to its new run (spec/abi/kernel-v6.md#console-size-and-
 * cursor), in steps that each hold the lock for at most a chunk of event words: the queue's words
 * first, then the events posted since, and last, in the resize's swap, at most a chunk of them and
 * the input's other fields. Events keep arriving from the input FIFO throughout. */

#define MOVE_CHUNK 32u /* the event words a resize copies under one lock */

/* The first step of a resize's move of console's input to to, called without the lock: copies
 * the queue's words a chunk under the lock at a time, and returns the events posted so far. An
 * event posted after that lands where the copy may have passed already, so the later steps copy
 * those again. */
uint32_t input_move_prepare(int32_t console, ConsoleInput *to)
{
    uint32_t since;
    uint32_t i;

    kernel_lock();
    since = input_console(console)->posted;
    kernel_unlock();
    for (i = 0; i < INPUT_QUEUE_SIZE; i += MOVE_CHUNK) {
        kernel_lock();
        memcpy(&to->events[i], &input_console(console)->events[i], MOVE_CHUNK * sizeof(uint32_t));
        kernel_unlock();
    }
    return since;
}

/* The events posted on in since since that a move has still to copy, at most a queue of them:
 * the newest ones, which end at the queue's end. */
static uint32_t fresh_of(const ConsoleInput *in, uint32_t since)
{
    uint32_t fresh = in->posted - since;

    return fresh < INPUT_QUEUE_SIZE ? fresh : INPUT_QUEUE_SIZE;
}

/* Copies the words of the n oldest of in's fresh newest events to to. 2^32 is a multiple of the
 * queue's size, so the unsigned positions wrap as the ring does. */
static void copy_fresh(const ConsoleInput *in, ConsoleInput *to, uint32_t fresh, uint32_t n)
{
    uint32_t first = in->head + in->count - fresh;
    uint32_t i;

    for (i = 0; i < n; i++) {
        uint32_t at = (first + i) % INPUT_QUEUE_SIZE;

        to->events[at] = in->events[at];
    }
}

/* A step of the move between the first and the last, called without the lock before each try at
 * the resize's swap: copies the events posted since since a chunk under the lock at a time, until
 * at most a chunk is left or a queue's worth of chunks is done, and returns the new since. A take
 * only moves head, and a change of foreground empties the queue, so every event still queued is
 * either one the first step copied or one posted since and copied here or by the last step. */
uint32_t input_move_catch_up(int32_t console, ConsoleInput *to, uint32_t since)
{
    uint32_t steps;
    bool more = true;

    for (steps = 0; more && steps < INPUT_QUEUE_SIZE / MOVE_CHUNK; steps++) {
        ConsoleInput *in;
        uint32_t fresh;
        uint32_t n;

        kernel_lock();
        in = input_console(console);
        fresh = fresh_of(in, since);
        n = fresh < MOVE_CHUNK ? fresh : MOVE_CHUNK;
        copy_fresh(in, to, fresh, n);
        since = in->posted - (fresh - n);
        more = fresh - n > MOVE_CHUNK;
        kernel_unlock();
    }
    return since;
}

/* Whether the move's last step has at most a chunk of events to copy, so the swap may take it. */
bool input_move_ready(int32_t console, uint32_t since)
{
    return fresh_of(input_console(console), since) <= MOVE_CHUNK;
}

/* The move's last step, in the resize's swap, once input_move_ready: copies the words of the
 * events posted since since, at most a chunk, and the rest of the input, and gives the console to
 * as its input. */
void input_move_finish(int32_t console, ConsoleInput *to, uint32_t since)
{
    ConsoleInput *in = input_console(console);
    uint32_t fresh = fresh_of(in, since);

    copy_fresh(in, to, fresh, fresh);
    to->head = in->head;
    to->count = in->count;
    to->foreground = in->foreground;
    to->home = in->home;
    to->pointer = in->pointer;
    to->posted = in->posted;
    input_console_replace(console, to);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
