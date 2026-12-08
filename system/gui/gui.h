// The GUI session program's shared declarations (GUI plan G2, ADR 0028 with Amendment 1). The
// program is one program object and one translation unit: gui.HC includes theme.HC and
// chrome.HC, so every function is static. A global function would be exported into the system
// symbol table and clash with a program that defines the same name (TaskRun refuses duplicates).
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
};

// theme.HC
static U0 ThemeDefault(class Theme *t);
static I32 ThemeLoad(U8 *name, class Theme *t);

// chrome.HC
static U0 ChromeDraw(class Theme *t, class GuiState *g);

#endif
