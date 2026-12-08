/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../con_record.h"
#include "../input.h"

/* The console record (spec/abi/kernel-v6.md#the-console-record), read as the host reads it,
 * through info-block word 18, and its request slot, written as the host writes it. */

#define CHAR(c) (0x07000000u | (uint32_t)(c))
#define NO_OWNER 0xFFFFFFFFu

static volatile int32_t made;
static volatile int32_t got[3];

static volatile ConRecord *record_of_info(void)
{
    const volatile uint32_t *info = (const volatile uint32_t *)INFO_BLOCK_ADDRESS;

    return (volatile ConRecord *)info[INFO_CON_RECORD];
}

static uint32_t pool_used(void)
{
    KMemInfo info;

    MemInfo(&info);
    return info.pool_pages_used;
}

/* Waits until the tick count has moved by n. */
static void ticks(uint32_t n)
{
    TaskSleep(n * MS_PER_TICK);
}

/* Makes a console, writes on it and moves its cursor to 5, 3, and sleeps. */
static void writer(void)
{
    made = ConCreate(40, 10);
    sched_current()->vcon = vcon_get(made);
    Print("hi");
    ConGoto(5, 3);
    TaskSleep(100000);
}

/* Whether entry e's live addresses give console c's top, cursor and change counter, as the host
 * reads them. */
static bool live_matches(volatile ConRecordEntry *e, const VConsole *c)
{
    const volatile uint32_t *live = (const volatile uint32_t *)e->live;
    const volatile uint32_t *changes = (const volatile uint32_t *)e->changes;

    return live != NULL && changes != NULL && live[0] == (uint32_t)c->top &&
           live[1] == (uint32_t)c->cursor_x && live[2] == (uint32_t)c->cursor_y &&
           *changes == c->changes;
}

static bool system_entry(volatile ConRecord *r)
{
    volatile ConRecordEntry *e = &r->entries[VCON_SYSTEM - 1];

    return r->version == 1u && r->entries_count == 64u && r->entry_bytes == 56u &&
           e->kind == CON_KIND_TEXT && e->shown == 1u && e->width == 80u && e->height == 30u &&
           e->owner == NO_OWNER && e->grid != 0 && e->sequence % 2u == 0 && e->sequence != 0 &&
           live_matches(e, vcon_get(VCON_SYSTEM));
}

/* Console 1 is kind 1, shown, 80 x 30. ConCreate adds an entry, owned by its creator, whose
 * live addresses show its writes at once. ConShow and ConFree move the sequences. */
bool test_con_record_entries(void)
{
    volatile ConRecord *r = record_of_info();
    volatile ConRecordEntry *e;
    volatile ConRecordEntry *first = &r->entries[VCON_SYSTEM - 1];
    const volatile uint32_t *live;
    uint32_t used = pool_used();
    uint32_t sequence;
    uint32_t shown;
    int32_t id;
    int32_t task;

    CHECK(r == con_record() && system_entry(r));
    id = ConCreate(40, 10);
    e = &r->entries[id - 1];
    CHECK(id > VCON_SYSTEM && e->kind == CON_KIND_TEXT && e->owner == (uint32_t)TaskId());
    CHECK(e->width == 40u && e->height == 10u && e->shown == 0 && e->sequence % 2u == 0);
    sequence = e->sequence;
    shown = first->sequence;
    CHECK(ConShow(id) == 0 && e->shown == 1u && first->shown == 0 && e->sequence != sequence);
    CHECK(first->sequence != shown && ConShow(VCON_SYSTEM) == 0 && first->shown == 1u);
    sequence = e->sequence;
    CHECK(ConFree(id) == 0 && e->kind == CON_KIND_FREE && e->sequence != sequence);

    made = 0;
    task = TaskSpawnFn(&writer, "writer", TASK_SYSTEM, 1);
    while (made == 0) {
        ticks(1);
    }
    ticks(3);
    e = &r->entries[made - 1];
    CHECK(e->kind == CON_KIND_TEXT && e->owner == (uint32_t)task && e->sequence % 2u == 0);
    live = (const volatile uint32_t *)e->live;
    CHECK(live_matches(e, vcon_get(made)) && live[1] == 5u && live[2] == 3u);
    CHECK(*(const volatile uint32_t *)e->changes == ConChanged(made));
    CHECK(TaskKill(task) == 0 && TaskWait(task) == -1 && e->kind == CON_KIND_FREE && e->live == 0);
    return pool_used() == used;
}

static void reader(void)
{
    got[0] = GetChar();
    got[1] = GetChar();
    got[2] = GetChar();
}

/* Console id's serial, as its entry gives it. */
static uint32_t serial_of(int32_t id)
{
    return id >= 1 && id <= VCON_CAPACITY ? record_of_info()->entries[id - 1].serial : 0;
}

/* Asks for count events on console id of serial through the request slot, as the host does, the
 * sequence last, and returns that sequence. */
static uint32_t ask(int32_t id, uint32_t serial, const uint32_t *events, uint32_t count)
{
    volatile ConRequest *q = &record_of_info()->request;
    uint32_t sequence = q->done + 1u;
    uint32_t i;

    q->id = (uint32_t)id;
    q->serial = serial;
    q->count = count;
    for (i = 0; i < count && i < CON_RECORD_EVENTS; i++) {
        q->events[i] = events[i];
    }
    q->sequence = sequence;
    return sequence;
}

/* ask, then waits a tick and returns what the kernel left in count, or -100 when done did not
 * follow. */
static int32_t request_of(int32_t id, uint32_t serial, const uint32_t *events, uint32_t count)
{
    volatile ConRequest *q = &record_of_info()->request;
    uint32_t sequence = ask(id, serial, events, count);

    ticks(1);
    return q->done == sequence ? (int32_t)q->count : -100;
}

