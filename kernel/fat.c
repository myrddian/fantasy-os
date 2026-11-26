#include "fs.h"

#include <string.h>

/* The boot block and the allocation table (spec/disk/fat-v1.md#allocation-table). Mounting checks
 * the boot block and reads the whole table into memory. Every change is made in memory and then
 * written through, one table sector at a time, before the call that made it returns, so the
 * medium always holds the table the kernel uses. Clusters are taken lowest first.
 *
 * The table entries are little-endian in memory as on the medium, so a table sector moves as one
 * word-aligned copy. A loop over all 16,384 entries costs millions of clocks, so only a mount
 * makes one: it counts the free clusters and finds the lowest, and allocation scans upward from
 * there. Every cluster below lowest_free is in use.
 *
 * No step here can trap: the only user memory a file call touches is its buffer, which chain.c
 * and dir.c read or write only between table changes. So a task that traps inside a call leaves
 * the table and its counters consistent, at worst with clusters allocated to no entry. A task
 * killed inside a call ends only when the call completes (fs.c). */

#define ENTRIES_PER_TABLE_SECTOR (SECTOR_BYTES / 2u)
#define BOOT_WORDS 8u

/* "C32F" as a little-endian word, the version, then the layout's fields. */
static const uint32_t boot_block[BOOT_WORDS] = {
    0x46323343u,       1u,
    DISK_SECTORS,      FAT_TABLE_START,
    FAT_TABLE_SECTORS, FAT_ROOT_START,
    FAT_ROOT_SECTORS,  FAT_DATA_START,
};

static union {
    uint16_t entries[DISK_SECTORS];
    uint32_t words[DISK_SECTORS / 2]; /* only for the alignment */
} table;
static bool dirty[FAT_TABLE_SECTORS];
static uint32_t free_clusters;
static uint32_t lowest_free;
static int32_t mounted = KERR_CORRUPT; /* 0 once mounted, otherwise the error of the last mount */
static Sector work;

static void count_free(void)
{
    uint32_t cluster;

    free_clusters = 0;
    lowest_free = DISK_SECTORS;
    for (cluster = FAT_DATA_START; cluster < DISK_SECTORS; cluster++) {
        if (table.entries[cluster] == FAT_FREE) {
            free_clusters++;
            if (lowest_free == DISK_SECTORS) {
                lowest_free = cluster;
            }
        }
    }
}

static int32_t load(void)
{
    uint32_t s;
    uint32_t i;
    int32_t result = disk_read(0, &work);

    if (result != 0) {
        return result;
    }
    for (i = 0; i < BOOT_WORDS; i++) {
        if (work.words[i] != boot_block[i]) {
            return KERR_CORRUPT;
        }
    }
    for (s = 0; s < FAT_TABLE_SECTORS; s++) {
        result = disk_read(FAT_TABLE_START + s, &work);
        if (result != 0) {
            return result;
        }
        memcpy(&table.entries[ENTRIES_PER_TABLE_SECTOR * s], work.bytes, SECTOR_BYTES);
        dirty[s] = false;
    }
    count_free();
    return 0;
}

/* Mounts the medium: 0, -8 for a boot block that is not FAT-simple v1, or -5. Until a mount
 * succeeds, every file call fails with its result. */
int32_t fat_mount(void)
{
    mounted = load();
    return mounted;
}

int32_t fat_status(void)
{
    return mounted;
}

uint32_t fat_free_count(void)
{
    return free_clusters;
}

/* The entry of cluster. A cluster outside the table reads as the end of its chain. */
uint32_t fat_next(uint32_t cluster)
{
    return cluster < DISK_SECTORS ? table.entries[cluster] : FAT_END;
}

/* Whether cluster lies in the data area. */
bool fat_is_data(uint32_t cluster)
{
    return cluster >= FAT_DATA_START && cluster < DISK_SECTORS;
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

    for (s = 0; s < FAT_TABLE_SECTORS; s++) {
        if (!dirty[s]) {
            continue;
        }
        memcpy(work.bytes, &table.entries[ENTRIES_PER_TABLE_SECTOR * s], SECTOR_BYTES);
        result = disk_write(FAT_TABLE_START + s, &work);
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
        if (cluster < FAT_DATA_START || cluster >= DISK_SECTORS || count == FAT_DATA_CLUSTERS) {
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
    for (cluster = lowest_free; cluster < DISK_SECTORS && taken < count; cluster++) {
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

    for (count = 0; count < FAT_DATA_CLUSTERS && fat_is_data(cluster); count++) {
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
