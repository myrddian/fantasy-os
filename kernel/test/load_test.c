/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include <string.h>

/* Programs from the system disk's /BIN/TST (spec/abi/kernel-v1.md#programs), built from
 * tests/kernel/programs by cons32cc. Each test checks the run leaves the pool, its code pages
 * and the task table as it found them, and kernel.sh checks the lines the programs print. */

#define FAST_PERIOD 16000u /* edges per tick while EXPORT and USE sleep */
#define ARGS_PASSED 77
#define UNMAPPED 0x01000000u
#define REASON_BUS_ERROR 12u

/* Crash record word indexes (spec/abi/kernel-v1.md#crash-record). */
enum {
    RECORD_SEQUENCE = 0,
    RECORD_TASK = 1,
    RECORD_NAME = 2,
    RECORD_REASON = 6,
    RECORD_FAULT_ADDRESS = 17
};

/* The pool, its code pages, the task count and the symbol count, for the checks that a run
 * leaves them as it found them. */
void load_snapshot(LoadSnapshot *s)
{
    uint32_t i;

    kernel_lock();
    s->pages = memory_pages_used();
    s->code = load_code_pages() + heap_code_pages();
    kernel_unlock();
    s->symbols = symbols_count();
    s->tasks = 0;
    for (i = 0; i < TASK_CAPACITY; i++) {
        s->tasks += kernel_task_table[i].state != TASK_FREE;
    }
}

bool load_unchanged(const LoadSnapshot *before)
{
    LoadSnapshot now;

    load_snapshot(&now);
    return now.pages == before->pages && now.code == before->code && now.tasks == before->tasks &&
           now.symbols == before->symbols;
}

/* HELLO, a HolyC32 program, prints and exits 0. A lowercase path names the same file, and the
 * task is named for it. */
bool test_load_hello(void)
{
    LoadSnapshot before;
    KTaskEntry *entry;
    int32_t id;

    load_snapshot(&before);
    id = TaskRun("/bin/tst/hello", TASK_INTERACTIVE);
    CHECK(id > 0);
    entry = &kernel_task_table[id];
    CHECK(strcmp(entry->name, "HELLO") == 0 && entry->heap_pages == DEFAULT_HEAP_PAGES);
    CHECK(entry->entry >= POOL_START && entry->entry < POOL_END);
    CHECK(entry->parent == TaskId() && task_get((uint32_t)id)->code_pages != 0);
    CHECK(TaskWait(id) == 0);
    return load_unchanged(&before);
}

/* ARGS checks malloc and the string calls. It runs twice in the same block, so the second run
 * finds the BSS the first one filled with ones zeroed again. */
bool test_load_args(void)
{
    LoadSnapshot before;

    load_snapshot(&before);
    CHECK(TaskWait(TaskRun("/BIN/TST/ARGS", TASK_INTERACTIVE)) == ARGS_PASSED);
    CHECK(TaskWait(TaskRun("/BIN/TST/ARGS", TASK_INTERACTIVE)) == ARGS_PASSED);
    return load_unchanged(&before);
}

/* EXPORT exports Twice while it runs, and a second EXPORT is refused. USE, loaded meanwhile,
 * calls it, then calls it again after EXPORT has exited and is killed with -10. Once Twice is
 * withdrawn, USE does not load. The symbol table keeps Twice's entry. */
bool test_load_export(void)
{
    LoadSnapshot before;
    LoadSnapshot running;
    int32_t exporter;
    int32_t user;

    load_snapshot(&before);
    sched_set_period(FAST_PERIOD);
    exporter = TaskRun("/BIN/TST/EXPORT", TASK_INTERACTIVE);
    CHECK(exporter > 0 && SymLookup("Twice") != 0);
    load_snapshot(&running);
    CHECK(TaskRun("/BIN/TST/EXPORT", TASK_INTERACTIVE) == KERR_EXISTS && load_unchanged(&running));
    user = TaskRun("/BIN/TST/USE", TASK_BACKGROUND);
    CHECK(user > 0 && TaskWait(user) == KERR_UNRESOLVED);
    CHECK(TaskWait(exporter) == 0 && SymLookup("Twice") == 0);
    CHECK(TaskRun("/BIN/TST/USE", TASK_BACKGROUND) == KERR_UNRESOLVED);
    sched_set_period(TIMER_PERIOD_EDGES);
    before.symbols++;
    return load_unchanged(&before);
}

