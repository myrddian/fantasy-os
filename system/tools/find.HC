/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "tree.HC"
#include "match.HC"

#define FIND_USAGE "find [-d|-f] [-l] ROOT [GLOB]"
#define FIND_DIR 1u
#define FIND_FILE 2u
#define FIND_LONG 4u

class FindQuery {
    const U8 *glob;
    U32 flags;
};

// Match one FAT name. On a mismatch, try letting the most recent * take one more byte.
static Bool FindName(const U8 *name, const U8 *glob)
{
    const U8 *after_star = NULL;
    const U8 *star_end = NULL;
    while (*name != 0) {
        if (*glob == '*') {
            after_star = ++glob;
            star_end = name;
        } else if (*glob == '?' || MatchFold(*glob, true) == MatchFold(*name, true)) {
            glob++;
            name++;
        } else if (after_star != NULL) {
            glob = after_star;
            name = ++star_end;
        } else {
            return false;
        }
    }
    while (*glob == '*') {
        glob++;
    }
    return *glob == 0;
}

static Bool FindVisit(const U8 *path, Bool is_dir, U0 *context)
{
    class FindQuery *query = context;
    U32 skip = is_dir ? FIND_FILE : FIND_DIR;
    if ((query->flags & skip) != 0 || !FindName(ToolBase(path), query->glob)) {
        return true;
    }
    if ((query->flags & FIND_LONG) == 0) {
        "%s\n", path;
        return true;
    }
    KFileStat stat;
    I32 status = FileStat(path, &stat);
    if (status < 0) {
        ToolFail("read", path, status);
        return false;
    }
    "%c %10u %10u %s\n", stat.is_dir ? 'd' : '-', stat.size, stat.stamp, path;
    return true;
}

I32 main(I32 argc, U8 **argv)
{
    class FindQuery query;
    I32 first = ToolOptions(argc, argv, "dfl", &query.flags);
    if (first < 0 || argc - first < 1 || argc - first > 2 ||
        (query.flags & (FIND_DIR | FIND_FILE)) == (FIND_DIR | FIND_FILE)) {
        return ToolUsage(FIND_USAGE);
    }
    ToolTrim(argv[first]);
    query.glob = "*";
    if (argc - first == 2) {
        query.glob = argv[first + 1];
    }
    return TreeWalk(argv[first], &FindVisit, &query) ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
