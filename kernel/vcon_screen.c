#include "vcon.h"

#include <string.h>

/* The presenter (spec/abi/kernel-v5.md#the-shown-console): the text screen shows one console,
 * and text RAM and the CURSOR register are kept a copy of it. A console's top left 80 x 30 cells
 * fill the screen, and screen cells beyond a smaller console are blank. Only the cells a write
 * changed are copied: vcon.c writes a single cell through itself, and this copies the whole grid
 * after a scroll, a clear or vcon_show. Called with the lock held. Text RAM takes ordinary
 * stores, so memcpy copies rows into it. */

#define SCREEN_BLANK_ATTR 0x07

static int32_t shown_id;
static uint32_t shown_cursor; /* the value last written to CURSOR, which is written only on change */

static uint8_t *screen_at(int32_t x, int32_t y)
{
    return (uint8_t *)CONS32_TEXT_RAM + VCON_CELL_BYTES * (y * CONS32_TEXT_COLUMNS + x);
}

/* Copies every grid cell that lies on the screen. */
static void copy_grid(const VConsole *c)
{
    int32_t columns = c->width < CONS32_TEXT_COLUMNS ? c->width : CONS32_TEXT_COLUMNS;
    int32_t row;

    for (row = 0; row < c->height && row < CONS32_TEXT_ROWS; row++) {
        memcpy(screen_at(0, row), c->cells + VCON_CELL_BYTES * row * c->width,
               (size_t)(VCON_CELL_BYTES * columns));
    }
}

static void blank_screen_span(int32_t x0, int32_t x1, int32_t y)
{
    uint8_t *cell = screen_at(x0, y);
    int32_t x;

    for (x = x0; x < x1; x++) {
        *cell++ = VCON_BLANK;
        *cell++ = SCREEN_BLANK_ATTR;
    }
}

/* Blanks the screen cells that console c does not cover. */
static void blank_outside(const VConsole *c)
{
    int32_t y;

    for (y = 0; y < CONS32_TEXT_ROWS; y++) {
        if (y >= c->height) {
            blank_screen_span(0, CONS32_TEXT_COLUMNS, y);
        } else if (c->width < CONS32_TEXT_COLUMNS) {
            blank_screen_span(c->width, CONS32_TEXT_COLUMNS, y);
        }
    }
}

/* The system console is shown at boot, in text mode. */
void vcon_screen_init(void)
{
    *CONS32_MODE = 1;
    vcon_show(vcon_get(VCON_SYSTEM));
}

int32_t vcon_shown(void)
{
    return shown_id;
}

/* Brings the screen up to date with console c, if c is shown: the whole grid when c asks for a
 * repaint, and the cursor. A console that is not shown keeps its request, though vcon_show
 * repaints it anyway. */
void vcon_present(VConsole *c)
{
    uint32_t cursor;

    if (!c->shown) {
        return;
    }
    if (c->repaint) {
        copy_grid(c);
        c->repaint = false;
    }
    cursor = (uint32_t)c->cursor_x | ((uint32_t)c->cursor_y << 8);
    if (cursor != shown_cursor) {
        *CONS32_CURSOR = cursor;
        shown_cursor = cursor;
    }
}

/* Makes console c the shown one and repaints the whole screen from it. */
void vcon_show(VConsole *c)
{
    VConsole *old = vcon_get(shown_id);

    if (old != NULL) {
        old->shown = false;
    }
    shown_id = c->id;
    c->shown = true;
    c->repaint = true;
    shown_cursor = ~0u; /* so the cursor is written */
    blank_outside(c);
    vcon_present(c);
}
