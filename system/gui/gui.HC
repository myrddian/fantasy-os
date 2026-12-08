/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// /BIN/GUI, the GUI session program (GUI plan G2, the GUI shell design section 2). /SYS/BOOT.CFG
// names it with SESSION=/BIN/GUI, USER= and THEME=. It makes the user's home directory, starts a
// rescue SHELL on console 2 (Ctrl+Alt+F2 shows it), takes the screen in buffered 1024 x 768,
// lends it to full-screen programs (fullscreen.HC), loads the theme and draws the chrome and the
// frames of panes, starting with MAIN's one pane, which runs /BIN/SHELL. Its own console, 1, holds
// one log line per event, which MCP console_cells 1 reads, and takes the keyboard and the pointer.
// The main loop waits for a frame, routes console 1's events, draws what changed and presents.
#include "gui.h"
#include "config.HC"
#include "theme.HC"
#include "chrome.HC"
#include "pane_ink.HC"
#include "pane.HC"
#include "text_pane.HC"
#include "bench.HC"
#include "pixel_pane.HC"
#include "scene_pane.HC"
#include "icons.HC"
#include "border.HC"
#include "look.HC"
#include "fullscreen.HC"
#include "layout.HC"
#include "frame.HC"
#include "route.HC"
#include "doc.HC"
#include "cmdline.HC"
#include "complete.HC"
#include "history.HC"
#include "saved.HC"
#include "commands.HC"

#define GUI_SECOND_MS 1000

static class GuiState gui;

// Makes the directory at path unless it is there, logging a failure.
static U0 DirEnsure(U8 *path)
{
    KFileStat stat;
    I32 result;

    if (FileStat(path, &stat) == 0 && stat.is_dir) {
        return;
    }
    result = DirMake(path);
    if (result != 0) {
        "GUI home error %s %d\n", path, result;
    }
}

// /HOME/<user>/ and its BIN/, made when missing.
static U0 HomeMake(class GuiState *g)
{
    U8 bin[GUI_PATH_MAX];

    strcpy(g->home, "/HOME/");
    strcat(g->home, g->user);
    strcpy(bin, g->home);
    strcat(bin, "/BIN");
    DirEnsure("/HOME");
    DirEnsure(g->home);
    DirEnsure(bin);
}

// The rescue SHELL (ruling R1): a console of 80 x 30 that the GUI owns, the first it makes and so
// console 2, with SHELL as its reader.
static U0 RescueStart(class GuiState *g)
{
    I32 task;

    g->rescue = ConCreate(80, 30);
    if (g->rescue < 0) {
        "GUI rescue error %d\n", g->rescue;
        return;
    }
    ConChildren(g->rescue);
    task = TaskRunWith(GUI_SHELL, NULL, TASK_INTERACTIVE, 0);
    ConChildren(0);
    if (task < 0) {
        "GUI rescue error %d\n", task;
    }
}

// Console 1's events, routed as they come (route.HC), so a key reaches the focused pane's console
// in the frame the GUI takes it; then a dragged divider moves.
static U0 EventsDrain(class GuiState *g)
{
    while (EventAvail()) {
        RouteEvent(g, GetEvent());
    }
    RouteFrame(g);
}

// Once a second: the frame rate over that second and the free disk, redrawn when they change.
// Returns whether the second ended.
static Bool StatusTick(class GuiState *g, U32 *since, U32 *frames)
{
    U32 now = TimeMs();
    U32 free_kib;

    ++*frames;
    if (now - *since < GUI_SECOND_MS) {
        return false;
    }
    free_kib = DiskFree() * 512 / 1024;
    if (*frames != g->fps || free_kib != g->free_kib) {
        g->fps = *frames;
        g->free_kib = free_kib;
        g->dirty |= GUI_DIRTY_WHO;
    }
    *since = now;
    *frames = 0;
    return true;
}

