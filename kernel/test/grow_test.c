#include "test.h"

/* Growing heaps (spec/abi/kernel-v2.md#task-heaps) with /BIN/TST/GROW, which takes 8 MiB in
 * 64 KiB pieces through the C library from a 16-page start: run to its end, and killed while it
 * grows. Either way the pool's used pages and its code pages go back to what they were. */

#define GROW_PATH "/BIN/TST/GROW"
#define GROWPOW_PATH "/BIN/TST/GROWPOW"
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
