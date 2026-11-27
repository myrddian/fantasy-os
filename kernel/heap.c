#include "kernel.h"

/* The runs of pool pages each task holds (spec/abi/kernel-v2.md#task-heaps and #page-runs).
 *
 * A task holds up to TASK_RUNS runs of pool pages, each from the high end of the pool and
 * recorded in its row of task_runs: the first run of its heap, the run that holds a program's
 * arguments, and those it took with PagesTake. All of them return to the pool when the task
 * ends, however it ends, unless a thread of its program is inside a file call then: that thread
 * holds them until it ends (heap_task_hand_over). The kernel gives pages only: a program's heap
 * is the C library's, linked into the program, which takes the first run as its first arena and
 * grows with PagesTake. The kernel's own tasks have no pages and allocate from the system heap.
 *
 * Page runs belong to the program, not to the thread that took them: PagesTake and PagesGive
 * work on the row of the program whose code makes the call, which for the C library, linked into
 * each program, is the program whose heap it is, whichever task runs the code. A call from code in
 * no program, the kernel's own, works on the row of the caller's owner (owner.c). So the runs that
 * one of a program's threads takes for the shared heap stay until the program ends, and the
 * threads end with it, and an export's heap keeps its runs when the task that called it ends. A
 * thread's own first run and the program's runs count separately, the latter toward the
 * program's TASK_RUNS. */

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
#define RUN_HELD 3u  /* an ending program's run, held by its thread in a file call until it ends */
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

/* The program whose code made a page call, given frame, the page call's own FP: the program task
 * whose code block holds the call's return address, the word at FP + 4
 * (spec/abi/c-calling-v1.md#frames). A call through a shim returns past the CALL that reached the
 * shim, in the caller's code. When no program's block holds it, the caller's owner. Called with
 * the lock held. */
static Task *calling_program(uint32_t frame)
{
    return task_owner_of(*(const uint32_t *)(frame + 4u), sched_current()->owner);
}

uint32_t PagesTake(uint32_t pages)
{
    uint32_t frame = __builtin_rdctx(6);
    uint32_t base;

    kernel_lock();
    base = run_take(calling_program(frame), pages, RUN_TAKEN);
    kernel_unlock();
    return base;
}

/* A base that is not one of the calling program's PagesTake runs ends the calling task with -11,
 * and does not return. */
void PagesGive(uint32_t base)
{
    uint32_t frame = __builtin_rdctx(6);

    kernel_lock();
    if (!run_give(calling_program(frame), base)) {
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

/* Frees holder's own first run, which its program's code cannot reach (TaskMem reports the
 * program's), and returns its slot. Called with the lock held. */
static uint32_t drop_first_run(Task *holder)
{
    HeldRun *runs = runs_of(holder);
    uint32_t i;

    for (i = 0; i < TASK_RUNS; i++) {
        if ((runs[i].base & RUN_KIND) == RUN_HEAP) {
            PagesFree(runs[i].base & ~RUN_KIND, runs[i].pages);
            runs[i].base = 0;
            holder->heap_base = 0;
            return i;
        }
    }
    Panic("heap: no slot for an ending program's run");
    return 0;
}

/* Moves every run of ending, a program that ends while holder, one of its threads, is inside a
 * file call (unload.c), into holder's row, so a buffer the call writes stays out of the pool until
 * holder ends, as the code block does. Only the file system lock's holder is deferred (fs.c), so
 * no second holder needs them. The moved runs are held, not taken, so PagesGive refuses them.
 * holder's row holds at most its own first run, and ending's at most TASK_RUNS, so when
 * the row is full the first run makes room. Called with the lock held. */
void heap_task_hand_over(Task *ending, Task *holder)
{
    HeldRun *from = runs_of(ending);
    HeldRun *to = runs_of(holder);
    uint32_t i;
    uint32_t j = 0;

    for (i = 0; i < TASK_RUNS; i++) {
        if (from[i].base == 0) {
            continue;
        }
        while (j < TASK_RUNS && to[j].base != 0) {
            j++;
        }
        if (j == TASK_RUNS) {
            j = drop_first_run(holder);
        }
        to[j].base = (from[i].base & ~RUN_KIND) | RUN_HELD;
        to[j].pages = from[i].pages;
        from[i].base = 0;
    }
    ending->heap_base = 0;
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
