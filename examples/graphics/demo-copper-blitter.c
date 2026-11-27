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
