/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include <string.h>

/* The file calls on a disk image (spec/disk/fat-v2.md). The test kernel boots with an image that
 * tests/integration/kernel/fat.sh made from the system disk by putting /BIG.DAT, and the tests run
 * in order: fat.sh replays every change they make with cons32-disk and compares the image the
 * monitor saves with its own, byte for byte. A change here needs the same change there. File
 * data is pattern(seed, n), byte i being 'A' + (seed + i) % 26, which fat.sh makes as well. */

#define BUF_BYTES 4096u
#define SENTINEL 0x5Au

static uint8_t in[BUF_BYTES];
static uint8_t out[BUF_BYTES];

/* Two periods are written byte by byte and the rest copied from the start in doubling runs,
 * which stay word aligned, because a byte loop costs hundreds of clocks a byte. */
void fat_pattern(uint8_t *buf, uint32_t seed, uint32_t n)
{
    uint32_t done;

    for (done = 0; done < n && done < 2 * 26u; done++) {
        buf[done] = (uint8_t)('A' + (seed + done) % 26u);
    }
    while (done < n) {
        uint32_t run = n - done < done ? n - done : done;

        memcpy(buf + done, buf, run);
        done += run;
    }
}

bool fat_check(bool ok, const char *file, int line)
{
    if (!ok) {
        console_print("check failed: %s line %d\n", file, line);
    }
    return ok;
}

/* Writes pattern(seed, n) to path. */
int32_t fat_write_pattern(const char *path, uint32_t seed, uint32_t n)
{
    fat_pattern(in, seed, n);
    return FileWrite(path, in, n);
}

int32_t fat_append_pattern(const char *path, uint32_t seed, uint32_t n)
{
    fat_pattern(in, seed, n);
    return FileAppend(path, in, n);
}

/* The file at path holds exactly pattern(seed, n). */
bool fat_holds(const char *path, uint32_t seed, uint32_t n)
{
    fat_pattern(in, seed, n);
    return FileRead(path, out, BUF_BYTES) == (int32_t)n && memcmp(in, out, n) == 0;
}

/* DirList of path writes exactly want, count lines. */
bool fat_lists(const char *path, const char *want, int32_t count)
{
    return DirList(path, out, BUF_BYTES) == count && strcmp((const char *)out, want) == 0;
}

/* Write, append across clusters, an append to a missing name, a write over, delete and an
 * empty file. */
bool test_fat_files(void)
{
    CHECK(fat_write_pattern("/A.TXT", 0, 700) == 0);
    CHECK(fat_holds("/A.TXT", 0, 700));
    CHECK(fat_append_pattern("/a.txt", 1, 900) == 0);
    CHECK(FileSize("/A.TXT") == 1600);
    fat_pattern(in, 0, 700);
    fat_pattern(in + 700, 1, 900);
    CHECK(FileRead("/A.TXT", out, BUF_BYTES) == 1600 && memcmp(in, out, 1600) == 0);
    CHECK(FileAppend("/A.TXT", in, 0) == 0 && FileSize("/A.TXT") == 1600);
    CHECK(FileAppend("/E.TXT", in, 0) == 0 && FileSize("/E.TXT") == 0);
    CHECK(FileRead("/E.TXT", out, BUF_BYTES) == 0);
    CHECK(fat_append_pattern("/E.TXT", 2, 10) == 0 && fat_holds("/E.TXT", 2, 10));
    CHECK(fat_write_pattern("/A.TXT", 3, 300) == 0 && fat_holds("/A.TXT", 3, 300));
    CHECK(fat_write_pattern("/B.TXT", 4, 1100) == 0 && fat_holds("/B.TXT", 4, 1100));
    CHECK(FileDelete("/E.TXT") == 0 && FileSize("/E.TXT") == KERR_NOT_FOUND);
    CHECK(FileWrite("/Z.TXT", in, 0) == 0 && FileRead("/Z.TXT", out, BUF_BYTES) == 0);

    /* A short buffer gets the first max bytes, and the result is still the size. */
    memset(out, SENTINEL, BUF_BYTES);
    fat_pattern(in, 4, 10);
    CHECK(FileRead("/B.TXT", out, 10) == 1100 && memcmp(in, out, 10) == 0 && out[10] == SENTINEL);
    fat_pattern(in, 4, 1100);
    CHECK(FileReadAt("/B.TXT", out, 12, 508) == 1100 && memcmp(in + 508, out, 12) == 0);
    memset(out, SENTINEL, 12);
    CHECK(FileReadAt("/B.TXT", out, 10, 1098) == 1100 && memcmp(in + 1098, out, 2) == 0 &&
          out[2] == SENTINEL);
    CHECK(FileReadAt("/B.TXT", out, 10, 0xFFFFFFFFu) == 1100 && out[2] == SENTINEL);
    return true;
}

