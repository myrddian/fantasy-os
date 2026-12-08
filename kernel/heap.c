/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

/* The runs of pool pages each task holds (spec/abi/kernel-v2.md#task-heaps and #page-runs).
 *
 * A task holds up to TASK_RUNS runs of pool pages, recorded by kind and owner in task_runs.
 * Heap, argument and PagesTake runs come from the high end, and PagesTakeCode runs from the
 * low end. They return to the pool when the task ends, unless a thread of its program is
 * inside a file call. That thread holds them until it ends (heap_task_hand_over). The kernel
 * gives pages only: a program's heap
 * is the C library's, linked into the program, which takes the first run as its first arena and
 * grows with PagesTake. The kernel's own tasks have no pages and allocate from the system heap.
 *
 * The program owns the page runs taken by its code: PagesTake, PagesTakeCode and PagesGive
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
#define RUN_TAKEN 0u     /* PagesTake data run */
#define RUN_HEAP 1u      /* first heap run */
#define RUN_ARGS 2u      /* program arguments */
#define RUN_HELD 3u      /* run held until a deferred file call ends */
#define RUN_CODE 4u      /* PagesTakeCode run */
#define RUN_HELD_CODE 5u /* deferred run that still counts toward MemInfo code pages */
#define RUN_KIND 7u

/* A row is empty when its task starts: rows start zeroed and heap_task_destroy empties one as its
 * task ends. */
static HeldRun task_runs[TASK_CAPACITY][TASK_RUNS];
static uint32_t code_run_pages;

/* The slots of each row that may hold a run, one past the highest a run has taken since the row
 * was last emptied, so the walks of a task's start and end look at those alone: a walk of all 64
 * slots is about 3,000 clocks with interrupts off. */
static uint8_t runs_top[TASK_CAPACITY];

static bool code_run(uint32_t kind)
{
    return kind == RUN_CODE || kind == RUN_HELD_CODE;
}

static void run_remove(HeldRun *run)
{
    if (code_run(run->base & RUN_KIND)) {
        code_run_pages -= run->pages;
    }
    PagesFree(run->base & ~RUN_KIND, run->pages);
    run->base = 0;
    run->pages = 0;
}

uint32_t heap_code_pages(void)
{
    return code_run_pages;
}

static HeldRun *runs_of(const Task *task)
{
    return task_runs[task->entry->id];
}

static uint32_t top_of(const Task *task)
{
    return runs_top[task->entry->id];
}

/* Records that slot i of task's row may hold a run. */
static void raise_top(const Task *task, uint32_t i)
{
    if (i >= runs_top[task->entry->id]) {
        runs_top[task->entry->id] = (uint8_t)(i + 1u);
    }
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
    uint32_t base = kind == RUN_CODE ? pool_take_low(pages) : PagesAlloc(pages);
    if (base != 0) {
        raise_top(task, i);
        runs[i].base = base | kind;
        runs[i].pages = pages;
        if (kind == RUN_CODE) {
            code_run_pages += pages;
        }
    }
    return base;
}

/* Finds an exact data run eligible for a managed pair binding. The caller holds the lock. */
uint32_t heap_pair_pages(const Task *program, uint32_t base)
{
    const HeldRun *runs = runs_of(program);
    uint32_t i;

    if (base == 0 || base % PAGE_SIZE != 0) {
        return 0;
    }
    for (i = 0; i < TASK_RUNS; i++) {
        if (runs[i].base == (base | RUN_TAKEN)) {
#if __CONS32_PROFILE__
            if (disk_file_run_pinned(base)) {
                return 0;
            }
#endif
            return runs[i].pages;
        }
    }
    return 0;
}

#if __CONS32_PROFILE__
/* The pin belongs to the physical run, so the existing file-thread handoff can move its row. */
uint32_t heap_file_run(const Task *program, uint32_t address, uint32_t bytes)
{
    const HeldRun *runs = runs_of(program);

    for (uint32_t i = 0; i < TASK_RUNS; i++) {
        uint32_t base = runs[i].base & ~RUN_KIND;
        uint32_t kind = runs[i].base & RUN_KIND;
        uint32_t extent = runs[i].pages * PAGE_SIZE;

        if (base != 0 && (kind == RUN_HEAP || kind == RUN_TAKEN) && address >= base &&
            bytes <= extent && address - base <= extent - bytes && !pair_run_pinned(base)) {
            return base;
        }
    }
    return 0;
}
#endif

/* Returns an unpinned PagesTake or PagesTakeCode run. The caller holds the lock. */
static bool run_give(Task *task, uint32_t base)
{
    HeldRun *runs = runs_of(task);
    uint32_t i;

    if (base == 0 || base % PAGE_SIZE != 0) {
        return false;
    }
#if __CONS32_PROFILE__
    if (disk_file_run_pinned(base)) {
        return false;
    }
#endif
    for (i = 0; i < TASK_RUNS; i++) {
        if (runs[i].base == (base | RUN_CODE) ||
            (runs[i].base == (base | RUN_TAKEN) && !pair_run_pinned(base))) {
            run_remove(&runs[i]);
            return true;
        }
    }
    return false;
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

uint32_t PagesTakeCode(uint32_t pages)
{
    uint32_t frame = __builtin_rdctx(6);
    uint32_t base;

    kernel_lock();
    base = run_take(calling_program(frame), pages, RUN_CODE);
    kernel_unlock();
    return base;
}

/* An invalid, foreign or pinned run ends the caller with -11. */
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

    for (i = 0; i < top_of(task); i++) {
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

/* Returns every run task holds to the pool, with a window after each (kernel_window), since a
 * free marks the pool map. Called with the lock held. */
void heap_task_destroy(Task *task)
{
    HeldRun *runs = runs_of(task);
    uint32_t i;

    for (i = 0; i < top_of(task); i++) {
        if (runs[i].base != 0) {
            run_remove(&runs[i]);
            kernel_window();
        }
    }
    runs_top[task->entry->id] = 0;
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
            run_remove(&runs[i]);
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
        raise_top(holder, j);
        uint32_t kind = code_run(from[i].base & RUN_KIND) ? RUN_HELD_CODE : RUN_HELD;
        to[j].base = (from[i].base & ~RUN_KIND) | kind;
        to[j].pages = from[i].pages;
        from[i].base = 0;
        from[i].pages = 0;
    }
    runs_top[ending->entry->id] = 0;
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

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
