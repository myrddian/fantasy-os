#include "test.h"

#include "../con_record.h"
#include "../input.h"

/* The console record (spec/abi/kernel-v6.md#the-console-record), read as the host reads it,
 * through info-block word 15, and its request slot, written as the host writes it. */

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

    return r->version == 1u && r->entries_count == 64u && r->entry_bytes == 44u &&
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

/* Asks for count events on console id through the request slot, as the host does, waits a
 * tick and returns what the kernel left in count, or -100 when done did not follow. */
static int32_t request(int32_t id, const uint32_t *events, uint32_t count)
{
    volatile ConRequest *q = &record_of_info()->request;
    uint32_t sequence = q->done + 1u;
    uint32_t i;

    q->id = (uint32_t)id;
    q->count = count;
    for (i = 0; i < count && i < CON_RECORD_EVENTS; i++) {
        q->events[i] = events[i];
    }
    q->sequence = sequence;
    ticks(1);
    return q->done == sequence ? (int32_t)q->count : -100;
}

/* Three events reach a reading foreground in order within a tick. A free id is -4, and a console
 * with no foreground or an event ConPush refuses pushes nothing. */
bool test_con_record_request(void)
{
    static const uint32_t abc[3] = { CHAR('a'), CHAR('b'), CHAR('c') };
    static const uint32_t refused[2] = { 0x08000A28u, CHAR('x') };
    uint32_t used = pool_used();
    int32_t id = ConCreate(20, 4);
    int32_t task;

    got[0] = got[1] = got[2] = 0;
    CHECK(id > VCON_SYSTEM && ConChildren(id) == 0);
    task = TaskSpawnFn(&reader, "reader", TASK_INTERACTIVE, 0);
    CHECK(task > 0 && ConChildren(0) == 0);
    ticks(2);
    CHECK(request(id, abc, 3) == 3);
    CHECK(TaskWait(task) == 0 && got[0] == 'a' && got[1] == 'b' && got[2] == 'c');
    CHECK(request(id, abc, 3) == 0 && request(id, refused, 2) == 0);
    CHECK(ConFree(id) == 0 && request(id, abc, 1) == KERR_INVALID);
    CHECK(request(VCON_CAPACITY + 1, abc, 1) == KERR_INVALID);
    return pool_used() == used;
}
