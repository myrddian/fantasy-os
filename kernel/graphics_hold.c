#include "graphics_lend.h"

#include "seq_internal.h"
#include "vcon.h"

#include <string.h>

/* The hold key and GraphicsResume (spec/abi/kernel-v6.md#the-hold-key, ADR 0028 §3 and A1).
 * Ctrl+Alt+F12 while a borrower has the screen starts a save task, HOLD, at system priority,
 * since the input interrupt cannot copy 2.4 MiB. The task waits until no task of the hold is in
 * a file call, holds them (task_hold.c), ends their graphics and sound sequencer jobs, silences
 * sound, keeps the register words and cancels the Blitter queue, waits for the Blitter and any
 * draining job, copies the save list into pool runs (graphics_save.c) and gives the lender the
 * screen with a held event. GraphicsResume copies it all back in the caller's time and lends the
 * screen again. A hold holds the borrower and the other threads of its program, but only the
 * borrower when it is a thread of the lender's own program. */

#define HOLD_NAME "HOLD"

GraphicsHold graphics_holds[HOLD_CAPACITY];

GraphicsHold *hold_of(const Task *borrower)
{
    for (uint32_t i = 0; i < HOLD_CAPACITY; i++) {
        if (graphics_holds[i].state != HOLD_FREE && graphics_holds[i].borrower == borrower) {
            return &graphics_holds[i];
        }
    }
    return NULL;
}

static GraphicsHold *hold_of_worker(const Task *worker)
{
    for (uint32_t i = 0; i < HOLD_CAPACITY; i++) {
        if (graphics_holds[i].state == HOLD_SAVING && graphics_holds[i].worker == worker) {
            return &graphics_holds[i];
        }
    }
    return NULL;
}

bool graphics_hold_worker(int32_t id)
{
    return id > 0 && id < (int32_t)TASK_CAPACITY && hold_of_worker(task_get((uint32_t)id)) != NULL;
}

/* Whether t, a live task, belongs to hold h, which has not held anything yet. */
static bool in_group(const GraphicsHold *h, const Task *t)
{
    const Task *b = h->borrower;

    if (t == b) {
        return true;
    }
    return t->entry->id != 0 && t->entry->state != TASK_FREE && t != h->worker &&
           b->owner != h->lender->owner && t->owner == b->owner;
}

static bool group_in_file_call(const GraphicsHold *h)
{
    for (uint32_t i = 0; i < TASK_CAPACITY; i++) {
        Task *t = task_get(i);

        if (in_group(h, t) && fs_call_active(t)) {
            return true;
        }
    }
    return false;
}

static void hold_group(GraphicsHold *h)
{
    for (uint32_t i = 0; i < TASK_CAPACITY; i++) {
        Task *t = task_get(i);

        if (in_group(h, t)) {
            task_hold(t, h);
            seq_task_hold(t, SEQ_AUTH_GRAPHICS | SEQ_AUTH_SOUND);
            if (sound_hold(t)) {
                h->sound = t;
            }
        }
    }
}

/* Puts every task h still holds back where it was, and frees h and its runs. */
void hold_drop(GraphicsHold *h)
{
    for (uint32_t i = 0; i < TASK_CAPACITY; i++) {
        Task *t = task_get(i);

        if (t->hold == h) {
            task_unhold(t);
        }
    }
    save_free_runs(h);
    memset(h, 0, sizeof *h);
}

/* The save task's start: false, having dropped h, when the borrower ended first. */
static bool hold_begin(GraphicsHold *h)
{
    kernel_lock();
    while (!h->abandoned && h->lender != NULL && group_in_file_call(h)) {
        kernel_unlock();
        TaskSleep(10);
        kernel_lock();
    }
    if (h->abandoned || h->lender == NULL) {
        hold_drop(h); /* an abandoned borrower's end returned the screen */
        kernel_unlock();
        return false;
    }
    hold_group(h);
    save_capture_registers(h);
    vcon_seq_cancel();
    *CONS32_GRAPHICS_RELEASE = 1;
    *CONS32_BLIT_QUEUE_CONTROL = 0;
    kernel_unlock();
    return true;
}

