/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_GRAPHICS_LEND_H
#define CONS32_KERNEL_GRAPHICS_LEND_H

/* Graphics ownership and screen lending inside the kernel (docs/adr/0028-gui-session-support.md
 * §3 and Amendment 1, spec/abi/kernel-v6.md#lending-the-screen). graphics.c keeps the owner and
 * the release of task end; graphics_lend.c lends, borrows and returns the screen and sends the
 * type-9 events; graphics_hold.c holds a borrower and resumes it; graphics_save.c copies the
 * graphics state of a hold into pool pages and back. Called with the kernel lock held unless a
 * routine says otherwise. */

#include "kernel.h"

/* The seven display registers that GraphicsAcquire saves and the release restores. */
typedef struct GraphicsDisplay {
    uint32_t mode;
    uint32_t raster;
    uint32_t present_control;
    uint32_t present_origin;
    uint32_t clip_origin;
    uint32_t clip_size;
    uint32_t key;
} GraphicsDisplay;

#define HOLD_CAPACITY 4u /* borrowers held at once */
#define HOLD_MEMORIES 9u /* the graphics memories of the save list, without the pages */
#define HOLD_RUNS (HOLD_MEMORIES + 2u) /* and up to two 1024 x 768 pages */
#define HOLD_REGISTERS 35u

/* A hold's states. HOLD_ENDING is one that is over, whose tasks and runs the task that ended it
 * still lets go in steps: no other path may resume, drop or reuse it. */
enum { HOLD_FREE, HOLD_SAVING, HOLD_HELD, HOLD_RESTORING, HOLD_ENDING };

/* One held borrower: the save of everything it could write (the save list of ADR 0028 A3), in a
 * pool run per memory, and the register words. abandoned is set when the borrower ends while a
 * save or a restore copies, and the copier then ends the hold. */
typedef struct GraphicsHold {
    uint32_t state;
    __shared bool abandoned; /* read by the copier between steps, without the lock */
    bool no_space;           /* the save did not fit, so the borrower was ended */
    bool buffered; /* it had asked for 1024 x 768 buffering, so both private pages are saved */
    Task *sound;   /* the task of the borrower's program that held the sound claim, or NULL */
    Task *borrower;
    Task *lender; /* NULL once the lender has ended */
    Task *worker; /* the save task, while it runs */
    uint32_t buffer_control;
    uint32_t buffer_status;
    uint32_t runs[HOLD_RUNS];
    uint32_t registers[HOLD_REGISTERS];
    uint32_t refused; /* words a device still refused after the retries, normally 0 */
    GraphicsDisplay display; /* on a V2 machine, all a hold keeps: the borrower's registers */
    bool begun; /* V2: HOLD has the device, so the borrower's end leaves the screen to it */
} GraphicsHold;

extern GraphicsHold graphics_holds[HOLD_CAPACITY];

/* graphics.c */
Task *graphics_owner(void);
void graphics_set_owner(Task *task);
void graphics_capture(GraphicsDisplay *d);
void graphics_release(const GraphicsDisplay *d);
void graphics_reset_regions(void);
const GraphicsDisplay *graphics_console_display(void);
void graphics_owner_clear(void);

/* graphics_epoch.c */
void graphics_epoch_bump(void);
bool graphics_restores(const Task *task);
void graphics_restores_end(const Task *task);

/* graphics_lend.c. The event words are the type-9 subtypes of kernel-v6.md#console-events. */
#define LEND_LENT 1u
#define LEND_HELD 2u
#define LEND_RETURNED 3u
#define LEND_NO_SPACE 0x10000u

int32_t lend_borrow(Task *task);
bool lend_active(void);
bool lend_settling(void);
bool lend_borrowing(const Task *task);
Task *lend_borrower(void);
Task *lend_lender(void);
void lend_return(Task *task, uint32_t event);
void lend_capture(void);
void lend_restore_lender(void);
void lend_again(Task *task, Task *lender);
void lend_task_end(Task *task);
uint32_t lend_lent_raster(void);
/* On a V2 machine a borrower's return to a living lender runs in HOLD (kernel v9 §A borrower's
 * return): pending from the borrower's end until lend_return_finish makes the lender the owner. */
bool lend_return_pending(void);
void lend_return_finish(void);
/* V2: a handover HOLD has yet to finish, a return or a hold whose borrower ended, during which
 * nobody owns and GraphicsAcquire is -6; and the end of such a hold. */
bool lend_handover_pending(void);
void lend_hold_orphaned(void);
void lend_hold_abandoned(uint32_t borrower_id);

/* graphics_bind.c: the bind frame of kernel v9; false when the device refuses it. */
bool kernel_bind_frame(uint32_t raster_mode);
/* A test kernel's look at the steps of a V2 hold and of the bind frame, called without the lock:
 * 0 before the bind commit, 1 with it pending, 2 after the publication, 3 after a hold has read
 * the borrower's restores flag, 4 before it reads it. NULL outside the tests. */
extern void (*kernel_bind_hook)(uint32_t step);
void kernel_bind_step(uint32_t step);

/* graphics_hold.c */
bool graphics_hold_key(void);
GraphicsHold *hold_of(const Task *borrower);
bool hold_restoring(void);
bool hold_live(void);
GraphicsHold *hold_pending(void);
void hold_save(GraphicsHold *h);

/* scene_lease.c: the lease that a task holds or gave ends; and any lease whose lessor is no longer
 * the graphics owner ends. */
void scene_lease_drop(const Task *task);
void scene_lease_follow(const Task *owner);

/* graphics_worker.c: the save task, HOLD, which GraphicsLend starts and which ends once nothing
 * is lent, borrowed or held. */
int32_t hold_worker_start(void);
Task *hold_worker_task(void);
void hold_worker_wake(void);
void hold_worker_end(const Task *task);
void hold_drop(GraphicsHold *h);
void hold_end(GraphicsHold *h);
void hold_task_end(Task *task);

/* graphics_group.c: the tasks a hold holds. */
bool group_hold(GraphicsHold *h);
void group_release(GraphicsHold *h);
void group_release_in_steps(GraphicsHold *h);

/* graphics_save.c, whose copies run in steps under the lock with interrupts on between, and
 * graphics_pages.c, the 1024 x 768 pages. */
bool save_take_runs(GraphicsHold *h);
void save_free_runs(GraphicsHold *h);
void save_free_runs_windowed(GraphicsHold *h);
void save_free_runs_in_steps(GraphicsHold *h);
void save_capture_registers(GraphicsHold *h);
void save_restore_registers(const GraphicsHold *h);
bool save_copy(volatile uint32_t *to, const volatile uint32_t *from, uint32_t words,
               GraphicsHold *h);
volatile uint32_t *save_run(const GraphicsHold *h, uint32_t i);
bool save_memories(GraphicsHold *h, bool restore);
bool save_pages(GraphicsHold *h);
bool restore_pages(GraphicsHold *h);
void save_settle(void);

/* A test kernel's stand-in for words a device refused: the next save or restore counts this many
 * as lost and clears it. Always 0 outside the tests. */
extern uint32_t save_test_lose;

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