/* MISSING imports a name nobody exports: -10, a message naming it, and nothing left behind. */
bool test_load_missing(void)
{
    LoadSnapshot before;

    load_snapshot(&before);
    CHECK(TaskRun("/BIN/TST/MISSING", TASK_INTERACTIVE) == KERR_UNRESOLVED);
    return load_unchanged(&before);
}

/* Programs and the C library (spec/abi/elf-v1.md#the-c-library). NOLIBC, linked without it,
 * calls malloc, which the kernel does not export: -10 and nothing left behind. DFREE frees a
 * block twice, so the library's abort ends it with -1, and the pool is as it was. Only the codes
 * are checked here: this test runs early, so its console lines scroll off the screen that
 * kernel.sh reads, and kernel/shell.sh checks their text instead. */
bool test_load_libc(void)
{
    LoadSnapshot before;

    load_snapshot(&before);
    CHECK(TaskRun("/BIN/TST/NOLIBC", TASK_INTERACTIVE) == KERR_UNRESOLVED);
    CHECK(TaskWait(TaskRun("/BIN/TST/DFREE", TASK_INTERACTIVE)) == -1);
    return load_unchanged(&before);
}

/* BADPTR's bus error at 01000000 is recorded, and its block and heap are freed. */
bool test_load_badptr(void)
{
    const uint32_t *record = kernel_crash_record;
    uint32_t sequence = record[RECORD_SEQUENCE];
    LoadSnapshot before;
    int32_t id;

    load_snapshot(&before);
    id = TaskRun("/BIN/TST/BADPTR", TASK_INTERACTIVE);
    CHECK(id > 0 && TaskWait(id) == -1);
    CHECK(record[RECORD_SEQUENCE] == sequence + 1 && record[RECORD_TASK] == (uint32_t)id);
    CHECK(strcmp((const char *)&record[RECORD_NAME], "BADPTR") == 0);
    CHECK(record[RECORD_REASON] == REASON_BUS_ERROR && record[RECORD_FAULT_ADDRESS] == UNMAPPED);
    return load_unchanged(&before);
}

/* Bad arguments, missing files, a library object, a file that is no object and an object that
 * exports a name taken already (DUPE defines TaskYield) change nothing. */
bool test_load_errors(void)
{
    LoadSnapshot before;

    load_snapshot(&before);
    CHECK(TaskRun(NULL, TASK_INTERACTIVE) == KERR_INVALID);
    CHECK(TaskRun("/BIN/TST/HELLO", 3) == KERR_INVALID && TaskRun("/BIN/TST/HELLO", -1) == KERR_INVALID);
    CHECK(TaskRun("/BIN/TST/NONE", TASK_INTERACTIVE) == KERR_NOT_FOUND);
    CHECK(TaskRun("/BIN", TASK_INTERACTIVE) == KERR_INVALID);
    CHECK(TaskRun("/BIN/TST/LIBRARY", TASK_INTERACTIVE) == KERR_NOT_PROGRAM);
    CHECK(TaskRun("/README.TXT", TASK_INTERACTIVE) == KERR_NOT_PROGRAM);
    CHECK(TaskRun("/BIN/TST/DUPE", TASK_INTERACTIVE) == KERR_EXISTS);
    return load_unchanged(&before);
}

static void sleep_forever(void)
{
    for (;;) {
        TaskSleep(1000);
    }
}

#define RUNS_MAX 8u

/* Takes every free page in at most RUNS_MAX runs, largest first, into bases and sizes, and
 * returns how many. */
