#include "graphics_lend.h"

/* The save task, HOLD (spec/abi/kernel-v6.md#the-hold-key). The input interrupt cannot copy
 * 2.2 MiB, and making a task there would keep interrupts off for its whole set-up, so GraphicsLend
 * makes HOLD in the lender's call, at system priority, and the hold key only readies it. HOLD
 * sleeps until a hold waits for it, makes the save, and sleeps again; once nothing is lent or
 * borrowed and no save waits, it ends. TaskKill refuses it. Called with the lock held. */

static Task *worker; /* the save task, or NULL */

Task *hold_worker_task(void)
{
    return worker;
}

bool graphics_hold_worker(int32_t id)
{
    return worker != NULL && id == (int32_t)worker->entry->id;
}

void hold_worker_wake(void)
{
    if (worker != NULL && worker->entry->state == TASK_BLOCKED) {
        sched_ready(worker);
    }
}

/* Sleeps until a save waits, which it returns, or until nothing needs the task, for NULL. */
static GraphicsHold *next_save(Task *self)
{
    GraphicsHold *h;

    for (;;) {
        h = hold_pending();
        if (h != NULL || !lend_active()) {
            return h;
        }
        self->entry->state = TASK_BLOCKED;
        Schedule();
    }
}

static void hold_worker(void)
{
    Task *self = sched_current();
    GraphicsHold *h;

    for (;;) {
        kernel_lock();
        h = next_save(self);
        if (h == NULL) {
            worker = NULL;
            task_end(self, 0); /* does not return */
        }
        kernel_unlock();
        hold_save(h);
    }
}

/* Makes HOLD unless it runs already: 0, or -7 when no task slot is free. */
int32_t hold_worker_start(void)
{
    Task *task;
    int32_t id;

    if (worker != NULL) {
        return 0;
    }
    id = task_prepare(&hold_worker, (uint32_t)&hold_worker, "HOLD", TASK_SYSTEM, 0, NULL, &task);
    if (id < 0) {
        return KERR_TOO_MANY;
    }
    worker = task;
    task_start(task);
    return 0;
}
