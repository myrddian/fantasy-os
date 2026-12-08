/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../../kernel/kernel.h"

void KernelMain(void)
{
    int32_t id = TaskRun("/DEMO/COPBLIT", TASK_INTERACTIVE);

    if (id < 0) {
        console_print("Could not start COPBLIT (%d)\n", id);
    } else {
        TaskForeground(id);
        TaskWait(id);
    }
    kernel_run_session();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
