/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_ELFLINK_H
#define CONS32_ELFLINK_H

#include "elf_text.h"

#include <stddef.h>
#include <stdint.h>

/*
 * elflink: the host test linker for the objects of cons32cc -c (spec/abi/elf-v1.md#elflink).
 * It is test tooling, not a product: it proves that the objects relocate before a loader exists.
 */

/* The section list that spec/abi/elf-v1.md pins, by index. */
enum {
    SEC_NULL, SEC_TEXT, SEC_DATA, SEC_BSS, SEC_SYMTAB, SEC_STRTAB, SEC_SHSTRTAB, SEC_REL_TEXT,
    SEC_REL_DATA, SEC_COUNT
};

#define SHN_UNDEF 0u
#define SHN_ABS 0xFFF1u
#define STB_LOCAL 0u
#define STT_FUNC 2u
#define R_CONS32_32 1u
#define R_CONS32_N32 2u

typedef struct Section {
    uint32_t offset; /* in the file */
    uint32_t size;
    uint32_t addr; /* assigned by the layout: .text, .data and .bss only */
} Section;

typedef struct ElfSym {
    const char *name;
    uint32_t value;
    uint32_t shndx;
    unsigned bind;
    unsigned type;
} ElfSym;

typedef struct Object {
    const char *path;
    uint8_t *file;
    size_t file_size;
    Section sec[SEC_COUNT];
    ElfText text;
    ElfSym *syms;
    uint32_t sym_count;
    uint32_t *resolved; /* per symbol: its final address */
} Object;

uint32_t get_u16(const uint8_t *p);
uint32_t get_u32(const uint8_t *p);
void put_u16(uint8_t *p, uint32_t v);
void put_u32(uint8_t *p, uint32_t v);

/* elf_read.c: reads and validates path. Returns 0 after reporting an error on stderr. */
int object_load(Object *o, const char *path);
void object_free(Object *o);

/* stub.c: the code at address 0. */
enum { STUB_MEMSET, STUB_HEAP_INIT, STUB_CONSOLE_INIT, STUB_ENTRY, STUB_TARGETS };
enum { STUB_ABORT, STUB_EXIT, STUB_ABS, STUB_ARGV, STUB_LIBC_INIT, STUB_DEFINED };

typedef struct StubLayout {
    uint32_t bss_start;
    uint32_t bss_end;
    uint32_t heap_start;
    uint32_t target[STUB_TARGETS]; /* the addresses the stub calls */
} StubLayout;

extern const char *const stub_target_names[STUB_TARGETS];
extern const char *const stub_defined_names[STUB_DEFINED];

/* Writes the stub to out (unless NULL), sets the address of each routine it defines and
 * returns its size in bytes. */
uint32_t stub_build(uint8_t *out, const StubLayout *layout, uint32_t defined[STUB_DEFINED]);

/* The link: main.c lays it out and writes it, resolve.c resolves its symbols. */
#define MAX_OBJECTS 64
#define MAX_GLOBALS 4096

typedef struct Global {
    const char *name;
    uint32_t value;
} Global;

typedef struct Link {
    Object objs[MAX_OBJECTS];
    int count;
    Global globals[MAX_GLOBALS];
    int global_count;
    StubLayout stub;
    uint32_t text_end;
    uint32_t image_end;
    int errors;
} Link;

/* Reports "elflink: WHAT 'NAME'" and counts the error. Returns 0. */
int link_error(Link *l, const char *what, const char *name);
/* Sets the stub's entry from the one program object, or reports the objects at fault. */
void find_entry(Link *l);
/* The stub's routines, the layout names, then every object's globals except __cc_entry. */
void collect_globals(Link *l, const uint32_t defined[STUB_DEFINED]);
/* Every symbol's final address and the stub's call targets. Each undefined one must name a
 * global. */
void resolve(Link *l);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
