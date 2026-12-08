/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../vcon.h"
#include "../seq_internal.h"
#include "../seq_policy.h"

#include <string.h>

/* The ring grid on the shown console (spec/abi/kernel-v5.md#the-shown-console): after scrolls
 * have moved the ring's top, each console call leaves text RAM a copy of the grid when it
 * returns, with no repaint pending, and ConCells copies the console's rows in order. A repaint
 * that no call finishes is finished by the idle task. */

#define GRID_BYTES (CONS32_TEXT_COLUMNS * CONS32_TEXT_ROWS * VCON_CELL_BYTES)
#define ROW_BYTES (CONS32_TEXT_COLUMNS * VCON_CELL_BYTES)
#define CLEAR_ATTR 0x2A

static uint8_t cells[GRID_BYTES];

#if __CONS32_PROFILE__
static uint32_t repaint_generations(void)
{
    uint32_t generations = 0;
    for (uint32_t i = 0; i < SEQ_CHANNELS; i++) {
        generations += SEQ_BANK(i)[SQ_GENERATION];
    }
    return generations;
}

static bool row_dma_done(void)
{
    for (uint32_t i = 0; i < SEQ_CHANNELS; i++) {
        volatile uint32_t *bank = SEQ_BANK(i);
        if (bank[SQ_AUTHORITY] == SEQ_AUTH_CONSOLE && (bank[SQ_STATUS] & 255u) == 9 &&
            bank[SQ_PROGRESS] == ROW_BYTES / 4) {
            return true;
        }
    }
    return false;
}
#endif

/* ConCells copies the screen, row for row, and so the console's rows in order. */
static bool cells_on_screen(int32_t id)
{
    int32_t y;

    if (ConCells(id, cells, GRID_BYTES) != GRID_BYTES) {
        return false;
    }
    for (y = 0; y < CONS32_TEXT_ROWS; y++) {
        if (memcmp(cells + ROW_BYTES * y, (const uint8_t *)CONS32_TEXT_RAM + ROW_BYTES * y,
                   ROW_BYTES) != 0) {
            return false;
        }
    }
    return true;
}

static bool all_blank(uint8_t attr)
{
    int32_t i;

    for (i = 0; i < GRID_BYTES; i += VCON_CELL_BYTES) {
        if (cells[i] != ' ' || cells[i + 1] != attr) {
            return false;
        }
    }
    return true;
}

/* Writes a shown console of its own whose ring has wrapped: scrolls by cons32_puts and Print, a
 * ConPutAt and a ConClear, each checked without finishing a repaint for it. The clear keeps the
 * ring's top and counts once, with its last row. */
static bool write_wrapped(VConsole *c)
{
    uint32_t before;

    ConGoto(0, CONS32_TEXT_ROWS - 1);
    cons32_puts("one\ntwo\nthree\n");
    CHECK(c->top == 3 && vcon_test_screen_now(c));
#if __CONS32_PROFILE__
    bool console_dma = seq_console_preferred() && seq_system_available(SEQ_AUTH_CONSOLE);
    uint32_t before_scroll = console_dma ? repaint_generations() : 0;
#endif
    Print("%s %d\n", "four", 4);
    CHECK(c->top == 4 && vcon_test_screen_now(c));
#if __CONS32_PROFILE__
    CHECK(!console_dma || (repaint_generations() != before_scroll && vcon_seq_row < 0 && row_dma_done()));
#endif
    ConPutAt(5, 2, 'P', 0x1E);
    CHECK(vcon_test_screen_now(c) && cells_on_screen(c->id));
    CHECK(cells[VCON_CELL_BYTES * (2 * CONS32_TEXT_COLUMNS + 5)] == 'P');
    CHECK(cells[VCON_CELL_BYTES * (CONS32_TEXT_ROWS - 2) * CONS32_TEXT_COLUMNS] == 'f');
    before = ConChanged(c->id);
    cons32_set_attr(CLEAR_ATTR);
    ConClear();
    cons32_set_attr(VCON_DEFAULT_ATTR);
    CHECK(c->top == 4 && ConChanged(c->id) == before + 1u);
    CHECK(c->cursor_x == 0 && c->cursor_y == 0 && vcon_test_screen_now(c));
    return cells_on_screen(c->id) && all_blank(CLEAR_ATTR);
}

bool test_vcon_ring_shown(void)
{
    Task *self = sched_current();
    VConsole *saved = self->vcon;
    int32_t id = ConCreate(0, 0);
    bool written;

    CHECK(id > VCON_SYSTEM && ConShow(id) == 0 && vcon_test_screen_now(vcon_get(id)));
    self->vcon = vcon_get(id);
    written = write_wrapped(self->vcon);
    self->vcon = saved;
    CHECK(ConShow(VCON_SYSTEM) == 0 && ConFree(id) == 0);
    return written && vcon_test_screen_now(saved);
}

/* A repaint asked for outside any console call, as the rescue key asks, is finished by the idle
 * task while the caller sleeps: two timer ticks alone would copy two rows of the thirty. */
bool test_vcon_idle_repaint(void)
{
    uint8_t *screen = (uint8_t *)CONS32_TEXT_RAM;
    bool pending;

    kernel_lock();
    screen[0] ^= 0x55;
    vcon_repaint();
    pending = VCON_REPAINT_PENDING();
    kernel_unlock();
    CHECK(pending);
    TaskSleep(20);
    return vcon_test_screen_now(vcon_get(VCON_SYSTEM));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
