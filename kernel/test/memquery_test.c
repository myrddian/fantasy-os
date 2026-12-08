/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../elf.h"

#include <stdlib.h>
#include <string.h>

/* MemInfo and TaskMem (spec/abi/kernel-v2.md#memory-queries), checked against the pool, the code
 * blocks, the system heap and the task table as the kernel keeps them. */

#define HELD_PAGES 3u
#define HEAP_PROBE 1000u
#define PAST_RAM (RAM_END - 16u) /* a KMemInfo or KTaskMem here runs past the end of RAM */
#define SPIN_PATH "/BIN/TST/SPIN"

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
    return mem->data_limit == RAM_END - STACK_SLOTS_BYTES + id * SLOT_SIZE &&
           mem->data_base == mem->data_limit + SLOT_SIZE &&
           mem->return_limit == RAM_END - STACK_SLOTS_BYTES / 2u + id * SLOT_SIZE &&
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
    CHECK(info.pool_pages_total == (POOL_END - POOL_START) / PAGE_SIZE);
    CHECK(info.pool_pages_used == memory_pages_used());
    CHECK(info.pool_largest_free_run == pool_largest_run() && info.code_pages_used == 0);
    CHECK(info.heap_bytes_total == (uint32_t)__heap_end - heap_start);
    CHECK(info.heap_bytes_used < info.heap_bytes_total);
    used = info.heap_bytes_used;
    kernel_lock();
    probe = malloc(HEAP_PROBE);
    kernel_unlock();
    CHECK(probe != NULL && MemInfo(&info) == 0 && info.heap_bytes_used >= used + HEAP_PROBE);
    kernel_lock();
    free(probe);
    kernel_unlock();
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
    CHECK(mem.code_base == 0 && mem.code_pages == 0 && slots_are(&mem, 0));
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
    CHECK(mem.heap_base == task_get((uint32_t)id)->heap_base && mem.heap_base >= POOL_START);
    CHECK(mem.code_base == 0 && mem.code_pages == 0 && slots_are(&mem, (uint32_t)id));
    CHECK(during.pool_pages_used == before.pool_pages_used + HELD_PAGES);
    hold = false;
    CHECK(TaskWait(id) == 0 && TaskMem(id, &mem) == KERR_NOT_FOUND);
    CHECK(MemInfo(&during) == 0 && during.pool_pages_used == before.pool_pages_used);
    return true;
}

/* The lowest and the highest free page now. */
static void pool_ends(uint32_t *low, uint32_t *high)
{
    kernel_lock();
    *low = pool_take_low(1);
    *high = pool_take_high(1);
    PagesFree(*low, 1);
    PagesFree(*high, 1);
    kernel_unlock();
}

/* The pages the loader reads a file of size bytes into: the file and its ELF scratch
 * (kernel/load.c, read_file). */
static uint32_t file_run_pages(int32_t file_size)
{
    uint32_t size = (uint32_t)file_size;
    uint32_t scratch = elf_scratch_bytes(size);
    uint32_t bytes;

    if (file_size < 0 || scratch > UINT32_MAX - size) {
        return 0;
    }
    bytes = size + scratch;

    return bytes == 0 ? 1u : (bytes - 1u) / PAGE_SIZE + 1u;
}

/* A program's code block, which the code page count shows. The file and its scratch were read
 * into the lowest free run, so the code block is the lowest run above them, and the heap is the
 * top of the highest. */
static bool taskmem_program(void)
{
    KMemInfo before;
    KMemInfo during;
    KTaskMem mem;
    uint32_t file_pages = file_run_pages(FileSize(SPIN_PATH));
    uint32_t low;
    uint32_t high;
    int32_t id;

    CHECK(file_pages > 0 && MemInfo(&before) == 0);
    pool_ends(&low, &high);
    id = TaskRun(SPIN_PATH, TASK_BACKGROUND);
    CHECK(id > 0 && TaskMem(id, &mem) == 0 && MemInfo(&during) == 0);
    CHECK(mem.code_base == task_get((uint32_t)id)->code_block);
    CHECK(mem.code_base == low + file_pages * PAGE_SIZE);
    CHECK(mem.code_pages == task_get((uint32_t)id)->code_pages && mem.code_pages != 0);
    CHECK(during.code_pages_used == before.code_pages_used + mem.code_pages);
    CHECK(mem.heap_pages == DEFAULT_HEAP_PAGES && mem.heap_base != 0);
    CHECK(mem.heap_base + mem.heap_pages * PAGE_SIZE == high + PAGE_SIZE);
    CHECK(slots_are(&mem, (uint32_t)id));
    CHECK(TaskKill(id) == 0 && TaskWait(id) == -1);
    CHECK(MemInfo(&during) == 0 && during.code_pages_used == before.code_pages_used);
    CHECK(during.pool_pages_used == before.pool_pages_used);
    return true;
}

bool test_mem_queries(void)
{
    return meminfo_checks() && taskmem_limits() && taskmem_thread() && taskmem_program();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
