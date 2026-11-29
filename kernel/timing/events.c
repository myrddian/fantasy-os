#include "../timing.h"

/* The ready-queue link is free while a task waits for a frame or the Blitter. The single sound
 * claim has at most one sleeper. All access runs under the scheduler lock. */
static Task *frames;
static Task **frame_tail = &frames;
static Task *blits;
static Task **blit_tail = &blits;
static Task *sound_waiter;
static uint32_t sound_mask;
static uint32_t sound_result;

uint32_t WaitFrame(void)
{
    Task *task;
    uint32_t frame;

    kernel_lock();
    task = sched_current();
    frame = *CONS32_VIDEO_FRAME;
    if (task->entry->id != 0) {
        task->frame_stamp = frame;
        task->entry->state = TASK_BLOCKED;
        task->next = NULL;
        *frame_tail = task;
        frame_tail = &task->next;
        Schedule();
        frame = task->frame_stamp;
    }
    kernel_unlock();
    return frame;
}

static void unlink_task(Task **at, Task ***tail)
{
    *at = (*at)->next;
    if (*at == NULL) {
        *tail = at;
    }
}

static void unlink_frame(Task **at)
{
    unlink_task(at, &frame_tail);
}

void frame_interrupt(void)
{
    uint32_t frame;
    Task **at = &frames;

    *CONS32_IRQ_ACK = CONS32_IRQ_VBLANK;
    frame = *CONS32_VIDEO_FRAME;
    while (*at != NULL) {
        Task *task = *at;

        if (task->frame_stamp == frame) {
            at = &task->next;
        } else {
            unlink_frame(at);
            task->frame_stamp = frame;
            sched_ready(task);
        }
    }
}

static bool blitter_busy(void)
{
    return (*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) != 0;
}

/* Returns 0 once the Blitter is idle (spec/abi/kernel-v6.md). The caller sleeps until source 7
 * and looks again, so a blit that another task started meanwhile is waited for too. The idle
 * task cannot sleep and polls instead. */
int32_t BlitWait(void)
{
    Task *task;

    kernel_lock();
    task = sched_current();
    if (task->entry->id == 0) {
        kernel_unlock();
        while (blitter_busy()) {
        }
        return 0;
    }
    while (blitter_busy()) {
        task->entry->state = TASK_BLOCKED;
        task->next = NULL;
        *blit_tail = task;
        blit_tail = &task->next;
        Schedule();
    }
    kernel_unlock();
    return 0;
}

/* Source 7: an accepted blit retired. Every waiter becomes ready, in the order it slept. */
void blit_interrupt(void)
{
    Task *task = blits;

    *CONS32_IRQ_ACK = CONS32_IRQ_BLIT;
    blits = NULL;
    blit_tail = &blits;
    while (task != NULL) {
        Task *next = task->next;

        task->next = NULL;
        sched_ready(task);
        task = next;
    }
}

static void unlink_waiter(Task **list, Task ***tail, Task *task)
{
    Task **at = list;

    while (*at != NULL && *at != task) {
        at = &(*at)->next;
    }
    if (*at == task) {
        unlink_task(at, tail);
        task->next = NULL;
    }
}

static bool sound_mask_enabled(uint32_t mask)
{
    uint32_t channel;

    for (channel = 0; mask != 0; channel++, mask >>= 1) {
        if ((mask & 1u) != 0 && (*CONS32_CHANNEL_CONTROL(channel) & CONS32_CHANNEL_IRQ) == 0) {
            return false;
        }
    }
    return true;
}

static uint32_t consume_sound(uint32_t mask)
{
    uint32_t ready = *CONS32_SOUND_STATUS & mask;

    if (ready != 0) {
        *CONS32_SOUND_STATUS = ready;
    }
    return ready;
}

int32_t SoundWait(uint32_t mask)
{
    Task *task;
    int32_t result;

    if (mask == 0 || mask > 255u) {
        return KERR_INVALID;
    }

    kernel_lock();
    task = sched_current();
    if (!sound_owned(task)) {
        result = KERR_BUSY;
    } else if (!sound_mask_enabled(mask)) {
        result = KERR_INVALID;
    } else {
        result = (int32_t)consume_sound(mask);
        if (result == 0) {
            sound_waiter = task;
            sound_mask = mask;
            task->entry->state = TASK_BLOCKED;
            Schedule();
            result = (int32_t)sound_result;
        }
    }
    kernel_unlock();
    return result;
}

void sound_interrupt(void)
{
    uint32_t ready;

    *CONS32_IRQ_ACK = CONS32_IRQ_SOUND;
    if (sound_waiter == NULL) {
        return;
    }
    ready = consume_sound(sound_mask);
    if (ready != 0) {
        Task *task = sound_waiter;

        sound_waiter = NULL;
        sound_result = ready;
        sched_ready(task);
    }
}

void event_task_end(Task *task)
{
    unlink_waiter(&frames, &frame_tail, task);
    unlink_waiter(&blits, &blit_tail, task);
    if (sound_waiter == task) {
        sound_waiter = NULL;
    }
}
