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

bool hold_restoring(void)
{
    for (uint32_t i = 0; i < HOLD_CAPACITY; i++) {
        if (graphics_holds[i].state == HOLD_RESTORING) {
            return true;
        }
    }
    return false;
}

/* The hold the save task is to make next, or NULL. */
GraphicsHold *hold_pending(void)
{
    for (uint32_t i = 0; i < HOLD_CAPACITY; i++) {
        if (graphics_holds[i].state == HOLD_SAVING) {
            return &graphics_holds[i];
        }
    }
    return NULL;
}

/* Whether t, a live task or NULL, belongs to hold h, which has not held anything yet: the
 * borrower, and the other threads of its program unless that program is the lender's. */
static bool in_group(const GraphicsHold *h, const Task *t)
{
    const Task *b = h->borrower;

    if (t == b) {
        return true;
    }
    return t != NULL && t->owner == b->owner && b->owner != h->lender->owner &&
           t->entry->state != TASK_FREE && t != h->worker;
}

/* One task holds the file system lock at a time, so the check looks at that task alone. */
static bool group_in_file_call(const GraphicsHold *h)
{
    return in_group(h, fs_call_task());
}

static void hold_one(GraphicsHold *h, Task *t)
{
    task_hold(t, h);
    seq_task_hold(t, SEQ_AUTH_GRAPHICS | SEQ_AUTH_SOUND);
    if (sound_hold(t)) {
        h->sound = t;
    }
}

/* The borrower alone needs no walk of the task table, which keeps the span with the lock short. */
static void hold_group(GraphicsHold *h)
{
    Task *b = h->borrower;

    if (b->owner == h->lender->owner) {
        hold_one(h, b);
        return;
    }
    for (uint32_t i = 0; i < TASK_CAPACITY; i++) {
        Task *t = task_get(i);

        if (t->owner == b->owner && t->entry->state != TASK_FREE && t != h->worker) {
            hold_one(h, t);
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

void hold_save(GraphicsHold *h)
{
    bool taken;

    if (!hold_begin(h)) {
        return;
    }
    save_settle();
    taken = save_take_runs(h);
    kernel_lock();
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
    if (!h->abandoned && h->refused != 0) {
        hold_end_borrower(h, true); /* words were lost: as a save that does not fit */
    } else {
        hold_finish(h);
    }
    kernel_unlock();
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
 * has the screen. Otherwise the key is taken, and a hold starts unless the borrow is still under
 * way, one already saves this borrower, its lender has ended or four borrowers are held. It only
 * readies the save task, which GraphicsLend made, so the interrupt does no more than that. */
bool graphics_hold_key(void)
{
    Task *b = lend_borrower();
    Task *w = hold_worker_task();
    GraphicsHold *h;

    if (b == NULL) {
        return false;
    }
    if (lend_settling()) {
        return true; /* the borrow has not finished: nothing to hold yet */
    }
    h = free_hold();
    if (hold_of(b) != NULL || lend_lender() == NULL || h == NULL || w == NULL) {
        return true;
    }
    memset(h, 0, sizeof *h);
    h->state = HOLD_SAVING;
    h->borrower = b;
    h->lender = lend_lender();
    h->worker = w;
    hold_worker_wake(); /* the interrupt's end, or the next tick, switches to it */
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
