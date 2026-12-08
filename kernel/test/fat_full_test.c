/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include <stdlib.h>
#include <string.h>

#include "../fs.h"

/* Corruption, an exhausted change counter and a full disk (spec/disk/fat-v3.md). They continue
 * the sequence of fat_test.c, fat_v2_test.c and fat_task_test.c, which
 * tests/integration/kernel/fat.sh replays. The corruption test damages the image through the
 * driver, checks the calls report -8 and change nothing, and restores every byte it changed. */

#define BUF_BYTES 1100u

static uint8_t data[BUF_BYTES];
static Sector saved;
static Sector edited;

/* Finds the root entry named name and returns its sector, index and first cluster. */
static bool root_entry(const char *name, uint32_t *sector, uint32_t *index, uint32_t *cluster)
{
    uint32_t length = (uint32_t)strlen(name);
    uint32_t s;
    uint32_t i;

    for (s = fat_geometry.root_start; s < fat_geometry.root_start + FAT_ROOT_SECTORS; s++) {
        if (disk_read(s, &saved) != 0) {
            return false;
        }
        for (i = 0; i < ENTRIES_PER_SECTOR; i++) {
            const uint8_t *raw = &saved.bytes[ENTRY_BYTES * i];

            if (memcmp(raw, name, length) == 0 && raw[length] == 0) {
                *sector = s;
                *index = i;
                *cluster = (uint32_t)raw[48] | (uint32_t)raw[49] << 8;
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
    return damage(fat_geometry.table_start + cluster / 256u, 2u * (cluster % 256u), bytes, 2) &&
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

/* A counter at FFFFFFFF fails every call that would take a stamp, before it changes anything,
 * while the calls that take none still work. The counter is restored and the disk remounted. */
static bool counter_exhausted(void)
{
    uint8_t exhausted[4] = { 0xFF, 0xFF, 0xFF, 0xFF };

    fat_pattern(data, 9, 10);
    CHECK(damage(0, 32, exhausted, 4) && fat_mount() == 0);
    CHECK(DirMake("/D") == KERR_NO_SPACE && FileWrite("/NEW.TXT", data, 0) == KERR_NO_SPACE);
    CHECK(FileWrite("/C.TXT", data, 10) == KERR_NO_SPACE);
    CHECK(FileAppend("/C.TXT", data, 1) == KERR_NO_SPACE);
    CHECK(FileRename("/C.TXT", "/D.TXT") == KERR_NO_SPACE && FileAppend("/C.TXT", data, 0) == 0);
    CHECK(FileRead("/C.TXT", data, BUF_BYTES) == 1000 && FileSize("/NEW.TXT") == KERR_NOT_FOUND);
    return fat_check(disk_write(0, &saved) == 0 && fat_mount() == 0, __FILE__, __LINE__);
}

/* DiskRead copies a sector of the mounted disk to a buffer at any alignment, and refuses a sector
 * at or past the end and a buffer that is NULL or runs past RAM. */
static bool disk_read_mounted(void)
{
    uint8_t *buf = data + 1;

    CHECK(DiskRead(0, buf) == 0 && memcmp(buf, "C32F", 4) == 0 && buf[4] == 3 && buf[5] == 0);
    CHECK(disk_read(0, &saved) == 0 && memcmp(buf, saved.bytes, SECTOR_BYTES) == 0);
    CHECK(DiskRead(disk_sectors() - 1u, buf) == 0);
    CHECK(DiskRead(disk_sectors(), buf) == KERR_INVALID);
    CHECK(DiskRead(0xFFFFFFFFu, buf) == KERR_INVALID);
    CHECK(DiskRead(0, NULL) == KERR_INVALID);
    return fat_check(DiskRead(0, (uint8_t *)(RAM_END - SECTOR_BYTES + 1)) == KERR_INVALID, __FILE__,
                     __LINE__);
}

/* A boot block word set to value fails the mount with -8, naming the field, before the table
 * is read, so the mount is short. The boot block is put back without a mount. */
static bool layout_refused(uint32_t offset, uint32_t value, const char *field)
{
    uint8_t bytes[4];

    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    bytes[2] = (uint8_t)(value >> 16);
    bytes[3] = (uint8_t)(value >> 24);
    CHECK(damage(0, offset, bytes, 4) && fat_mount() == KERR_CORRUPT);
    CHECK(fat_problem() != NULL && strcmp(fat_problem(), field) == 0);
    return fat_check(disk_write(0, &saved) == 0, __FILE__, __LINE__);
}

/* A bad boot block or layout, a directory entry that aliases the reserved sectors, a chain that reaches a
 * free entry and a chain shorter than its file's size are corrupt, and DiskRead fails with -8
 * while no disk is mounted. A mount costs millions of clocks, so the test mounts only twice with a
 * valid boot block. */
bool test_fat_corrupt(void)
{
    uint32_t sector;
    uint32_t index;
    uint32_t cluster;
    uint8_t low[2] = { 5, 0 };        /* a first cluster in the reserved sectors */
    uint8_t size[2] = { 0xD0, 0x07 }; /* 2,000 bytes, which need four clusters */
    uint8_t magic = 'X';

    CHECK(disk_read_mounted());
    CHECK(DirMake("/CD") == 0 && root_entry("CD", &sector, &index, &cluster));
    CHECK(damage(sector, ENTRY_BYTES * index + 48, low, 2));
    CHECK(FileRead("/CD/X", data, BUF_BYTES) == KERR_CORRUPT);
    CHECK(DirList("/CD", data, BUF_BYTES) == KERR_CORRUPT);
    CHECK(DirChange("/CD") == KERR_CORRUPT && FileDelete("/CD") == KERR_CORRUPT);
    CHECK(FileRename("/CD", "/CE") == KERR_CORRUPT && FileSize("/CE") == KERR_NOT_FOUND);
    CHECK(disk_write(sector, &saved) == 0 && FileDelete("/CD") == 0);

    fat_pattern(data, 8, 1000);
    CHECK(FileWrite("/C.TXT", data, 1000) == 0);
    CHECK(root_entry("C.TXT", &sector, &index, &cluster));
    CHECK(damage(sector, ENTRY_BYTES * index + 52, size, 2) && chain_rejected());
    CHECK(disk_write(sector, &saved) == 0);

    CHECK(counter_exhausted());

    /* The boot block is restored without a mount, and the next mount sees the damaged table. */
    CHECK(damage(0, 0, &magic, 1) && fat_mount() == KERR_CORRUPT && fat_status() == KERR_CORRUPT);
    CHECK(FileSize("/A.TXT") == KERR_CORRUPT && DirMake("/D") == KERR_CORRUPT);
    CHECK(DiskRead(0, data) == KERR_CORRUPT && DiskRead(disk_sectors(), data) == KERR_INVALID);
    CHECK(fat_problem() == NULL && disk_write(0, &saved) == 0);
    CHECK(layout_refused(8, disk_sectors() - 1u, "total sectors"));
    CHECK(layout_refused(20, fat_geometry.root_start - 1u, "root start"));
    CHECK(damage_table(cluster, FAT_FREE) && chain_rejected());
    CHECK(repair(fat_geometry.table_start + cluster / 256u));
    CHECK(FileRead("/C.TXT", data, BUF_BYTES) == 1000 && FileDelete("/C.TXT") == 0);
    return true;
}

/* The change counter, from the boot block on the medium. */
static uint32_t counter(void)
{
    uint32_t value = 0;
    uint32_t i;

    if (disk_read(0, &saved) != 0) {
        return 0;
    }
    for (i = 4; i > 0; i--) {
        value = value << 8 | saved.bytes[31 + i];
    }
    return value;
}

/* The fill ends on the last data cluster, the smaller of total - 1 and FFFD. */
static bool ends_at_top(void)
{
    uint32_t sector;
    uint32_t index;
    uint32_t first;
    uint32_t length;

    CHECK(root_entry("FILL.DAT", &sector, &index, &first) && fat_chain_length(first, &length) == 0);
    return fat_check(fat_cluster_at(first, length - 1) == fat_geometry.data_end - 1u, __FILE__, __LINE__);
}

/* Filling the disk: a write that does not fit changes nothing, the counter included, and a write
 * over a file needs room for its new chain beside the old one. */
static bool fill(uint8_t *buf, uint32_t clusters)
{
    uint32_t size = clusters * SECTOR_BYTES - 100;
    uint32_t stamps = counter();

    fat_pattern(buf, 10, size + 101);
    CHECK(FileWrite("/FILL.DAT", buf, size + 101) == KERR_NO_SPACE && fat_free_count() == clusters);
    CHECK(FileSize("/FILL.DAT") == KERR_NOT_FOUND && counter() == stamps);
    CHECK(FileWrite("/FILL.DAT", buf, size) == 0 && fat_free_count() == 0 && ends_at_top());
    fat_pattern(data, 11, BUF_BYTES);
    CHECK(FileWrite("/ONE.TXT", data, 1) == KERR_NO_SPACE);
    CHECK(FileSize("/ONE.TXT") == KERR_NOT_FOUND);
    CHECK(FileWrite("/EMPTY.TXT", data, 0) == 0);
    CHECK(DirMake("/D2") == KERR_NO_SPACE && FileWrite("/B.TXT", data, 1100) == KERR_NO_SPACE);
    CHECK(FileRename("/EMPTY.TXT", "/Empty2.txt") == 0 && FileSize("/EMPTY2.TXT") == 0);

    fat_pattern(buf + size, 12, 101);
    CHECK(FileAppend("/FILL.DAT", buf + size, 100) == 0);
    CHECK(FileAppend("/FILL.DAT", data, 1) == KERR_NO_SPACE);
    CHECK(FileRead("/FILL.DAT", buf, size + 100) == (int32_t)(size + 100));
    fat_pattern(data, 10, 100);
    CHECK(memcmp(buf, data, 100) == 0);
    fat_pattern(data, 12, 100);
    return fat_check(memcmp(buf + size, data, 100) == 0, __FILE__, __LINE__);
}

/* fat.sh's checkpoint run marks the boot block's reserved bytes, after the counter, so the fill
 * is skipped, and it compares the image before the fill hides the freed slots and clusters. */
static bool checkpoint_run(void)
{
    return disk_read(0, &saved) == 0 && memcmp(&saved.bytes[36], "CKPT", 4) == 0;
}

bool test_fat_full(void)
{
    uint32_t clusters = fat_free_count();
    uint8_t *buf;
    bool ok;

    if (checkpoint_run()) {
        return true;
    }

    CHECK(clusters > 2 && clusters < 1000);
    buf = malloc(clusters * SECTOR_BYTES + 1);
    CHECK(buf != NULL);
    ok = fill(buf, clusters);
    free(buf);
    return ok;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