/* Ends h's borrower, which the hold cannot keep: the pool has no room for the save, or its
 * lender ended. The borrower's end then returns the screen. */
static void hold_end_borrower(GraphicsHold *h, bool no_space)
{
    Task *b = h->borrower;

    h->no_space = no_space;
    for (uint32_t i = 0; i < TASK_CAPACITY; i++) {
        Task *t = task_get(i);

        if (t->hold == h) {
            task_unhold(t);
        }
    }
    TaskKill((int32_t)b->entry->id); /* h saves, so the borrower's end leaves it to the caller */
    hold_drop(h);
}

/* The save task's end: the lender gets the screen and a held event. */
static void hold_finish(GraphicsHold *h)
{
    if (h->abandoned) {
        hold_drop(h);
        return;
    }
    if (h->lender == NULL) {
        hold_end_borrower(h, false);
        return;
    }
    h->worker = NULL;
    h->state = HOLD_HELD;
    lend_return(h->borrower, LEND_HELD);
}

static void hold_save(GraphicsHold *h)
{
    bool taken;

    if (!hold_begin(h)) {
        return;
    }
    save_settle();
    kernel_lock();
    taken = !h->abandoned && save_take_runs(h);
    if (!taken && !h->abandoned) {
        hold_end_borrower(h, true);
        kernel_unlock();
        return;
    }
    kernel_unlock();
    if (save_memories(h, false)) {
        save_pages(h);
    }
    kernel_lock();
    hold_finish(h);
    kernel_unlock();
}

static void hold_worker(void)
{
    GraphicsHold *h;

    kernel_lock();
    h = hold_of_worker(sched_current());
    kernel_unlock();
    if (h != NULL) {
        hold_save(h);
    }
    TaskExit(0);
}

static GraphicsHold *free_hold(void)
{
    for (uint32_t i = 0; i < HOLD_CAPACITY; i++) {
        if (graphics_holds[i].state == HOLD_FREE) {
            return &graphics_holds[i];
        }
    }
    return NULL;
}

/* Ctrl+Alt+F12 from the input routing: false, so the key goes on as any other, when no borrower
 * has the screen. Otherwise the key is taken, and a hold starts unless one already saves this
 * borrower, its lender has ended, four borrowers are held or no task slot is free. */
bool graphics_hold_key(void)
{
    Task *b = lend_borrower();
    GraphicsHold *h;
    Task *w;
    int32_t made;

    if (b == NULL) {
        return false;
    }
    h = free_hold();
    if (hold_of(b) != NULL || lend_lender() == NULL || h == NULL) {
        return true;
    }
    made = task_prepare(&hold_worker, (uint32_t)&hold_worker, HOLD_NAME, TASK_SYSTEM, 0, NULL, &w);
    if (made < 0) {
        return true;
    }
    memset(h, 0, sizeof *h);
    h->state = HOLD_SAVING;
    h->borrower = b;
    h->lender = lend_lender();
    h->worker = w;
    sched_ready(w); /* the interrupt's end, or the next tick, switches to it */
    return true;
}

/* An ending task's holds: a held borrower's save is freed and the rest of its program runs on,
 * or, while a copy runs, the copier drops it. A lender's end ends the borrowers it holds, which
 * nobody could resume. */
void hold_task_end(Task *task)
{
    task->hold = NULL; /* so no drop below puts the ending task back on a queue */
    for (uint32_t i = 0; i < HOLD_CAPACITY; i++) {
        GraphicsHold *h = &graphics_holds[i];

        if (h->state != HOLD_FREE && h->lender == task) {
            h->lender = NULL;
            if (h->state != HOLD_SAVING) {
                h->state = HOLD_HELD;
                task_release(h->borrower, KERR_NOT_FOUND);
            }
        }
        if (h->state != HOLD_FREE && h->borrower == task) {
            if (h->state == HOLD_HELD) {
                hold_drop(h);
            } else {
                h->abandoned = true;
            }
        }
    }
}
