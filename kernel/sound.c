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

static void silence(void)
{
    uint32_t index;

    for (index = 0; index < 8; index++) {
        *CONS32_CHANNEL_CONTROL(index) = 0;
        *CONS32_VOICE_CONTROL(index) = 0;
    }
    *CONS32_SOUND_FILTER_MODE = 0;
}

void sound_task_end(Task *task)
{
    if (owner != task) {
        return;
    }
    silence();
    owner = NULL;
}

/* The hold of a lent screen's borrower (spec/abi/kernel-v6.md#the-hold-key) silences sound as
 * task end does and frees the claim, so the lender may take it. Returns whether task held it. */
bool sound_hold(const Task *task)
{
    if (owner != task) {
        return false;
    }
    silence();
    owner = NULL;
    return true;
}

/* GraphicsResume gives a resumed task back the claim the hold took, unless another task has
 * taken it since. */
void sound_resume(Task *task)
{
    if (owner == NULL) {
        owner = task;
    }
}
