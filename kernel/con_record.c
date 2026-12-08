/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "con_record.h"

#include "input.h"

/* The console record (spec/abi/kernel-v6.md#the-console-record). The console paths call
 * con_record_update when a console's kind, owner, size, grid or shown flag changes. The cursor,
 * the ring's top and the change counter are not copied, which would cost every printed
 * character a copy or the timer tick a scan: an entry gives their addresses in the console
 * object, which never moves while the console exists (ruling G1-R5). The timer tick only takes
 * the host's request, if one waits, and pushes its events with ConPush's rules, 4 a tick. */

#define EVENTS_PER_TICK 4u

static __shared ConRecord record; /* the host writes its request; the tick serves it */
static uint32_t serving;           /* the sequence of the request being pushed */
static uint32_t taken;             /* and the events of it pushed so far */

volatile ConRecord *con_record(void)
{
    return &record;
}

uint32_t con_record_address(void)
{
    return (uint32_t)&record;
}

/* An empty record of version 1, before the first console opens. */
void con_record_init(void)
{
    uint32_t i;
    volatile uint32_t *words = (volatile uint32_t *)&record;

    for (i = 0; i < sizeof record / 4u; i++) {
        words[i] = 0;
    }
    serving = 0;
    taken = 0;
    record.version = CON_RECORD_VERSION;
    record.entries_count = CON_RECORD_ENTRIES;
    record.entry_bytes = sizeof(ConRecordEntry);
}

/* Copies console c, or nothing for a console that is not ready, into entry e, with a pixel
 * console's surface. */
static void fill(volatile ConRecordEntry *e, VConsole *c)
{
    if (c == NULL || !c->ready) {
        e->kind = CON_KIND_FREE;
        e->owner = 0;
        e->width = 0;
        e->height = 0;
        e->grid = 0;
        e->live = 0;
        e->changes = 0;
        e->shown = 0;
        e->serial = 0;
    } else {
        e->kind = vcon_is_pixels(c) ? CON_KIND_PIXEL : CON_KIND_TEXT;
        e->owner = (uint32_t)c->owner;
        e->width = (uint32_t)c->width;
        e->height = (uint32_t)c->height;
        e->grid = (uint32_t)c->cells;
        e->live = (uint32_t)&c->top;
        e->changes = (uint32_t)&c->changes;
        e->shown = c->shown ? 1u : 0u;
        e->serial = c->serial;
    }
    e->surface = 0;
    e->surface_bytes = 0;
    e->surface_w = 0;
    e->surface_h = 0;
    if (c != NULL && c->ready && vcon_is_pixels(c)) {
        e->surface = (uint32_t)c->surface;
        e->surface_bytes = (uint32_t)(c->surface_w * c->surface_h);
        e->surface_w = (uint32_t)c->surface_w;
        e->surface_h = (uint32_t)c->surface_h;
    }
}

/* Opens console id's entry: its sequence becomes odd, so a host that stops the machine before
 * con_record_end knows the entry and the console's live fields may disagree. */
void con_record_begin(int32_t id)
{
    volatile ConRecordEntry *e;

    if (id < 1 || id > (int32_t)CON_RECORD_ENTRIES) {
        return;
    }
    e = &record.entries[id - 1];
    if (e->sequence % 2u == 0) {
        e->sequence++;
    }
}

/* Copies console id into its entry and closes it, the sequence even again. */
void con_record_end(int32_t id)
{
    volatile ConRecordEntry *e;

    if (id < 1 || id > (int32_t)CON_RECORD_ENTRIES) {
        return;
    }
    e = &record.entries[id - 1];
    if (e->sequence % 2u == 0) {
        e->sequence++;
    }
    fill(e, vcon_slot(id));
    e->sequence++;
}

void con_record_update(int32_t id)
{
    con_record_end(id);
}

/* Pushes up to EVENTS_PER_TICK more of the request's events in order, as ConPush would, from
 * the taken-th on. Returns false once the request is over: all its events pushed, one refused, or
 * its console gone, which leaves the result in count. A request costs a tick for every 4 of its
 * events, which bounds what a tick that carries one adds to its span with interrupts off: up to
 * about 13,042 clocks, the one exception to the 8,295-clock limit (ruling G1-R7).
 *
 * A request of more than 4 events is read again from the slot on each of its ticks: its id,
 * count, serial and events are the host's words, not copies. That is safe because the host
 * writes the slot only while the sequence equals done, so the words are frozen from the tick
 * that first sees the request to the one that sets done, and only then does the kernel write
 * its result over count. */
static bool push_request(volatile ConRequest *r)
{
    int32_t id = (int32_t)r->id;
    uint32_t count = r->count < CON_RECORD_EVENTS ? r->count : CON_RECORD_EVENTS;
    VConsole *c = vcon_get(id);
    uint32_t stop = taken + EVENTS_PER_TICK < count ? taken + EVENTS_PER_TICK : count;

    if (c == NULL || c->serial != r->serial) {
        r->count = taken != 0 ? taken : (uint32_t)KERR_INVALID;
        return false;
    }
    while (taken < stop && vcon_pushable(r->events[taken]) &&
           input_console_put(id, r->events[taken])) {
        taken++;
    }
    if (taken < stop || taken == count) {
        r->count = taken;
        return false;
    }
    return true;
}

/* The timer tick's part: the host's request, one compare when none waits. */
void con_record_tick(void)
{
    volatile ConRequest *r = &record.request;
    uint32_t sequence = r->sequence;

    if (sequence == r->done) {
        return;
    }
    if (sequence != serving) {
        serving = sequence;
        taken = 0;
    }
    if (!push_request(r)) {
        r->done = sequence;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
