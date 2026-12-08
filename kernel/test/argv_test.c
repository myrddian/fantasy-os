/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include <string.h>

/* Program arguments and heap sizes (spec/abi/kernel-v1.md#programs). ARGV prints its arguments
 * and returns a hash of them, which these tests compute independently from the arguments they
 * expect it to see. kernel.sh checks the lines of test_load_argv. The edge cases run ARGVQ, the
 * same program printing nothing, so they leave the screen alone wherever they run. */

#define ARGV_PATH "/BIN/TST/ARGV"
#define QUIET_PATH "/BIN/TST/ARGVQ"
#define RAM_TAIL 16u /* the bytes from 00FFFFF0 to the end of RAM */
#define FNV_OFFSET 2166136261u
#define FNV_PRIME 16777619u
#define WORD_LENGTH 999u
#define HUGE_LENGTH 4200u
#define BIG_HEAP_PAGES 600u
#define ASKED_HEAP_PAGES 600u /* HEAPASK's __cc_heap_pages */
#define ARGS_PASSED 77

static char word_a[WORD_LENGTH + 1u];
static char word_b[WORD_LENGTH + 1u];
static char word_c[WORD_LENGTH + 1u];
static char long_args[3u * WORD_LENGTH + 6u];
static char huge_args[HUGE_LENGTH + 1u];

/* The exit code ARGV gives for these arguments: 32-bit FNV-1a over each with its NUL, seeded
 * with argc, cut to 31 bits. */
static int32_t argv_code(const char *const *argv, int32_t argc)
{
    uint32_t hash = FNV_OFFSET ^ (uint32_t)argc;
    int32_t i;

    for (i = 0; i < argc; i++) {
        const char *s = argv[i];

        do {
            hash = (hash ^ (uint8_t)*s) * FNV_PRIME;
        } while (*s++ != 0);
    }
    return (int32_t)(hash & 0x7FFFFFFFu);
}

static int32_t run_argv(const char *path, const char *args, uint32_t heap_pages)
{
    return TaskWait(TaskRunWith(path, args, TASK_INTERACTIVE, heap_pages));
}

/* No arguments, by TaskRun and by TaskRunWith with NULL, and "a  b   c": argv[0] is the path as
 * given and runs of spaces split the words. A main(void) program given arguments runs as
 * before. */
bool test_load_argv(void)
{
    static const char *const none[] = { ARGV_PATH };
    static const char *const three[] = { "/bin/tst/argv", "a", "b", "c" };
    LoadSnapshot before;

    load_snapshot(&before);
    CHECK(TaskWait(TaskRun(ARGV_PATH, TASK_INTERACTIVE)) == argv_code(none, 1));
    CHECK(run_argv("/bin/tst/argv", "a  b   c", 0) == argv_code(three, 4));
    CHECK(TaskWait(TaskRunWith("/BIN/TST/ARGS", "x y", TASK_INTERACTIVE, 0)) == ARGS_PASSED);
    return load_unchanged(&before);
}

static void fill(char *buf, char c, uint32_t n)
{
    memset(buf, c, n);
    buf[n] = 0;
}

/* " A  B C ": the three words with a leading, a doubled and a trailing space, 3,002 bytes. */
static void build_long_args(void)
{
    char *out = long_args;

    *out++ = ' ';
    memcpy(out, word_a, WORD_LENGTH);
    out += WORD_LENGTH;
    *out++ = ' ';
    *out++ = ' ';
    memcpy(out, word_b, WORD_LENGTH);
    out += WORD_LENGTH;
    *out++ = ' ';
    memcpy(out, word_c, WORD_LENGTH);
    out += WORD_LENGTH;
    *out++ = ' ';
    *out = 0;
}

/* An empty string and one of spaces give argc 1. 3,002 bytes of arguments, with leading,
 * trailing and doubled spaces, give their three words. The arguments lie in a run of their own,
 * not in the heap that the C library takes whole, so 4,200 bytes of them reach a program with a
 * 2-page heap intact. A task that was not run with arguments, such as this one, sees argc 0 and
 * an argv of one NULL. */
