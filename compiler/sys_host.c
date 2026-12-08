/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

/* posix_spawnp, waitpid and stat are POSIX, outside C99. */
#define _POSIX_C_SOURCE 200809L

#include "sys.h"

#include <errno.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>

extern char **environ;

#define READ_CHUNK 4096u

char *sys_read_file(const char *path, size_t *size)
{
    FILE *file = fopen(path, "rb");
    char *data = NULL;
    size_t used = 0;
    size_t capacity = 0;

    if (file == NULL) {
        return NULL;
    }
    for (;;) {
        char *grown;
        size_t got;

        if (capacity - used < READ_CHUNK + 1u) {
            capacity += capacity + READ_CHUNK + 1u;
            grown = realloc(data, capacity);
            if (grown == NULL) {
                free(data);
                fclose(file);
                return NULL;
            }
            data = grown;
        }
        got = fread(data + used, 1, capacity - used - 1u, file);
        used += got;
        if (got == 0) {
            break;
        }
    }
    if (ferror(file)) {
        free(data);
        fclose(file);
        return NULL;
    }
    fclose(file);
    data[used] = '\0';
    *size = used;
    return data;
}

int sys_write_file(const char *path, const void *data, size_t size)
{
    int to_stdout = strcmp(path, "-") == 0;
    FILE *file = to_stdout ? stdout : fopen(path, "wb");
    int failed;

    if (file == NULL) {
        return 1;
    }
    failed = size != 0 && fwrite(data, 1, size, file) != size;
    if ((to_stdout ? fflush(file) : fclose(file)) != 0) {
        failed = 1;
    }
    return failed;
}

void sys_diag(const char *text)
{
    fputs(text, stderr);
}

void sys_exit(int status)
{
    exit(status);
}

const char *sys_getenv(const char *name)
{
    return getenv(name);
}

int sys_stamp(const char *path, unsigned int *stamp)
{
    struct stat info;

    if (stat(path, &info) != 0) {
        return 1;
    }
    *stamp = (unsigned int)info.st_mtime;
    return 0;
}

int sys_run(char *const *argv)
{
    pid_t pid;
    int status;

    fflush(stdout);
    fflush(stderr);
    if (posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ) != 0) {
        return SYS_RUN_FAILED;
    }
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            return SYS_RUN_FAILED;
        }
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    return SYS_RUN_FAILED;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
