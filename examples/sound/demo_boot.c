/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "demo_boot.h"

#include "../../kernel/kernel.h"

void sound_demo_boot(const char *program)
{
    int32_t id = TaskRun(program, TASK_INTERACTIVE);

    if (id < 0) {
        console_print("Could not start %s (%d)\n", program, id);
    } else {
        TaskForeground(id);
        TaskWait(id);
    }
    kernel_run_session();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
