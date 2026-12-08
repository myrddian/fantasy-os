/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ld.h"

#include <string.h>

/* The names of a link (spec/abi/elf-v1.md#merged-objects): every global that an object defines,
 * found by name. A global defined twice is an error naming both objects, except that a global of
 * the C library that another object defines is that object's, and the library's copy stays local
 * to the library. Exactly one object, the program object, defines __cc_entry, or none in a
 * --library link. Each --export name must be such a global, never __cc_entry or main, which
 * belong to the program, and a function the kernel can export. */

static uint32_t hash(const char *name)
{
    uint32_t h = 2166136261u;

    while (*name != '\0') {
        h = (h ^ (uint32_t)(unsigned char)*name) * 16777619u;
        name++;
    }
    return h;
}

static void table_init(Table *t, uint32_t names)
{
    uint32_t size = 16;

    while (size < 2u * names + 1u) {
        size *= 2u;
    }
    t->slots = ld_alloc(size, sizeof *t->slots);
    t->mask = size - 1u;
}

/* The table holds at most half as many names as slots, so a free slot always ends the probe. */
Entry *table_slot(Table *t, const char *name)
{
    uint32_t i = hash(name) & t->mask;

    while (t->slots[i].name != NULL && strcmp(t->slots[i].name, name) != 0) {
        i = (i + 1u) & t->mask;
    }
    return &t->slots[i];
}

static void add_global(Link *l, int object, uint32_t index)
{
    const char *name = l->objs[object].syms[index].name;
    Entry *e = table_slot(&l->names, name);

    if (e->name != NULL && (strcmp(name, LD_ENTRY) == 0 || object == l->libc_object)) {
        return; /* find_entry reports a second program object; the C library's copy stays local */
    }
    if (e->name != NULL) {
        ld_error(l, "duplicate symbol '", name, "' in ", l->objs[e->object].path, " and ",
                 l->objs[object].path, NULL);
        return;
    }
    e->name = name;
    e->object = object;
    e->index = index;
}

static int defines_entry(const Object *o)
{
    uint32_t s;

    for (s = o->first_global; s < o->sym_count; s++) {
        if (o->syms[s].shndx != SHN_UNDEF && strcmp(o->syms[s].name, LD_ENTRY) == 0) {
            return 1;
        }
    }
    return 0;
}

/* Lists the objects that define __cc_entry, or every object when none does. */
static void list_programs(const Link *l, int programs, Buffer *list)
{
    int i;

    for (i = 0; i < l->count; i++) {
        if (programs == 0 || defines_entry(&l->objs[i])) {
            buf_putc(list, ' ');
            buf_puts(list, l->objs[i].path);
        }
    }
}

/* The program object, or a message that lists every object (none) or the program objects. A
 * --library link has none, and lists any. */
static void find_entry(Link *l)
{
    Buffer list;
    int programs = 0;
    int i;

    buf_init(&list);
    for (i = 0; i < l->count; i++) {
        if (defines_entry(&l->objs[i])) {
            programs++;
            l->entry = i;
        }
    }
    if (programs != (l->library ? 0 : 1)) {
        list_programs(l, programs, &list);
    }
    if (l->library) {
        l->entry = -1;
        if (programs != 0) {
            ld_error(l, "--library: a program object defines __cc_entry:", list.data, NULL);
        }
    } else if (programs == 0) {
        ld_error(l, "no program object, none defines __cc_entry:", list.data, NULL);
    } else if (programs > 1) {
        ld_error(l, "more than one program object defines __cc_entry:", list.data, NULL);
    } else {
        const Object *o = &l->objs[l->entry];
        const Entry *e = table_slot(&l->names, LD_ENTRY);

        if (o->syms[e->index].shndx != SEC_TEXT || o->syms[e->index].value != 0) {
            ld_error(l, o->path, ": __cc_entry is not at offset 0 of .text", NULL);
        }
    }
    buf_free(&list);
}

/* The longest name the kernel's loader exports (spec/abi/kernel-v1.md#programs). */
#define EXPORT_NAME_MAX 23u

/* Why name, defined as entry e, cannot be exported, or NULL when it can. __cc_heap_pages stays
 * global in any case, so its --export changes nothing, though it is data. */
static const char *export_fault(const Link *l, const char *name, const Entry *e)
{
    if (strcmp(name, LD_ENTRY) == 0 || strcmp(name, "main") == 0) {
        return "it belongs to the program";
    }
    if (e->name == NULL) {
        return "no object defines it as a global";
    }
    if (strcmp(name, LD_HEAP_PAGES) == 0) {
        return NULL;
    }
    if (strlen(name) > EXPORT_NAME_MAX) {
        return "longer than the kernel's 23-byte export limit";
    }
    if (l->objs[e->object].syms[e->index].type != STT_FUNC) {
        return "it is data, and the loader exports only functions";
    }
    return NULL;
}

static void mark_exports(Link *l)
{
    int i;

    for (i = 0; i < l->export_count; i++) {
        const char *name = l->exports[i];
        Entry *e = table_slot(&l->names, name);
        const char *fault = export_fault(l, name, e);

        if (fault != NULL) {
            ld_error(l, "cannot export '", name, "': ", fault, NULL);
        } else {
            e->exported = 1;
        }
    }
}

void names_collect(Link *l)
{
    uint32_t names = 0;
    int i;

    for (i = 0; i < l->count; i++) {
        names += l->objs[i].sym_count;
    }
    table_init(&l->names, names);
    for (i = 0; i < l->count; i++) {
        const Object *o = &l->objs[i];
        uint32_t s;

        for (s = o->first_global; s < o->sym_count; s++) {
            if (o->syms[s].shndx != SHN_UNDEF) {
                add_global(l, i, s);
            }
        }
    }
    find_entry(l);
    mark_exports(l);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
