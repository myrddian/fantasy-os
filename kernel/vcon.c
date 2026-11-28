#include "vcon.h"

#include "input.h"

#include <string.h>

/* The consoles (spec/abi/kernel-v5.md#virtual-consoles): their table, grid writes, the cursor
 * and scrolling, which behave on any console as the runtime's console behaves on the screen.
 * Each write bumps the console's change counter. A cell written on the shown console is written
 * to the screen too, and a scroll or a clear asks vcon_present for a repaint. These paths run
 * for every character a program prints, so they make as few calls as they can. Called with the
 * lock held. */

#define TAB_WIDTH 8

static VConsole consoles[VCON_CAPACITY];
static uint32_t system_cells[CONS32_TEXT_COLUMNS * CONS32_TEXT_ROWS * VCON_CELL_BYTES / 4];

/* Stores a cell, and on the shown console writes it through to its cell of text RAM, if it has
 * one: the presenter's usual case, kept inline because every character takes it. */
static void store(VConsole *c, int32_t x, int32_t y, uint8_t ch, uint8_t attr)
{
    uint8_t *cell = c->cells + VCON_CELL_BYTES * (y * c->width + x);

    cell[0] = ch;
    cell[1] = attr;
    if (c->shown && x < CONS32_TEXT_COLUMNS && y < CONS32_TEXT_ROWS) {
        uint8_t *screen = (uint8_t *)CONS32_TEXT_RAM;

        screen += VCON_CELL_BYTES * (y * CONS32_TEXT_COLUMNS + x);
        screen[0] = ch;
        screen[1] = attr;
    }
}

static void blank_cell(VConsole *c, uint8_t *cell)
{
    cell[0] = VCON_BLANK;
    cell[1] = c->attr;
}

/* Blanks count cells from cell, a cell index, with the current attribute. The grid is word-
 * aligned, so an even cell starts a word, which holds two cells: an odd first cell and an odd
 * last one are written alone, and the rest a word at a time, for any width. */
static void blank_cells(VConsole *c, int32_t cell, int32_t count)
{
    uint8_t *bytes = c->cells + VCON_CELL_BYTES * cell;
    uint32_t pair = VCON_BLANK | ((uint32_t)c->attr << 8);
    uint32_t *words;
    int32_t i;

    if (count > 0 && cell % 2 != 0) {
        blank_cell(c, bytes);
        bytes += VCON_CELL_BYTES;
        count--;
    }
    words = (uint32_t *)bytes;
    pair |= pair << 16;
    for (i = 0; i < count / 2; i++) {
        words[i] = pair;
    }
    if (count % 2 != 0) {
        blank_cell(c, bytes + VCON_CELL_BYTES * (count - 1));
    }
}

/* Moves every row up one and blanks the bottom row with the current attribute. */
static void scroll(VConsole *c)
{
    uint32_t row_bytes = (uint32_t)(c->width * VCON_CELL_BYTES);

    memmove(c->cells, c->cells + row_bytes, row_bytes * (uint32_t)(c->height - 1));
    blank_cells(c, c->width * (c->height - 1), c->width);
    c->repaint = true;
}

static void new_line(VConsole *c)
{
    c->cursor_x = 0;
    c->cursor_y++;
    if (c->cursor_y >= c->height) {
        scroll(c);
        c->cursor_y = c->height - 1;
    }
}

/* Makes slot c console id, blank, with its cursor at 0, 0 and the default attribute. */
static void setup(VConsole *c, int32_t id, int32_t width, int32_t height, uint8_t *cells)
{
    memset(c, 0, sizeof *c);
    c->id = id;
    c->width = width;
    c->height = height;
    c->attr = VCON_DEFAULT_ATTR;
    c->owner = VCON_NO_OWNER;
    c->cells = cells;
    vcon_clear(c);
}

/* The system console, 80 x 30 and blank, the only one at boot. */
void vcon_init(void)
{
    memset(consoles, 0, sizeof consoles);
    setup(&consoles[VCON_SYSTEM - 1], VCON_SYSTEM, CONS32_TEXT_COLUMNS, CONS32_TEXT_ROWS,
          (uint8_t *)system_cells);
}

