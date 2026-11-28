#include "timing.h"

/* The owner holds a cooperative claim until task_release. MMIO remains available to standalone
 * programs. The kernel keeps no pointers to guest code and runs the cleanup with the lock held. */
static Task *owner;

int32_t SoundAcquire(void)
{
    Task *current;
    int32_t result = 0;

    kernel_lock();
    current = sched_current();
    if (current->entry->id == 0) {
        result = KERR_INVALID;
    } else if (owner != NULL && owner != current) {
        result = KERR_BUSY;
    } else {
        owner = current;
    }
    kernel_unlock();
    return result;
}

#if __CONS32_PROFILE__
bool sound_owned(const Task *task)
{
    return owner == task;
}
#endif

void sound_task_end(Task *task)
{
    uint32_t index;

    if (owner != task) {
        return;
    }
    for (index = 0; index < 8; index++) {
        *CONS32_CHANNEL_CONTROL(index) = 0;
        *CONS32_VOICE_CONTROL(index) = 0;
    }
    *CONS32_SOUND_FILTER_MODE = 0;
    owner = NULL;
}
