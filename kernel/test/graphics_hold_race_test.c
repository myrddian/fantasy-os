#include "lend_fixture.h"

#include "../graphics_lend.h"

/* The hold's edges (review fix round 1): a borrow tried during a GraphicsResume gets -6, words a
 * device refuses end the borrower at a save and keep it held at a restore, and a kill or a
 * lender's end in the middle of a save or a restore leaves the screen and the pool right. The
 * borrower draws on the direct store here, which keeps each save short. */

#define LENDER_KEY 77u

static volatile int32_t child_id, stop, attempts, stolen, ok_a, ok_b, ok_c, ok_d;

static void reset_flags(void)
{
    hold_fx_reset(false);
    hold_fx_direct = 1;
    stop = 0;
    attempts = 0;
    stolen = 0;
    ok_a = 0;
    ok_b = 0;
    ok_c = 0;
    ok_d = 0;
}

/* Holds a new direct-mode borrower and returns its id once the held event is in. */
static int32_t held_child(void)
{
    int32_t child = hold_fx_start_filler();

    child_id = child;
    lend_fx_hold_key();
    return lend_fx_event(3000) == LEND_EVENT(LEND_HELD, child) ? child : 0;
}

static bool lender_display(void)
{
    return graphics_owner() == sched_current() && *CONS32_PRESENT_KEY == LENDER_KEY &&
           *CONS32_VIDEO_RASTER == 1;
}

static void run_lender(void (*fn)(void))
{
    int32_t id;

    lend_fx_console_display();
    id = TaskSpawnFn(fn, "lender", TASK_INTERACTIVE, 1);
    if (id > 0) {
        TaskWait(id);
    }
    lend_fx_tidy();
}

/* Tries GraphicsAcquire whenever a resume restores, until stopped. */
static void rival(void)
{
    while (!stop) {
        if (hold_restoring()) {
            attempts++;
            if (GraphicsAcquire() != KERR_BUSY) {
                stolen = 1;
            }
        }
        TaskSleep(10);
    }
}

static void race_lender(void)
{
    int32_t child = held_child();
    int32_t other = TaskSpawnFn(&rival, "rival", TASK_INTERACTIVE, 1);

    ok_a = child > 0 && GraphicsResume(child) == 0;
    stop = 1;
    TaskWait(other);
    ok_b = graphics_owner() == task_get((uint32_t)child);
    hold_fx_go = 1;
    ok_c = TaskWait(child) == 7 && hold_fx_pages_ok;
    TaskExit(0);
}

/* Important 1: a third task's borrow during the resume is refused and the resumed task owns. */
bool test_hold_resume_race(void)
{
    reset_flags();
    run_lender(&race_lender);
    return ok_a && ok_b && ok_c && attempts > 0 && !stolen && graphics_owner() == NULL;
}

static void lossy_lender(void)
{
    KTaskInfo info;
    int32_t child = hold_fx_start_filler();

    save_test_lose = 1;
    lend_fx_hold_key();
    ok_a = lend_fx_event(3000) == (LEND_EVENT(LEND_RETURNED, child) | LEND_NO_SPACE) &&
           TaskWait(child) == -1 && lender_display();
    hold_fx_reset(false); /* a second borrower; reset_flags would clear ok_a */
    hold_fx_direct = 1;
    child = held_child();
    save_test_lose = 1;
    ok_b = child > 0 && GraphicsResume(child) == KERR_IO && TaskInfo(child, &info) == 0 &&
           info.state == TASK_HELD && lender_display();
    ok_c = GraphicsResume(child) == 0 && hold_fx_marks_hold();
    hold_fx_go = 1;
    ok_d = TaskWait(child) == 7 && hold_fx_pages_ok;
    TaskExit(0);
}

/* Important 3: a lossy save ends the borrower as a save that does not fit; a lossy restore
 * returns -5 and keeps it held, and a second resume succeeds. */
bool test_hold_lossy(void)
{
    reset_flags();
    run_lender(&lossy_lender);
    return ok_a && ok_b && ok_c && ok_d && save_test_lose == 0;
}