/* A new blank console of width x height on cells, word-aligned storage of width x height cells
 * that the caller keeps until vcon_close, in the lowest free slot: NULL when every slot is used or
 * the size is out of range. Not shown, owned by no task, and its queue empty with no foreground
 * task. */
VConsole *vcon_open(int32_t width, int32_t height, uint8_t *cells)
{
    int32_t i;

    if (width < 1 || width > VCON_MAX_COLUMNS || height < 1 || height > VCON_MAX_ROWS) {
        return NULL;
    }
    for (i = VCON_SYSTEM; i < VCON_CAPACITY; i++) {
        if (consoles[i].id == 0) {
            setup(&consoles[i], i + 1, width, height, cells);
            input_console_reset(i + 1);
            return &consoles[i];
        }
    }
    return NULL;
}

/* Frees console c, which is never the system console. If c is shown, the system console is shown
 * in its place. Its queue is emptied, and its tasks write the system console from now on. */
void vcon_close(VConsole *c)
{
    if (c->id == VCON_SYSTEM) {
        return;
    }
    if (c->shown) {
        vcon_show(&consoles[VCON_SYSTEM - 1]);
    }
    input_console_reset(c->id);
    c->id = 0;
}

/* Console id, or NULL for an id out of range or free. */
VConsole *vcon_get(int32_t id)
{
    if (id < 1 || id > VCON_CAPACITY || consoles[id - 1].id == 0) {
        return NULL;
    }
    return &consoles[id - 1];
}

/* Task t's console. A task whose console is gone, or no task at all, writes the system one. */
VConsole *vcon_of_task(Task *t)
{
    int32_t id = t != NULL ? t->console : VCON_SYSTEM;

    if (id < 1 || id > VCON_CAPACITY || consoles[id - 1].id == 0) {
        id = VCON_SYSTEM;
    }
    return &consoles[id - 1];
}

/* The running task's console, as vcon_of_task gives it, without the extra call. Before the
 * scheduler has a task, it is the system console. */
VConsole *vcon_caller(void)
{
    Task *t = sched_current();
    int32_t id = t != NULL ? t->console : VCON_SYSTEM;

    if (id < 1 || id > VCON_CAPACITY || consoles[id - 1].id == 0) {
        id = VCON_SYSTEM;
    }
    return &consoles[id - 1];
}

/* Writes ch at the cursor as the runtime's cons32_putc writes the screen: newline, carriage
 * return, tab to the next multiple of eight and backspace move the cursor, and any other byte
 * is stored with the current attribute. Output past the last column wraps, and past the last row
 * scrolls. */
void vcon_put(VConsole *c, uint8_t ch)
{
    c->changes++;
    if (ch == '\n') {
        new_line(c);
    } else if (ch == '\r') {
        c->cursor_x = 0;
    } else if (ch == '\t') {
        c->cursor_x = (c->cursor_x + TAB_WIDTH) & ~(TAB_WIDTH - 1);
        if (c->cursor_x >= c->width) {
            new_line(c);
        }
    } else if (ch == '\b') {
        c->cursor_x = c->cursor_x > 0 ? c->cursor_x - 1 : 0;
    } else {
        store(c, c->cursor_x, c->cursor_y, ch, c->attr);
        c->cursor_x++;
        if (c->cursor_x >= c->width) {
            new_line(c);
        }
    }
}

/* Writes one cell and leaves the cursor. A position off the grid changes nothing. */
void vcon_put_at(VConsole *c, int32_t x, int32_t y, uint8_t ch, uint8_t attr)
{
    if (x < 0 || x >= c->width || y < 0 || y >= c->height) {
        return;
    }
    c->changes++;
    store(c, x, y, ch, attr);
}

/* Blanks every cell with the current attribute and homes the cursor. */
void vcon_clear(VConsole *c)
{
    c->changes++;
    blank_cells(c, 0, c->width * c->height);
    c->cursor_x = 0;
    c->cursor_y = 0;
    c->repaint = true;
}

/* Moves the cursor. A position off the grid changes nothing. */
void vcon_goto(VConsole *c, int32_t x, int32_t y)
{
    if (x < 0 || x >= c->width || y < 0 || y >= c->height) {
        return;
    }
    c->changes++;
    c->cursor_x = x;
    c->cursor_y = y;
}
