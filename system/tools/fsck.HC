/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// fsck: checks the mounted disk and changes nothing (spec/disk/fat-v3.md). It reads the boot
// block, checks its layout against the medium (fsck_geometry.HC), then reads the allocation table
// and the directory tree with DiskRead, and marks in a bitmap of one bit for each of the disk's
// sectors each cluster that a chain from the root reaches. It prints one line for each
// problem, then fsck: N problems, and exits 0 when N is 0 and 1 otherwise. fsck_walk.HC walks the
// directories; the problems are:
//   /: bad boot block     a boot block that is not FAT v3's, or bad boot block: FIELD for a layout
//                         the medium cannot hold, after which nothing else is checked
//   PATH: bad chain       a chain that leaves the data clusters, or loops
//   PATH: size mismatch   a file whose chain is not the clusters its size needs
//   PATH: cross-linked    a chain that reaches a cluster an earlier chain reached
//   PATH: stamp ahead     a stamp above the disk's change counter
//   PATH: duplicate name  a name equal, under case folding, to an earlier one in its directory
//   PATH: bad name        a name with a byte outside 20-7E or a /, or that is . or ..
//   DIR: path too long    an entry of DIR whose path does not fit 255 bytes, not checked further
//   lost cluster N        a used cluster that no chain reaches, and lost clusters N-M for a run
// A failed DiskRead ends the check with an error line and exit 1.
#include "tool.HC"

#define FSCK_USAGE "fsck"
#define FSCK_SECTOR 512
#define FSCK_TABLE_PER_SECTOR 256 // FSCK_SECTOR / 2
#define FSCK_END 0xFFFF
#define FSCK_FREE 0
#define FSCK_MAGIC 0x46323343 // "C32F" as a little-endian word
#define FSCK_VERSION 3
#define FSCK_COUNTER 32 // the boot block's change counter

static U16 *fsck_table;   // an entry for each sector: a cluster is one sector, cluster n sector n
static U32 *fsck_reached; // a bit for each sector, cluster n at word n / 32, bit n % 32
static U8 fsck_path[TOOL_PATH_MAX]; // the entry being checked, a byte outside 20-7E shown as ?
static U32 fsck_counter;
static U32 fsck_problems;

// The little-endian word at bytes.
static U32 FsckWord(const U8 *bytes)
{
    return bytes[0] | bytes[1] << 8 | bytes[2] << 16 | (U32)bytes[3] << 24;
}

#include "fsck_geometry.HC"

// PATH: text, for the entry at fsck_path.
static U0 FsckProblem(U8 *text)
{
    "%s: %s\n", fsck_path, text;
    fsck_problems++;
}

// Reads sector into buf, or ends the check: a disk that cannot be read cannot be checked.
static U0 FsckRead(U32 sector, U8 *buf)
{
    I32 result = DiskRead(sector, buf);

    if (result < 0) {
        ToolFail("read", fsck_path, result);
        exit(1);
    }
}

static U8 *FsckAlloc(U32 size)
{
    U8 *buf = malloc(size);

    if (buf == NULL) {
        ToolFail("check", fsck_path, KERR_NO_SPACE);
        exit(1);
    }
    return buf;
}

static Bool FsckReached(U32 cluster)
{
    return (fsck_reached[cluster >> 5] >> (cluster & 31) & 1) != 0;
}

// Whether cluster is one of the first count clusters of the chain from first, which are valid.
static Bool FsckInChain(U32 first, U32 count, U32 cluster)
{
    U32 i;

    for (i = 0; i < count; i++) {
        if (first == cluster) {
            return true;
        }
        first = fsck_table[first];
    }
    return false;
}

// Marks the chain from first, which the entry at fsck_path owns. Returns its length in clusters,
// or -1 after reporting a bad chain or a cross-link, at which it stops.
static I32 FsckChain(U32 first)
{
    U32 cluster = first;
    I32 count = 0;

    for (;;) {
        if (cluster < fsck_data_start || cluster >= fsck_data_end) {
            FsckProblem("bad chain");
            return -1;
        }
        if (FsckReached(cluster)) {
            FsckProblem(FsckInChain(first, count, cluster) ? "bad chain" : "cross-linked");
            return -1;
        }
        fsck_reached[cluster >> 5] |= 1u << (cluster & 31); // word cluster / 32, bit cluster % 32
        count++;
        if (fsck_table[cluster] == FSCK_END) {
            return count;
        }
        cluster = fsck_table[cluster];
    }
}

#include "fsck_walk.HC"

// Checks the boot block, takes the layout and the change counter. Returns false for a boot block
// that is not FAT v3's or whose layout the medium cannot hold, after which nothing else is checked.
static Bool FsckBoot()
{
    U8 *boot = FsckAlloc(FSCK_SECTOR);
    U8 *buf = FsckAlloc(FSCK_SECTOR);
    U8 *field = NULL;
    Bool ok;

    FsckRead(0, boot);
    ok = FsckWord(boot) == FSCK_MAGIC && FsckWord(boot + 4) == FSCK_VERSION;
    if (ok) {
        field = FsckTableProblem(boot, buf);
    }
    if (ok && field == NULL) {
        field = FsckRegionProblem(boot);
    }
    fsck_counter = FsckWord(boot + FSCK_COUNTER);
    free(buf);
    free(boot);
    if (!ok) {
        FsckProblem("bad boot block");
    } else if (field != NULL) {
        "%s: bad boot block: %s\n", fsck_path, field;
        fsck_problems++;
    }
    return ok && field == NULL;
}

// Reads the table sectors that hold an entry for each sector into fsck_table, whose entries are
// little-endian as on the disk, and clears the bitmap.
static U0 FsckTable()
{
    U32 used = (fsck_sectors + FSCK_TABLE_PER_SECTOR - 1) / FSCK_TABLE_PER_SECTOR;
    U32 words = (fsck_sectors + 31) / 32;
    U32 s;

    fsck_table = (U16 *)FsckAlloc(used * FSCK_SECTOR);
    fsck_reached = (U32 *)FsckAlloc(4 * words);
    memset(fsck_reached, 0, 4 * words);
    for (s = 0; s < used; s++) {
        FsckRead(fsck_table_start + s, (U8 *)&fsck_table[s * FSCK_TABLE_PER_SECTOR]);
    }
}

// Whether cluster is in use, by the table, but no chain reached it.
static Bool FsckLostAt(U32 cluster)
{
    return cluster < fsck_data_end && fsck_table[cluster] != FSCK_FREE && !FsckReached(cluster);
}

// One line for each run of lost data clusters.
static U0 FsckLost()
{
    U32 cluster = fsck_data_start;

    while (cluster < fsck_data_end) {
        U32 last = cluster;

        if (!FsckLostAt(cluster)) {
            cluster++;
            continue;
        }
        while (FsckLostAt(last + 1)) {
            last++;
        }
        if (last == cluster) {
            "lost cluster %u\n", cluster;
        } else {
            "lost clusters %u-%u\n", cluster, last;
        }
        fsck_problems++;
        cluster = last + 1;
    }
}

I32 main(I32 argc, U8 **argv)
{
    U32 flags;

    if (ToolOptions(argc, argv, "", &flags) != argc) {
        return ToolUsage(FSCK_USAGE);
    }
    strcpy(fsck_path, "/");
    if (FsckBoot()) {
        FsckTable();
        FsckDir(true, 0);
        FsckLost();
    }
    "fsck: %u problems\n", fsck_problems;
    return fsck_problems == 0 ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
