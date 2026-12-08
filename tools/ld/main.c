/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ld.h"

#include "sys.h"

#include <stdlib.h>
#include <string.h>

/*
 * ld [--libc FILE | --nostdlib | --library] [--export NAME]... -o OUT OBJ...
 * (spec/abi/elf-v1.md#merged-objects). Reads and checks every object and the C library, resolves
 * the globals across them, lays out the merged sections, builds the symbol table and the
 * relocations and writes one program object, or with --library one library object. Any error
 * writes nothing and exits with status 1.
 */

static const char usage[] = "usage: ld [--libc FILE | --nostdlib | --library] [--export NAME]... "
                            "-o OUT OBJ...\n";

/* The C library that a program links when no option names one (spec/abi/elf-v1.md#the-c-library):
 * the system disk's on CONS-32, and none on the host, where a link must name it or opt out. */
#ifdef __CONS32__
#define DEFAULT_LIBC "/SYS/LIB/LIBC.O"
#else
#define DEFAULT_LIBC NULL
#endif

typedef struct Args {
    const char *out;
    const char *libc; /* --libc FILE */
    int nostdlib;
} Args;

/* Fills l's paths, exports and mode and a from the arguments. Returns 0 on a usage error. */
static int parse_args(Link *l, int argc, char **argv, Args *a)
{
    int i;

    l->objs = ld_alloc((size_t)argc + 1u, sizeof *l->objs); /* the inputs and the C library */
    l->exports = ld_alloc((size_t)argc, sizeof *l->exports);
    for (i = 1; i < argc; i++) {
        int has_value = i + 1 < argc;

        if (strcmp(argv[i], "-o") == 0 && has_value && a->out == NULL) {
            i++;
            a->out = argv[i];
        } else if (strcmp(argv[i], "--export") == 0 && has_value) {
            i++;
            l->exports[l->export_count] = argv[i];
            l->export_count++;
        } else if (strcmp(argv[i], "--libc") == 0 && has_value && a->libc == NULL) {
            i++;
            a->libc = argv[i];
        } else if (strcmp(argv[i], "--nostdlib") == 0) {
            a->nostdlib = 1;
        } else if (strcmp(argv[i], "--library") == 0) {
            l->library = 1;
        } else if (argv[i][0] == '-') {
            return 0;
        } else {
            l->objs[l->count].path = argv[i];
            l->count++;
        }
    }
    if (a->libc != NULL && (a->nostdlib || l->library)) {
        return 0;
    }
    return a->out != NULL && l->count > 0;
}

/* Adds the C library as the last object, unless the link is --nostdlib or --library. Returns 0
 * when there is none to add. */
static int add_libc(Link *l, const Args *a)
{
    const char *libc = a->libc;

    if (a->nostdlib || l->library) {
        return 1;
    }
    if (libc == NULL) {
        libc = DEFAULT_LIBC;
    }
    if (libc == NULL) {
        ld_error(l, "no C library; pass --libc FILE or --nostdlib", NULL);
        return 0;
    }
    l->libc_object = l->count;
    l->objs[l->count].path = libc;
    l->count++;
    return 1;
}

static int write_output(Link *l, const char *out)
{
    Buffer file;
    int failed;

    buf_init(&file);
    elf_write_file(l->sec, l->bss_size, l->first_global, &file);
    failed = sys_write_file(out, file.data, file.len);
    buf_free(&file);
    if (failed) {
        ld_error(l, "cannot write ", out, NULL);
    }
    return !failed;
}

/* Every step runs only when the ones before it found no error, so that nothing is written. */
static int link_objects(Link *l, const char *out)
{
    int i;

    for (i = 0; i < l->count; i++) {
        const char *path = l->objs[i].path;

        object_load(l, &l->objs[i], path);
    }
    if (l->errors == 0) {
        names_collect(l);
    }
    if (l->errors == 0) {
        layout_build(l);
    }
    if (l->errors != 0) {
        return 0;
    }
    symtab_build(l);
    reloc_build(l);
    return write_output(l, out);
}

static void link_free(Link *l)
{
    int i;
    int k;

    for (i = 0; i < l->count; i++) {
        object_free(&l->objs[i]);
    }
    for (k = 0; k < SEC_COUNT; k++) {
        buf_free(&l->sec[k]);
    }
    free(l->objs);
    free(l->exports);
    free(l->order);
    free(l->names.slots);
}

int main(int argc, char **argv)
{
    static Link l;
    Args args = { NULL, NULL, 0 };
    int ok;
    int k;

    buf_tool_name = "ld";
    memset(&l, 0, sizeof l);
    l.libc_object = -1;
    for (k = 0; k < SEC_COUNT; k++) {
        buf_init(&l.sec[k]);
    }
    if (argc < 2 || !parse_args(&l, argc, argv, &args)) {
        sys_diag(usage);
        link_free(&l);
        return 1;
    }
    ok = add_libc(&l, &args) && link_objects(&l, args.out);
    link_free(&l);
    return ok ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
