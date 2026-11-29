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
} VConsole;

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

/* vcon_calls.c: the console calls, a console's run, and the consoles' part in a task's start and
 * end. */
uint32_t vcon_input_offset(int32_t width, int32_t height);
uint32_t vcon_pages(int32_t width, int32_t height);
int32_t vcon_changeable(int32_t id, VConsole **out);
bool vcon_pushable(uint32_t event);
void vcon_task_start(Task *task, Task *starter);
void vcon_task_end(Task *task);

/* vcon_screen.c: the presenter. vcon_settle is called without the lock. */
void vcon_screen_init(void);
int32_t vcon_shown(void);
void vcon_present(VConsole *c);
void vcon_show(VConsole *c);
void vcon_repaint(void);
void vcon_repaint_step(void);
void vcon_settle(void);
extern int32_t vcon_repaint_row;

/* The running task's console, read on every console call. The scheduler has the idle task from
 * boot on, before any console call. */
#define vcon_caller() (sched_running->vcon)

/* The console a write by the running task goes to, waiting while a resize has paused it. Every
 * write to the caller's console looks it up this way, under the lock. */
#define vcon_write_target() (vcon_caller()->resizing ? vcon_writer() : vcon_caller())

/* Whether the screen waits for a repaint row, so a caller can skip vcon_settle's call. */
#define VCON_REPAINT_PENDING() (vcon_repaint_row < CONS32_TEXT_ROWS)

#endif
