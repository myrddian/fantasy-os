/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include <string.h>

/* The symbol table and its shims (spec/abi/kernel-v1.md#symbol-table), and the fixed bottom of
 * the memory map that holds them (spec/abi/kernel-v2.md#memory-map). Withdrawn entries stay in
 * the table, so these tests use names of their own and withdraw them before they return. */

#define SHIM_HEADER_WORD 0x0EFE0043u
#define FIRST_SHIM 0x00002000u
#define INFO_WORDS 64u

extern char __bss_start[];

typedef int (*IntFn)(int);
typedef int32_t (*IdFn)(void);
typedef void (*VoidFn)(void);
typedef int32_t (*MemInfoFn)(KMemInfo *);

static int twice(int x)
{
    return 2 * x;
}

static int thrice(int x)
{
    return 3 * x;
}

static const volatile uint32_t *shim_words(uint32_t shim)
{
    return (const volatile uint32_t *)shim;
}

static bool is_shim(uint32_t shim, uint32_t target)
{
    uint32_t end = SHIM_BLOCK_START + symbols_count() * SHIM_SIZE;

    return shim >= SHIM_BLOCK_START && shim < end && shim_words(shim)[0] == SHIM_HEADER_WORD &&
           shim_words(shim)[1] == target;
}

static bool same_name(const char *name, const char *want)
{
    return name != NULL && strcmp(name, want) == 0;
}

/* The table starts with the export table in order, and the info block keeps the count as
 * symbols are added. */
bool test_sym_info_count(void)
{
    const volatile uint32_t *info = (const volatile uint32_t *)INFO_BLOCK_ADDRESS;
    const KSymbol *table = symbols_table();
    uint32_t count = symbols_count();
    uint32_t i;
    bool counted;

    counted = SymExport("TestCounted", (uint32_t)&twice) == 0;
    counted = counted && info[INFO_SYMBOL_COUNT] == count + 1;
    SymWithdraw("TestCounted");
    if (!counted || info[INFO_SYMBOL_COUNT] != symbols_count() || count < kernel_export_count) {
        return false;
    }
    if (info[INFO_SYMBOL_TABLE] != (uint32_t)table || info[INFO_SYMBOL_CAPACITY] != SYMBOL_CAPACITY) {
        return false;
    }
    for (i = 0; i < kernel_export_count; i++) {
        if (strcmp(table[i].name, kernel_exports[i].name) != 0 ||
            table[i].shim != SHIM_BLOCK_START + i * SHIM_SIZE) {
            return false;
        }
    }
    return true;
}

/* The null page holds FFFFFFFF in every word. The info block is version 2 and gives the layout:
 * the pool from 00004000 to the kernel, the RAM size and the shim block, whose first shim is the
 * first export's. Check the crash version and the reserved words. */
bool test_info_layout(void)
{
    const volatile uint32_t *null_page = (const volatile uint32_t *)0;
    const volatile uint32_t *info = (const volatile uint32_t *)INFO_BLOCK_ADDRESS;
    uint32_t i;

    for (i = 0; i < NULL_PAGE_WORDS; i++) {
        CHECK(null_page[i] == 0xFFFFFFFFu);
    }
    CHECK(info[INFO_MAGIC] == INFO_MAGIC_WORD && info[INFO_VERSION] == 2u);
    CHECK(info[INFO_POOL_START] == 0x00004000u && info[INFO_POOL_END] == (uint32_t)__kernel_start);
    CHECK(info[INFO_RAM_SIZE] == *CONS32_RAM_SIZE && info[INFO_SHIM_BLOCK] == FIRST_SHIM);
    CHECK(info[INFO_CRASH_VERSION] == CRASH_RECORD_VERSION);
    CHECK(info[INFO_CON_RECORD] == con_record_address());
    for (i = INFO_CRASH_VERSION + 1u; i < INFO_WORDS; i++) {
        CHECK(i == INFO_CON_RECORD || info[i] == 0);
    }
    CHECK(symbols_table()[0].shim == FIRST_SHIM && SymLookup(kernel_exports[0].name) == FIRST_SHIM);
    return true;
}

/* A kernel export is reached through a JMP shim that calls the real function. */
bool test_sym_shim_jumps(void)
{
    uint32_t id = SymLookup("TaskId");
    uint32_t info = SymLookup("MemInfo");

    return is_shim(id, (uint32_t)&TaskId) && is_shim(info, (uint32_t)&MemInfo) &&
           ((IdFn)id)() == TaskId() && ((MemInfoFn)info)(NULL) == KERR_INVALID;
}

/* Exporting a live name again fails with -2 and leaves its shim alone. */
bool test_sym_export_duplicate(void)
{
    uint32_t count = symbols_count();
    uint32_t shim = SymLookup("TaskId");

    return SymExport("TaskId", (uint32_t)&twice) == KERR_EXISTS && symbols_count() == count &&
           SymLookup("TaskId") == shim && is_shim(shim, (uint32_t)&TaskId);
}

