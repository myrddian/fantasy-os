#include "vcon.h"

#include "con_record.h"

#include <string.h>

/* The presenter (spec/abi/kernel-v5.md#the-shown-console): the text screen shows one console,
 * and text RAM and the CURSOR register are kept a copy of it. A console's top left 80 x 30 cells
 * fill the screen, or its bottom left 80 x 30 when a console key showed it (vcon_show_bottom),
 * and screen cells beyond a smaller console are blank. vcon_view_top is the console row on
 * screen row 0, and every writer of the screen maps rows through it. A cell write goes through
 * to text RAM at once (vcon_grid.c). A scroll, a clear or vcon_show asks for a repaint instead,
 * which copies the screen a row at a time, each row with interrupts off on its own: text RAM has
 * no ring, so a scroll of the shown console still moves the whole screen, but never in one span.
 *
 * vcon_repaint_row is the next screen row a repaint copies, and CONS32_TEXT_ROWS when none is
 * pending. A new request starts again at row 0, so a scroll in the middle of a repaint is
 * covered. Writes in the middle of one stay right, since they reach the grid and text RAM both,
 * and every row is copied from the grid after the request. The console calls finish the repaint
 * before they return (vcon_settle). So do the idle task, before it waits for an interrupt, and the
 * timer tick a row at a time, for a repaint that no call made, such as the rescue key's. Text RAM
 * takes ordinary word stores. */

#define SCREEN_BLANK_PAIR 0x07200720u /* two blank cells, attribute 07, as a little-endian word */
#define ROW_WORDS (CONS32_TEXT_COLUMNS * VCON_CELL_BYTES / 4)

int32_t vcon_repaint_row = CONS32_TEXT_ROWS;
int32_t vcon_view_top;
static VConsole *shown;  /* NULL only before the first vcon_show */
static bool view_bottom; /* shown by a console key, so its bottom rows are on the screen */

static uint32_t *screen_row(int32_t y)
{
    return (uint32_t *)CONS32_TEXT_RAM + ROW_WORDS * y;
}

/* Copies n words, four to a step: the repaint's loop, which a scroll of the shown console runs
 * for every word of the screen. */
static void copy_words(uint32_t *to, const uint32_t *from, int32_t n)
{
#if __CONS32_PROFILE__
    if (n > 0) {
        int32_t left = (int32_t)__builtin_movew(to, from, (uint32_t)n);
        to += n - left;
        from += n - left;
        n = left;
    }
#endif
    for (; n >= 4; n -= 4) {
        to[0] = from[0];
        to[1] = from[1];
        to[2] = from[2];
        to[3] = from[3];
        to += 4;
        from += 4;
    }
    for (; n > 0; n--) {
        *to++ = *from++;
    }
}

/* Blanks the screen cells of row y from column x to the row's end. */
static void blank_screen_span(int32_t x, int32_t y)
{
    uint8_t *cell = (uint8_t *)screen_row(y) + VCON_CELL_BYTES * x;
    uint32_t *words;

    if (x % 2 != 0) {
        cell[0] = VCON_BLANK;
        cell[1] = VCON_DEFAULT_ATTR;
        cell += VCON_CELL_BYTES;
        x++;
    }
    for (words = (uint32_t *)cell; x < CONS32_TEXT_COLUMNS; x += 2) {
        *words++ = SCREEN_BLANK_PAIR;
    }
}

/* Adopt the boot stage's text screen without discarding its progress messages. */
void vcon_screen_init(void)
{
    VConsole *c = vcon_get(VCON_SYSTEM);
    uint32_t cursor = *CONS32_CURSOR;
    int32_t x = (int32_t)(cursor & 0xFFu);
    int32_t y = (int32_t)((cursor >> 8) & 0xFFu);

    copy_words((uint32_t *)c->cells, screen_row(0), ROW_WORDS * CONS32_TEXT_ROWS);
    vcon_goto(c, x, y);
    *CONS32_MODE = 1;
    vcon_show(c);
    vcon_repaint_row = CONS32_TEXT_ROWS; /* the grid already matches the screen */
}

int32_t vcon_shown(void)
{
    return shown != NULL ? shown->id : 0;
}

