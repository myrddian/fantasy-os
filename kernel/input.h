/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_INPUT_H
#define CONS32_KERNEL_INPUT_H

/* Console input inside the kernel (spec/abi/kernel-v5.md#console-input). Each console has a
 * queue of 256 event words, a foreground task, which alone reads the queue, and a home task,
 * which gets the foreground back when the foreground task ends. input_queue.c keeps them;
 * input.c routes the input FIFO to the shown console and has the reading calls. A console is
 * named by its id, 1 to VCON_CAPACITY. Every routine here is called with the kernel lock held,
 * but input_move_prepare and input_move_catch_up, which take it a chunk at a time. */

#include "vcon.h"

#define INPUT_NO_TASK (-1)
#define INPUT_EVENT_TYPE_SHIFT 24
#define INPUT_EVENT_KEY 1u
#define INPUT_EVENT_POINTER_MOVE 2u
#define INPUT_EVENT_POINTER_BUTTON 3u
#define INPUT_EVENT_CHARACTER 7u
#define INPUT_EVENT_RESIZE 8u   /* queued by the kernel only (spec/abi/kernel-v6.md) */
#define INPUT_EVENT_GRAPHICS 9u /* likewise */
#define INPUT_QUEUE_SIZE 256u /* a desktop keystroke is 3 events, a shifted one 5 */

/* A console's input. The system console's is the kernel's own; a console that ConCreate makes
 * keeps its input in the pool run of its grid, so a console that does not exist costs none. */
typedef struct ConsoleInput {
    uint32_t events[INPUT_QUEUE_SIZE];
    uint32_t head;
    uint32_t count;
    int32_t foreground;
    int32_t home;
    bool pointer;    /* pointer events are queued too */
    uint32_t posted; /* the events ever queued, modulo 2^32, for a resize's move of the queue */
} ConsoleInput;

/* input_queue.c: the queues. */
bool input_console_put(int32_t console, uint32_t event);
bool input_console_post(int32_t console, uint32_t event);
ConsoleInput *input_console(int32_t console);
void input_console_replace(int32_t console, ConsoleInput *in);

/* input_move.c: a resize's move of a console's input. */
uint32_t input_move_prepare(int32_t console, ConsoleInput *to);
uint32_t input_move_catch_up(int32_t console, ConsoleInput *to, uint32_t since);
bool input_move_ready(int32_t console, uint32_t since);
void input_move_finish(int32_t console, ConsoleInput *to, uint32_t since);
void input_set_foreground(int32_t console, int32_t task);
void input_adopt(int32_t console, int32_t task);
void input_set_pointer(int32_t console, bool on);
void input_console_open(int32_t console, ConsoleInput *in);
void input_console_close(int32_t console);
void input_queues_init(void);
uint32_t input_pending(int32_t console);
bool input_ready(int32_t console, int32_t task, bool characters);
uint32_t input_take(int32_t console);
void input_wait(int32_t task);
void input_wake(int32_t task);

/* input_drain.c: the FIFO's drain, for the reading calls. */
bool input_drain_ready(int32_t task, bool characters);
extern bool input_drain_stalled;

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
