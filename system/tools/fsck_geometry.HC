/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// fsck's view of the disk's layout (spec/disk/fat-v3.md#boot-block): the boot block's words at
// offsets 8-28, checked against the medium before anything else is read. The medium has total
// sectors exactly when DiskRead reads sector total - 1 and refuses sector total. The table must
// start at sector 1 and hold an entry for every sector, and the root and then the data clusters
// must follow it in order without overlapping. The last data cluster is the smaller of total - 1
// and FFFD. Every start is checked below the total before it is added to, so no sum can wrap.
#ifndef FSCK_GEOMETRY_HC
#define FSCK_GEOMETRY_HC

#define FSCK_ROOT_SECTORS 32
#define FSCK_LAST_CLUSTER 0xFFFD

static U32 fsck_sectors;
static U32 fsck_table_start;
static U32 fsck_root_start;
static U32 fsck_data_start;
static U32 fsck_data_end; // one past the last data cluster

// Whether the medium has exactly sectors sectors. buf takes one sector.
static Bool FsckMediumIs(U32 sectors, U8 *buf)
{
    return sectors != 0 && DiskRead(sectors - 1, buf) == 0 && DiskRead(sectors, buf) == KERR_INVALID;
}

// Checks the total and the table against the medium. Returns the field that fails, or NULL.
static U8 *FsckTableProblem(const U8 *boot, U8 *buf)
{
    U32 sectors = FsckWord(boot + 8);
    U32 table = FsckWord(boot + 16);

    if (!FsckMediumIs(sectors, buf)) {
        return "total sectors";
    }
    if (FsckWord(boot + 12) != 1) {
        return "table start";
    }
    if (table < (2 * sectors + FSCK_SECTOR - 1) / FSCK_SECTOR || table >= sectors) {
        return "table sectors";
    }
    return NULL;
}

// Checks the regions after the table and takes the layout. Returns the field that fails, or NULL.
static U8 *FsckRegionProblem(const U8 *boot)
{
    U32 sectors = FsckWord(boot + 8);
    U32 root = FsckWord(boot + 20);
    U32 data = FsckWord(boot + 28);
    U32 last = sectors - 1 < FSCK_LAST_CLUSTER ? sectors - 1 : FSCK_LAST_CLUSTER;

    if (root < 1 + FsckWord(boot + 16) || root >= sectors) {
        return "root start";
    }
    if (FsckWord(boot + 24) != FSCK_ROOT_SECTORS) {
        return "root sectors";
    }
    if (data < root + FSCK_ROOT_SECTORS || data > last) {
        return "data start";
    }
    fsck_sectors = sectors;
    fsck_table_start = 1;
    fsck_root_start = root;
    fsck_data_start = data;
    fsck_data_end = last + 1;
    return NULL;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