static uint32_t take_all(uint32_t *bases, uint32_t *sizes)
{
    uint32_t count = 0;
    uint32_t pages;

    kernel_lock();
    while (count < RUNS_MAX && (pages = pool_largest_run()) != 0) {
        bases[count] = pool_take_low(pages);
        sizes[count++] = pages;
    }
    kernel_unlock();
    return count;
}

/* A pool with no room for HELLO's file, and one with room for its file but not its code block,
 * are -3, with the file's pages freed again. */
static bool load_full_pool(void)
{
    uint32_t bases[RUNS_MAX];
    uint32_t sizes[RUNS_MAX];
    uint32_t file_pages = ((uint32_t)FileSize("/BIN/TST/HELLO") + PAGE_SIZE - 1u) / PAGE_SIZE;
    uint32_t count = take_all(bases, sizes);
    LoadSnapshot before;

    CHECK(pool_largest_run() == 0 && sizes[0] > file_pages);
    load_snapshot(&before);
    CHECK(TaskRun("/BIN/TST/HELLO", TASK_INTERACTIVE) == KERR_NO_SPACE && load_unchanged(&before));
    PagesFree(bases[0], file_pages);
    load_snapshot(&before);
    CHECK(TaskRun("/BIN/TST/HELLO", TASK_INTERACTIVE) == KERR_NO_SPACE && load_unchanged(&before));
    PagesFree(bases[0] + file_pages * PAGE_SIZE, sizes[0] - file_pages);
    while (count > 1) {
        count--;
        PagesFree(bases[count], sizes[count]);
    }
    return true;
}

/* A full pool is -3 and a full task table -7, with no task left behind. */
bool test_load_exhaustion(void)
{
    int32_t ids[TASK_CAPACITY];
    uint32_t count = 0;
    LoadSnapshot before;
    int32_t id = 0;

    load_snapshot(&before);
    CHECK(load_full_pool() && load_unchanged(&before));
    while (count < TASK_CAPACITY && (id = TaskSpawnFn(&sleep_forever, "full", 2, 1)) > 0) {
        ids[count++] = id;
    }
    load_snapshot(&before);
    CHECK(id == KERR_TOO_MANY && TaskRun("/BIN/TST/HELLO", TASK_INTERACTIVE) == KERR_TOO_MANY);
    CHECK(load_unchanged(&before));
    while (count > 0) {
        CHECK(TaskKill(ids[--count]) == 0);
    }
    load_snapshot(&before);
    return before.code == 0;
}

/* THREADS spawns two threads into its block and exits while they run. Both end with -1 as the
 * program ends or as FILER's file call completes. ARGS reuses freed code pages without a trap.
 * The temporary ELF read occupies low pool pages during placement, so ELF files whose sizes
 * round to different page counts can get different code bases and still reuse code pages. */
bool test_load_threads(void)
{
    uint32_t sequence = kernel_crash_record[RECORD_SEQUENCE];
    LoadSnapshot before;
    KTaskMem threads;
    KTaskMem args;
    int32_t mem_code;
    int32_t code;
    int32_t id;

    load_snapshot(&before);
    id = TaskRun("/BIN/TST/THREADS", TASK_INTERACTIVE);
    CHECK(id > 0);
    mem_code = TaskMem(id, &threads);
    code = TaskWait(id);
    CHECK(code > 0 && TaskWait(code / 64) == -1 && TaskWait(code % 64) == -1);
    CHECK(mem_code == 0 && load_unchanged(&before));

    id = TaskRun("/BIN/TST/ARGS", TASK_INTERACTIVE);
    CHECK(id > 0);
    mem_code = TaskMem(id, &args);
    code = TaskWait(id);
    CHECK(mem_code == 0 && code == ARGS_PASSED);
    CHECK(threads.code_pages != 0 && args.code_pages != 0 &&
          args.code_base < threads.code_base + threads.code_pages * PAGE_SIZE &&
          threads.code_base < args.code_base + args.code_pages * PAGE_SIZE);
    return kernel_crash_record[RECORD_SEQUENCE] == sequence && load_unchanged(&before);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
