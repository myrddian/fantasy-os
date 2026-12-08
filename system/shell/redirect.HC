/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Keep the shell's diagnostics and exit status on the console.
static Bool OpenOutput(I32 pipe, class ShellLine *line)
{
    I32 result = PipeToFile(pipe, line->output, line->append, line->background);
    if (result != 0) {
        Fail("redirect to", line->output, result);
    }
    return result == 0;
}

static I32 WaitOutput(I32 pipe, const U8 *path)
{
    I32 result = PipeWait(pipe, true);
    if (result == KERR_BUSY) {
        "error: output file '%s' changed during redirection\n", path;
    } else if (result != 0) {
        Fail("redirect to", path, result);
    }
    return result;
}

static U0 RedirectBuiltin(class ShellLine *line, class Command *command, I32 argc, U8 **argv)
{
    if (line->background) {
        "error: background redirection needs an executable\n";
        return;
    }
    I32 pipe = PipeCreate();
    if (pipe < 0) {
        Fail("redirect to", line->output, pipe);
        return;
    }
    if (OpenOutput(pipe, line)) {
        I32 result = PipeOutput(pipe);
        if (result == 0) {
            PipeStart();
            command->run(argc, argv);
            PipeOutput(0);
            WaitOutput(pipe, line->output);
        } else {
            Fail("redirect to", line->output, result);
        }
    }
    PipeClose(pipe);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
