/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fs.h"

#include <string.h>

/* The directory calls (spec/abi/kernel-v1.md#files-and-directories) and each task's current
 * directory, which lives in its control block as a canonical absolute path. A new task starts
 * in its parent's directory (task.c). */

/* mkdir: one zero-filled cluster with . and .. is taken first, then the entry is added, which
 * may grow the parent, and takes the stamp. */
int32_t fs_make_directory(KPath *path)
{
    Target target;
    DirEntry entry;
    int32_t result = path->creatable ? fs_find(path, &target) : KERR_INVALID;
    if (result == 0 && target.exists) {
        result = KERR_EXISTS;
    }
    if (result == 0) {
        result = fs_room(target.parent, true, 1);
    }
    if (result == 0) {
        result = fat_allocate(1, &entry.cluster);
    }
    if (result == 0) {
        result = dir_create(entry.cluster, target.parent);
    }
    if (result == 0) {
        memcpy(entry.name, target.name, NAME_BYTES);
        entry.is_dir = true;
        entry.size = 0;
        result = dir_add(target.parent, &entry);
    }
    return result;
}

int32_t DirMake(const char *path)
{
    KPath resolved;
    int32_t result = fs_begin(path, &resolved);

    return result == 0 ? fs_end(fs_make_directory(&resolved)) : result;
}

/* Writes the directory's entries but . and .., one line each with the name as stored and a / for
 * a directory, and a NUL, and returns their count. */
int32_t DirList(const char *path, uint8_t *buf, uint32_t max)
{
    KPath resolved;
    uint32_t dir;
    int32_t result = buf == NULL ? KERR_INVALID : fs_check_buffer(buf, max);

    if (result == 0) {
        result = fs_begin(path, &resolved);
    }
    if (result != 0) {
        return result;
    }
    result = dir_open(&resolved, resolved.count, &dir);
    return fs_end(result == 0 ? dir_list(dir, buf, max) : result);
}

int32_t DirChange(const char *path)
{
    KPath resolved;
    uint32_t dir;
    int32_t result = fs_begin(path, &resolved);

    if (result != 0) {
        return result;
    }
    result = dir_open(&resolved, resolved.count, &dir);
    if (result == 0) {
        path_format(&resolved, sched_current()->cwd);
    }
    return fs_end(result);
}

const char *DirCurrent(void)
{
    return sched_current()->cwd;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
