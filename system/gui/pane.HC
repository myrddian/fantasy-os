// The pane lifecycle (GUI plan G2 Task 2): opening a pane on a console the GUI owns, with its
// program started there by ConChildren and TaskRunWith, noting when that program ends, and the
// title strip, which shows done N afterwards. text_pane.HC draws the console's cells.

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
