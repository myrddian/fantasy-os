/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef TREE_HC
#define TREE_HC

#include "path.HC"

// A visitor may report an error and return false. Other entries are still visited.
typedef Bool (*TreeVisit)(const U8 *path, Bool is_dir, U0 *context);

static Bool TreeNode(const U8 *path, Bool is_dir, TreeVisit visit, U0 *context)
{
    Bool ok = visit(path, is_dir, context);
    if (!is_dir) {
        return ok;
    }

    U8 *list;
    I32 count = ToolList(path, &list);
    if (count < 0) {
        ToolFail("list", path, count);
        return false;
    }
    U8 *cursor = list;
    U8 *name;
    Bool child_dir;
    while ((name = ToolEntry(&cursor, &child_dir)) != NULL) {
        U8 child[TOOL_PATH_MAX];
        if (!ToolJoin(path, name, child, sizeof(child))) {
            ToolFail("list", name, KERR_INVALID);
            ok = false;
        } else if (!TreeNode(child, child_dir, visit, context)) {
            ok = false;
        }
    }
    free(list);
    return ok;
}

static Bool TreeWalk(const U8 *root, TreeVisit visit, U0 *context)
{
    KFileStat stat;
    I32 status = FileStat(root, &stat);
    U8 path[TOOL_PATH_MAX];
    if (status < 0) {
        ToolFail("read", root, status);
        return false;
    }
    if (!ToolCanon(root, path)) {
        ToolFail("read", root, KERR_INVALID);
        return false;
    }
    return TreeNode(path, stat.is_dir, visit, context);
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
