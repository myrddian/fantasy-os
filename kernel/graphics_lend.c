#include "graphics_lend.h"

#include "input.h"
#include "seq_internal.h"
#include "vcon.h"

/* Lending the screen (spec/abi/kernel-v6.md#lending-the-screen, ADR 0028 §3 and Amendment 1).
 * The graphics owner that has GraphicsLend(1) set lets one other task's GraphicsAcquire borrow
 * the screen: the borrower becomes the owner and its console is shown, and the lender gets a
 * type-9 event. When the borrower ends, or the hold key holds it (graphics_hold.c), the lender's
 * seven display registers come back and it is the owner again. A lender that ends while lent
 * leaves the borrower the owner until it ends, and then nobody owns. Called with the lock held. */

static Task *lending;        /* the owner that has GraphicsLend(1) set, or NULL */
static Task *borrower;       /* the task borrowing the screen now, or NULL */
static Task *borrow_lender;  /* whom it borrows from, NULL once that task has ended */
static GraphicsDisplay lent; /* the lender's display registers when it lent */

/* Lets the caller's screen be borrowed while on is 1, and stops that for 0. Returns 0, -4 for
 * another on, or -1 unless the caller owns graphics and is no borrower. */
int32_t GraphicsLend(int32_t on)
{
    Task *current;
    int32_t result = 0;

    if (on != 0 && on != 1) {
        return KERR_INVALID;
    }
    kernel_lock();
    current = sched_current();
    if (graphics_owner() != current || current == borrower) {
        result = KERR_NOT_FOUND;
    } else {
        lending = on != 0 ? current : NULL;
    }
    kernel_unlock();
    return result;
}

/* Queues the type-9 event, subtype and flags in event, with task's id, for the lender. */
static void post(Task *lender, uint32_t event, const Task *task)
{
    input_console_post(lender->vcon->id, (INPUT_EVENT_GRAPHICS << INPUT_EVENT_TYPE_SHIFT) |
                                             (task->entry->id << 8) | event);
}

/* The borrower's start (ADR 0028 A3): the reset region table, the glyph plane off, BLIT_MODE
 * replace and BLIT_QUEUE_CONTROL clear. */
static void start_borrower(void)
{
    graphics_reset_regions();
    *CONS32_GLYPH_CONTROL = 0;
    *CONS32_BLIT_MODE = 0;
    *CONS32_BLIT_QUEUE_CONTROL = 0;
}

/* GraphicsAcquire by task while another task owns graphics: 0 when the owner lends, or -6.
 * The lender's graphics sequencer jobs end, as its claim does, and while any such job drains the
 * borrow waits, so the caller gets -6 and tries again. GRAPHICS_RELEASE cancels the lender's
 * Blitter queue, Copper lists, buffered modes and flips, and the borrow sleeps until the Blitter
 * is idle before it gives the borrower its start. */
int32_t lend_borrow(Task *task)
{
    Task *from = graphics_owner();

    if (from == NULL || from != lending || borrower != NULL) {
        return KERR_BUSY;
    }
    seq_task_hold(from, SEQ_AUTH_GRAPHICS);
    if (seq_graphics_draining()) {
        return KERR_BUSY;
    }
    graphics_capture(&lent);
    vcon_seq_cancel();
    *CONS32_GRAPHICS_RELEASE = 1;
    *CONS32_BLIT_QUEUE_CONTROL = 0;
    borrower = task;
    borrow_lender = from;
    graphics_set_owner(task);
    BlitWait(); /* sleeps with the lock held, as any kernel wait */
    start_borrower();
    vcon_show(task->vcon);
    if (borrow_lender != NULL) {
        post(borrow_lender, LEND_LENT, task);
    }
    return 0;
}

bool lend_borrowing(const Task *task)
{
    return task != NULL && borrower == task;
}

Task *lend_borrower(void)
{
    return borrower;
}

Task *lend_lender(void)
{
    return borrow_lender;
}

/* The screen goes back from task, which ends or is held, with event LEND_RETURNED or LEND_HELD
 * and its flags: the release restores the lender's display, the lender owns graphics again and
 * its console is shown. With the lender gone the console's display comes back and nobody owns. */
void lend_return(Task *task, uint32_t event)
{
    Task *to = borrow_lender;

    graphics_release(to != NULL ? &lent : graphics_console_display());
    borrower = NULL;
    borrow_lender = NULL;
    graphics_set_owner(to);
    if (to == NULL) {
        vcon_repaint();
        return;
    }
    vcon_show(to->vcon);
    post(to, event, task);
}

/* GraphicsResume's steps (graphics_hold.c): it keeps the lender's display, gives it back if the
 * held task ends meanwhile, and lends the screen to task again, with a lent event. */
void lend_capture(void)
{
    graphics_capture(&lent);
}

void lend_restore_lender(void)
{
    graphics_release(&lent);
}

void lend_again(Task *task, Task *lender)
{
    borrower = task;
    borrow_lender = lender;
    graphics_set_owner(task);
    vcon_show(task->vcon);
    post(lender, LEND_LENT, task);
}

/* An ending task stops lending, and a lender's end leaves its borrower the screen. The holds
 * (graphics_hold.c) whose borrower or lender it is follow. */
void lend_task_end(Task *task)
{
    if (lending == task) {
        lending = NULL;
    }
    if (borrow_lender == task) {
        borrow_lender = NULL;
    }
    hold_task_end(task);
}
