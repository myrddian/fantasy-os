/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LD_H
#define CONS32_LD_H

/* The globals that stay global without --export: the program's entry, and the heap request
 * that the loader reads (spec/abi/elf-v1.md#merged-objects). */
#define LD_ENTRY "__cc_entry"
#define LD_HEAP_PAGES "__cc_heap_pages"

#include "elf_file.h"
#include "elf_text.h"

#include <stddef.h>
#include <stdint.h>

/*
 * ld, the object linker (spec/abi/elf-v1.md#merged-objects). It merges ELF v1 program and
 * library objects, and the C library, into one program object in the same nine-section layout,
 * or with --library library objects into one library object. It is written in
 * the compiler's subset and reaches the host only through compiler/sys.h, so the same source
 * builds on the host and on CONS-32.
 */

typedef struct Sym {
    const char *name; /* inside the object's .strtab */
    uint32_t value;
    uint32_t shndx;
    uint32_t bind;
    uint32_t type;
} Sym;

/* One input object, checked against spec/abi/elf-v1.md by object.c. */
typedef struct Object {
    const char *path;
    char *file;
    size_t size;
    uint32_t off[SEC_COUNT];
    uint32_t len[SEC_COUNT]; /* sh_size, including that of .bss */
    ElfText text;
    uint32_t first_global;
    uint32_t sym_count;
    Sym *syms;
    uint32_t base[SEC_BSS + 1]; /* where its .text, .data and .bss start in the output */
    uint32_t *import;           /* per symbol: the output index of the import it names, or 0 */
} Object;

/* A name in the link: a global that object `object` defines as symbol `index`, or, with object
 * -1, an import that is output symbol `index`. */
typedef struct Entry {
    const char *name;
    int object;
    uint32_t index;
    int exported;
} Entry;

/* An open-addressing hash table of names. It never grows: it is sized for every symbol of the
 * link. Lookups do not depend on the hash order, so the output does not either. */
typedef struct Table {
    Entry *slots;
    uint32_t mask;
} Table;

typedef struct Link {
    Object *objs;
    int count;
    int *order; /* layout order: the program object, then the others in argument order */
    const char **exports;
    int export_count;
    int library;     /* --library: the output is a library object, of library objects only */
    int libc_object; /* the C library's index in objs, last, or -1 for none */
    Table names;
    int entry; /* the program object, or -1 in a --library link */
    Buffer sec[SEC_COUNT];
    uint32_t bss_size;
    uint32_t first_global;
    uint32_t sym_out; /* the number of output symbols so far */
    int errors;
} Link;

/* diag.c: writes "ld: " and the strings up to a NULL, then a newline, and counts an error. */
void ld_error(Link *l, const char *first, ...);
/* Allocates zeroed memory, or ends the link with "ld: error: out of memory". */
void *ld_alloc(size_t count, size_t size);

/* object.c: reads path into o and checks it. Reports and returns 0 on any fault. */
uint32_t ld_u16(const char *p);
uint32_t ld_u32(const char *p);
int object_load(Link *l, Object *o, const char *path);
void object_free(Object *o);

/* names.c: the table, the globals across the objects, the entry and the exports. */
Entry *table_slot(Table *t, const char *name); /* the entry of name, or the empty slot for it */
void names_collect(Link *l);

/* layout.c: the layout order, each object's section bases and the merged .text and .data. A
 * merged section larger than 32 bits can address is an error. */
void layout_build(Link *l);

/* symtab.c: the output .symtab and .strtab, and the imports. */
void symtab_build(Link *l);

/* reloc.c: the merged relocations, section-relative unless they name an import. */
void reloc_build(Link *l);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
