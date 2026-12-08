/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The task commands: run, ps and kill.
#include "shell.h"

#define TASK_COUNT 64

U8 *state_names[] = { "free", "ready", "running", "blocked", "sleeping", "held" };
U8 *priority_names[] = { "system", "interactive", "background" };

// Where a bare name is looked up, in order.
U8 *program_dirs[] = { "/BIN/", "/DEMO/", "" };

#define PROGRAM_DIR_COUNT (sizeof(program_dirs) / sizeof(program_dirs[0]))

// Joins a directory and a name into path. Returns false when the result does not fit.
static Bool JoinPath(U8 *dir, U8 *name, U8 *path, U32 size)
{
    U32 dir_length = strlen(dir);
    U32 length = strlen(name);

    if (dir_length + length >= size) {
        return false;
    }
    memcpy(path, dir, dir_length);
    memcpy(path + dir_length, name, length + 1);
    return true;
}

// Explicit paths are used as given. Bare names try the system, demo, then current directory.
static I32 ProgramPath(U8 *name, U8 *path, U32 size)
{
    U32 i;

    if (strchr(name, '/') != NULL) {
        return JoinPath("", name, path, size) ? 0 : KERR_INVALID;
    }
    for (i = 0; i < PROGRAM_DIR_COUNT; i++) {
        if (!JoinPath(program_dirs[i], name, path, size)) {
            return KERR_INVALID;
        }
        if (FileSize(path) >= 0) {
            return 0;
        }
    }
    return KERR_NOT_FOUND;
}

static Bool LispSource(const U8 *path)
{
    const U8 *ext = strrchr(path, '.');
    return ext != NULL && strlen(ext) == 4 && (ext[1] | 0x20) == 'l' &&
           (ext[2] | 0x20) == 's' && (ext[3] | 0x20) == 'p';
}

static I32 LaunchProgram(I32 argc, U8 **argv, Bool background, Bool explicit,
                         I32 input, I32 output)
{
    U8 path[LINE_MAX + 8];
    Bool lisp = LispSource(argv[0]);
    I32 id = lisp ? ProgramPath("/BIN/LISP", path, sizeof(path)) :
        ProgramPath(argv[0], path, sizeof(path));

    if (id == KERR_NOT_FOUND) {
        if (explicit) {
            "error: cannot run '%s': not found in /BIN, /DEMO or the current directory\n", argv[0];
        } else {
            "error: unknown command '%s'; type help for the list\n", argv[0];
        }
        return id;
    }
    if (id < 0) {
        Fail("run", argv[0], id);
        return id;
    }
    I32 first = lisp ? 0 : 1;
    const U8 *args = NULL;
    U32 length = 0;
    if (first < argc) {
        args = argv[first];
        length = argv[argc - 1] - args + strlen(argv[argc - 1]) + 1;
    }
    id = TaskRunArgs(path, args, length, background ? TASK_BACKGROUND : TASK_INTERACTIVE, input, output);
    if (id < 0) {
        Fail("run", path, id);
    }
    return id;
}

static U0 RunCommand(I32 argc, U8 **argv, Bool explicit, Bool background)
{
    I32 id = LaunchProgram(background ? argc - 1 : argc, argv, background, explicit, 0, 0);
    if (id < 0) {
        return;
    }
    if (background) {
        "task %d started\n", id;
        return;
    }
    TaskForeground(id);
    I32 code = TaskWait(id);
    TaskForeground(TaskId);
    if (explicit || code != 0) {
        "exit %d\n", code;
    }
}

static U0 CmdMem(I32 argc, U8 **argv)
{
    U8 *args[1] = {"/BIN/MEM"};

    RunCommand(1, args, true, false);
}

// One line per live task: id, state, priority, name and heap pages.
static U0 CmdPs(I32 argc, U8 **argv)
{
    KTaskInfo info;
    I32 id;

    "ID STATE    PRIORITY    NAME            PAGES\n";
    for (id = 0; id < TASK_COUNT; id++) {
        if (TaskInfo(id, &info) == 0) {
            "%2d %-8s %-11s %-15s %u\n", id, state_names[info.state], priority_names[info.priority],
                info.name, info.heap_pages;
        }
    }
}

static U0 CmdKill(I32 argc, U8 **argv)
{
    I32 id;
    I32 result;

    if (!ParseDecimal(argv[1], &id)) {
        BadArgument(argv[0], argv[1], "a task id");
        return;
    }
    result = TaskKill(id);
    if (result == KERR_INVALID) {
        "error: task %d is the %s task; it cannot be killed\n", id, id == 0 ? "idle" : "kernel";
    } else if (result < 0) {
        "error: no task %d\n", id;
    } else {
        "killed task %d\n", id;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