bool test_load_argv_edges(void)
{
    static const char *const none[] = { QUIET_PATH };
    static const char *const one[] = { QUIET_PATH, "a" };
    const char *huge[2];
    const char *words[4];
    LoadSnapshot before;
    int32_t argc = -1;
    char **argv;

    fill(word_a, 'a', WORD_LENGTH);
    fill(word_b, 'b', WORD_LENGTH);
    fill(word_c, 'c', WORD_LENGTH);
    build_long_args();
    words[0] = QUIET_PATH;
    words[1] = word_a;
    words[2] = word_b;
    words[3] = word_c;
    fill(huge_args, 'z', HUGE_LENGTH);
    huge[0] = QUIET_PATH;
    huge[1] = huge_args;
    load_snapshot(&before);
    CHECK(strlen(long_args) == 3002u);
    CHECK(run_argv(QUIET_PATH, "", 0) == argv_code(none, 1));
    CHECK(run_argv(QUIET_PATH, "      ", 0) == argv_code(none, 1));
    CHECK(run_argv(QUIET_PATH, long_args, 0) == argv_code(words, 4));
    CHECK(run_argv(QUIET_PATH, "a", 2) == argv_code(one, 2));
    CHECK(run_argv(QUIET_PATH, huge_args, 2) == argv_code(huge, 2));
    CHECK(TaskRunWith(NULL, "a", TASK_INTERACTIVE, 0) == KERR_INVALID);
    argv = TaskArgv(&argc);
    CHECK(argc == 0 && argv != NULL && argv[0] == NULL);
    return load_unchanged(&before);
}

/* Strings the kernel may not read are -4 before anything is taken: one past the end of RAM, and
 * one in the last 16 bytes of RAM with no NUL before the end. Those bytes are the top of stack
 * slot 63, so task 63 must not exist, and they are put back. */
bool test_load_argv_pointers(void)
{
    char *tail = (char *)(RAM_END - RAM_TAIL);
    char saved[RAM_TAIL];
    LoadSnapshot before;
    bool ok;

    CHECK(kernel_task_table[SLOT_COUNT - 1u].state == TASK_FREE);
    load_snapshot(&before);
    CHECK(TaskRunWith(QUIET_PATH, (const char *)RAM_END, TASK_INTERACTIVE, 0) == KERR_INVALID);
    CHECK(TaskRunWith((const char *)RAM_END, NULL, TASK_INTERACTIVE, 0) == KERR_INVALID);
    kernel_lock();
    memcpy(saved, tail, RAM_TAIL);
    memset(tail, 'x', RAM_TAIL);
    kernel_unlock();
    ok = TaskRunWith(QUIET_PATH, tail, TASK_INTERACTIVE, 0) == KERR_INVALID &&
         TaskRunWith(tail, NULL, TASK_INTERACTIVE, 0) == KERR_INVALID;
    kernel_lock();
    memcpy(tail, saved, RAM_TAIL);
    kernel_unlock();
    CHECK(ok);
    return load_unchanged(&before);
}

/* BIGHEAP's 2,000,000-byte malloc works in the default heap, as a run of its own, and in one of
 * 600 pages. A heap larger than the pool is -3 with nothing left behind. */
bool test_load_heap_sizes(void)
{
    LoadSnapshot before;
    int32_t id;

    load_snapshot(&before);
    CHECK(TaskWait(TaskRun("/BIN/TST/BIGHEAP", TASK_INTERACTIVE)) == 0);
    id = TaskRunWith("/BIN/TST/BIGHEAP", NULL, TASK_INTERACTIVE, BIG_HEAP_PAGES);
    CHECK(id > 0 && kernel_task_table[id].heap_pages == BIG_HEAP_PAGES);
    CHECK(TaskWait(id) == 0);
    CHECK(TaskRunWith("/BIN/TST/BIGHEAP", NULL, TASK_INTERACTIVE, pool_pages() + 1u) == KERR_NO_SPACE);
    return load_unchanged(&before);
}

/* HEAPASK asks for 600 pages with __cc_heap_pages, so TaskRun gives it them and its big malloc
 * works. A caller's larger heap wins, a smaller one or 0 gives the request, and HEAPHUGE's request
 * above the pool is -3 with nothing left behind. */
bool test_load_heap_request(void)
{
    LoadSnapshot before;
    int32_t id;

    load_snapshot(&before);
    id = TaskRun("/BIN/TST/HEAPASK", TASK_INTERACTIVE);
    CHECK(id > 0 && kernel_task_table[id].heap_pages == ASKED_HEAP_PAGES);
    CHECK(TaskWait(id) == 0);
    id = TaskRunWith("/BIN/TST/HEAPASK", NULL, TASK_INTERACTIVE, ASKED_HEAP_PAGES + 1u);
    CHECK(id > 0 && kernel_task_table[id].heap_pages == ASKED_HEAP_PAGES + 1u);
    CHECK(TaskWait(id) == 0);
    id = TaskRunWith("/BIN/TST/HEAPASK", NULL, TASK_INTERACTIVE, DEFAULT_HEAP_PAGES + 1u);
    CHECK(id > 0 && kernel_task_table[id].heap_pages == ASKED_HEAP_PAGES);
    CHECK(TaskWait(id) == 0);
    CHECK(TaskRun("/BIN/TST/HEAPHUGE", TASK_INTERACTIVE) == KERR_NO_SPACE);
    CHECK(TaskRunWith("/BIN/TST/HEAPHUGE", NULL, TASK_INTERACTIVE, 1u) == KERR_NO_SPACE);
    return load_unchanged(&before);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