/* Nested directories, a directory that grows a cluster, slot reuse and listings. */
bool test_fat_dirs(void)
{
    char name[16];
    uint32_t i;

    CHECK(DirMake("/USR") == 0 && DirMake("/usr") == KERR_EXISTS);
    CHECK(DirMake("/USR/BIN") == 0 && DirMake("/USR/BIN/DEEP") == 0);
    CHECK(fat_write_pattern("/USR/BIN/DEEP/D.TXT", 5, 513) == 0);
    CHECK(fat_holds("/usr/bin/deep/d.txt", 5, 513));
    CHECK(FileDelete("/USR/BIN") == KERR_INVALID && FileDelete("/USR/BIN/DEEP") == KERR_INVALID);

    /* A cluster holds 8 entries: the first . and .. and 6 more, so F6 and F14 each extend /MANY. */
    CHECK(DirMake("/MANY") == 0);
    for (i = 0; i < 15; i++) {
        memset(name, 0, sizeof name);
        memcpy(name, "/MANY/F", 7);
        if (i < 10) {
            name[7] = (char)('0' + i);
        } else {
            name[7] = '1';
            name[8] = (char)('0' + i - 10);
        }
        CHECK(fat_write_pattern(name, i, 1) == 0);
    }
    CHECK(FileDelete("/MANY/F3") == 0 && fat_write_pattern("/MANY/G", 20, 5) == 0);
    CHECK(fat_lists("/MANY", "F0\nF1\nF2\nG\nF4\nF5\nF6\nF7\nF8\nF9\nF10\nF11\nF12\nF13\nF14\n",
                    15));
    CHECK(fat_lists("/",
                    "BIN/\nDEMO/\nMUSIC/\nLISP/\nREADME.TXT\nSYS/\nSRC/\n"
                    "HOME/\nWORK/\nBIG.DAT\nA.TXT\nZ.TXT\nB.TXT\nUSR/\nMANY/\n",
                    15));
    CHECK(fat_lists("/USR/BIN", "DEEP/\n", 1));
    CHECK(DirList("/", out, 10) == KERR_NO_SPACE);

    CHECK(DirMake("/TMP") == 0 && fat_lists("/TMP", "", 0) && FileDelete("/TMP") == 0);
    CHECK(DirList("/TMP", out, BUF_BYTES) == KERR_NOT_FOUND);
    return true;
}

static char seen[DIR_PATH_MAX];

static void child_directory(void)
{
    strcpy(seen, DirCurrent());
    DirChange("/MANY");
}

/* Relative paths, the lexical .., DirChange and DirCurrent, and a new task's directory. */
bool test_fat_paths(void)
{
    int32_t id;

    CHECK(strcmp(DirCurrent(), "/") == 0);
    CHECK(DirChange("/usr/bin") == 0 && strcmp(DirCurrent(), "/USR/BIN") == 0);
    CHECK(fat_write_pattern("REL.TXT", 6, 20) == 0 && fat_holds("../BIN/./REL.TXT", 6, 20));
    CHECK(fat_holds("/USR/BIN/REL.TXT", 6, 20));
    CHECK(DirMake("NEW") == 0 && DirChange("NEW") == 0);
    CHECK(strcmp(DirCurrent(), "/USR/BIN/NEW") == 0);
    CHECK(DirChange("..") == 0 && strcmp(DirCurrent(), "/USR/BIN") == 0);
    CHECK(DirChange("../../../..") == 0 && strcmp(DirCurrent(), "/") == 0);
    CHECK(DirChange("/B.TXT") == KERR_INVALID && DirChange("/NOPE") == KERR_NOT_FOUND);
    CHECK(strcmp(DirCurrent(), "/") == 0);

    /* .. is lexical: it drops the name before it, whatever that names. */
    CHECK(FileSize("/B.TXT/../A.TXT") == 300 && FileSize("/USR/..") == KERR_INVALID);
    CHECK(fat_write_pattern("/{}~^@-_.!#$", 7, 3) == 0 && fat_holds("/{}~^@-_.!#$", 7, 3));

    /* A new task starts in its parent's directory and changes only its own. */
    CHECK(DirChange("/USR") == 0);
    id = TaskSpawnFn(&child_directory, "cwd", TASK_SYSTEM, 0);
    CHECK(id > 0 && TaskWait(id) == 0);
    CHECK(strcmp(seen, "/USR") == 0 && strcmp(DirCurrent(), "/USR") == 0);
    CHECK(DirChange("/") == 0);
    return true;
}

