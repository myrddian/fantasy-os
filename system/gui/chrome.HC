// The chrome (GUI plan G2): the frame bar on row 0, the desktop under the panes, and the command
// line, the mouse-documentation line and the who line on rows 45 to 47. Text is glyph-plane
// cells built in a RAM row and written with gfx_glyph_cells. The raster under them is filled with
// the same colours, so the raster layer shows the chrome too, and the desktop's cells are
// transparent so its raster, and later the icons drawn there, show through.

#define CHROME_SPACE 32u
#define CHROME_TEXT_MAX GUI_COLUMNS

static U32 chrome_row[GUI_COLUMNS];

static U0 RowClear(U32 fg, U32 bg)
{
    U32 blank = gfx_glyph_cell(CHROME_SPACE, fg, bg, 0);
    I32 i;

    for (i = 0; i < GUI_COLUMNS; i++) {
        chrome_row[i] = blank;
    }
}

// Writes text from column x in fg on bg, uppercased when upper is set, clipped at the row's end.
// Returns the column after it.
static I32 RowText(I32 x, U8 *text, U32 fg, U32 bg, Bool upper)
{
    U8 c;

    while (*text && x < GUI_COLUMNS) {
        c = *text++;
        if (upper && c >= 'a' && c <= 'z') {
            c = c - 'a' + 'A';
        }
        chrome_row[x++] = gfx_glyph_cell(c, fg, bg, 0);
    }
    return x;
}

static U0 RowPut(I32 row)
{
    gfx_glyph_cells(0, row, chrome_row, GUI_COLUMNS);
}

// n in decimal at the end of out, which has room.
static U0 AppendDecimal(U8 *out, U32 n)
{
    U8 digits[12];
    I32 i = 0;

    do {
        digits[i++] = '0' + n % 10;
        n /= 10;
    } while (n != 0);
    out += strlen(out);
    while (i > 0) {
        *out++ = digits[--i];
    }
    *out = 0;
}

// The raster under the chrome: the bar, the desktop, the command line, then the two bars below.
static U0 ChromeRaster(class Theme *t)
{
    gfx_fill(0, 0, GUI_WIDTH, GUI_CELL_H, t->bar);
    gfx_fill(0, GUI_PANE_TOP * GUI_CELL_H, GUI_WIDTH, GUI_PANE_ROWS * GUI_CELL_H, t->desktop);
    gfx_fill(0, GUI_CMDLINE_ROW * GUI_CELL_H, GUI_WIDTH, GUI_CELL_H, t->cmdline);
    gfx_fill(0, GUI_DOC_ROW * GUI_CELL_H, GUI_WIDTH, 2 * GUI_CELL_H, t->bar);
}

// The frame bar: a button for each frame, light on dark with the shown one inverted. Column 0 is
// left in the bar colour, and each button is its name with a blank either side, then a gap.
static U0 ChromeBar(class Theme *t, class GuiState *g)
{
    I32 x = 1;
    I32 i;
    U32 fg;
    U32 bg;

    RowClear(t->bar_text, t->bar);
    for (i = 0; i < g->frame_count && x < GUI_COLUMNS; i++) {
        fg = i == g->frame ? t->icon_back : t->icon;
        bg = i == g->frame ? t->icon : t->icon_back;
        x = RowText(x, " ", fg, bg, false);
        x = RowText(x, g->frames[i].name, fg, bg, t->upper);
        x = RowText(x, " ", fg, bg, false) + 1;
    }
    RowPut(GUI_BAR_ROW);
}

// The frame whose frame-bar button holds column x, as ChromeBar lays them out, or -1.
static I32 ChromeBarFrame(class GuiState *g, I32 x)
{
    I32 left = 1;
    I32 right;
    I32 i;

    for (i = 0; i < g->frame_count; i++) {
        right = left + strlen(g->frames[i].name) + 2;
        if (x >= left && x < right) {
            return i;
        }
        left = right + 1;
    }
    return -1;
}

// Transparent blank cells over the desktop, so the raster shows.
static U0 ChromeDesktop()
{
    U32 clear = gfx_glyph_cell(CHROME_SPACE, 0, 0, 1);
    I32 i;
    I32 row;

    for (i = 0; i < GUI_COLUMNS; i++) {
        chrome_row[i] = clear;
    }
    for (row = GUI_PANE_TOP; row < GUI_PANE_TOP + GUI_PANE_ROWS; row++) {
        RowPut(row);
    }
}

// The who line: user, theme, focused task, frame rate and free disk.
static U0 ChromeWho(class Theme *t, class GuiState *g)
{
    U8 text[CHROME_TEXT_MAX + 1];

    strcpy(text, " ");
    strcat(text, g->user);
    strcat(text, "  ");
    strcat(text, t->name);
    strcat(text, "  TASK -  ");
    AppendDecimal(text, g->fps);
    strcat(text, " FPS  ");
    AppendDecimal(text, g->free_kib);
    strcat(text, "K FREE");
    RowClear(t->bar_text, t->bar);
    RowText(0, text, t->bar_text, t->bar, t->upper);
    RowPut(GUI_WHO_ROW);
}

// Draws the parts that g->dirty names and clears it, and the raster while g->raster_pages asks.
// The mouse-documentation line is blank until a later task fills it.
static U0 ChromeDraw(class Theme *t, class GuiState *g)
{
    I32 i;

    if (g->dirty & GUI_DIRTY_PALETTE) {
        for (i = 0; i < THEME_COLOURS; i++) {
            gfx_palette_set(i, t->palette[i]);
        }
    }
    if (g->raster_pages > 0) {
        ChromeRaster(t);
    }
    if (g->dirty & GUI_DIRTY_BAR) {
        ChromeBar(t, g);
    }
    if (g->dirty & GUI_DIRTY_DESKTOP) {
        ChromeDesktop();
    }
    if (g->dirty & GUI_DIRTY_CMDLINE) {
        CmdlineDraw(t, g);
    }
    if (g->dirty & GUI_DIRTY_DOC) {
        RowClear(t->bar_text, t->bar);
        RowPut(GUI_DOC_ROW);
    }
    if (g->dirty & GUI_DIRTY_WHO) {
        ChromeWho(t, g);
    }
    g->dirty = 0;
}
