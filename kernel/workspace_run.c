/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "workspace.h"
#include "fs.h"
#include "vcon.h"

#include <string.h>

#define RUN_ARGS_BYTES (WORKSPACE_DATA_BYTES - DIR_PATH_MAX)
#define RUN_MAX_MS 60000u

static Workspace *active_run;
static int32_t runner_id;

bool workspace_run_worker(int32_t id)
{
    return runner_id != 0 && runner_id == id;
}

static bool lisp_source(const char *path)
{
    const char *ext = strrchr(path, '.');
    return ext != NULL && strlen(ext) == 4 && (ext[1] | 0x20) == 'l' &&
           (ext[2] | 0x20) == 's' && (ext[3] | 0x20) == 'p';
}

static void save_log(Workspace *request, const VConsole *console, const uint8_t *bytes)
{
    KPath path;
    uint32_t version = request->log_expected;
    int32_t status = fs_begin(request->log_path, &path);
    if (status == 0) {
        status = workspace_in_scope(&path) && path.count > 1 ?
            fs_write_file(&path, bytes, console->capture_length, &version) : KERR_INVALID;
        status = fs_end(status);
    }
    request->log_result = status;
    request->log_version = status == 0 ? version : 0;
    request->log_length = console->capture_length;
    request->log_truncated = console->capture_truncated;
}

static void finish_output(Workspace *request, VConsole *console, bool timed_out, bool log, bool started)
{
    kernel_lock();
    const uint8_t *bytes = console->capture;
    console->capture = NULL;
    kernel_unlock();
    request->length = console->capture_length < WORKSPACE_DATA_BYTES ?
        console->capture_length : WORKSPACE_DATA_BYTES;
    bool clipped = request->length < console->capture_length || console->capture_truncated;
    request->version = (clipped ? WORK_RUN_TRUNCATED : 0u) | (timed_out ? WORK_RUN_TIMED_OUT : 0u);
    if (log) {
        memcpy(request->data, bytes, request->length);
        if (started) {
            save_log(request, console, bytes);
            request->version |= WORK_RUN_LOG;
        }
    }
}

static int32_t run_captured(Workspace *request, const char *path, const char *args, uint32_t length)
{
    bool log = request->check_version != 0;
    uint32_t storage = log ? PagesTake(WORKSPACE_LOG_BYTES / PAGE_SIZE) : 0;
    if (log && storage == 0) {
        return KERR_NO_SPACE;
    }
    int32_t console_id = ConCreate(0, 0);
    if (console_id < 0) {
        if (log) {
            PagesGive(storage);
        }
        return console_id;
    }
    ConChildren(console_id);
    kernel_lock();
    VConsole *console = vcon_get(console_id);
    sched_current()->vcon = console;
    console->capture = log ? (uint8_t *)storage : request->data;
    console->capture_capacity = log ? WORKSPACE_LOG_BYTES : WORKSPACE_DATA_BYTES;
    kernel_unlock();
    int32_t child = task_run_packed(path, args, length);
    bool timed_out = false;
    if (child >= 0) {
        request->size = (uint32_t)task_wait_timed(child, request->offset, &timed_out);
    }
    finish_output(request, console, timed_out, log, child >= 0);
    ConFree(console_id);
    if (log) {
        PagesGive(storage);
    }
    return child < 0 ? child : 0;
}

static int32_t run_program(Workspace *request)
{
    const char *path = request->path;
    char args[RUN_ARGS_BYTES + DIR_PATH_MAX];
    uint32_t prefix = 0;
    if (lisp_source(path)) {
        prefix = (uint32_t)strlen(path) + 1u;
        memcpy(args, path, prefix);
        path = "/BIN/LISP";
    }
    memcpy(args + prefix, request->data + DIR_PATH_MAX, request->count);
    return run_captured(request, path, args, prefix + request->count);
}

/* The session supervisor must remain able to reap or restart its own foreground task. */
static void run_task(void)
{
    Workspace *request = active_run;
    int32_t result = DirChange((const char *)request->data);
    if (result == 0) {
        result = run_program(request);
    }
    kernel_lock();
    runner_id = 0;
    request->result = result;
    request->state = WORK_DONE;
    TaskExit(0);
}

int32_t workspace_run_start(Workspace *request)
{
    if (request->path[0] != '/' || request->data[0] != '/' ||
        memchr(request->data, 0, DIR_PATH_MAX) == NULL || request->count > RUN_ARGS_BYTES ||
        (request->count != 0 && request->data[DIR_PATH_MAX + request->count - 1u] != 0) ||
        request->offset == 0 || request->offset > RUN_MAX_MS) {
        return KERR_INVALID;
    }
    if (request->check_version != 0) {
        KPath path;
        if (memchr(request->log_path, 0, DIR_PATH_MAX) == NULL || request->log_path[0] != '/' ||
            path_parse("/", request->log_path, &path) != 0 || !workspace_in_scope(&path) || path.count < 2) {
            return KERR_INVALID;
        }
    }
    kernel_lock();
    active_run = request;
    int32_t status = TaskSpawnFn(&run_task, "MCP-RUN", TASK_SYSTEM, 0);
    if (status >= 0) {
        runner_id = status;
    }
    kernel_unlock();
    return status < 0 ? status : 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
