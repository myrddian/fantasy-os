#include "vcon.h"

#include "input.h"

#include <string.h>

/* ConResize (spec/abi/kernel-v6.md#console-size-and-cursor). A resize moves a console made by
 * ConCreate to a new run of pool pages, its grid and its input, and keeps the bottom rows that
 * fit, left-aligned: a console row y becomes row y + h - height, and the rest is blank.
 *
 * It takes the new run before it lets go of the old one, so a pool with no run for it leaves the
 * console as it was. The console holds the run as its spare while the resize lasts, and freeing
 * the console frees the spare too, so a resizer that is killed halfway leaks nothing. Only the
 * swap of the two runs has interrupts off for long: the new grid is blanked with interrupts on,
 * since nothing else can see it yet, and its kept rows are copied a row under the lock at a time.
 * A task printing on the console meanwhile moves its change counter, and then the swap copies the
 * kept rows again under its lock, so the grid it installs always matches the old one at the swap.
 * After the swap the console's change counter moves, its cursor follows its row and is clamped
 * into the grid, and a resize event, type 8 with the width in bits 7:0 and the height in bits
 * 15:8, is queued for its foreground task. */

typedef struct Resize {
    VConsole *c;
    int32_t width;  /* the new size */
    int32_t height;
    uint8_t *cells; /* the new grid, at the start of the spare run */
    uint8_t attr;   /* the attribute its blanks take */
    uint32_t seen;  /* the console's change counter when the copy started */
} Resize;

/* The first row of the new grid that holds a row of the old one. */
static int32_t first_kept(const Resize *r)
{
    int32_t shift = r->height - r->c->height;

    return shift > 0 ? shift : 0;
}

/* Copies the kept cells of new grid row y from the old grid's row y - shift. */
static void copy_row(const Resize *r, int32_t y)
{
    const VConsole *c = r->c;
    int32_t columns = c->width < r->width ? c->width : r->width;
    uint8_t *to = r->cells + VCON_CELL_BYTES * y * r->width;

    memcpy(to, vcon_row(c, y - (r->height - c->height)), (size_t)(VCON_CELL_BYTES * columns));
}

/* Takes a spare run for the new grid of console id, which the caller made, and fills in r.
 * Returns 0, -4, -1 or -3 as ConResize. */
static int32_t take_spare(int32_t id, Resize *r)
{
    VConsole *c = NULL;
    uint32_t pages = vcon_pages(r->width, r->height);
    int32_t result;

    kernel_lock();
    result = vcon_changeable(id, &c);
    if (result == 0) {
        c->spare = PagesAlloc(pages);
        c->spare_pages = pages;
        result = c->spare != 0 ? 0 : KERR_NO_SPACE;
        r->c = c;
        r->cells = (uint8_t *)c->spare;
        r->attr = c->attr;
    }
    kernel_unlock();
    return result;
}

/* Blanks the new grid with interrupts on: no other task can reach it. */
static void blank_spare(const Resize *r)
{
    VConsole grid;
    int32_t row;

    memset(&grid, 0, sizeof grid);
    grid.width = r->width;
    grid.height = r->height;
    grid.cells = r->cells;
    grid.attr = r->attr;
    for (row = 0; row < r->height; row++) {
        vcon_blank_row(&grid, row);
    }
}

/* Copies the kept rows a row under the lock at a time, and stops at a write to the console.
 * Returns whether every row was copied with no write in between. */
static bool copy_kept(Resize *r)
{
    bool quiet = true;
    int32_t y;

    kernel_lock();
    r->seen = r->c->changes;
    kernel_unlock();
    for (y = first_kept(r); quiet && y < r->height; y++) {
        kernel_lock();
        quiet = r->c->changes == r->seen;
        if (quiet) {
            copy_row(r, y);
        }
        kernel_unlock();
    }
    return quiet;
}

/* Moves the cursor down the rows the kept rows moved, into the new grid. */
static void place_cursor(VConsole *c, int32_t old_height)
{
    int32_t y = c->cursor_y + c->height - old_height;

    if (y < 0) {
        y = 0;
    } else if (y >= c->height) {
        y = c->height - 1;
    }
    c->cursor_x = c->cursor_x < c->width ? c->cursor_x : c->width - 1;
    c->cursor_y = y;
    vcon_aim(c);
}

/* Installs the new run, copying the kept rows again if the console was written since the copy,
 * moves the input, frees the old run and queues the resize event. */
static void swap(Resize *r, bool copied)
{
    VConsole *c = r->c;
    uint32_t old;
    uint32_t old_pages;
    int32_t old_height;
    int32_t y;

    kernel_lock();
    old = (uint32_t)c->cells;
    old_pages = vcon_pages(c->width, c->height);
    old_height = c->height;
    if (!copied || c->changes != r->seen) {
        for (y = first_kept(r); y < r->height; y++) {
            copy_row(r, y);
        }
    }
    input_console_move(c->id, (ConsoleInput *)(c->spare + vcon_input_offset(r->width, r->height)));
    c->cells = r->cells;
    c->width = r->width;
    c->height = r->height;
    c->top = 0;
    c->spare = 0;
    c->changes++;
    place_cursor(c, old_height);
    input_console_post(c->id, (INPUT_EVENT_RESIZE << INPUT_EVENT_TYPE_SHIFT) |
                                  ((uint32_t)r->height << 8) | (uint32_t)r->width);
    if (c->shown) {
        vcon_repaint();
        vcon_present(c);
    }
    PagesFree(old, old_pages);
    kernel_unlock();
}

/* Resizes console id, which the caller made, to w x h cells. Returns 0, -4 for the system
 * console, an id that names no console or a size out of range, -1 for another task's console,
 * or -3, changing nothing, when the pool has no run for the new grid and its input. */
int32_t ConResize(int32_t id, int32_t w, int32_t h)
{
    Resize r;
    int32_t result;

    if (id == VCON_SYSTEM || w < 1 || w > VCON_MAX_COLUMNS || h < 1 || h > VCON_MAX_ROWS) {
        return KERR_INVALID;
    }
    r.width = w;
    r.height = h;
    result = take_spare(id, &r);
    if (result != 0) {
        return result;
    }
    blank_spare(&r);
    swap(&r, copy_kept(&r));
    vcon_settle();
    return 0;
}
