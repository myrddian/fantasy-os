#include "test.h"

#include <stdlib.h>
#include <string.h>

#include "../fs.h"

/* Corruption and a full disk (spec/disk/fat-v1.md). They continue fat_test.c's sequence, which
 * tests/integration/kernel/fat.sh replays. The corruption test damages the image through the
 * driver, checks the calls report -8 and change nothing, and restores every byte it changed. */

#define BUF_BYTES 1100u

static uint8_t data[BUF_BYTES];
static Sector saved;
static Sector edited;

/* Finds the root entry named name (11 bytes) and returns its sector, index and first cluster. */
static bool root_entry(const char *name, uint32_t *sector, uint32_t *index, uint32_t *cluster)
{
    uint32_t s;
    uint32_t i;

    for (s = FAT_ROOT_START; s < FAT_ROOT_START + FAT_ROOT_SECTORS; s++) {
        if (disk_read(s, &saved) != 0) {
            return false;
        }
        for (i = 0; i < ENTRIES_PER_SECTOR; i++) {
            const uint8_t *raw = &saved.bytes[ENTRY_BYTES * i];

            if (memcmp(raw, name, NAME_BYTES) == 0) {
                *sector = s;
                *index = i;
                *cluster = (uint32_t)raw[26] | (uint32_t)raw[27] << 8;
                return true;
            }
        }
    }
    return false;
}

/* Writes the n bytes of value at offset in sector, keeping the old sector in saved. */
static bool damage(uint32_t sector, uint32_t offset, const uint8_t *value, uint32_t n)
{
    if (disk_read(sector, &saved) != 0) {
        return false;
    }
    edited = saved;
    memcpy(&edited.bytes[offset], value, n);
    return disk_write(sector, &edited) == 0;
}

/* Puts saved back and remounts. */
static bool repair(uint32_t sector)
{
    return disk_write(sector, &saved) == 0 && fat_mount() == 0;
}

/* The table entry of cluster, as two bytes. */
static bool damage_table(uint32_t cluster, uint32_t value)
{
    uint8_t bytes[2];

    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    return damage(FAT_TABLE_START + cluster / 256u, 2u * (cluster % 256u), bytes, 2) &&
           fat_mount() == 0;
}

static bool chain_rejected(void)
{
    fat_pattern(data, 9, 10);
    return FileRead("/C.TXT", data, BUF_BYTES) == KERR_CORRUPT &&
           FileWrite("/C.TXT", data, 10) == KERR_CORRUPT &&
           FileAppend("/C.TXT", data, 10) == KERR_CORRUPT &&
           FileAppend("/C.TXT", data, 0) == KERR_CORRUPT;
}

/* A bad boot block, a directory entry that aliases the reserved sectors, a chain that reaches a
 * free entry and a chain shorter than its file's size are corrupt. A mount costs millions of
 * clocks, so the test mounts only twice with a valid boot block. */
bool test_fat_corrupt(void)
{
    uint32_t sector;
    uint32_t index;
    uint32_t cluster;
    uint8_t low[2] = { 5, 0 };        /* a first cluster in the reserved sectors */
    uint8_t size[2] = { 0xD0, 0x07 }; /* 2,000 bytes, which need four clusters */
    uint8_t magic = 'X';

    CHECK(DirMake("/CD") == 0 && root_entry("CD         ", &sector, &index, &cluster));
    CHECK(damage(sector, ENTRY_BYTES * index + 26, low, 2));
    CHECK(FileRead("/CD/X", data, BUF_BYTES) == KERR_CORRUPT);
    CHECK(DirList("/CD", data, BUF_BYTES) == KERR_CORRUPT);
    CHECK(DirChange("/CD") == KERR_CORRUPT && FileDelete("/CD") == KERR_CORRUPT);
    CHECK(disk_write(sector, &saved) == 0 && FileDelete("/CD") == 0);

    fat_pattern(data, 8, 1000);
    CHECK(FileWrite("/C.TXT", data, 1000) == 0);
    CHECK(root_entry("C       TXT", &sector, &index, &cluster));
    CHECK(damage(sector, ENTRY_BYTES * index + 28, size, 2) && chain_rejected());
    CHECK(disk_write(sector, &saved) == 0);

    /* The boot block is restored without a mount, and the next mount sees the damaged table. */
    CHECK(damage(0, 0, &magic, 1) && fat_mount() == KERR_CORRUPT && fat_status() == KERR_CORRUPT);
    CHECK(FileSize("/A.TXT") == KERR_CORRUPT && DirMake("/D") == KERR_CORRUPT);
    CHECK(disk_write(0, &saved) == 0);
    CHECK(damage_table(cluster, FAT_FREE) && chain_rejected());
    CHECK(repair(FAT_TABLE_START + cluster / 256u));
    CHECK(FileRead("/C.TXT", data, BUF_BYTES) == 1000 && FileDelete("/C.TXT") == 0);
    return true;
}

