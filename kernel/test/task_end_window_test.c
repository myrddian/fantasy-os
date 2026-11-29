#include "test.h"

#include "../vcon.h"

/* The windows of a task's end (task_end.c, kernel_window in sched.c): a kill that frees a
 * console, a pixel console's orphan surface and the task's page runs serves interrupts between
 * its steps. kernel_window_hook stands in for an interrupt in each window. It wakes the ending
 * task, as an interrupt's wake would, which must be dropped; asks for a switch, which must wait;
 * and takes and frees a page, an allocation racing the stepped frees, which must find the pool
 * consistent and only ever shrinking in use. */

#define SMALL_W 64
#define SMALL_H 64

static volatile int32_t made_console;
static volatile bool settled;
static Task *ending;
static Task *killer;
static volatile bool rival_ran;
static uint32_t windows;
static uint32_t last_used;
static bool window_ok;

/* Makes a console of its own and sleeps, to be killed. */
static void console_maker(void)
{
    made_console = ConCreate(0, 0);
    settled = true;
    for (;;) {
        TaskSleep(1000);
    }
}

/* Sleeps on the console it was started on, to be killed. */
static void sitter(void)
{
    settled = true;
    for (;;) {
        TaskSleep(1000);
    }
}

/* A task of the killer's priority, ready during the kill: a switch in a window would run it. */
static void rival(void)
{
    rival_ran = true;
}

static void in_window(void)
{
    uint32_t used = memory_pages_used();
    uint32_t page;

    windows++;
    sched_ready(ending);
    Schedule();
    page = PagesAlloc(1);
    window_ok = window_ok && sched_current() == killer && !rival_ran;
    window_ok = window_ok && ending->entry->state != TASK_READY && used <= last_used;
    window_ok = window_ok && page != 0;
    if (page != 0) {
        PagesFree(page, 1);
    }
    last_used = used;
}

/* Kills task id with the hook in place, a rival ready, and returns whether every window found
 * what it should, with at least min windows. */
static bool kill_in_windows(int32_t id, uint32_t min)
{
    int32_t other = TaskSpawnFn(&rival, "rival", TASK_SYSTEM, 0);

    ending = task_get((uint32_t)id);
    killer = sched_current();
    rival_ran = false;
    windows = 0;
    last_used = memory_pages_used();
    window_ok = other > 0;
    kernel_window_hook = &in_window;
    window_ok = TaskKill(id) == 0 && window_ok;
    kernel_window_hook = NULL;
    TaskWait(other);
    return window_ok && windows >= min && rival_ran &&
           kernel_task_table[id].state == TASK_FREE;
}

static void wait_settled(void)
{
    while (!settled) {
        TaskSleep(10);
    }
}

/* A task that made a console, killed: its console and runs go back, a window after each step. */
bool test_task_end_windows(void)
{
    uint32_t used = memory_pages_used();
    int32_t id;
    bool ok;

    settled = false;
    made_console = 0;
    id = TaskSpawnFn(&console_maker, "maker", TASK_BACKGROUND, 2);
    CHECK(id > 0);
    wait_settled();
    CHECK(made_console > VCON_SYSTEM);
    ok = kill_in_windows(id, 8);
    return ok && vcon_get(made_console) == NULL && memory_pages_used() == used;
}

/* A task that holds a freed pixel console's surface, killed: the orphan's free is one more
 * stepped free. */
bool test_task_end_orphan_window(void)
{
    uint32_t used = memory_pages_used();
    int32_t console = ConCreatePixels(SMALL_W, SMALL_H);
    int32_t id;
    uint32_t held;
    bool ok;

    CHECK(console > VCON_SYSTEM);
    settled = false;
    ConChildren(console);
    id = TaskSpawnFn(&sitter, "sitter", TASK_BACKGROUND, 1);
    ConChildren(0);
    CHECK(id > 0);
    wait_settled();
    CHECK(ConFree(console) == 0);
    held = memory_pages_used();
    ok = held > used && kill_in_windows(id, 8);
    return ok && memory_pages_used() == used;
}
