#include "vcon.h"

/* Blanking a console's grid (spec/abi/kernel-v5.md#console-output): a row for a scroll, and the
 * steps of a clear, which ConClear and ConCreate take a row at a time with interrupts off for each.
 * Blanks take the console's current attribute. Called with the lock held. */

/* Blanks count cells of the grid from byte address bytes, with the current attribute. The grid is
 * word-aligned, so an even cell starts a word, which holds two cells: an odd first cell and an odd
 * last one are written alone, and the rest a word at a time, for any width. */
static void blank_cells(const VConsole *c, uint8_t *bytes, int32_t count)
{
    uint32_t pair = VCON_BLANK | ((uint32_t)c->attr << 8);
    uint32_t *words;
    int32_t i;

    if (count > 0 && ((uint32_t)bytes & 3u) != 0) {
        bytes[0] = VCON_BLANK;
        bytes[1] = c->attr;
        bytes += VCON_CELL_BYTES;
        count--;
    }
    words = (uint32_t *)bytes;
    pair |= pair << 16;
    for (i = count / 2; i >= 4; i -= 4) {
        words[0] = pair;
        words[1] = pair;
        words[2] = pair;
        words[3] = pair;
        words += 4;
    }
    for (; i > 0; i--) {
        *words++ = pair;
    }
    if (count % 2 != 0) {
        bytes += VCON_CELL_BYTES * (count - 1);
        bytes[0] = VCON_BLANK;
        bytes[1] = c->attr;
    }
}

/* Blanks grid row row, a row of the ring and not a console row, with the current attribute. */
void vcon_blank_row(VConsole *c, int32_t row)
{
    blank_cells(c, c->cells + VCON_CELL_BYTES * row * c->width, c->width);
}

/* The first step of a clear: homes the cursor. Its caller then blanks every grid row with
 * vcon_clear_rows, which counts the clear with the last row. The ring keeps its top, so the grid
 * and the screen agree after any step, however many rows are blanked by then. */
void vcon_clear_start(VConsole *c)
{
    c->clear_steps++;
    c->cursor_x = 0;
    c->cursor_y = 0;
    vcon_aim(c);
}

/* Blanks grid row row, and on the shown console the screen cells that show it, which are those
 * of the console row it holds, if that row is on the screen. A row of the 80-column system
 * console starts on a word in both, and its 40 words are blanked in one loop. */
static void clear_row(VConsole *c, int32_t row)
{
    int32_t y = row - c->top;
    uint32_t *grid = (uint32_t *)(c->cells + VCON_CELL_BYTES * row * c->width);
    uint32_t *screen = (uint32_t *)CONS32_TEXT_RAM;
    uint32_t pair = VCON_BLANK | ((uint32_t)c->attr << 8);
    int32_t n;

    y = VCON_SCREEN_ROW(y < 0 ? y + c->height : y);
#if __CONS32_PROFILE__
    if (c->shown && vcon_seq_row == y) {
        vcon_seq_cancel();
    }
#endif
    if (!c->shown || (uint32_t)y >= CONS32_TEXT_ROWS || c->width != CONS32_TEXT_COLUMNS) {
        vcon_blank_row(c, row);
        if (c->shown && (uint32_t)y < CONS32_TEXT_ROWS) {
            blank_cells(c, (uint8_t *)screen + VCON_CELL_BYTES * y * CONS32_TEXT_COLUMNS,
                        c->width < CONS32_TEXT_COLUMNS ? c->width : CONS32_TEXT_COLUMNS);
        }
        return;
    }
    screen += y * (CONS32_TEXT_COLUMNS / 2);
    pair |= pair << 16;
    for (n = CONS32_TEXT_COLUMNS / 2; n > 0; n -= 4) {
        grid[0] = pair;
        grid[1] = pair;
        grid[2] = pair;
        grid[3] = pair;
        screen[0] = pair;
        screen[1] = pair;
        screen[2] = pair;
        screen[3] = pair;
        grid += 4;
        screen += 4;
    }
}

/* A step of a clear: blanks count grid rows from row, as many as there are, and counts the clear
 * when they reach the last row. */
void vcon_clear_rows(VConsole *c, int32_t row, int32_t count)
{
    int32_t end = row + count < c->height ? row + count : c->height;

    c->clear_steps++;
    for (; row < end; row++) {
        clear_row(c, row);
    }
    if (end == c->height) {
        c->changes++;
    }
}

/* Blanks every cell with the current attribute and homes the cursor, at once, and asks for a
 * repaint if c is shown. */
void vcon_clear(VConsole *c)
{
    int32_t row;

    if (c->shown) {
        vcon_repaint();
    }
    c->changes++;
    c->top = 0;
    vcon_clear_start(c);
    for (row = 0; row < c->height; row++) {
        vcon_blank_row(c, row);
    }
}
