/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

/* Growing heaps (spec/abi/kernel-v2.md#task-heaps) with /BIN/TST/GROW, which takes 8 MiB in
 * 64 KiB pieces through the C library from a 16-page start: run to its end, and killed while it
 * grows. Either way the pool's used pages and its code pages go back to what they were. */

#define GROW_PATH "/BIN/TST/GROW"
#define GROWPOW_PATH "/BIN/TST/GROWPOW"
#define FILE_WAIT_TICKS 100u
#define KILL_AT_PAGES 512u /* the pool pages at which the kill comes, 2 MiB into the growth */

bool test_grow_program(void)
{
    LoadSnapshot before;

    load_snapshot(&before);
    CHECK(TaskWait(TaskRun(GROW_PATH, TASK_INTERACTIVE)) == 0);
    CHECK(load_unchanged(&before));
    return true;
}

/* /BIN/TST/GROWPOW asks for 128 pieces of exactly 64 KiB, each a 64 KiB block with no header:
 * every one fits, the program exits 0, and the pool goes back to what it was. */
bool test_grow_power_of_two(void)
{
    LoadSnapshot before;

    load_snapshot(&before);
    CHECK(TaskWait(TaskRun(GROWPOW_PATH, TASK_INTERACTIVE)) == 0);
    CHECK(load_unchanged(&before));
    return true;
}

/* /BIN/TST/THRGROW's thread mallocs 600 KiB, a PagesTake run, and ends. The run is the program's,
 * so it stays for the main task to check, and returns to the pool only when the program ends. */
bool test_grow_thread(void)
{
    LoadSnapshot before;

    load_snapshot(&before);
    CHECK(TaskWait(TaskRun("/BIN/TST/THRGROW", TASK_INTERACTIVE)) == 0);
    CHECK(load_unchanged(&before));
    return true;
}

/* SPAWNER spawns ShareGrow, SHARE's export, and ends at once. The task runs in SHARE's code, so
 * SHARE owns it and the run its malloc takes: after SPAWNER's end its TaskMem and PagesTake still
 * work on SHARE, the piece stays intact, and the pool comes back only once SHARE ends. */
bool test_grow_shared(void)
{
    LoadSnapshot before;
    int32_t share;
    int32_t task;

    load_snapshot(&before);
    share = TaskRun("/BIN/TST/SHARE", TASK_INTERACTIVE);
    CHECK(share > 0);
    task = TaskWait(TaskRun("/BIN/TST/SPAWNER", TASK_INTERACTIVE));
    CHECK(task > 0 && task_get((uint32_t)task)->owner == task_get((uint32_t)share));
    CHECK(TaskWait(task) == 0 && TaskWait(share) == 0 && SymLookup("ShareGrow") == 0);
    before.symbols++; /* the table keeps ShareGrow's withdrawn entry */
    CHECK(load_unchanged(&before));
    return true;
}

/* XUSE calls XLIB's exports in its own task: XGrow mallocs a 600 KiB piece and keeps it, and
 * XDrop frees the piece XLIB's main took. The runs are XLIB's, whose code makes the page calls, so
 * XUSE ends with 0, not -11, XLIB finds its piece intact after XUSE's end, and the pool comes
 * back once XLIB ends. */
bool test_grow_export(void)
{
    LoadSnapshot before;
    int32_t lib;

    load_snapshot(&before);
    lib = TaskRun("/BIN/TST/XLIB", TASK_INTERACTIVE);
    CHECK(lib > 0);
    CHECK(TaskWait(TaskRun("/BIN/TST/XUSE", TASK_INTERACTIVE)) == 0);
    CHECK(TaskWait(lib) == 0 && SymLookup("XGrow") == 0 && SymLookup("XDrop") == 0);
    before.symbols += 2u; /* the table keeps the withdrawn entries */
    CHECK(load_unchanged(&before));
    return true;
}

/* The id of a live thread that program id owns, or 0 while it has none. */
static uint32_t thread_of(int32_t id)
{
    uint32_t i;

    for (i = 1; i < TASK_CAPACITY; i++) {
        if (i != (uint32_t)id && kernel_task_table[i].state != TASK_FREE &&
            task_get(i)->owner == task_get((uint32_t)id)) {
            return i;
        }
    }
    return 0;
}

/* Wait for the real file lock to be held by this thread. Hold the kernel lock across sampling,
 * deferring the thread, killing the owner and confirming which pages and bindings survived. */
static bool kill_file_owner(int32_t id, Task *thread, bool managed)
{
    for (uint32_t tick = 0; tick < FILE_WAIT_TICKS; tick++) {
        kernel_lock();
        if ((!managed || thread->pair_base != 0) && fs_defer_kill(thread)) {
            uint32_t used = memory_pages_used();
            uint32_t code = heap_code_pages();
            uint32_t pin = thread->pair_base;
            bool kept = TaskKill(id) == 0 && thread->entry->state != TASK_FREE &&
                        thread->owner == thread && memory_pages_used() == used &&
                        heap_code_pages() == code && thread->pair_base == pin;

            if (managed) {
                kept = kept && code == 2u && pin != 0 &&
                       thread->context[CONTEXT_PAIR_BASE] == pin;
            }
            kernel_unlock();
            return kept;
        }
        kernel_unlock();
        TaskSleep(MS_PER_TICK);
    }
    return false;
}

/* THRFILE keeps reading into a program-owned run. The malloc and pair-backed requests both
 * survive main task teardown until the retained thread finishes the file call. */
static bool test_file_call(bool managed)
{
    LoadSnapshot before;
    uint32_t thread = 0;
    int32_t id;

    load_snapshot(&before);
    id = TaskRunWith("/BIN/TST/THRFILE", managed ? "managed" : "", TASK_BACKGROUND, 0);
    CHECK(id > 0);
    for (uint32_t tick = 0; tick < FILE_WAIT_TICKS && thread == 0; tick++) {
        TaskSleep(MS_PER_TICK);
        thread = thread_of(id);
    }
    CHECK(thread != 0);
    TaskSleep(5u * MS_PER_TICK); /* past FileSize and buffer allocation */
    CHECK(kill_file_owner(id, task_get(thread), managed));
    CHECK(TaskWait((int32_t)thread) == -1 && TaskWait(id) == -1);
    CHECK(task_get(thread)->pair_base == 0 && load_unchanged(&before));
    return true;
}

bool test_grow_file_call(void)
{
    return test_file_call(false);
}

bool test_pair_file_call(void)
{
    return test_file_call(true);
}

/* TaskKill from this task lands while GROW is between two runs of its growth: its heap, the C
 * library's in the program, has taken 2 MiB of the pool's pages with PagesTake and is not yet at
 * the end. Its first run is still the 16 pages the kernel gave. */
bool test_grow_kill(void)
{
    LoadSnapshot before;
    KTaskMem mem;
    int32_t id;

    load_snapshot(&before);
    id = TaskRun(GROW_PATH, TASK_BACKGROUND);
    CHECK(id > 0);
    do {
        TaskSleep(MS_PER_TICK);
    } while (memory_pages_used() < before.pages + KILL_AT_PAGES);
    CHECK(memory_pages_used() < before.pages + 2048u && TaskMem(id, &mem) == 0);
    CHECK(mem.heap_pages == DEFAULT_HEAP_PAGES);
    CHECK(mem.heap_base == task_get((uint32_t)id)->heap_base);
    CHECK(TaskKill(id) == 0 && TaskWait(id) == -1);
    CHECK(load_unchanged(&before));
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
