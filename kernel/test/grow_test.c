#include "test.h"

/* Growing task heaps (spec/abi/kernel-v2.md#task-heaps) with /BIN/TST/GROW, which takes 8 MiB in
 * 64 KiB pieces from a 16-page start: run to its end, and killed while it grows. Either way the
 * pool's used pages and its code pages go back to what they were. */

#define GROW_PATH "/BIN/TST/GROW"
#define GROWPOW_PATH "/BIN/TST/GROWPOW"
#define KILL_AT_PAGES 512u /* the heap pages at which the kill comes, 2 MiB into the growth */

bool test_grow_program(void)
{
    LoadSnapshot before;

    load_snapshot(&before);
    CHECK(TaskWait(TaskRun(GROW_PATH, TASK_INTERACTIVE)) == 0);
    CHECK(load_unchanged(&before));
    return true;
}

/* /BIN/TST/GROWPOW asks for 128 pieces of exactly 64 KiB, each a 128 KiB block with its header:
 * malloc returns NULL before the last, the program lives and exits 0, and the pool goes back to
 * what it was. */
bool test_grow_power_of_two(void)
{
    LoadSnapshot before;

    load_snapshot(&before);
    CHECK(TaskWait(TaskRun(GROWPOW_PATH, TASK_INTERACTIVE)) == 0);
    CHECK(load_unchanged(&before));
    return true;
}

/* TaskKill from this task lands while GROW is between two runs of its growth: its heap has grown
 * past the start and not yet to the end. */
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
        CHECK(TaskMem(id, &mem) == 0);
    } while (mem.heap_pages < KILL_AT_PAGES);
    CHECK(mem.heap_pages < 2048u && mem.heap_base == task_get((uint32_t)id)->heap_base);
    CHECK(TaskKill(id) == 0 && TaskWait(id) == -1);
    CHECK(load_unchanged(&before));
    return true;
}
