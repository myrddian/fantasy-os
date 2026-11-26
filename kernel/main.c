#include "kernel.h"

/* The real kernel's KernelMain, the kernel task (spec/abi/kernel-v1.md#boot). It runs the shell,
 * /BIN/SHELL, as task "SHELL" at interactive priority, gives it the console input and starts it
 * again whenever it ends. If the shell cannot start, it says why and returns, which leaves the
 * machine to the idle task. */

#define SHELL_PATH "/BIN/SHELL"

void KernelMain(void)
{
    for (;;) {
        int32_t id = TaskRun(SHELL_PATH, TASK_INTERACTIVE);

        if (id == KERR_NOT_FOUND) {
            console_print("error: no %s\n", SHELL_PATH);
            return;
        }
        if (id < 0) {
            console_print("error: %s did not start, error %d\n", SHELL_PATH, id);
            return;
        }
        input_set_home(id);
        TaskWait(id);
    }
}
