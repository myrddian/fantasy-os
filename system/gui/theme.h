/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The GUI's themes (GUI plan G2, Global Constraints): what a theme file holds, as theme.HC reads
// it. gui.h includes this; the program is one translation unit, so the functions are static.
#ifndef GUI_THEME_H
#define GUI_THEME_H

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
    Bool large;                // font=large: the frame bar in 16 x 16 glyphs (look.HC), else normal
    I32 icon_count;
    class ThemeIcon icons[THEME_ICONS_MAX];
};

// theme.HC
static U0 ThemeDefault(class Theme *t);
static I32 ThemeLoad(U8 *name, class Theme *t);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
