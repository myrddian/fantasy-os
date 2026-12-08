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
