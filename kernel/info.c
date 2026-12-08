/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

/* The kernel info block v2 at 00001000 (spec/abi/kernel-v2.md#info-block): the fixed place where
 * MCP finds the crash record, the task table, the symbol table and the memory layout. */

#define INFO_BLOCK_WORDS 64u

static volatile uint32_t *info_block(void)
{
    return (volatile uint32_t *)INFO_BLOCK_ADDRESS;
}

/* Clears the magic before anything else at boot, so a block left in RAM by an earlier run is not
 * taken for this kernel's while info_init has not written it. */
void info_invalidate(void)
{
    info_block()[INFO_MAGIC] = 0;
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
    info[INFO_POOL_START] = POOL_START;
    info[INFO_POOL_END] = POOL_END;
    info[INFO_RAM_SIZE] = RAM_END;
    info[INFO_SHIM_BLOCK] = SHIM_BLOCK_START;
    info[INFO_CON_RECORD] = con_record_address();
#if __CONS32_PROFILE__
    info[INFO_CRASH_VERSION] = CRASH_RECORD_VERSION;
#endif
    info[INFO_MAGIC] = INFO_MAGIC_WORD;
}

void info_set(uint32_t field, uint32_t value)
{
    info_block()[field] = value;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
