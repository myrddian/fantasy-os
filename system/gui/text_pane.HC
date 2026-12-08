// Text panes and the cell renderer (GUI plan G2 Task 2, ADR 0028 Amendment 1 section A2). A pane
// is a console the GUI owns, with its program started there by ConChildren and TaskRunWith. Each
// draw compares the console's cells (ConCells) with the pane's shadow row by row and writes only
// the rows that changed, one gfx_glyph_cells call a row. When the console has scrolled by k rows,
// the shadow, a ring of rows, turns by k and every row is written again from its glyph words:
// LIBGFX has no glyph-map-to-map move (gfx_copy_bytes needs a RAM source), and a MOVEW from RAM
// costs what a map-to-map MOVEW would. Only the rows that are new are converted.
//
// Colours. A text attribute's foreground (bits 3:0) and background (bits 7:4) go through the
// theme's textmap to palette indices. The contrast rule: when both give the same colour on the
// screen (the same RRGGBB, as Workstation's textmap makes of blue on black), the ink becomes the
// theme's normal text ink, textmap[7] (attribute 07's foreground), or when that is the background
// colour too, its normal paper, textmap[0], then title_text, then title, then the first palette
// entry that differs. The cursor cell keeps its glyph, with the theme's cursor colour behind it
// and the cell's own background colour as ink, or its ink when that matches the cursor colour.

#define PANE_GRID_MAX (PANE_COLUMNS_MAX * PANE_ROWS_MAX * 2)
#define PANE_ATTRS 256

static U32 pane_ink[PANE_ATTRS];    // attribute to a glyph cell with no glyph
static U32 pane_cursor[PANE_ATTRS]; // the same for the cursor cell
static U8 pane_now[PANE_GRID_MAX];  // the console's cells as read this draw
static Bool pane_written[PANE_ROWS_MAX];

static Bool SameColour(class Theme *t, I32 a, I32 b)
{
    return t->palette[a] == t->palette[b];
}

// An ink that shows on background bg, by the contrast rule above.
static I32 Contrast(class Theme *t, I32 bg)
{
    U8 inks[4] = { t->textmap[7], t->textmap[0], t->title_text, t->title };
    I32 i;

    for (i = 0; i < 4; i++) {
        if (!SameColour(t, inks[i], bg)) {
            return inks[i];
        }
    }
    for (i = 0; i < THEME_COLOURS; i++) {
        if (!SameColour(t, i, bg)) {
            return i;
        }
    }
    return bg;
}

// The ink and cursor tables for theme t, one entry per attribute. Call it when the theme changes.
static U0 TextPaneInks(class Theme *t)
{
    I32 a;
    I32 fg;
    I32 bg;
    I32 ink;

    for (a = 0; a < PANE_ATTRS; a++) {
        fg = t->textmap[a & 15];
        bg = t->textmap[(a >> 4) & 15];
        if (SameColour(t, fg, bg)) {
            fg = Contrast(t, bg);
        }
        pane_ink[a] = gfx_glyph_cell(0, fg, bg, 0);
        ink = SameColour(t, bg, t->cursor) ? fg : bg;
        if (SameColour(t, ink, t->cursor)) {
            ink = Contrast(t, t->cursor);
        }
        pane_cursor[a] = gfx_glyph_cell(0, ink, t->cursor, 0);
    }
}

// Opens pane number in the rectangle x, y, w, h (pixels, on cell boundaries): a console of the
// inner size in cells, capped at 128 x 64, and path started in it. Logs GUI open P C PATH.
// Returns 0, or -1 with the failure logged.
static I32 PaneOpen(class Pane *p, I32 number, U8 *path, I32 x, I32 y, I32 w, I32 h)
{
    memset(p, 0, sizeof(*p));
    p->x = x;
    p->y = y;
    p->w = w;
    p->h = h;
    p->columns = w / GUI_CELL_W < PANE_COLUMNS_MAX ? w / GUI_CELL_W : PANE_COLUMNS_MAX;
    p->rows = h / GUI_CELL_H - 1 < PANE_ROWS_MAX ? h / GUI_CELL_H - 1 : PANE_ROWS_MAX;
    p->cursor_x = -1;
    p->cursor_y = -1;
    p->title_dirty = true;
    strncpy(p->title, path, GUI_PATH_MAX - 1);
    p->cells = malloc(p->columns * p->rows * 2);
    p->words = malloc(p->columns * p->rows * 4);
    p->console = p->cells && p->words ? ConCreate(p->columns, p->rows) : -3;
    if (p->console < 0) {
        "GUI pane error %d\n", p->console;
        free(p->cells);
        free(p->words);
        return -1;
    }
    ConChildren(p->console);
    p->task = TaskRunWith(path, NULL, TASK_INTERACTIVE, 0);
    ConChildren(0);
    if (p->task < 0) {
        p->done = true;
        p->code = p->task;
    }
    "GUI open %d %d %s\n", number, p->console, path;
    return 0;
}

