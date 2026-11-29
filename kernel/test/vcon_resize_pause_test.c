#include "test.h"

#include "../vcon.h"

/* A resize's retries and its pause of the writers (spec/abi/kernel-v6.md#console-size-and-cursor),
 * driven by the test kernel's hook between a quiet pass of the kept rows and its swap, so each
 * path runs on every run, whatever the timing. */

static volatile int32_t hook_pass;
static volatile bool paused_quiet;

static uint32_t pool_used(void)
{
    KMemInfo info;

    MemInfo(&info);
    return info.pool_pages_used;
}

/* Writes ch at x, y of console c, as a write the copy has already passed. */
static void write_cell(VConsole *c, int32_t x, int32_t y, uint8_t ch)
{
    kernel_lock();
    vcon_goto(c, x, y);
    vcon_put(c, ch);
    kernel_unlock();
}

/* Writes a Z after the first pass, once. */
static void write_once(VConsole *c, int32_t pass)
{
    hook_pass = pass;
    vcon_resize_hook = NULL;
    write_cell(c, 5, 29, 'Z');
}

/* A write between a pass that saw none and the swap is in the grid the resize installs. */
bool test_vcon_resize_retry(void)
{
    uint8_t cells[40 * 10 * VCON_CELL_BYTES];
    uint32_t used = pool_used();
    int32_t id = ConCreate(0, 0);

    CHECK(id > VCON_SYSTEM);
    write_cell(vcon_get(id), 0, 29, 'L');
    hook_pass = -1;
    vcon_resize_hook = &write_once;
    CHECK(ConResize(id, 40, 10) == 0 && hook_pass == 0 && vcon_resize_hook == NULL);
    CHECK(ConCells(id, cells, sizeof cells) == (int32_t)sizeof cells);
    CHECK(cells[VCON_CELL_BYTES * 9 * 40] == 'L' && cells[VCON_CELL_BYTES * (9 * 40 + 5)] == 'Z');
    CHECK(ConFree(id) == 0);
    return pool_used() == used;
}

/* Prints lines on its console until it is killed. */
static void pause_printer(void)
{
    for (;;) {
        cons32_puts("paused?\n");
    }
}

/* Writes after each of the first VCON_RESIZE_TRIES passes, so none can swap. On the next, the
 * writers are paused: the printer, ready to run, writes nothing while the hook sleeps. */
static void write_until_paused(VConsole *c, int32_t pass)
{
    uint32_t before;

    hook_pass = pass;
    if (pass < VCON_RESIZE_TRIES) {
        write_cell(c, 0, 0, 'W');
        return;
    }
    vcon_resize_hook = NULL;
    before = c->changes;
    TaskSleep(3 * MS_PER_TICK);
    paused_quiet = c->resizing && c->changes == before;
}

bool test_vcon_resize_pause(void)
{
    uint32_t used = pool_used();
    int32_t id = ConCreate(0, 0);
    uint32_t after;
    int32_t task;
    bool ok;

    CHECK(id > VCON_SYSTEM && ConChildren(id) == 0);
    task = TaskSpawnFn(&pause_printer, "pauser", TASK_SYSTEM, 1);
    CHECK(ConChildren(0) == 0 && task > 0);
    TaskSleep(MS_PER_TICK);
    hook_pass = -1;
    paused_quiet = false;
    vcon_resize_hook = &write_until_paused;
    ok = ConResize(id, 60, 20) == 0 && hook_pass == VCON_RESIZE_TRIES && paused_quiet;
    vcon_resize_hook = NULL;
    after = ConChanged(id);
    TaskSleep(2 * MS_PER_TICK);
    ok = ok && !vcon_get(id)->resizing && ConChanged(id) != after;
    ok = TaskKill(task) == 0 && TaskWait(task) == -1 && ok;
    CHECK(ConFree(id) == 0 && ok);
    return pool_used() == used;
}
