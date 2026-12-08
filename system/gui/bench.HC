/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// make bench-gui's measurements (GUI plan G2 Task 2, ruling R7; tests/gui/bench.sh). They are
// taken only when /SYS/BOOT.CFG has a BENCH= line, FULL for the full-area MAIN pane or WxH for a
// MAIN pane whose console is W x H cells, and are only ever reported, never checked. The work of a
// frame is the TimeEdges from gfx_wait_frame's return to the end of its drawing. Once a second
// console 1 gets
//   GUI bench F IDLE IDLE_EDGES IDLE_MAX DRAW DRAW_EDGES DRAW_MAX
// for the F frames of that second: IDLE frames that drew nothing and DRAW frames that drew, each
// with their total and largest work in edges. Then the GUI repaints all of its text, the four
// chrome rows and every text pane forced, and logs GUI bench repaint EDGES. Each key or character
// event pushed to a pane logs GUI bench key EDGES, the TimeEdges at its ConPush. A second in which
// pixel panes copied to the screen also logs
//   GUI bench pixels COPIES EDGES MAX BYTES
// for those draws: their number, their total and largest work in edges (the damage take, the
// MOVER and any margin fill, not the present's wait for the flip) and the bytes they copied.

class GuiBench {
    U32 start;
    U32 frames;
    U32 idle;
    U32 idle_edges;
    U32 idle_max;
    U32 draw;
    U32 draw_edges;
    U32 draw_max;
    U32 copies;
    U32 copy_edges;
    U32 copy_max;
    U32 copy_bytes;
};

static Bool gui_bench_on; // BENCH= was given

static class GuiBench gui_bench;

static I32 BenchNumber(U8 **text)
{
    I32 n = 0;

    while (**text >= '0' && **text <= '9') {
        n = n * 10 + (**text - '0');
        ++*text;
    }
    return n;
}

// BENCH=FULL or BENCH=WxH, W 1 to 128 and H 1 to 43; anything else leaves the bench off.
static U0 BenchConfig(class GuiState *g, U8 *value)
{
    I32 w;
    I32 h;

    if (strcmp(value, "FULL") == 0) {
        g->bench = true;
        gui_bench_on = true;
        return;
    }
    w = BenchNumber(&value);
    if (*value++ != 'x') {
        return;
    }
    h = BenchNumber(&value);
    if (*value != 0 || w < 1 || w > GUI_COLUMNS || h < 1 || h > GUI_PANE_ROWS - 1) {
        return;
    }
    g->bench = true;
    gui_bench_on = true;
    g->bench_columns = w;
    g->bench_rows = h;
}

// For BENCH=WxH, a pane area at the top left whose one full pane has a console of W x H under its
// title strip; otherwise the area is left alone.
static U0 BenchArea(class GuiState *g)
{
    if (g->bench_columns > 0) {
        g->area_columns = g->bench_columns;
        g->area_rows = g->bench_rows + 1;
    }
}

static U0 BenchStart()
{
    gui_bench.start = TimeEdges();
}

static U0 BenchEnd(Bool drew)
{
    U32 edges = TimeEdges() - gui_bench.start;

    gui_bench.frames++;
    if (drew) {
        gui_bench.draw++;
        gui_bench.draw_edges += edges;
        gui_bench.draw_max = edges > gui_bench.draw_max ? edges : gui_bench.draw_max;
    } else {
        gui_bench.idle++;
        gui_bench.idle_edges += edges;
        gui_bench.idle_max = edges > gui_bench.idle_max ? edges : gui_bench.idle_max;
    }
}

// The second's line, then the timed repaint of all text.
static U0 BenchSecond(class GuiState *g)
{
    U32 start;
    I32 i;

    "GUI bench %u %u %u %u %u %u %u\n", gui_bench.frames, gui_bench.idle, gui_bench.idle_edges,
        gui_bench.idle_max, gui_bench.draw, gui_bench.draw_edges, gui_bench.draw_max;
    if (gui_bench.copies > 0) {
        "GUI bench pixels %u %u %u %u\n", gui_bench.copies, gui_bench.copy_edges,
            gui_bench.copy_max, gui_bench.copy_bytes;
    }
    memset(&gui_bench, 0, sizeof(gui_bench));
    start = TimeEdges();
    g->dirty |= GUI_DIRTY_BAR | GUI_DIRTY_CMDLINE | GUI_DIRTY_DOC | GUI_DIRTY_WHO;
    ChromeDraw(&g->theme, g);
    for (i = 0; i < GUI_PANES_MAX; i++) {
        if (g->panes[i].used && g->panes[i].frame == g->frame && g->panes[i].kind == PANE_TEXT) {
            TextPaneDraw(&g->panes[i], &g->theme, 1);
        }
    }
    "GUI bench repaint %u\n", TimeEdges() - start;
}

static U0 BenchKey()
{
    "GUI bench key %u\n", TimeEdges();
}

// A pixel pane's draw that copied bytes to the screen in edges of work.
static U0 BenchPixels(U32 edges, U32 bytes)
{
    if (!gui_bench_on) {
        return;
    }
    gui_bench.copies++;
    gui_bench.copy_edges += edges;
    gui_bench.copy_max = edges > gui_bench.copy_max ? edges : gui_bench.copy_max;
    gui_bench.copy_bytes += bytes;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
