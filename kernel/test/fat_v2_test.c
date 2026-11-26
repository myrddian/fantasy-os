#include "test.h"

#include <string.h>

#include "../fs.h"

/* FAT v2 names, FileStat and FileRename (spec/disk/fat-v2.md). They run after fat_test.c's tests
 * in the sequence that tests/integration/kernel/fat.sh replays, so a change here needs the same
 * change there. A rejected call changes nothing, the counter included, which the tests check by
 * reading the counter back and the image comparison checks again. */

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

    CHECK(FileRename("/V2/Mixed.Case", "/SYS/BIN/moved.txt") == 0);
    CHECK(stat_is("/SYS/BIN/MOVED.TXT", 15, false, next));
    CHECK(FileSize("/V2/Mixed.Case") == KERR_NOT_FOUND);
    fat_pattern(data, 16, 10);
    fat_pattern(data + 10, 17, 5);
    CHECK(FileRead("/sys/bin/moved.txt", boot.bytes, SECTOR_BYTES) == 15);
    CHECK(memcmp(boot.bytes, data, 15) == 0);
    CHECK(FileRename(NAME_40_UPPER, "/V2/Short") == 0 && fat_holds("/V2/SHORT", 14, 40));
    CHECK(FileRename("/SYS/BIN/NEW", "/V2/Newer") == 0);
    CHECK(stat_is("/V2/Newer", 0, true, next + 2));
    CHECK(DirChange("/V2/Newer") == 0 && fat_write_pattern("Inside", 18, 3) == 0);
    CHECK(DirChange("/") == 0 && fat_lists("/V2", "Newer/\nShort\n", 2));
    return fat_check(fat_lists("/V2/Newer", "Inside\n", 1), __FILE__, __LINE__);
}

/* Rejected renames: an existing destination in any case, a directory into itself, missing
 * names, a file on the way, the root, . and .., and bad names and paths. */
static bool rename_errors(void)
{
    uint32_t before = counter();

    CHECK(FileRename("/B.TXT", "/a.txt") == KERR_EXISTS);
    CHECK(FileRename("/B.TXT", "/b.txt") == KERR_EXISTS);
    CHECK(FileRename("/SYS", "/SYS") == KERR_EXISTS);
    CHECK(FileRename("/SYS", "/SYS/BIN/X") == KERR_INVALID);
    CHECK(FileRename("/sys", "/SYS/NOPE/X") == KERR_INVALID);
    CHECK(FileRename("/NOPE", "/X") == KERR_NOT_FOUND);
    CHECK(FileRename("/B.TXT", "/NOPE/X") == KERR_NOT_FOUND);
    CHECK(FileRename("/B.TXT", "/A.TXT/X") == KERR_INVALID);
    CHECK(FileRename("/A.TXT/X", "/X") == KERR_INVALID);
    CHECK(FileRename("/", "/X") == KERR_INVALID && FileRename("/B.TXT", "/") == KERR_INVALID);
    CHECK(FileRename("/B.TXT", "/SYS/..") == KERR_INVALID);
    CHECK(FileRename("/B.TXT", NAME_41) == KERR_INVALID);
    CHECK(FileRename(NULL, "/X") == KERR_INVALID && FileRename("/B.TXT", NULL) == KERR_INVALID);
    CHECK(FileRename("/B.TXT", "") == KERR_INVALID && FileSize("/B.TXT") == 1100);
    return fat_check(counter() == before, __FILE__, __LINE__);
}

bool test_fat_rename(void)
{
    return renames() && rename_errors();
}
