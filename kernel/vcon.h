/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_VCON_H
#define CONS32_KERNEL_VCON_H

/* Virtual consoles (docs/adr/0027-virtual-consoles.md, spec/abi/kernel-v5.md#virtual-consoles).
 * A console is a grid of text-mode cells, each a CP437 byte and an attribute byte, with its own
 * cursor and attribute. Every task has one, and the console exports write the caller's. The
 * text screen shows one console, the shown one: vcon_screen.c keeps text RAM and the CURSOR
 * register a copy of it. Unless a routine says otherwise, it is called with the kernel lock held. */

#include "kernel.h"

#define VCON_MAX_COLUMNS 128
#define VCON_MAX_ROWS 64
#define VCON_CAPACITY 64 /* ids 1 to 64 */
#define VCON_SYSTEM 1    /* the kernel's and the session program's console, never freed */
#define VCON_CELL_BYTES 2
#define VCON_BLANK ' '
#define VCON_DEFAULT_ATTR 0x07

/* A console. id 0 marks a free slot. The cells are width x height in a word-aligned buffer, and
 * its rows form a ring: grid row top holds the console's row 0, so a scroll blanks one row and
 * moves top instead of moving the grid. vcon_row maps a console row to its grid row, and every
 * reader of the cells goes through it. Any width from 1 to VCON_MAX_COLUMNS works.
 *
 * at is the cell under the cursor, kept with the cursor so a character costs no address
 * arithmetic, and screen_at its text RAM cell, which is valid while cursor_x < screen_end:
 * screen_end is the number of the cursor row's cells on the screen, and 0 unless the console is
 * shown. vcon_aim sets the three from the cursor. A cell write to the shown console goes
 * through to text RAM at once; a scroll asks the presenter for a repaint, which it makes a row
 * at a time (vcon_screen.c). */
typedef struct VConsole {
    int32_t id;
    int32_t width;
    int32_t height;
    /* top, cursor_x and cursor_y stay three consecutive words, and changes a word: the console
     * record gives the host their addresses (spec/abi/kernel-v6.md#the-console-record). */
    int32_t top; /* the grid row that holds the console's row 0 */
    int32_t cursor_x;
    int32_t cursor_y;
    uint8_t *at;
    uint8_t *screen_at;
    int32_t screen_end;
    uint8_t attr;
    bool shown;
    bool ready;       /* false while ConCreate blanks a new grid; vcon_get skips it */
    uint32_t changes; /* bumped by every write */
    uint32_t serial;  /* which console made in this slot, so a call can see it was replaced */
    int32_t owner;    /* the task that made it with ConCreate, or VCON_NO_OWNER */
    uint8_t *cells;
    uint32_t spare;       /* the run a ConResize took for the new grid, 0 outside one */
    uint32_t spare_pages; /* its pages, freed with the console if the resizer ends first */
    bool resizing;        /* a ConResize has paused the console's writers until its swap */
    uint32_t resizes;     /* the ConResize swaps it has seen, modulo 2^32 */
    uint32_t clear_steps; /* the steps of clears, which change cells before a clear counts */
    /* A pixel console's surface (vcon_pixels.c): surface_w x surface_h bytes in a pool run of
     * surface_pages, NULL for a text console. Its damage box (vcon_damage.c) holds left, top,
     * right and bottom edges, and is empty while right is 0. */
    uint8_t *surface;
    int32_t surface_w;
    int32_t surface_h;
    uint32_t surface_pages;
    int32_t damage[4];
    uint8_t *capture;
    uint32_t capture_capacity, capture_length;
    bool capture_truncated;
    /* Each grid row's stamp (ConRows, vcon_cells.c): a value of changes after the row's last
     * write, so a reader that saw the counter at since knows the row changed when its stamp is
     * after since. stamp_at is the cursor row's, which vcon_aim sets. VCON_STAMP marks a row. */
    uint32_t *stamp_at;
    uint32_t stamps[VCON_MAX_ROWS];
} VConsole;

/* Marks grid row row of c written. changes + 1 is after any value a reader saw, and the write's
 * own bump of changes, which follows under the same lock, reaches it. */
#define VCON_STAMP(c, row) ((c)->stamps[(row)] = (c)->changes + 1u)

/* vcon_cells.c: marks every grid row written, for a new or resized grid. */
void vcon_stamp_all(VConsole *c);

#define vcon_is_pixels(c) ((c)->surface != NULL)

#define VCON_NO_OWNER (-1)

/* vcon.c: the consoles' table. */
void vcon_init(void);
VConsole *vcon_get(int32_t id);
VConsole *vcon_slot(int32_t id);
VConsole *vcon_of_task(Task *t);
VConsole *vcon_open(int32_t width, int32_t height, uint8_t *cells, bool defer);
void vcon_close(VConsole *c);

/* vcon_grid.c: writes to the grid, and cons32_putc and ConPutAt, which take the lock. */
uint8_t *vcon_row(const VConsole *c, int32_t y);
void vcon_aim(VConsole *c);
bool vcon_new_line(VConsole *c);
uint32_t vcon_write(VConsole *c, const uint8_t *s, uint32_t n, bool string, bool *ended);
void vcon_put(VConsole *c, uint8_t ch);
void vcon_goto(VConsole *c, int32_t x, int32_t y);

