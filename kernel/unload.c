#include "kernel.h"

#include <stdlib.h>

/* Program ends (spec/abi/kernel-v1.md#programs): when a program task ends, however it ends, its
 * exports are withdrawn, the threads it spawned end and its code-area block is freed, and a load
 * it left halfway in TaskRunWith is freed too (load.c). */

/* Withdraws the exports of a program's block and ends every other live task that runs in it: a
 * thread the program spawned, whose entry lies in the block, ends with exit code -1 as TaskKill
 * would end it. A thread inside a file call cannot stop halfway, so it ends when the call
 * completes (fs.c), and it takes over the block, which is freed only when its last holder ends.
 * Every other thread is released at once, without a switch; the running task, if it is one,
 * switches away in task_end. So no task runs in the block, or reads a buffer in it, once the
 * block is freed and can be loaded again. */
static void unload(Task *task, uint32_t block)
{
    uint32_t end = block + codearea_size(block);
    bool held = false;
    uint32_t i;

    symbols_withdraw_range(block, end);
    for (i = 1; i < TASK_CAPACITY; i++) {
        Task *other = task_get(i);
        uint32_t entry = other->entry->entry;

        if (other == task || other->entry->state == TASK_FREE) {
            continue;
        }
        if (other->code_block == block) {
            held = true;
        } else if (entry >= block && entry < end) {
            if (fs_defer_kill(other)) {
                other->code_block = block;
                held = true;
            } else {
                task_release(other, -1);
            }
        }
    }
    if (!held) {
        codearea_free(block);
    }
}

/* Unloads an ending task's program, and frees a load it left halfway. Called with the lock
 * held. */
void load_task_end(Task *task)
{
    uint32_t block = task->code_block;

    task->code_block = 0;
    if (block != 0) {
        unload(task, block);
    }
    if (task->load_block != 0) {
        codearea_free(task->load_block);
        task->load_block = 0;
    }
    free(task->load_file);
    task->load_file = NULL;
}
