#include "con_record.h"

#include "input.h"

/* The console record (spec/abi/kernel-v6.md#the-console-record). The console paths call
 * con_record_update when a console's kind, owner, size or shown flag changes. The writes that
 * every printed character makes, to the cursor, the ring's top and the change counter, are not
 * copied as they happen, which would slow each character: the timer tick copies each live
 * console whose copy they left behind. The tick also takes the host's request, if one waits,
 * and pushes its events with ConPush's rules. Every routine runs with interrupts off. */

#define CHECKS_PER_TICK 8u /* the live consoles a tick compares with their entries */
#define COPIES_PER_TICK 1u /* and the most it copies */

static ConRecord record;
/* The live consoles, those whose entry is not free, in no order, each with the console it copies,
 * so a tick's check is a compare of two counters. */
static const VConsole *watched[CON_RECORD_ENTRIES];
static uint8_t live_ids[CON_RECORD_ENTRIES];
static uint32_t live_count;
static uint32_t next_check; /* the place in live_ids the next tick's checks start at */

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
    for (i = 0; i < CON_RECORD_ENTRIES; i++) {
        watched[i] = NULL;
    }
    live_count = 0;
    next_check = 0;
    record.version = CON_RECORD_VERSION;
    record.entries_count = CON_RECORD_ENTRIES;
    record.entry_bytes = sizeof(ConRecordEntry);
}

/* Copies console c, or nothing for a console that is not ready, into entry e. */
static void fill(volatile ConRecordEntry *e, const VConsole *c)
{
    if (c == NULL || !c->ready) {
        e->kind = CON_KIND_FREE;
        e->owner = 0;
        e->width = 0;
        e->height = 0;
        e->top = 0;
        e->grid = 0;
        e->cursor_x = 0;
        e->cursor_y = 0;
        e->changes = 0;
        e->shown = 0;
    } else {
        e->kind = CON_KIND_TEXT;
        e->owner = (uint32_t)c->owner;
        e->width = (uint32_t)c->width;
        e->height = (uint32_t)c->height;
        e->top = (uint32_t)c->top;
        e->grid = (uint32_t)c->cells;
        e->cursor_x = (uint32_t)c->cursor_x;
        e->cursor_y = (uint32_t)c->cursor_y;
        e->changes = c->changes;
        e->shown = c->shown ? 1u : 0u;
    }
    e->surface = 0;
    e->surface_bytes = 0;
}

/* Adds console id, whose entry now names c, to the live list, or takes it off for NULL. */
static void watch(int32_t id, const VConsole *c)
{
    uint32_t i;

    if ((watched[id - 1] != NULL) == (c != NULL)) {
        watched[id - 1] = c;
        return;
    }
    watched[id - 1] = c;
    if (c != NULL) {
        live_ids[live_count++] = (uint8_t)id;
        return;
    }
    for (i = 0; i < live_count; i++) {
        if (live_ids[i] == (uint8_t)id) {
            live_ids[i] = live_ids[--live_count];
            return;
        }
    }
}

/* Copies console id into its entry, the sequence odd while it writes. */
void con_record_update(int32_t id)
{
    volatile ConRecordEntry *e;
    VConsole *c;

    if (id < 1 || id > (int32_t)CON_RECORD_ENTRIES) {
        return;
    }
    c = vcon_slot(id);
    e = &record.entries[id - 1];
    e->sequence++;
    fill(e, c);
    e->sequence++;
    watch(id, e->kind != CON_KIND_FREE ? c : NULL);
}

/* Copies the fields that console c's writes move, the ring's top, the cursor and the change
 * counter, into its entry e, the sequence odd while it writes. */
static void refresh(volatile ConRecordEntry *e, const VConsole *c)
{
    uint32_t sequence = e->sequence;

    e->sequence = sequence + 1u;
    e->top = (uint32_t)c->top;
    e->cursor_x = (uint32_t)c->cursor_x;
    e->cursor_y = (uint32_t)c->cursor_y;
    e->changes = c->changes;
    e->sequence = sequence + 2u;
}

/* Compares up to CHECKS_PER_TICK live consoles with their entries, taking turns, and copies up
 * to COPIES_PER_TICK of those whose writes the entry has not seen. Every write that moves the
 * cursor or the ring's top moves the change counter too, a clear's homing step with its last
 * row, so the counter alone tells. A live console is ready: con_record_update takes a console
 * off the list as it is freed. */
static void sync_live(void)
{
    uint32_t checks = live_count < CHECKS_PER_TICK ? live_count : CHECKS_PER_TICK;
    uint32_t place = next_check < live_count ? next_check : 0;
    uint32_t copies = 0;

    for (; checks > 0 && copies < COPIES_PER_TICK; checks--) {
        uint32_t index = (uint32_t)live_ids[place] - 1u;
        const VConsole *c = watched[index];
        volatile ConRecordEntry *e = &record.entries[index];

        if (e->changes != c->changes) {
            refresh(e, c);
            copies++;
        }
        place = place + 1u < live_count ? place + 1u : 0;
    }
    next_check = place;
}

/* Pushes the request's events in order, as ConPush would, stopping at the first one refused.
 * Returns the number pushed, or -4 for an id that names no console. */
static int32_t push_request(volatile ConRequest *r)
{
    int32_t id = (int32_t)r->id;
    uint32_t count = r->count < CON_RECORD_EVENTS ? r->count : CON_RECORD_EVENTS;
    uint32_t i;

    if (vcon_get(id) == NULL) {
        return KERR_INVALID;
    }
    for (i = 0; i < count; i++) {
        uint32_t event = r->events[i];

        if (!vcon_pushable(event) || !input_console_put(id, event)) {
            break;
        }
    }
    return (int32_t)i;
}

/* The timer tick's part: the host's request, then the copies of the consoles written since. */
void con_record_tick(void)
{
    volatile ConRequest *r = &record.request;
    uint32_t sequence = r->sequence;

    if (sequence != r->done) {
        r->count = (uint32_t)push_request(r);
        r->done = sequence;
    }
    sync_live();
}
