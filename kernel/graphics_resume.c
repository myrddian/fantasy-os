#include "graphics_lend.h"

#include "seq_internal.h"
#include "vcon.h"

/* GraphicsResume (spec/abi/kernel-v6.md#graphicsresume): the lender gives a held borrower back
 * everything the hold saved and lends it the screen again. The copies run in the caller's time,
 * without the lock, in steps with interrupts on, and with device refusals flagged rather than
 * strict, so a refused word is retried instead of trapping the caller. */

/* Checks the call and readies the hardware: the caller's graphics sequencer jobs end, as a borrow
 * ends them, its display is kept for the borrower's later return, and the release cancels its
 * Blitter queue, Copper lists and buffered modes. Called with the lock held. */
static int32_t resume_begin(Task *task, GraphicsHold **out)
{
    Task *self = sched_current();
    GraphicsHold *h = hold_of(task);

    if (h == NULL || h->state != HOLD_HELD || h->lender != self) {
        return KERR_INVALID;
    }
    if (graphics_owner() != self) {
        return KERR_BUSY;
    }
    seq_task_hold(self, SEQ_AUTH_GRAPHICS);
    if (seq_graphics_draining()) {
        return KERR_BUSY;
    }
    h->state = HOLD_RESTORING;
    lend_capture();
    vcon_seq_cancel();
    *CONS32_GRAPHICS_RELEASE = 1;
    *CONS32_BLIT_QUEUE_CONTROL = 0;
    *out = h;
    return 0;
}

/* The registers last, then the borrower owns graphics, runs again and is shown. A borrower that
 * ended during the copy leaves the lender its display back and the call -4. Called with the lock
 * held. */
static int32_t resume_finish(GraphicsHold *h)
{
    Task *b = h->borrower;

    if (h->abandoned) {
        lend_restore_lender();
        hold_drop(h);
        return KERR_INVALID;
    }
    save_restore_registers(h);
    if (h->sound != NULL) {
        sound_resume(h->sound);
    }
    lend_again(b, sched_current());
    hold_drop(h);
    sched_preempt();
    return 0;
}

/* Returns 0, -4 for a task the caller holds no lent screen for, or -6 while a borrower has the
 * screen or a graphics sequencer job drains. */
int32_t GraphicsResume(int32_t task)
{
    GraphicsHold *h = NULL;
    int32_t result;
    int32_t strict;

    if (task <= 0 || task >= (int32_t)TASK_CAPACITY) {
        return KERR_INVALID;
    }
    kernel_lock();
    result = resume_begin(task_get((uint32_t)task), &h);
    kernel_unlock();
    if (result != 0) {
        return result;
    }
    strict = DeviceFaultStrict(0);
    save_settle();
    if (save_memories(h, true)) {
        restore_pages(h);
    }
    kernel_lock();
    result = resume_finish(h);
    kernel_unlock();
    DeviceFaultStrict((uint32_t)strict);
    return result;
}
