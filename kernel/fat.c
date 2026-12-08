/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fs.h"

/* The allocation table (spec/disk/fat-v1.md#allocation-table, with the layout of fat-v3.md).
 * Mounting checks the boot block and takes the layout from it (geometry.c), hands it to stamp.c
 * for the change counter and reads the table sectors that hold an entry for each sector of the
 * medium into memory. Every change is made in memory and then
 * written through, one table sector at a time, before the call that made it returns, so the
 * medium always holds the table the kernel uses. Clusters are taken lowest first.
 *
 * The table entries are little-endian in memory as on the medium, so the driver moves a table
 * sector straight between the medium and the table's own words. A loop over the whole table costs
 * millions of clocks, so only a mount makes one: it counts the free clusters, a word at a time,
 * and finds the lowest, and allocation scans upward from there. Every cluster below lowest_free
 * is in use.
 *
 * Nothing here touches user memory, and every call has checked its buffer lies in RAM before it
 * changes anything, so no trap can stop a table change halfway. A task killed inside a call
 * ends only when the call completes (fs.c). */

#define ENTRIES_PER_TABLE_SECTOR (SECTOR_BYTES / 2u)
/* The cache holds FAT_ENTRY_LIMIT entries, written out as words and sectors: cons32cc folds no
 * constants. */
#define TABLE_WORDS 0x8000u
#define TABLE_CACHE_SECTORS 0x100u
#define TABLE_SECTOR_WORDS 128u /* SECTOR_BYTES / 4 */

static union {
    uint16_t entries[FAT_ENTRY_LIMIT];
    uint32_t words[TABLE_WORDS];
} table;
static bool dirty[TABLE_CACHE_SECTORS];
static uint32_t table_used; /* the table sectors that hold an entry for a sector of the medium */
static uint32_t free_clusters;
static uint32_t lowest_free;
static int32_t mounted = KERR_CORRUPT; /* 0 once mounted, otherwise the error of the last mount */
static const char *problem;            /* the boot block field the last mount refused, or NULL */
static Sector work;

/* Table sector s, which the driver moves straight to and from the table's words. */
static Sector *table_sector(uint32_t s)
{
    return (Sector *)&table.words[s * TABLE_SECTOR_WORDS];
}

/* Counts one free cluster, and takes it as the lowest when none is yet. */
static void count_one(uint32_t cluster)
{
    if (table.entries[cluster] == FAT_FREE) {
        free_clusters++;
        if (lowest_free == fat_geometry.data_end) {
            lowest_free = cluster;
        }
    }
}

/* Counts the free data clusters and finds the lowest, a word (two entries) at a time, with an
 * odd first cluster and an odd last one alone. The usual has-zero test is nonzero whenever a
 * half of the word is 0, so a word that fails it, the common case on a full disk, costs one
 * test. */
static void count_free(void)
{
    uint32_t start = fat_geometry.data_start;
    uint32_t end = fat_geometry.data_end;
    uint32_t w;

    free_clusters = 0;
    lowest_free = end;
    if (start & 1u) {
        count_one(start);
        start++;
    }
    for (w = start / 2u; w < end / 2u; w++) {
        uint32_t pair = table.words[w];

        if (pair == 0) {
            free_clusters += 2;
        } else if (((pair - 0x00010001u) & ~pair & 0x80008000u) != 0) {
            free_clusters += ((pair & 0xFFFFu) == FAT_FREE) + ((pair >> 16) == FAT_FREE);
        } else {
            continue;
        }
        if (lowest_free == end) {
            lowest_free = (pair & 0xFFFFu) == FAT_FREE ? w + w : w + w + 1u;
        }
    }
    if ((end & 1u) && end - 1u >= start) {
        count_one(end - 1u);
    }
}

static int32_t load(void)
{
    uint32_t s;
    int32_t result = disk_read(0, &work);

    if (result != 0) {
        return result;
    }
    if (!geometry_is_fat3(&work)) {
        return KERR_CORRUPT;
    }
    problem = geometry_read(&work);
    if (problem != NULL) {
        return KERR_CORRUPT;
    }
    stamp_mount(&work);
    table_used = (fat_geometry.sectors + ENTRIES_PER_TABLE_SECTOR - 1u) / ENTRIES_PER_TABLE_SECTOR;
    for (s = 0; s < table_used; s++) {
        result = disk_read(fat_geometry.table_start + s, table_sector(s));
        if (result != 0) {
            return result;
        }
        dirty[s] = false;
    }
    count_free();
    return 0;
}

/* Mounts the medium: 0, -8 for a boot block that is not FAT-simple v3 or whose layout the medium
 * cannot hold, or -5. Until a mount succeeds, every file call fails with its result. */
