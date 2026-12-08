/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ld.h"

#include <string.h>

/* The output .symtab and .strtab (spec/abi/elf-v1.md#merged-objects): the null symbol and the
 * three section symbols, then every named symbol of each object in layout order, local, except
 * __cc_entry, __cc_heap_pages and the --export names, which follow as globals. The imports, the
 * undefined names that no object defines, come last, once each, in order of first reference. */

static void put(Link *l, const char *name, uint32_t value, uint32_t bind, uint32_t type,
                uint32_t shndx)
{
    uint32_t offset = 0;

    if (name[0] != '\0') {
        offset = (uint32_t)l->sec[SEC_STRTAB].len;
        buf_puts(&l->sec[SEC_STRTAB], name);
        buf_putc(&l->sec[SEC_STRTAB], '\0');
    }
    elf_put_symbol(&l->sec[SEC_SYMTAB], offset, value, (int)bind, (int)type, shndx);
    l->sym_out++;
}

static uint32_t out_value(const Object *o, const Sym *s)
{
    return s->shndx >= SEC_TEXT && s->shndx <= SEC_BSS ? o->base[s->shndx] + s->value : s->value;
}

/* A global of object stays global only as the name's definition, so the C library's copy of a
 * name that another object defines stays local. */
static int stays_global(Link *l, int object, const Sym *s)
{
    const Entry *e;

    if (s->bind != STB_GLOBAL || s->shndx == SHN_UNDEF) {
        return 0;
    }
    e = table_slot(&l->names, s->name);
    return e->object == object && (strcmp(s->name, LD_ENTRY) == 0 ||
                                   strcmp(s->name, LD_HEAP_PAGES) == 0 || e->exported);
}

/* The defined symbols of one object with the given output binding. */
static void put_defined(Link *l, int object, uint32_t bind)
{
    const Object *o = &l->objs[object];
    uint32_t s;

    for (s = 1; s < o->sym_count; s++) {
        const Sym *y = &o->syms[s];

        if (y->type == STT_SECTION || y->shndx == SHN_UNDEF || y->name[0] == '\0' ||
            (stays_global(l, object, y) ? STB_GLOBAL : STB_LOCAL) != bind) {
            continue;
        }
        put(l, y->name, out_value(o, y), bind, y->type, y->shndx);
    }
}

static void put_imports(Link *l, Object *o)
{
    uint32_t s;

    for (s = o->first_global; s < o->sym_count; s++) {
        Entry *e;

        if (o->syms[s].shndx != SHN_UNDEF) {
            continue;
        }
        e = table_slot(&l->names, o->syms[s].name);
        if (e->name == NULL) {
            e->name = o->syms[s].name;
            e->object = -1;
            e->index = l->sym_out;
            put(l, e->name, 0, STB_GLOBAL, STT_NOTYPE, SHN_UNDEF);
        }
        if (e->object < 0) {
            o->import[s] = e->index;
        }
    }
}

void symtab_build(Link *l)
{
    uint32_t k;
    int i;

    buf_putc(&l->sec[SEC_STRTAB], '\0');
    put(l, "", 0, STB_LOCAL, STT_NOTYPE, 0);
    for (k = SEC_TEXT; k <= SEC_BSS; k++) {
        put(l, "", 0, STB_LOCAL, STT_SECTION, k);
    }
    for (i = 0; i < l->count; i++) {
        put_defined(l, l->order[i], STB_LOCAL);
    }
    l->first_global = l->sym_out;
    for (i = 0; i < l->count; i++) {
        put_defined(l, l->order[i], STB_GLOBAL);
    }
    for (i = 0; i < l->count; i++) {
        put_imports(l, &l->objs[l->order[i]]);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
