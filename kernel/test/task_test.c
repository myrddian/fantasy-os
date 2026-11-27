#include "test.h"

#include <string.h>

/* Spawn, the task table, exit, kill, wait and task heaps (spec/abi/kernel-v1.md#tasks-and-time).
 * The tests run in the kernel task at system priority and end every task they spawn. */

#define HEAP_TASKS 64

typedef void (*VoidFn)(void);
typedef void (*ExitFn)(int);
typedef void *(*MallocFn)(size_t);
typedef void (*FreeFn)(void *);
typedef void *(*ReallocFn)(void *, size_t);
typedef void *(*CallocFn)(size_t, size_t);

static void exit_42(void)
{
    TaskExit(42);
}

static void return_normally(void)
{
}

static void exit_through_shim(void)
{
    ((ExitFn)SymLookup("exit"))(7);
}

static void abort_through_shim(void)
{
    ((VoidFn)SymLookup("abort"))();
}

static void sleep_forever(void)
{
    for (;;) {
        TaskSleep(1000);
    }
}

static uint32_t live_tasks(void)
{
    uint32_t live = 0;
    uint32_t i;

    for (i = 0; i < TASK_CAPACITY; i++) {
        live += kernel_task_table[i].state != TASK_FREE;
    }
    return live;
}

/* The table is 64 entries of 64 bytes at the info block's address. A new task's entry shows it
 * ready with its name, priority, default heap, entry and parent. The kernel task runs. */
bool test_task_table(void)
{
    const volatile uint32_t *info = (const volatile uint32_t *)INFO_BLOCK_ADDRESS;
    int32_t id = TaskSpawnFn(&exit_42, "a-name-longer-than-15", TASK_BACKGROUND, 0);
    const KTaskEntry *entry = &kernel_task_table[id];
    const KTaskEntry *self = &kernel_task_table[TaskId()];
    bool ok;

    ok = sizeof(KTaskEntry) == 64 && info[INFO_TASK_TABLE] == (uint32_t)kernel_task_table;
    ok = ok && info[INFO_CURRENT_TASK] == (uint32_t)TaskId() && info[INFO_TICKS] != 0;
    ok = ok && id > 0 && entry->id == (uint32_t)id && entry->state == TASK_READY;
    ok = ok && strcmp(entry->name, "a-name-longer-t") == 0 && entry->priority == TASK_BACKGROUND;
    ok = ok && entry->heap_pages == DEFAULT_HEAP_PAGES && entry->entry == (uint32_t)&exit_42;
    ok = ok && entry->parent == TaskId() && self->state == TASK_RUNNING;
    ok = ok && strcmp(self->name, "kernel") == 0 && strcmp(kernel_task_table[0].name, "idle") == 0;
    ok = ok && TaskWait(id) == 42 && entry->state == TASK_FREE && entry->exit_code == 42;
    return ok && entry->heap_pages == 0;
}

/* TaskWait returns the exit code, also after the task has already ended. Returning from the
 * function exits with 0, and the exit and abort exports end the caller with their codes. */
bool test_task_wait(void)
{
    int32_t early = TaskSpawnFn(&exit_42, "early", TASK_SYSTEM, 1);
    bool ok;

    TaskSleep(20);
    ok = early > 0 && kernel_task_table[early].state == TASK_FREE && TaskWait(early) == 42;
    ok = ok && TaskWait(TaskSpawnFn(&return_normally, "normal", TASK_BACKGROUND, 1)) == 0;
    ok = ok && TaskWait(TaskSpawnFn(&exit_through_shim, "exit", TASK_BACKGROUND, 1)) == 7;
    ok = ok && TaskWait(TaskSpawnFn(&abort_through_shim, "abort", TASK_BACKGROUND, 1)) == -1;
    return ok && TaskWait(TaskId()) == KERR_INVALID && TaskWait(0) == KERR_INVALID &&
           TaskWait(64) == KERR_INVALID;
}

/* A killed task ends with -1 and its id is free. Bad ids, the idle task and the kernel task
 * are refused. */
