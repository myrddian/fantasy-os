#include "test.h"

#include <stdlib.h>
#include <string.h>

/* MemInfo and TaskMem (spec/abi/kernel-v1.md#memory-queries), checked against the pool, the code
 * area, the system heap and the task table as the kernel keeps them. */

#define HELD_PAGES 3u
#define HEAP_PROBE 1000u
#define PAST_RAM 0x00FFFFF0u /* a KMemInfo or KTaskMem here runs past the end of RAM */

extern char __heap_start[];
extern char __heap_end[];

static volatile bool hold;

static void wait_here(void)
{
    while (hold) {
        TaskSleep(MS_PER_TICK);
    }
}

static bool slots_are(const KTaskMem *mem, uint32_t id)
{
    return mem->data_limit == DATA_SLOTS_START + id * SLOT_SIZE &&
           mem->data_base == mem->data_limit + SLOT_SIZE &&
           mem->return_limit == RETURN_SLOTS_START + id * SLOT_SIZE &&
           mem->return_base == mem->return_limit + SLOT_SIZE;
}

static bool meminfo_checks(void)
{
    KMemInfo info;
    uint32_t heap_start = ((uint32_t)__heap_start + 7u) & ~7u;
    uint32_t used;
    void *probe;

    CHECK(MemInfo(NULL) == KERR_INVALID && MemInfo((KMemInfo *)PAST_RAM) == KERR_INVALID);
    CHECK(MemInfo(&info) == 0);
    CHECK(info.pool_pages_total == PAGE_COUNT && info.pool_pages_used == memory_pages_used());
    CHECK(info.code_bytes_total == CODE_AREA_END - PROGRAM_AREA_START);
    CHECK(info.code_bytes_used == codearea_used());
    CHECK(info.heap_bytes_total == (uint32_t)__heap_end - heap_start);
    CHECK(info.heap_bytes_used < info.heap_bytes_total);
    used = info.heap_bytes_used;
    probe = heap_malloc(HEAP_PROBE);
    CHECK(probe != NULL && MemInfo(&info) == 0 && info.heap_bytes_used >= used + HEAP_PROBE);
    heap_free(probe);
    CHECK(MemInfo(&info) == 0 && info.heap_bytes_used == used);
    return true;
}

static bool taskmem_limits(void)
{
    KTaskMem mem;
    int32_t free_id = -1;
    int32_t id;

    for (id = 63; id > 0 && free_id < 0; id--) {
        if (kernel_task_table[id].state == TASK_FREE) {
            free_id = id;
        }
    }
    CHECK(TaskMem(-1, &mem) == KERR_INVALID && TaskMem(64, &mem) == KERR_INVALID);
    CHECK(TaskMem(0, NULL) == KERR_INVALID && TaskMem(0, (KTaskMem *)PAST_RAM) == KERR_INVALID);
    CHECK(free_id > 0 && TaskMem(free_id, &mem) == KERR_NOT_FOUND);
    CHECK(TaskMem(0, &mem) == 0 && mem.heap_base == 0 && mem.heap_pages == 0);
    CHECK(mem.code_base == 0 && mem.code_size == 0 && slots_are(&mem, 0));
    return true;
}

/* A thread with heap pages of its own, which the pool count and the table both show. */
static bool taskmem_thread(void)
{
    KMemInfo before;
    KMemInfo during;
    KTaskMem mem;
    int32_t id;

    CHECK(MemInfo(&before) == 0);
    hold = true;
    id = TaskSpawnFn(&wait_here, "holder", TASK_SYSTEM, HELD_PAGES);
    CHECK(id > 0 && TaskMem(id, &mem) == 0 && MemInfo(&during) == 0);
    CHECK(mem.heap_pages == HELD_PAGES && mem.heap_pages == kernel_task_table[id].heap_pages);
    CHECK(mem.heap_base == task_get((uint32_t)id)->heap_base && mem.heap_base >= PAGE_POOL_START);
    CHECK(mem.code_base == 0 && mem.code_size == 0 && slots_are(&mem, (uint32_t)id));
    CHECK(during.pool_pages_used == before.pool_pages_used + HELD_PAGES);
    hold = false;
    CHECK(TaskWait(id) == 0 && TaskMem(id, &mem) == KERR_NOT_FOUND);
    CHECK(MemInfo(&during) == 0 && during.pool_pages_used == before.pool_pages_used);
    return true;
}

/* A program's code block, which the code area count shows. */
static bool taskmem_program(void)
{
    KMemInfo before;
    KMemInfo during;
    KTaskMem mem;
    int32_t id;

    CHECK(MemInfo(&before) == 0);
    id = TaskRun("/BIN/TST/SPIN", TASK_BACKGROUND);
    CHECK(id > 0 && TaskMem(id, &mem) == 0 && MemInfo(&during) == 0);
    CHECK(mem.code_base == task_get((uint32_t)id)->code_block);
    CHECK(mem.code_base >= PROGRAM_AREA_START);
    CHECK(mem.code_size == codearea_size(mem.code_base) && mem.code_size != 0);
    CHECK(during.code_bytes_used == before.code_bytes_used + mem.code_size);
    CHECK(mem.heap_pages == DEFAULT_HEAP_PAGES && mem.heap_base != 0);
    CHECK(slots_are(&mem, (uint32_t)id));
    CHECK(TaskKill(id) == 0 && TaskWait(id) == -1);
    CHECK(MemInfo(&during) == 0 && during.code_bytes_used == before.code_bytes_used);
    return true;
}

bool test_mem_queries(void)
{
    return meminfo_checks() && taskmem_limits() && taskmem_thread() && taskmem_program();
}
