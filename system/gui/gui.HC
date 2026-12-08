// /BIN/GUI, the GUI session program (GUI plan G2, the GUI shell design section 2). /SYS/BOOT.CFG
// names it with SESSION=/BIN/GUI, USER= and THEME=. It makes the user's home directory, starts a
// rescue SHELL on console 2 (Ctrl+Alt+F2 shows it), takes the screen in buffered 1024 x 768,
// lends it to full-screen programs (GraphicsLend), loads the theme and draws the chrome and the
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
#include "layout.HC"
#include "frame.HC"
#include "route.HC"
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

// Graphics in buffered 1024 x 768, lent to full-screen programs, with the glyph plane in 8 x 16.
static I32 ScreenOpen()
{
    Cons32GfxGlyphs glyphs;
    I32 status = gfx_open(CONS32_GFX_BUFFERED_1024, 0);

    if (status != CONS32_DEVICE_OK) {
        "GUI graphics error %d\n", status;
        return -1;
    }
    status = GraphicsLend(1);
    if (status != 0) {
        "GUI lend error %d\n", status;
    }
    glyphs.enabled = 1;
    glyphs.cell = CONS32_GFX_GLYPH_8X16;
    glyphs.font = 0;
    glyphs.origin_x = 0;
    glyphs.origin_y = 0;
    status = gfx_glyphs(&glyphs);
    if (status != CONS32_DEVICE_OK) {
        "GUI glyphs error %d\n", status;
        return -1;
    }
    return 0;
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

// Draws what changed: the chrome, then the shown frame's panes over the desktop, all of them when
// the desktop was redrawn. Presents only after a raster draw: glyph cells and palette entries show as written.
// Returns whether anything was drawn.
static Bool Draw(class GuiState *g)
{
    I32 force = (g->dirty & GUI_DIRTY_DESKTOP) != 0;
    Bool drew = g->dirty != 0 || g->raster_pages > 0;
    U32 changed;
    I32 i;

    if (drew) {
        ChromeDraw(&g->theme, g);
    }
    for (i = 0; i < GUI_PANES_MAX; i++) {
        if (!g->panes[i].used || g->panes[i].frame != g->frame) {
            continue;
        }
        changed = g->panes[i].changed;
        TextPaneDraw(&g->panes[i], &g->theme, force);
        drew = drew || force || g->panes[i].changed != changed;
    }
    if (g->raster_pages > 0) {
        gfx_present(NULL);
        g->raster_pages--;
    }
    return drew;
}

I32 main()
{
    U32 since;
    U32 frames = 0;
    Bool second;
    Bool drew;
    I32 i;

    GuiStart(&gui);
    if (ScreenOpen() != 0) {
        return 1;
    }
    since = TimeMs();
    while (true) {
        gfx_wait_frame(NULL);
        if (gui.bench) {
            BenchStart();
        }
        EventsDrain(&gui);
        second = StatusTick(&gui, &since, &frames);
        for (i = 0; second && i < GUI_PANES_MAX; i++) {
            if (gui.panes[i].used) {
                PaneCheck(&gui.panes[i], i);
            }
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
