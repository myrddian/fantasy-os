/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The pane lifecycle (GUI plan G2 Tasks 2 and 3): opening a pane on a console the GUI owns, with
// its program started there by ConChildren and TaskRunWith, moving and resizing it, noting when
// that program ends, ending it, and the title strip, which shows done N afterwards. text_pane.HC
// draws the console's cells.

#define PANE_TASKS 64 // the task table's entries (spec/abi/kernel-v1.md#task-table)

static Bool pane_ended; // PaneCheck saw a program end since the who line last looked

// The cells that fit in pixels, less strip cells for a title, capped at max.
static I32 PaneCells(I32 pixels, I32 cell, I32 strip, I32 max)
{
    I32 n = pixels / cell - strip;

    return n < max ? n : max;
}

// Frees the pane's shadows. A pane without them has no size and is not drawn.
static U0 PaneShadowFree(class Pane *p)
{
    free(p->cells);
    free(p->words);
    p->cells = NULL;
    p->words = NULL;
    p->columns = 0;
    p->rows = 0;
}

// Gives the pane shadows for a console of columns x rows, freeing the old ones. Returns whether
// they were allocated.
static Bool PaneShadow(class Pane *p, I32 columns, I32 rows)
{
    PaneShadowFree(p);
    p->cells = malloc(columns * rows * 2);
    p->words = malloc(columns * rows * 4);
    p->top = 0;
    p->inks = 0;
    p->cursor_x = -1;
    p->cursor_y = -1;
    if (p->cells == NULL || p->words == NULL) {
        PaneShadowFree(p);
        return false;
    }
    p->columns = columns;
    p->rows = rows;
    return true;
}

// Makes the pane's console: for a text pane, a console of the inner size in cells, capped at
// 128 x 64, with shadows of that size; for a pixel pane, a pixel console of kind's size, whose
// surface it keeps; for a scene pane, a text console of the inner size for what the program
// prints, which the pane does not show. Pixel and scene panes' consoles take pointer events
// (route.HC forwards them). Returns the console id or a negative error.
static I32 PaneConsole(class Pane *p, class PaneKind *kind)
{
    I32 columns = PaneCells(p->w, GUI_CELL_W, 0, PANE_COLUMNS_MAX);
    I32 rows = PaneCells(p->h, GUI_CELL_H, 1, PANE_ROWS_MAX);
    I32 id;

    p->kind = kind->kind;
    if (kind->kind == PANE_TEXT) {
        return PaneShadow(p, columns, rows) ? ConCreate(p->columns, p->rows) : -3;
    }
    id = kind->kind == PANE_PIXELS ? ConCreatePixels(kind->w, kind->h) : ConCreate(columns, rows);
    if (id >= 0 && kind->kind == PANE_PIXELS) {
        ConSurface(id, &p->surface, &p->surface_w, &p->surface_h);
    }
    if (id >= 0) {
        ConPointer(id, 1);
    }
    return id;
}

// Opens pane number, of kind, in the rectangle x, y, w, h (pixels, on cell boundaries), with path
// started in its console (PaneConsole) with args. Logs GUI open P C PATH. Returns 0, or -1 with
// the failure logged and nothing left allocated.
static I32 PaneOpen(class Pane *p, I32 number, U8 *path, U8 *args, I32 x, I32 y, I32 w, I32 h,
                    class PaneKind *kind)
{
    memset(p, 0, sizeof(*p));
    p->x = x;
    p->y = y;
    p->w = w;
    p->h = h;
    p->title_dirty = true;
    strncpy(p->title, path, GUI_PATH_MAX - 1);
    p->console = PaneConsole(p, kind);
    if (p->console < 0) {
        "GUI pane error %d\n", p->console;
        PaneShadowFree(p);
        return -1;
    }
    ConChildren(p->console);
    p->task = TaskRunWith(path, args, TASK_INTERACTIVE, 0);
    ConChildren(0);
    if (p->task < 0) {
        p->done = true;
        p->code = p->task;
    }
    p->used = true;
    "GUI open %d %d %s\n", number, p->console, path;
    return 0;
}

// Resizes the pane's console to its shadows' size. On a failure the console keeps its old size,
// which the renderer does not draw, and PaneCheck tries again; the first failure is logged.
static U0 PaneConsoleResize(class Pane *p, I32 number)
{
    I32 result = ConResize(p->console, p->columns, p->rows);

    if (result != 0 && !p->resize_pending) {
        "GUI resize error %d %d\n", number, result;
    }
    p->resize_pending = result != 0;
}

