/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fs.h"

#include <string.h>

/* FileRename (spec/disk/fat-v2.md#rename). Every check comes first, in the spec's order. Then
 * the new entry is added, which may grow its directory and takes the stamp, the old entry is
 * marked deleted, and a moved directory's .. is pointed at its new parent last. A rename onto
 * the entry's own slot, which changes only the case, rewrites the entry in place instead. */

/* Whether path lies strictly inside dir: it begins with all of dir's names and has more. */
static bool lies_inside(const KPath *path, const KPath *dir)
{
    uint32_t i;

    if (path->count <= dir->count) {
        return false;
    }
    for (i = 0; i < dir->count; i++) {
        if (!entry_name_equal(path->names[i], dir->names[i])) {
            return false;
        }
    }
    return true;
}

/* A directory being moved must have a valid chain and must not move into itself. */
static int32_t check_directory(const DirEntry *entry, const KPath *source, const KPath *destination)
{
    uint32_t length;

    if (fat_chain_length(entry->cluster, &length) != 0) {
        return KERR_CORRUPT;
    }
    return lies_inside(destination, source) ? KERR_INVALID : 0;
}

/* Whether every entry below the directory dir fits the path limits once dir's own path leaves
 * names_left more names and bytes_left more bytes: 0, or -4 for the first entry that does not.
 * The walk never goes deeper than names_left, so a looping chain of directories still ends. */
static int32_t subtree_fits(uint32_t dir, uint32_t names_left, uint32_t bytes_left)
{
    DirEntry entry;
    uint8_t first;
    uint32_t index;
    uint32_t length;
    int32_t result = fat_chain_length(dir, &length) == 0 ? 0 : KERR_CORRUPT;

    for (index = 0; result == 0; index++) {
        uint32_t bytes;

        result = dir_read_slot(dir, index, &entry, &first);
        if (result <= 0 || first == ENTRY_END) {
            return result < 0 ? result : 0;
        }
        result = 0;
        if (first == ENTRY_DELETED || path_is_dot(entry.name)) {
            continue;
        }
        bytes = 1 + path_name_length(entry.name);
        if (names_left == 0 || bytes > bytes_left) {
            return KERR_INVALID;
        }
        if (entry.is_dir) {
            result = subtree_fits(entry.cluster, names_left - 1, bytes_left - bytes);
        }
    }
    return result;
}

static bool same_slot(const DirSlot *a, const DirSlot *b)
{
    return a->sector == b->sector && a->index == b->index;
}

/* A case-only rename: the entry gets the new name and a stamp in its own slot. */
static int32_t rename_in_place(const Target *from, const Target *to)
{
    DirEntry entry = from->entry;
    int32_t result = fs_room(to->parent, false, 0);

    memcpy(entry.name, to->name, NAME_BYTES);
    return result == 0 ? dir_store(&from->slot, &entry) : result;
}

static int32_t move(const Target *from, const Target *to)
{
    DirEntry entry = from->entry;
    int32_t result;

    memcpy(entry.name, to->name, NAME_BYTES);
    result = dir_add(to->parent, &entry);
    if (result == 0) {
        result = dir_delete(&from->slot);
    }
    if (result == 0 && entry.is_dir) {
        result = dir_set_parent(entry.cluster, to->parent);
    }
    return result;
}

static int32_t rename_entry(KPath *source, KPath *destination)
{
    Target from;
    Target to;
    int32_t result = source->count == 0 || !destination->creatable ? KERR_INVALID : 0;

    if (result == 0) {
        result = fs_find(source, &from);
    }
    if (result == 0 && !from.exists) {
        result = KERR_NOT_FOUND;
    }
    if (result == 0 && from.entry.is_dir) {
        result = check_directory(&from.entry, source, destination);
    }
    if (result == 0) {
        result = fs_find(destination, &to);
    }
    if (result == 0 && to.exists) {
        return same_slot(&from.slot, &to.slot) ? rename_in_place(&from, &to) : KERR_EXISTS;
    }
    if (result == 0 && from.entry.is_dir) {
        result = subtree_fits(from.entry.cluster, PATH_DEPTH - destination->count,
                              PATH_BYTES - path_length(destination));
    }
    if (result == 0) {
        result = fs_room(to.parent, true, 0);
    }
    return result == 0 ? move(&from, &to) : result;
}

/* Both paths are resolved against the caller's directory with the lock held. */
int32_t FileRename(const char *from, const char *to)
{
    KPath source;
    KPath destination;
    int32_t result = to == NULL ? KERR_INVALID : fs_begin(from, &source);

    if (result != 0) {
        return result;
    }
    result = path_parse(sched_current()->cwd, to, &destination);
    return fs_end(result == 0 ? rename_entry(&source, &destination) : result);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
