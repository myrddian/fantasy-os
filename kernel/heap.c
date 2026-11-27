#include "kernel.h"

#include <stdlib.h>

/* Task heaps and page runs (spec/abi/kernel-v2.md#task-heaps and #page-runs).
 *
 * A task holds up to TASK_RUNS runs of pool pages, each from the high end of the pool and
 * recorded in its row of task_runs: the runs of its heap, and those it took with PagesTake. All
 * of them return to the pool when the task ends, however it ends. A task spawned with heap pages
 * has a buddy heap of its own (the runtime's cons32_buddy_ calls), whose first run is those pages
 * and which grows by taking further runs and gives back the ones it empties. The heap's state,
 * about 1.4 KiB, is in the system heap rather than in each control block, because boot clears BSS
 * slowly and 64 of them delay it measurably. The kernel's own tasks have no pages and allocate
 * from the system heap. The malloc, free, calloc and realloc exports are the heap_ calls here,
 * which work on the calling task's heap. A task's heap is used only by that task, so they take no
 * lock but for the pool, while the system heap is shared and they lock it. */

/* One run: its base, 0 for an empty slot, with RUN_HEAP set for a run of the heap rather than of
 * PagesTake, and its pages. Two words, since the table is 32 KiB of BSS as it is. */
typedef struct HeldRun {
    uint32_t base;
    uint32_t pages;
} HeldRun;

#define RUN_HEAP 1u /* a base is page-aligned, so its bit 0 is free */

/* A row is empty when its task starts: rows start zeroed and heap_task_destroy empties one as its
 * task ends. */
static HeldRun task_runs[TASK_CAPACITY][TASK_RUNS];

static HeldRun *runs_of(const Task *task)
{
    return task_runs[task->entry->id];
}

/* Takes a run of pages for task and records it. Returns its base, or 0 for 0 pages, when no run
 * fits or when the task holds TASK_RUNS runs. Called with the lock held. */
static uint32_t run_take(Task *task, uint32_t pages, bool heap)
{
    HeldRun *runs = runs_of(task);
    uint32_t i = 0;

    while (i < TASK_RUNS && runs[i].base != 0) {
        i++;
    }
    if (pages == 0 || i == TASK_RUNS) {
        return 0;
    }
    runs[i].base = PagesAlloc(pages);
    runs[i].pages = pages;
    if (runs[i].base == 0) {
        return 0;
    }
    runs[i].base |= heap ? RUN_HEAP : 0u;
    return runs[i].base & ~RUN_HEAP;
}

/* Frees task's run at base, a heap run or a PagesTake run as heap says. Returns false, freeing
 * nothing, when the task holds no such run. Called with the lock held. */
static bool run_give(Task *task, uint32_t base, bool heap)
{
    HeldRun *runs = runs_of(task);
    uint32_t want = base | (heap ? RUN_HEAP : 0u);
    uint32_t i;

    for (i = 0; i < TASK_RUNS; i++) {
        if (base != 0 && base % PAGE_SIZE == 0 && runs[i].base == want) {
            PagesFree(base, runs[i].pages);
            runs[i].base = 0;
            return true;
        }
    }
    return false;
}

/* The buddy heap's callbacks, which run in the task that owns the heap. A give that does not
 * name one of its heap's runs is the heap's corruption, and ends the task as PagesGive does. */
static uint32_t heap_grow(uint32_t pages)
{
    uint32_t base;

    kernel_lock();
    base = run_take(sched_current(), pages, true);
    kernel_unlock();
    return base;
}

static void heap_give(uint32_t base)
{
    kernel_lock();
    if (!run_give(sched_current(), base, true)) {
        task_end(sched_current(), KERR_BAD_RUN);
    }
    kernel_unlock();
}

/* Misuse of the heap, such as a second free, ends the task as a bad PagesGive does. */
static void heap_bad(void)
{
    kernel_lock();
    task_end(sched_current(), KERR_BAD_RUN);
}

