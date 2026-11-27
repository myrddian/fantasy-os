#include "kernel.h"

#include <string.h>

/* The code area's program part, 00402000-007FFFFF (spec/abi/kernel-v1.md#memory-map), handed out
 * as first-fit blocks. Each loaded program owns one block, and a task that is loading one holds
 * another until the program starts, so there are at most two blocks per task. The blocks are
 * kept sorted by address, and a free gap between two of them is found by walking the list.
 * Every call is made with the lock held. */

#define BLOCK_CAPACITY (2u * TASK_CAPACITY)
#define BLOCK_ALIGN 8u

typedef struct Block {
    uint32_t base;
    uint32_t size;
} Block;

static Block blocks[BLOCK_CAPACITY];
static uint32_t block_count;

static void insert(uint32_t at, uint32_t base, uint32_t size)
{
    memmove(&blocks[at + 1], &blocks[at], (block_count - at) * sizeof blocks[0]);
    blocks[at].base = base;
    blocks[at].size = size;
    block_count++;
}

/* The lowest free run of size bytes, rounded up to 8, or 0 when no gap is large enough. */
uint32_t codearea_alloc(uint32_t size)
{
    uint32_t start = PROGRAM_AREA_START;
    uint32_t i;

    if (size > CODE_AREA_END - PROGRAM_AREA_START || block_count == BLOCK_CAPACITY) {
        return 0;
    }
    size = size == 0 ? BLOCK_ALIGN : (size + BLOCK_ALIGN - 1u) & ~(BLOCK_ALIGN - 1u);
    for (i = 0; i < block_count; i++) {
        if (blocks[i].base - start >= size) {
            break;
        }
        start = blocks[i].base + blocks[i].size;
    }
    if (CODE_AREA_END - start < size) {
        return 0;
    }
    insert(i, start, size);
    return start;
}

/* The index of the block at base, or block_count. */
static uint32_t find(uint32_t base)
{
    uint32_t i = 0;

    while (i < block_count && blocks[i].base != base) {
        i++;
    }
    return i;
}

/* Frees the block at base. Only the kernel frees blocks, so any other address is a kernel bug. */
void codearea_free(uint32_t base)
{
    uint32_t i = find(base);

    if (i == block_count) {
        Panic("codearea_free: no such block");
    }
    block_count--;
    memmove(&blocks[i], &blocks[i + 1], (block_count - i) * sizeof blocks[0]);
}

/* The size of the block at base, or 0. */
uint32_t codearea_size(uint32_t base)
{
    uint32_t i = find(base);

    return i == block_count ? 0 : blocks[i].size;
}

/* The bytes in use, for MemInfo and for tests that check the area is as it was. */
uint32_t codearea_used(void)
{
    uint32_t used = 0;
    uint32_t i;

    for (i = 0; i < block_count; i++) {
        used += blocks[i].size;
    }
    return used;
}