bool test_task_kill(void)
{
    int32_t id = TaskSpawnFn(&sleep_forever, "sleeper", TASK_BACKGROUND, 1);
    bool ok;

    TaskSleep(20);
    ok = id > 0 && kernel_task_table[id].state == TASK_SLEEPING && TaskKill(id) == 0;
    ok = ok && TaskWait(id) == -1 && TaskKill(id) == KERR_NOT_FOUND;
    ok = ok && TaskKill(0) == KERR_INVALID && TaskKill(1) == KERR_INVALID;
    return ok && TaskKill(64) == KERR_NOT_FOUND && TaskKill(-1) == KERR_NOT_FOUND;
}

/* Allocates through the exports, which use this task's own heap of pool pages. A 2-page start heap
 * is a page of side table and a 4 KiB root, which holds the first two blocks and then cannot hold
 * 4 KiB, so the heap grows by a run of 16 pages of roots and their page of table. Exits 0 when
 * everything worked. */
static void use_heap(void)
{
    uint32_t roots = sched_current()->heap_base + PAGE_SIZE;
    char *a = ((MallocFn)SymLookup("malloc"))(1000);
    char *b = ((CallocFn)SymLookup("calloc"))(10, 10);
    char *big = ((MallocFn)SymLookup("malloc"))(PAGE_SIZE);
    bool ok = a != NULL && b != NULL && big != NULL && b[99] == 0;

    ok = ok && (uint32_t)a >= roots && (uint32_t)b < roots + PAGE_SIZE;
    ok = ok && ((uint32_t)big < roots || (uint32_t)big >= roots + PAGE_SIZE);
    ok = ok && heap_task_pages(sched_current()) == 2u + DEFAULT_HEAP_PAGES + 1u;
    ((FreeFn)SymLookup("free"))(big);
    ok = ok && heap_task_pages(sched_current()) == 2u;
    memset(a, 'x', 1000);
    a = ((ReallocFn)SymLookup("realloc"))(a, 2000);
    ok = ok && a != NULL && a[999] == 'x';
    ((FreeFn)SymLookup("free"))(a);
    TaskExit(ok ? 0 : 1);
}

/* 64 tasks spawned and ended in turn, each using its heap, leave the pool as it was. */
bool test_task_heap(void)
{
    uint32_t used = memory_pages_used();
    bool ok = true;
    int i;

    for (i = 0; i < HEAP_TASKS && ok; i++) {
        ok = TaskWait(TaskSpawnFn(&use_heap, "heap", TASK_BACKGROUND, 2)) == 0;
    }
    return ok && memory_pages_used() == used;
}

/* With 64 tasks the next spawn fails with -7, a heap the pool cannot hold fails with -3 and a
 * bad argument with -4, each without a trace. */
bool test_task_limits(void)
{
    int32_t ids[TASK_CAPACITY];
    uint32_t used = memory_pages_used();
    int32_t result = 0;
    uint32_t count = 0;
    uint32_t live;
    bool ok;

    while (count < TASK_CAPACITY && (result = TaskSpawnFn(&sleep_forever, "full", 2, 1)) > 0) {
        ids[count++] = result;
    }
    ok = result == KERR_TOO_MANY && live_tasks() == TASK_CAPACITY;
    ok = ok && TaskKill(ids[--count]) == 0;
    live = live_tasks();
    ok = ok && TaskSpawnFn(&sleep_forever, "huge", 2, pool_pages() + 1u) == KERR_NO_SPACE;
    ok = ok && TaskSpawnFn(&sleep_forever, "huge", 2, pool_pages()) == KERR_NO_SPACE;
    ok = ok && TaskSpawnFn(&sleep_forever, "bad", 3, 1) == KERR_INVALID;
    ok = ok && TaskSpawnFn(NULL, "bad", 2, 1) == KERR_INVALID;
    ok = ok && TaskSpawnFn(&sleep_forever, NULL, 2, 1) == KERR_INVALID;
    ok = ok && live_tasks() == live && memory_pages_used() == used + count;
    while (count > 0) {
        ok = TaskKill(ids[--count]) == 0 && ok;
    }
    return ok && memory_pages_used() == used;
}