/* request_of for the console now at id. */
static int32_t request(int32_t id, const uint32_t *events, uint32_t count)
{
    return request_of(id, serial_of(id), events, count);
}

/* Three events reach a reading foreground in order within a tick. A free id is -4, and so is a
 * request for a console that was freed and made again at the same id. A console with no
 * foreground or an event ConPush refuses pushes nothing. */
bool test_con_record_request(void)
{
    static const uint32_t abc[3] = { CHAR('a'), CHAR('b'), CHAR('c') };
    static const uint32_t refused[2] = { 0x08000A28u, CHAR('x') };
    uint32_t used = pool_used();
    int32_t id = ConCreate(20, 4);
    uint32_t serial = serial_of(id);
    int32_t task;

    got[0] = got[1] = got[2] = 0;
    CHECK(id > VCON_SYSTEM && ConChildren(id) == 0);
    task = TaskSpawnFn(&reader, "reader", TASK_INTERACTIVE, 0);
    CHECK(task > 0 && ConChildren(0) == 0);
    ticks(2);
    CHECK(request(id, abc, 3) == 3);
    CHECK(TaskWait(task) == 0 && got[0] == 'a' && got[1] == 'b' && got[2] == 'c');
    CHECK(request(id, abc, 3) == 0 && request(id, refused, 2) == 0);
    CHECK(ConFree(id) == 0 && request_of(id, serial, abc, 1) == KERR_INVALID);
    CHECK(request(VCON_CAPACITY + 1, abc, 1) == KERR_INVALID);
    CHECK(ConCreate(20, 4) == id && serial_of(id) != serial && serial != 0);
    CHECK(request_of(id, serial, abc, 1) == KERR_INVALID && ConFree(id) == 0);
    return pool_used() == used;
}

static const uint32_t six[6] = {
    CHAR('1'), CHAR('2'), CHAR('3'), CHAR('4'), CHAR('5'), CHAR('6'),
};

static void waiter(void)
{
    TaskSleep(100000);
}

/* A new console whose foreground task, stored at task, sleeps without reading, so its queue keeps
 * what is pushed. Returns its id just after a tick, or 0. */
static int32_t waiting_console(int32_t *task)
{
    int32_t id = ConCreate(20, 4);

    if (id <= VCON_SYSTEM || ConChildren(id) != 0) {
        return 0;
    }
    *task = TaskSpawnFn(&waiter, "waiter", TASK_INTERACTIVE, 0);
    if (*task <= 0 || ConChildren(0) != 0) {
        return 0;
    }
    ticks(2);
    return id;
}

/* A request of 6 events is pushed 4 a tick: it is not done after one tick, and is after two. */
bool test_con_record_request_ticks(void)
{
    volatile ConRequest *q = &record_of_info()->request;
    uint32_t used = pool_used();
    int32_t task = 0;
    int32_t id = waiting_console(&task);
    uint32_t sequence;
    bool after_one;

    CHECK(id != 0);
    sequence = ask(id, serial_of(id), six, 6);
    ticks(1);
    after_one = q->done != sequence;
    ticks(2);
    CHECK(TaskKill(task) == 0 && TaskWait(task) == -1 && ConFree(id) == 0);
    CHECK(after_one && q->done == sequence && q->count == 6u);
    return pool_used() == used;
}

/* A console freed after the first tick of a request of 6 ends the request at the next tick, with
 * the 4 events pushed until then in count, and the 2 left pushed nowhere. */
bool test_con_record_request_freed(void)
{
    volatile ConRequest *q = &record_of_info()->request;
    uint32_t used = pool_used();
    int32_t task = 0;
    int32_t id = waiting_console(&task);
    uint32_t sequence;
    bool after_one;

    CHECK(id != 0);
    sequence = ask(id, serial_of(id), six, 6);
    ticks(1);
    after_one = q->done != sequence;
    CHECK(TaskKill(task) == 0 && TaskWait(task) == -1 && ConFree(id) == 0);
    ticks(2);
    CHECK(after_one && q->done == sequence && q->count == 4u);
    return pool_used() == used;
}

static volatile uint32_t swap_sequence;
static volatile uint32_t swap_width;

/* What a host stopped inside the swap reads: the entry open, the old size still in it. */
static void look_in_swap(VConsole *c)
{
    volatile ConRecordEntry *e = &record_of_info()->entries[c->id - 1];

    swap_sequence = e->sequence;
    swap_width = e->width;
}

/* ConResize's swap opens the entry before it changes the console's grid, size, top or cursor, so
 * a host stopped there finds the sequence odd and refuses the entry, and closes it after. */
bool test_con_record_swap(void)
{
    volatile ConRecordEntry *e;
    uint32_t used = pool_used();
    int32_t id = ConCreate(30, 6);
    int32_t resized;
    uint32_t before;
    uint32_t after;
    bool ok;

    CHECK(id > VCON_SYSTEM);
    e = &record_of_info()->entries[id - 1];
    before = e->sequence;
    swap_sequence = 0;
    vcon_swap_hook = &look_in_swap;
    resized = ConResize(id, 40, 10);
    vcon_swap_hook = NULL;
    after = e->sequence;
    ok = resized == 0 && e->width == 40u && e->height == 10u && live_matches(e, vcon_get(id));
    CHECK(ConFree(id) == 0 && ok);
    CHECK(swap_sequence == before + 1u && swap_sequence % 2u == 1u && swap_width == 30u);
    CHECK(after == before + 2u);
    return pool_used() == used;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
