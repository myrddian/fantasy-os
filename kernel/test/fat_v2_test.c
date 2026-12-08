/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include <string.h>

#include "../fs.h"

/* FAT v2 names, FileStat and FileRename (spec/disk/fat-v2.md). They run after fat_test.c's tests
 * in the sequence that tests/integration/kernel/fat.sh replays, so a change here needs the same
 * change there. A rejected call changes nothing, the counter included, which the tests check by
 * reading the counter back and the image comparison checks again. */

#define LONG_NAME "Abcdefghij0123456789Abcdefghij0123456789"
#define NAME_40 "/V2/Abcdefghij0123456789Abcdefghij0123456789"
#define NAME_40_UPPER "/v2/ABCDEFGHIJ0123456789ABCDEFGHIJ0123456789"
#define NAME_41 "/V2/Abcdefghij0123456789Abcdefghij0123456789x"
#define COUNTER_WORD 8u
#define PAST_RAM ((KFileStat *)0x00FFFFFCu)

static Sector boot;
static uint8_t data[16];

/* The disk change counter, read from the boot block. */
static uint32_t counter(void)
{
    return disk_read(0, &boot) == 0 ? boot.words[COUNTER_WORD] : 0;
}

/* FileStat of path succeeds with the given size, kind and stamp. */
static bool stat_is(const char *path, uint32_t size, bool is_dir, uint32_t stamp)
{
    KFileStat st;

    memset(&st, 0x5A, sizeof st);
    return FileStat(path, &st) == 0 && st.size == size && st.is_dir == is_dir && st.stamp == stamp;
}

/* A name of exactly 40 bytes, lookup in any case, a write that keeps the stored name and a
 * listing that shows names as stored. */
bool test_fat_names(void)
{
    CHECK(DirMake("/V2") == 0);
    CHECK(fat_write_pattern(NAME_40, 14, 40) == 0 && fat_holds(NAME_40_UPPER, 14, 40));
    CHECK(fat_write_pattern(NAME_41, 14, 40) == KERR_INVALID);
    CHECK(DirMake(NAME_41) == KERR_INVALID && FileSize(NAME_41) == KERR_INVALID);
    CHECK(DirMake("/V2/a\tb") == KERR_INVALID && DirMake("/V2/a\x01b") == KERR_INVALID);
    /* Spaces and printable punctuation pass the name rule: the lookup misses, it is not invalid. */
    CHECK(FileSize("/V2/a b!#(x)~") == KERR_NOT_FOUND && FileSize("/V2/a\tb") == KERR_INVALID);
    CHECK(fat_write_pattern("/V2/Mixed.Case", 15, 600) == 0);
    CHECK(fat_holds("/v2/mIXED.cASE", 15, 600));
    CHECK(fat_write_pattern("/V2/MIXED.CASE", 16, 10) == 0);
    CHECK(DirMake("/v2/mixed.case") == KERR_EXISTS);
    CHECK(fat_lists("/v2", "Abcdefghij0123456789Abcdefghij0123456789\nMixed.Case\n", 2));
    CHECK(DirChange("/v2") == 0 && strcmp(DirCurrent(), "/V2") == 0 && DirChange("/") == 0);
    return true;
}

/* Each stamping call takes the next counter value. An append of nothing, a delete and a
 * failed call take none. */
bool test_fat_stat(void)
{
    uint32_t dir_stamp;
    KFileStat st;

    CHECK(FileStat("/V2", &st) == 0 && st.is_dir && st.size == 0);
    dir_stamp = st.stamp;
    CHECK(stat_is("/v2/mixed.case", 10, false, dir_stamp + 3) && counter() == dir_stamp + 3);
    CHECK(stat_is(NAME_40_UPPER, 40, false, dir_stamp + 1));
    CHECK(stat_is("/", 0, true, 0));
    CHECK(FileAppend("/V2/Mixed.Case", data, 0) == 0 && FileDelete("/Z.TXT") == 0);
    CHECK(fat_write_pattern("/V2/X", 0, 5) == 0 && FileDelete("/V2/X") == 0);
    CHECK(fat_append_pattern("/V2/Mixed.Case", 17, 5) == 0);
    CHECK(stat_is("/V2/Mixed.Case", 15, false, dir_stamp + 5) && counter() == dir_stamp + 5);
    CHECK(FileStat("/V2/NOPE", &st) == KERR_NOT_FOUND && FileStat(NAME_41, &st) == KERR_INVALID);
    CHECK(FileStat(NULL, &st) == KERR_INVALID && FileStat("/V2", NULL) == KERR_INVALID);
    CHECK(FileStat("/V2", PAST_RAM) == KERR_INVALID);
    CHECK(FileStat("/B.TXT/X", &st) == KERR_INVALID);
    return fat_check(counter() == dir_stamp + 5, __FILE__, __LINE__);
}

