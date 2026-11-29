#include "con_record.h"

#include "input.h"

/* The console record (spec/abi/kernel-v6.md#the-console-record). The console paths call
 * con_record_update when a console's kind, owner, size, grid or shown flag changes. The cursor,
 * the ring's top and the change counter are not copied, which would cost every printed
 * character a copy or the timer tick a scan: an entry gives their addresses in the console
 * object, which never moves while the console exists (ruling G1-R5). The timer tick only takes
 * the host's request, if one waits, and pushes its events with ConPush's rules. */

static ConRecord record;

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
    record.version = CON_RECORD_VERSION;
    record.entries_count = CON_RECORD_ENTRIES;
    record.entry_bytes = sizeof(ConRecordEntry);
}

/* Copies console c, or nothing for a console that is not ready, into entry e. */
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
    } else {
        e->kind = CON_KIND_TEXT;
        e->owner = (uint32_t)c->owner;
        e->width = (uint32_t)c->width;
        e->height = (uint32_t)c->height;
        e->grid = (uint32_t)c->cells;
        e->live = (uint32_t)&c->top;
        e->changes = (uint32_t)&c->changes;
        e->shown = c->shown ? 1u : 0u;
    }
    e->surface = 0;
    e->surface_bytes = 0;
}

/* Copies console id into its entry, the sequence odd while it writes. */
void con_record_update(int32_t id)
{
    volatile ConRecordEntry *e;
    uint32_t sequence;

    if (id < 1 || id > (int32_t)CON_RECORD_ENTRIES) {
        return;
    }
    e = &record.entries[id - 1];
    sequence = e->sequence;
    e->sequence = sequence + 1u;
    fill(e, vcon_slot(id));
    e->sequence = sequence + 2u;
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

/* The timer tick's part: the host's request, one compare when none waits. */
void con_record_tick(void)
{
    volatile ConRequest *r = &record.request;
    uint32_t sequence = r->sequence;

    if (sequence != r->done) {
        r->count = (uint32_t)push_request(r);
        r->done = sequence;
    }
}