int32_t fat_mount(void)
{
    problem = NULL;
    mounted = load();
    return mounted;
}

int32_t fat_status(void)
{
    return mounted;
}

/* The boot block field that the last mount refused, or NULL. */
const char *fat_problem(void)
{
    return problem;
}

uint32_t fat_free_count(void)
{
    return free_clusters;
}

/* The entry of cluster. A cluster outside the table reads as the end of its chain. */
uint32_t fat_next(uint32_t cluster)
{
    return cluster < fat_geometry.sectors ? table.entries[cluster] : FAT_END;
}

/* Whether cluster lies in the data area. */
bool fat_is_data(uint32_t cluster)
{
    return cluster >= fat_geometry.data_start && cluster < fat_geometry.data_end;
}

static void set(uint32_t cluster, uint32_t value)
{
    table.entries[cluster] = (uint16_t)value;
    dirty[cluster / ENTRIES_PER_TABLE_SECTOR] = true;
}

/* Writes every changed table sector. */
static int32_t flush(void)
{
    uint32_t s;
    int32_t result;

    for (s = 0; s < table_used; s++) {
        if (!dirty[s]) {
            continue;
        }
        result = disk_write(fat_geometry.table_start + s, table_sector(s));
        if (result != 0) {
            return result;
        }
        dirty[s] = false;
    }
    return 0;
}

/* Counts the clusters of the chain from first. A chain that reaches a free or reserved entry,
 * leaves the data area or is longer than the data area is corrupt. */
int32_t fat_chain_length(uint32_t first, uint32_t *length)
{
    uint32_t cluster = first;
    uint32_t count = 0;

    for (;;) {
        if (!fat_is_data(cluster) || count == fat_geometry.data_clusters) {
            return KERR_CORRUPT;
        }
        count++;
        if (table.entries[cluster] == FAT_END) {
            *length = count;
            return 0;
        }
        cluster = table.entries[cluster];
    }
}

/* A file's chain must hold exactly the clusters its size needs, and an empty file has none. */
int32_t fat_file_chain(const DirEntry *entry, uint32_t *length)
{
    int32_t result;

    *length = 0;
    if (entry->size == 0 && entry->cluster == 0) {
        return 0;
    }
    if (entry->size == 0 || entry->cluster == 0) {
        return KERR_CORRUPT;
    }
    result = fat_chain_length(entry->cluster, length);
    if (result == 0 && *length != chain_clusters_for(entry->size)) {
        return KERR_CORRUPT;
    }
    return result;
}

/* The cluster index steps along a chain that fat_chain_length accepted. */
uint32_t fat_cluster_at(uint32_t first, uint32_t index)
{
    uint32_t cluster = first;

    while (index-- > 0) {
        cluster = fat_next(cluster);
    }
    return cluster;
}

/* Takes the count lowest free clusters in ascending order as one chain and sets first to its
 * first cluster, or 0 for none. Returns -3, taking nothing, when too few are free. The counters
 * change with each entry, so the table and its counters agree after every step. A table with
 * fewer free entries than free_clusters says is -8, and the clusters taken are given back. */
int32_t fat_allocate(uint32_t count, uint32_t *first)
{
    uint32_t cluster;
    uint32_t previous = 0;
    uint32_t taken = 0;

    *first = 0;
    if (count > free_clusters) {
        return KERR_NO_SPACE;
    }
    for (cluster = lowest_free; cluster < fat_geometry.data_end && taken < count; cluster++) {
        if (table.entries[cluster] != FAT_FREE) {
            continue;
        }
        set(cluster, FAT_END);
        free_clusters--;
        lowest_free = cluster + 1;
        if (previous == 0) {
            *first = cluster;
        } else {
            set(previous, cluster);
        }
        previous = cluster;
        taken++;
    }
    if (taken < count) {
        if (taken > 0) {
            fat_release(*first);
        }
        *first = 0;
        return KERR_CORRUPT;
    }
    return flush();
}

int32_t fat_link(uint32_t from, uint32_t to)
{
    set(from, to);
    return flush();
}

/* Frees the chain from first, which fat_chain_length accepted. */
int32_t fat_release(uint32_t first)
{
    uint32_t cluster = first;
    uint32_t count;

    for (count = 0; count < fat_geometry.data_clusters && fat_is_data(cluster); count++) {
        uint32_t next = table.entries[cluster];

        set(cluster, FAT_FREE);
        free_clusters++;
        if (cluster < lowest_free) {
            lowest_free = cluster;
        }
        if (next == FAT_END) {
            break;
        }
        cluster = next;
    }
    return flush();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
