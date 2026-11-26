#include "demo_boot.h"

#include "../../kernel/kernel.h"

void sound_demo_boot(const char *program)
{
    /* Background priority tells MODPLAY to use the bundled file. Give the demo the keyboard
     * explicitly so Ctrl-C still works while it plays. */
    int32_t id = TaskRun(program, TASK_BACKGROUND);

    if (id < 0) {
        console_print("Could not start %s (%d)\n", program, id);
    } else {
        TaskForeground(id);
        TaskWait(id);
    }
    kernel_run_shell();
}