// Moves pane number to the rectangle x, y, w, h, resizing a text pane's console when its size in
// cells changes (the program gets a type-8 event). A pixel pane's surface keeps its size and is
// clipped to the pane, and a scene pane's scene is placed again. The caller redraws it.
static U0 PaneMove(class Pane *p, I32 number, I32 x, I32 y, I32 w, I32 h)
{
    I32 columns = PaneCells(w, GUI_CELL_W, 0, PANE_COLUMNS_MAX);
    I32 rows = PaneCells(h, GUI_CELL_H, 1, PANE_ROWS_MAX);

    p->x = x;
    p->y = y;
    p->w = w;
    p->h = h;
    p->title_dirty = true;
    p->place = true;
    if (p->kind != PANE_TEXT || (columns == p->columns && rows == p->rows)) {
        return;
    }
    if (!PaneShadow(p, columns, rows)) {
        "GUI pane error %d -3\n", number;
        return;
    }
    PaneConsoleResize(p, number);
}

// Ends the pane's program and every task it started, and theirs (rulings R2 and R2a), so none
// moves to console 1 when the console is freed. The kernel has no call that lists a console's
// tasks, so they are found as descendants of the program's task id in the task table, even after
// the program has ended. Its children keep that id as their parent. If the id names a live task
// the GUI did not start, or any live task after PaneCheck saw the program end (another pane's
// program, say), the id was reused: nothing is killed, and GUI close P orphans is logged.
static U0 PaneTasksEnd(class Pane *p, I32 number)
{
    Bool tree[PANE_TASKS];
    KTaskInfo info;
    Bool live;
    Bool grew = true;
    I32 id;

    if (p->task <= 1 || p->task >= PANE_TASKS) {
        return;
    }
    live = TaskInfo(p->task, &info) == 0 && info.state != TASK_FREE;
    if (live && (p->done || info.parent != TaskId())) {
        "GUI close %d orphans\n", number;
        return;
    }
    memset(tree, 0, sizeof(tree));
    tree[p->task] = true;
    while (grew) {
        grew = false;
        for (id = 2; id < PANE_TASKS; id++) {
            if (!tree[id] && TaskInfo(id, &info) == 0 && info.state != TASK_FREE &&
                info.parent >= 0 && info.parent < PANE_TASKS && tree[info.parent]) {
                tree[id] = true;
                grew = true;
            }
        }
    }
    for (id = 2; id < PANE_TASKS; id++) {
        if (tree[id] && (id != p->task || live)) {
            TaskKill(id);
        }
    }
}

// Ends pane number: its tasks, its console and its shadows. The slot is then free.
static U0 PaneEnd(class Pane *p, I32 number)
{
    PaneTasksEnd(p, number);
    ConFree(p->console);
    PaneShadowFree(p);
    p->used = false;
}

// Notes when the pane's program has ended: its task entry is free, or now holds another task,
// whose exit code is lost, so -1 stands for it. TaskInfo copies nothing from a free entry, but
// TaskWait returns the exit code a free entry keeps at once. Ids are handed out in turn, so the
// entry is not taken again between the two calls. Tries a failed resize again. Sets pane_ended
// when it sees a program end, for the who line (gui.HC).
static U0 PaneCheck(class Pane *p, I32 number)
{
    KTaskInfo info;

    if (p->resize_pending) {
        PaneConsoleResize(p, number);
    }
    if (p->done) {
        return;
    }
    if (TaskInfo(p->task, &info) != 0) {
        info.state = TASK_FREE;
        info.exit_code = TaskWait(p->task);
    }
    if (info.state == TASK_FREE || info.parent != TaskId()) {
        p->done = true;
        p->code = info.state == TASK_FREE ? info.exit_code : -1;
        p->title_dirty = true;
        pane_ended = true;
    }
}

// The title strip: the program's path, then done N once it has ended, in inverse video while the
// pane has the focus. The pane's icon (icons.HC) takes the strip's last two cells, transparent
// over the raster where look.HC draws it in the same colours, on both draw pages once the focus
// it was drawn for changes.
static U0 PaneTitle(class Pane *p, class Theme *t)
{
    U8 text[GUI_PATH_MAX + 16];
    I32 columns = p->w / GUI_CELL_W;
    U32 clear;
    U32 fg = p->focused ? t->title : t->title_text;
    U32 bg = p->focused ? t->title_text : t->title;

    strcpy(text, " ");
    strcat(text, p->title);
    if (p->done) {
        strcat(text, p->code < 0 ? "  done -" : "  done ");
        AppendDecimal(text, p->code < 0 ? -p->code : p->code);
    }
    RowClear(fg, bg);
    RowText(0, text, fg, bg, t->upper);
    if (columns >= 4 && IconOfPane(t, p) >= 0) {
        clear = gfx_glyph_cell(CHROME_SPACE, fg, bg, 1);
        chrome_row[columns - 2] = clear;
        chrome_row[columns - 1] = clear;
        if (p->icon_focus != p->focused) {
            p->icon_focus = p->focused;
            p->icon_pages = GUI_RASTER_PAGES;
        }
    }
    gfx_glyph_cells(p->x / GUI_CELL_W, p->y / GUI_CELL_H, chrome_row, columns);
    p->title_dirty = false;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
