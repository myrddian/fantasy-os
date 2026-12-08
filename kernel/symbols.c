/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

#include <string.h>

/* The symbol table and its shims (spec/abi/kernel-v1.md#symbol-table), with the shim block of
 * spec/abi/kernel-v2.md#memory-map.
 *
 * Entry i owns the shim at 00002000 + 8i: NOP, a long JMP header and an aligned target. Programs call a
 * symbol only through its shim, so re-pointing the shim moves the function for every caller.
 * Entries and shims are never freed. Withdrawing a symbol sets its target to 0 and points its
 * shim at WithdrawnSymbol, and exporting the name again reuses both. */

#define SHIM_HEADER_WORD 0x0EFE0043u

extern char __bss_start[]; /* the kernel image's end */

static KSymbol symbol_table[SYMBOL_CAPACITY];
static uint32_t symbol_count;

uint32_t symbols_count(void)
{
    return symbol_count;
}

const KSymbol *symbols_table(void)
{
    return symbol_table;
}

static void write_shim_target(uint32_t shim, uint32_t target)
{
    *(volatile uint32_t *)(shim + 4u) = target;
}

/* The entry for name, withdrawn or not, or NULL. */
static KSymbol *find_symbol(const char *name)
{
    uint32_t i;

    for (i = 0; i < symbol_count; i++) {
        if (strcmp(symbol_table[i].name, name) == 0) {
            return &symbol_table[i];
        }
    }
    return NULL;
}

static bool valid_name(const char *name)
{
    size_t length;

    if (name == NULL) {
        return false;
    }
    length = strlen(name);
    return length > 0 && length < SYMBOL_NAME_SIZE;
}

static void add_symbol(const char *name, uint32_t target)
{
    KSymbol *symbol = &symbol_table[symbol_count];

    memset(symbol->name, 0, SYMBOL_NAME_SIZE);
    strcpy(symbol->name, name);
    symbol->shim = SHIM_BLOCK_START + symbol_count * SHIM_SIZE;
    *(volatile uint32_t *)symbol->shim = SHIM_HEADER_WORD;
    write_shim_target(symbol->shim, target);
    symbol->target = target;
    symbol_count++;
    info_set(INFO_SYMBOL_COUNT, symbol_count);
}

/* Gives name a shim that jumps to target. Returns 0, or -2 when name is exported, -3 when the
 * table is full and -4 for an empty or over-long name or a target of 0. */
int32_t SymExport(const char *name, uint32_t target)
{
    KSymbol *symbol;

    if (!valid_name(name) || target == 0) {
        return KERR_INVALID;
    }
    symbol = find_symbol(name);
    if (symbol != NULL && symbol->target != 0) {
        return KERR_EXISTS;
    }
    if (symbol == NULL) {
        if (symbol_count == SYMBOL_CAPACITY) {
            return KERR_NO_SPACE;
        }
        add_symbol(name, target);
    } else {
        write_shim_target(symbol->shim, target);
        symbol->target = target;
    }
    return 0;
}

/* Withdraws name. A name that is not exported is left alone. */
void SymWithdraw(const char *name)
{
    KSymbol *symbol;

    if (!valid_name(name)) {
        return;
    }
    symbol = find_symbol(name);
    if (symbol != NULL && symbol->target != 0) {
        symbol->target = 0;
        write_shim_target(symbol->shim, (uint32_t)&WithdrawnSymbol);
    }
}

/* Whether SymExport(name, target) would succeed for a nonzero target, without exporting: 0, -4
 * or -2. A name with no entry yet adds one to new_entries, so a caller that exports several
 * names can check the table has room for them all. */
int32_t symbols_exportable(const char *name, uint32_t *new_entries)
{
    KSymbol *symbol;

    if (!valid_name(name)) {
        return KERR_INVALID;
    }
    symbol = find_symbol(name);
    if (symbol == NULL) {
        (*new_entries)++;
    }
    return symbol != NULL && symbol->target != 0 ? KERR_EXISTS : 0;
}

/* Withdraws every symbol whose target lies in base to end, the code of a program that ends. */
void symbols_withdraw_range(uint32_t base, uint32_t end)
{
    uint32_t i;

    for (i = 0; i < symbol_count; i++) {
        KSymbol *symbol = &symbol_table[i];

        if (symbol->target >= base && symbol->target < end) {
            symbol->target = 0;
            write_shim_target(symbol->shim, (uint32_t)&WithdrawnSymbol);
        }
    }
}

/* The shim address of an exported name, or 0. */
uint32_t SymLookup(const char *name)
{
    KSymbol *symbol;

    if (!valid_name(name)) {
        return 0;
    }
    symbol = find_symbol(name);
    return symbol != NULL && symbol->target != 0 ? symbol->shim : 0;
}

/* The entry whose shim holds address, or NULL outside the shim block's used part. */
static const KSymbol *shim_symbol(uint32_t address)
{
    if (address < SHIM_BLOCK_START || address >= SHIM_BLOCK_START + symbol_count * SHIM_SIZE) {
        return NULL;
    }
    return &symbol_table[(address - SHIM_BLOCK_START) / SHIM_SIZE];
}

/* The exported kernel entry with the highest target at or below address, or NULL. Only an address
 * in the kernel image has one, and only a target in it counts, since programs' code lies below
 * the kernel, so the symbol's extent ends at the next target or the image end. */
static const KSymbol *nearest_target(uint32_t address)
{
    const KSymbol *best = NULL;
    uint32_t i;

    if (address < (uint32_t)__kernel_start || address >= (uint32_t)__bss_start) {
        return NULL;
    }
    for (i = 0; i < symbol_count; i++) {
        const KSymbol *symbol = &symbol_table[i];

        if (symbol->target >= (uint32_t)__kernel_start && symbol->target <= address &&
            (best == NULL || symbol->target > best->target)) {
            best = symbol;
        }
    }
    return best;
}

/* The name of the symbol that address falls in, and address's offset from it. An address in the
 * shim block names that shim's entry. An address in the kernel image names the exported symbol
 * with the highest target at or below it. Returns NULL when no symbol fits. */
const char *SymName(uint32_t address, uint32_t *offset)
{
    const KSymbol *symbol = shim_symbol(address);
    uint32_t base;

    if (symbol != NULL) {
        base = symbol->shim;
    } else {
        symbol = nearest_target(address);
        if (symbol == NULL) {
            return NULL;
        }
        base = symbol->target;
    }
    if (offset != NULL) {
        *offset = address - base;
    }
    return symbol->name;
}

/* The target of every withdrawn shim, so a stale caller ends with -10 instead of running freed
 * code. */
void WithdrawnSymbol(void)
{
    TaskExit(KERR_UNRESOLVED);
}

/* Exports the kernel's own functions, in export table order. */
void symbols_init(void)
{
    uint32_t i;

    symbol_count = 0;
    for (i = 0; i < kernel_export_count; i++) {
        const KExport *export = &kernel_exports[i];

        if (SymExport(export->name, (uint32_t)export->target) != 0) {
            Panic("bad kernel export table");
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
