/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

#include <string.h>

/* Program arguments (spec/abi/kernel-v2.md#programs). TaskRunWith's path and argument string go
 * into a run of the new task's own, apart from its heap, which the C library takes whole: argv,
 * argc + 1 words, then the path and the words of the arguments, each with its NUL. The arguments
 * split at runs of spaces, so leading, trailing and repeated spaces make no empty words, and there
 * is no quoting. argv[0] is the path and argv[argc] is NULL.
 *
 * Both strings are the caller's memory. args_measure checks them before anything is taken: each
 * must start in RAM and have its NUL in RAM, found by a scan that never reads at or past RAM_SIZE,
 * as the device range has side effects. It runs without the lock, so under the lock args_place
 * only copies the measured bytes into a run that was already taken, and nothing it reads can
 * trap. */

/* The length of the string at s, or -4 when it does not start in RAM or has no NUL there. */
static int32_t measure(const char *s, uint32_t *length)
{
    uint32_t base = (uint32_t)s;
    uint32_t n;

    if (s == NULL || base >= RAM_END) {
        return KERR_INVALID;
    }
    for (n = 0; n < RAM_END - base; n++) {
        if (s[n] == 0) {
            *length = n;
            return 0;
        }
    }
    return KERR_INVALID;
}

/* The number of words in the length bytes at s. */
static uint32_t count_words(const char *s, uint32_t length)
{
    uint32_t count = 0;
    uint32_t i;

    for (i = 0; i < length; i++) {
        if (s[i] != ' ' && (i + 1u == length || s[i + 1u] == ' ')) {
            count++;
        }
    }
    return count;
}

/* Checks and measures path and args, NULL for none, into out. Returns 0, or -4 for a path that
 * is NULL or either string not wholly in RAM. Reads only RAM and changes nothing else. */
int32_t args_measure(TaskArgs *out, const char *path, const char *args)
{
    out->path = path;
    out->args = args;
    out->args_length = 0;
    out->packed = false;
    if (measure(path, &out->path_length) != 0) {
        return KERR_INVALID;
    }
    if (args != NULL && measure(args, &out->args_length) != 0) {
        return KERR_INVALID;
    }
    out->argc = 1u + count_words(args, out->args_length);
    return 0;
}

/* Packed launcher arguments hold one terminated string per argument, including empty ones. */
int32_t args_measure_packed(TaskArgs *out, const char *path, const char *args, uint32_t length)
{
    if (measure(path, &out->path_length) != 0 || fs_check_buffer(args, length) != 0 ||
        (length != 0 && args[length - 1u] != 0)) {
        return KERR_INVALID;
    }
    out->path = path;
    out->args = args;
    out->args_length = length;
    out->packed = true;
    out->argc = 1;
    for (uint32_t i = 0; i < length; i++) {
        if (args[i] == 0) {
            out->argc++;
        }
    }
    return 0;
}

/* Copies the words of the length bytes at s to out, each with its NUL, pointing argv entries at
 * them, at most max words, and returns how many. The bounds hold even if the caller's string
 * changed since it was measured. */
static uint32_t split(const char *s, uint32_t length, char *out, char **argv, uint32_t max)
{
    uint32_t count = 0;
    uint32_t i = 0;

    while (i < length && count < max) {
        if (s[i] == ' ') {
            i++;
            continue;
        }
        argv[count++] = out;
        while (i < length && s[i] != ' ' && s[i] != 0) {
            *out++ = s[i++];
        }
        *out++ = 0;
        if (i < length && s[i] == 0) {
            break;
        }
    }
    return count;
}

/* The bytes that measured args take: the argv table and both strings with their NULs. */
uint32_t args_bytes(const TaskArgs *args)
{
    return (args->argc + 1u) * (uint32_t)sizeof(char *) + args->path_length + 1u +
           args->args_length + 1u;
}

static uint32_t place_packed(const TaskArgs *args, char *text, char **argv)
{
    uint32_t count = 0;
    char *word = text;

    if (args->args_length == 0) {
        return 0;
    }
    memcpy(text, args->args, args->args_length);
    for (uint32_t i = 0; i < args->args_length && count < args->argc - 1u; i++) {
        if (text[i] == 0) {
            argv[count++] = word;
            word = &text[i + 1u];
        }
    }
    return count;
}

/* Places measured args at at, which holds args_bytes of them, or records none for NULL. Called
 * with the lock held, before the task runs. */
void args_place(Task *task, const TaskArgs *args, void *at)
{
    uint32_t argc;
    char **argv = at;

    if (args == NULL) {
        task->argv = NULL;
        task->argc = 0;
        return;
    }
    argv[0] = (char *)(argv + args->argc + 1u);
    memcpy(argv[0], args->path, args->path_length);
    argv[0][args->path_length] = 0;
    char *text = argv[0] + args->path_length + 1u;
    argc = 1u + (args->packed ? place_packed(args, text, argv + 1) :
                 split(args->args, args->args_length, text, argv + 1, args->argc - 1u));
    argv[argc] = NULL;
    task->argv = argv;
    task->argc = (int32_t)argc;
}

/* The caller's arguments: argc through argc unless it is NULL, and argv. A task that is no
 * program gets an argv of one NULL entry of its own, set again on every call. */
char **TaskArgv(int32_t *argc)
{
    Task *self = sched_current();

    if (argc != NULL) {
        *argc = self->argv != NULL ? self->argc : 0;
    }
    if (self->argv != NULL) {
        return self->argv;
    }
    self->no_args = NULL;
    return &self->no_args;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
