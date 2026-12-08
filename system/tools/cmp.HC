/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "path.HC"

#define CMP_USAGE "cmp [-s] LEFT RIGHT"
#define CMP_SILENT 1u
#define CMP_BLOCK 8192u

class CmpFile {
    const U8 *path;
    KFileStat stat;
};

class CmpDifference {
    U32 offset;
    U8 left;
    U8 right;
};

static U8 left_bytes[CMP_BLOCK];
static U8 right_bytes[CMP_BLOCK];

static Bool CmpStat(const U8 *path, KFileStat *stat)
{
    I32 result = FileStat(path, stat);
    if (result == 0 && !stat->is_dir) {
        return true;
    }
    ToolFail("read", path, result == 0 ? KERR_INVALID : result);
    return false;
}

static Bool CmpRead(class CmpFile *file, U8 *bytes, U32 count, U32 offset)
{
    I32 size = FileReadAt(file->path, bytes, count, offset);
    if (size == file->stat.size) {
        return true;
    }
    ToolFail("read", file->path, size < 0 ? size : KERR_BUSY);
    return false;
}

static Bool CmpUnchanged(class CmpFile *file)
{
    KFileStat stat;
    if (!CmpStat(file->path, &stat)) {
        return false;
    }
    if (stat.stamp == file->stat.stamp && stat.size == file->stat.size) {
        return true;
    }
    ToolFail("read", file->path, KERR_BUSY);
    return false;
}

// 0 for an equal prefix, 1 for a mismatch and 2 on a read error.
static I32 CmpBytes(class CmpFile *left, class CmpFile *right, U32 length, class CmpDifference *difference)
{
    U32 offset = 0;
    while (offset < length) {
        U32 count = length - offset;
        if (count > CMP_BLOCK) {
            count = CMP_BLOCK;
        }
        if (!CmpRead(left, left_bytes, count, offset) || !CmpRead(right, right_bytes, count, offset)) {
            return 2;
        }
        if (memcmp(left_bytes, right_bytes, count) != 0) {
            U32 i = 0;
            while (left_bytes[i] == right_bytes[i]) {
                i++;
            }
            difference->offset = offset + i;
            difference->left = left_bytes[i];
            difference->right = right_bytes[i];
            return 1;
        }
        offset += count;
    }
    return 0;
}

static I32 CmpFiles(class CmpFile *left, class CmpFile *right, Bool silent)
{
    Bool left_shorter = left->stat.size < right->stat.size;
    U32 length = left_shorter ? left->stat.size : right->stat.size;
    class CmpDifference difference;
    I32 result = CmpBytes(left, right, length, &difference);
    if (result == 2 || !CmpUnchanged(left) || !CmpUnchanged(right)) {
        return 2;
    }
    if (result == 1) {
        if (!silent) {
            "cmp: byte %u differs (%02x != %02x)\n", difference.offset + 1,
                (U32)difference.left, (U32)difference.right;
        }
        return 1;
    }
    if (left->stat.size != right->stat.size) {
        if (!silent) {
            "cmp: EOF on '%s' after %u bytes\n", left_shorter ? left->path : right->path, length;
        }
        return 1;
    }
    return 0;
}

I32 main(I32 argc, U8 **argv)
{
    U32 flags;
    I32 first = ToolOptions(argc, argv, "s", &flags);
    if (first < 0 || argc - first != 2) {
        ToolUsage(CMP_USAGE);
        return 2;
    }
    ToolTrimAll(argc, argv, first);
    class CmpFile left, right;
    left.path = argv[first];
    right.path = argv[first + 1];
    if (!CmpStat(left.path, &left.stat) || !CmpStat(right.path, &right.stat)) {
        return 2;
    }
    return CmpFiles(&left, &right, (flags & CMP_SILENT) != 0);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