// Notes when the pane's program has ended: its task entry is free, or now holds another task,
// whose exit code is lost, so -1 stands for it.
static U0 PaneCheck(class Pane *p)
{
    KTaskInfo info;

    if (p->done) {
        return;
    }
    if (TaskInfo(p->task, &info) != 0) {
        info.state = TASK_FREE;
        info.exit_code = -1;
    }
    if (info.state == TASK_FREE || info.parent != TaskId()) {
        p->done = true;
        p->code = info.state == TASK_FREE ? info.exit_code : -1;
        p->title_dirty = true;
    }
}

// The title strip: the program's path, then done N once it has ended.
static U0 PaneTitle(class Pane *p, class Theme *t)
{
    U8 text[GUI_PATH_MAX + 16];
    I32 columns = p->w / GUI_CELL_W;

    strcpy(text, " ");
    strcat(text, p->title);
    if (p->done) {
        strcat(text, p->code < 0 ? "  done -" : "  done ");
        AppendDecimal(text, p->code < 0 ? -p->code : p->code);
    }
    RowClear(t->title_text, t->title);
    RowText(0, text, t->title_text, t->title, t->upper);
    gfx_glyph_cells(p->x / GUI_CELL_W, p->y / GUI_CELL_H, chrome_row, columns);
    p->title_dirty = false;
}

// Whether bytes of a and b are equal, a word at a time where both are word-aligned. Cells are two
// bytes, so rows of an odd width start on half words.
static Bool RowSame(U8 *a, U8 *b, I32 bytes)
{
    U32 *x;
    U32 *y;
    U16 *u = (U16 *)a;
    U16 *v = (U16 *)b;
    I32 n;

    if ((((U32)a | (U32)b) & 3) == 0) {
        x = (U32 *)a;
        y = (U32 *)b;
        for (n = bytes >> 4; n > 0; n--) {
            if (x[0] != y[0] || x[1] != y[1] || x[2] != y[2] || x[3] != y[3]) {
                return false;
            }
            x += 4;
            y += 4;
        }
        for (n = (bytes >> 2) & 3; n > 0; n--) {
            if (*x++ != *y++) {
                return false;
            }
        }
        u = (U16 *)x;
        v = (U16 *)y;
        bytes &= 3;
    }
    for (n = bytes >> 1; n > 0; n--) {
        if (*u++ != *v++) {
            return false;
        }
    }
    return true;
}

// The shadow is a ring of rows, so a scroll moves no memory: logical row r of the pane is the
// shadow's row (top + r) modulo rows, and a scroll by k adds k to top.
static I32 ShadowRow(class Pane *p, I32 r)
{
    r += p->top;
    return r < p->rows ? r : r - p->rows;
}

// Takes row r of the cells read into the shadow and converts it to glyph words, two cells (one
// word, little-endian: glyph, attribute, glyph, attribute) at a time where the row is aligned.
static U0 RowTake(class Pane *p, I32 r)
{
    I32 bytes = p->columns * 2;
    I32 row = ShadowRow(p, r);
    U8 *cell = pane_now + r * bytes;
    U32 *word = p->words + row * p->columns;
    U32 *pairs = word + (((U32)cell & 3) == 0 ? p->columns & ~1 : 0);
    U32 *end = word + p->columns;
    U32 *pair = (U32 *)cell;
    U32 v;

    memcpy(p->cells + row * bytes, cell, bytes);
    while (word < pairs) {
        v = *pair++;
        *word++ = (v & 0xFF) | pane_ink[(v >> 8) & 0xFF];
        *word++ = ((v >> 16) & 0xFF) | pane_ink[v >> 24];
    }
    for (cell = (U8 *)pair; word < end; cell += 2) {
        *word++ = cell[0] | pane_ink[cell[1]];
    }
}