#define RAM_TOP_LESS_256 ((uint8_t *)0x00FFFF00u)
#define WRAPS ((uint8_t *)0xFFFFFFF0u)

/* A buffer must lie in RAM. One that runs past 00FFFFFF, lies in the device range or wraps is
 * -4 before any change, so the file reads back as it was. */
static bool buffers_checked(void)
{
    CHECK(FileAppend("/A.TXT", RAM_TOP_LESS_256, 0x200) == KERR_INVALID);
    CHECK(FileWrite("/A.TXT", RAM_TOP_LESS_256, 0x200) == KERR_INVALID);
    CHECK(FileWrite("/A.TXT", (uint8_t *)CONS32_DISK_BUFFER, 0x10) == KERR_INVALID);
    CHECK(FileAppend("/NEW.TXT", WRAPS, 0x20) == KERR_INVALID);
    CHECK(FileRead("/A.TXT", RAM_TOP_LESS_256, 0x200) == KERR_INVALID);
    CHECK(DirList("/", WRAPS, 0x20) == KERR_INVALID);
    CHECK(fat_holds("/A.TXT", 3, 300) && FileSize("/NEW.TXT") == KERR_NOT_FOUND);
    return true;
}

/* Rejected calls change nothing, which the image comparison checks. */
bool test_fat_errors(void)
{
    CHECK(FileRead("/USR", out, BUF_BYTES) == KERR_INVALID);
    CHECK(FileRead("/NOPE.TXT", out, BUF_BYTES) == KERR_NOT_FOUND);
    CHECK(FileRead("/NOPE/X", out, BUF_BYTES) == KERR_NOT_FOUND);
    CHECK(FileRead("/A.TXT/X", out, BUF_BYTES) == KERR_INVALID);
    CHECK(fat_write_pattern("/USR", 0, 5) == KERR_INVALID);
    CHECK(fat_append_pattern("/USR", 0, 5) == KERR_INVALID);
    CHECK(fat_write_pattern("/NOPE/X.TXT", 0, 5) == KERR_NOT_FOUND);
    CHECK(FileWrite("/X.TXT", NULL, 5) == KERR_INVALID && FileSize(NULL) == KERR_INVALID);
    CHECK(DirList("/A.TXT", out, BUF_BYTES) == KERR_INVALID);
    CHECK(FileSize("/Abcdefghij0123456789Abcdefghij0123456789x") == KERR_INVALID);
    CHECK(FileSize("/Abcdefghij0123456789Abcdefghij0123456789") == KERR_NOT_FOUND);
    CHECK(FileSize("/A.") == KERR_NOT_FOUND && FileSize("/.A B.C.D") == KERR_NOT_FOUND);
    CHECK(FileSize("/A\x7F") == KERR_INVALID && FileSize("/A.TXT/X") == KERR_INVALID);
    CHECK(FileSize("/USR/") == KERR_INVALID && FileSize("//A.TXT") == KERR_INVALID);
    CHECK(FileSize("") == KERR_INVALID && FileSize("/\xC3\xA9") == KERR_INVALID);
    CHECK(fat_write_pattern("/USR/..", 0, 5) == KERR_INVALID && DirMake("/USR/.") == KERR_INVALID);
    CHECK(DirMake("/") == KERR_INVALID && FileDelete("/") == KERR_INVALID);
    CHECK(DirMake("/A.TXT") == KERR_EXISTS && DirMake("/NOPE/D") == KERR_NOT_FOUND);
    return buffers_checked();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
