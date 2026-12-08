/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "vcon.h"

#if __CONS32_PROFILE__
#include "seq_internal.h"
#include "seq_policy.h"

#include <string.h>

#define ROW_BYTES (CONS32_TEXT_COLUMNS * VCON_CELL_BYTES)
#define SEQ_DONE 9u
#define ROW_EVENTS (SEQ_EVENT_DONE | SEQ_EVENT_ERROR | SEQ_EVENT_CANCELLED)
#define ROW_WAIT_MS 20u

__shared int32_t vcon_seq_row = -1;
static uint32_t row_source[ROW_BYTES / 4];
static uint32_t row_handle;
static uint32_t row_generation;
static Task *row_owner;

bool vcon_seq_available(void)
{
    /* A trap can print while all interrupt sources are masked. Keep that repaint synchronous. */
    return seq_console_preferred() && (*CONS32_IRQ_ENABLE & IRQ_SEQ) != 0 &&
           seq_system_available(SEQ_AUTH_CONSOLE) && sched_trap_recoverable();
}

static void clear_row(void)
{
    vcon_seq_row = -1;
    row_handle = 0;
    row_owner = NULL;
    row_generation++;
}

static void finish_row(bool copied)
{
    volatile uint32_t *screen = (volatile uint32_t *)CONS32_TEXT_RAM +
                                (ROW_BYTES / 4) * vcon_repaint_row;
    if (copied || __builtin_movew(screen, row_source, ROW_BYTES / 4) == 0) {
        vcon_repaint_row++;
    } else {
        vcon_repaint_step();
    }
}

/* A newer writer may be another task or the input interrupt. STOP fences the older row
 * immediately. The IRQ wakes its waiter, which still owns the handle and closes it. */
void vcon_seq_cancel(void)
{
    if (row_handle == 0) {
        return;
    }
    SeqJob *job = &seq_jobs[row_handle & 3u];
    if (job->owner == row_owner && job->handle_generation == row_handle >> 2) {
        volatile uint32_t *bank = seq_job_bank(job);
        if (job->generation == bank[SQ_GENERATION]) {
            bank[SQ_CONTROL] = SQ_STOP;
        }
    }
    clear_row();
}

void vcon_seq_task_end(const Task *task)
{
    if (row_owner == task) {
        vcon_seq_cancel();
    }
}

/* Panic can interrupt any task's repaint and cannot wait for a scheduler decision. */
void vcon_seq_panic_stop(void)
{
    if (!seq_system_available(SEQ_AUTH_CONSOLE)) {
        return;
    }
    for (uint32_t i = 0; i < SEQ_CHANNELS; i++) {
        volatile uint32_t *bank = SEQ_BANK(i);
        if (bank[SQ_AUTHORITY] == SEQ_AUTH_CONSOLE) {
            bank[SQ_CONTROL] = SQ_STOP;
        }
    }
}

/* Called with the lock held. A stable kernel staging word array avoids lending the changing
 * console grid to DMA. The waiter completes or recopies exactly the same current row. */
bool vcon_seq_start(const VConsole *console, int32_t row)
{
    if (row >= CONS32_TEXT_ROWS || row + vcon_view_top >= console->height ||
        console->width < CONS32_TEXT_COLUMNS || graphics_claimed() || *CONS32_MODE == 0) {
        return false;
    }
    memcpy(row_source, vcon_row(console, row + vcon_view_top), ROW_BYTES);
    uint32_t target = (uint32_t)CONS32_TEXT_RAM + ROW_BYTES * (uint32_t)row;
    int32_t handle = seq_system_open(SEQ_AUTH_CONSOLE, target, (uint32_t)row_source, ROW_BYTES);
    if (handle <= 0) {
        return false;
    }
    row_handle = (uint32_t)handle;
    row_owner = sched_current();
    vcon_seq_row = row;
    return true;
}

/* Enter with the lock held and return with it held. A newer repaint or direct cell write
 * invalidates this waiter. In that case the new presenter owns the repaint cursor. */
void vcon_seq_wait(void)
{
    uint32_t generation = row_generation;
    uint32_t handle = row_handle;
    SeqStatusInfo status;

    kernel_unlock();
    int32_t result = SeqWait(handle, ROW_EVENTS, ROW_WAIT_MS, &status);
    kernel_lock();
    SeqClose(handle);
    if (generation == row_generation) {
        clear_row();
        finish_row(result == 0 && status.state == SEQ_DONE && status.progress == ROW_BYTES / 4);
    }
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
