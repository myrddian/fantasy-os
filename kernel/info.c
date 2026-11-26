#include "kernel.h"

/* The kernel info block at 003FFF00 (spec/abi/kernel-v1.md#info-block): the fixed place where
 * MCP finds the crash record, the task table and the symbol table. */

#define INFO_BLOCK_WORDS 64u

uint32_t kernel_crash_record[CRASH_RECORD_WORDS];
uint32_t kernel_task_table[TASK_CAPACITY * TASK_ENTRY_WORDS];

static volatile uint32_t *info_block(void)
{
    return (volatile uint32_t *)INFO_BLOCK_ADDRESS;
}

/* Writes every field, the magic last, so a reader that sees the magic sees a whole block. */
void info_init(void)
{
    volatile uint32_t *info = info_block();
    uint32_t i;

    for (i = 0; i < INFO_BLOCK_WORDS; i++) {
        info[i] = 0;
    }
    info[INFO_VERSION] = KERNEL_VERSION;
    info[INFO_CRASH_RECORD] = (uint32_t)kernel_crash_record;
    info[INFO_TASK_TABLE] = (uint32_t)kernel_task_table;
    info[INFO_TASK_CAPACITY] = TASK_CAPACITY;
    info[INFO_SYMBOL_TABLE] = (uint32_t)symbols_table();
    info[INFO_SYMBOL_COUNT] = symbols_count();
    info[INFO_SYMBOL_CAPACITY] = SYMBOL_CAPACITY;
    info[INFO_CURRENT_TASK] = 0;
    info[INFO_TICKS] = 0;
    info[INFO_MAGIC] = INFO_MAGIC_WORD;
}

void info_set(uint32_t field, uint32_t value)
{
    info_block()[field] = value;
}
