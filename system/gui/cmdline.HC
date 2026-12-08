// The command line (GUI plan G2 Task 3, ruling R12), on row 45: F10 focuses it, characters and
// Backspace edit it, and Return runs it (commands.HC) and gives the focus back to the focused
// pane. It acts on character events only: the desktop sends Return and Backspace as characters
// U+000A and U+0008 too, after their key events, so each is seen once. A command's message, such
// as not found: NAME, shows while the line is empty and unfocused. Task 4 adds history and
// completion.

#define CMDLINE_RETURN 10u
#define CMDLINE_ENTER 13u
#define CMDLINE_BACKSPACE 8u
#define CMDLINE_DELETE 127u

// Shows text, then name, as the command line's message.
static U0 CmdlineMessage(class GuiState *g, U8 *text, U8 *name)
{
    I32 length;

    strncpy(g->cmdline_message, text, GUI_CMDLINE_MAX);
    g->cmdline_message[GUI_CMDLINE_MAX] = 0;
    length = strlen(g->cmdline_message);
    strncpy(g->cmdline_message + length, name, GUI_CMDLINE_MAX - length);
    g->cmdline_message[GUI_CMDLINE_MAX] = 0;
    g->dirty |= GUI_DIRTY_CMDLINE;
}

// Runs the line: it is cleared and unfocused first, so the command may set a message or focus.
static U0 CmdlineRun(class GuiState *g)
{
    U8 line[GUI_CMDLINE_MAX + 1];

    strcpy(line, g->cmdline);
    g->cmdline[0] = 0;
    g->cmdline_focus = false;
    g->dirty |= GUI_DIRTY_CMDLINE;
    CommandRun(g, line);
}

// One character typed while the command line has the focus.
static U0 CmdlineChar(class GuiState *g, U32 c)
{
    I32 length = strlen(g->cmdline);

    if (c == CMDLINE_RETURN || c == CMDLINE_ENTER) {
        CmdlineRun(g);
        return;
    }
    if (c == CMDLINE_BACKSPACE || c == CMDLINE_DELETE) {
        if (length > 0) {
            g->cmdline[length - 1] = 0;
        }
    } else if (c >= 32 && c < 127 && length < GUI_CMDLINE_MAX) {
        g->cmdline[length] = c;
        g->cmdline[length + 1] = 0;
    } else {
        return;
    }
    g->cmdline_message[0] = 0;
    g->dirty |= GUI_DIRTY_CMDLINE;
}

// Row 45: the message, or a prompt and the text, with the cursor after it while focused.
static U0 CmdlineDraw(class Theme *t, class GuiState *g)
{
    I32 x;

    RowClear(t->bar_text, t->cmdline);
    if (!g->cmdline_focus && !g->cmdline[0] && g->cmdline_message[0]) {
        RowText(1, g->cmdline_message, t->bar_text, t->cmdline, false);
    } else {
        x = RowText(0, " > ", t->bar_text, t->cmdline, false);
        x = RowText(x, g->cmdline, t->bar_text, t->cmdline, false);
        if (g->cmdline_focus && x < GUI_COLUMNS) {
            chrome_row[x] = gfx_glyph_cell(CHROME_SPACE, t->cmdline, t->cursor, 0);
        }
    }
    RowPut(GUI_CMDLINE_ROW);
}