/* A withdrawn name is not found, its entry keeps target 0 and its shim no longer reaches the
 * function. Withdrawing an unknown name changes nothing. */
bool test_sym_withdraw(void)
{
    uint32_t shim;
    uint32_t count;
    bool ok;

    ok = SymExport("TestTwice", (uint32_t)&twice) == 0;
    shim = SymLookup("TestTwice");
    ok = ok && is_shim(shim, (uint32_t)&twice) && ((IntFn)shim)(21) == 42;
    SymWithdraw("TestTwice");
    ok = ok && SymLookup("TestTwice") == 0 && is_shim(shim, (uint32_t)&WithdrawnSymbol);
    ok = ok && symbols_table()[(shim - SHIM_BLOCK_START) / SHIM_SIZE].target == 0;
    count = symbols_count();
    SymWithdraw("TestNeverExported");
    return ok && symbols_count() == count && SymLookup("TestNeverExported") == 0;
}

/* Exporting a withdrawn name again reuses its entry and shim, re-pointed at the new target. */
bool test_sym_reexport(void)
{
    uint32_t first;
    uint32_t count;
    bool ok;

    ok = SymExport("TestAgain", (uint32_t)&twice) == 0;
    first = SymLookup("TestAgain");
    count = symbols_count();
    SymWithdraw("TestAgain");
    ok = ok && SymExport("TestAgain", (uint32_t)&thrice) == 0;
    ok = ok && SymLookup("TestAgain") == first && symbols_count() == count;
    ok = ok && ((IntFn)first)(7) == 21;
    SymWithdraw("TestAgain");
    return ok;
}

/* Names must be 1 to 23 bytes and targets nonzero; a rejected export adds no entry. */
bool test_sym_invalid(void)
{
    uint32_t count = symbols_count();
    bool ok;

    ok = SymExport("", (uint32_t)&twice) == KERR_INVALID;
    ok = ok && SymExport(NULL, (uint32_t)&twice) == KERR_INVALID;
    ok = ok && SymExport("TestZeroTarget", 0) == KERR_INVALID;
    ok = ok && SymExport("TestNameOf24Characters__", (uint32_t)&twice) == KERR_INVALID;
    ok = ok && symbols_count() == count && SymLookup("NoSuchName") == 0;
    ok = ok && SymExport("TestNameOf23Characters_", (uint32_t)&twice) == 0;
    ok = ok && SymLookup("TestNameOf23Characters_") != 0;
    SymWithdraw("TestNameOf23Characters_");
    return ok;
}

/* An address inside a function or a shim gives the symbol's name and the offset from it. An
 * address before or past the kernel image names nothing, and a NULL offset is not written. */
bool test_sym_name(void)
{
    uint32_t shim = SymLookup("Print");
    uint32_t offset = 99;
    bool ok;

    ok = SymName((uint32_t)__bss_start, &offset) == NULL && offset == 99;
    ok = ok && SymName(POOL_START, &offset) == NULL && SymName(POOL_END - 4u, &offset) == NULL;
    ok = ok && SymName((uint32_t)__bss_start - 4u, NULL) != NULL;
    ok = ok && SymName((uint32_t)__kernel_start - 4u, &offset) == NULL && offset == 99;
    ok = ok && SymExport("TestProgramFn", POOL_START) == 0;
    ok = ok && !same_name(SymName((uint32_t)__kernel_start, &offset), "TestProgramFn");
    SymWithdraw("TestProgramFn");
    ok = ok && same_name(SymName((uint32_t)&TaskSleep, &offset), "TaskSleep") && offset == 0;
    ok = ok && same_name(SymName((uint32_t)&TaskSleep + 8, &offset), "TaskSleep") && offset == 8;
    ok = ok && same_name(SymName(shim + 4, &offset), "Print") && offset == 4;
    ok = ok && SymName(0, &offset) == NULL;
    ok = ok && SymExport("TestNamed", (uint32_t)&thrice) == 0;
    ok = ok && same_name(SymName((uint32_t)&thrice + 4, &offset), "TestNamed") && offset == 4;
    SymWithdraw("TestNamed");
    return ok && !same_name(SymName((uint32_t)&thrice, &offset), "TestNamed");
}

static VoidFn withdrawn_shim;

static void call_withdrawn(void)
{
    withdrawn_shim();
    TaskExit(0);
}

/* A task that calls a withdrawn symbol through its shim ends with exit code -10. */
bool test_sym_withdrawn_call(void)
{
    bool ok = SymExport("TestGone", (uint32_t)&twice) == 0;
    int32_t id;

    withdrawn_shim = (VoidFn)SymLookup("TestGone");
    SymWithdraw("TestGone");
    id = TaskSpawnFn(&call_withdrawn, "stale", TASK_BACKGROUND, 1);
    return ok && id > 0 && TaskWait(id) == KERR_UNRESOLVED;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
