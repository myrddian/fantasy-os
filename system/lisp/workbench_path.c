/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "workbench.h"

#include <kernel.h>
#include <string.h>

/* A lexical FAT path can temporarily hold 16 names of up to 40 bytes each. */
#define FAT_PATH_SCRATCH_BYTES (16u * 41u + 1u)

/* Keep the spelling from the command, but make locations independent of the working directory. */
bool lisp_workbench_path(const char *path, char *absolute)
{
    char normalized[FAT_PATH_SCRATCH_BYTES];
    uint32_t length = 1;
    normalized[0] = '/';
    if (path[0] == '/') {
        path++;
    } else {
        const char *current = DirCurrent();
        length = (uint32_t)strlen(current);
        memcpy(normalized, current, length);
    }
    while (*path != 0) {
        const char *end = path;
        while (*end != 0 && *end != '/') {
            end++;
        }
        uint32_t count = (uint32_t)(end - path);
        if (count == 2u && path[0] == '.' && path[1] == '.') {
            while (length > 1 && normalized[--length] != '/') {
            }
        } else if (count != 0 && !(count == 1u && path[0] == '.')) {
            uint32_t separator = length > 1 ? 1u : 0u;
            if (count >= sizeof(normalized) - length - separator) {
                return false;
            }
            if (separator != 0) {
                normalized[length++] = '/';
            }
            memcpy(normalized + length, path, count);
            length += count;
        }
        path = end + (*end == '/');
    }
    if (length >= LISP_PATH_BYTES) {
        return false;
    }
    memcpy(absolute, normalized, length);
    absolute[length] = 0;
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
