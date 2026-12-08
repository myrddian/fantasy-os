/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "make.h"

#include "sys.h"

/* Running a target's commands: each is printed as it was stored, then run directly with
 * sys_run, without a shell (spec/tools/make-v1.md#running-commands). */

static void fail_status(const Target *t, int status)
{
    char number[12];

    make_decimal(status, number);
    make_fail(NULL, t->name, ": command failed (", number, ")", NULL);
}

void run_commands(Make *m, const Target *t)
{
    static char *argv[MAKE_WORDS_MAX + 1];
    const Rule *rule = &m->rules[t->rule];
    int i;

    for (i = 0; i < rule->command_count; i++) {
        const char *command = rule->commands[i];
        Buffer line;
        int count;
        int status;

        buf_init(&line);
        buf_puts(&line, command);
        buf_putc(&line, '\n');
        make_print(line.data);
        buf_free(&line);
        count = words_split(command, argv, MAKE_WORDS_MAX);
        argv[count] = NULL;
        m->commands_run++;
        status = sys_run(argv);
        if (status == SYS_RUN_FAILED) {
            make_fail(NULL, t->name, ": cannot run '", argv[0], "'", NULL);
        }
        if (status != 0) {
            fail_status(t, status);
        }
        words_free(argv, count);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
