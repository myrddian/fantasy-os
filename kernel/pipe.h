/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_PIPE_H
#define CONS32_PIPE_H

#include "kernel.h"

/* Binding and cleanup run under the scheduler lock. */
bool pipe_bindable(Task *owner, int32_t input, int32_t output);
void pipe_bind(Task *task, int32_t input, int32_t output);
void pipe_task_end(Task *task, int32_t code);
int32_t pipe_read(void);
bool pipe_ready(void);
void pipe_write(const uint8_t *bytes, uint32_t count, bool string);
typedef struct PipeFileState {
    uint32_t stamp;
    bool report_errors;
} PipeFileState;

int32_t pipe_prepare_file(int32_t input, const TaskArgs *args, PipeFileState **file);
PipeFileState *pipe_input_file(void);
void pipe_file_worker(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
