/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_SYS_H
#define CONS32_COMPILER_SYS_H

#include <stddef.h>

/*
 * The compiler's only door to the host. Every other compiler file stays inside the freestanding
 * subset, so the same sources can be built on CONS-32 against a different sys implementation.
 */

/* Returns the file's bytes in a malloc'd buffer with a NUL after the last byte, or NULL on error.
 * The caller releases it with free. *size excludes the terminator. */
char *sys_read_file(const char *path, size_t *size);

/* Writes size bytes to path, replacing it; the path "-" means standard output. data may be NULL
 * when size is 0. Returns 0 on success and nonzero on failure. */
int sys_write_file(const char *path, const void *data, size_t size);

/* Writes text to the diagnostic stream (standard error on the host), without adding a newline. */
void sys_diag(const char *text);

/* Returns the value of an environment variable, or NULL when it is unset. */
const char *sys_getenv(const char *name);

/* Ends the program with the given status. */
void sys_exit(int status);

/* Stores a file's change stamp in *stamp and returns 0, or returns nonzero when it is missing. On
 * CONS-32 the stamp is the FAT v2 change stamp, on the host the modification time in seconds,
 * truncated to 32 bits. A larger stamp is a later change. */
int sys_stamp(const char *path, unsigned int *stamp);

/* What sys_run returns for a program that could not be started at all. */
#define SYS_RUN_FAILED (-2147483647 - 1)

/* Runs argv[0] with the arguments argv[1] on, up to a NULL entry, waits for it and returns its
 * exit status (0 for success), or SYS_RUN_FAILED when it could not start. A name without a '/' is
 * looked up in /BIN and then /DEMO on CONS-32 and in PATH on the host (spec/tools/make-v1.md). */
int sys_run(char *const *argv);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