/* vcon_blank.c: blanking rows, and clears. */
void vcon_blank_row(VConsole *c, int32_t row);
void vcon_clear_start(VConsole *c);
void vcon_clear_rows(VConsole *c, int32_t row, int32_t count);
void vcon_clear(VConsole *c);

/* console_api.c: a step of ConClear, which a test may take on its own. */
typedef struct VConClear {
    VConsole *first;  /* the console being cleared, NULL before the first step */
    uint32_t resizes; /* its resize count when the clear last started */
    int32_t rows;     /* the rows a step blanks */
    int32_t row;      /* the next row to blank */
} VConClear;

bool vcon_clear_step(VConClear *s);

/* vcon_resize.c: ConResize, and the writers' wait while a resize has paused them. */
#define VCON_RESIZE_TRIES 4 /* passes of the kept rows before a resize pauses the writers */
VConsole *vcon_writer(void);
extern void (*vcon_resize_hook)(VConsole *c, int32_t pass);
extern void (*vcon_swap_hook)(VConsole *c);

/* vcon_calls.c: the console calls, a console's run, freeing a console, and the consoles' part in a
 * task's start and end. vcon_create.c: making a console. */
uint32_t vcon_input_offset(int32_t width, int32_t height);
uint32_t vcon_pages(int32_t width, int32_t height);
int32_t vcon_changeable(int32_t id, VConsole **out);
void vcon_free(VConsole *c);
int32_t vcon_create(int32_t w, int32_t h, int32_t surface_w, int32_t surface_h);
bool vcon_pushable(uint32_t event);
void vcon_task_start(Task *task, Task *starter);
void vcon_task_end(Task *task);

/* vcon_pixels.c: a pixel console's surface, which vcon_create gives a console when surface_w is
 * not 0. vcon_surface_take takes its pool run, and vcon_surface_zero zeroes step's part of it, a
 * step at a time. As vcon_free moves the console's tasks, vcon_surface_hold makes each a holder
 * of the surface, and vcon_surface_release then frees it, or keeps it until the last holder ends;
 * vcon_surface_task_end is an ending task's part. */
#define VCON_SURFACE_MAX_W 1024
#define VCON_SURFACE_MAX_H 768
bool vcon_surface_take(VConsole *c, int32_t w, int32_t h);
int32_t vcon_surface_steps(const VConsole *c);
void vcon_surface_zero(VConsole *c, int32_t step);
void vcon_surface_hold(VConsole *c, uint32_t i);
void vcon_surface_release(VConsole *c);
void vcon_surface_task_end(Task *task);
int32_t vcon_drawable(int32_t id, bool owner_only, VConsole **out);

/* vcon_block.c: the console's block path, MOVEW and FILLW with the loop for the words a refusal
 * leaves, and vcon_refusal_hook, a test's stand-in for refusals, NULL outside a test. */
extern uint32_t (*vcon_refusal_hook)(uint32_t n);
void vcon_move_words(volatile uint32_t *to, const volatile uint32_t *from, int32_t n);
void vcon_copy_cells(uint8_t *to, const uint8_t *from, int32_t count);
void vcon_blank_cells(uint8_t *bytes, uint8_t attr, int32_t count);

/* vcon_screen.c: the presenter. vcon_settle is called without the lock. */
void vcon_screen_init(void);
int32_t vcon_shown(void);
void vcon_present(VConsole *c);
void vcon_show(VConsole *c);
void vcon_show_key(VConsole *c, bool bottom);
bool vcon_show_finish(void); /* the old console's part of a key's show; false when none waits */
void vcon_view_fit(void);
void vcon_repaint(void);
void vcon_repaint_step(void);
void vcon_settle(void);
/* A tick's repaint step and console show write these behind the code's back (__shared). */
extern __shared int32_t vcon_repaint_row;
extern __shared int32_t vcon_view_top;

/* The screen row of the shown console's row y, which is on the screen when it is 0 to 29. */
#define VCON_SCREEN_ROW(y) ((y) - vcon_view_top)

/* The CURSOR word for cell x, y of the shown console. A row off the screen gives a Y of 30 or
 * more, which the text plane does not display (peripherals v2). */
#define VCON_CURSOR_WORD(x, y) ((uint32_t)(x) | (((uint32_t)VCON_SCREEN_ROW(y) & 0xFFu) << 8))

#if __CONS32_PROFILE__
extern __shared int32_t vcon_seq_row; /* cleared as the sequencer's row completes */
bool vcon_seq_available(void);
void vcon_seq_cancel(void);
void vcon_seq_task_end(const Task *task);
void vcon_seq_panic_stop(void);
bool vcon_seq_start(const VConsole *console, int32_t row);
void vcon_seq_wait(void);
#endif

/* The running task's console, read on every console call. The scheduler has the idle task from
 * boot on, before any console call. */
#define vcon_caller() (sched_running->vcon)

/* The console a write by the running task goes to, waiting while a resize has paused it. Every
 * write to the caller's console looks it up this way, under the lock. */
#define vcon_write_target() (vcon_caller()->resizing ? vcon_writer() : vcon_caller())

/* Whether the screen waits for a repaint row, so a caller can skip vcon_settle's call. */
#define VCON_REPAINT_PENDING() (vcon_repaint_row < CONS32_TEXT_ROWS)

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
