/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// fsck's walk of the directory tree: the root's fixed sectors, then each subdirectory's chain,
// depth first and in slot order, the path of the entry being checked in fsck_path. Each level
// holds its sector and its names on the heap, so a deep tree costs the stack only a few words a
// level, and a path stops at 255 bytes, which bounds the depth.
#ifndef FSCK_WALK_HC
#define FSCK_WALK_HC

#define FSCK_ENTRY 64
#define FSCK_ENTRIES_PER_SECTOR 8 // FSCK_SECTOR / FSCK_ENTRY
#define FSCK_NAME 40
#define FSCK_ATTR 40
#define FSCK_STAMP 44
#define FSCK_FIRST 48
#define FSCK_SIZE 52
#define FSCK_DIRECTORY 0x01
#define FSCK_END_ENTRY 0x00
#define FSCK_DELETED 0xE5
#define FSCK_NAMES_FIRST 16

// The live names of one directory so far, FSCK_NAME bytes each, for the duplicate check.
class FsckNames {
    U8 *names;
    U32 count;
    U32 cap;
};

static U0 FsckDir(Bool root, U32 first);

// The bytes of a name before its padding.
static U32 FsckNameLength(const U8 *name)
{
    U32 length = 0;

    while (length < FSCK_NAME && name[length] != 0) {
        length++;
    }
    return length;
}

static Bool FsckIsDot(const U8 *name, U32 dots)
{
    U32 i;

    for (i = 0; i < dots; i++) {
        if (name[i] != '.') {
            return false;
        }
    }
    return FsckNameLength(name) == dots;
}

// A name's bytes are in 20-7E and not /, its padding is all 00, and it is not . or ..
static Bool FsckNameValid(const U8 *name)
{
    U32 length = FsckNameLength(name);
    U32 i;

    for (i = 0; i < FSCK_NAME; i++) {
        U8 c = name[i];

        if (i < length ? (c < 0x20 || c > 0x7E || c == '/') : c != 0) {
            return false;
        }
    }
    return !FsckIsDot(name, 1) && !FsckIsDot(name, 2);
}

static U8 FsckFold(U8 c)
{
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

// Whether two names are equal under case folding: a-z as A-Z, and nothing else.
static Bool FsckNameEqual(const U8 *a, const U8 *b)
{
    U32 length = FsckNameLength(a);
    U32 i;

    if (FsckNameLength(b) != length) {
        return false;
    }
    for (i = 0; i < length; i++) {
        if (FsckFold(a[i]) != FsckFold(b[i])) {
            return false;
        }
    }
    return true;
}

// Whether name equals one already seen in its directory, which it then joins.
static Bool FsckSeen(class FsckNames *seen, const U8 *name)
{
    Bool found = false;
    U32 i;

    for (i = 0; i < seen->count && !found; i++) {
        found = FsckNameEqual(seen->names + FSCK_NAME * i, name);
    }
    if (seen->count == seen->cap) {
        U8 *grown = FsckAlloc(2 * seen->cap * FSCK_NAME);

        memcpy(grown, seen->names, seen->count * FSCK_NAME);
        free(seen->names);
        seen->names = grown;
        seen->cap *= 2;
    }
    memcpy(seen->names + FSCK_NAME * seen->count++, name, FSCK_NAME);
    return found;
}

// Appends /name to fsck_path, a byte outside 20-7E shown as ?. Returns false when it does not fit.
static Bool FsckPush(const U8 *name)
{
    U32 at = strlen(fsck_path);
    U32 length = FsckNameLength(name);
    U32 i;

    if (at > 1) {
        fsck_path[at++] = '/';
    }
    if (at + length >= TOOL_PATH_MAX) {
        return false;
    }
    for (i = 0; i < length; i++) {
        fsck_path[at + i] = name[i] >= 0x20 && name[i] <= 0x7E ? name[i] : '?';
    }
    fsck_path[at + length] = 0;
    return true;
}

// A file's chain must hold exactly the clusters its size needs, and an empty file has none.
static U0 FsckFile(U32 first, U32 size)
{
    U32 need = size / FSCK_SECTOR + (size % FSCK_SECTOR != 0);
    I32 length = 0;

    if (first != 0) {
        length = FsckChain(first);
    }
    if (length >= 0 && length != need) {
        FsckProblem("size mismatch");
    }
}

// Checks the live entry raw of a directory, and below it when it is a directory.
static U0 FsckEntry(const U8 *raw, class FsckNames *seen)
{
    U32 at = strlen(fsck_path);

    if (!FsckPush(raw)) {
        fsck_path[at] = 0;
        FsckProblem("path too long");
        return;
    }
    if (!FsckNameValid(raw)) {
        FsckProblem("bad name");
    }
    if (FsckSeen(seen, raw)) {
        FsckProblem("duplicate name");
    }
    if (FsckWord(raw + FSCK_STAMP) > fsck_counter) {
        FsckProblem("stamp ahead");
    }
    if ((raw[FSCK_ATTR] & FSCK_DIRECTORY) != 0) {
        FsckDir(false, FsckWord(raw + FSCK_FIRST));
    } else {
        FsckFile(FsckWord(raw + FSCK_FIRST), FsckWord(raw + FSCK_SIZE));
    }
    fsck_path[at] = 0;
}

// Checks the entries of one directory sector. A subdirectory's first sector starts with . and ..,
// which are skipped. Returns false at the entry that ends the directory.
static Bool FsckEntries(const U8 *sector, Bool dots, class FsckNames *seen)
{
    U32 i;

    for (i = 0; i < FSCK_ENTRIES_PER_SECTOR; i++) {
        const U8 *raw = sector + FSCK_ENTRY * i;

        if (raw[0] == FSCK_END_ENTRY) {
            return false;
        }
        if (raw[0] != FSCK_DELETED && !(dots && i < 2 && FsckIsDot(raw, i + 1))) {
            FsckEntry(raw, seen);
        }
    }
    return true;
}

// Checks the directory at fsck_path: the root's fixed sectors, or the subdirectory whose chain
// starts at first, which it marks first. A subdirectory's chain has at least one cluster, so a
// first cluster of 0 is a bad chain.
static U0 FsckDir(Bool root, U32 first)
{
    class FsckNames seen;
    U8 *sector;
    I32 count = FSCK_ROOT_SECTORS;
    U32 cluster = first;
    I32 i;

    if (!root) {
        count = FsckChain(first);
    }
    if (count < 0) {
        return;
    }
    sector = FsckAlloc(FSCK_SECTOR);
    seen.names = FsckAlloc(FSCK_NAMES_FIRST * FSCK_NAME);
    seen.count = 0;
    seen.cap = FSCK_NAMES_FIRST;
    for (i = 0; i < count; i++) {
        FsckRead(root ? fsck_root_start + i : cluster, sector);
        if (!FsckEntries(sector, !root && i == 0, &seen)) {
            break;
        }
        cluster = root ? 0 : fsck_table[cluster];
    }
    free(seen.names);
    free(sector);
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