/* Filling the disk: a write that does not fit changes nothing, and a write over a file needs
 * room for its new chain beside the old one. */
static bool fill(uint8_t *buf, uint32_t clusters)
{
    uint32_t size = clusters * SECTOR_BYTES - 100;

    fat_pattern(buf, 10, size + 101);
    CHECK(FileWrite("/FILL.DAT", buf, size + 101) == KERR_NO_SPACE && fat_free_count() == clusters);
    CHECK(FileSize("/FILL.DAT") == KERR_NOT_FOUND);
    CHECK(FileWrite("/FILL.DAT", buf, size) == 0 && fat_free_count() == 0);
    fat_pattern(data, 11, BUF_BYTES);
    CHECK(FileWrite("/ONE.TXT", data, 1) == KERR_NO_SPACE);
    CHECK(FileSize("/ONE.TXT") == KERR_NOT_FOUND);
    CHECK(FileWrite("/EMPTY.TXT", data, 0) == 0);
    CHECK(DirMake("/D2") == KERR_NO_SPACE && FileWrite("/B.TXT", data, 1100) == KERR_NO_SPACE);

    fat_pattern(buf + size, 12, 101);
    CHECK(FileAppend("/FILL.DAT", buf + size, 100) == 0);
    CHECK(FileAppend("/FILL.DAT", data, 1) == KERR_NO_SPACE);
    CHECK(FileRead("/FILL.DAT", buf, size + 100) == (int32_t)(size + 100));
    fat_pattern(data, 10, 100);
    CHECK(memcmp(buf, data, 100) == 0);
    fat_pattern(data, 12, 100);
    return fat_check(memcmp(buf + size, data, 100) == 0, __FILE__, __LINE__);
}

bool test_fat_full(void)
{
    uint32_t clusters = fat_free_count();
    uint8_t *buf;
    bool ok;

    CHECK(clusters > 2 && clusters < 1000);
    buf = malloc(clusters * SECTOR_BYTES + 1);
    CHECK(buf != NULL);
    ok = fill(buf, clusters);
    free(buf);
    return ok;
}

#define UNMAPPED 0x01000000u
#define STATUS_COMPLETE 2u

/* The read completes, then the copy out of the buffer traps, so the task dies holding interrupts
 * off and leaves the disk's complete status unacknowledged. */
static void disk_trap(void)
{
    disk_read(FAT_ROOT_START, (Sector *)UNMAPPED);
}

/* Traps while it holds the file system lock. */
static void file_trap(void)
{
    FileRead("/A.TXT", (uint8_t *)UNMAPPED, 300);
}

/* A task that traps inside the driver or a file call leaves no lock or disk status behind. */
bool test_fat_trap(void)
{
    int32_t id = TaskSpawnFn(&disk_trap, "baddisk", TASK_SYSTEM, 1);

    CHECK(id > 0 && TaskWait(id) == -1 && *CONS32_DISK_STATUS == STATUS_COMPLETE);
    CHECK(disk_read(FAT_ROOT_START, &edited) == 0 && *CONS32_DISK_STATUS == 0);
    id = TaskSpawnFn(&file_trap, "badfile", TASK_SYSTEM, 1);
    CHECK(id > 0 && TaskWait(id) == -1);
    CHECK(FileSize("/A.TXT") == 300);
    return true;
}
