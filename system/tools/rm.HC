/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// rm [-r] PATH...: removes files and empty directories with FileDelete. With -r a directory's
// contents go first, depth first. It goes on past a PATH that fails and exits 1 at the end if any
// did. It refuses the root and a PATH whose last name is . or .., which name a directory above
// or the one being worked in.
#include "tool.HC"
#include "path.HC"

#define RM_USAGE "rm [-r] PATH..."
#define RM_RECURSIVE 1u

static Bool RemoveTree(const U8 *path);

// Whether path is a directory that holds an entry.
static Bool HasEntries(const U8 *path)
{
    U8 *list;
    I32 count;

    if (!ToolIsDir(path)) {
        return false;
    }
    count = ToolList(path, &list);
    if (count < 0) {
        return false;
    }
    free(list);
    return count > 0;
}

static Bool Delete(const U8 *path)
{
    I32 result = FileDelete(path);

    if (result == 0) {
        return true;
    }
    if (result == KERR_INVALID && HasEntries(path)) {
        ToolFailText("remove", path, "directory not empty");
        return false;
    }
    ToolFail("remove", path, result);
    return false;
}

// Removes every entry of the directory at path, stopping at the first that fails.
static Bool RemoveContents(const U8 *path)
{
    U8 *list;
    U8 *cursor;
    U8 *name;
    Bool is_dir;
    Bool ok = true;
    I32 count = ToolList(path, &list);

    if (count < 0) {
        ToolFail("list", path, count);
        return false;
    }
    cursor = list;
    while (ok && (name = ToolEntry(&cursor, &is_dir)) != NULL) {
        U8 full[TOOL_PATH_MAX];

        if (!ToolJoin(path, name, full, sizeof(full))) {
            ToolFail("remove", name, KERR_INVALID);
            ok = false;
        } else if (is_dir) {
            ok = RemoveTree(full);
        } else {
            ok = Delete(full);
        }
    }
    free(list);
    return ok;
}

static Bool RemoveTree(const U8 *path)
{
    return RemoveContents(path) && Delete(path);
}

static Bool Refused(const U8 *path)
{
    const U8 *base = ToolBase(path);
    U8 canon[TOOL_PATH_MAX];

    if (strcmp(base, ".") == 0 || strcmp(base, "..") == 0) {
        return true;
    }
    return ToolCanon(path, canon) && strcmp(canon, "/") == 0;
}

static Bool Remove(const U8 *path, Bool recursive)
{
    if (Refused(path)) {
        ToolFail("remove", path, KERR_INVALID);
        return false;
    }
    if (recursive && ToolIsDir(path)) {
        return RemoveTree(path);
    }
    return Delete(path);
}

I32 main(I32 argc, U8 **argv)
{
    U32 flags;
    I32 first = ToolOptions(argc, argv, "r", &flags);
    Bool ok = true;
    I32 i;

    if (first < 0 || first == argc) {
        return ToolUsage(RM_USAGE);
    }
    ToolTrimAll(argc, argv, first);
    for (i = first; i < argc; i++) {
        ok = Remove(argv[i], (flags & RM_RECURSIVE) != 0) && ok;
    }
    return ok ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
