/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "pipe.h"
#include "fs.h"

#define OUTPUT_CHUNK 4096u

static int32_t open_output(const char *path, bool append, uint32_t *stamp)
{
    KPath resolved;
    KFileStat before;
    int32_t result = fs_begin(path, &resolved);

    if (result != 0) {
        return result;
    }
    result = fs_stat(&resolved, &before);
    if (result == 0 || result == KERR_NOT_FOUND) {
        *stamp = result == 0 ? before.stamp : 0;
        result = append ? fs_append_file(&resolved, NULL, 0, stamp) :
                          fs_write_file(&resolved, NULL, 0, stamp);
    }
    return fs_end(result);
}

int32_t PipeToFile(int32_t input, const char *path, bool append, bool report_errors)
{
    TaskArgs args;
    PipeFileState *file;
    int32_t result = args_measure(&args, path, NULL);

    if (result == 0) {
        result = pipe_prepare_file(input, &args, &file);
    }
    if (result == 0) {
        file->report_errors = report_errors;
        result = open_output(path, append, &file->stamp);
    }
    return result;
}

static int32_t append_output(const char *path, const uint8_t *bytes, uint32_t length, uint32_t *stamp)
{
    KPath resolved;
    int32_t result = fs_begin(path, &resolved);

    return result == 0 ? fs_end(fs_append_file(&resolved, bytes, length, stamp)) : result;
}

void pipe_file_worker(void)
{
    const char *path = TaskArgv(NULL)[0];
    PipeFileState *file = pipe_input_file();
    uint8_t bytes[OUTPUT_CHUNK];
    int32_t byte = 0;

    while (byte >= 0) {
        uint32_t length = 0;
        while (length < sizeof(bytes) && (byte = pipe_read()) >= 0) {
            bytes[length++] = (uint8_t)byte;
        }
        if (length != 0) {
            int32_t result = append_output(path, bytes, length, &file->stamp);
            if (result != 0) {
                if (file->report_errors) {
                    console_print("error: cannot redirect to '%s' (error %d)\n", path, result);
                }
                TaskExit(result);
                return;
            }
        }
    }
    TaskExit(0);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
