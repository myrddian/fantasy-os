/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "vcon.h"

#include "con_record.h"
#include "input.h"

/* The console calls (spec/abi/kernel-v5.md#the-console-calls) and the consoles' part in a task's
 * start and end; vcon_create.c makes a console. A console made by ConCreate belongs to the task
 * that made it, which alone may free, push to, show or opt in that console, or start tasks on it,
 * and it is freed when that task ends. The system console belongs to no task: any task may push
 * to, show or opt in that one, and it is never freed. A console's grid and its input are one run
 * of pool pages that the kernel takes for it and returns when it is freed: the grid first, then
 * its ConsoleInput at the next word. A freed console's tasks write and read the system console. */

/* The offset of a width x height console's input in its run: the grid's bytes, word-aligned. */
uint32_t vcon_input_offset(int32_t width, int32_t height)
{
    return ((uint32_t)(width * height * VCON_CELL_BYTES) + 3u) & ~3u;
}

/* The pool pages of a width x height console, its grid and its input: 2 for 80 x 30, whose grid
 * leaves room for the input in its last page, and at most 5 for 128 x 64. */
uint32_t vcon_pages(int32_t width, int32_t height)
{
    uint32_t bytes = vcon_input_offset(width, height) + (uint32_t)sizeof(ConsoleInput);

    return (bytes + PAGE_SIZE - 1u) / PAGE_SIZE;
}

/* Console id, for a call that changes it, in *out: 0, -4 for an id that names no console, or -1
 * when it is another task's. Called with the lock held. */
int32_t vcon_changeable(int32_t id, VConsole **out)
{
    VConsole *c = vcon_get(id);

    if (c == NULL) {
        return KERR_INVALID;
    }
    if (id != VCON_SYSTEM && c->owner != (int32_t)sched_current()->entry->id) {
        return KERR_NOT_FOUND;
    }
    *out = c;
    return 0;
}

/* Frees console c, made by ConCreate: it stops being shown, its queue goes, every task on it moves
 * to the system console and is woken if it waits for input there, so it looks again, and its
 * run's pages return to the pool, with the spare run of a resize its owner ended in. A pixel
 * console's surface goes too, or once the last task that was on it ends. Called with the lock
 * held, with a window (kernel_window) every 16 tasks moved, the console still open, and after
 * its close and each free. */
void vcon_free(VConsole *c)
{
    int32_t id = c->id;
    uint32_t pages = vcon_pages(c->width, c->height);
    uint32_t cells = (uint32_t)c->cells;
    Task *t = task_get(0); /* the control blocks are one array, walked without a call each */
    uint32_t i;

    for (i = 0; i < TASK_CAPACITY; i++, t++) {
        if (t->children == id) {
            t->children = 0;
        }
        if (t->vcon == c) {
            vcon_surface_hold(c, i);
            t->vcon = vcon_get(VCON_SYSTEM);
            input_wake((int32_t)i);
        }
        if (i % 16u == 15u) {
            kernel_window(); /* c is still open, and each task's console is a live one */
        }
    }
    vcon_close(c);
    input_console_close(id);
    kernel_window();
    vcon_surface_release(c);
    kernel_window();
    if (c->spare != 0) {
        PagesFree(c->spare, c->spare_pages);
        c->spare = 0;
        kernel_window();
    }
    PagesFree(cells, pages);
}

/* Task, being started by starter, gets the console starter picked with ConChildren, or else
 * starter's own, and takes that console's input if no task has it. The system console's input
 * stays as KernelMain gives it. Called with the lock held. */
void vcon_task_start(Task *task, Task *starter)
{
    VConsole *c = starter->children != 0 ? vcon_get(starter->children) : starter->vcon;

    if (c == NULL) {
        c = vcon_get(VCON_SYSTEM);
    }
    task->vcon = c;
    task->children = 0;
    if (c->id != VCON_SYSTEM) {
        input_adopt(c->id, (int32_t)task->entry->id);
    }
}

/* Frees the consoles that task made, those it is still making too, and a freed console's surface
 * that waited for task. Called with the lock held as the task ends, with a window after each. */
void vcon_task_end(Task *task)
{
#if __CONS32_PROFILE__
    vcon_seq_task_end(task);
#endif
    int32_t self = (int32_t)task->entry->id;
    VConsole *c = vcon_slot(VCON_SYSTEM); /* the slots are one array, walked without a call each */
    int32_t id;

    for (id = VCON_SYSTEM; id < VCON_CAPACITY; id++) {
        c++;
        if (c->id != 0 && c->owner == self) {
            vcon_free(c);
            kernel_window();
        }
    }
    kernel_window();
    vcon_surface_task_end(task);
}

/* Frees a console the caller made. Returns 0, -4 for the system console or an id that names no
 * console, or -1 for another task's. */
int32_t ConFree(int32_t id)
{
    VConsole *c = NULL;
    int32_t result = KERR_INVALID;

    kernel_lock();
    if (id != VCON_SYSTEM) {
        result = vcon_changeable(id, &c);
    }
    if (result == 0) {
        vcon_free(c);
    }
    kernel_unlock();
    vcon_settle();
    return result;
}

/* Picks console id for the tasks the caller starts from now on, 0 for the caller's own. Returns
 * 0, -4 for an id that names no console, or -1 for another task's console that is not the
 * caller's own. */
int32_t ConChildren(int32_t id)
{
    Task *self;
    VConsole *c = NULL;
    int32_t result = 0;

    kernel_lock();
    self = sched_current();
    if (id != 0 && id != vcon_caller()->id) {
        result = vcon_changeable(id, &c);
    }
    if (result == 0) {
        self->children = id;
    }
    kernel_unlock();
    return result;
}

/* Whether ConPush takes event: an input FIFO word of a key, character or pointer type, and not
 * the kernel's own resize and graphics types. The console record's request takes the same. */
bool vcon_pushable(uint32_t event)
{
    uint32_t type = event >> INPUT_EVENT_TYPE_SHIFT;

    return type == INPUT_EVENT_KEY || type == INPUT_EVENT_CHARACTER ||
           type == INPUT_EVENT_POINTER_MOVE || type == INPUT_EVENT_POINTER_BUTTON;
}

/* Queues event, which vcon_pushable takes, on console id as the FIFO would. Returns 0, -3 when it
 * was dropped, -4 for another type or an id that names no console, or -1 for another task's
 * console. */
int32_t ConPush(int32_t id, uint32_t event)
{
    VConsole *c = NULL;
    int32_t result = KERR_INVALID;

    if (!vcon_pushable(event)) {
        return result;
    }
    kernel_lock();
    result = vcon_changeable(id, &c);
    if (result == 0 && !input_console_put(id, event)) {
        result = KERR_NO_SPACE;
    }
    kernel_unlock();
    return result;
}

/* Makes console id the shown one and repaints the screen from it. Returns 0, -4 for an id that
 * names no console, or -1 for another task's. */
int32_t ConShow(int32_t id)
{
    VConsole *c = NULL;
    int32_t result;

    kernel_lock();
    result = vcon_changeable(id, &c);
    if (result == 0) {
        vcon_show(c);
    }
    kernel_unlock();
    vcon_settle();
    return result;
}

/* Opts console id in to pointer events when on is not 0, and out when it is. Returns 0, -4 for an
 * id that names no console, or -1 for another task's. */
int32_t ConPointer(int32_t id, int32_t on)
{
    VConsole *c = NULL;
    int32_t result;

    kernel_lock();
    result = vcon_changeable(id, &c);
    if (result == 0) {
        input_set_pointer(id, on != 0);
    }
    kernel_unlock();
    return result;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