/* Asks for a repaint of the whole screen from the shown console. */
void vcon_repaint(void)
{
#if __CONS32_PROFILE__
    vcon_seq_cancel();
#endif
    vcon_repaint_row = 0;
}

/* Copies the next row of a pending repaint: the shown console's row, as much of it as is on the
 * screen, and blanks for the rest. A grid row of an even width starts on a word, and is copied a
 * word at a time. Does nothing when no repaint is pending. */
void vcon_repaint_step(void)
{
    VConsole *c = shown;
    int32_t y = vcon_repaint_row;
    int32_t columns = 0;

    if (y >= CONS32_TEXT_ROWS
#if __CONS32_PROFILE__
        || vcon_seq_row >= 0
#endif
    ) {
        return;
    }
    vcon_repaint_row = y + 1;
    if (y + vcon_view_top < c->height) {
        const uint8_t *row = vcon_row(c, y + vcon_view_top);

        columns = c->width < CONS32_TEXT_COLUMNS ? c->width : CONS32_TEXT_COLUMNS;
        if (((uint32_t)row & 3u) == 0) {
            copy_words(screen_row(y), (const uint32_t *)row, columns / 2);
            if (columns % 2 != 0) {
                memcpy((uint8_t *)screen_row(y) + VCON_CELL_BYTES * (columns - 1),
                       row + VCON_CELL_BYTES * (columns - 1), VCON_CELL_BYTES);
            }
        } else {
            memcpy(screen_row(y), row, (size_t)(VCON_CELL_BYTES * columns));
        }
    }
    if (columns < CONS32_TEXT_COLUMNS) {
        blank_screen_span(columns, y);
    }
}

/* Finishes a pending repaint, a row under the lock at a time. Called without the lock. */
void vcon_settle(void)
{
#if __CONS32_PROFILE__
    bool use_seq = vcon_seq_available();
#endif
    while (VCON_REPAINT_PENDING()) {
        kernel_lock();
#if __CONS32_PROFILE__
        /* A second synchronous presenter must not spin behind a scheduled row. */
        if (vcon_seq_row >= 0) {
            if (sched_current()->entry->id == 0) {
                kernel_unlock();
                return; /* Let the row's waiter sleep while the idle bus presents its work. */
            }
            vcon_seq_cancel();
            vcon_repaint_step();
        } else if (use_seq && vcon_seq_start(shown, vcon_repaint_row)) {
            vcon_seq_wait();
        } else {
            vcon_repaint_step();
        }
#else
        vcon_repaint_step();
#endif
        kernel_unlock();
    }
}

/* Writes the CURSOR register from console c's cursor, if c is shown. */
void vcon_present(VConsole *c)
{
    if (c->shown) {
        *CONS32_CURSOR = VCON_CURSOR_WORD(c->cursor_x, c->cursor_y);
    }
}

/* Sets vcon_view_top for the shown console's height: its last 30 rows after a console key, and
 * its first 30 otherwise. A resize of the shown console calls it again. */
void vcon_view_fit(void)
{
    int32_t below = shown->height - CONS32_TEXT_ROWS;

    vcon_view_top = view_bottom && below > 0 ? below : 0;
}

/* Makes console c the shown one, its bottom rows on the screen when bottom is set, and asks for a
 * repaint of the whole screen from it. A console shown again, as a console key over its own
 * graphics owner shows it, updates its record entry once. */
static void show(VConsole *c, bool bottom)
{
    VConsole *old = shown;

    vcon_repaint();
    if (old != NULL && old != c) {
        old->shown = false;
        vcon_aim(old);
        con_record_update(old->id);
    }
    shown = c;
    view_bottom = bottom;
    vcon_view_fit();
    c->shown = true;
    vcon_aim(c);
    con_record_update(c->id);
    vcon_present(c);
}

void vcon_show(VConsole *c)
{
    show(c, false);
}

/* A console key's show (console_switch.c): a console larger than 80 x 30 shows its bottom-left
 * 80 x 30, where its newest output is. */
void vcon_show_bottom(VConsole *c)
{
    show(c, true);
}
