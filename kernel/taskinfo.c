#include "kernel.h"

#include <string.h>

/* TaskInfo (spec/abi/kernel-v1.md#tasks-and-time): a copy of one task table entry, for the shell's
 * ps. The entry is copied under the lock, so the copy is consistent, and then to the caller
 * without it. */

/* Copies entry id into out and returns 0, or -4 for an id out of range or a NULL out, or -1 for
 * a free entry, copying nothing. */
int32_t TaskInfo(int32_t id, KTaskInfo *out)
{
    KTaskInfo copy;

    if (id < 0 || id >= (int32_t)TASK_CAPACITY || out == NULL) {
        return KERR_INVALID;
    }
    kernel_lock();
    copy = kernel_task_table[id];
    kernel_unlock();
    if (copy.state == TASK_FREE) {
        return KERR_NOT_FOUND;
    }
    memcpy(out, &copy, sizeof copy);
    return 0;
}
