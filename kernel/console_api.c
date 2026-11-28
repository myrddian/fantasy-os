#include "kernel.h"

#include "vcon.h"

/* The full-screen console calls (spec/abi/kernel-v5.md#console-output). Each acts on the calling
 * task's console, whose cursor and attribute the console exports of console.c share, and holds
 * interrupts off around its change, as those do. A position off the console changes nothing. */

/* Moves the cursor, where the next console output goes. */
void ConGoto(int32_t x, int32_t y)
{
    VConsole *c;

    kernel_lock();
    c = vcon_caller();
    vcon_goto(c, x, y);
    vcon_present(c);
    kernel_unlock();
}

/* Blanks the console with the current attribute and moves the cursor to 0, 0, a grid row at a
 * time with interrupts off for each. On the shown console it blanks the screen row that shows
 * each grid row with it, and when another task's output has scrolled the console in between, it
 * repaints the screen. Output from another task between two rows may survive the clear. */
void ConClear(void)
{
    VConsole *c;
    int32_t row;

    kernel_lock();
    c = vcon_caller();
    vcon_clear_start(c);
    vcon_present(c);
    kernel_unlock();
    for (row = 0; row < c->height; row++) {
        kernel_lock();
        if (vcon_caller() == c) {
            vcon_clear_row(c, row);
        }
        kernel_unlock();
    }
    if (VCON_REPAINT_PENDING()) {
        vcon_settle();
    }
}

/* ConPutAt, which programs call for every cell they draw, is in vcon_grid.c with the grid writes. */

/* Stores the console's width and height in columns and rows. A NULL pointer, or one whose word
 * is not in RAM, gets nothing. */
void ConSize(int32_t *w, int32_t *h)
{
    VConsole *c;
    int32_t width;
    int32_t height;

    kernel_lock();
    c = vcon_caller();
    width = c->width;
    height = c->height;
    kernel_unlock();
    if (w != NULL && fs_check_buffer(w, sizeof *w) == 0) {
        *w = width;
    }
    if (h != NULL && fs_check_buffer(h, sizeof *h) == 0) {
        *h = height;
    }
}

/* Stores the caller's cursor column at x and row at y. A NULL pointer gets nothing. Returns 0,
 * or -4, writing nothing, when a pointer's word is not in RAM. */
int32_t ConWhere(int32_t *x, int32_t *y)
{
    VConsole *c;
    int32_t cursor_x;
    int32_t cursor_y;

    if ((x != NULL && fs_check_buffer(x, sizeof *x) != 0) ||
        (y != NULL && fs_check_buffer(y, sizeof *y) != 0)) {
        return KERR_INVALID;
    }
    kernel_lock();
    c = vcon_caller();
    cursor_x = c->cursor_x;
    cursor_y = c->cursor_y;
    kernel_unlock();
    if (x != NULL) {
        *x = cursor_x;
    }
    if (y != NULL) {
        *y = cursor_y;
    }
    return 0;
}
