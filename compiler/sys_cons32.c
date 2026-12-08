/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sys.h"

#include <cons32.h>
#include <kernel.h>
#include <stdlib.h>
#include <string.h>

/*
 * The portability layer for the compiler's tools running as CONS-32 programs (ADR 0015): files
 * through the kernel's file calls, relative to the task's current directory, the console for
 * standard output and diagnostics, and programs through TaskRunWith and TaskWait. Like
 * sys_host.c it is the one file of its build that reaches outside the compiler's library subset.
 */

char *sys_read_file(const char *path, size_t *size)
{
    int32_t length = FileSize(path);
    int32_t got;
    char *data;

    if (length < 0) {
        return NULL;
    }
    data = malloc((size_t)length + 1u);
    if (data == NULL) {
        return NULL;
    }
    got = FileRead(path, (uint8_t *)data, (uint32_t)length);
    if (got < 0) {
        free(data);
        return NULL;
    }
    /* A file that shrank since FileSize gives only its new bytes. */
    if (got < length) {
        length = got;
    }
    data[length] = '\0';
    *size = (size_t)length;
    return data;
}

int sys_write_file(const char *path, const void *data, size_t size)
{
    const char *bytes = data;
    size_t i;

    if (strcmp(path, "-") != 0) {
        return FileWrite(path, (uint8_t *)bytes, (uint32_t)size) != 0;
    }
    for (i = 0; i < size; i++) {
        cons32_putc(bytes[i]);
    }
    return 0;
}

void sys_diag(const char *text)
{
    Print("%s", text);
}

const char *sys_getenv(const char *name)
{
    (void)name;
    return NULL;
}

void sys_exit(int status)
{
    exit(status);
}

int sys_stamp(const char *path, unsigned int *stamp)
{
    KFileStat info;

    if (FileStat(path, &info) != 0) {
        return 1;
    }
    *stamp = info.stamp;
    return 0;
}

/* The longest bare program name, a FAT v2 name (spec/disk/fat-v2.md). */
#define NAME_MAX_BYTES 40u

/* The file a command's first word runs, as the shell finds it (spec/abi/kernel-v1.md#shell): a
 * word with a '/' as given, a bare name in /BIN and then in /DEMO. NULL when none exists. */
static const char *program_path(const char *name, char *path)
{
    static const char *const dirs[2] = { "/BIN/", "/DEMO/" };
    size_t length = strlen(name);
    int i;

    if (strchr(name, '/') != NULL) {
        return name;
    }
    if (length == 0 || length > NAME_MAX_BYTES) {
        return NULL;
    }
    for (i = 0; i < 2; i++) {
        KFileStat info;
        size_t dir = strlen(dirs[i]);

        memcpy(path, dirs[i], dir);
        memcpy(path + dir, name, length + 1u);
        if (FileStat(path, &info) == 0 && !info.is_dir) {
            return path;
        }
    }
    return NULL;
}

/* argv[1] on joined by single spaces, as TaskRunWith takes them, in a malloc'd string. */
static char *join_arguments(char *const *argv)
{
    size_t total = 1;
    size_t used = 0;
    char *text;
    int i;

    for (i = 1; argv[i] != NULL; i++) {
        total += strlen(argv[i]) + 1u;
    }
    text = malloc(total);
    if (text == NULL) {
        return NULL;
    }
    for (i = 1; argv[i] != NULL; i++) {
        size_t length = strlen(argv[i]);

        if (used != 0) {
            text[used] = ' ';
            used++;
        }
        memcpy(text + used, argv[i], length);
        used += length;
    }
    text[used] = '\0';
    return text;
}

/* Says why TaskRunWith could not start file: its code and the meaning of the kernel's error codes
 * (spec/abi/kernel-v1.md#errors), so that a caller's "cannot run" has a reason. */
static void run_failed(const char *file, int32_t code)
{
    static const char *const reasons[10] = {
        "-1 (not found)",      "-2 (already exists)", "-3 (no room)",
        "-4 (not valid)",      "-5 (disk error)",     "-6 (busy)",
        "-7 (too many tasks)", "-8 (corrupt)",        "-9 (not a program)",
        "-10 (unresolved symbol)",
    };

    sys_diag("TaskRunWith ");
    sys_diag(file);
    sys_diag(": ");
    if (code <= -1 && code >= -10) {
        sys_diag(reasons[-code - 1]);
    } else {
        sys_diag("failed");
    }
    sys_diag("\n");
}

/* The program runs at the caller's priority, with heap 0 so that its own request applies. */
int sys_run(char *const *argv)
{
    char path[NAME_MAX_BYTES + 8u];
    const char *file = program_path(argv[0], path);
    int32_t priority = TASK_INTERACTIVE;
    KTaskInfo self;
    char *arguments;
    int32_t id;

    if (file == NULL) {
        return SYS_RUN_FAILED;
    }
    arguments = join_arguments(argv);
    if (arguments == NULL) {
        return SYS_RUN_FAILED;
    }
    if (TaskInfo(TaskId(), &self) == 0) {
        priority = (int32_t)self.priority;
    }
    id = TaskRunWith(file, arguments, priority, 0u);
    free(arguments);
    if (id < 0) {
        run_failed(file, id);
        return SYS_RUN_FAILED;
    }
    return TaskWait(id);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
