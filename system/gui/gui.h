// The GUI session program's shared declarations (GUI plan G2, ADR 0028 with Amendment 1). The
// program is one program object and one translation unit: gui.HC includes config.HC, theme.HC,
// chrome.HC, pane_ink.HC, pane.HC, text_pane.HC and bench.HC, so every function is static. A
// global function would be exported into the system symbol table and clash with a program that
// defines the same name (TaskRun refuses duplicates).
#ifndef GUI_H
#define GUI_H

#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>
#include <stdlib.h>
#include <string.h>

// The screen: 1024 x 768 in buffered mode, glyph-plane cells of 8 x 16, so 128 x 48 cells. Row 0
// is the frame bar, rows 1 to 44 hold the panes, and rows 45, 46 and 47 are the command line, the
// mouse-documentation line and the who line.
#define GUI_WIDTH 1024
#define GUI_HEIGHT 768
#define GUI_CELL_W 8
#define GUI_CELL_H 16
#define GUI_COLUMNS 128
#define GUI_BAR_ROW 0
#define GUI_PANE_TOP 1
#define GUI_PANE_ROWS 44
#define GUI_CMDLINE_ROW 45
#define GUI_DOC_ROW 46
#define GUI_WHO_ROW 47

#define GUI_NAME_MAX 40  // a user, theme or frame name, as a FAT name's 40 bytes
#define GUI_PATH_MAX 128
#define GUI_FRAMES_MAX 16

// Theme files (/SYS/THEMES/NAME.THM): one key=value a line, # comments. Each key names a field.
#define THEME_COLOURS 16
#define THEME_ICONS_MAX 32
#define THEME_ICON_NAME_MAX 15
#define THEME_ICON_ROWS 8

class ThemeIcon {
    U8 name[THEME_ICON_NAME_MAX + 1];
    U8 rows[THEME_ICON_ROWS]; // bit 7 is the leftmost pixel
};

class Theme {
    U8 name[GUI_NAME_MAX + 1];
    U32 palette[THEME_COLOURS]; // RRGGBB for palette entries 0 to 15
    // Roles, each a palette index 0 to 15.
    U8 desktop;
    U8 bar;
    U8 bar_text;
    U8 icon;
    U8 icon_back;
    U8 title;
    U8 title_text;
    U8 body;
    U8 cmdline;
    U8 accent;
    U8 cursor;
    U8 textmap[THEME_COLOURS]; // text-attribute colour to palette index
    Bool round;                // border=round, else line
    Bool upper;                // labels=upper, else as-is
    I32 icon_count;
    class ThemeIcon icons[THEME_ICONS_MAX];
};

// A frame is a tiled layout of panes; Task 3 adds its pane tree.
class GuiFrame {
    U8 name[GUI_NAME_MAX + 1];
};

// A text pane (pane.HC, text_pane.HC): a console the GUI owns, with the program started in it, drawn as
// glyph-plane cells inside its rectangle. The rectangle's first cell row is the title strip and
// the console's cells fill the rest. The glyph map is single-buffered (cells show as written, at
// the next scanout), so one shadow serves both draw pages: cells is the console's grid as last
// drawn, two bytes a cell as ConCells copies it, and words the glyph-plane cells drawn from it.
#define GUI_PANES_MAX 16
#define PANE_COLUMNS_MAX 128
#define PANE_ROWS_MAX 64

class Pane {
    I32 console;   // its console id, made by the GUI
    I32 task;      // the program's task id, or a negative error from TaskRunWith
    I32 x;         // the rectangle in pixels, on cell boundaries
    I32 y;
    I32 w;
    I32 h;
    U8 title[GUI_PATH_MAX];
    Bool done;     // the program has ended, with code its exit code
    I32 code;
    Bool title_dirty;
    I32 columns;   // the console's size in cells
    I32 rows;
    U32 changed;   // ConChanged when cells was last read
    I32 top;       // the shadow's row that holds the pane's first row (text_pane.HC)
    I32 cursor_x;  // the cell the cursor is drawn in, or -1
    I32 cursor_y;
    U8 *cells;
    U32 *words;
};

// What changed since the last draw: ChromeDraw redraws these parts and clears the bits.
#define GUI_DIRTY_PALETTE 1u
#define GUI_DIRTY_BAR 2u
#define GUI_DIRTY_DESKTOP 4u
#define GUI_DIRTY_CMDLINE 8u
#define GUI_DIRTY_DOC 16u
#define GUI_DIRTY_WHO 32u
#define GUI_DIRTY_ALL 63u
// A buffered page keeps its old contents after a flip, so a raster change is drawn on both pages.
#define GUI_RASTER_PAGES 2

class GuiState {
    U8 user[GUI_NAME_MAX + 1];
    U8 home[GUI_PATH_MAX]; // /HOME/<user>
    class Theme theme;
    class GuiFrame frames[GUI_FRAMES_MAX];
    I32 frame_count;
    I32 frame; // the frame shown
    I32 focus; // the focused pane, or -1 for none
    I32 rescue; // the rescue SHELL's console, or a negative error
    U32 dirty;
    I32 raster_pages; // pages whose raster still needs the chrome fills
    U32 free_kib;
    U32 fps;
    class Pane panes[GUI_PANES_MAX];
    I32 pane_count;
    Bool bench;       // BENCH= in /SYS/BOOT.CFG: make bench-gui's measurement lines on console 1
    I32 bench_columns; // BENCH=WxH sizes the MAIN pane's console; 0 for the full area
    I32 bench_rows;
};

// theme.HC
static U0 ThemeDefault(class Theme *t);
static I32 ThemeLoad(U8 *name, class Theme *t);

// chrome.HC
static U0 ChromeDraw(class Theme *t, class GuiState *g);

// pane_ink.HC
static U0 TextPaneInks(class Theme *t);

// pane.HC
static I32 PaneOpen(class Pane *p, I32 number, U8 *path, I32 x, I32 y, I32 w, I32 h);
static U0 PaneCheck(class Pane *p);

// text_pane.HC
static U0 TextPaneDraw(class Pane *p, class Theme *t, I32 force);

#endif
