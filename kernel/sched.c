#include "kernel.h"

/* The scheduler (spec/abi/kernel-v1.md#scheduling): one FIFO ready queue per priority, a sleep
 * list sorted by wake tick, the timer 0 handler, yield and sleep.
 *
 * Every scheduler operation runs with interrupts off. kernel_lock and kernel_unlock nest, and the
 * depth belongs to the running task: a switch saves it in the old task's control block and loads
 * the new task's, and each context keeps its own IE. So a task that blocks while it holds the
 * lock resumes holding it, and the timer handler, which counts itself as one level, never
 * enables interrupts inside itself. The idle task is never queued: it runs when no queue holds a
 * task, and every task outranks it. */

#define IRQ_TIMER_0 1u

static Task *ready_head[TASK_PRIORITIES];
static Task *ready_tail[TASK_PRIORITIES];
static Task *sleepers;
static Task *idle_task;
static Task *current;
static uint32_t depth;
static uint32_t ticks;
static uint32_t slice_left;
static bool scheduling; /* set while Schedule runs, to catch a reentry */

__interrupt void sched_tick(void);

void kernel_lock(void)
{
    __builtin_di();
    depth++;
}

void kernel_unlock(void)
{
    if (depth == 0) {
        Panic("kernel_unlock without kernel_lock");
    }
    depth--;
    if (depth == 0) {
        __builtin_ei();
    }
}

/* Boot runs as the idle task, with interrupts off: one lock level until sched_start. */
void sched_init(Task *idle)
{
    idle_task = idle;
    current = idle;
    depth = 1;
    slice_left = SLICE_TICKS;
}

/* Starts timer 0 and enables interrupts, ending boot's lock level. */
void sched_start(void)
{
    __builtin_setivec(sched_tick);
    sched_set_period(TIMER_PERIOD_EDGES);
    *CONS32_IRQ_ENABLE |= IRQ_TIMER_0;
    kernel_unlock();
}

/* The real kernel keeps TIMER_PERIOD_EDGES. The test kernel shortens it for a stress test. */
void sched_set_period(uint32_t edges)
{
    *CONS32_TIMER_PERIOD(0) = edges;
}

Task *sched_current(void)
{
    return current;
}

static bool outranks(const Task *a, const Task *b)
{
    return a != idle_task && (b == idle_task || a->entry->priority < b->entry->priority);
}

void sched_ready(Task *task)
{
    uint32_t level = task->entry->priority;

    task->entry->state = TASK_READY;
    task->next = NULL;
    if (ready_tail[level] == NULL) {
        ready_head[level] = task;
    } else {
        ready_tail[level]->next = task;
    }
    ready_tail[level] = task;
}

/* Unlinks task from list, and returns the task before it, or NULL when it was first or absent. */
static Task *unlink(Task **list, Task *task)
{
    Task *before = NULL;
    Task *at = *list;

    while (at != NULL && at != task) {
        before = at;
        at = at->next;
    }
    if (at == NULL) {
        return NULL;
    }
    if (before == NULL) {
        *list = task->next;
    } else {
        before->next = task->next;
    }
    task->next = NULL;
    return before;
}

/* Takes task off its ready queue or the sleep list, whichever holds it. */
void sched_remove(Task *task)
{
    uint32_t level = task->entry->priority;

    if (task->entry->state == TASK_READY) {
        Task *before = unlink(&ready_head[level], task);

        if (ready_tail[level] == task) {
            ready_tail[level] = before;
        }
    } else if (task->entry->state == TASK_SLEEPING) {
        unlink(&sleepers, task);
    }
}

static Task *take_highest(void)
{
    uint32_t level;

    for (level = 0; level < TASK_PRIORITIES; level++) {
        Task *task = ready_head[level];

        if (task != NULL) {
            ready_head[level] = task->next;
            if (ready_head[level] == NULL) {
                ready_tail[level] = NULL;
            }
            task->next = NULL;
            return task;
        }
    }
    return idle_task;
}

/* Makes next the running task. The caller switches to its context. */
static void enter(Task *next)
{
    current = next;
    depth = next->depth;
    slice_left = SLICE_TICKS;
    next->entry->state = TASK_RUNNING;
    info_set(INFO_CURRENT_TASK, next->entry->id);
}

/* Runs the highest-priority ready task, which may be the caller. A running caller goes to the
 * back of its queue first; a caller that is sleeping or blocked stays off the queues. Called
 * with the lock held; the caller resumes here when it next runs. */
void Schedule(void)
{
    Task *prev = current;
    Task *next;

    if (scheduling || depth == 0) {
        Panic("Schedule reentered or called without the lock");
    }
    scheduling = true;
    if (prev != idle_task && prev->entry->state == TASK_RUNNING) {
        sched_ready(prev);
    }
    next = take_highest();
    if (next == prev) {
        slice_left = SLICE_TICKS;
        prev->entry->state = TASK_RUNNING;
        scheduling = false;
        return;
    }
    if (prev == idle_task) {
        prev->entry->state = TASK_READY; /* only once it is switched out, so idling shows running */
    }
    prev->depth = depth;
    enter(next);
    scheduling = false;
    __builtin_switch_context(prev->context, next->context);
}

/* Switches away from the running task, which has ended, for good. */
void sched_leave(void)
{
    Task *next = take_highest();

    enter(next);
    __builtin_switch_context(0, next->context);
    Panic("sched_leave resumed");
}

/* Schedules when a ready task outranks the running one, as after a wake or a spawn. */
void sched_preempt(void)
{
    uint32_t level;

    for (level = 0; level < TASK_PRIORITIES; level++) {
        if (ready_head[level] != NULL) {
            if (outranks(ready_head[level], current)) {
                Schedule();
            }
            return;
        }
    }
}

static bool due(const Task *task)
{
    return (int32_t)(ticks - task->wake_tick) >= 0;
}

static void wake_sleepers(void)
{
    while (sleepers != NULL && due(sleepers)) {
        Task *task = sleepers;

        sleepers = task->next;
        sched_ready(task);
    }
}

/* Timer 0: one tick. It ends the running task's slice and lets a woken task that outranks the
 * running one in at once. */
__interrupt void sched_tick(void)
{
    depth++;
    *CONS32_TIMER_EXPIRED(0) = 1;
    *CONS32_IRQ_ACK = IRQ_TIMER_0;
    ticks++;
    info_set(INFO_TICKS, ticks);
    wake_sleepers();
    slice_left--;
    if (slice_left == 0) {
        Schedule();
    } else {
        sched_preempt();
    }
    depth--;
}

void TaskYield(void)
{
    kernel_lock();
    Schedule();
    kernel_unlock();
}

static void sleep_until(uint32_t wake_tick)
{
    Task **link = &sleepers;

    current->wake_tick = wake_tick;
    current->entry->state = TASK_SLEEPING;
    while (*link != NULL && (int32_t)((*link)->wake_tick - wake_tick) <= 0) {
        link = &(*link)->next;
    }
    current->next = *link;
    *link = current;
}

/* Sleeps until TimeMs has advanced by at least ms. TaskSleep(0) yields. */
void TaskSleep(uint32_t ms)
{
    uint32_t wait = ms / MS_PER_TICK + (ms % MS_PER_TICK != 0);

    kernel_lock();
    if (wait != 0 && current != idle_task) {
        sleep_until(ticks + wait);
    }
    Schedule();
    kernel_unlock();
}

uint32_t TimeMs(void)
{
    return ticks * MS_PER_TICK;
}
