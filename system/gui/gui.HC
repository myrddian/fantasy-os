// /BIN/GUI, the GUI session program (GUI plan G2, the GUI shell design section 2). /SYS/BOOT.CFG
// names it with SESSION=/BIN/GUI, USER= and THEME=. It makes the user's home directory, starts a
// rescue SHELL on console 2 (Ctrl+Alt+F2 shows it), takes the screen in buffered 1024 x 768,
// lends it to full-screen programs (GraphicsLend), loads the theme and draws the chrome and the
// MAIN frame's one full-area pane, which runs /BIN/SHELL (ruling R6). Its own console, 1, holds
// one log line per event, which MCP console_cells 1 reads. The main loop waits for a frame, drains
// console 1's events, draws what changed and presents.
#include "gui.h"
#include "theme.HC"
#include "chrome.HC"
#include "text_pane.HC"
#include "bench.HC"

#define GUI_CONFIG "/SYS/BOOT.CFG"
#define GUI_CONFIG_MAX 512
#define GUI_DEFAULT_USER "USER"
#define GUI_DEFAULT_THEME "WORK"
#define GUI_RESCUE_SHELL "/BIN/SHELL"
#define GUI_MAIN_PROGRAM "/BIN/SHELL"
#define GUI_BENCH_MAX 12
#define GUI_EVENT_KEY 1u
#define GUI_EVENT_CHAR 7u
#define GUI_SECOND_MS 1000

static class GuiState gui;
static U8 gui_config[GUI_CONFIG_MAX + 1];

// The value of the first line of /SYS/BOOT.CFG that begins with key, by the kernel's line rules
// (spec/abi/kernel-v1.md#session): only the first 512 bytes, lines split at 0A, each losing 0D and
// spaces at its end. Copies it to out and returns true when it is 1 to max bytes with no / . or
// space in it; otherwise out is left alone.
static Bool ConfigValue(U8 *text, U8 *key, U8 *out, I32 max)
{
    I32 key_length = strlen(key);
    I32 length;
    U8 *end;
    U8 *value;

    while (*text) {
        end = strchr(text, '\n');
        length = end ? end - text : strlen(text);
        while (length > 0 && (text[length - 1] == '\r' || text[length - 1] == ' ')) {
            length--;
        }
        if (length >= key_length && strncmp(text, key, key_length) == 0) {
            value = text + key_length;
            length -= key_length;
            if (length < 1 || length > max || memchr(value, '/', length) ||
                memchr(value, '.', length) || memchr(value, ' ', length)) {
                return false;
            }
            memcpy(out, value, length);
            out[length] = 0;
            return true;
        }
        if (end == NULL) {
            break;
        }
        text = end + 1;
    }
    return false;
}

// Reads USER= and THEME= into user and theme, which keep their defaults when not given, and
// BENCH= (bench.HC) into bench, which is left empty when not given.
static U0 ConfigRead(U8 *user, U8 *theme, U8 *bench)
{
    I32 size = FileRead(GUI_CONFIG, gui_config, GUI_CONFIG_MAX);

    strcpy(user, GUI_DEFAULT_USER);
    strcpy(theme, GUI_DEFAULT_THEME);
    bench[0] = 0;
    if (size < 0) {
        return;
    }
    gui_config[size < GUI_CONFIG_MAX ? size : GUI_CONFIG_MAX] = 0;
    ConfigValue(gui_config, "USER=", user, GUI_NAME_MAX);
    ConfigValue(gui_config, "THEME=", theme, GUI_NAME_MAX - 4);
    ConfigValue(gui_config, "BENCH=", bench, GUI_BENCH_MAX);
}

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
    task = TaskRunWith(GUI_RESCUE_SHELL, NULL, TASK_INTERACTIVE, 0);
    ConChildren(0);
    if (task < 0) {
        "GUI rescue error %d\n", task;
    }
}

// The MAIN frame's first pane, focused: the whole pane area running /BIN/SHELL, or for BENCH=WxH
// a pane at the area's top left whose console is W x H.
static U0 MainPaneOpen(class GuiState *g)
{
    I32 w = GUI_WIDTH;
    I32 h = GUI_PANE_ROWS * GUI_CELL_H;

    if (g->bench_columns > 0) {
        w = g->bench_columns * GUI_CELL_W;
        h = (g->bench_rows + 1) * GUI_CELL_H;
    }
    if (PaneOpen(&g->panes[0], 0, GUI_MAIN_PROGRAM, 0, GUI_PANE_TOP * GUI_CELL_H, w, h) != 0) {
        return;
    }
    g->pane_count = 1;
    g->focus = 0;
    "GUI focus 0\n";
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

// Console 1's events: key and character events go to the focused pane's console, as they come,
// so a key reaches it in the frame the GUI takes it. Task 3 adds the GUI's own keys and the
// pointer; until then everything else is dropped.
static U0 EventsDrain(class GuiState *g)
{
    U32 event;
    U32 type;

    while (EventAvail()) {
        event = GetEvent();
        type = event >> 24;
        if ((type == GUI_EVENT_KEY || type == GUI_EVENT_CHAR) && g->focus >= 0) {
            ConPush(g->panes[g->focus].console, event);
            if (g->bench) {
                BenchKey();
            }
        }
    }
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
    RescueStart(g);
    ThemeLoad(theme, &g->theme);
    TextPaneInks(&g->theme);
    "GUI theme %s\n", g->theme.name;
    strcpy(g->frames[0].name, "MAIN");
    g->frame_count = 1;
    g->frame = 0;
    g->focus = -1;
    g->fps = 60;
    g->free_kib = DiskFree() * 512 / 1024;
    g->dirty = GUI_DIRTY_ALL;
    g->raster_pages = GUI_RASTER_PAGES;
    MainPaneOpen(g);
}

// Draws what changed: the chrome, then the panes over the desktop, all of them when the desktop
// was redrawn. Presents only after a raster draw: glyph cells and palette entries show as written.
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
    for (i = 0; i < g->pane_count; i++) {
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
    I32 i;

    GuiStart(&gui);
    if (ScreenOpen() != 0) {
        return 1;
    }
    since = TimeMs();
    while (true) {
        gfx_wait_frame(NULL);
        BenchStart();
        EventsDrain(&gui);
        second = StatusTick(&gui, &since, &frames);
        for (i = 0; second && i < gui.pane_count; i++) {
            PaneCheck(&gui.panes[i]);
        }
        BenchEnd(Draw(&gui));
        if (second && gui.bench) {
            BenchSecond(&gui);
        }
    }
    return 0;
}
