#include "kernel.h"

/* The runs of pool pages each task holds (spec/abi/kernel-v2.md#task-heaps and #page-runs).
 *
 * A task holds up to TASK_RUNS runs of pool pages, each from the high end of the pool and
 * recorded in its row of task_runs: the first run of its heap, the run that holds a program's
 * arguments, and those it took with PagesTake. All of them return to the pool when the task
 * ends, however it ends. The kernel gives pages only: a program's heap is the C library's, linked
 * into the program, which takes the first run as its first arena and grows with PagesTake. The
 * kernel's own tasks have no pages and allocate from the system heap.
 *
 * Page runs belong to the program, not to the thread that took them: PagesTake and PagesGive
 * work on the row of the caller's owner (task.c), the program whose code holds its entry, so the
 * runs that one of its threads takes for the shared heap stay until the program ends, and the
 * threads end with it. A thread's own first run and
 * the program's runs count separately, the latter toward the program's TASK_RUNS. */

/* One run: its base, 0 for an empty slot, with its kind in the low bits, and its pages. Two
 * words, since the table is 32 KiB of BSS as it is. */
typedef struct HeldRun {
    uint32_t base;
    uint32_t pages;
} HeldRun;

/* A base is page-aligned, so its low bits are free for the kind. */
#define RUN_TAKEN 0u /* a PagesTake run, the only kind PagesGive returns */
#define RUN_HEAP 1u  /* the heap's first run */
#define RUN_ARGS 2u  /* a program's arguments */
#define RUN_KIND 3u

/* A row is empty when its task starts: rows start zeroed and heap_task_destroy empties one as its
 * task ends. */
static HeldRun task_runs[TASK_CAPACITY][TASK_RUNS];

static HeldRun *runs_of(const Task *task)
{
    return task_runs[task->entry->id];
}

/* Takes a run of pages for task and records it as kind. Returns its base, or 0 for 0 pages, when
 * no run fits or when the task holds TASK_RUNS runs. Called with the lock held. */
static uint32_t run_take(Task *task, uint32_t pages, uint32_t kind)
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
    runs[i].base |= kind;
    return runs[i].base & ~RUN_KIND;
}

/* Frees task's PagesTake run at base. Returns false, freeing nothing, when the task holds no
 * such run. Called with the lock held. */
static bool run_give(Task *task, uint32_t base)
{
    HeldRun *runs = runs_of(task);
    uint32_t i;

    for (i = 0; i < TASK_RUNS; i++) {
        if (base != 0 && base % PAGE_SIZE == 0 && runs[i].base == (base | RUN_TAKEN)) {
            PagesFree(base, runs[i].pages);
            runs[i].base = 0;
            return true;
        }
    }
    return false;
}

uint32_t PagesTake(uint32_t pages)
{
    uint32_t base;

    kernel_lock();
    base = run_take(sched_current()->owner, pages, RUN_TAKEN);
    kernel_unlock();
    return base;
}

/* A base that is not one of the caller's PagesTake runs ends the caller with -11, and does not
 * return. */
void PagesGive(uint32_t base)
{
    kernel_lock();
    if (!run_give(sched_current()->owner, base)) {
        task_end(sched_current(), KERR_BAD_RUN);
    }
    kernel_unlock();
}

/* Whether task's row holds no run, as it must when a task takes its slot: every owner's row is
 * emptied as it ends, and no task outlives its owner (task.c). */
static bool runs_empty(const Task *task)
{
    const HeldRun *runs = runs_of(task);
    uint32_t i;

    for (i = 0; i < TASK_RUNS; i++) {
        if (runs[i].base != 0) {
            return false;
        }
    }
    return true;
}

/* Gives task a first heap run of pages pages, or none for 0, and places args, NULL for none, in a
 * run of their own, the fewest pages that hold them. Returns 0, or -3 when the pool has no run
 * for either, having taken nothing. Called with the lock held. */
int32_t heap_task_create(Task *task, uint32_t pages, const TaskArgs *args)
{
    uint32_t base = 0;
    uint32_t at = 0;

    task->heap_base = 0;
    if (!runs_empty(task)) {
        Panic("heap: a new task's runs are not empty");
    }
    if (pages != 0) {
        base = run_take(task, pages, RUN_HEAP);
        if (base == 0) {
            return KERR_NO_SPACE;
        }
    }
    task->heap_base = base;
    if (args != NULL) {
        at = run_take(task, (args_bytes(args) + PAGE_SIZE - 1u) / PAGE_SIZE, RUN_ARGS);
        if (at == 0) {
            heap_task_destroy(task);
            return KERR_NO_SPACE;
        }
    }
    args_place(task, args, (void *)at);
    return 0;
}

/* Returns every run task holds to the pool. Called with the lock held. */
void heap_task_destroy(Task *task)
{
    HeldRun *runs = runs_of(task);
    uint32_t i;

    for (i = 0; i < TASK_RUNS; i++) {
        if (runs[i].base != 0) {
            PagesFree(runs[i].base & ~RUN_KIND, runs[i].pages);
            runs[i].base = 0;
        }
    }
    task->heap_base = 0;
}

/* The pages of task's first heap run, 0 for a task on the system heap. Called with the lock held,
 * or by the task itself. */
uint32_t heap_task_pages(const Task *task)
{
    const HeldRun *runs = runs_of(task);
    uint32_t i;

    for (i = 0; i < TASK_RUNS; i++) {
        if ((runs[i].base & RUN_KIND) == RUN_HEAP) {
            return runs[i].pages;
        }
    }
    return 0;
}
