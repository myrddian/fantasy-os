/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fs.h"

/* The medium's layout (spec/disk/fat-v3.md#boot-block). The boot block's words 2-7 give it, and a
 * mount takes them only after checking them against the medium, whose size is the device's
 * SECTORS register: the total must be the medium's, the table must start at sector 1 and hold an
 * entry for every sector, and the root and then the data clusters must follow it in order
 * without overlapping. The last data cluster is the smaller of total - 1 and FFFD. The kernel's
 * table cache also bounds the total to FAT_ENTRY_LIMIT. Every start is checked below the total
 * before it is added to, so no sum can wrap. */

#define BOOT_MAGIC 0x46323343u /* "C32F" as a little-endian word */
#define BOOT_VERSION 3u

enum { WORD_MAGIC, WORD_VERSION, WORD_SECTORS, WORD_TABLE_START, WORD_TABLE_SECTORS,
       WORD_ROOT_START, WORD_ROOT_SECTORS, WORD_DATA_START };

Geometry fat_geometry;

static uint32_t last_cluster(uint32_t sectors)
{
    return sectors - 1u < FAT_LAST_CLUSTER ? sectors - 1u : FAT_LAST_CLUSTER;
}

/* Checks the total and the table, which hold for any total up to FAT_ENTRY_LIMIT. */
static const char *check_table(const uint32_t *words)
{
    uint32_t sectors = words[WORD_SECTORS];

    if (sectors != disk_sectors() || sectors > FAT_ENTRY_LIMIT || sectors == 0) {
        return "total sectors";
    }
    if (words[WORD_TABLE_START] != 1u) {
        return "table start";
    }
    if (words[WORD_TABLE_SECTORS] < (2u * sectors + SECTOR_BYTES - 1u) / SECTOR_BYTES ||
        words[WORD_TABLE_SECTORS] >= sectors) {
        return "table sectors";
    }
    return NULL;
}

/* Checks that the root and the data clusters follow the table in order. */
static const char *check_regions(const uint32_t *words)
{
    uint32_t sectors = words[WORD_SECTORS];
    uint32_t root = words[WORD_ROOT_START];
    uint32_t data = words[WORD_DATA_START];

    if (root < words[WORD_TABLE_START] + words[WORD_TABLE_SECTORS] || root >= sectors) {
        return "root start";
    }
    if (words[WORD_ROOT_SECTORS] != FAT_ROOT_SECTORS) {
        return "root sectors";
    }
    if (data < root + FAT_ROOT_SECTORS || data > last_cluster(sectors)) {
        return "data start";
    }
    return NULL;
}

bool geometry_is_fat3(const Sector *boot)
{
    return boot->words[WORD_MAGIC] == BOOT_MAGIC && boot->words[WORD_VERSION] == BOOT_VERSION;
}

const char *geometry_read(const Sector *boot)
{
    const uint32_t *words = boot->words;
    const char *problem;

    problem = check_table(words);
    if (problem == NULL) {
        problem = check_regions(words);
    }
    if (problem != NULL) {
        return problem;
    }
    fat_geometry.sectors = words[WORD_SECTORS];
    fat_geometry.table_start = words[WORD_TABLE_START];
    fat_geometry.table_sectors = words[WORD_TABLE_SECTORS];
    fat_geometry.root_start = words[WORD_ROOT_START];
    fat_geometry.data_start = words[WORD_DATA_START];
    fat_geometry.data_end = last_cluster(words[WORD_SECTORS]) + 1u;
    fat_geometry.data_clusters = fat_geometry.data_end - fat_geometry.data_start;
    return NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
