/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include <string.h>

/* TaskInfo, TaskForeground and tasks blocked in GetChar and GetEvent
 * (spec/abi/kernel-v1.md#console-input).
 * The test kernel has no home task and no input arrives, so a reader stays blocked until it is
 * killed, and the foreground it had falls back to no task. */

static volatile int32_t got = -100;

static void read_one(void)
{
    got = GetChar();
}

static void read_event(void)
{
    got = GetEvent();
}

static bool info_checks(void)
{
    KTaskInfo info;
    int32_t free_id = -1;
    int32_t id;

    CHECK(TaskInfo(-1, &info) == KERR_INVALID && TaskInfo(64, &info) == KERR_INVALID);
    CHECK(TaskInfo(0, NULL) == KERR_INVALID);
    CHECK(TaskInfo(0, &info) == 0 && sizeof info == 64);
    CHECK(memcmp(&info, &kernel_task_table[0], sizeof info) == 0 && strcmp(info.name, "idle") == 0);
    for (id = 63; id > 0 && free_id < 0; id--) {
        if (kernel_task_table[id].state == TASK_FREE) {
            free_id = id;
        }
    }
    CHECK(free_id > 0 && TaskInfo(free_id, &info) == KERR_NOT_FOUND);
    CHECK(TaskForeground(0) == KERR_INVALID && TaskForeground(64) == KERR_INVALID);
    CHECK(TaskForeground(free_id) == KERR_NOT_FOUND);
    return true;
}

bool test_input_calls(void)
{
    KTaskInfo info;
    int32_t reader;

    CHECK(info_checks());
    reader = TaskSpawnFn(&read_one, "reader", TASK_SYSTEM, 1);
    CHECK(reader > 0);
    TaskSleep(20);
    CHECK(TaskInfo(reader, &info) == 0 && info.state == TASK_BLOCKED && got == -100);
    CHECK(TaskForeground(reader) == 0 && TaskForeground(reader) == 0 && !KeyAvail());
    TaskSleep(20);
    CHECK(kernel_task_table[reader].state == TASK_BLOCKED && got == -100);
    CHECK(TaskKill(reader) == 0 && TaskWait(reader) == -1 && got == -100);
    reader = TaskSpawnFn(&read_event, "events", TASK_SYSTEM, 1);
    CHECK(reader > 0 && TaskForeground(reader) == 0);
    TaskSleep(20);
    CHECK(kernel_task_table[reader].state == TASK_BLOCKED && got == -100 && !KeyAvail());
    CHECK(TaskKill(reader) == 0 && TaskWait(reader) == -1 && got == -100);
    return !KeyAvail();
}

/* The queue (spec/abi/kernel-v1.md#console-input), fed directly with what a desktop sends for
 * each keystroke: the press, the character and the release. It keeps the first 256 events, in
 * order, and drops the rest and any event of another type. EventAvail drops nothing, KeyAvail and
 * GetChar drop the key events in front of a character, and a full queue keeps 256 again. */

#define QUEUE_EVENTS 256u
#define KEYSTROKES 100u
#define KEY_PRESS(k) (0x01010004u + (k) % 26u)
#define KEY_RELEASE(k) (0x01000004u + (k) % 26u)
#define CHARACTER(k) (0x07000061u + (k) % 26u)
#define MOUSE_EVENT 0x02000001u

/* Event i of the keystrokes fed in order. */
static uint32_t fed(uint32_t i)
{
    uint32_t k = i / 3u;

    return i % 3u == 0 ? KEY_PRESS(k) : i % 3u == 1 ? CHARACTER(k) : KEY_RELEASE(k);
}

static void feed(void)
{
    uint32_t i;

    kernel_lock();
    input_queue_put(MOUSE_EVENT);
    for (i = 0; i < 3u * KEYSTROKES; i++) {
        input_queue_put(fed(i));
    }
    kernel_unlock();
}

bool test_input_queue(void)
{
    uint32_t i;

    CHECK(TaskForeground(TaskId()) == 0 && !EventAvail() && !KeyAvail());
    feed();
    CHECK(EventAvail() && EventAvail());
    for (i = 0; i < 3u; i++) {
        CHECK((uint32_t)GetEvent() == fed(i));
    }
    CHECK(KeyAvail() && GetChar() == (int32_t)(CHARACTER(1u) & 0xFFu));
    for (i = 5; i < QUEUE_EVENTS; i++) {
        CHECK(EventAvail() && (uint32_t)GetEvent() == fed(i));
    }
    CHECK(!EventAvail() && !KeyAvail());
    feed();
    CHECK(TaskForeground(TaskId()) == 0 && EventAvail());
    CHECK(GetChar() == 'a' && (uint32_t)GetEvent() == KEY_RELEASE(0u));
    feed();
    for (i = 0; i <= QUEUE_EVENTS && EventAvail(); i++) {
        GetEvent();
    }
    return i == QUEUE_EVENTS;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
