#include "kernel.h"

/* The real kernel's KernelMain, the kernel task (spec/abi/kernel-v1.md#boot). It runs the shell,
 * /BIN/SHELL, as task "SHELL" at interactive priority, gives it the console input and starts it
 * again whenever it ends. A shell that ends within a second is restarted only after a second's
 * pause, and after five such ends in a row KernelMain gives up, so a shell that fails at once
 * cannot flood the console or the disk. A run that finds no task slot (-7) or no memory (-3) is
 * tried again every second until one is free. Any other failure to start, a missing file
 * included, says why and returns, which leaves the machine to the idle task. */

#define SHELL_PATH "/BIN/SHELL"
#define RESTART_PAUSE_MS 1000u /* the pause before a retry, and what counts as a quick end */
#define QUICK_ENDS_MAX 5u

/* Runs the shell, retrying while the system is full. Returns its id, or a negative code after
 * saying why it cannot start. */
static int32_t start_shell(void)
{
    for (;;) {
        int32_t id = TaskRun(SHELL_PATH, TASK_INTERACTIVE);

        if (id == KERR_TOO_MANY || id == KERR_NO_SPACE) {
            TaskSleep(RESTART_PAUSE_MS);
        } else if (id == KERR_NOT_FOUND) {
            console_print("error: no %s\n", SHELL_PATH);
            return id;
        } else if (id < 0) {
            console_print("error: %s did not start, error %d\n", SHELL_PATH, id);
            return id;
        } else {
            return id;
        }
    }
}

void KernelMain(void)
{
    uint32_t quick_ends = 0;

    for (;;) {
        uint32_t started;
        int32_t id = start_shell();

        if (id < 0) {
            return;
        }
        started = TimeMs();
        input_set_home(id);
        TaskWait(id);
        if (TimeMs() - started >= RESTART_PAUSE_MS) {
            quick_ends = 0;
            continue;
        }
        quick_ends++;
        if (quick_ends == QUICK_ENDS_MAX) {
            console_print("error: %s ended %u times in a row within a second; not restarting it\n",
                          SHELL_PATH, QUICK_ENDS_MAX);
            return;
        }
        TaskSleep(RESTART_PAUSE_MS);
    }
}
