#include "kernel.h"

/* The full-screen console calls (spec/abi/kernel-v1.md#console-output). They share the console's
 * cursor and attribute with the console exports of console.c, so each holds interrupts off
 * around its change, as those do. A position off the 80 x 30 screen changes nothing. */

#define CELL_BYTES 2

static bool on_screen(int32_t x, int32_t y)
{
    return x >= 0 && x < CONS32_TEXT_COLUMNS && y >= 0 && y < CONS32_TEXT_ROWS;
}

/* Moves the cursor, where the next console output goes. */
void ConGoto(int32_t x, int32_t y)
{
    kernel_lock();
    cons32_goto((int)x, (int)y);
    kernel_unlock();
}

/* Blanks the screen with the current attribute and moves the cursor to 0, 0. */
void ConClear(void)
{
    kernel_lock();
    cons32_clear();
    kernel_unlock();
}

/* Writes one cell, the CP437 byte ch with attribute attr, and leaves the cursor where it is. */
void ConPutAt(int32_t x, int32_t y, uint8_t ch, uint8_t attr)
{
    uint32_t offset;

    if (!on_screen(x, y)) {
        return;
    }
    offset = CELL_BYTES * ((uint32_t)y * CONS32_TEXT_COLUMNS + (uint32_t)x);
    kernel_lock();
    CONS32_TEXT_RAM[offset] = ch;
    CONS32_TEXT_RAM[offset + 1] = attr;
    kernel_unlock();
}

/* Stores the screen's width and height in columns and rows. A NULL pointer, or one whose word
 * is not in RAM, gets nothing. */
void ConSize(int32_t *w, int32_t *h)
{
    if (w != NULL && fs_check_buffer(w, sizeof *w) == 0) {
        *w = CONS32_TEXT_COLUMNS;
    }
    if (h != NULL && fs_check_buffer(h, sizeof *h) == 0) {
        *h = CONS32_TEXT_ROWS;
    }
}
