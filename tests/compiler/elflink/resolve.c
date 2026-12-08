/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "elflink.h"

#include <stdio.h>
#include <string.h>

/* The global symbols across the objects, the entry and the final address of every symbol
 * (spec/abi/elf-v1.md#elflink). */

int link_error(Link *l, const char *what, const char *name)
{
    fprintf(stderr, "elflink: %s '%s'\n", what, name);
    l->errors++;
    return 0;
}

static Global *find_global(Link *l, const char *name)
{
    int i;

    for (i = 0; i < l->global_count; i++) {
        if (strcmp(l->globals[i].name, name) == 0) {
            return &l->globals[i];
        }
    }
    return NULL;
}

static void add_global(Link *l, const char *name, uint32_t value)
{
    if (find_global(l, name) != NULL) {
        link_error(l, "duplicate symbol", name);
    } else if (l->global_count == MAX_GLOBALS) {
        link_error(l, "too many global symbols at", name);
    } else {
        l->globals[l->global_count].name = name;
        l->globals[l->global_count].value = value;
        l->global_count++;
    }
}

static uint32_t sym_addr(const Object *o, const ElfSym *sym)
{
    return sym->shndx == SHN_ABS ? sym->value : o->sec[sym->shndx].addr + sym->value;
}

static int is_definition(const ElfSym *sym)
{
    return sym->bind != STB_LOCAL && sym->shndx != SHN_UNDEF;
}

static int defines_entry(const Object *o, uint32_t *addr)
{
    uint32_t s;

    for (s = 1; s < o->sym_count; s++) {
        if (is_definition(&o->syms[s]) && strcmp(o->syms[s].name, "__cc_entry") == 0) {
            *addr = sym_addr(o, &o->syms[s]);
            return 1;
        }
    }
    return 0;
}

static void list_objects(const Link *l, int with_entry)
{
    uint32_t addr;
    int i;

    for (i = 0; i < l->count; i++) {
        if (with_entry < 0 || defines_entry(&l->objs[i], &addr) == with_entry) {
            fprintf(stderr, " %s", l->objs[i].path);
        }
    }
    fputc('\n', stderr);
}

/* Exactly one object, the program object, defines __cc_entry: the stub calls it. Library
 * objects have none (spec/abi/elf-v1.md#program-and-library-objects). */
void find_entry(Link *l)
{
    int programs = 0;
    int i;

    for (i = 0; i < l->count; i++) {
        programs += defines_entry(&l->objs[i], &l->stub.target[STUB_ENTRY]);
    }
    if (programs == 1) {
        return;
    }
    if (programs == 0) {
        fprintf(stderr, "elflink: no program object, none defines __cc_entry:");
        list_objects(l, -1);
    } else {
        fprintf(stderr, "elflink: more than one program object defines __cc_entry:");
        list_objects(l, 1);
    }
    l->errors++;
}

/* The routines of the stub, the layout names, then every object's globals. */
void collect_globals(Link *l, const uint32_t defined[STUB_DEFINED])
{
    int k;
    int i;

    for (k = 0; k < STUB_DEFINED; k++) {
        add_global(l, stub_defined_names[k], defined[k]);
    }
    add_global(l, "__bss_start", l->stub.bss_start);
    add_global(l, "__bss_end", l->stub.bss_end);
    add_global(l, "__heap_start", l->stub.heap_start);
    for (i = 0; i < l->count; i++) {
        const Object *o = &l->objs[i];
        uint32_t s;

        for (s = 1; s < o->sym_count; s++) {
            if (is_definition(&o->syms[s]) && strcmp(o->syms[s].name, "__cc_entry") != 0) {
                add_global(l, o->syms[s].name, sym_addr(o, &o->syms[s]));
            }
        }
    }
}

/* Every symbol's final address. Each undefined one must name a global. */
void resolve(Link *l)
{
    int i;
    int k;

    for (i = 0; i < l->count; i++) {
        Object *o = &l->objs[i];
        uint32_t s;

        for (s = 1; s < o->sym_count; s++) {
            const Global *g;

            if (o->syms[s].shndx != SHN_UNDEF) {
                o->resolved[s] = sym_addr(o, &o->syms[s]);
            } else if ((g = find_global(l, o->syms[s].name)) != NULL) {
                o->resolved[s] = g->value;
            } else {
                link_error(l, "undefined symbol", o->syms[s].name);
            }
        }
    }
    for (k = 0; k < STUB_ENTRY; k++) {
        const Global *g = find_global(l, stub_target_names[k]);

        if (g == NULL) {
            link_error(l, "undefined symbol", stub_target_names[k]);
        } else {
            l->stub.target[k] = g->value;
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
