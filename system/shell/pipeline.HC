/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Text pipelines link foreground program tasks using bounded kernel streams.

static Bool PreparePipeline(class ShellLine *line, I32 count)
{
    for (I32 i = 0; i < count; i++) {
        class ShellStage *stage = &line->stages[i];
        if (stage->argc > 0) {
            class Command *builtin = LookupCommand(line->argv[stage->first]);
            if (builtin != NULL && builtin->run == NULL) {
                stage->argc--;
                stage->first++;
            }
        }
        if (stage->argc == 0 || stage->background) {
            "error: a pipeline needs a foreground program at each stage\n";
            return false;
        }
    }
    return true;
}

static I32 WaitPipeline(I32 *pipes, I32 links, const U8 *output)
{
    I32 code = 0;
    for (I32 i = 1; i <= links; i++) {
        code = PipeWait(pipes[i], false);
    }
    if (output == NULL) {
        code = PipeWait(pipes[links], true);
    } else {
        I32 result = WaitOutput(pipes[links], output);
        if (result != 0 && code == 0) {
            code = 1;
        }
    }
    return code;
}

static U0 RunPipeline(class ShellLine *line, I32 count, Bool explicit)
{
    I32 pipes[PIPE_STAGES + 1] = {0};
    I32 first = 0;
    I32 last_link = line->output != NULL ? count : count - 1;
    I32 links, started;

    if (count > 1 && line->background) {
        "error: a pipeline needs a foreground program at each stage\n";
        return;
    }
    if (!PreparePipeline(line, count)) {
        return;
    }
    for (links = 1; links <= last_link; links++) {
        pipes[links] = PipeCreate();
        if (pipes[links] < 0) {
            "error: cannot create pipeline: %s\n", ErrorText(pipes[links]);
            break;
        }
    }
    for (started = 0; links > last_link && started < count; started++) {
        class ShellStage *stage = &line->stages[started];
        I32 task = LaunchProgram(stage->argc, line->argv + stage->first, line->background, count > 1 || explicit,
                                 pipes[started], pipes[started + 1]);
        if (task < 0) {
            break;
        }
        if (started == 0) {
            first = task;
        }
    }
    if (started == count && (line->output == NULL || OpenOutput(pipes[last_link], line))) {
        if (!line->background) {
            TaskForeground(first);
        }
        PipeStart();
        if (line->background) {
            "task %d started\n", first;
        } else {
            I32 code = WaitPipeline(pipes, last_link, line->output);
            TaskForeground(TaskId);
            if (code != 0 || explicit) {
                "exit %d\n", code;
            }
        }
    }
    for (I32 i = 1; i < links; i++) {
        PipeClose(pipes[i]);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
