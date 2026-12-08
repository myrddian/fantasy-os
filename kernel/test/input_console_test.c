/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../input.h"

#include <string.h>

/* Per-console input (spec/abi/kernel-v5.md#console-input), on a second console opened here: each
 * console has its own queue and foreground task, the FIFO's events go to the shown console, and
 * Ctrl+Alt+F1 shows the system console. A task is started on the second console by giving the
 * test task that console while it starts the task. */

#define GRID_WORDS (CONS32_TEXT_COLUMNS * CONS32_TEXT_ROWS * VCON_CELL_BYTES / 4)
#define KEY(code, down) (0x01000000u | ((down) ? 0x10000u : 0u) | (code))
#define CHARACTER_X 0x07000078u
#define SCANCODE_A 4u
#define SCANCODE_F1 58u
#define SCANCODE_LCTRL 224u
#define SCANCODE_LALT 226u

static uint32_t second_cells[GRID_WORDS];
static ConsoleInput second_input;
static volatile int32_t first_got;
static volatile int32_t second_got;

static VConsole *open_second(void)
{
    VConsole *c;

    kernel_lock();
    c = vcon_open(CONS32_TEXT_COLUMNS, CONS32_TEXT_ROWS, (uint8_t *)second_cells, false);
    if (c != NULL) {
        input_console_open(c->id, &second_input);
    }
    kernel_unlock();
    return c;
}

static void close_second(VConsole *c)
{
    kernel_lock();
    input_console_close(c->id);
    vcon_close(c);
    kernel_unlock();
}

static void put(uint32_t event)
{
    kernel_lock();
    input_queue_put(event);
    kernel_unlock();
}

static void put_on(int32_t console, uint32_t event)
{
    kernel_lock();
    input_console_put(console, event);
    kernel_unlock();
}

static void set_foreground_of(int32_t console, int32_t task)
{
    kernel_lock();
    input_set_foreground(console, task);
    kernel_unlock();
}

static uint32_t pending(int32_t console)
{
    uint32_t n;

    kernel_lock();
    n = input_pending(console);
    kernel_unlock();
    return n;
}

static int32_t spawn_on(int32_t console, void (*fn)(void), const char *name)
{
    Task *self = sched_current();
    VConsole *saved = self->vcon;
    int32_t id;

    self->vcon = vcon_get(console);
    id = TaskSpawnFn(fn, name, TASK_SYSTEM, 1);
    self->vcon = saved;
    return id;
}

static void read_first(void)
{
    first_got = GetChar();
}

/* Takes its own console's foreground, then reads. */
static void read_second(void)
{
    TaskForeground(TaskId());
    second_got = GetChar();
}

static void sleep_long(void)
{
    TaskSleep(100000);
}

static bool shows_system(void)
{
    VConsole *c = vcon_get(VCON_SYSTEM);

    return vcon_shown() == VCON_SYSTEM && c->shown && vcon_test_on_screen(c);
}

/* An event put in the second console's queue wakes its reader and not the system console's, and
 * the second reader's TaskForeground takes its own console's foreground, not the system one's. */
bool test_input_console_wake(void)
{
    VConsole *second = open_second();
    int32_t id = second != NULL ? second->id : 0;
    int32_t first;
    int32_t reader;

    CHECK(second != NULL && id != VCON_SYSTEM && vcon_get(id) == second);
    first_got = -100;
    second_got = -100;
    first = TaskSpawnFn(&read_first, "first", TASK_SYSTEM, 1);
    CHECK(first > 0 && TaskForeground(first) == 0);
    reader = spawn_on(second->id, &read_second, "second");
    CHECK(reader > 0 && kernel_task_table[reader].state != TASK_FREE);
    TaskSleep(20);
    CHECK(kernel_task_table[reader].state == TASK_BLOCKED && second_got == -100);
    put_on(second->id, CHARACTER_X);
    TaskSleep(20);
    CHECK(second_got == 'x' && first_got == -100 && TaskWait(reader) == 0);
    CHECK(kernel_task_table[first].state == TASK_BLOCKED);
    put(CHARACTER_X);
    TaskSleep(20);
    CHECK(first_got == 'x' && TaskWait(first) == 0);
    close_second(second);
    return vcon_get(id) == NULL && shows_system();
}

