#ifndef CONS32_KERNEL_VCON_H
#define CONS32_KERNEL_VCON_H

/* Virtual consoles (docs/adr/0025-virtual-consoles.md, spec/abi/kernel-v5.md#virtual-consoles).
 * A console is a grid of text-mode cells, each a CP437 byte and an attribute byte, with its own
 * cursor and attribute. Every task has one, and the console exports write the caller's. The
 * text screen shows one console, the shown one: vcon_screen.c keeps text RAM and the CURSOR
 * register a copy of it. Every routine here is called with the kernel lock held. */

#include "kernel.h"

#define VCON_MAX_COLUMNS 128
#define VCON_MAX_ROWS 64
#define VCON_CAPACITY 64 /* ids 1 to 64 */
#define VCON_SYSTEM 1    /* the kernel's and the session program's console, never freed */
#define VCON_CELL_BYTES 2
#define VCON_BLANK ' '
#define VCON_DEFAULT_ATTR 0x07

/* A console. id 0 marks a free slot. The cells are width x height, row by row, in a word-aligned
 * buffer; any width from 1 to VCON_MAX_COLUMNS works. A cell write to the shown console goes
 * through to text RAM at once: vcon.c's store is the presenter's single-cell path, so a change to
 * how the screen is kept touches it and vcon_screen.c together. A write that moves many cells, a
 * scroll or a clear, sets repaint instead, and vcon_present copies the whole grid. */
typedef struct VConsole {
    int32_t id;
    int32_t width;
    int32_t height;
    int32_t cursor_x;
    int32_t cursor_y;
    uint8_t attr;
    bool shown;
    bool repaint;
    uint32_t changes; /* bumped by every write */
    int32_t owner;    /* the task that made it with ConCreate, or VCON_NO_OWNER */
    uint8_t *cells;
} VConsole;

#define VCON_NO_OWNER (-1)

/* vcon.c: the consoles, their grids and their cursors. */
void vcon_init(void);
VConsole *vcon_get(int32_t id);
VConsole *vcon_of_task(Task *t);
VConsole *vcon_caller(void);
void vcon_put(VConsole *c, uint8_t ch);
void vcon_put_at(VConsole *c, int32_t x, int32_t y, uint8_t ch, uint8_t attr);
void vcon_clear(VConsole *c);
void vcon_goto(VConsole *c, int32_t x, int32_t y);
VConsole *vcon_open(int32_t width, int32_t height, uint8_t *cells);
void vcon_close(VConsole *c);

/* vcon_calls.c: the console calls, and the consoles' part in a task's start and end. */
void vcon_task_start(Task *task, Task *starter);
void vcon_task_end(Task *task);

/* vcon_screen.c: the presenter. */
void vcon_screen_init(void);
int32_t vcon_shown(void);
void vcon_present(VConsole *c);
void vcon_show(VConsole *c);

#endif
