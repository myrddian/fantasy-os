/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sys.h"

#include <stdlib.h>

/*
 * The portability layer for a compiler image running on CONS-32 before the machine has a file
 * system. Every entry point aborts, which halts with TOS 0xDEADBEEF, so the self-check can prove
 * that the self-compiled image loads, starts and reaches its first host request.
 */

char *sys_read_file(const char *path, size_t *size)
{
    (void)path;
    (void)size;
    abort();
    return NULL;
}

int sys_write_file(const char *path, const void *data, size_t size)
{
    (void)path;
    (void)data;
    (void)size;
    abort();
    return 1;
}

void sys_diag(const char *text)
{
    (void)text;
    abort();
}

const char *sys_getenv(const char *name)
{
    (void)name;
    abort();
    return NULL;
}

void sys_exit(int status)
{
    (void)status;
    abort();
}

int sys_stamp(const char *path, unsigned int *stamp)
{
    (void)path;
    (void)stamp;
    abort();
    return 1;
}

int sys_run(char *const *argv)
{
    (void)argv;
    abort();
    return SYS_RUN_FAILED;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
