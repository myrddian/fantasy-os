/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_WORKSPACE_H
#define CONS32_KERNEL_WORKSPACE_H

#include "kernel.h"

#define WORKSPACE_MAGIC 0x31575343u
#define WORKSPACE_VERSION 4u
#define WORKSPACE_UPLOAD_BYTES 262144u
#define WORKSPACE_DATA_BYTES 2048u
#define WORKSPACE_LIST_LIMIT 16u
#define WORKSPACE_ENTRY_BYTES 52u
#define WORKSPACE_LOG_BYTES 262144u

enum { WORK_RUN_TRUNCATED = 1u, WORK_RUN_TIMED_OUT = 2u, WORK_RUN_LOG = 4u };

enum { WORK_IDLE, WORK_REQUESTED, WORK_RUNNING, WORK_DONE };
enum { WORK_LIST = 1, WORK_READ, WORK_WRITE, WORK_STAT, WORK_MKDIR, WORK_RUN };

typedef struct Workspace {
    uint32_t magic;
    __shared uint32_t state;
    uint32_t operation;
    uint32_t offset;
    uint32_t count;
    uint32_t version;
    uint32_t check_version;
    int32_t result;
    uint32_t size;
    uint32_t length;
    char path[DIR_PATH_MAX];
    uint8_t data[WORKSPACE_DATA_BYTES];
    uint8_t upload[WORKSPACE_UPLOAD_BYTES];
    char log_path[DIR_PATH_MAX];
    uint32_t log_expected, log_version;
    int32_t log_result;
    uint32_t log_length, log_truncated;
} Workspace;

int32_t workspace_run_start(Workspace *request);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