uint32_t PagesTake(uint32_t pages)
{
    uint32_t base;

    kernel_lock();
    base = run_take(sched_current(), pages, false);
    kernel_unlock();
    return base;
}

/* A base that is not one of the caller's PagesTake runs ends the caller with -11, and does not
 * return. */
void PagesGive(uint32_t base)
{
    kernel_lock();
    if (!run_give(sched_current(), base, false)) {
        task_end(sched_current(), KERR_BAD_RUN);
    }
    kernel_unlock();
}

/* Gives task a heap whose first run is pages pages, or none for 0, and places args in it, NULL
 * for none. The heap grows only once the arguments are in place, so they lie in the first run.
 * Returns 0, or -3 when the pool has no such run or the arguments do not fit, having taken
 * nothing. Called with the lock held. */
int32_t heap_task_create(Task *task, uint32_t pages, const TaskArgs *args)
{
    uint32_t base = 0;

    task->heap = NULL;
    if (pages != 0) {
        task->heap = malloc(sizeof *task->heap);
        base = task->heap == NULL ? 0 : run_take(task, pages, true);
        if (base == 0) {
            free(task->heap);
            task->heap = NULL;
            return KERR_NO_SPACE;
        }
        cons32_buddy_create(task->heap, (void *)base, pages, NULL, NULL);
    }
    task->heap_base = base;
    if (args_place(task, args) != 0) {
        heap_task_destroy(task);
        return KERR_NO_SPACE;
    }
    if (base != 0) {
        task->heap->grow = &heap_grow;
        task->heap->give = &heap_give;
        task->heap->bad = &heap_bad;
    }
    return 0;
}

/* Returns every run task holds to the pool, and its heap's state to the system heap. Called with
 * the lock held. */
void heap_task_destroy(Task *task)
{
    HeldRun *runs = runs_of(task);
    uint32_t i;

    for (i = 0; i < TASK_RUNS; i++) {
        if (runs[i].base != 0) {
            PagesFree(runs[i].base & ~RUN_HEAP, runs[i].pages);
            runs[i].base = 0;
        }
    }
    free(task->heap);
    task->heap = NULL;
    task->heap_base = 0;
}

/* The pages of task's heap runs, 0 for a task on the system heap. Called with the lock held, or
 * by the task itself. */
uint32_t heap_task_pages(const Task *task)
{
    const HeldRun *runs = runs_of(task);
    uint32_t pages = 0;
    uint32_t i;

    for (i = 0; i < TASK_RUNS; i++) {
        if ((runs[i].base & RUN_HEAP) != 0) {
            pages += runs[i].pages;
        }
    }
    return pages;
}

/* The calling task's heap, or NULL for the system heap. */
static Cons32Buddy *own_heap(void)
{
    Task *task = sched_current();

    return task->heap_base != 0 ? task->heap : NULL;
}

void *heap_malloc(size_t size)
{
    Cons32Buddy *heap = own_heap();
    void *p;

    if (heap != NULL) {
        return cons32_buddy_alloc(heap, size);
    }
    kernel_lock();
    p = malloc(size);
    kernel_unlock();
    return p;
}

void heap_free(void *ptr)
{
    Cons32Buddy *heap = own_heap();

    if (heap != NULL) {
        cons32_buddy_free(heap, ptr);
        return;
    }
    kernel_lock();
    free(ptr);
    kernel_unlock();
}

void *heap_calloc(size_t count, size_t size)
{
    Cons32Buddy *heap = own_heap();
    void *p;

    if (heap != NULL) {
        return cons32_buddy_calloc(heap, count, size);
    }
    kernel_lock();
    p = calloc(count, size);
    kernel_unlock();
    return p;
}

void *heap_realloc(void *ptr, size_t size)
{
    Cons32Buddy *heap = own_heap();
    void *p;

    if (heap != NULL) {
        return cons32_buddy_realloc(heap, ptr, size);
    }
    kernel_lock();
    p = realloc(ptr, size);
    kernel_unlock();
    return p;
}
