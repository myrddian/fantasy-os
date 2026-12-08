/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// ls [-l] [PATH...]: lists directories, the current one by default. Without -l it prints the
// names as DirList writes them, a / after a directory's. With -l each entry is one line: d or -,
// the size and the change stamp, each right-aligned in 10 columns, and the name. A PATH that names
// a file lists that file alone, and with more than one PATH each directory's listing follows a
// PATH: line.
#include "tool.HC"
#include "path.HC"

#define LS_USAGE "ls [-l] [PATH...]"
#define LS_LONG 1u

static U0 ShowLong(KFileStat *stat, const U8 *name)
{
    "%c %10u %10u %s\n", stat->is_dir ? 'd' : '-', stat->size, stat->stamp, name;
}

// One -l line for each entry of the directory at path.
static Bool ListLong(const U8 *path, U8 *list)
{
    U8 *cursor = list;
    U8 *name;
    Bool is_dir;
    Bool ok = true;

    while ((name = ToolEntry(&cursor, &is_dir)) != NULL) {
        U8 full[TOOL_PATH_MAX];
        KFileStat stat;
        I32 result = KERR_INVALID;

        if (ToolJoin(path, name, full, sizeof(full))) {
            result = FileStat(full, &stat);
        } else {
            strcpy(full, name); // the full path does not fit, so the error names the entry
        }
        if (result < 0) {
            ToolFail("list", full, result);
            ok = false;
        } else {
            ShowLong(&stat, name);
        }
    }
    return ok;
}

static Bool ListPath(const U8 *path, Bool long_form, Bool header)
{
    KFileStat stat;
    I32 result = FileStat(path, &stat);
    U8 *list;
    Bool ok = true;

    if (result == 0 && !stat.is_dir) {
        if (long_form) {
            ShowLong(&stat, path);
        } else {
            "%s\n", path;
        }
        return true;
    }
    if (result == 0) {
        result = ToolList(path, &list);
    }
    if (result < 0) {
        ToolFail("list", path, result);
        return false;
    }
    if (header) {
        "%s:\n", path;
    }
    if (long_form) {
        ok = ListLong(path, list);
    } else {
        "%s", list;
    }
    free(list);
    return ok;
}

I32 main(I32 argc, U8 **argv)
{
    U32 flags;
    I32 first = ToolOptions(argc, argv, "l", &flags);
    Bool long_form = (flags & LS_LONG) != 0;
    Bool ok = true;
    I32 i;

    if (first < 0) {
        return ToolUsage(LS_USAGE);
    }
    if (first == argc) {
        return ListPath(DirCurrent(), long_form, false) ? 0 : 1;
    }
    ToolTrimAll(argc, argv, first);
    for (i = first; i < argc; i++) {
        ok = ListPath(argv[i], long_form, argc - first > 1) && ok;
    }
    return ok ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