/* A rename moves an entry across directories with a fresh stamp, keeping its data. */
static bool renames(void)
{
    uint32_t next = counter() + 1;

    CHECK(FileRename("/V2/Mixed.Case", "/USR/BIN/moved.txt") == 0);
    CHECK(stat_is("/USR/BIN/MOVED.TXT", 15, false, next));
    CHECK(FileSize("/V2/Mixed.Case") == KERR_NOT_FOUND);
    fat_pattern(data, 16, 10);
    fat_pattern(data + 10, 17, 5);
    CHECK(FileRead("/usr/bin/moved.txt", boot.bytes, SECTOR_BYTES) == 15);
    CHECK(memcmp(boot.bytes, data, 15) == 0);
    CHECK(FileRename(NAME_40_UPPER, "/V2/Short") == 0 && fat_holds("/V2/SHORT", 14, 40));
    CHECK(FileRename("/USR/BIN/NEW", "/V2/Newer") == 0);
    CHECK(stat_is("/V2/Newer", 0, true, next + 2));
    CHECK(DirChange("/V2/Newer") == 0 && fat_write_pattern("Inside", 18, 3) == 0);
    CHECK(DirChange("/") == 0 && fat_lists("/V2", "Newer/\nShort\n", 2));
    CHECK(fat_lists("/V2/Newer", "Inside\n", 1));

    /* A rename onto the entry's own slot changes only its case, in place, with a new stamp. */
    CHECK(FileRename("/A.TXT", "/a.txt") == 0 && stat_is("/A.TXT", 300, false, next + 4));
    return fat_check(fat_holds("/a.txt", 3, 300), __FILE__, __LINE__);
}

/* Rejected renames: an existing destination in any case, a directory into itself, missing
 * names, a file on the way, the root, . and .., and bad names and paths. */
static bool rename_errors(void)
{
    uint32_t before = counter();

    CHECK(FileRename("/B.TXT", "/a.txt") == KERR_EXISTS);
    CHECK(FileRename("/B.TXT", "/USR") == KERR_EXISTS);
    CHECK(FileRename("/USR", "/USR/BIN/X") == KERR_INVALID);
    CHECK(FileRename("/usr", "/USR/NOPE/X") == KERR_INVALID);
    CHECK(FileRename("/NOPE", "/X") == KERR_NOT_FOUND);
    CHECK(FileRename("/B.TXT", "/NOPE/X") == KERR_NOT_FOUND);
    CHECK(FileRename("/B.TXT", "/A.TXT/X") == KERR_INVALID);
    CHECK(FileRename("/A.TXT/X", "/X") == KERR_INVALID);
    CHECK(FileRename("/", "/X") == KERR_INVALID && FileRename("/B.TXT", "/") == KERR_INVALID);
    CHECK(FileRename("/B.TXT", "/USR/..") == KERR_INVALID);
    CHECK(FileRename("/B.TXT", NAME_41) == KERR_INVALID);
    CHECK(FileRename(NULL, "/X") == KERR_INVALID && FileRename("/B.TXT", NULL) == KERR_INVALID);
    CHECK(FileRename("/B.TXT", "") == KERR_INVALID && FileSize("/B.TXT") == 1100);
    return fat_check(counter() == before, __FILE__, __LINE__);
}

bool test_fat_rename(void)
{
    return renames() && rename_errors();
}

static char path[DIR_PATH_MAX + 8];
static char target[DIR_PATH_MAX + 8];

/* Writes base and then /D1 ... /Dn-1 into out, n names in all, and returns its length. */
static uint32_t deep_path(char *out, const char *base, uint32_t names)
{
    uint32_t length = (uint32_t)strlen(base);
    uint32_t i;

    memcpy(out, base, length);
    for (i = 1; i < names; i++) {
        out[length++] = '/';
        out[length++] = 'D';
        out[length++] = (char)('0' + i);
    }
    out[length] = 0;
    return length;
}

static bool make_chain(const char *base, uint32_t names)
{
    uint32_t n;

    for (n = 1; n <= names; n++) {
        deep_path(path, base, n);
        CHECK(DirMake(path) == 0);
    }
    return true;
}

/* A directory moved where an entry below it would have 17 names is -4. At exactly 16 it moves. */
static bool deep_moves(void)
{
    KFileStat st;
    uint32_t length;

    CHECK(make_chain("/L", 8) && make_chain("/M", 8));
    length = deep_path(path, "/L", 8);
    memcpy(path + length, "/F", 3);
    CHECK(fat_write_pattern(path, 19, 1) == 0);
    length = deep_path(target, "/M", 8);
    memcpy(target + length, "/L", 3);
    CHECK(FileRename("/L", target) == KERR_INVALID);
    CHECK(FileDelete(path) == 0 && FileRename("/L", target) == 0);
    deep_path(path, target, 8);
    return fat_check(FileStat(path, &st) == 0 && st.is_dir, __FILE__, __LINE__);
}

/* A rename that makes a path below it longer than 255 bytes is -4. At exactly 255 it is made. */
static bool long_renames(void)
{
    uint32_t length = 2;
    uint32_t i;

    memcpy(path, "/P", 3);
    CHECK(DirMake(path) == 0);
    for (i = 0; i < 6; i++) {
        path[length++] = '/';
        memcpy(path + length, LONG_NAME, 41);
        length += 40;
        CHECK(DirMake(path) == 0);
    }
    memcpy(path + length, "/F23456", 8);
    CHECK(fat_write_pattern(path, 20, 1) == 0 && strlen(path) == 255);
    CHECK(FileRename("/P", "/PQ") == KERR_INVALID && FileRename("/P", "/Q") == 0);
    path[1] = 'Q';
    memcpy(target, path, 256);
    memcpy(target + 255, "7", 2);
    CHECK(fat_holds(path, 20, 1) && FileRename(path, target) == KERR_INVALID);
    return true;
}

bool test_fat_limits(void)
{
    uint32_t before;

    CHECK(deep_moves());
    before = counter();
    CHECK(long_renames());
    return fat_check(counter() == before + 9, __FILE__, __LINE__);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
