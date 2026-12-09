/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// ls [-1Clt] [PATH...]: lists directories, the current one by default. Directories come first,
// then files, each in name order or, with -t, newest stamp first. On the console the names go in
// columns that fill down, a / after a directory's; into a pipe or a file they go one per line.
// -C forces columns and -1 one per line, and -1 wins. With -l each entry is one line: d or -, the
// size in bytes, K or M, the change stamp (a counter, not a time) and the name. PATHs that name
// files are listed first, together, as given; with more than one PATH each directory's listing
// follows a PATH: line, and a blank line comes between listings.
#include "tool.HC"
#include "path.HC"
#include "ls_size.HC"
#include "ls_entries.HC"
#include "ls_columns.HC"

#define LS_USAGE "ls [-1Clt] [PATH...]"
#define LS_ONE 1u
#define LS_COLUMNS 2u
#define LS_LONG 4u
#define LS_TIME 8u

// How the listings are laid out, and whether one has been printed.
class LsMode {
    Bool long_form;
    Bool by_stamp;
    Bool columns;
    I32 width;
    Bool header;
    Bool printed;
};

// Prints the sorted entries in the layout of the mode.
static U0 LsShow(class LsMode *mode, class LsEntry *e, I32 n)
{
    LsSort(e, n, mode->by_stamp);
    if (mode->long_form) {
        LsLong(e, n);
    } else if (mode->columns) {
        LsColumns(e, n, mode->width);
    } else {
        LsLines(e, n);
    }
}

// Lists the directory at path, after a PATH: line and a blank line between listings.
static Bool ListDir(const U8 *path, class LsMode *mode)
{
    U8 *list;
    class LsEntry *e;
    Bool failed = false;
    I32 n = ToolList(path, &list);

    if (n < 0) {
        ToolFail("list", path, n);
        return false;
    }
    n = LsGather(path, list, &e, mode->long_form || mode->by_stamp, &failed);
    if (n < 0) {
        ToolFail("list", path, n);
        free(list);
        return false;
    }
    if (mode->printed && mode->header) {
        "\n";
    }
    if (mode->header) {
        "%s:\n", path;
    }
    mode->printed = true;
    LsShow(mode, e, n);
    free(e);
    free(list);
    return !failed;
}

// Prints the operands that are files, together, and sets kinds[i] to true when argv[first + i] is
// a directory. An operand that cannot be read is reported. Returns false if there was one.
static Bool ListFiles(I32 first, I32 argc, U8 **argv, Bool *kinds, class LsMode *mode)
{
    class LsEntry *e = malloc((argc - first + 1) * sizeof(class LsEntry));
    Bool ok = true;
    I32 n = 0;
    I32 i;

    if (e == NULL) {
        ToolFail("list", argv[first], KERR_NO_SPACE);
        return false;
    }
    for (i = first; i < argc; i++) {
        KFileStat stat;
        I32 result = FileStat(argv[i], &stat);

        kinds[i - first] = result == 0 && stat.is_dir;
        if (result < 0) {
            ToolFail("list", argv[i], result);
            ok = false;
        } else if (!stat.is_dir) {
            e[n].name = argv[i];
            e[n].is_dir = false;
            e[n].size = stat.size;
            e[n].stamp = stat.stamp;
            n++;
        }
    }
    if (n > 0) {
        mode->printed = true;
        LsShow(mode, e, n);
    }
    free(e);
    return ok;
}

// Lists the file operands, then each directory operand in order. Returns false if any failed.
static Bool ListOperands(I32 first, I32 argc, U8 **argv, class LsMode *mode)
{
    Bool *kinds = malloc(argc - first);
    Bool ok;
    I32 i;

    if (kinds == NULL) {
        ToolFail("list", argv[first], KERR_NO_SPACE);
        return false;
    }
    mode->header = argc - first > 1;
    memset(kinds, 0, argc - first);
    ok = ListFiles(first, argc, argv, kinds, mode);
    for (i = first; i < argc; i++) {
        if (kinds[i - first]) {
            ok = ListDir(argv[i], mode) && ok;
        }
    }
    free(kinds);
    return ok;
}

I32 main(I32 argc, U8 **argv)
{
    U32 flags;
    I32 first = ToolOptions(argc, argv, "1Clt", &flags);
    class LsMode mode;

    if (first < 0) {
        return ToolUsage(LS_USAGE);
    }
    mode.long_form = (flags & LS_LONG) != 0;
    mode.by_stamp = (flags & LS_TIME) != 0;
    mode.columns = (flags & LS_ONE) == 0 && ((flags & LS_COLUMNS) != 0 || !PipeOutputAttached());
    mode.width = 80;
    mode.header = false;
    mode.printed = false;
    ConSize(&mode.width, NULL);
    if (first == argc) {
        return ListDir(DirCurrent(), &mode) ? 0 : 1;
    }
    ToolTrimAll(argc, argv, first);
    return ListOperands(first, argc, argv, &mode) ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