static bool wait_no_hold(int32_t child)
{
    for (uint32_t polls = 0; polls < 200; polls++) {
        if (hold_of(task_get((uint32_t)child)) == NULL) {
            return true;
        }
        TaskSleep(10);
    }
    return false;
}

static volatile int32_t victim, seen_saving;

/* At system priority, as HOLD runs, so it gets turns while HOLD copies: once the save of
 * child_id has taken its runs, it kills victim. */
static void watcher(void)
{
    for (uint32_t polls = 0; polls < 400; polls++) {
        GraphicsHold *h = hold_of(task_get((uint32_t)child_id));

        if (h != NULL && h->state == HOLD_SAVING && h->runs[0] != 0) {
            seen_saving = 1;
            TaskKill(victim);
            return;
        }
        TaskSleep(5);
    }
}

static void kill_saving_lender(void)
{
    int32_t child = hold_fx_start_filler();
    uint32_t before = lend_fx_pool_used();

    child_id = child;
    victim = child;
    TaskSpawnFn(&watcher, "watcher", TASK_SYSTEM, 1);
    lend_fx_hold_key();
    ok_a = GraphicsResume(child) == KERR_BUSY; /* HOLD has not run yet: the save is pending */
    ok_b = TaskWait(child) == -1 && lend_fx_event(3000) == LEND_EVENT(LEND_RETURNED, child);
    ok_c = wait_no_hold(child) && lend_fx_pool_used() == before - 1u && lender_display();
    TaskExit(0);
}

/* A kill during the save: the borrower's end returns the screen, HOLD drops its runs, and a
 * resume meanwhile is -6. */
bool test_hold_kill_saving(void)
{
    reset_flags();
    seen_saving = 0;
    run_lender(&kill_saving_lender);
    return seen_saving && ok_a && ok_b && ok_c && graphics_owner() == NULL;
}

/* Kills the held child once a resume restores it. */
static void killer(void)
{
    for (uint32_t polls = 0; polls < 300 && !hold_restoring(); polls++) {
        TaskSleep(5);
    }
    ok_d = hold_restoring() && TaskKill(child_id) == 0;
}

static void kill_restoring_lender(void)
{
    int32_t child = held_child();
    uint32_t before = lend_fx_pool_used();
    int32_t other = TaskSpawnFn(&killer, "killer", TASK_INTERACTIVE, 1);

    ok_a = child > 0 && GraphicsResume(child) == KERR_INVALID;
    TaskWait(other);
    ok_b = TaskWait(child) == -1 && hold_of(task_get((uint32_t)child)) == NULL;
    ok_c = lender_display() && lend_fx_pool_used() < before; /* the save and the child's heap */
    TaskExit(0);
}

/* A kill during the restore: the call gives -4 and the lender keeps its display. */
bool test_hold_kill_restoring(void)
{
    reset_flags();
    run_lender(&kill_restoring_lender);
    return ok_a && ok_b && ok_c && ok_d && graphics_owner() == NULL;
}

static volatile int32_t lender_id;

static void leave_saving_lender(void)
{
    int32_t child = hold_fx_start_filler();

    child_id = child;
    victim = lender_id;
    TaskSpawnFn(&watcher, "watcher", TASK_SYSTEM, 1);
    lend_fx_hold_key();
    lend_fx_wait(&stop, 3000); /* the watcher kills this task first */
    TaskExit(0);
}

/* A lender's end during the save: HOLD ends the borrower when the save is done. */
bool test_hold_lender_ends_saving(void)
{
    uint32_t before = lend_fx_pool_used();

    reset_flags();
    seen_saving = 0;
    lend_fx_console_display();
    lender_id = TaskSpawnFn(&leave_saving_lender, "lender", TASK_INTERACTIVE, 1);
    if (lender_id <= 0 || TaskWait(lender_id) != -1) {
        return false;
    }
    lend_fx_tidy();
    return seen_saving && TaskWait(child_id) == -1 && wait_no_hold(child_id) &&
           lend_fx_pool_used() == before && graphics_owner() == NULL && *CONS32_MODE == 1;
}