static U0 GuiStart(class GuiState *g)
{
    U8 theme[GUI_NAME_MAX + 1];
    U8 bench[GUI_BENCH_MAX + 1];

    memset(g, 0, sizeof(*g));
    ConfigRead(g->user, theme, bench);
    BenchConfig(g, bench);
    HomeMake(g);
    HistoryLoad(g);
    SavedLoad(g);
    RescueStart(g);
    ThemeLoad(theme, &g->theme);
    TextPaneInks(&g->theme);
    "GUI theme %s\n", g->theme.name;
    g->focus = -1;
    g->drag = -1;
    g->scene_pane = -1;
    g->area_columns = GUI_COLUMNS;
    g->area_rows = GUI_PANE_ROWS;
    BenchArea(g);
    g->fps = 60;
    g->free_kib = DiskFree() * 512 / 1024;
    g->dirty = GUI_DIRTY_ALL;
    g->raster_pages = GUI_RASTER_PAGES;
    ConPointer(1, 1);
    FrameSwitch(g, "MAIN");
}

// Draws pane p of the shown frame, all of it for force. Returns whether anything was drawn.
static Bool PaneDraw(class Pane *p, class Theme *t, I32 force)
{
    U32 changed = p->changed;

    if (p->kind == PANE_TEXT) {
        TextPaneDraw(p, t, force);
        return force || p->changed != changed;
    }
    if (force) {
        p->pages = GUI_RASTER_PAGES;
        p->title_dirty = true;
    }
    if (p->kind == PANE_PIXELS) {
        PixelPaneDraw(p, t);
    } else {
        ScenePaneDraw(p, t);
    }
    return force || p->presented;
}

// Draws what changed: the chrome, then the shown frame's panes over the desktop, all of them when
// the desktop was redrawn, which then redraws the desktop's raster too, with the borders and icons
// look.HC queues. Presents after a raster draw: glyph cells and palette entries show as written.
// Returns whether anything was drawn; g->presented says whether it presented.
static Bool Draw(class GuiState *g)
{
    I32 force = (g->dirty & GUI_DIRTY_DESKTOP) != 0;
    Bool drew;
    Bool icons = false;
    I32 i;

    if (force) {
        g->raster_pages = GUI_RASTER_PAGES;
    }
    drew = g->dirty != 0 || g->raster_pages > 0;
    g->presented = g->raster_pages > 0;
    if (drew) {
        ChromeDraw(&g->theme, g);
    }
    for (i = 0; i < GUI_PANES_MAX; i++) {
        if (g->panes[i].used && g->panes[i].frame == g->frame) {
            drew = PaneDraw(&g->panes[i], &g->theme, force) || drew;
            g->presented = g->presented || g->panes[i].presented;
            icons = icons || g->panes[i].icon_pages > 0;
        }
    }
    SceneFrame(g);
    if (LookDraw(g, icons)) {
        g->presented = true;
        drew = true;
    }
    if (g->presented) {
        gfx_present(NULL);
    }
    if (g->raster_pages > 0) {
        g->raster_pages--;
    }
    return drew;
}

// Once a second: notes ended pane programs, which the who line follows, and drops ended held
// programs.
static U0 SecondChecks(class GuiState *g)
{
    I32 i;

    for (i = 0; i < GUI_PANES_MAX; i++) {
        if (g->panes[i].used) {
            PaneCheck(&g->panes[i], i);
        }
    }
    if (pane_ended) {
        pane_ended = false;
        WhoCheck(g);
    }
    if (g->held_count > 0 || g->asking > 0 || g->lent) {
        FullscreenCheck(g);
    }
}

// The main loop. Each turn waits for a frame, unless the last draw presented, which waited for
// one. While a full-screen program has the screen the GUI makes no graphics call: it waits with
// the kernel's WaitFrame and only routes events, which bring the screen back (fullscreen.HC).
I32 main()
{
    U32 since;
    U32 frames = 0;
    Bool second;
    Bool drew;

    GuiStart(&gui);
    if (ScreenOpen(true) != 0) {
        return 1;
    }
    LookScreen(&gui, true);
    since = TimeMs();
    while (true) {
        if (gui.lent) {
            WaitFrame();
        } else if (!gui.presented) {
            gfx_wait_frame(NULL);
        }
        if (gui.bench) {
            BenchStart();
        }
        EventsDrain(&gui);
        second = StatusTick(&gui, &since, &frames);
        if (second) {
            SecondChecks(&gui);
        }
        if (gui.reopen) {
            ScreenReopen(&gui);
        }
        if (gui.lent) {
            gui.presented = false;
            continue;
        }
        drew = Draw(&gui);
        if (gui.bench) {
            BenchEnd(drew);
        }
        if (second && gui.bench) {
            BenchSecond(&gui);
        }
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