static U0 RowWrite(class Pane *p, I32 r)
{
    gfx_glyph_cells(p->x / GUI_CELL_W, p->y / GUI_CELL_H + 1 + r,
                    p->words + ShadowRow(p, r) * p->columns, p->columns);
    pane_written[r] = true;
}

static Bool RowKept(class Pane *p, I32 r, I32 row)
{
    I32 bytes = p->columns * 2;

    return RowSame(pane_now + r * bytes, p->cells + ShadowRow(p, row) * bytes, bytes);
}

// How many rows the console scrolled since the shadow: the least k from 1 at which the new first
// two rows are the shadow's rows k and k + 1, or 0 when the first row is unchanged or none fits.
static I32 PaneShift(class Pane *p)
{
    I32 k;

    if (RowKept(p, 0, 0)) {
        return 0;
    }
    for (k = 1; k < p->rows; k++) {
        if (RowKept(p, 0, k) && (k + 1 >= p->rows || RowKept(p, 1, k + 1))) {
            return k;
        }
    }
    return 0;
}

// Writes the rows that differ from the shadow, after turning the shadow by any scroll. A turned
// shadow's last k rows are stale, so they are always taken, and its other rows were drawn k map
// rows lower than they now belong, so they are all written again.
static U0 PaneRows(class Pane *p, Bool force)
{
    I32 k = force ? 0 : PaneShift(p);
    I32 r;

    p->top = ShadowRow(p, k);
    for (r = 0; r < p->rows; r++) {
        pane_written[r] = false;
        if (force || r >= p->rows - k || !RowKept(p, r, r)) {
            RowTake(p, r);
            RowWrite(p, r);
        } else if (k > 0) {
            RowWrite(p, r);
        }
    }
}

// Draws the cursor at x, y, and puts back the cell it leaves unless its row was just written.
static U0 PaneCursor(class Pane *p, I32 x, I32 y)
{
    I32 left = p->x / GUI_CELL_W;
    I32 top = p->y / GUI_CELL_H + 1;
    U8 *cell;
    U32 word;
    Bool moved;

    if (x < 0 || x >= p->columns || y < 0 || y >= p->rows) {
        x = -1;
        y = -1;
    }
    moved = x != p->cursor_x || y != p->cursor_y;
    if (p->cursor_y >= 0 && !pane_written[p->cursor_y] && moved) {
        gfx_glyph_cells(left + p->cursor_x, top + p->cursor_y,
                        p->words + ShadowRow(p, p->cursor_y) * p->columns + p->cursor_x, 1);
    }
    if (y >= 0 && (pane_written[y] || moved)) {
        cell = pane_now + (y * p->columns + x) * 2;
        word = cell[0] | pane_cursor[cell[1]];
        gfx_glyph_cells(left + x, top + y, &word, 1);
    }
    p->cursor_x = x;
    p->cursor_y = y;
}

// Draws what changed in the pane since its last draw onto the glyph plane, or all of it for force.
// The change counter is read before the cells, so a write during the copy is seen next draw. A
// console that is gone, or not the size the pane made, keeps its last output on the screen.
static U0 TextPaneDraw(class Pane *p, class Theme *t, I32 force)
{
    I32 size = p->columns * p->rows * 2;
    U32 changed;
    I32 x = -1;
    I32 y = -1;

    if (force || p->title_dirty) {
        PaneTitle(p, t);
    }
    changed = ConChanged(p->console);
    if (!force && changed == p->changed) {
        return;
    }
    if (ConCells(p->console, pane_now, size) != size) {
        return;
    }
    p->changed = changed;
    ConCursor(p->console, &x, &y);
    PaneRows(p, force != 0);
    PaneCursor(p, x, y);
}