/* A change of a console's foreground empties that console's queue and no other. */
bool test_input_console_foreground(void)
{
    VConsole *second = open_second();
    int32_t sleeper;

    CHECK(second != NULL && TaskForeground(TaskId()) == 0 && !EventAvail());
    sleeper = spawn_on(second->id, &sleep_long, "sleeper");
    CHECK(sleeper > 0);
    set_foreground_of(second->id, sleeper);
    put_on(second->id, CHARACTER_X);
    put_on(second->id, KEY(SCANCODE_A, true));
    put(CHARACTER_X);
    CHECK(pending(second->id) == 2u && EventAvail());
    set_foreground_of(second->id, sleeper);
    CHECK(pending(second->id) == 2u);
    set_foreground_of(second->id, INPUT_NO_TASK);
    CHECK(pending(second->id) == 0u && EventAvail() && GetChar() == 'x' && !EventAvail());
    put_on(second->id, CHARACTER_X);
    CHECK(pending(second->id) == 0u);
    CHECK(TaskKill(sleeper) == 0 && TaskWait(sleeper) == -1);
    close_second(second);
    return true;
}

/* With the second console shown, the FIFO's events reach its reader and not the system
 * console's foreground task. */
bool test_input_shown_console(void)
{
    VConsole *second = open_second();
    int32_t reader;

    CHECK(second != NULL && TaskForeground(TaskId()) == 0);
    kernel_lock();
    vcon_show(second);
    kernel_unlock();
    CHECK(vcon_shown() == second->id);
    second_got = -100;
    reader = spawn_on(second->id, &read_second, "second");
    TaskSleep(20);
    put(KEY(SCANCODE_A, true));
    put(CHARACTER_X);
    TaskSleep(20);
    CHECK(second_got == 'x' && TaskWait(reader) == 0 && !EventAvail());
    close_second(second);
    return shows_system();
}

/* Ctrl+Alt+F1 shows the system console at the next tick and repaints the screen from it. The F1
 * press and its release reach no queue; the modifier keys reach the shown console's queue, as an
 * F1 alone does, and those after the press the system console's, before the tick shows it. */
bool test_input_rescue_key(void)
{
    VConsole *second = open_second();
    int32_t sleeper;

    CHECK(second != NULL && TaskForeground(TaskId()) == 0);
    sleeper = spawn_on(second->id, &sleep_long, "sleeper");
    CHECK(sleeper > 0);
    set_foreground_of(second->id, sleeper);
    kernel_lock();
    vcon_show(second);
    kernel_unlock();
    TaskSleep(MS_PER_TICK); /* the keys start just after a tick, so none lands before the checks */
    put(KEY(SCANCODE_F1, true));
    put(KEY(SCANCODE_F1, false));
    put(KEY(SCANCODE_LCTRL, true));
    put(KEY(SCANCODE_LALT, true));
    CHECK(vcon_shown() == second->id && pending(second->id) == 4u);
    put(KEY(SCANCODE_F1, true));
    put(KEY(SCANCODE_F1, false));
    put(KEY(SCANCODE_LALT, false));
    CHECK(vcon_shown() == second->id && pending(second->id) == 4u);
    TaskSleep(30); /* the tick that shows, and the one that finishes the second console */
    CHECK(shows_system() && !second->shown && pending(second->id) == 4u);
    put(KEY(SCANCODE_LCTRL, false));
    CHECK((uint32_t)GetEvent() == KEY(SCANCODE_LALT, false));
    CHECK((uint32_t)GetEvent() == KEY(SCANCODE_LCTRL, false) && !EventAvail());
    CHECK(TaskKill(sleeper) == 0 && TaskWait(sleeper) == -1);
    close_second(second);
    return shows_system();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
